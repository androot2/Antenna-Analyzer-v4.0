/*
 *   Signal Level: peak level of the I and V channels at the codec input over the
 *   band, without HW / OSL correction. Shows how much level is lost at high
 *   frequencies and how much headroom is left with Open / Short / 50 Ohm
 *   (to decide about PGA gain). The previous scan stays dimmed for comparison.
 */

#include <stdint.h>
#include <stdio.h>
#include <math.h>

#include "LCD.h"
#include "main.h"
#include "touch.h"
#include "font.h"
#include "config.h"
#include "dsp.h"
#include "gen.h"
#include "ui.h"
#include "siglevel.h"

#define SL_N 216          // points (2 px each)
#define SL_X0 44          // plot area
#define SL_Y0 56
#define SL_H 150          // 0 .. -60 dBFS
#define SL_DBMIN (-600)   // dBFS x10 at the bottom
#define SL_CLIP (-3)      // -0.3 dBFS: clipping, as INFO_CLIP 32000 in oslcal.c
#define SL_COL_I LCD_RGB(80, 170, 255)
#define SL_COL_V UI_ACC
#define SL_DIM_I LCD_RGB(36, 70, 105)
#define SL_DIM_V LCD_RGB(110, 76, 0)

static int16_t s_lv[2][2][SL_N]; // [scan: 0 now, 1 previous][channel: 0 I, 1 V][point], dBFS x10
static int s_n[2];               // points measured in each scan
static UI_Button_t s_btn[2];

static uint32_t sl_freq(int i)
{
    const uint32_t f0 = CFG_GetParam(CFG_PARAM_BAND_FMIN), f1 = CFG_GetParam(CFG_PARAM_BAND_FMAX);
    return f0 + (uint32_t)(((uint64_t)(f1 - f0) * (uint32_t)i) / (SL_N - 1));
}

static int sl_y(int db10)
{
    if (db10 > 0)
        db10 = 0;
    if (db10 < SL_DBMIN)
        db10 = SL_DBMIN;
    return SL_Y0 + (db10 * SL_H) / SL_DBMIN;
}

// Peak of the last measurement (dbg_min / dbg_max from DSP_Sample), dBFS x10
static int16_t sl_peak(int ch)
{
    int p = -dbg_min[ch];
    if (dbg_max[ch] > p)
        p = dbg_max[ch];
    if (p < 1)
        return SL_DBMIN;
    return (int16_t)lrintf(200.f * log10f((float)p / 32768.f));
}

static void sl_curve(int scan, int ch, LCDColor c)
{
    for (int i = 1; i < s_n[scan]; i++)
        LCD_Line(LCD_MakePoint(SL_X0 + 2 * (i - 1), sl_y(s_lv[scan][ch][i - 1])),
                 LCD_MakePoint(SL_X0 + 2 * i, sl_y(s_lv[scan][ch][i])), c);
}

static void sl_vdash(uint32_t f, LCDColor c)
{
    const uint32_t f0 = CFG_GetParam(CFG_PARAM_BAND_FMIN), f1 = CFG_GetParam(CFG_PARAM_BAND_FMAX);
    if (f <= f0 || f >= f1)
        return;
    const int x = SL_X0 + (int)(((uint64_t)(f - f0) * 2 * (SL_N - 1)) / (f1 - f0));
    for (int y = SL_Y0; y < SL_Y0 + SL_H; y += 8)
        LCD_VLine(LCD_MakePoint(x, y), 4, c);
}

