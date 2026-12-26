/*
 *   FM of the Si5351 output with a 1 kHz sine.
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 *
 *   The generator outputs (CLK0 and CLK2) run from PLLA. Their frequency is
 *   f = fxtal * R / D, R = (P1 + 512) / 128 + P2 / (128 * P3) the PLLA feedback
 *   ratio, D the output divider. A change of R by dR changes f by f * dR / R,
 *   so the deviation needs dR = R * dev / f, whatever D and the harmonic in use.
 *
 *   With P3 = C fixed, N = P1 * C + P2 = (128 * R - 512) * C. N follows a
 *   sine, 6 points per period of 1 kHz: TIM7 at 6 kHz starts each time one
 *   I2C write (DMA1 stream 6 -> I2C1, no CPU work per byte) of the PLLA
 *   registers 28..33 that changed: 4 bytes usually, about 140 us at 400 kHz.
 *   The Si5351 PLL follows a change of P1 / P2 smoothly (no PLL reset).
 *   The steps make products at 5 and 7 kHz, outside the audio band of an
 *   NBFM receiver. The amplitude is raised by 1 / sinc(pi / 6) for the steps.
 *
 *   The PLLB (LO for the measurements) is not touched. While FM runs, nothing
 *   else may use the I2C1 bus (FMMOD_Stop first).
 */

#include <string.h>
#include <math.h>
#include "stm32f7xx_hal.h"
#include "config.h"
#include "fmmod.h"
#include "gen.h"

extern uint8_t CAMERA_IO_Read(uint8_t addr, uint8_t reg);
extern void CAMERA_IO_WriteBulk(uint8_t addr, uint8_t reg, uint8_t *values, uint16_t nvalues);

#define NPTS 6       // points per period
#define FMOD 1000    // modulation frequency, Hz
#define C_FM 65535u  // P3 while modulating: P2 < 65536, so register 31 does not change
#define REG_PLLA 26  // PLLA parameters, registers 26..33
#define SI5351_VCO_MIN_HZ 600000000.0
#define SI5351_VCO_MAX_HZ 900000000.0

static uint8_t s_tx[NPTS][8];  // [reg][bytes for 28..33] from s_off[k]
static uint8_t s_off[NPTS];    // first register sent (0 = 28), the same for all points
static uint8_t s_center[6];    // registers 28..33 of the carrier
static uint8_t s_addr;
static uint32_t s_timingr;     // I2C1 timing at 100 kHz, restored on stop
static volatile int s_k;
static volatile uint32_t s_sent, s_busy;
static uint32_t s_sent_t0, s_sent_n0, s_ups;
static int s_running;
static int s_npts = NPTS;       // points per period in use (FM 6, AM 2)
static int s_am;                // 1: AM (register 3), 0: FM (PLLA)
static uint8_t s_oe;            // register 3 (output enable) before AM

//==============================================================================
//                                 Helpers
//==============================================================================
static void regs_of(uint32_t n, uint8_t *r) // registers 28..33 for N, P3 = C_FM
{
    const uint32_t p1 = n / C_FM, p2 = n % C_FM;
    r[0] = (p1 >> 16) & 0x03;
    r[1] = (p1 >> 8) & 0xFF;
    r[2] = p1 & 0xFF;
    r[3] = ((C_FM >> 12) & 0xF0) | ((p2 >> 16) & 0x0F);
    r[4] = (p2 >> 8) & 0xFF;
    r[5] = p2 & 0xFF;
}

static uint32_t i2c_kernel_hz(void)
{
    switch ((RCC->DCKCFGR2 & RCC_DCKCFGR2_I2C1SEL) >> 16)
    {
    case 1:
        return HAL_RCC_GetSysClockFreq();
    case 2:
        return HSI_VALUE;
    default:
        return HAL_RCC_GetPCLK1Freq();
    }
}

// I2C timing for about 400 kHz: low 1.5 us, high 0.8 us (+ rise and sync)
static uint32_t timing_400k(void)
{
    uint32_t presc = (i2c_kernel_hz() + 8999999u) / 9000000u; // tick about 111 ns
    if (presc < 1)
        presc = 1;
    if (presc > 16)
        presc = 16;
    return ((presc - 1) << 28) | (3u << 20) | (2u << 16) | (6u << 8) | 13u;
}

