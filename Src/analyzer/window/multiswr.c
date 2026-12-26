/*
 *   Multi SWR: SWR and a small R/X graph at up to 5 stored frequencies
 *   for each of 5 antennas (moved out of panvswr2.c).
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <limits.h>
#include <ctype.h>
#include <math.h>
#include <complex.h>

#include "LCD.h"
#include "main.h"

#include "touch.h"
#include "font.h"
#include "config.h"
#include "ff.h"
#include "crash.h"
#include "dsp.h"
#include "gen.h"
#include "oslfile.h"
#include "stm32746g_discovery_lcd.h"
#include "screenshot.h"
#include "panvswr2.h"
#include "panfreq.h"
#include "smith.h"
#include "ui.h"
#include "generator.h"
#include "BeepTimer.h"
#include "bitmaps/bitmaps.h"
#include "sound.h"
#include "multiswr.h"

static LCDPoint pt;

//================================================================================================
//BEGIN OF Multi SWR
//------------------------------------------------------------------------------------------------
#define HIGHLIGHT_TEXT LCD_RGB(255, 127, 39)
#define MULTISWR_LINEHEIGHT 41

static uint32_t multi_fr[5] = {1850, 21200, 27800, 3670, 7150};  // Multi SWR frequencies in kHz
static uint32_t multi_bw[5] = {200, 1000, 200, 400, 100}; // Multi SWR bandwidth in kHz

#define msMenus_Length 5
#define MENU_EXIT 0
#define MENU_SNAP 1
#define MENU_ANT0 2
#define MENU_PDOWN 3 // Probe Select Down
#define MENU_PUP 4   // Probe Select Up

const int msMenus[msMenus_Length][4] =
    {
        // BOTTOM MENU
        {1, 237, 0 + 80, 280},      // Exit
        {80, 237, 80 + 100, 280},   // Screen Shot
        {180, 237, 180 + 100, 280}, // Antenna 1
        {280, 237, 280 + 100, 280}, // Prior Probe
        {380, 237, 380 + 100, 280}, // Next Probe
};

#define XX0 230
#define YY0 42

// Config parameters of the 5 frequency / bandwidth lines for antenna 0..4
static int MultiFreqParam(uint32_t ant, int line)
{
    static const int base0[5] = {CFG_PARAM_MULTI_F1, CFG_PARAM_MULTI_F2, CFG_PARAM_MULTI_F3, CFG_PARAM_MULTI_F4, CFG_PARAM_MULTI_F5};
    static const int baseN[5] = {CFG_PARAM_MULTI_2F1, CFG_PARAM_MULTI_2F2, CFG_PARAM_MULTI_2F3, CFG_PARAM_MULTI_2F4, CFG_PARAM_MULTI_2F5};
    return (ant == 0) ? base0[line] : baseN[line] + (int)(ant - 1) * 10;
}

static int MultiBwParam(uint32_t ant, int line)
{
    static const int base0[5] = {CFG_PARAM_MULTI_BW1, CFG_PARAM_MULTI_BW2, CFG_PARAM_MULTI_BW3, CFG_PARAM_MULTI_BW4, CFG_PARAM_MULTI_BW5};
    static const int baseN[5] = {CFG_PARAM_MULTI_2BW1, CFG_PARAM_MULTI_2BW2, CFG_PARAM_MULTI_2BW3, CFG_PARAM_MULTI_2BW4, CFG_PARAM_MULTI_2BW5};
    return (ant == 0) ? base0[line] : baseN[line] + (int)(ant - 1) * 10;
}

int TouchTest(void)
{
    if (TOUCH_Poll(&pt))
    {
        // Check Bottom Menu
        if (pt.y > 237)
            return 99;

        if (pt.x < (XX0 - 8))
        {
            // select the pressed field:
            TRACK_Beep(1);
            for (int k = 0; k < 5; k++)
            {
                if (pt.y < YY0 + MULTISWR_LINEHEIGHT * (k + 1))
                    return k;
            }
        }
    }
    return -1;
}

// Scan R-50 / X in +/- 200 kHz range around measurement frequency with 10 kHz step,
// to draw a small graph besides the measurement
static int lastR; // WK
static int lastX;
static int rMax;
static int xMax;
static bool reverse1;
static float complex z200[21] = {0};

static void Draw3(int x0, int y0, int x1, int y1, LCDColor c)
{
    for (int dy = -1; dy <= 1; dy++)
        LCD_Line(LCD_MakePoint(x0, y0 + dy), LCD_MakePoint(x1, y1 + dy), c);
}

static int MiniR(float complex z)
{
    return ClampInt((crealf(z) - 50.0f) * 20.0f / (float)rMax, -16, 16);
}

static int MiniX(float complex z)
{
    return ClampInt(cimagf(z) * 16.0f / (float)xMax, -16, 16);
}

int Scan200(uint8_t line, int index1)
{
    if (multi_fr[line] == 0)
        return -1; // nothing to do

    const int lineOffset = MULTISWR_LINEHEIGHT * line;

    if (index1 == 0)
    {
        rMax = 0;
        xMax = 0;

        for (int idx = 0; idx < 21; idx++)
        {
            int fq = (int)multi_fr[line] * 1000 + (idx - 10) * (int)multi_bw[line] * 50; // Hz
            int touch = TouchTest();
            if (touch != -1)
                return touch;

            if (fq > 0)
            {
                GEN_SetMeasurementFreq(fq);
                Sleep(2);
                DSP_Measure(fq, 1, 1, GEN_Scans(fq, CFG_GetParam(CFG_PARAM_MEAS_NSCANS)));
                z200[idx] = DSP_MeasuredZ();
                int r = abs(ClampInt(crealf(z200[idx]), -100000, 100000));
                if (rMax < r)
                    rMax = r;
                int x = abs(ClampInt(cimagf(z200[idx]), -1000, 1000));
                if (xMax < x)
                    xMax = x;
            }
            else
                z200[idx] = 0;
        }
        if (rMax < 100)
            rMax = 100;
        if (xMax < 100)
            xMax = 100;

        lastR = MiniR(z200[0]);
        lastX = MiniX(z200[0]);

        const int rShow = ClampInt(crealf(z200[10]), -999, 999);
        const int xShow = ClampInt(cimagf(z200[10]), -999, 999);
        char tmpBuff[20];

        LCD_FillRect((LCDPoint){XX0 + 137, YY0 + lineOffset}, (LCDPoint){479, YY0 + 29 + lineOffset}, BackGrColor);

        snprintf(tmpBuff, sizeof tmpBuff, "%d Ohm", rShow);
        FONT_Write_RightAlign(FONT_FRAN, HIGHLIGHT_TEXT, BackGrColor, 375, 35 + lineOffset, 450, tmpBuff);

        snprintf(tmpBuff, sizeof tmpBuff, "%d *j Ohm", xShow);
        FONT_Write_RightAlign(FONT_FRAN, Color1, BackGrColor, 375, 52 + lineOffset, 450, tmpBuff);

        LCD_FillRect((LCDPoint){XX0 - 5, YY0 - 10 + lineOffset}, (LCDPoint){XX0 + 135, YY0 + 29 + lineOffset}, BackGrColor);
        LCD_Line(LCD_MakePoint(XX0 - 5, YY0 + 10 + lineOffset), LCD_MakePoint(XX0 + 135, YY0 + 10 + lineOffset), TextColor);
        LCD_Rectangle(LCD_MakePoint(XX0 - 5, YY0 - 9 + lineOffset), LCD_MakePoint(XX0 + 135, YY0 + 29 + lineOffset), TextColor);
        LCD_Line(LCD_MakePoint(XX0 + 70, YY0 + 10 + lineOffset), LCD_MakePoint(XX0 + 70, YY0 + 29 + lineOffset), TextColor);
    }
    else
    {
        int touch = TouchTest();
        if (touch != -1)
            return touch;

        const int r = MiniR(z200[index1]);
        const int x = MiniX(z200[index1]);
        const int xa = XX0 + index1 * 6, xb = xa + 5;
        const int yb = YY0 + 10 + lineOffset;

        if (reverse1)
            Draw3(xa, yb - lastR, xb, yb - r, HIGHLIGHT_TEXT);
        Draw3(xa, yb - lastX, xb, yb - x, Color1);
        if (!reverse1)
            Draw3(xa, yb - lastR, xb, yb - r, HIGHLIGHT_TEXT);

        lastR = r;
        lastX = x;
    }
    return -1;
}

int ShowFreq(int indx)
{
    char tmpBuff[20];

    if (indx > 4)
        return -1;

    const int lineOffset = MULTISWR_LINEHEIGHT * indx;
    const uint32_t freqx = multi_fr[indx]; // kHz
    const uint32_t bw1 = multi_bw[indx];
    const uint32_t dp = freqx % 1000;
    const uint32_t mhz = freqx / 1000;

    // the line is a button: tap it to edit the frequency
    UI_Box(2, YY0 - 9 + lineOffset, XX0 - 9, 39, UI_TILE, UI_EDGE, 1);

    if (freqx == 0)
    {
        LCD_FillRect((LCDPoint){XX0 - 6, YY0 - 9 + lineOffset}, (LCDPoint){479, YY0 + 30 + lineOffset}, BackGrColor);
        UI_TextC(FONT_FRAN, 2, YY0 - 9 + lineOffset, XX0 - 9, 39, "Tap to set the frequency", UI_SUB);
        return -1;
    }

    snprintf(tmpBuff, sizeof tmpBuff, "%u.%03u", (unsigned int)mhz, (unsigned int)dp);
    FONT_Write_RightAlign(FONT_FRANBIG, UI_TXT, 0, 4, YY0 - 11 + lineOffset, 135, tmpBuff);

    snprintf(tmpBuff, sizeof tmpBuff, "+/- %u kHz", (unsigned int)bw1 / 2);
    FONT_Write_RightAlign(FONT_FRAN, UI_SUB, 0, 4, YY0 + 14 + lineOffset, 135, tmpBuff);

    return indx;
}

void ShowResult(int indx)
{
    char s[16];

    if (ShowFreq(indx) == -1)
        return; // nothing to do
    GEN_SetMeasurementFreq(multi_fr[indx] * 1000);
    Sleep(10);
    DSP_Measure(multi_fr[indx] * 1000, 1, 1, GEN_Scans(multi_fr[indx] * 1000, CFG_GetParam(CFG_PARAM_MEAS_NSCANS)));
    float VSWR = DSP_CalcVSWR(DSP_MeasuredZ());
    if (!(VSWR < 999.f)) // also NaN
        VSWR = 999.f;
    if (VSWR > 99.0f)
        snprintf(s, sizeof s, "%.0f", VSWR);
    else
        snprintf(s, sizeof s, "%.1f", VSWR);

    FONT_Write_RightAlign(FONT_FRANBIG, VSWR < 2.0f ? UI_GOOD : (VSWR < 3.0f ? UI_ACC : UI_WARN), 0, 145, YY0 - 7 + indx * MULTISWR_LINEHEIGHT, 210, s);
}

void SetFreAndBandByAntennaIndex(uint32_t antIndex)
{
    // Display Antenna Index
    char tmpBuff[24];
    snprintf(tmpBuff, sizeof tmpBuff, "ANT %d", (int)antIndex + 1);
    LCD_FillRect((LCDPoint){380, 0}, (LCDPoint){479, 29}, UI_BAR);
    UI_Text(FONT_FRANBIG, 390, 0, tmpBuff, UI_TXT);

    for (int line = 0; line < 5; line++)
    {
        multi_fr[line] = CFG_GetParam(MultiFreqParam(antIndex, line)); // in kHz
        // bandwidth in kHz, a table value of 100 kHz ... 10 MHz; else none
        // (100000 was the old "none", old table indices are no such values)
        const uint32_t bw = CFG_GetParam(MultiBwParam(antIndex, line));
        const BANDSPAN s = SpanFromKhz(bw, BS2);
        multi_bw[line] = (s >= BS100 && s <= BS10M) ? bw : 0;
    }
}

void DrawMultiSWRMenus(void)
{
    static const char *const txt[msMenus_Length] = {"EXIT", "SNAP", "ANT 1", "PREV", "NEXT"};
    for (int i = 0; i < msMenus_Length; i++)
        UI_AreaButton(msMenus[i], txt[i], UI_NORMAL);
}

static void save_MultiSwrSnapShot(void)
{
    char *fname = 0;
    Date_Time_Stamp();

    fname = SCREENSHOT_SelectFileName();

    if (strlen(fname) == 0)
        return;

    SCREENSHOT_DeleteOldest();
    if (CFG_GetParam(CFG_PARAM_SCREENSHOT_FORMAT))
        SCREENSHOT_SavePNG(fname);
    else
        SCREENSHOT_Save(fname);

    Sleep(500);
    DrawMultiSWRMenus();
}

static void MultiSelectAntenna(uint32_t ant)
{
    CFG_SetParam(CFG_PARAM_MULTI_ANT, ant);
    CFG_Flush();
    SetFreAndBandByAntennaIndex(CFG_GetParam(CFG_PARAM_MULTI_ANT));
}

// Handles a touch of the bottom menu; returns true when EXIT was pressed
static bool MultiMenuTouch(void)
{
    const int touchIndex = UI_AreaTouch(pt, msMenus, msMenus_Length);

    // Play Beep
    if (touchIndex != -1)
    {
        TRACK_Beep(1);
        while (TOUCH_IsPressed())
        {
        }
    }
    LCD_FillRect((LCDPoint){0, 36}, (LCDPoint){478, 230}, BackGrColor);

    const uint32_t ant = CFG_GetParam(CFG_PARAM_MULTI_ANT);
    switch (touchIndex)
    {
    case MENU_EXIT:
        Sleep(100);
        CFG_Flush();
        return true;
    case MENU_SNAP:
        save_MultiSwrSnapShot();
        break;
    case MENU_ANT0:
        MultiSelectAntenna(0);
        break;
    case MENU_PDOWN: // Antenna Down
        MultiSelectAntenna((ant == 0) ? 4 : ant - 1);
        break;
    case MENU_PUP: // Antenna Up
        MultiSelectAntenna((ant == 4) ? 0 : ant + 1);
        break;
    default:
        break;
    }
    return false;
}

// New manual frequency input for line 0..4
static void EditMultiFreq(int line)
{
    BANDSPAN span = BS200;
    uint32_t fx = 14000; // manual frequency input, kHz
    PanFreqWindow(&fx, &span, false);
    span = (span < BS100) ? BS100 : (span > BS10M) ? BS10M : span; // the range read back above
    multi_fr[line] = fx;
    multi_bw[line] = BSVALUES[span];

    const uint32_t ant = CFG_GetParam(CFG_PARAM_MULTI_ANT);
    CFG_SetParam(MultiFreqParam(ant, line), fx);
    CFG_SetParam(MultiBwParam(ant, line), BSVALUES[span]); // kHz

    ShowFreq(line); // show new frequency and bandwidth
}

void MultiSWR_Proc(void)
{ // WK ******************************************************************************
    while (TOUCH_IsPressed())
    {
    }
    SetColours();
    reverse1 = true;

    LCD_FillAll(BackGrColor);
    LCD_FillRect((LCDPoint){0, 0}, (LCDPoint){479, 29}, UI_BAR);
    LCD_FillRect((LCDPoint){0, 30}, (LCDPoint){479, 31}, UI_ACC);

    UI_Text(FONT_FRANBIG, 70, 0, "MHz", UI_TXT);
    UI_Text(FONT_FRANBIG, 155, 0, "SWR", UI_TXT);
    UI_Text(FONT_FRANBIG, 270, 0, "R", HIGHLIGHT_TEXT); // colours of the curves
    UI_Text(FONT_FRANBIG, 290, 0, "/", UI_SUB);
    UI_Text(FONT_FRANBIG, 302, 0, "X", LCD_COLOR_LIGHTBLUE);

    SetFreAndBandByAntennaIndex(CFG_GetParam(CFG_PARAM_MULTI_ANT));
    DrawMultiSWRMenus();

    for (int j = 0; j <= 4; j++)
        ShowFreq(j); // show stored frequencies and bandwidths
    Sleep(500);

    for (;;)
    {
        for (int j = 0; j < 5; j++)
        {
            if (j == 0)
                reverse1 = !reverse1;
            ShowResult(j);

            for (int i = 0; i < 21; i++)
            {
                int touch = TouchTest();
                if (touch == -1)
                    touch = Scan200(j, i); // no touch

                if (TOUCH_Poll(&pt))
                {
                    if (MultiMenuTouch())
                        return;
                }

                if (touch >= 0 && touch < 10)
                {
                    EditMultiFreq(touch);
                    break;
                }
            }
        }
    }
}
//================================================================================================
//END OF Multi SWR
//------------------------------------------------------------------------------------------------
