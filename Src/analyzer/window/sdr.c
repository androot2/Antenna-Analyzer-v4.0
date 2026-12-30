/*
 *   SDR receiver: spectrum and waterfall of 24 kHz around the tuned frequency
 *   and AM / USB / LSB / CW / narrow FM sound in the headphones.
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 *
 *   The receiver of the measurements is used with the generator off: the mixer
 *   gives |f - LO| to the codec (48 kHz). LO = f - 12 kHz, so the tuned
 *   frequency lies at 12 kHz = fs / 4, in the middle of the picture.
 *   There is one LO phase only: a signal 24 kHz lower (f - 24 kHz) is heard and
 *   seen mirrored as well, and so are the odd harmonics of the LO.
 *
 *   Sound: x * exp(-j pi n / 2) -> FIR, 48 -> 12 kHz -> complex band pass of the
 *   mode -> detector -> AGC -> 12 -> 48 kHz with the same FIR.
 *   FM needs more band width: FIR, 48 -> 24 kHz -> phase step per sample ->
 *   12 kHz -> 300..3000 Hz -> de-emphasis, with a squelch in place of the AGC.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "stm32f7xx_hal.h"
#include "stm32746g_discovery_audio.h"
#include "LCD.h"
#include "font.h"
#include "touch.h"
#include "ui.h"
#include "config.h"
#include "dsp.h"
#include "gen.h"
#include "crash.h"
#include "panvswr2.h"
#include "panfreq.h"
#include "audiofft.h"
#include "sound.h"
#include "net.h"
#include "sdr.h"

extern SAI_HandleTypeDef haudio_in_sai;
extern void GEN_SetLOFreq(uint32_t frqu1);

#define PIf 3.14159265f
#define FS 48000.0f
#define FIF 12000u     // FS / 4
#define HZ_PX 50       // Hz per column: 24 kHz / 480
#define HOP 4096       // samples per waterfall line, 85 ms
// Full scale of the codec = +12.5 dBm at S1, so the spectrum is in dBm: the scale of FIND SIGNAL
// (raw_to_mv in spectr.c: 0.0288 mV per LSB of the amplitude)
#define FULL_SCALE 4.217f

//==============================================================================
//                                 Receiver
//==============================================================================
enum { M_AM, M_USB, M_LSB, M_CW, M_FM, M_COUNT };
static const char *const s_mode_txt[M_COUNT] = {"AM", "USB", "LSB", "CW", "FM"};
static const int16_t s_pass[M_COUNT][2] = {{-4000, 4000}, {300, 2700}, {-2700, -300}, {-250, 250}, {-6000, 6000}}; // Hz from the tuned frequency
#define CW_PITCH 700.0f
#define AGC_MIN 2e-3f

#define N1 48  // FIR at 48 kHz (decimation and interpolation), a multiple of 4
#define N2 129 // band pass at 12 kHz
static float s_hfm[N1]; // FM channel, +-7 kHz: 12.5 and 25 kHz spacing
static float s_h1[N1], s_h2r[N2], s_h2i[N2];
static float s_x1[2][2 * N1]; // delay lines, written twice so that the last N samples are always in one piece
static float s_x2[2][2 * N2];
static float s_x3[2 * (N1 / 4)];
static int s_p1, s_p2, s_p3, s_n; // positions, sample number modulo 4
static float s_env, s_dc, s_cwph;
static float s_fmr, s_fmi, s_fmd; // FM: last sample, sum of the phase steps
static float s_m1, s_m2, s_sq, s_de; // mean of |z| and |z|^2, squelch gain, de-emphasis
static int s_open;                 // squelch
static int s_sql = 3;              // its level 0..5, 0 = always open
static const float s_sqth[6] = {0.0f, 0.85f, 0.88f, 0.92f, 0.95f, 0.975f}; // opens above, closes 0.04 lower
static int s_mode = M_AM, s_vol = 2;

static void low_pass(float *h, int n, float fc) // fc: cut-off / sample rate, Hamming window, gain 1
{
    float sum = 0;
    for (int i = 0; i < n; i++)
    {
        const float t = i - 0.5f * (n - 1), a = 2 * PIf * fc * t;
        h[i] = (fabsf(t) < 1e-3f ? 1.0f : sinf(a) / a) * (0.54f - 0.46f * cosf(2 * PIf * i / (n - 1)));
        sum += h[i];
    }
    for (int i = 0; i < n; i++)
        h[i] /= sum;
}

static void rx_mode(int mode)
{
    const float lo = mode == M_FM ? 300 : s_pass[mode][0], hi = mode == M_FM ? 3000 : s_pass[mode][1]; // FM: the sound
    s_mode = mode;
    low_pass(s_h1, N1, 5500.0f / FS);
    low_pass(s_hfm, N1, 7000.0f / FS);
    low_pass(s_h2r, N2, 0.5f * (hi - lo) / (FS / 4));
    for (int i = 0; i < N2; i++)
    { // shifted to the middle of the pass band
        const float a = 2 * PIf * 0.5f * (hi + lo) / (FS / 4) * (i - 0.5f * (N2 - 1));
        s_h2i[i] = s_h2r[i] * sinf(a);
        s_h2r[i] *= cosf(a);
    }
}

static void rx_reset(void)
{
    memset(s_x1, 0, sizeof(s_x1));
    memset(s_x2, 0, sizeof(s_x2));
    memset(s_x3, 0, sizeof(s_x3));
    s_p1 = s_p2 = s_p3 = s_n = 0;
    s_env = s_dc = s_cwph = 0;
    s_fmr = s_fmi = s_fmd = s_m1 = s_m2 = s_sq = s_de = 0;
    s_open = 0;
}

// The last N1 samples through h
static void fir1(const float *h, float *re, float *im)
{
    const float *a = &s_x1[0][s_p1], *b = &s_x1[1][s_p1]; // the oldest first; h is symmetrical
    float r = 0, i = 0;
    for (int k = 0; k < N1; k++)
    {
        r += a[k] * h[k];
        i += b[k] * h[k];
    }
    *re = r;
    *im = i;
}

// FM, 24 kHz: the phase step since the last sample is the frequency
static void fm_step(void)
{
    float r, i;
    fir1(s_hfm, &r, &i);
    s_fmd += atan2f(i * s_fmr - r * s_fmi, r * s_fmr + i * s_fmi);
    s_fmr = r;
    s_fmi = i;
    // squelch: the amplitude of an FM signal is constant, that of noise is not.
    // mean(|z|)^2 / mean(|z|^2): noise 0.79, signal 1, whatever the level. 40 ms
    const float p = r * r + i * i;
    s_m1 += (sqrtf(p) - s_m1) * 0.001f;
    s_m2 += (p - s_m2) * 0.001f;
    s_open = s_m1 * s_m1 >= (s_sqth[s_sql] - (s_open ? 0.04f : 0.0f)) * s_m2;
}

// One sample at 48 kHz. Every 4th call gives 4 samples of sound in out[], returns their number
static int rx_sample(float x, int16_t *out)
{
    static const int8_t cr[4] = {1, 0, -1, 0}, ci[4] = {0, -1, 0, 1};
    s_x1[0][s_p1] = s_x1[0][s_p1 + N1] = x * cr[s_n];
    s_x1[1][s_p1] = s_x1[1][s_p1 + N1] = x * ci[s_n];
    if (++s_p1 >= N1)
        s_p1 = 0;
    s_n = (s_n + 1) & 3;
    if (s_mode == M_FM && (s_n & 1) == 0)
        fm_step();
    if (s_n != 0)
        return 0;

    float re, im;
    if (s_mode == M_FM)
    {
        re = s_fmd;
        im = s_fmd = 0;
    }
    else
        fir1(s_h1, &re, &im);
    s_x2[0][s_p2] = s_x2[0][s_p2 + N2] = re;
    s_x2[1][s_p2] = s_x2[1][s_p2 + N2] = im;
    if (++s_p2 >= N2)
        s_p2 = 0;

    re = im = 0;
    const float *a = &s_x2[0][s_p2], *b = &s_x2[1][s_p2];
    for (int i = 0; i < N2; i++)
    { // h[N2 - 1 - i] = conj(h[i])
        re += a[i] * s_h2r[i] + b[i] * s_h2i[i];
        im += b[i] * s_h2r[i] - a[i] * s_h2i[i];
    }

    // AGC: at once down, slowly (0.5 s) up
    const float mag = sqrtf(re * re + im * im);
    s_env = mag > s_env ? mag : s_env * (1.0f - 1.0f / 6000.0f);
    // AGC_MIN: about the noise of the input measured on the device (-67 dBm per column). Without a
    // station the noise stays quiet; at full volume it leaked from the headphones back into the input
    const float g = 1.0f / (s_env + AGC_MIN);
    float y;
    if (s_mode == M_FM)
    { // radios lift the high tones by 6 dB / octave: a low pass at 300 Hz undoes it
        s_de += (re - s_de) * 0.145f;
        s_sq += ((s_open ? 1.0f : 0.0f) - s_sq) * 0.01f; // 8 ms, no click
        y = s_de * 4.0f * s_sq;                          // 2.5 kHz deviation at 1 kHz: about 0.7
        y = y > 1.0f ? 1.0f : (y < -1.0f ? -1.0f : y);
    }
    else if (s_mode == M_AM)
    {
        s_dc += (mag * g - s_dc) * 0.02f; // the carrier, 40 Hz
        y = mag * g - s_dc;
    }
    else if (s_mode == M_CW)
    {
        y = (re * cosf(s_cwph) - im * sinf(s_cwph)) * g;
        s_cwph += 2 * PIf * CW_PITCH / (FS / 4);
        if (s_cwph > 2 * PIf)
            s_cwph -= 2 * PIf;
    }
    else
        y = re * g;

    static const float vol[5] = {0.0f, 0.02f, 0.05f, 0.1f, 0.16f}; // 0.3 and more: distorted on the device
    const int n3 = N1 / 4;
    s_x3[s_p3] = s_x3[s_p3 + n3] = y * vol[s_vol] * 32767.0f;
    if (++s_p3 >= n3)
        s_p3 = 0;
    for (int p = 0; p < 4; p++)
    {
        float v = 0;
        for (int i = 0; i < n3; i++)
            v += s_x3[s_p3 + i] * s_h1[4 * (n3 - 1 - i) + p];
        v *= 4.0f;
        out[p] = (int16_t)(v > 32000.0f ? 32000.0f : (v < -32000.0f ? -32000.0f : v));
    }
    return 4;
}

//==============================================================================
//                                 Window
//==============================================================================
enum { B_EXIT, B_DOWN, B_FREQ, B_UP, B_MODE, B_VOL, B_SQ, B_COUNT };
static UI_Button_t s_b[B_COUNT];
static uint32_t s_f; // tuned frequency, Hz
static uint32_t s_chg; // time of the last change not saved yet, 0 = saved

static void save_f(void)
{
    s_chg = 0;
    if (CFG_GetParam(CFG_PARAM_SDR_F) == s_f)
        return;
    CFG_SetParam(CFG_PARAM_SDR_F, s_f);
    CFG_Flush();
}
static int s_over;   // the codec is overloaded

static void draw_top(void)
{
    static char f[20], v[8], q[8];
    const uint8_t fl = UI_F_CENTER | UI_F_SMALL;
    snprintf(f, sizeof f, "%lu.%03lu.%02lu", (unsigned long)(s_f / 1000000), (unsigned long)(s_f / 1000 % 1000), (unsigned long)(s_f / 10 % 100));
    snprintf(v, sizeof v, s_vol ? "VOL %d" : "MUTE", s_vol);
    s_b[B_EXIT] = (UI_Button_t){.x = 2, .y = 2, .w = 58, .h = 34, .label = "EXIT", .flags = fl};
    s_b[B_DOWN] = (UI_Button_t){.x = 64, .y = 2, .w = 38, .h = 34, .label = "-", .flags = UI_F_CENTER};
    s_b[B_FREQ] = (UI_Button_t){.x = 106, .y = 2, .w = 122, .h = 34, .label = f, .flags = UI_F_CENTER};
    s_b[B_UP] = (UI_Button_t){.x = 232, .y = 2, .w = 38, .h = 34, .label = "+", .flags = UI_F_CENTER};
    s_b[B_MODE] = (UI_Button_t){.x = 274, .y = 2, .w = 50, .h = 34, .label = s_mode_txt[s_mode], .flags = fl};
    s_b[B_VOL] = (UI_Button_t){.x = 328, .y = 2, .w = 58, .h = 34, .label = v, .flags = fl};
    s_b[B_SQ] = (UI_Button_t){.flags = UI_F_OFF};
    if (s_mode == M_FM)
    { // room for the squelch
        static const int16_t x[B_COUNT] = {2, 64, 100, 206, 242, 340, 290}, w[B_COUNT] = {58, 32, 102, 32, 44, 46, 46};
        snprintf(q, sizeof q, "SQ %d", s_sql);
        s_b[B_SQ] = (UI_Button_t){.y = 2, .h = 34, .label = q, .style = s_sql ? UI_SELECTED : UI_NORMAL, .flags = fl};
        s_b[B_FREQ].flags = fl;
        for (int i = 0; i < B_COUNT; i++)
        {
            s_b[i].x = x[i];
            s_b[i].w = w[i];
        }
    }
    LCD_BeginFrame();
    LCD_FillRect(LCD_MakePoint(0, 0), LCD_MakePoint(387, SPEC_Y - 1), UI_BG);
    UI_DrawButtons(s_b, B_COUNT);

    // axis: a label every 3 kHz, the pass band of the mode as a bar
    LCD_FillRect(LCD_MakePoint(0, SPEC_AX_Y), LCD_MakePoint(479, SPEC_AX_Y + 15), UI_BG);
    for (int i = 1; i < 8; i++)
    {
        char s[16];
        const uint32_t k = (s_f + i * 3000 - FIF + 50) / 100; // 100 Hz
        snprintf(s, sizeof s, "%lu.%04lu", (unsigned long)(k / 10000), (unsigned long)(k % 10000));
        const int w = FONT_GetStrPixelWidth(FONT_FRAN, s);
        FONT_Write(FONT_FRAN, i == 4 ? UI_ACC : UI_SUB, 0, i * 60 - w / 2, SPEC_AX_Y, s);
    }
    LCD_FillRect(LCD_MakePoint(240 + s_pass[s_mode][0] / HZ_PX, SPEC_AX_Y), LCD_MakePoint(240 + s_pass[s_mode][1] / HZ_PX, SPEC_AX_Y + 1), UI_ACC);
    LCD_EndFrame();
}

static void draw_level(void)
{
    char s[16];
    const float lv = SPEC_Level((float)FIF + s_pass[s_mode][0], (float)FIF + s_pass[s_mode][1]);
    LCD_FillRect(LCD_MakePoint(388, 0), LCD_MakePoint(479, SPEC_Y - 1), UI_BG);
    snprintf(s, sizeof s, "%.0f dBm", lv);
    UI_Text(FONT_FRAN, 392, 2, s, UI_ACC);
    if (s_over)
        UI_Text(FONT_FRAN, 392, 19, "OVERLOAD", UI_WARN);
    else
    {
        snprintf(s, sizeof s, "noise %.0f", SPEC_Floor());
        UI_Text(FONT_FRAN, 392, 19, s, UI_SUB);
    }
    s_over = 0;
}

static void tune(int32_t df)
{
    const int32_t f = (int32_t)s_f + df;
    if (f < (int32_t)BAND_FMIN || f > (int32_t)CFG_GetParam(CFG_PARAM_BAND_FMAX))
        return;
    s_f = f;
    s_chg = HAL_GetTick() | 1;
    GEN_SetLOFreq(s_f - FIF);
    SPEC_Shift(df / HZ_PX);
    draw_top();
}

void SDR_Proc(void)
{
    TOUCH_WaitRelease();
    s_f = CFG_GetParam(CFG_PARAM_SDR_F);
    if (s_f < BAND_FMIN || s_f > CFG_GetParam(CFG_PARAM_BAND_FMAX))
        s_f = CFG_GetParam(CFG_PARAM_MEAS_F); // never used yet
    SPEC_Start(FS, FS / 2, 80.0f, HOP);
    rx_mode(s_mode);
    rx_reset();
    s_over = 0;
    LCD_BeginFrame();
    LCD_FillAll(UI_BG);
    draw_top();
    SPEC_Draw();
    LCD_EndFrame();

    GEN_SetMeasurementFreq(0); // F0 and S2 off, only the LO runs
    GEN_SetLOFreq(s_f - FIF);
    SND_StreamStart();
    // the receiver restarts at a frame sync: the first word is the left slot (as in DSP_SampleBuf)
    __HAL_SAI_DISABLE(&haudio_in_sai);
    const uint32_t t0 = HAL_GetTick();
    while ((haudio_in_sai.Instance->CR1 & SAI_xCR1_SAIEN) && HAL_GetTick() - t0 < 3)
        ;
    haudio_in_sai.Instance->CR2 |= SAI_xCR2_FFLUSH;
    __HAL_SAI_CLEAR_FLAG(&haudio_in_sai, SAI_FLAG_OVRUDR | SAI_FLAG_AFSDET | SAI_FLAG_LFSDET | SAI_FLAG_WCKCFG);
    memset(SPEC_dma, 0, SPEC_DMA * sizeof(uint16_t));
    BSP_AUDIO_IN_Record(SPEC_dma, SPEC_DMA);

    uint32_t rd = SPEC_DmaPos(), last_service = HAL_GetTick(), last_touch = 0, repeat = 0;
    int line = 0, held = -1; // held: button under the finger, B_COUNT = elsewhere, -1 = no finger

    for (;;)
    {
        uint32_t now = HAL_GetTick();
        if (now - last_service > 400) // the ring holds 512 ms
        {
            rd = SPEC_DmaPos();
            SPEC_Reset();
            rx_reset();
        }
        last_service = now;

        const uint32_t wr = SPEC_DmaPos();
        int16_t snd[256];
        int n = 0;
        while (rd != wr)
        {
            const int16_t v = (int16_t)SPEC_dma[rd]; // channel 0, as in FIND SIGNAL
            if (v > 32000 || v < -32000)
                s_over = 1;
            const float x = v * (1.0f / 32768.0f);
            line |= SPEC_Sample(x * FULL_SCALE);
            n += rx_sample(x, &snd[n]);
            if (n == 256)
            {
                SND_StreamWrite(snd, n);
                n = 0;
            }
            rd += 2;
            if (rd >= SPEC_DMA)
                rd = 0;
        }
        SND_StreamWrite(snd, n);

        if (line)
        {
            line = 0;
            LCD_BeginFrame();
            SPEC_Draw();
            LCD_VLine(LCD_MakePoint(240, SPEC_Y), SPEC_AX_Y - SPEC_Y, UI_ACC); // tuned frequency
            draw_level();
            LCD_EndFrame();
        }

        const int step = s_mode == M_FM ? 12500 : 100; // FM: channel spacing
        now = HAL_GetTick();
        if (now - last_touch >= 30)
        {
            last_touch = now;
            LCDPoint pt;
            if (!TOUCH_Poll(&pt))
            {
                held = -1;
                if (s_chg && now - s_chg > 3000)
                    save_f(); // not only on EXIT: the power may go off here. Shorter than the sound kept ahead
            }
            else if (held < 0)
            { // a new touch. The release is not awaited: the sound goes on
                TOUCH_KeepAwake();
                const int i = UI_HitHeld(s_b, B_COUNT, pt);
                held = i < 0 ? B_COUNT : i;
                repeat = now + 400;
                if (i == B_EXIT)
                    break;
                if (i == B_DOWN || i == B_UP)
                    tune(i == B_UP ? step : -step);
                else if (i == B_MODE)
                {
                    rx_mode((s_mode + 1) % M_COUNT);
                    draw_top();
                }
                else if (i == B_VOL)
                {
                    s_vol = (s_vol + 1) % 5;
                    draw_top();
                }
                else if (i == B_SQ)
                {
                    s_sql = (s_sql + 1) % 6;
                    draw_top();
                }
                else if (i == B_FREQ)
                {
                    SND_StreamStop();
                    uint32_t khz = s_f / 1000;
                    if (PanFreqWindow(&khz, NULL, false) && khz != 0)
                    {
                        s_f = khz * 1000;
                        save_f();
                        GEN_SetLOFreq(s_f - FIF);
                        SPEC_Shift(480); // nothing of the old frequency stays
                    }
                    TOUCH_WaitRelease();
                    LCD_BeginFrame();
                    LCD_FillAll(UI_BG);
                    draw_top();
                    SPEC_Draw();
                    LCD_EndFrame();
                    SND_StreamStart();
                    rd = SPEC_DmaPos();
                    SPEC_Reset();
                    rx_reset();
                    last_service = HAL_GetTick();
                }
                else if (i < 0 && pt.y >= SPEC_Y)
                    tune(((int)pt.x - 240) * HZ_PX); // the touched signal moves to the middle
            }
            else if ((held == B_DOWN || held == B_UP) && (int32_t)(now - repeat) >= 0)
            {
                repeat = now + 90;
                tune(held == B_UP ? step : -step);
            }
        }

        NET_Poll(); // web screen view
        if (rd == SPEC_DmaPos())
            HAL_Delay(1);
    }

    SND_StreamStop();
    BSP_AUDIO_IN_Stop(CODEC_PDWN_SW);
    TOUCH_WaitRelease();
    TOUCH_KeepAwake();
    save_f();
    GEN_SetMeasurementFreq(0);
    DSP_Init(); // the codec as the measurements need it
}