static void i2c_wait_idle(void)
{
    uint32_t t0 = HAL_GetTick();
    while ((I2C1->ISR & I2C_ISR_BUSY) && HAL_GetTick() - t0 < 5)
        ;
}

static void i2c_set_timing(uint32_t t)
{
    i2c_wait_idle();
    I2C1->CR1 &= ~I2C_CR1_PE;
    while (I2C1->CR1 & I2C_CR1_PE)
        ;
    I2C1->TIMINGR = t;
    I2C1->CR1 |= I2C_CR1_PE;
}

static uint32_t timer_clk_hz(void)
{
    // APB1 timers run at 2 x PCLK1 when the APB1 prescaler is not 1
    const uint32_t p = HAL_RCC_GetPCLK1Freq();
    if (p < 1000000u)
        return 108000000u; // not expected: the clock tree of this firmware
    return ((RCC->CFGR & RCC_CFGR_PPRE1) == RCC_CFGR_PPRE1_DIV1) ? p : 2 * p;
}

//==============================================================================
//                                 Interrupt
//==============================================================================
void TIM7_IRQHandler(void)
{
    TIM7->SR = 0;
    const int k = (s_k + 1) % s_npts;
    s_k = k;
    if (I2C1->ISR & I2C_ISR_BUSY)
    { // the last write is not over: this point is skipped
        s_busy++;
        return;
    }
    I2C1->ICR = I2C_ICR_STOPCF | I2C_ICR_NACKCF | I2C_ICR_BERRCF | I2C_ICR_ARLOCF;

    const int off = s_off[k];
    const int n = s_am ? 2 : 7 - off; // register address + data
    DMA1_Stream6->CR &= ~DMA_SxCR_EN;
    while (DMA1_Stream6->CR & DMA_SxCR_EN)
        ;
    DMA1->HIFCR = DMA_HIFCR_CTCIF6 | DMA_HIFCR_CHTIF6 | DMA_HIFCR_CTEIF6 | DMA_HIFCR_CDMEIF6 | DMA_HIFCR_CFEIF6;
    DMA1_Stream6->M0AR = (uint32_t)&s_tx[k][off];
    DMA1_Stream6->NDTR = n;
    DMA1_Stream6->CR |= DMA_SxCR_EN;
    I2C1->CR2 = (s_addr & 0xFE) | ((uint32_t)n << 16) | I2C_CR2_AUTOEND | I2C_CR2_START;
    s_sent++;
}

//==============================================================================
//                                 API
//==============================================================================
// I2C1 at 400 kHz with DMA, TIM7 sending point after point
static void start_hw(int npts)
{
    // I2C1 at 400 kHz, TX by DMA1 stream 6 channel 1
    s_timingr = I2C1->TIMINGR;
    i2c_set_timing(timing_400k());
    __HAL_RCC_DMA1_CLK_ENABLE();
    DMA1_Stream6->CR = 0;
    while (DMA1_Stream6->CR & DMA_SxCR_EN)
        ;
    DMA1_Stream6->CR = DMA_SxCR_CHSEL_0 | DMA_SxCR_PL_0 | DMA_SxCR_MINC | DMA_SxCR_DIR_0; // ch 1, byte, mem -> I2C
    DMA1_Stream6->FCR = 0;
    DMA1_Stream6->PAR = (uint32_t)&I2C1->TXDR;
    I2C1->CR1 |= I2C_CR1_TXDMAEN;

    // TIM7 at npts * FMOD
    __HAL_RCC_TIM7_CLK_ENABLE();
    TIM7->CR1 = 0;
    TIM7->PSC = 0;
    TIM7->ARR = timer_clk_hz() / (npts * FMOD) - 1;
    TIM7->EGR = TIM_EGR_UG;
    TIM7->SR = 0;
    TIM7->DIER = TIM_DIER_UIE;
    s_npts = npts;
    s_k = npts - 1;
    s_sent = s_busy = 0;
    s_sent_t0 = HAL_GetTick();
    s_sent_n0 = 0;
    s_ups = 0;
    HAL_NVIC_SetPriority(TIM7_IRQn, 6, 0);
    HAL_NVIC_EnableIRQ(TIM7_IRQn);
    s_running = 1;
    TIM7->CR1 = TIM_CR1_CEN;
}

