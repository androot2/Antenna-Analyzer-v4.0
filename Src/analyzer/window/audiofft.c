/*
 *   Audio spectrum (FFT) and waterfall of the on-board MEMS microphones of
 *   the STM32F746G-Discovery (WM8994 codec, DMIC input, SAI2 + DMA).
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 *
 *   About 16 kHz, real FFT of 2048 samples (7.8 Hz per bin) with a Hann
 *   window, a new spectrum every 1024 samples (64 ms). Levels are in dBFS
 *   (a full scale sine = 0 dB). The scale follows the noise floor.
 *
 *   Screen: buttons on top, spectrum, frequency axis, waterfall (newest line
 *   on top). Tap the spectrum: cursor. Tap the waterfall: pause / run.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "stm32f7xx_hal.h"
#include "stm32746g_discovery_audio.h"
#include "arm_math.h"
#include "LCD.h"
#include "font.h"
#include "touch.h"
#include "ui.h"
#include "config.h"
#include "dsp.h"
#include "gen.h"
#include "crash.h"
#include "audiofft.h"
#include "net.h"
#include "sound.h"

extern SAI_HandleTypeDef haudio_in_sai;

//==============================================================================
//                                 Constants
//==============================================================================
// Real SAI sample rate for I2S_AUDIOFREQ_16K, see sstv.c
#define FS 15997.02f
#define DMA_HW SPEC_DMA // 1.5 s

#define NFFT 2048
#define HOP 1024 // microphones
#define NBIN (NFFT / 2)
#define DF (s_fs / NFFT) // Hz per bin

// Layout (landscape)
#define BAR_H 38   // buttons
#define SP_Y SPEC_Y // spectrum
#define SP_H 88
#define AX_Y (SP_Y + SP_H) // frequency axis
#define AX_H 16
#define WF_Y (AX_Y + AX_H) // waterfall
#define WF_H (272 - WF_Y)
#define W 480

//==============================================================================
//                                 Buffers
//==============================================================================
// SDRAM is not cacheable (MPU), so the DMA buffer needs no cache maintenance.
uint16_t __attribute__((section(".user_sdram"), aligned(32))) SPEC_dma[DMA_HW];
#define s_dma SPEC_dma
static uint32_t __attribute__((section(".user_sdram"), aligned(32))) s_wf[WF_H][W];   // waterfall ring
static uint32_t __attribute__((section(".user_sdram"), aligned(32))) s_spimg[SP_H][W]; // spectrum picture
static float __attribute__((section(".user_sdram"), aligned(32))) s_in[NFFT];        // input ring
static float __attribute__((section(".user_sdram"), aligned(32))) s_buf[NFFT];       // FFT in / out

//==============================================================================
//                                 State
//==============================================================================
static arm_rfft_fast_instance_f32 s_fft;
static float s_win[NFFT];
static float s_db[NBIN];      // last spectrum, dBFS
static float s_col[W];        // per column, dBFS
static float s_avg[W];        // averaged
static float s_peak[W];       // peak hold
static int16_t s_c0[W], s_c1[W]; // bins of each column: [c0, c1), or c1 = -1: interpolate at c0 + frac
static float s_cfrac[W];
static uint32_t s_palette[256];

static float s_fs = FS;       // sample rate
static float s_spanHz;        // width of the screen, Hz
static float s_rangeDb;       // height of the spectrum, dB
static int s_hop = HOP;       // samples per spectrum
static int s_pos;            // next sample in s_in
static int s_hopcnt;
static float s_hp_x, s_hp_y; // DC blocker
static int s_head;           // newest waterfall line
static int s_lines;          // lines in the waterfall so far

// settings
static int s_src;              // 0 L+R, 1 mic 1, 2 mic 2
static int s_span = 0;         // index in s_spans
static int s_range = 1;        // index in s_ranges
static int s_avg_on = 1;
static int s_peak_on = 0;
static int s_paused;
static int s_cursor = -1;      // column, -1 none
static float s_floor = -100.0f; // bottom of the scale, dBFS
static float s_floor_shown = -1000.0f;
static int s_orient;

static const float s_spans[4] = {8000.0f, 4000.0f, 2000.0f, 1000.0f};
static const char *const s_span_txt[4] = {"0-8k", "0-4k", "0-2k", "0-1k"};
static const float s_ranges[3] = {40.0f, 60.0f, 80.0f};
static const char *const s_range_txt[3] = {"40 dB", "60 dB", "80 dB"};
static const char *const s_src_txt[3] = {"L+R", "Mic 1", "Mic 2"};

//==============================================================================
//                                 Helpers
//==============================================================================
static uint32_t __attribute__((noinline)) dma_write_pos(void)
{
    uint32_t ndtr = __HAL_DMA_GET_COUNTER(haudio_in_sai.hdmarx);
    uint32_t pos = (DMA_HW - ndtr) & ~1u;
    if (pos >= DMA_HW)
        pos = 0;
    return pos;
}

static uint32_t argb(int r, int g, int b)
{
    return 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

// Black, blue, cyan, green, yellow, red, white
static void make_palette(void)
{
    static const uint8_t k[7][3] = {{0, 0, 0}, {0, 0, 160}, {0, 160, 220}, {0, 200, 60}, {240, 230, 0}, {240, 40, 0}, {255, 255, 255}};
    for (int i = 0; i < 256; i++)
    {
        float t = i * 6.0f / 255.0f;
        int j = (int)t;
        if (j > 5)
            j = 5;
        float f = t - j;
        s_palette[i] = argb((int)(k[j][0] + f * (k[j + 1][0] - k[j][0])),
                            (int)(k[j][1] + f * (k[j + 1][1] - k[j][1])),
                            (int)(k[j][2] + f * (k[j + 1][2] - k[j][2])));
    }
}

// Which bins make each column
static void make_columns(void)
{
    const float span = s_spanHz;
    for (int x = 0; x < W; x++)
    {
        float f0 = x * span / W, f1 = (x + 1) * span / W;
        int b0 = (int)(f0 / DF), b1 = (int)(f1 / DF);
        if (b0 >= NBIN - 1)
            b0 = NBIN - 2;
        if (b1 > NBIN)
            b1 = NBIN;
        if (b1 > b0 + 1)
        { // several bins: the strongest
            s_c0[x] = b0;
            s_c1[x] = b1;
        }
        else
        { // less than one bin: interpolate
            float b = 0.5f * (f0 + f1) / DF;
            s_c0[x] = (int)b;
            if (s_c0[x] >= NBIN - 1)
                s_c0[x] = NBIN - 2;
            s_c1[x] = -1;
            s_cfrac[x] = b - s_c0[x];
        }
        s_peak[x] = -200.0f;
    }
}

static float col_freq(int x)
{
    return (x + 0.5f) * s_spanHz / W;
}

// Copy a picture (rows of W pixels) to the screen, row by row
static void blit_rows(const uint32_t *const *rows, int y, int n)
{
    uint32_t *fb = LCD_BeginRaw();
    for (int r = 0; r < n; r++)
    {
        const uint32_t *src = rows[r];
        if (!s_orient)
            memcpy(&fb[(y + r) * W], src, W * sizeof(uint32_t));
        else
        {
            uint32_t *p = &fb[(271 - y - r) * W + W - 1];
            for (int x = 0; x < W; x++)
                *p-- = src[x];
        }
    }
    if (!s_orient)
        LCD_EndRaw(0, y, W - 1, y + n - 1);
    else
        LCD_EndRaw(0, 271 - (y + n - 1), W - 1, 271 - y);
}

//==============================================================================
//                                 Processing
//==============================================================================
static void reset_input(void)
{
    memset(s_in, 0, sizeof(s_in));
    s_pos = 0;
    s_hopcnt = 0;
    s_hp_x = s_hp_y = 0.0f;
}

// One spectrum from the last NFFT samples
static void do_fft(void)
{
    for (int i = 0; i < NFFT; i++)
        s_buf[i] = s_in[(s_pos + i) & (NFFT - 1)] * s_win[i];
    static float out[NFFT];
    arm_rfft_fast_f32(&s_fft, s_buf, out, 0);

    // amplitude of a sine: |X| * 2 / (N * 0.5) (Hann gain 0.5)
    const float k = 4.0f / NFFT;
    s_db[0] = -200.0f;
    for (int i = 1; i < NBIN; i++)
    {
        float re = out[2 * i], im = out[2 * i + 1];
        float a = sqrtf(re * re + im * im) * k;
        s_db[i] = 20.0f * log10f(a + 1e-9f);
    }

    for (int x = 0; x < W; x++)
    {
        float v;
        if (s_c1[x] < 0)
        {
            int b = s_c0[x];
            v = s_db[b] + s_cfrac[x] * (s_db[b + 1] - s_db[b]);
        }
        else
        {
            v = -200.0f;
            for (int b = s_c0[x]; b < s_c1[x]; b++)
                if (s_db[b] > v)
                    v = s_db[b];
        }
        s_col[x] = v;
        s_avg[x] = s_avg_on ? (s_avg[x] < -150.0f ? v : 0.75f * s_avg[x] + 0.25f * v) : v;
        if (v > s_peak[x])
            s_peak[x] = v;
        else
            s_peak[x] -= 0.3f; // slow fall
    }

    // noise floor: 20th percentile of the columns (counting, no sorting)
    float lo = -160.0f, hi = 0.0f;
    for (int it = 0; it < 12; it++)
    {
        float mid = 0.5f * (lo + hi);
        int n = 0;
        for (int x = 0; x < W; x++)
            n += s_col[x] < mid;
        if (n < W / 5)
            lo = mid;
        else
            hi = mid;
    }
    s_floor = 0.9f * s_floor + 0.1f * (lo - 6.0f);
}

static int process_sample(float x) // 1: a new spectrum
{
    // DC blocker
    float y = x - s_hp_x + 0.995f * s_hp_y;
    s_hp_x = x;
    s_hp_y = y;
    s_in[s_pos] = y;
    s_pos = (s_pos + 1) & (NFFT - 1);
    if (++s_hopcnt >= s_hop)
    {
        s_hopcnt = 0;
        do_fft();
        if (!s_paused)
        { // new waterfall line from the raw spectrum
            s_head = (s_head + 1) % WF_H;
            uint32_t *row = s_wf[s_head];
            const float bottom = s_floor_shown, scale = 255.0f / s_rangeDb;
            for (int i = 0; i < W; i++)
            {
                int c = (int)((s_col[i] - bottom) * scale);
                row[i] = s_palette[c < 0 ? 0 : (c > 255 ? 255 : c)];
            }
            if (s_lines < WF_H)
                s_lines++;
        }
        return 1;
    }
    return 0;
}

//==============================================================================
//                                 Drawing
//==============================================================================
static int db_to_y(float db) // inside the spectrum picture
{
    float t = (db - s_floor_shown) / s_rangeDb;
    int y = SP_H - 1 - (int)(t * (SP_H - 1));
    return y < 0 ? 0 : (y > SP_H - 1 ? SP_H - 1 : y);
}

static void draw_spectrum(void)
{
    // the scale moves in 5 dB steps, so it does not shake
    if (fabsf(s_floor - s_floor_shown) > 4.0f)
        s_floor_shown = 5.0f * floorf(s_floor / 5.0f + 0.5f);

    const uint32_t bg = argb(14, 17, 23), grid = argb(40, 46, 58);
    const uint32_t fill = argb(30, 95, 150), line = argb(110, 200, 255), pk = argb(255, 190, 60);
    for (int y = 0; y < SP_H; y++)
        for (int x = 0; x < W; x++)
            s_spimg[y][x] = bg;
    // grid: every 10 dB, and the frequency ticks
    for (float d = ceilf(s_floor_shown / 10.0f) * 10.0f; d < s_floor_shown + s_rangeDb; d += 10.0f)
    {
        int y = db_to_y(d);
        for (int x = 0; x < W; x++)
            s_spimg[y][x] = grid;
    }
    for (int i = 1; i < 8; i++)
    {
        int x = i * W / 8;
        for (int y = 0; y < SP_H; y++)
            s_spimg[y][x] = grid;
    }
    // trace
    int yprev = db_to_y(s_avg[0]);
    for (int x = 0; x < W; x++)
    {
        int y = db_to_y(s_avg[x]);
        for (int k = y + 1; k < SP_H; k++)
            s_spimg[k][x] = fill;
        int a = y < yprev ? y : yprev, b = y < yprev ? yprev : y;
        for (int k = a; k <= b; k++)
            s_spimg[k][x] = line;
        yprev = y;
        if (s_peak_on)
            s_spimg[db_to_y(s_peak[x])][x] = pk;
    }
    if (s_cursor >= 0)
        for (int y = 0; y < SP_H; y++)
            s_spimg[y][s_cursor] = argb(255, 255, 255);

    const uint32_t *rows[SP_H];
    for (int y = 0; y < SP_H; y++)
        rows[y] = s_spimg[y];
    blit_rows(rows, SP_Y, SP_H);

    // dB labels
    char s[12];
    for (float d = ceilf(s_floor_shown / 20.0f) * 20.0f; d < s_floor_shown + s_rangeDb - 5.0f; d += 20.0f)
    {
        int y = SP_Y + db_to_y(d) - 15;
        if (y < SP_Y || db_to_y(d) > SP_H - 12)
            continue; // no label at the very bottom, over the axis
        sprintf(s, "%d", (int)d);
        FONT_Write(FONT_FRAN, UI_SUB, 0, 3, y, s);
    }
}

static void draw_waterfall(void)
{
    const uint32_t *rows[WF_H];
    for (int r = 0; r < WF_H; r++)
        rows[r] = s_wf[(s_head - r + WF_H) % WF_H];
    blit_rows(rows, WF_Y, WF_H);
    if (s_cursor >= 0)
        LCD_FillRect(LCD_MakePoint(s_cursor, WF_Y), LCD_MakePoint(s_cursor, WF_Y + 5), UI_TXT);
    if (s_paused)
    {
        UI_Box(190, WF_Y + 50, 100, 28, UI_BAR, UI_ACC, 1);
        UI_TextC(FONT_FRAN, 190, WF_Y + 50, 100, 28, "Paused", UI_ACC);
    }
}

static void draw_axis(void)
{
    char s[12];
    const float span = s_spans[s_span];
    LCD_FillRect(LCD_MakePoint(0, AX_Y), LCD_MakePoint(W - 1, AX_Y + AX_H - 1), UI_BG);
    for (int i = 0; i <= 8; i++)
    {
        int x = i * W / 8;
        float f = span * i / 8;
        if (f >= 1000.0f)
            sprintf(s, (fmodf(f, 1000.0f) == 0.0f) ? "%.0fk" : "%.2fk", f / 1000.0f);
        else
            sprintf(s, "%d", (int)f);
        LCD_FillRect(LCD_MakePoint(x > W - 1 ? W - 1 : x, AX_Y), LCD_MakePoint(x > W - 1 ? W - 1 : x, AX_Y + 3), UI_SUB);
        int tw = FONT_GetStrPixelWidth(FONT_FRAN, s);
        int tx = x - tw / 2;
        if (tx < 1)
            tx = 1;
        if (tx + tw > W - 1)
            tx = W - 1 - tw;
        FONT_Write(FONT_FRAN, UI_SUB, 0, tx, AX_Y - 1, s);
    }
}

// Peak (or cursor) readout, right of the buttons
static void draw_readout(void)
{
    char a[24], b[24];
    LCD_FillRect(LCD_MakePoint(388, 0), LCD_MakePoint(W - 1, BAR_H - 1), UI_BG);
    if (s_cursor >= 0)
    {
        sprintf(a, "%d Hz", (int)(col_freq(s_cursor) + 0.5f));
        sprintf(b, "%.1f dB", (double)s_col[s_cursor]);
        UI_Text(FONT_FRAN, 392, 2, a, UI_TXT);
        UI_Text(FONT_FRAN, 392, 19, b, UI_SUB);
        return;
    }
    // strongest bin above 50 Hz in the span, parabolic interpolation
    int b0 = (int)(50.0f / DF) + 1, b1 = (int)(s_spans[s_span] / DF);
    if (b1 > NBIN - 2)
        b1 = NBIN - 2;
    int m = b0;
    for (int i = b0; i <= b1; i++)
        if (s_db[i] > s_db[m])
            m = i;
    float y0 = s_db[m - 1], y1 = s_db[m], y2 = s_db[m + 1];
    float d = y0 - 2.0f * y1 + y2;
    float p = (d < 0.0f) ? 0.5f * (y0 - y2) / d : 0.0f;
    sprintf(a, "Pk %d Hz", (int)((m + p) * DF + 0.5f));
    sprintf(b, "%.1f dBFS", (double)(y1 - 0.25f * (y0 - y2) * p));
    UI_Text(FONT_FRAN, 392, 2, a, UI_ACC);
    UI_Text(FONT_FRAN, 392, 19, b, UI_SUB);
}

//==============================================================================
//                                 Window
//==============================================================================
enum
{
    B_BACK,
    B_SRC,
    B_SPAN,
    B_RANGE,
    B_AVG,
    B_PEAK,
    B_COUNT
};

static void set_buttons(UI_Button_t *b)
{
    const uint8_t f = UI_F_CENTER | UI_F_SMALL;
    b[B_BACK] = (UI_Button_t){.x = 2, .y = 2, .w = 58, .h = 34, .label = "EXIT", .flags = f};
    b[B_SRC] = (UI_Button_t){.x = 64, .y = 2, .w = 70, .h = 34, .label = s_src_txt[s_src], .flags = f};
    b[B_SPAN] = (UI_Button_t){.x = 138, .y = 2, .w = 62, .h = 34, .label = s_span_txt[s_span], .flags = f};
    b[B_RANGE] = (UI_Button_t){.x = 204, .y = 2, .w = 62, .h = 34, .label = s_range_txt[s_range], .flags = f};
    b[B_AVG] = (UI_Button_t){.x = 270, .y = 2, .w = 56, .h = 34, .label = "AVG", .style = s_avg_on ? UI_SELECTED : UI_NORMAL, .flags = f};
    b[B_PEAK] = (UI_Button_t){.x = 330, .y = 2, .w = 54, .h = 34, .label = "PEAK", .style = s_peak_on ? UI_SELECTED : UI_NORMAL, .flags = f};
}

static void draw_screen(UI_Button_t *b)
{
    LCD_BeginFrame();
    LCD_FillAll(UI_BG);
    set_buttons(b);
    UI_DrawButtons(b, B_COUNT);
    draw_axis();
    draw_spectrum();
    draw_waterfall();
    draw_readout();
    LCD_EndFrame();
}

static int start_audio(void)
{
    memset(s_dma, 0, sizeof(s_dma));
    return SND_MicStart(s_dma, DMA_HW);
}

void SPEC_Start(float fs, float span, float range, int hop)
{
    s_rangeDb = range;
    s_fs = fs;
    s_spanHz = span;
    s_hop = hop;
    s_orient = LCD_Get_Orientation() ? 1 : 0;
    arm_rfft_fast_init_f32(&s_fft, NFFT);
    for (int i = 0; i < NFFT; i++)
        s_win[i] = 0.5f - 0.5f * cosf(2.0f * PI * i / NFFT);
    make_palette();
    make_columns();
    for (int x = 0; x < W; x++)
        s_avg[x] = s_col[x] = -200.0f;
    for (int i = 0; i < NBIN; i++)
        s_db[i] = -200.0f;
    memset(s_wf, 0, sizeof(s_wf));
    for (int r = 0; r < WF_H; r++)
        for (int x = 0; x < W; x++)
            s_wf[r][x] = s_palette[0];
    s_head = s_lines = 0;
    s_paused = 0;
    s_cursor = -1;
    s_floor = s_floor_shown = -100.0f;
    reset_input();
}

void SPEC_Reset(void)
{
    reset_input();
}

uint32_t SPEC_DmaPos(void)
{
    return dma_write_pos();
}

int SPEC_Sample(float x)
{
    return process_sample(x);
}

void SPEC_Draw(void)
{
    draw_spectrum();
    draw_waterfall();
}

void SPEC_Shift(int px)
{
    if (px == 0)
        return;
    const int n = abs(px) < W ? abs(px) : W; // columns without data
    for (int r = 0; r < WF_H; r++)
    {
        uint32_t *row = s_wf[r];
        memmove(px > 0 ? row : row + n, px > 0 ? row + n : row, (W - n) * sizeof(uint32_t));
        for (int x = 0; x < n; x++)
            row[px > 0 ? W - 1 - x : x] = s_palette[0];
    }
    for (int x = 0; x < W; x++)
        s_avg[x] = s_peak[x] = -200.0f;
}

float SPEC_Level(float f0, float f1)
{
    int b0 = (int)(f0 / DF), b1 = (int)(f1 / DF);
    float v = -200.0f;
    for (int b = b0 < 1 ? 1 : b0; b <= b1 && b < NBIN; b++)
        if (s_db[b] > v)
            v = s_db[b];
    return v;
}

float SPEC_Floor(void)
{
    return s_floor + 6.0f; // the scale starts 6 dB below it
}

void AUDIOFFT_Proc(void)
{
    UI_Button_t b[B_COUNT];

    TOUCH_WaitRelease();
    SPEC_Start(FS, s_spans[s_span], s_ranges[s_range], HOP);
    draw_screen(b);

    if (!start_audio())
    {
        WARNING_HOME("Audio codec error", "The microphone could not be started.");
        DSP_Init();
        return;
    }

    uint32_t rd = dma_write_pos();
    uint32_t last_service = HAL_GetTick(), last_draw = 0, last_touch = 0;
    int head_drawn = s_head;

    for (;;)
    {
        uint32_t now = HAL_GetTick();
        // The DMA ring holds 1.5 s. After a longer stall start over.
        if (now - last_service > 1200)
        {
            rd = dma_write_pos();
            reset_input();
        }
        last_service = now;

        uint32_t wr = dma_write_pos();
        int budget = 8192;
        while (rd != wr && budget-- > 0)
        {
            const float l = (float)(int16_t)s_dma[rd], r = (float)(int16_t)s_dma[rd + 1];
            float x = (s_src == 0) ? 0.5f * (l + r) : (s_src == 1 ? l : r);
            process_sample(x * (1.0f / 32768.0f));
            rd += 2;
            if (rd >= DMA_HW)
                rd = 0;
        }

        now = HAL_GetTick();
        if (s_head != head_drawn && now - last_draw >= 40)
        { // a new spectrum is ready
            last_draw = now;
            head_drawn = s_head;
            LCD_BeginFrame();
            if (!s_paused)
            {
                draw_spectrum();
                draw_waterfall();
            }
            draw_readout();
            LCD_EndFrame();
        }

        if (now - last_touch >= 30)
        {
            last_touch = now;
            LCDPoint pt;
            if (TOUCH_Poll(&pt) && pt.y >= BAR_H)
            {
                TOUCH_KeepAwake();
                if (pt.y < WF_Y)
                { // spectrum: cursor, follows the finger
                    s_cursor = (pt.x < 0) ? 0 : (pt.x > W - 1 ? W - 1 : pt.x);
                    LCD_BeginFrame();
                    draw_spectrum();
                    draw_waterfall();
                    draw_readout();
                    LCD_EndFrame();
                }
                else
                { // waterfall: pause / run, the cursor goes away
                    TRACK_Beep(1);
                    s_paused = !s_paused;
                    s_cursor = -1;
                    LCD_BeginFrame();
                    draw_spectrum();
                    draw_waterfall();
                    draw_readout();
                    LCD_EndFrame();
                    TOUCH_WaitRelease();
                    rd = dma_write_pos(); // nothing old after the pause
                    reset_input();
                }
            }
            else
            {
                int i = UI_HitTest(b, B_COUNT);
                if (i == B_BACK)
                    break;
                if (i > B_BACK)
                {
                    if (i == B_SRC)
                        s_src = (s_src + 1) % 3;
                    else if (i == B_SPAN)
                    {
                        s_span = (s_span + 1) % 4;
                        s_spanHz = s_spans[s_span];
                        s_cursor = -1;
                        make_columns();
                        for (int x = 0; x < W; x++)
                            s_avg[x] = -200.0f;
                    }
                    else if (i == B_RANGE)
                    {
                        s_range = (s_range + 1) % 3;
                        s_rangeDb = s_ranges[s_range];
                    }
                    else if (i == B_AVG)
                        s_avg_on = !s_avg_on;
                    else if (i == B_PEAK)
                    {
                        s_peak_on = !s_peak_on;
                        for (int x = 0; x < W; x++)
                            s_peak[x] = -200.0f;
                    }
                    draw_screen(b);
                    rd = dma_write_pos();
                    reset_input();
                }
            }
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
