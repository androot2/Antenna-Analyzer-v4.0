/*
 *   SSTV receiver using the on-board MEMS microphones of the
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
 *     - a sync detector (1200 Hz pulses, their length depends on the mode),
 *     - a line decoder locked to the syncs with a small PLL (so a slightly
 *       wrong sample rate on either side does not slant the picture).
 *   A picture also starts without VIS, after three syncs at the line period of
 *   one of the modes.
 *
 *   The modes are in the table s_modes, timing from the "Dayton Paper"
 *   (JL Barber N7CXI, Proposal for SSTV Mode Specifications, 2000).
 *   1500..2300 Hz maps to 0..255. Robot36: even lines carry R-Y, odd lines B-Y.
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
#include "sound.h"
#include "sdram_heap.h"
#include "wframe.h"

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

#define DMA_HW 49152u // DMA ring, halfwords (2 per sample frame): 1.5 s
#define FR_SIZE 32768u // frequency ring, samples (power of two): 2 s, the longest line is 1.05 s
#define FR_MASK (FR_SIZE - 1u)
#define MA_LEN 16     // moving average for sync / VIS detection
#define MA_DELAY 7.5f // its delay, samples

#define NTAPS 33           // low pass FIR length
#define F_CENTER 1700.0f   // mixer frequency, Hz
#define F_CUTOFF 1000.0f   // low pass cut-off, Hz

#define MAX_W 800 // largest picture (PD290)
#define MAX_H 616
#define IMG_W 320 // on the screen, larger pictures are scaled down
#define IMG_H 256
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
//                                  Modes
//==============================================================================
typedef struct
{
    const char *name;
    uint8_t vis;
    uint16_t w, h;
    // Scans of a line in the order they are sent. R G B, or Y, V = R-Y, U = B-Y, y = Y of the
    // next row, C = V or U, told by the separator before it (Robot36)
    const char *ch;
    float sync, period; // ms
    float len1, len;    // the first scan, the other ones
    float start[4];     // of the scans, from the end of the sync pulse
} MODE_t;

#define MARTIN(t) "GBR", 4.862f, 4.862f + 4 * 0.572f + 3 * (t), t, t, {0.572f, 2 * 0.572f + (t), 3 * 0.572f + 2 * (t)}
#define SCOTTIE(t) "GBR", 9.0f, 13.5f + 3 * (t), t, t, {-10.5f - 2 * (t), -9.0f - (t), 1.5f} // sync before the red scan
#define PD(t) "YVUy", 20.0f, 22.08f + 4 * (t), t, t, {2.08f, 2.08f + (t), 2.08f + 2 * (t), 2.08f + 3 * (t)}
#define PASOKON(s, p, t) "RGB", s, (s) + 4 * (p) + 3 * (t), t, t, {p, 2 * (p) + (t), 3 * (p) + 2 * (t)}

static const MODE_t s_modes[] = {
    {"Robot36", 8, 320, 240, "YC", 9.0f, 150.0f, 88.0f, 44.0f, {3.0f, 97.0f}},
    {"Robot72", 12, 320, 240, "YVU", 9.0f, 300.0f, 138.0f, 69.0f, {3.0f, 147.0f, 222.0f}},
    {"Martin M1", 44, 320, 256, MARTIN(146.432f)},
    {"Martin M2", 40, 320, 256, MARTIN(73.216f)},
    {"Scottie S1", 60, 320, 256, SCOTTIE(138.24f)},
    {"Scottie S2", 56, 320, 256, SCOTTIE(88.064f)},
    {"Scottie DX", 76, 320, 256, SCOTTIE(345.6f)},
    {"PD50", 93, 320, 256, PD(91.52f)},
    {"PD90", 99, 320, 256, PD(170.24f)},
    {"PD120", 95, 640, 496, PD(121.6f)},
    {"PD160", 98, 512, 400, PD(195.584f)},
    {"PD180", 96, 640, 496, PD(183.04f)},
    {"PD240", 97, 640, 496, PD(244.48f)},
    {"PD290", 94, 800, 616, PD(228.8f)},
    {"SC2-180", 55, 320, 256, "RGB", 5.5225f, 711.0225f, 235.0f, 235.0f, {0.5f, 235.5f, 470.5f}},
    {"Pasokon P3", 113, 640, 496, PASOKON(5.208f, 1.042f, 133.333f)},
    {"Pasokon P5", 114, 640, 496, PASOKON(7.813f, 1.563f, 200.0f)},
    {"Pasokon P7", 115, 640, 496, PASOKON(10.417f, 2.083f, 266.666f)},
};
#define NMODES (sizeof(s_modes) / sizeof(s_modes[0]))

//==============================================================================
//                                 Buffers
//==============================================================================
// SDRAM is not cacheable (MPU), so the DMA buffer needs no cache maintenance.
static uint16_t __attribute__((section(".user_sdram"), aligned(32))) s_dma[DMA_HW];
static float __attribute__((section(".user_sdram"), aligned(32))) s_fr[FR_SIZE];
static uint8_t *s_img; // w x h pixels of the mode, B G R; from the SDRAM heap while the window is open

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
static double s_h1, s_h2; // ends of the last two syncs (idle)

// VIS detector
static uint32_t s_lead_run;
static int s_lead_valid;
static uint32_t s_lead_seen;
static float s_prev_favg;
static int s_vis_pending;
static uint32_t s_vis_t0;

// picture
static int s_state;
static const MODE_t *s_m = &s_modes[0];
static double s_center; // end of the current line's sync, samples
static double s_period; // line period, samples
static uint32_t s_trigger;
static int s_line; // next picture row
static int s_line_synced;
static int s_miss;
static double s_out_d;
static int s_out_cnt;
static int s_even_row;
static int s_have_pic;

static uint8_t s_scan[4][MAX_W];
static uint8_t s_yeven[MAX_W], s_u[MAX_W], s_v[MAX_W];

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
    const uint8_t *src = s_img + row * s_m->w * 3;
    int ly = IMG_Y + row * IMG_W / s_m->w;
    int x0 = s_orient ? 479 - IMG_X - (IMG_W - 1) : IMG_X;
    int py = s_orient ? 271 - ly : ly;

    for (int x = 0; x < IMG_W; x++)
    {
        const uint8_t *p = src + x * s_m->w / IMG_W * 3;
        fb[py * 480 + x0 + (s_orient ? IMG_W - 1 - x : x)] = 0xFF000000ul | ((uint32_t)p[2] << 16) | ((uint32_t)p[1] << 8) | p[0];
    }
    LCD_EndRaw(x0, py, x0 + IMG_W - 1, py);
}

// Store and show one row. yuv: YCbCr (BT.601, studio range), otherwise R, G, B
static void render_row(int row, int yuv, const uint8_t *y, const uint8_t *u, const uint8_t *v)
{
    if (row < 0 || row >= s_m->h)
        return;
    uint8_t *dst = s_img + row * s_m->w * 3;
    for (int x = 0; x < s_m->w; x++, dst += 3)
    {
        if (!yuv)
        {
            dst[2] = y[x];
            dst[1] = u[x];
            dst[0] = v[x];
            continue;
        }
        int c = 298 * ((int)y[x] - 16);
        int d = (int)u[x] - 128;
        int e = (int)v[x] - 128;
        dst[2] = clamp8((c + 409 * e + 128) >> 8);
        dst[1] = clamp8((c - 100 * d - 208 * e + 128) >> 8);
        dst[0] = clamp8((c + 516 * d + 128) >> 8);
    }
    blit_row(row);
}

static void clear_picture(void)
{
    memset(s_img, 0, s_m->w * s_m->h * 3);
    LCD_FillRect(LCD_MakePoint(IMG_X, IMG_Y), LCD_MakePoint(IMG_X + IMG_W - 1, IMG_Y + IMG_H - 1), IMG_BG);
    s_have_pic = 0;
}

static void draw_title(const char *txt)
{
    LCD_FillRect(LCD_MakePoint(PX, 2), LCD_MakePoint(479, 2 + FONT_GetHeight(FONT_FRANBIG) - 1), BackGrColor);
    FONT_Write(FONT_FRANBIG, TextColor, BackGrColor, PX, 2, txt);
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
    draw_title("SSTV");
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
        line_text(4, IMG_Y + IMG_H, IMG_X + IMG_W - 1, TextColor, s_note);
        s_note_dirty = 0;
    }

    if (s_state == ST_RX)
        sprintf(str, "Line %3d / %d", s_line, s_m->h);
    else
        strcpy(str, "Line   -");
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
// Decode when the last scan of the line is in the ring
static void set_trigger(void)
{
    const int last = strlen(s_m->ch) - 1;
    s_trigger = (uint32_t)(s_center + (s_m->start[last] + s_m->len) / s_m->period * s_period + (double)MS(1.0f));
}

// end: end of the sync pulse of the first line
static void start_rx(const MODE_t *m, double end, int from_vis)
{
    s_m = m;
    clear_picture();
    draw_title(m->name);
    s_state = ST_RX;
    s_center = end;
    s_period = (double)MS(m->period);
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
    uint32_t base = (uint32_t)s_center;
    float fr = (float)(s_center - (double)base);
    float k = (float)(s_period / s_m->period); // samples per ms
    const int row = s_line;

    for (int c = 0; s_m->ch[c]; c++)
    {
        const float len = c ? s_m->len : s_m->len1;
        const float t = fr + s_m->start[c] * k, step = len * k / s_m->w;
        // The low pass filter smears a sync pulse that follows into the end of
        // the scan: stop reading 0.4 ms before it
        const float end = t + (len - 0.4f) * k;
        for (int x = 0; x < s_m->w; x++)
        {
            float a = t + x * step, b = a + step;
            if (b > end)
                b = end;
            if (a > end - 2.0f)
                a = end - 2.0f;
            s_scan[c][x] = f2u8(fr_avg(base, a, b));
        }
    }

    if (s_m->ch[1] == 'C')
    { // Robot36
        if (fr_avg(base, fr + 91.5f * k, fr + 95.0f * k) < 1900.0f)
        { // R-Y line
            memcpy(s_yeven, s_scan[0], sizeof(s_yeven));
            memcpy(s_v, s_scan[1], sizeof(s_v));
            s_even_row = row;
        }
        else
        { // B-Y line: completes the pair
            memcpy(s_u, s_scan[1], sizeof(s_u));
            if (s_even_row == row - 1)
                render_row(row - 1, 1, s_yeven, s_u, s_v);
        }
        render_row(row, 1, s_scan[0], s_u, s_v);
    }
    else if (s_m->ch[0] == 'Y')
    {
        render_row(row, 1, s_scan[0], s_scan[2], s_scan[1]);
        if (s_m->ch[3])
            render_row(++s_line, 1, s_scan[3], s_scan[2], s_scan[1]); // PD: two rows a line
    }
    else if (s_m->ch[0] == 'G')
        render_row(row, 0, s_scan[2], s_scan[0], s_scan[1]);
    else
        render_row(row, 0, s_scan[0], s_scan[1], s_scan[2]);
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

    if (s_line >= s_m->h)
        end_rx("Picture complete");
    else if (s_miss >= MISS_MAX)
        end_rx("Signal lost");
}

static int sync_len_ok(const MODE_t *m, float len)
{
    return len > MS(m->sync) * 0.6f && len < MS(m->sync) * 1.5f;
}

// A 1200 Hz pulse of len samples ended at sample c
static void on_sync(double c, float len)
{
    if (s_state == ST_RX)
    {
        if (!sync_len_ok(s_m, len))
            return;
        double d = c - s_center;
        double tol = (s_line == 0) ? (double)MS(10.0f) : fmax((double)MS(3.0f), s_period * 0.005); // long lines drift more
        if (fabs(d) <= tol)
        {
            if (s_line == 0)
                s_center = c;
            else
            {
                s_center += 0.5 * d;
                s_period += 0.02 * d;
                const double nom = (double)MS(s_m->period);
                if (s_period < nom * 0.99)
                    s_period = nom * 0.99;
                if (s_period > nom * 1.01)
                    s_period = nom * 1.01;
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

    // Idle: three syncs at the line period of a mode start a picture without VIS
    for (unsigned i = 0; i < NMODES; i++)
    {
        const MODE_t *m = &s_modes[i];
        const double nom = (double)MS(m->period), tol = (double)MS(1.5f);
        if (sync_len_ok(m, len) && fabs((c - s_h1) - nom) < tol && fabs((s_h1 - s_h2) - nom) < tol)
        {
            start_rx(m, c, 0);
            return;
        }
    }
    s_h2 = s_h1;
    s_h1 = c;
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

    for (unsigned i = 0; i < NMODES; i++)
    {
        const MODE_t *m = &s_modes[i];
        if (code != m->vis)
            continue;
        float first = 300.0f + m->sync;
        if (m->start[0] < 0) // Scottie: an extra sync and a separator, then green and blue before the sync of the line
            first += 1.5f - m->start[0];
        start_rx(m, (double)t0 + (double)MS(first), 1);
        return;
    }
    char str[40];
    sprintf(str, "VIS %d: unknown mode", code);
    if (s_state == ST_RX)
        s_state = ST_IDLE;
    set_msg(str);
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

    // Sync pulses: 1200 Hz, 4.9..20 ms. The timing comes from the rising edge
    // only (always 1200 -> 1500 Hz, crossing its midpoint 1350 Hz); the
    // falling edge depends on the colour value before it.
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
        on_sync((double)n - MA_DELAY, (float)(n - s_sync_start));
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
    static uint8_t row[MAX_W * 3]; // internal RAM for the SD card
    char path[40];
    FILINFO finfo;
    FIL fo;
    UINT bw;
    FRESULT res;
    int num;
    const uint32_t rowlen = s_m->w * 3; // a multiple of 4 in every mode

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
        sprintf(path, "%s/sstv%03d.bmp", dir, num);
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
    put_le32(&hdr[2], 54 + rowlen * s_m->h);
    put_le32(&hdr[10], 54);
    put_le32(&hdr[14], 40);
    put_le32(&hdr[18], s_m->w);
    put_le32(&hdr[22], s_m->h); // bottom-up
    hdr[26] = 1;
    hdr[28] = 24;
    put_le32(&hdr[34], rowlen * s_m->h);
    put_le32(&hdr[38], 2835); // 72 dpi
    put_le32(&hdr[42], 2835);

    res = f_write(&fo, hdr, sizeof(hdr), &bw);
    for (int y = s_m->h - 1; y >= 0 && res == FR_OK && bw != 0; y--)
    {
        memcpy(row, s_img + y * rowlen, rowlen);
        res = f_write(&fo, row, rowlen, &bw);
        if (bw != rowlen)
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
    if (!(pt.x >= PX && pt.x < PX + PW && pt.y >= y && pt.y < y + BTN_H))
        return 0;
    const UI_Button_t b = {.x = PX, .y = y, .w = PW, .h = BTN_H, .flags = UI_F_CENTER}; // as draw_button
    UI_Flash(&b); // pressed look and click
    return 1;
}

void SSTV_Proc(void)
{
    TOUCH_WaitRelease();

    s_img = SDRH_malloc(MAX_W * MAX_H * 3);
    if (!s_img)
    {
        WARNING_HOME("Out of memory", "There is no room for the picture.");
        return;
    }

    SetColours();
    s_orient = LCD_Get_Orientation() ? 1 : 0;
    draw_static();

    demod_init();
    detectors_reset();
    s_state = ST_IDLE;
    s_have_pic = 0;
    s_lvl_acc = 0.0f;
    s_lvl_cnt = 0;
    set_msg("Waiting for signal");
    set_note("Hold the analyzer close to the speaker");

    memset(s_dma, 0, sizeof(s_dma));
    if (!SND_MicStart(s_dma, DMA_HW))
    {
        SDRH_free(s_img);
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
                    break;
                }
                else if (hit_button(pt, BTN_CLEAR_Y))
                {
                    if (s_state == ST_RX)
                        s_state = ST_IDLE;
                    detectors_reset();
                    clear_picture();
                    draw_title("SSTV");
                    set_msg("Waiting for signal");
                    set_note("");
                }
                else if (hit_button(pt, BTN_SAVE_Y))
                {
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
    SDRH_free(s_img);
    TOUCH_WaitRelease();
    TOUCH_KeepAwake();
    GEN_SetMeasurementFreq(0);
    DSP_Init(); // back to the line input for measurements
}

//==============================================================================
//                                 Transmit
//==============================================================================
// The picture (s_img, w x h of the mode) as sound in the headphones, with the timing of s_modes

// Tone t ms after the start of the header; *end = its length
static float head_freq(const MODE_t *m, float t, float *end)
{
    const int extra = m->start[0] < 0; // Scottie: one more sync
    *end = 610 + 300 + (extra ? 9 : 0);
    if (t < 610)
        return t >= 300 && t < 310 ? 1200 : 1900;
    const int b = (int)((t - 610) / 30); // start, 7 bits, parity, stop
    if (b == 0 || b >= 9)
        return 1200;
    int v = b == 8 ? __builtin_popcount(m->vis) & 1 : m->vis >> (b - 1) & 1;
    return v ? 1100 : 1300;
}

static float pixel_freq(const MODE_t *m, char ch, int row, int x)
{
    if (ch == 'y')
        row++;
    if (ch == 'C')
        ch = row & 1 ? 'U' : 'V';
    const uint8_t *p = s_img + (row * m->w + x) * 3;
    const float r = p[2], g = p[1], b = p[0];
    float v;
    switch (ch)
    {
    case 'R': v = r; break;
    case 'G': v = g; break;
    case 'B': v = b; break;
    case 'V': v = 128 + 0.439f * r - 0.368f * g - 0.071f * b; break;
    case 'U': v = 128 - 0.148f * r - 0.291f * g + 0.439f * b; break;
    default: v = 16 + 0.257f * r + 0.504f * g + 0.098f * b;
    }
    return 1500 + v * (800 / 255.0f);
}

// Tone t ms after the start of the line that begins with picture row
static float line_freq(const MODE_t *m, int row, float t)
{
    t -= m->start[0] < 0 ? 1.5f - m->start[0] : m->sync; // from the end of the sync
    if (t >= -m->sync && t < 0)
        return 1200;
    for (int c = 0; m->ch[c]; c++)
    {
        const float len = c ? m->len : m->len1, d = t - m->start[c];
        if (d >= 0 && d < len)
        {
            const int x = (int)(d * m->w / len);
            return pixel_freq(m, m->ch[c], row, x < m->w ? x : m->w - 1);
        }
    }
    if (m->ch[1] == 'C' && t >= 91) // Robot36: which colour follows
        return t >= 95.5f ? 1900 : (row & 1 ? 2300 : 1500);
    return 1500;
}

// Colour bars, grey steps and thin lines
static void test_card(const MODE_t *m)
{
    static const uint32_t bar[8] = {0xEBEBEB, 0xEBEB10, 0x10EBEB, 0x10EB10, 0xEB10EB, 0xEB1010, 0x1010EB, 0x101010};
    for (int y = 0; y < m->h; y++)
        for (int x = 0; x < m->w; x++)
        {
            const int k = x * 8 / m->w, q = y * 8 / m->h, g = 16 + k * 31;
            const uint32_t c = q < 5 ? bar[k] : (q == 5 ? 0x10101ul * g : (q == 6 ? ((x * 80 / m->w) & 1 ? 0xEBEBEB : 0x101010) : 0x10101ul * (16 + x * 219 / m->w)));
            uint8_t *p = s_img + (y * m->w + x) * 3;
            p[0] = (uint8_t)c;
            p[1] = (uint8_t)(c >> 8);
            p[2] = (uint8_t)(c >> 16);
        }
}

// The newest picture of SAVE BMP, scaled to the mode. 0: none
static int load_bmp(const MODE_t *m)
{
    static uint8_t rowb[MAX_W * 3];
    char path[40];
    FILINFO fi;
    FIL fo;
    UINT br;
    uint8_t h[54];
    int num = 0;
    while (num < 999)
    {
        sprintf(path, "/aa/sstv/sstv%03d.bmp", num + 1);
        if (f_stat(path, &fi) != FR_OK)
            break;
        num++;
    }
    if (num == 0)
        return 0;
    sprintf(path, "/aa/sstv/sstv%03d.bmp", num);
    if (f_open(&fo, path, FA_READ) != FR_OK)
        return 0;
    int ok = f_read(&fo, h, sizeof h, &br) == FR_OK && br == sizeof h && h[0] == 'B' && h[1] == 'M' && h[28] == 24;
    const int w = h[18] | h[19] << 8, hh = h[22] | h[23] << 8;
    ok = ok && w > 0 && w <= MAX_W && hh > 0 && hh <= MAX_H && w % 4 == 0;
    int have = -1;
    for (int y = m->h - 1; ok && y >= 0; y--) // the file begins with the bottom row
    {
        const int want = hh - 1 - y * hh / m->h;
        while (ok && have < want)
        {
            ok = f_read(&fo, rowb, w * 3, &br) == FR_OK && br == (UINT)w * 3;
            have++;
        }
        for (int x = 0; ok && x < m->w; x++)
            memcpy(s_img + (y * m->w + x) * 3, rowb + x * w / m->w * 3, 3);
    }
    f_close(&fo);
    return ok;
}

#define TXFS 48000

void SSTV_Tx(void)
{
    static double mode = 2, pic = 0, lev = 50;
    static const char *names[NMODES];
    static const char *const po[2] = {"TEST CARD", "LAST SAVED"};
    const FLD f[] = {{"Mode", &mode, 0, NMODES - 1, 0, names, NMODES}, {"Picture", &pic, 0, 1, 0, po, 2}, {"Level, %", &lev, 1, 100, 0}};
    int run = 0, line = -1; // -1: the header
    double t = 0;           // ms in the line
    float ph = 0;
    uint32_t last = 0;
    for (unsigned i = 0; i < NMODES; i++)
        names[i] = s_modes[i].name;
    s_img = SDRH_malloc(MAX_W * MAX_H * 3);
    if (!s_img)
    {
        WARNING_HOME("Out of memory", "There is no room for the picture.");
        return;
    }
    W_OPEN("SSTV transmit", f, "SEND");
    for (int ev = EV_FLD; ev != EV_EXIT; ev = w_poll())
    {
        const MODE_t *m = &s_modes[(int)mode];
        const int per = m->ch[1] == 'V' && m->ch[3] ? 2 : 1; // PD: two rows a line
        if (ev == EV_FLD || ev == EV_FLD + 1)
        {
            run = 0;
            if (pic && !load_bmp(m))
            {
                pic = 0;
                WARNING("No picture", "SAVE BMP in the SSTV window stores one\non the SD card. The test card is used.");
            }
            if (!pic)
                test_card(m);
        }
        if (ev == EV_ACT)
        {
            run = !run;
            line = -1;
            t = 0;
        }
        if (ev != EV_NONE)
        {
            if (run)
                SND_StreamStart();
            else
                SND_StreamStop();
        }
        for (int left = run ? SND_StreamRoom() : 0; left > 0;)
        {
            int16_t b[256];
            const int n = left > 256 ? 256 : left;
            for (int i = 0; i < n; i++)
            {
                float fr = 1500, len = m->period;
                if (line < 0)
                    fr = head_freq(m, (float)t, &len);
                else if (line < m->h)
                    fr = line_freq(m, line, (float)t);
                ph += fr * (2 * (float)M_PI / TXFS);
                if (ph > 2 * (float)M_PI)
                    ph -= 2 * (float)M_PI;
                b[i] = line < m->h ? (int16_t)(lev * 0.01 * 0.3 * 32767 * sinf(ph)) : 0; // more is distorted in the headphones
                t += 1000.0 / TXFS;
                if (t >= len)
                {
                    t -= len;
                    line = line < 0 ? 0 : line + per;
                }
            }
            SND_StreamWrite(b, n);
            left -= n;
        }
        const int done = run && line >= m->h + per; // the sound kept ahead has been played
        if (ev == EV_NONE && !done && (!run || HAL_GetTick() - last < 300))
            continue;
        last = HAL_GetTick();
        if (done)
        {
            run = 0;
            SND_StreamStop();
        }
        if (ev != EV_NONE || done)
        {
            s_act = run ? "STOP" : "SEND";
            w_frame();
            for (int y = 0; y < 120; y++)
                for (int x = 0; x < 160; x++)
                {
                    const uint8_t *p = s_img + (y * m->h / 120 * m->w + x * m->w / 160) * 3;
                    LCD_SetPixel(LCD_MakePoint(16 + x, 104 + y), LCD_RGB(p[2], p[1], p[0]));
                }
            say(200, 104, UI_TXT, "%d x %d, %.0f s", m->w, m->h, (double)(m->period * m->h / per / 1000));
            say(200, 170, UI_SUB, "Headphone output: to the microphone");
            say(200, 186, UI_SUB, "input of a transmitter, or close to");
            say(200, 202, UI_SUB, "another receiver.");
            say(16, 246, UI_SUB, "Send only on bands and in modes your licence allows.");
            UI_End();
        }
        LCD_FillRect(LCD_MakePoint(200, 128), LCD_MakePoint(460, 150), UI_BG);
        say(200, 130, run ? UI_ACC : UI_SUB, done ? "Sent" : (run ? "Sending, %d %%" : "Off"), line < 0 ? 0 : (line >= m->h ? 100 : line * 100 / m->h));
        LCD_Present();
    }
    SND_StreamStop();
    SDRH_free(s_img);
    w_close();
}