// Output multisynth (base register 42 for CLK0, 58 for CLK2) to divider d, R_DIV kept
static void set_ms(uint8_t base, double d)
{
    const uint32_t c = 1048575u;
    uint32_t a = (uint32_t)d;
    uint32_t b = (uint32_t)((d - a) * c + 0.5);
    if (b >= c)
        a++, b = 0;
    const uint32_t p1 = 128 * a + (128 * b) / c - 512;
    const uint32_t p2 = 128 * b - c * ((128 * b) / c);
    const uint8_t rdiv = CAMERA_IO_Read(s_addr, base + 2) & 0x70;
    uint8_t r[8] = {(c >> 8) & 0xFF, c & 0xFF, rdiv | ((p1 >> 16) & 0x03), (p1 >> 8) & 0xFF, p1 & 0xFF,
                    ((c >> 12) & 0xF0) | ((p2 >> 16) & 0x0F), (p2 >> 8) & 0xFF, p2 & 0xFF};
    CAMERA_IO_WriteBulk(s_addr, base, r, 8);
}

int FMMOD_Start(uint32_t fhz, uint32_t dev_hz)
{
    if (s_running)
        FMMOD_Stop();
    if (fhz == 0)
        return 0;
    s_addr = (uint8_t)CFG_GetParam(CFG_PARAM_SI5351_BUS_BASE_ADDR);

    // PLLA as the generator set it
    uint8_t r[8];
    for (int i = 0; i < 8; i++)
        r[i] = CAMERA_IO_Read(s_addr, REG_PLLA + i);
    const uint32_t p3 = ((uint32_t)(r[5] & 0xF0) << 12) | ((uint32_t)r[0] << 8) | r[1];
    const uint32_t p1 = ((uint32_t)(r[2] & 0x03) << 16) | ((uint32_t)r[3] << 8) | r[4];
    const uint32_t p2 = ((uint32_t)(r[5] & 0x0F) << 16) | ((uint32_t)r[6] << 8) | r[7];
    if (p3 == 0 || p1 < 1536) // no answer, or a ratio below 15: not a set PLL
        return 0;
    double R = ((double)p1 + 512.0 + (double)p2 / p3) / 128.0;

    // The fundamental of the Si5351 (the generator uses the 3rd / 5th / 7th harmonic up high)
    const uint32_t h = GEN_Harmonic(fhz);
    const double ffund = (double)(fhz / h);

    // P1 swing (in 1/128 of R) of the deviation
    const double zoh = sin(M_PI / NPTS) / (M_PI / NPTS); // the steps lower the 1 kHz part
    double swing = 128.0 * R * dev_hz / fhz / zoh;

    // Below 112.5 MHz the output divider is fractional and the PLL sits at 900 MHz,
    // where P1 = 4096 = 0x1000: every swing down would change one more register.
    // Move the PLL to the middle of a 256 block of P1 and divide the output to match.
    if (ffund < 112500000.0 && swing < 120.0)
    {
        const double fx = (double)((int)CFG_GetParam(CFG_PARAM_SI5351_XTAL_FREQ) + (int)CFG_GetParam(CFG_PARAM_SI5351_CORR));
        const double fpll = fx * R; // the output divider is fpll / ffund
        const double dtot = fpll / ffund;
        uint32_t best = 0;
        double bestd = 1e9;
        const uint32_t base = p1 & ~0xFFu;
        for (int m = -2; m <= 1; m++)
        { // block centres near the present P1, inside the VCO range
            const int32_t pc = (int32_t)base + 256 * m + 128;
            const double Rc = (pc + 512) / 128.0;
            if (pc < 0 || fx * Rc < SI5351_VCO_MIN_HZ || fx * Rc > SI5351_VCO_MAX_HZ)
                continue;
            if (fabs(Rc - R) < bestd)
                bestd = fabs(Rc - R), best = (uint32_t)pc;
        }
        if (best)
        {
            const double Rn = (best + 512) / 128.0;
            const double dms = dtot * Rn / R; // same output frequency; R_DIV stays
            const uint8_t rd = (CAMERA_IO_Read(s_addr, 44) >> 4) & 7;
            const double d = dms / (1 << rd);
            if (d > 8.0 && d < 2048.0)
            {
                set_ms(42, d); // CLK0
                set_ms(58, d); // CLK2, the same frequency
                R = Rn;
                swing = 128.0 * R * dev_hz / fhz / zoh;
            }
        }
    }

    // carrier and deviation in units of N = P1 * C + P2
    const double n0 = (128.0 * R - 512.0) * C_FM;
    const double dn = swing * C_FM;
    if (n0 - dn < 0.0 || n0 + dn > (double)0x3FFFF * C_FM)
        return 0;
    regs_of((uint32_t)(n0 + 0.5), s_center);

    // the points; every write starts at the first register that changes at all
    uint8_t pt[NPTS][6];
    for (int k = 0; k < NPTS; k++)
        regs_of((uint32_t)(n0 + dn * sin(2.0 * M_PI * (k + 0.5) / NPTS) + 0.5), pt[k]);
    int off = 5;
    for (int k = 0; k < NPTS; k++)
        for (int i = 0; i < off; i++)
            if (pt[k][i] != s_center[i])
            {
                off = i;
                break;
            }
    for (int k = 0; k < NPTS; k++)
    {
        s_off[k] = off;
        memcpy(&s_tx[k][1], pt[k], 6);
        s_tx[k][off] = 28 + off; // register address just before the data
    }

    // PLLA with P3 = C_FM, at the carrier (still the HAL, 100 kHz), then a PLL reset
    uint8_t full[8] = {(C_FM >> 8) & 0xFF, C_FM & 0xFF, s_center[0], s_center[1], s_center[2], s_center[3], s_center[4], s_center[5]};
    CAMERA_IO_WriteBulk(s_addr, REG_PLLA, full, 8);
    uint8_t rst = 0x20; // PLLA reset
    CAMERA_IO_WriteBulk(s_addr, 177, &rst, 1);

    s_am = 0;
    start_hw(NPTS);
    return 1;
}