static void sl_draw(void)
{
    char txt[96];
    const int w = 2 * (SL_N - 1);
    UI_Begin("Signal Level");
    UI_DrawButtons(s_btn, 2);
    for (int db = 0; db >= -60; db -= 10)
    {
        const int y = sl_y(db * 10);
        LCD_HLine(LCD_MakePoint(SL_X0, y), w, UI_EDGE);
        sprintf(txt, "%d", db);
        UI_Text(FONT_FRAN, 8, y - 7, txt, UI_SUB);
    }
    LCD_HLine(LCD_MakePoint(SL_X0, sl_y(SL_CLIP)), w, UI_WARN);
    for (int k = 0; k <= 4; k++)
    {
        const int i = k * (SL_N - 1) / 4;
        sprintf(txt, "%lu", (unsigned long)(sl_freq(i) / 1000000));
        UI_Text(FONT_FRAN, SL_X0 + 2 * i - (k == 4 ? 30 : k ? 10 : 0), SL_Y0 + SL_H + 3, txt, UI_SUB);
        LCD_VLine(LCD_MakePoint(SL_X0 + 2 * i, SL_Y0 + SL_H - 3), 6, UI_EDGE);
    }
    UI_Text(FONT_FRAN, 8, SL_Y0 + SL_H + 3, "MHz", UI_SUB);
    // where the synthesizer goes to the 3rd and the 5th harmonic
    sl_vdash(CFG_GetParam(CFG_PARAM_SI5351_MAX_FREQ), UI_SUB);
    sl_vdash(3 * CFG_GetParam(CFG_PARAM_SI5351_MAX_FREQ), UI_SUB);
    if (CFG_GetParam(CFG_PARAM_HARM7))
        sl_vdash(5 * CFG_GetParam(CFG_PARAM_SI5351_MAX_FREQ), UI_SUB);
    sl_curve(1, 0, SL_DIM_I);
    sl_curve(1, 1, SL_DIM_V);
    sl_curve(0, 0, SL_COL_I);
    sl_curve(0, 1, SL_COL_V);

    const int ys = SL_Y0 + SL_H + 22;
    if (s_n[0] == 0)
        UI_TextC(FONT_FRAN, 0, ys, UI_W, 16, "Connect Open, Short or 50 Ohm, then SCAN", UI_SUB);
    else
    {
        int mx[2] = {SL_DBMIN, SL_DBMIN}, mn[2] = {0, 0};
        for (int c = 0; c < 2; c++)
            for (int i = 0; i < s_n[0]; i++)
            {
                if (s_lv[0][c][i] > mx[c])
                    mx[c] = s_lv[0][c][i];
                if (s_lv[0][c][i] < mn[c])
                    mn[c] = s_lv[0][c][i];
            }
        int x = UI_M;
        sprintf(txt, "PGA %d dB", (int)(int8_t)CFG_GetParam(CFG_PARAM_PGA_GAIN));
        UI_Text(FONT_FRAN, x, ys, txt, UI_TXT);
        x += 90;
        for (int c = 0; c < 2; c++)
        {
            sprintf(txt, "%s max %.1f / min %.1f dBFS", c ? "V" : "I", mx[c] / 10.f, mn[c] / 10.f);
            UI_Text(FONT_FRAN, x, ys, txt, mx[c] >= SL_CLIP ? UI_WARN : (c ? SL_COL_V : SL_COL_I));
            x += 190;
        }
    }
    UI_TextC(FONT_FRAN, 0, ys + 20, UI_W, 16,
             s_n[1] ? "Bright: this scan, dim: previous; dashes: Si5351 harmonic change" : "No HW / OSL correction; red line: clipping",
             UI_SUB);
    UI_End();
}

// Returns 0 when done, 1 STOP, 2 BACK (touched during the scan)
static int sl_scan(void)
{
    for (int c = 0; c < 2; c++)
        for (int i = 0; i < SL_N; i++)
            s_lv[1][c][i] = s_lv[0][c][i];
    s_n[1] = s_n[0];
    s_n[0] = 0;
    s_btn[1].label = "STOP";
    int r = 0;
    for (int i = 0; i < SL_N && !r; i++)
    {
        DSP_Measure(sl_freq(i), 0, 0, 1);
        s_lv[0][0][i] = sl_peak(0);
        s_lv[0][1][i] = sl_peak(1);
        s_n[0] = i + 1;
        LCDPoint pt;
        if (TOUCH_Poll(&pt))
            r = UI_FindButton(s_btn, 2, pt) == 0 ? 2 : UI_FindButton(s_btn, 2, pt) == 1 ? 1 : 0;
        if ((i & 7) == 7 || r)
            sl_draw();
    }
    GEN_SetMeasurementFreq(0);
    s_btn[1].label = "SCAN";
    sl_draw();
    while (TOUCH_IsPressed())
        Sleep(10);
    return r;
}

void SigLevel_Proc(void)
{
    s_btn[0] = UI_BarButton(0, "BACK", UI_NORMAL);
    s_btn[1] = UI_BarButton(1, "SCAN", UI_PRIMARY);
    while (TOUCH_IsPressed())
        Sleep(10);
    sl_draw();
    for (;;)
    {
        Sleep(0);
        const int i = UI_HitTest(s_btn, 2);
        if (i == 0)
            break;
        if (i == 1 && sl_scan() == 2)
            break;
    }
    GEN_SetMeasurementFreq(0);
}
