/*
 *   (c) Yury Kuchura
 *   kuchura@gmail.com
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

//Panoramic window frequency and bandspan setting window

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

#include "LCD.h"
#include "touch.h"
#include "font.h"
#include "num_keypad.h"
#include "ui.h"
#include "config.h"
#include "panfreq.h"
#include "main.h"
#include "panvswr2.h"

static uint32_t PanrqExit = 0;
static uint8_t rqDel = 0;
static uint8_t CurPos;
static uint32_t _f1; // in Hz
static BANDSPAN _bs;
static bool update_allowed = false;
static bool noSpan;   // the caller uses only the frequency
static bool autoSpan; // the span follows the frequency (about f/3) until << >> or a band key

// Numeric keys at the left, span and band keys at the right, steps below
#define NUMKEYH 40
#define NUMKEYW 52
#define NUMKEYX(col) (UI_M + (col) * (NUMKEYW + 4))
#define NUMKEYY(row) (UI_TOP + (row) * (NUMKEYH + 4))

#define BANDKEYH 40
#define BANDKEYW 45
#define BANDKEYX0 180
#define BANDKEYX(col) (BANDKEYX0 + (col) * (BANDKEYW + 4))
#define BANDKEYY(row) NUMKEYY((row) + 1)

#define STEPKEYW 54
#define STEPKEYH 36

enum
{
    P_CANCEL = 0,
    P_OK,
    P_NUM,              // 12 keys
    P_BAND = P_NUM + 12, // 18 keys
    P_STEP = P_BAND + 18, // 8 keys
    P_SPREV = P_STEP + 8,
    P_SNEXT,
    P_COUNT
};

static const char *const numtxt[12] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "<", "0", ">"};
static const char *const bandtxt[18] = {"2km", "630", "160", "80", "60", "40", "30", "20", "17", "15", "12", "10", "6", "4", "2", "1.25m", "70cm", "23cm"};
static const char *const steptxt[8] = {"-10 M", "-1 M", "-100 k", "-10 k", "+10 k", "+100 k", "+1 M", "+10 M"};
static const int stepkhz[8] = {-10000, -1000, -100, -10, 10, 100, 1000, 10000};

static bool IsValidRange(void)
{
    if (noSpan)
        return _f1 >= BAND_FMIN && _f1 <= CFG_GetParam(CFG_PARAM_BAND_FMAX);
    return SpanFits(_f1, _bs);
}

static bool MakeValidRange(void)
{
    if (IsValidRange())
        return true;
    while (!IsValidRange())
    {
        if (_bs == BS2)
            return false;
        _bs--;
    }
    return true;
}

static void Show_F(void);

// After a frequency change: span of about f/3 while autoSpan is on
static void f_changed(void)
{
    if (autoSpan)
    {
        _bs = SpanNear(_f1 / 3000);
        MakeValidRange();
    }
}

static void Show_F(void)
{
    const LCDColor color = IsValidRange() ? UI_TXT : UI_WARN;
    char str[16], d[2] = {0, 0};

    if (CurPos > 6)
        CurPos = 6;
    LCD_BeginFrame();

    // Frequency in the title bar, the cursor digit highlighted
    LCD_FillRect(LCD_MakePoint(130, 0), LCD_MakePoint(389, UI_BAR_H - 1), UI_BAR);
    sprintf(str, "%04u.%03u", (unsigned)(_f1 / 1000000), (unsigned)((_f1 % 1000000) / 1000));
    int x = 150, cell = FONT_GetStrPixelWidth(FONT_FRANBIG, "0") + 2, lead = 1;
    for (int i = 0; i < 8; i++)
    {
        d[0] = str[i];
        if (i == 4)
        { // decimal point
            UI_Text(FONT_FRANBIG, x, 5, d, color);
            x += FONT_GetStrPixelWidth(FONT_FRANBIG, d) + 2;
            continue;
        }
        if (str[i] != '0' || i == 3)
            lead = 0;
        const int cur = (i < 4 ? i : i - 1) == 6 - CurPos;
        UI_Text(FONT_FRANBIG, x, 5, d, cur ? UI_ACC : (lead ? UI_EDGE : color));
        if (cur)
            LCD_FillRect(LCD_MakePoint(x, 38), LCD_MakePoint(x + cell - 3, 40), UI_ACC);
        x += cell;
    }
    UI_Text(FONT_FRANBIG, x + 6, 5, "MHz", UI_SUB);

    if (noSpan)
    {
        LCD_EndFrame();
        return;
    }
    // Span
    UI_Card(BANDKEYX(1) + 10, NUMKEYY(0), BANDKEYX(5) - BANDKEYX(1) - 24, NUMKEYH, 0);
    if (CFG_GetParam(CFG_PARAM_PAN_CENTER_F))
        snprintf(str, sizeof str, "+/- %s", BSSTR_HALF[_bs]);
    else
        snprintf(str, sizeof str, "+ %s", BSSTR[_bs]);
    UI_TextC(FONT_FRANBIG, BANDKEYX(1) + 10, NUMKEYY(0), BANDKEYX(5) - BANDKEYX(1) - 24, NUMKEYH, str, color);
    LCD_EndFrame();
}

static void BSPrevHitCb(void)
{
    autoSpan = false;
    if (_bs != BS2) // ** WK **, DL2MBY
        _bs--;
    Show_F();
}

static void BSNextHitCb(void)
{
    autoSpan = false;
    _bs++;
    if (_bs >= BS_COUNT)
        _bs = BS1000M;
    if (!IsValidRange())
    {
        _bs--;
    }
    Show_F();
}

static void F0_Decr(uint32_t khz)
{
    int32_t Save_f1 = _f1;
    if (CFG_GetParam(CFG_PARAM_PAN_CENTER_F))
    {
        if (_f1 >= (BAND_FMIN + 1000 * khz + 500 * BSVALUES[_bs]))
            _f1 -= 1000 * khz;
    }
    else
    {
        if (_f1 >= (BAND_FMIN + 1000 * khz))
            _f1 -= 1000 * khz;
    }
    if (!IsValidRange())
    {
        _f1 = Save_f1; // no reaction, if out of range
    }
    f_changed();
    Show_F();
}

static void F0_Incr(uint32_t khz)
{

    int32_t Save_f1 = _f1;
    if (CFG_GetParam(CFG_PARAM_PAN_CENTER_F))
    {
        if (_f1 <= (CFG_GetParam(CFG_PARAM_BAND_FMAX) - 1000 * khz - 500 * BSVALUES[_bs]))
            _f1 += 1000 * khz;
    }
    else
    {
        if (_f1 <= (CFG_GetParam(CFG_PARAM_BAND_FMAX) - 1000 * khz))
            _f1 += 1000 * khz;
    }
    if (!IsValidRange())
    {
        _f1 = Save_f1; // no reaction, if out of range
    }
    f_changed();
    Show_F();
}

static void OKHitCb(void)
{
    PanrqExit = 1;
    if (MakeValidRange())
        update_allowed = true;
}

static void CancelHitCb(void)
{
    rqDel = 1; // WK
    PanrqExit = 1;
}

static void LeftHitCb(void) // WK
{
    //if(CurPos<5)
    if (CurPos < 6)
        CurPos++;
    Show_F();
}
static void RightHitCb(void) // WK
{
    if (CurPos > 0)
        CurPos--;
    Show_F();
}
static uint32_t digit;
static uint32_t rest;

static void DigitHitCb(uint32_t dgt)
{
    uint32_t k;
    uint8_t i;
    int fkhz = _f1 / 1000;
    //if (_f1 <= CFG_GetParam(CFG_PARAM_BAND_FMAX) )
    //{
    digit = dgt;
    k = 1;
    for (i = 0; i < CurPos; i++)
    {
        k = 10 * k;
    }
    rest = fkhz % (k);
    fkhz = ((fkhz / (10 * k)) * 10 + digit) * k + rest;
    _f1 = fkhz * 1000;
    if (CurPos > 0)
        CurPos--;
    f_changed();
    Show_F();
}
// Band keys: start (kHz) and the index for GetUpper() of every key in bandtxt[]
static const uint32_t bandStart[18] = {135, 472, 1800, 3500, 5350, 7000, 10100, 14000, 18000,
                                       21000, 24890, 28000, 50000, 70000, 144000, 214000, 430000, 1240000};
static const uint8_t bandIdx[18] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 18};

static void BandHitCb(int n)
{
    autoSpan = false; // the span follows the band
    uint32_t fk = bandStart[n];
    if (noSpan)
    {
        _f1 = fk * 1000;
        Show_F();
        return;
    }
    const unsigned long f2 = GetUpper(bandIdx[n]);
    if (f2 <= CFG_GetParam(CFG_PARAM_BAND_FMAX) && f2 / 1000 > fk)
    { // whole band on the screen
        const uint32_t bw = f2 / 1000 - fk;
        if (CFG_GetParam(CFG_PARAM_PAN_CENTER_F) == 1)
            fk += bw / 2;
        _bs = SpanCover(bw);
    }
    else
        _bs = SpanNear(fk / 3); // band not usable here: about f/3
    _f1 = fk * 1000;
    MakeValidRange();
    Show_F();
}

bool PanFreqWindow(uint32_t *pFkhz, BANDSPAN *pBs, bool autoSpanOn)
{
    noSpan = pBs == NULL;
    autoSpan = autoSpanOn && !noSpan;
    LCD_Push(); //Store current LCD bitmap
    PanrqExit = 0;
    rqDel = 0; // WK
    CurPos = 3;
    _f1 = (*pFkhz) * 1000;
    _bs = noSpan ? BS2 : (*pBs < BS_COUNT) ? *pBs : BS1000M;
    update_allowed = false;
    bool isUpdated = false;

    UI_Button_t k[P_COUNT];
    k[P_CANCEL] = UI_BarButton(0, "CANCEL", UI_NORMAL);
    k[P_OK] = UI_BarButton(1, "OK", UI_PRIMARY);
    for (int i = 0; i < 12; i++)
        k[P_NUM + i] = (UI_Button_t){.x = NUMKEYX(i % 3), .y = NUMKEYY(i / 3), .w = NUMKEYW, .h = NUMKEYH, .label = numtxt[i], .flags = UI_F_CENTER};
    for (int i = 0; i < 18; i++)
        k[P_BAND + i] = (UI_Button_t){.x = BANDKEYX(i % 6), .y = BANDKEYY(i / 6), .w = BANDKEYW, .h = BANDKEYH, .label = bandtxt[i], .flags = UI_F_CENTER | UI_F_SMALL};
    if (noSpan) // the band keys take the row of the span
        for (int i = 0; i < 18; i++)
        {
            k[P_BAND + i].y = NUMKEYY(0) + (i / 6) * 60;
            k[P_BAND + i].h = NUMKEYY(3) + NUMKEYH - NUMKEYY(0) - 2 * 60;
        }
    for (int i = 0; i < 8; i++)
        k[P_STEP + i] = (UI_Button_t){.x = UI_M + i * (STEPKEYW + 4), .y = 230, .w = STEPKEYW, .h = STEPKEYH, .label = steptxt[i], .flags = UI_F_CENTER | UI_F_SMALL, .repeat = 60};
    k[P_SPREV] = (UI_Button_t){.x = BANDKEYX(0), .y = NUMKEYY(0), .w = 54, .h = NUMKEYH, .label = "<<", .flags = UI_F_CENTER, .repeat = 120};
    k[P_SNEXT] = (UI_Button_t){.x = BANDKEYX(5) - 9, .y = NUMKEYY(0), .w = 54, .h = NUMKEYH, .label = ">>", .flags = UI_F_CENTER, .repeat = 120};
    if (noSpan)
        k[P_SPREV].flags = k[P_SNEXT].flags = UI_F_OFF;

    TOUCH_WaitRelease();
    UI_Begin("");
    UI_DrawButtons(k, P_COUNT);
    Show_F();
    UI_End();

    for (;;)
    {
        const int i = UI_HitTest(k, P_COUNT);
        if (i == P_CANCEL)
            CancelHitCb();
        else if (i == P_OK)
            OKHitCb();
        else if (i == P_NUM + 9)
            LeftHitCb();
        else if (i == P_NUM + 11)
            RightHitCb();
        else if (i >= P_NUM && i < P_BAND)
            DigitHitCb((uint32_t)(numtxt[i - P_NUM][0] - '0'));
        else if (i >= P_BAND && i < P_STEP)
            BandHitCb(i - P_BAND);
        else if (i >= P_STEP && i < P_SPREV)
        {
            if (stepkhz[i - P_STEP] < 0)
                F0_Decr((uint32_t)-stepkhz[i - P_STEP]);
            else
                F0_Incr((uint32_t)stepkhz[i - P_STEP]);
        }
        else if (i == P_SPREV)
            BSPrevHitCb();
        else if (i == P_SNEXT)
            BSNextHitCb();
        if (rqDel == 1)
        {
            LCD_Pop();
            *pFkhz = 0;
            return false;
        }
        if (PanrqExit)
        {
            if (update_allowed && ((_f1 != (*pFkhz) * 1000) || (!noSpan && _bs != *pBs)))
            {
                *pFkhz = _f1 / 1000;
                if (!noSpan)
                    *pBs = _bs;

                // the caller stores what it needs (sweep, generator, ... have their own settings)
                isUpdated = true;
            }
            break;
        }
        Sleep(10);
    }
    Sleep(200); // WK
    //while(TOUCH_IsPressed())
    //    Sleep(0);
    LCD_Pop(); //Restore last saved LCD bitmap

    return isUpdated;
}