void FMMOD_Stop(void)
{
    if (!s_running)
        return;
    TIM7->CR1 = 0;
    HAL_NVIC_DisableIRQ(TIM7_IRQn);
    TIM7->DIER = 0;
    i2c_wait_idle();
    DMA1_Stream6->CR &= ~DMA_SxCR_EN;
    while (DMA1_Stream6->CR & DMA_SxCR_EN)
        ;
    I2C1->CR1 &= ~I2C_CR1_TXDMAEN;
    I2C1->ICR = I2C_ICR_STOPCF | I2C_ICR_NACKCF | I2C_ICR_BERRCF | I2C_ICR_ARLOCF;
    i2c_set_timing(s_timingr);
    s_running = 0;
    if (s_am)
        CAMERA_IO_WriteBulk(s_addr, 3, &s_oe, 1); // outputs on, as before
    else
        CAMERA_IO_WriteBulk(s_addr, 28, s_center, 6); // back on the carrier
}

int FMMOD_Running(void)
{
    return s_running && !s_am;
}

uint32_t FMMOD_UpdatesPerSec(void)
{
    const uint32_t now = HAL_GetTick();
    if (now - s_sent_t0 >= 1000)
    {
        const uint32_t n = s_sent;
        s_ups = (uint32_t)((uint64_t)(n - s_sent_n0) * 1000u / (now - s_sent_t0));
        s_sent_n0 = n;
        s_sent_t0 = now;
    }
    return s_ups;
}

//==============================================================================
//                                 AM
//==============================================================================
// AM 100 % with a 1 kHz square, as the original AM of the generator, but by the
// timer: register 3 (output enable) is written 2000 times a second, CLK0 and
// CLK2 on, off, on ... The LO (CLK1) stays on. One write is 3 bytes, 70 us.
int AMMOD_Start(void)
{
    if (s_running)
        FMMOD_Stop();
    s_addr = (uint8_t)CFG_GetParam(CFG_PARAM_SI5351_BUS_BASE_ADDR);
    s_oe = CAMERA_IO_Read(s_addr, 3);
    if (s_oe & 0x05) // CLK0 or CLK2 not on: the generator is not set, or no answer
        return 0;
    s_tx[0][0] = 3;
    s_tx[0][1] = s_oe;        // on
    s_tx[1][0] = 3;
    s_tx[1][1] = s_oe | 0x05; // CLK0 and CLK2 off
    s_off[0] = s_off[1] = 0;
    s_am = 1;
    start_hw(2);
    return 1;
}

int AMMOD_Running(void)
{
    return s_running && s_am;
}
