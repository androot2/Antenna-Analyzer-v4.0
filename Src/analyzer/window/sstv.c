/*
 *   SSTV Robot36 receiver using the on-board MEMS microphones of the
 *   STM32F746G-Discovery (WM8994 codec, DMIC input, SAI2 + DMA).
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 *
 *   Signal chain (one sample at a time, about 16 kHz):
 *     mic L+R -> mix down by 1700 Hz (complex) -> low pass FIR ->
 *     phase difference of consecutive samples = instantaneous frequency.
 *   The frequency track is kept in a ring buffer. On it run:
 *     - a VIS detector (1900 Hz leader, 1200 Hz start bit, 8 bits of 30 ms,
 *       1100 Hz = 1, 1300 Hz = 0, even parity, 1200 Hz stop bit),
 *     - a sync detector (1200 Hz pulses of 9 ms),
 *     - a line decoder locked to the syncs with a small PLL (so a slightly
 *       wrong sample rate on either side does not slant the picture).
 *   A picture also starts without VIS, after three syncs 150 ms apart.
 *
 *   Robot36 line (150 ms): sync 1200 Hz 9 ms, porch 1500 Hz 3 ms,
 *   Y 88 ms, separator 4.5 ms (1500 Hz: R-Y follows, 2300 Hz: B-Y follows),
 *   porch 1900 Hz 1.5 ms, chroma 44 ms. 320 x 240 pixels, 1500..2300 Hz
 *   maps to 0..255. Even lines carry R-Y, odd lines B-Y (4:2:0).
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>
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
#include "ff.h"
#include "sstv.h"
#include "net.h"

extern SAI_HandleTypeDef haudio_in_sai;
extern uint32_t BackGrColor;
extern uint32_t TextColor;
extern void SetColours(void);

//==============================================================================
//                                 Constants
//==============================================================================
// Real SAI sample rate for I2S_AUDIOFREQ_16K: PLLI2S 344 MHz / 7 = 49.142857
// MHz, MCKDIV = 6 (HAL rounding), FS = 49.142857 MHz / (6 * 512) = 15997.02 Hz
#define FS 15997.02f
#define MS(x) ((float)(x) * (FS / 1000.0f)) // milliseconds -> samples

#define PERIOD_NOM ((double)MS(150.0f)) // Robot36 line period, samples

#define DMA_HW 49152u // DMA ring, halfwords (2 per sample frame): 1.5 s
#define FR_SIZE 8192u // frequency ring, samples (power of two): 0.5 s
#define FR_MASK (FR_SIZE - 1u)
#define MA_LEN 16     // moving average for sync / VIS detection
#define MA_DELAY 7.5f // its delay, samples

#define NTAPS 33           // low pass FIR length
#define F_CENTER 1700.0f   // mixer frequency, Hz
#define F_CUTOFF 1000.0f   // low pass cut-off, Hz

#define IMG_W 320
#define IMG_H 240
#define IMG_X 0
#define IMG_Y 0

#define MISS_MAX 20 // lines without sync before the picture is given up

// Right panel
#define PX 326
#define PW 150
#define BTN_H 36
#define BTN_CLEAR_Y 150
#define BTN_SAVE_Y 192
#define BTN_EXIT_Y 234

#define IMG_BG LCD_BLACK

//==============================================================================
//                                 Buffers
//==============================================================================
// SDRAM is not cacheable (MPU), so the DMA buffer needs no cache maintenance.
static uint16_t __attribute__((section(".user_sdram"), aligned(32))) s_dma[DMA_HW];
static float __attribute__((section(".user_sdram"), aligned(32))) s_fr[FR_SIZE];
static uint32_t __attribute__((section(".user_sdram"), aligned(32))) s_img[IMG_H][IMG_W];

//==============================================================================
//                                 State
//==============================================================================
enum
{
    ST_IDLE,
    ST_RX
};

// demodulator
static float s_taps[NTAPS];
static float s_hi[2 * NTAPS], s_hq[2 * NTAPS];
static int s_hpos;
static float s_nco_c, s_nco_s, s_rot_c, s_rot_s;
static float s_pi, s_pq;
static float s_fsum;
static uint32_t s_n; // index of the next sample

// level meter
static float s_lvl_acc;
static uint32_t s_lvl_cnt;

// sync detector
static int s_in_sync;
static uint32_t s_sync_start;
static double s_h1, s_h2; // last two sync centres (idle)

// VIS detector
static uint32_t s_lead_run;
static int s_lead_valid;
static uint32_t s_lead_seen;
static float s_prev_favg;
static int s_vis_pending;
static uint32_t s_vis_t0;

// picture
static int s_state;
static double s_center; // centre of the current line's sync, samples
static double s_period; // line period, samples
static uint32_t s_trigger;
static int s_line;
static int s_line_synced;
static int s_miss;
static double s_out_d;
static int s_out_cnt;
static int s_even_row;
static int s_have_pic;

static uint8_t s_lum[IMG_W], s_chr[IMG_W];
static uint8_t s_yeven[IMG_W], s_u[IMG_W], s_v[IMG_W];

// UI
static int s_orient;
static char s_msg[48];
static int s_msg_dirty;
static char s_note[64];
static int s_note_dirty;

//==============================================================================
//                               Helpers
//==============================================================================
static void set_msg(const char *m)
{
    strncpy(s_msg, m, sizeof(s_msg) - 1);
    s_msg[sizeof(s_msg) - 1] = 0;
    s_msg_dirty = 1;
}

static void set_note(const char *m)
{
    strncpy(s_note, m, sizeof(s_note) - 1);
    s_note[sizeof(s_note) - 1] = 0;
    s_note_dirty = 1;
}

static inline uint8_t f2u8(float f)
{
    float v = (f - 1500.0f) * (255.0f / 800.0f) + 0.5f;
    if (v < 0.0f)
        return 0;
    if (v > 255.0f)
        return 255;
    return (uint8_t)v;
}

static inline uint8_t clamp8(int v)
{
    return v < 0 ? 0 : (v > 255 ? 255 : (uint8_t)v);
}

// Mean of the frequency track over [base + t0, base + t1) samples
static float fr_avg(uint32_t base, float t0, float t1)
{
    int32_t i0 = (int32_t)(t0 + 0.5f);
    int32_t i1 = (int32_t)(t1 + 0.5f);
    if (i1 <= i0)
        i1 = i0 + 1;
    float s = 0.0f;
    for (int32_t i = i0; i < i1; i++)
        s += s_fr[(base + (uint32_t)i) & FR_MASK];
    return s / (float)(i1 - i0);
}

static uint32_t dma_write_pos(void)
{
    uint32_t ndtr = __HAL_DMA_GET_COUNTER(haudio_in_sai.hdmarx);
    uint32_t pos = (DMA_HW - ndtr) & ~1u;
    if (pos >= DMA_HW)
        pos = 0;
    return pos;
}

//==============================================================================
//                               Drawing
//==============================================================================
// Copy one picture row from s_img to the screen
static void blit_row(int row)
{
    uint32_t *fb = LCD_BeginRaw();
    const uint32_t *src = s_img[row];
    int ly = IMG_Y + row;

    if (!s_orient)
    {
        memcpy(&fb[ly * 480 + IMG_X], src, IMG_W * sizeof(uint32_t));
        LCD_EndRaw(IMG_X, ly, IMG_X + IMG_W - 1, ly);
    }
    else
    {
        int py = 271 - ly;
        uint32_t *p = &fb[py * 480 + (479 - IMG_X)];
        for (int x = 0; x < IMG_W; x++)
            *p-- = src[x];
        LCD_EndRaw(479 - IMG_X - (IMG_W - 1), py, 479 - IMG_X, py);
    }
}

// YCbCr (BT.601, studio range) -> ARGB, store and show one row
static void render_row(int row, const uint8_t *y, const uint8_t *u, const uint8_t *v)
{
    if (row < 0 || row >= IMG_H)
        return;
    uint32_t *dst = s_img[row];
    for (int x = 0; x < IMG_W; x++)
    {
        int c = 298 * ((int)y[x] - 16);
        int d = (int)u[x] - 128;
        int e = (int)v[x] - 128;
        uint8_t r = clamp8((c + 409 * e + 128) >> 8);
        uint8_t g = clamp8((c - 100 * d - 208 * e + 128) >> 8);
        uint8_t b = clamp8((c + 516 * d + 128) >> 8);
        dst[x] = 0xFF000000ul | ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
    }
    blit_row(row);
}

static void clear_picture(void)
{
    memset(s_img, 0, sizeof(s_img));
    LCD_FillRect(LCD_MakePoint(IMG_X, IMG_Y), LCD_MakePoint(IMG_X + IMG_W - 1, IMG_Y + IMG_H - 1), IMG_BG);
    s_have_pic = 0;
}

static void draw_button(int y, const char *txt)
{
    UI_Button_t b = {.x = PX, .y = y, .w = PW, .h = BTN_H, .label = txt, .flags = UI_F_CENTER};
    UI_DrawButton(&b, 0);
}

static void draw_static(void)
{
    LCD_FillAll(BackGrColor);
    LCD_FillRect(LCD_MakePoint(IMG_X, IMG_Y), LCD_MakePoint(IMG_X + IMG_W - 1, IMG_Y + IMG_H - 1), IMG_BG);
    FONT_Write(FONT_FRANBIG, TextColor, BackGrColor, PX, 2, "Robot36");
    draw_button(BTN_CLEAR_Y, "CLEAR");
    draw_button(BTN_SAVE_Y, "SAVE BMP");
    draw_button(BTN_EXIT_Y, "EXIT");
}

static void line_text(int x, int y, int x2, LCDColor fg, const char *txt)
{
    int h = FONT_GetHeight(FONT_FRAN);
    LCD_FillRect(LCD_MakePoint(x, y), LCD_MakePoint(x2, y + h - 1), BackGrColor);
    FONT_Write(FONT_FRAN, fg, BackGrColor, x, y, txt);
}

static void draw_status(void)
{
    char str[48];

    if (s_msg_dirty)
    {
        line_text(PX, 40, 479, CurvColor, s_msg);
        s_msg_dirty = 0;
    }
    if (s_note_dirty)
    {
        line_text(4, IMG_Y + IMG_H + 8, IMG_X + IMG_W - 1, TextColor, s_note);
        s_note_dirty = 0;
    }

    if (s_state == ST_RX)
        sprintf(str, "Line %3d / %d", s_line, IMG_H);
    else
        sprintf(str, "Line   - / %d", IMG_H);
    line_text(PX, 60, 479, TextColor, str);

    float lvl = (s_lvl_cnt != 0) ? s_lvl_acc / (float)s_lvl_cnt : 0.0f;
    float db = 10.0f * log10f(lvl + 1e-12f) + 3.0f; // 0 dB = full scale sine
    s_lvl_acc = 0.0f;
    s_lvl_cnt = 0;

    float favg = s_fsum / (float)MA_LEN;
    if (db > -60.0f)
        sprintf(str, "Tone %4d Hz", (int)(favg + 0.5f));
    else
        sprintf(str, "Tone  ---- Hz");
    line_text(PX, 80, 479, TextColor, str);

    // Level bar, -60 .. 0 dBFS
    int len = (int)((db + 60.0f) * (PW - 2) / 60.0f);
    if (len < 0)
        len = 0;
    if (len > PW - 2)
        len = PW - 2;
    LCDColor bar = db > -3.0f ? UI_WARN : (db > -50.0f ? UI_GOOD : LCD_RGB(40, 100, 55));
    LCD_Rectangle(LCD_MakePoint(PX, 102), LCD_MakePoint(PX + PW - 1, 114), UI_EDGE);
    if (len > 0)
        LCD_FillRect(LCD_MakePoint(PX + 1, 103), LCD_MakePoint(PX + len, 113), bar);
    if (len < PW - 2)
        LCD_FillRect(LCD_MakePoint(PX + 1 + len, 103), LCD_MakePoint(PX + PW - 2, 113), LCD_BLACK);

    sprintf(str, "Level %4d dB", (int)(db < -99.0f ? -99.0f : db));
    line_text(PX, 120, 479, TextColor, str);
}

//==============================================================================
//                          Picture reception
//==============================================================================
static void set_trigger(void)
{
    double t = s_center - (double)MS(4.5f) + s_period + (double)MS(2.0f);
    s_trigger = (uint32_t)(t + 0.5);
}

static void start_rx(double center, int from_vis)
{
    clear_picture();
    s_state = ST_RX;
    s_center = center;
    s_period = PERIOD_NOM;
    s_line = 0;
    s_line_synced = !from_vis; // a free-running start begins on a real sync
    s_miss = 0;
    s_out_cnt = 0;
    s_even_row = -10;
    memset(s_u, 128, sizeof(s_u));
    memset(s_v, 128, sizeof(s_v));
    set_trigger();
    set_msg(from_vis ? "Receiving (VIS)" : "Receiving");
}

static void end_rx(const char *msg)
{
    s_state = ST_IDLE;
    s_h1 = s_h2 = -1e9;
    set_msg(msg);
}

static void decode_line(void)
{
    double ls = s_center - (double)MS(4.5f); // start of the sync pulse
    uint32_t base = (uint32_t)ls;
    float fr = (float)(ls - (double)base);
    float k = (float)(s_period / PERIOD_NOM);
    float t, step;

    t = fr + MS(12.0f) * k;
    step = MS(88.0f) * k / IMG_W;
    for (int x = 0; x < IMG_W; x++)
        s_lum[x] = f2u8(fr_avg(base, t + x * step, t + (x + 1) * step));

    float sep = fr_avg(base, fr + MS(100.5f) * k, fr + MS(104.0f) * k);

    // The low pass filter smears the next sync pulse into the end of the
    // chroma scan: stop reading 0.4 ms before it
    t = fr + MS(106.0f) * k;
    step = MS(44.0f) * k / IMG_W;
    float cmax = fr + MS(149.6f) * k;
    for (int x = 0; x < IMG_W; x++)
    {
        float a = t + x * step, b = t + (x + 1) * step;
        if (b > cmax)
            b = cmax;
        if (a > cmax - 2.0f)
            a = cmax - 2.0f;
        s_chr[x] = f2u8(fr_avg(base, a, b));
    }

    int row = s_line;
    if (sep < 1900.0f)
    { // R-Y line
        memcpy(s_yeven, s_lum, IMG_W);
        memcpy(s_v, s_chr, IMG_W);
        s_even_row = row;
        render_row(row, s_lum, s_u, s_v);
    }
    else
    { // B-Y line: completes the pair
        memcpy(s_u, s_chr, IMG_W);
        if (s_even_row == row - 1)
            render_row(row - 1, s_yeven, s_u, s_v);
        render_row(row, s_lum, s_u, s_v);
    }
    s_have_pic = 1;
    LCD_Present();
    TOUCH_KeepAwake(); // keep the screen on

    if (s_line_synced)
        s_miss = 0;
    else
        s_miss++;
    s_line_synced = 0;
    s_line++;
    s_center += s_period;
    set_trigger();

    if (s_line >= IMG_H)
        end_rx("Picture complete");
    else if (s_miss >= MISS_MAX)
        end_rx("Signal lost");
}

// A sync pulse has been found, centred at sample c
static void on_sync(double c)
{
    if (s_state == ST_RX)
    {
        double d = c - s_center;
        double tol = (s_line == 0) ? (double)MS(10.0f) : (double)MS(3.0f);
        if (fabs(d) <= tol)
        {
            if (s_line == 0)
                s_center = c;
            else
            {
                s_center += 0.5 * d;
                s_period += 0.02 * d;
                if (s_period < PERIOD_NOM * 0.99)
                    s_period = PERIOD_NOM * 0.99;
                if (s_period > PERIOD_NOM * 1.01)
                    s_period = PERIOD_NOM * 1.01;
            }
            set_trigger();
            s_line_synced = 1;
            s_out_cnt = 0;
        }
        else if (fabs(d) < s_period * 0.45)
        { // off the expected position: re-lock when it repeats
            if (s_out_cnt && fabs(d - s_out_d) < (double)MS(1.0f))
            {
                if (++s_out_cnt >= 3)
                {
                    s_center = c;
                    set_trigger();
                    s_line_synced = 1;
                    s_out_cnt = 0;
                }
            }
            else
            {
                s_out_d = d;
                s_out_cnt = 1;
            }
        }
        return;
    }

    // Idle: three syncs 150 ms apart start a picture without VIS
    double tol = (double)MS(1.5f);
    if (fabs((c - s_h1) - PERIOD_NOM) < tol && fabs((s_h1 - s_h2) - PERIOD_NOM) < tol)
        start_rx(c, 0);
    else
    {
        s_h2 = s_h1;
        s_h1 = c;
    }
}

static int in_band(float f, float lo, float hi)
{
    return f >= lo && f <= hi;
}

// The 300 ms VIS code that started at sample t0 is now in the ring buffer
static void check_vis(uint32_t t0)
{
    if (!in_band(fr_avg(t0, MS(5), MS(25)), 1120.0f, 1280.0f))
        return; // no start bit
    int code = 0, ones = 0;
    for (int b = 0; b < 8; b++)
    {
        float f = fr_avg(t0, MS(30 * (b + 1) + 5), MS(30 * (b + 2) - 5));
        if (!in_band(f, 1000.0f, 1400.0f))
            return;
        if (f < 1200.0f)
        {
            ones++;
            if (b < 7)
                code |= 1 << b;
        }
    }
    if (ones & 1)
        return; // even parity
    if (!in_band(fr_avg(t0, MS(275), MS(295)), 1120.0f, 1280.0f))
        return; // no stop bit

    if (code == 8)
        start_rx((double)t0 + (double)MS(300.0f) + (double)MS(4.5f), 1);
    else
    {
        char str[40];
        sprintf(str, "VIS %d: not Robot36", code);
        if (s_state == ST_RX)
            s_state = ST_IDLE;
        set_msg(str);
    }
}

//==============================================================================
//                              Demodulator
//==============================================================================
static void demod_init(void)
{
    // Windowed-sinc low pass (Hamming), unity DC gain
    float fc = F_CUTOFF / FS, sum = 0.0f;
    for (int i = 0; i < NTAPS; i++)
    {
        int m = i - (NTAPS - 1) / 2;
        float h = (m == 0) ? 2.0f * fc : sinf(2.0f * (float)M_PI * fc * m) / ((float)M_PI * m);
        h *= 0.54f - 0.46f * cosf(2.0f * (float)M_PI * i / (NTAPS - 1));
        s_taps[i] = h;
        sum += h;
    }
    for (int i = 0; i < NTAPS; i++)
        s_taps[i] /= sum;

    memset(s_hi, 0, sizeof(s_hi));
    memset(s_hq, 0, sizeof(s_hq));
    s_hpos = 0;
    s_nco_c = 1.0f;
    s_nco_s = 0.0f;
    s_rot_c = cosf(2.0f * (float)M_PI * F_CENTER / FS);
    s_rot_s = sinf(2.0f * (float)M_PI * F_CENTER / FS);
    s_pi = s_pq = 0.0f;
    for (uint32_t i = 0; i < FR_SIZE; i++)
        s_fr[i] = F_CENTER;
    s_fsum = F_CENTER * MA_LEN;
    s_n = 0;
}

static void detectors_reset(void)
{
    s_in_sync = 0;
    s_h1 = s_h2 = -1e9;
    s_lead_run = 0;
    s_lead_valid = 0;
    s_prev_favg = F_CENTER;
    s_vis_pending = 0;
}

static void process_sample(float x)
{
    s_lvl_acc += x * x;
    s_lvl_cnt++;

    // Mix down: x * exp(-j w n)
    float bi = x * s_nco_c;
    float bq = -x * s_nco_s;
    float nc = s_nco_c * s_rot_c - s_nco_s * s_rot_s;
    float ns = s_nco_s * s_rot_c + s_nco_c * s_rot_s;
    if ((s_n & 255u) == 0)
    {
        float g = 1.5f - 0.5f * (nc * nc + ns * ns);
        nc *= g;
        ns *= g;
    }
    s_nco_c = nc;
    s_nco_s = ns;

    // Low pass (doubled history, no modulo in the loop)
    if (++s_hpos == NTAPS)
        s_hpos = 0;
    s_hi[s_hpos] = s_hi[s_hpos + NTAPS] = bi;
    s_hq[s_hpos] = s_hq[s_hpos + NTAPS] = bq;
    const float *hi = &s_hi[s_hpos + 1];
    const float *hq = &s_hq[s_hpos + 1];
    float fi = 0.0f, fq = 0.0f;
    for (int k = 0; k < NTAPS; k++)
    {
        fi += s_taps[k] * hi[k];
        fq += s_taps[k] * hq[k];
    }

    // Instantaneous frequency
    float re = fi * s_pi + fq * s_pq;
    float im = fq * s_pi - fi * s_pq;
    s_pi = fi;
    s_pq = fq;
    float f = F_CENTER + atan2f(im, re) * (FS / (2.0f * (float)M_PI));
    if (f < 1000.0f)
        f = 1000.0f;
    if (f > 2500.0f)
        f = 2500.0f;

    uint32_t n = s_n;
    s_fr[n & FR_MASK] = f;
    s_fsum += f - s_fr[(n - MA_LEN) & FR_MASK];
    if ((n & 4095u) == 0)
    { // remove rounding drift of the running sum
        float s = 0.0f;
        for (uint32_t i = 0; i < MA_LEN; i++)
            s += s_fr[(n - i) & FR_MASK];
        s_fsum = s;
    }
    float favg = s_fsum / (float)MA_LEN; // centred at n - MA_DELAY

    // Sync pulses: 1200 Hz, 5..14 ms. The timing comes from the rising edge
    // only (always 1200 -> 1500 Hz, crossing its midpoint 1350 Hz); the
    // falling edge depends on the chroma value before it.
    if (!s_in_sync)
    {
        if (favg < 1320.0f)
        {
            s_in_sync = 1;
            s_sync_start = n;
        }
    }
    else if (favg > 1350.0f)
    {
        s_in_sync = 0;
        uint32_t len = n - s_sync_start;
        if (len >= (uint32_t)MS(5) && len <= (uint32_t)MS(14))
            on_sync((double)n - MA_DELAY - (double)MS(4.5f));
    }

    // VIS: 1900 Hz leader, then a falling edge starts the start bit
    if (fabsf(favg - 1900.0f) < 100.0f)
    {
        if (++s_lead_run >= (uint32_t)MS(150))
        {
            s_lead_valid = 1;
            s_lead_seen = n;
        }
    }
    else
        s_lead_run = 0;

    if (!s_vis_pending && s_lead_valid && s_prev_favg >= 1550.0f && favg < 1550.0f &&
        (n - s_lead_seen) < (uint32_t)MS(20))
    {
        s_vis_pending = 1;
        s_vis_t0 = n - 8u; // n - MA_DELAY, rounded
    }
    s_prev_favg = favg;

    if (s_vis_pending && (int32_t)(n - (s_vis_t0 + (uint32_t)MS(300) + 4u)) >= 0)
    {
        s_vis_pending = 0;
        s_lead_valid = 0;
        check_vis(s_vis_t0);
    }

    // Line decoding
    if (s_state == ST_RX && (int32_t)(n - s_trigger) >= 0)
        decode_line();

    s_n = n + 1;
}

//==============================================================================
//                               Save picture
//==============================================================================
static void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void save_bmp(void)
{
    static const char *dir = "/aa/sstv";
    static uint8_t row[IMG_W * 3];
    char path[40];
    FILINFO finfo;
    FIL fo;
    UINT bw;
    FRESULT res;
    int num;

    if (!s_have_pic)
    {
        set_note("Nothing to save yet");
        return;
    }

    f_mkdir("/aa");
    res = f_mkdir(dir);
    if (res != FR_OK && res != FR_EXIST)
    {
        WARNINGF("Save failed", "Cannot create %s\n(error %d). Is the SD card inserted?", dir, (int)res);
        s_note_dirty = 1;
        return;
    }
    for (num = 1; num <= 999; num++)
    {
        sprintf(path, "%s/rob%03d.bmp", dir, num);
        if (f_stat(path, &finfo) != FR_OK)
            break;
    }
    if (num > 999)
    {
        WARNING("Save failed", "/aa/sstv is full (999 pictures).");
        return;
    }

    res = f_open(&fo, path, FA_WRITE | FA_CREATE_ALWAYS);
    if (res != FR_OK)
    {
        WARNINGF("Save failed", "Cannot open %s\n(error %d)", path, (int)res);
        return;
    }

    uint8_t hdr[54];
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 'B';
    hdr[1] = 'M';
    put_le32(&hdr[2], 54 + sizeof(row) * IMG_H);
    put_le32(&hdr[10], 54);
    put_le32(&hdr[14], 40);
    put_le32(&hdr[18], IMG_W);
    put_le32(&hdr[22], IMG_H); // bottom-up
    hdr[26] = 1;
    hdr[28] = 24;
    put_le32(&hdr[34], sizeof(row) * IMG_H);
    put_le32(&hdr[38], 2835); // 72 dpi
    put_le32(&hdr[42], 2835);

    res = f_write(&fo, hdr, sizeof(hdr), &bw);
    for (int y = IMG_H - 1; y >= 0 && res == FR_OK && bw != 0; y--)
    {
        for (int x = 0; x < IMG_W; x++)
        {
            uint32_t p = s_img[y][x];
            row[x * 3 + 0] = (uint8_t)p;         // B
            row[x * 3 + 1] = (uint8_t)(p >> 8);  // G
            row[x * 3 + 2] = (uint8_t)(p >> 16); // R
        }
        res = f_write(&fo, row, sizeof(row), &bw);
        if (bw != sizeof(row))
            bw = 0;
    }
    FRESULT cres = f_close(&fo);
    if (res != FR_OK || bw == 0 || cres != FR_OK)
    {
        WARNINGF("Save failed", "Writing %s failed\n(error %d)", path, (int)(res != FR_OK ? res : cres));
        return;
    }

    char str[64];
    sprintf(str, "Saved %s", path);
    set_note(str);
}

//==============================================================================
//                               Window
//==============================================================================
static int hit_button(LCDPoint pt, int y)
{
    return pt.x >= PX && pt.x < PX + PW && pt.y >= y && pt.y < y + BTN_H;
}

void SSTV_Proc(void)
{
    TOUCH_WaitRelease();

    SetColours();
    s_orient = LCD_Get_Orientation() ? 1 : 0;
    draw_static();

    demod_init();
    detectors_reset();
    s_state = ST_IDLE;
    s_have_pic = 0;
    s_lvl_acc = 0.0f;
    s_lvl_cnt = 0;
    memset(s_img, 0, sizeof(s_img));
    set_msg("Waiting for signal");
    set_note("Hold the analyzer close to the speaker");

    memset(s_dma, 0, sizeof(s_dma));
    if (BSP_AUDIO_IN_Init(INPUT_DEVICE_DIGITAL_MICROPHONE_2, 100, I2S_AUDIOFREQ_16K) != AUDIO_OK ||
        BSP_AUDIO_IN_Record(s_dma, DMA_HW) != AUDIO_OK)
    {
        WARNING_HOME("Audio codec error", "The microphone could not be started.");
        DSP_Init();
        return;
    }

    uint32_t rd = 0;
    uint32_t last_service = HAL_GetTick();
    uint32_t last_status = 0;
    uint32_t last_touch = 0;
    int was_pressed = 1;

    for (;;)
    {
        uint32_t now = HAL_GetTick();

        // The DMA ring holds 1.5 s. After a longer stall (SD card, warning
        // popup) its contents are unusable: start over from the write position.
        if (now - last_service > 1200)
        {
            rd = dma_write_pos();
            detectors_reset();
            if (s_state == ST_RX)
                end_rx("Interrupted");
        }
        last_service = now;

        uint32_t wr = dma_write_pos();
        int budget = 4096; // keep the UI responsive while catching up
        while (rd != wr && budget-- > 0)
        {
            float x = ((float)(int16_t)s_dma[rd] + (float)(int16_t)s_dma[rd + 1]) * (1.0f / 65536.0f);
            process_sample(x);
            rd += 2;
            if (rd >= DMA_HW)
                rd = 0;
        }

        now = HAL_GetTick();
        if (now - last_status >= 250)
        {
            last_status = now;
            draw_status();
        }

        if (now - last_touch >= 40)
        {
            last_touch = now;
            LCDPoint pt;
            int pressed = TOUCH_Poll(&pt);
            if (pressed && !was_pressed)
            {
                if (hit_button(pt, BTN_EXIT_Y))
                {
                    TRACK_Beep(1);
                    break;
                }
                else if (hit_button(pt, BTN_CLEAR_Y))
                {
                    TRACK_Beep(1);
                    if (s_state == ST_RX)
                        s_state = ST_IDLE;
                    detectors_reset();
                    clear_picture();
                    set_msg("Waiting for signal");
                    set_note("");
                }
                else if (hit_button(pt, BTN_SAVE_Y))
                {
                    TRACK_Beep(1);
                    save_bmp();
                }
            }
            was_pressed = pressed;
        }

        NET_Poll(); // web screen view, every pass: the DMA is never idle here (1.5 s ring)
        if (rd == dma_write_pos())
            HAL_Delay(1);
    }

    BSP_AUDIO_IN_Stop(CODEC_PDWN_SW);
    TOUCH_WaitRelease();
    TOUCH_KeepAwake();
    GEN_SetMeasurementFreq(0);
    DSP_Init(); // back to the line input for measurements
}
