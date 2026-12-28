/*
 *   (c) Yury Kuchura
 *   kuchura@gmail.com
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

#include <stdint.h>
#include <stdio.h>
#include "LCD.h"
#include "dsp.h"
#include "font.h"
#include "touch.h"
#include "gen.h"
#include "config.h"
#include "ui.h"
#include "main.h"
#include "measurement.h"
#include "num_keypad.h"
#include "panfreq.h"
#include "panvswr2.h"
#include "generator.h"
#include "si5351.h"
#include "si5351_hs.h"
#include "FreqCounter.h"
#include "fmmod.h"

#define FM_DEV_HZ 5000 // FM deviation, the tone is 1 kHz
#define FM_LINE_Y 216  // AM / FM status line

extern uint32_t BackGrColor;
extern uint32_t TextColor;
extern uint16_t TimeFlag;

static uint32_t fChanged = 0;
static uint32_t rqExit = 0;
static uint32_t f_maxstep = 500000;
static uint32_t redrawWindow;
static uint32_t fx = 14000000ul; //start frequency, in Hz
static uint32_t fxkHz;           //frequency, in kHz
static BANDSPAN pBs1;
static LCDPoint pt;
static bool mod_AM, mod_FM;
static uint32_t fxG;
void Sleep(uint32_t ms);

uint32_t S2powerDBm[4] = {5, 10, 12, 14}; //rounded output values at 2 MHz

static void ShowModButtons(void);

static void ShowF()
{
    char str[24];
    const unsigned int f = (unsigned int)CFG_GetParam(CFG_PARAM_GEN_F); // Hz
    LCD_FillRect(LCD_MakePoint(0, 48), LCD_MakePoint(284, 82), BackGrColor);
    sprintf(str, "F: %u.%03u %03u MHz", f / 1000000, (f / 1000) % 1000, f % 1000);
    FONT_Write(FONT_FRANBIG, CurvColor, BackGrColor, 8, 49, str);
}

void FDecrG(uint32_t step)
{
    uint32_t MeasurementFreq = CFG_GetParam(CFG_PARAM_GEN_F);
    MeasurementFreq -= step;
    if (MeasurementFreq < CFG_GetParam(CFG_PARAM_BAND_FMIN))
        MeasurementFreq = CFG_GetParam(CFG_PARAM_BAND_FMIN);
    ;
    CFG_SetParam(CFG_PARAM_GEN_F, MeasurementFreq);
    fChanged = 1;
    freqMHzf = MeasurementFreq / 1000000.;
    fxG = MeasurementFreq;
    Sleep(50);
}

void FIncrG(uint32_t step)
{
    uint32_t MeasurementFreq = CFG_GetParam(CFG_PARAM_GEN_F);
    MeasurementFreq += step;
    if (MeasurementFreq > CFG_GetParam(CFG_PARAM_BAND_FMAX))
        MeasurementFreq = CFG_GetParam(CFG_PARAM_BAND_FMAX);
    ;
    CFG_SetParam(CFG_PARAM_GEN_F, MeasurementFreq);
    fChanged = 1;
    freqMHzf = MeasurementFreq / 1000000.;
    fxG = MeasurementFreq;
    Sleep(50);
}

static void GENERATOR_Exit(void)
{
    rqExit = 1;
}

static void GENERATOR_FDecr_500k(void)
{
    FDecrG(f_maxstep);
}
static void GENERATOR_FDecr_100k(void)
{
    FDecrG(100000);
}
static void GENERATOR_FDecr_10k(void)
{
    FDecrG(10000);
}
static void GENERATOR_FDecr_1k(void)
{
    FDecrG(1000);
}
static void GENERATOR_FDecr_100Hz(void) // WK
{
    FDecrG(100);
}
static void GENERATOR_FDecr_10Hz(void) // WK
{
    FDecrG(10);
}

static void GENERATOR_FIncr_10Hz(void)
{
    FIncrG(10);
}

static void GENERATOR_FIncr_100Hz(void)
{
    FIncrG(100);
}

static void GENERATOR_FIncr_1k(void)
{
    FIncrG(1000);
}
static void GENERATOR_FIncr_10k(void)
{
    FIncrG(10000);
}
static void GENERATOR_FIncr_100k(void)
{
    FIncrG(100000);
}
static void GENERATOR_FIncr_500k(void)
{
    FIncrG(f_maxstep);
}

static void GENERATOR_SetFreq(void)
{
    //    TOUCH_WaitRelease(); WK
    fx = CFG_GetParam(CFG_PARAM_GEN_F);
    fxkHz = fx / 1000;
    if (PanFreqWindow(&fxkHz, &pBs1, false))
    {
        //Span or frequency has been changed
        CFG_SetParam(CFG_PARAM_GEN_F, fxkHz * 1000);
    }
    // uint32_t val = NumKeypad(CFG_GetParam(CFG_PARAM_MEAS_F)/1000, BAND_FMIN/1000, CFG_GetParam(CFG_PARAM_BAND_FMAX)/1000, "Set measurement frequency, kHz");
    CFG_Flush();
    redrawWindow = 1;
    Sleep(200);
}

// AM 1 kHz (100 %, square) on / off. The main loop starts and stops it.
void GENERATOR_AM(void)
{
    mod_AM = !mod_AM;
    mod_FM = false;
    ShowModButtons();
    if (!mod_AM)
        LCD_FillRect(LCD_MakePoint(0, FM_LINE_Y), LCD_MakePoint(284, FM_LINE_Y + 16), BackGrColor);
    fChanged = 1; // carrier set again (outputs on), then AM (re)started
}

// FM 1 kHz on / off. The main loop starts and stops the modulation itself.
void GENERATOR_FM(void)
{
    mod_FM = !mod_FM;
    mod_AM = false;
    ShowModButtons();
    if (!mod_FM)
        LCD_FillRect(LCD_MakePoint(0, FM_LINE_Y), LCD_MakePoint(284, FM_LINE_Y + 16), BackGrColor);
    fChanged = 1; // carrier set again, then FM (re)started
}

// Start FM again after the synthesizer was changed
static void FM_Apply(void)
{
    if (mod_AM && !AMMOD_Running() && !AMMOD_Start())
    {
        mod_AM = false;
        ShowModButtons();
        FONT_ClearHalfLine(FONT_FRAN, BackGrColor, FM_LINE_Y);
        FONT_Write(FONT_FRAN, UI_WARN, BackGrColor, 8, FM_LINE_Y, "AM: Si5351 only, no answer");
    }
    if (!mod_FM || FMMOD_Running())
        return;
    if (!FMMOD_Start(CFG_GetParam(CFG_PARAM_GEN_F), FM_DEV_HZ))
    {
        mod_FM = false;
        ShowModButtons();
        FONT_ClearHalfLine(FONT_FRAN, BackGrColor, FM_LINE_Y);
        FONT_Write(FONT_FRAN, UI_WARN, BackGrColor, 8, FM_LINE_Y, "FM: Si5351 only, no answer");
    }
}

static void GENERATOR_Power(void)
{
    CLK2_drive++;
    if (CLK2_drive > 3)
        CLK2_drive = 0;
    Sleep(1);
    TRACK_Beep(1);
    redrawWindow = 1;
    Sleep(100);
}

#define GEN_NBTN 17
static UI_Button_t GEN_btn[GEN_NBTN] = {
    //          x0,  y0, width, height, label
    UI_AREA_BTN(0, 234, 76, 38, "EXIT"),
    UI_AREA_BTN(76, 234, 132, 38, "FREQ"),
    UI_AREA_BTN(208, 234, 96, 38, "POWER"),
    UI_AREA_BTN(304, 234, 88, 38, "AM"),
    UI_AREA_BTN(392, 234, 88, 38, "FM"),
    UI_AREA_BTN(290, 0, 95, 38, "-0.5M"),
    UI_AREA_BTN(290, 38, 95, 38, "-0.1M"),
    UI_AREA_BTN(290, 76, 95, 38, "-10k"),
    UI_AREA_BTN(290, 114, 95, 38, "-1k"),
    UI_AREA_BTN(290, 152, 95, 38, "-0.1k"),
    UI_AREA_BTN(290, 190, 95, 38, "-10Hz"),
    UI_AREA_BTN(385, 190, 95, 38, "+10Hz"),
    UI_AREA_BTN(385, 152, 95, 38, "+0.1k"),
    UI_AREA_BTN(385, 114, 95, 38, "+1k"),
    UI_AREA_BTN(385, 76, 95, 38, "+10k"),
    UI_AREA_BTN(385, 38, 95, 38, "+0.1M"),
    UI_AREA_BTN(385, 0, 95, 38, "+0.5M"),
};
static void (*const GEN_act[GEN_NBTN])(void) = {
    GENERATOR_Exit, GENERATOR_SetFreq, GENERATOR_Power, GENERATOR_AM, GENERATOR_FM,
    GENERATOR_FDecr_500k, GENERATOR_FDecr_100k, GENERATOR_FDecr_10k, GENERATOR_FDecr_1k,
    GENERATOR_FDecr_100Hz, GENERATOR_FDecr_10Hz, GENERATOR_FIncr_10Hz, GENERATOR_FIncr_100Hz,
    GENERATOR_FIncr_1k, GENERATOR_FIncr_10k, GENERATOR_FIncr_100k, GENERATOR_FIncr_500k};

static void ShowModButtons(void)
{
    GEN_btn[3].style = mod_AM ? UI_SELECTED : UI_NORMAL;
    GEN_btn[4].style = mod_FM ? UI_SELECTED : UI_NORMAL;
    UI_DrawButtons(&GEN_btn[3], 2);
}

static DSP_RX rx;

void GENERATOR_Window_Proc(void)
{
    int k, SignalGood;
    uint32_t speedcnt = 0;

    CLK2_drive = 3; // 8 mA
    mod_AM = false;
    mod_FM = false;
    FMMOD_Stop();
    TOUCH_WaitRelease();
    SetColours();
    {
        uint32_t fbkup = CFG_GetParam(CFG_PARAM_GEN_F);
        if (!(fbkup >= BAND_FMIN && fbkup <= CFG_GetParam(CFG_PARAM_BAND_FMAX) && (fbkup % 1000) == 0))
        {
            CFG_SetParam(CFG_PARAM_GEN_F, 14000000);
            CFG_Flush();
        }
    }
    redrawWindow = 0;
    int cfgDirty = 0; // frequency changed, saved once the finger is up
GENERATOR_REDRAW:
    FMMOD_Stop(); // the synthesizer is set again below
    k = 99;
    SignalGood = 0;
    GEN_SetMeasurementFreq(CFG_GetParam(CFG_PARAM_GEN_F));
    GEN_SetClk2Freq(CFG_GetParam(CFG_PARAM_GEN_F)); // ***********

    LCD_BeginFrame();
    LCD_FillAll(BackGrColor);
    GEN_btn[3].style = GEN_btn[4].style = UI_NORMAL;
    UI_DrawButtons(GEN_btn, GEN_NBTN);
    FONT_Write(FONT_FRANBIG, TextColor, BackGrColor, 8, 4, "RF generator");
    ShowF();
    LCD_EndFrame();

    f_maxstep = 500000;
    rqExit = 0;
    fChanged = 1; // WK
    redrawWindow = 0;
    while (1)
    {
        if (TOUCH_Poll(&pt))
        {
            if ((FMMOD_Running() || AMMOD_Running()) && UI_FindButton(GEN_btn, GEN_NBTN, pt) >= 0)
                FMMOD_Stop(); // the button may change the synthesizer (I2C bus)
            const int hit = UI_HitHeld(GEN_btn, GEN_NBTN, pt);
            if (hit >= 0)
            {
                GEN_act[hit]();
                if (rqExit)
                {
                    if (cfgDirty)
                        CFG_Flush();
                    FMMOD_Stop();
                    mod_FM = false;
                    mod_AM = false;
                    CLK2_drive = 3; // 8 mA
                    GEN_SetMeasurementFreq(0);
                    GEN_SetClk2Freq(0);
                    return; // Back to main menu
                }

                speedcnt++;
                if (speedcnt < 5)
                    Sleep(500); // WK
                else
                    Sleep(200); // WK
                if (speedcnt > 50)
                {
                    speedcnt--;
                    f_maxstep = 2000000;
                }
            }
        }
        else if (cfgDirty)
        { // finger up: save once, not at every step of a held button
            cfgDirty = 0;
            CFG_Flush();
        }
        if (redrawWindow)
        {
            redrawWindow = 0;
            goto GENERATOR_REDRAW;
        }
        if (fChanged)
        {
            fChanged = 0;
            ShowF();
            GEN_SetMeasurementFreq(CFG_GetParam(CFG_PARAM_GEN_F));
            GEN_SetClk2Freq(CFG_GetParam(CFG_PARAM_GEN_F)); // ***********
            cfgDirty = 1;                                   // saved after release
        }
        FM_Apply();
        if (FMMOD_Running() && k % 20 == 0)
        {
            FONT_ClearHalfLine(FONT_FRAN, BackGrColor, FM_LINE_Y);
            FONT_Printf(8, FM_LINE_Y, "FM 1 kHz, dev %d kHz, %lu upd/s", FM_DEV_HZ / 1000, (unsigned long)FMMOD_UpdatesPerSec());
        }
        if (AMMOD_Running() && k % 20 == 0)
        {
            FONT_ClearHalfLine(FONT_FRAN, BackGrColor, FM_LINE_Y);
            FONT_Printf(8, FM_LINE_Y, "AM 1 kHz (100 %%, square), %lu upd/s", (unsigned long)FMMOD_UpdatesPerSec());
        }
        Sleep(50);
        k++;
        if (k >= 100)
        {
            k = 0;
            //Measure without changing current frequency and without OSL
            DSP_Measure(0, 1, 0, GEN_Scans(0, CFG_GetParam(CFG_PARAM_MEAS_NSCANS)));

            FONT_SetAttributes(FONT_FRAN, TextColor, BackGrColor);
            FONT_ClearHalfLine(FONT_FRAN, BackGrColor, 100);
            FONT_Printf(8, 100, "Raw Vi: %.2f mV, Vv: %.2f mV Diff %.2f dB", DSP_MeasuredMagImv(),
                        DSP_MeasuredMagVmv(), DSP_MeasuredDiffdB());
            FONT_ClearHalfLine(FONT_FRAN, BackGrColor, 120);
            FONT_Printf(8, 120, "Raw phase diff: %.1f deg", DSP_MeasuredPhaseDeg());

            rx = DSP_MeasuredZ();
            FONT_ClearHalfLine(FONT_FRAN, BackGrColor, 140);
            FONT_Printf(8, 140, "Raw R: %.1f X: %.1f", crealf(rx), cimagf(rx));
            //if (DSP_MeasuredMagVmv() > 1.f){
            if (DSP_MeasuredMagVmv() > 0.3f)
            {
                if (SignalGood == 0)
                {
                    FONT_Write(FONT_FRAN, Color1, BackGrColor, 8, 160, "Signal OK   ");
                    SignalGood = 1;
                }
            }
            else
            {
                if (SignalGood == 1)
                {
                    FONT_Write(FONT_FRAN, LCD_RED, BackGrColor, 8, 160, "No signal  ");
                    SignalGood = 0;
                }
            }
            DSP_Measure(0, 1, 1, GEN_Scans(0, CFG_GetParam(CFG_PARAM_MEAS_NSCANS)));
            rx = DSP_MeasuredZ();
            FONT_ClearHalfLine(FONT_FRAN, BackGrColor, 180);
            FONT_Printf(8, 180, "With OSL R: %.1f X: %.1f", crealf(rx), cimagf(rx));
            FONT_Printf(8, 200, "Output Power S2 (approx.:) %2d dBm", S2powerDBm[CLK2_drive]);
        }
    }
}
