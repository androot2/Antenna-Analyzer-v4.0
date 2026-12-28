/*
 *   (c) Yury Kuchura
 *   kuchura@gmail.com
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

#include <stdint.h>
#include <stdio.h>
#include <math.h>
#include <complex.h>
#include <string.h>
#include "config.h"
#include "LCD.h"
#include "font.h"
#include "touch.h"
#include "ui.h"
#include "main.h"
#include "dsp.h"
#include "gen.h"
#include "stm32f746xx.h"
#include "oslfile.h"
#include "stm32746g_discovery_lcd.h"
#include "match.h"
#include "num_keypad.h"
#include "screenshot.h"
#include "smith.h"
#include "measurement.h"
#include "panfreq.h"
#include "panvswr2.h"
#include "bitmaps/bitmaps.h"
#include "sound.h"

//==============================================================================
static uint8_t MeasRqExit = 0;
static uint8_t MeasRedrawWindow = 0;
static uint8_t fChanged = 0;
static uint8_t isMatch = 0;
static uint32_t meas_maxstep = 500000;
static float vswr500[100];
static float complex zFine500[100] = {0};
static uint8_t DrawFine;
static int parallel;
static unsigned int freqOld = 0;

#define SCAN_ORIGIN_X 20
#define SCAN_ORIGIN_Y 209


static void ShowF()
{
    char str[50];
    unsigned int freq = (unsigned int)(CFG_GetParam(CFG_PARAM_MEAS_F) / 1000);
    if (freqOld == freq)
        return;
    freqOld = freq;
    sprintf(str, "F: %u.%03u MHz", freq / 1000, freq % 1000); // freq in kHz

    LCD_FillRect(LCD_MakePoint(80, 35), LCD_MakePoint(214, 72), BackGrColor);
    FONT_Write(FONT_FRANBIG, LCD_RGB(255, 127, 39), BackGrColor, 0, 36, str); // WK
    GEN_SetMeasurementFreq(CFG_GetParam(CFG_PARAM_MEAS_F));
}

void MEASUREMENT_ParSerial(void)
{
    if (parallel == 1)
        parallel = 0;
    else
        parallel = 1;
    MeasRedrawWindow = 1;
    TOUCH_WaitRelease();
}

void DrawSmallSmith(int X0, int Y0, int R, float complex rx)
{

    LCD_FillRect(LCD_MakePoint(X0 - R - 20, Y0 - R - 5), LCD_MakePoint(LCD_GetWidth() - 3, LCD_GetHeight() - 5), BackGrColor);
    float complex G = OSL_GFromZ(rx, CFG_GetParam(CFG_PARAM_R0));

    if (isMatch)
    { //Print LC match
        X0 = X0 - R - 20;
        Y0 -= R;
        FONT_Print(FONT_FRAN, Color1, BackGrColor, X0, Y0, "  LC match for SRC Z0 = %d Ohm", CFG_GetParam(CFG_PARAM_R0));
        Y0 += FONT_GetHeight(FONT_FRAN) + 4;
        FONT_Write(FONT_FRAN, TextColor, BackGrColor, X0, Y0, "SrcParallel       Serial     LoadParallel");
        Y0 += FONT_GetHeight(FONT_FRAN) + 4;
        MATCH_Calc(X0, Y0, rx);
        return;
    }

    SMITH_DrawGrid(X0, Y0, R, Color2, BackGrColor, SMITH_R50 | SMITH_Y50 | SMITH_R25 | SMITH_R10 | SMITH_R100 | SMITH_R200 | SMITH_J50 | SMITH_J100 | SMITH_J200 | SMITH_J25 | SMITH_J10);
    SMITH_DrawLabels(TextColor, BackGrColor, SMITH_R50 | SMITH_R25 | SMITH_R10 | SMITH_R100 | SMITH_R200 | SMITH_J50 | SMITH_J100 | SMITH_J200 | SMITH_J25 | SMITH_J10);

    //Draw mini-scan points
    uint32_t i;
    int x, y;
    float complex Gx = 0.f + 0.fi;
    //SMITH_ResetStartPoint();// WK

    for (i = 0; i < 100; i++)
    {
        if (TOUCH_IsPressed())
            return;
        if (crealf(zFine500[i]) != 9999.)
        {
            Gx = OSL_GFromZ(zFine500[i], CFG_GetParam(CFG_PARAM_R0));
            SMITH_DrawG(i, Gx, CurvColor);
        }
        else
            SMITH_DrawG(800, Gx, CurvColor); // trick, to write lastoffsets
    }

    x = (int)(crealf(G) * R) + X0;
    y = Y0 - (int)(cimagf(G) * R);
    /*if(LCD_Get_Orientation()==1){
        x=479-x;
        y=271-y;
    }*/
    LCD_FillRect(LCD_MakePoint(x - 3, y - 3), LCD_MakePoint(x + 3, y + 3), CurvColor); // Set Cursor
}
void InitScan500(void)
{
    int l;
    for (l = 0; l < 100; l++)
    {
        zFine500[l] = 9999.f + 0.f * I;
        vswr500[l] = 9999.f;
    }
}

//Scan VSWR in +/- 500 kHz range around measurement frequency with 100 kHz step, to draw a small graph below the measurement
void Scan500(int i, int k)
{
    DSP_RX RX;
    int fq = (int)CFG_GetParam(CFG_PARAM_MEAS_F) + (5 * i + k - 50) * 10000;
    if (fq >= BAND_FMIN) // f >= 100 kHz
    {
        GEN_SetMeasurementFreq(fq);
        Sleep(2); // was 10
        DSP_Measure(fq, 1, 1, GEN_Scans(fq, CFG_GetParam(CFG_PARAM_MEAS_NSCANS)));
        RX = zFine500[5 * i + k] = DSP_MeasuredZ();
        vswr500[5 * i + k] = DSP_CalcVSWR(RX);
    }
    else
    {
        vswr500[5 * i + k] = 9999.f;
    }

    /* if(LCD_Get_Orientation()==1)
      LCD_Line(LCD_MakePoint(479-SCAN_ORIGIN_X, 271-SCAN_ORIGIN_Y-20), LCD_MakePoint(479-SCAN_ORIGIN_X - i * 10, 271-SCAN_ORIGIN_Y-20), LCD_GREEN);
    else*/
    LCD_Line(LCD_MakePoint(SCAN_ORIGIN_X, SCAN_ORIGIN_Y + 20), LCD_MakePoint(SCAN_ORIGIN_X + i * 10, SCAN_ORIGIN_Y + 20), LCD_GREEN);
}

static float MeasMagDif;
//Display measured data
static void MeasurementModeDraw(DSP_RX rx)
{
    float VSWR = DSP_CalcVSWR(rx);
    float r = fabsf(crealf(rx));
    float im = cimagf(rx);
    float rp = 0.f, xp = 0.f;
    if (r > 0.05)
        rp = r + im * (im / r);
    else
        rp = 10000.0;
    if (im * im > 0.0025)
        xp = im + r * (r / im);
    else
        im = 10000.0;
    if (parallel == 1)
    {
        r = rp;
        im = xp;
    }
    char str[40] = "";
    MeasMagDif = DSP_MeasuredDiffdB();
    sprintf(str, "Magnitude diff %.2f dB     ", MeasMagDif);
    UI_Box(1, 64, 274, 90, BackGrColor, UI_EDGE, 1);
    if (parallel == 1)
    {
        if (r >= 5000.0f)
            sprintf(str, "Rp > 5k ");
        else if (r >= 999.5f)
            sprintf(str, "Rp:%.1f k ", r / 1000.0f);
        else if (r >= 99.5f)
            sprintf(str, "Rp: %.1f ", r);
        else
            sprintf(str, "Rp: %.2f ", r);
        if (fabsf(im) >= 5000.0f)
            sprintf(&str[strlen(str)], "|Xp| > 5k");
        else if (fabsf(im) > 999.5f)
            sprintf(&str[strlen(str)], "Xp:%.1f k", im / 1000.0f);
        else if (fabsf(im) >= 199.5f)
            sprintf(&str[strlen(str)], "Xp: %.1f", im);
        else
            sprintf(&str[strlen(str)], "Xp: %.2f", im);
    }
    else
    {
        if (r >= 5000.0f)
            sprintf(str, "Rs > 5k ");
        else if (r >= 999.5f)
            sprintf(str, "Rs:%.1f k ", r / 1000.0f);
        else if (r >= 99.5f)
            sprintf(str, "Rs: %.1f ", r);
        else
            sprintf(str, "Rs: %.2f ", r);
        if (fabsf(im) >= 5000.0f)
            sprintf(&str[strlen(str)], "|Xs| > 5k");
        else if (fabsf(im) > 999.5f)
            sprintf(&str[strlen(str)], "Xs:%.1f k", im / 1000.0f);
        else if (fabsf(im) >= 199.5f)
            sprintf(&str[strlen(str)], "Xs: %.1f", im);
        else
            sprintf(&str[strlen(str)], "Xs: %.2f", im);
    }

    FONT_Write(FONT_FRANBIG, TextColor, BackGrColor, 8, 93, str);

    //    FONT_ClearHalfLine(FONT_FRANBIG, BackGrColor, 62);
    if (VSWR > 100.0)
        sprintf(str, "VSWR: %.0f (Z0 %d)", VSWR, (int)CFG_GetParam(CFG_PARAM_R0));
    else
        sprintf(str, "VSWR: %.1f (Z0 %d)   ", VSWR, (int)CFG_GetParam(CFG_PARAM_R0));
    FONT_Write(FONT_FRANBIG, TextColor, BackGrColor, 8, 65, str);

    if (im >= 0)
    {
        //calculate equivalent capacity and inductance (if XX is big enough)
        if ((im > 1.0) && (im < 5000.0f)) // XX > 2.0 && XX < 1500.
        {
            float Luh = 1e6 * fabsf(im) / (2.0 * 3.1415926 * GEN_GetLastFreq());
            if (parallel == 1)
                sprintf(str, "Lp= %.2f uH   ", Luh);
            else
                sprintf(str, "Ls= %.2f uH   ", Luh);
        }
        else
        {
            if (parallel == 1)
                sprintf(str, "Lp out of range");
            else
                sprintf(str, "Ls out of range");
        }
    }
    else
    {
        if ((im < -1.0) && (im > -5000.0f))
        {
            float Cpf = 1e12 / (2.0 * 3.1415926 * GEN_GetLastFreq() * fabs(im));
            if (parallel == 1)
                sprintf(str, "Cp= %.0f pF    ", Cpf);
            else
                sprintf(str, "Cs= %.0f pF   ", Cpf);
        }
        else
        {
            if (parallel == 1)
                sprintf(str, "Cp out of range");
            else
                sprintf(str, "Cs out of range");
        }
    }
    FONT_Write(FONT_FRANBIG, Color1, BackGrColor, 8, 121, str);

    //Calculated matched cable loss at this frequency
    FONT_ClearHalfLine(FONT_FRAN, BackGrColor, 158);
    float ga = cabsf(OSL_GFromZ(rx, CFG_GetParam(CFG_PARAM_R0))); //G amplitude
    if (ga > 0.01)
    {
        float cl = -10. * log10f(ga);
        if (cl < 0.001f)
            cl = 0.f;
        sprintf(str, "MCL: %.2f dB  |Z|: %.1f", cl, cabsf(rx));
        FONT_Write(FONT_FRAN, Color1, BackGrColor, 0, 158, str);
    }
}

//Draw a small (100x30 pixels) VSWR graph for data collected by Scan500()
static void MeasurementModeGraph(DSP_RX in)
{
    LCDPoint p1, p2;
    int idx = 0;
    float vswr;

    LCD_FillRect(LCD_MakePoint(SCAN_ORIGIN_X, SCAN_ORIGIN_Y - 9), LCD_MakePoint(SCAN_ORIGIN_X + 200, SCAN_ORIGIN_Y + 21), BackGrColor); // Graph rectangle

    //LCD_FillRect(LCD_MakePoint(SCAN_ORIGIN_X,   SCAN_ORIGIN_Y -  9), LCD_MakePoint(SCAN_ORIGIN_X + 200, SCAN_ORIGIN_Y + 21), BackGrColor); // Graph rectangle
    LCD_Line(LCD_MakePoint(SCAN_ORIGIN_X + 100, SCAN_ORIGIN_Y + 1), LCD_MakePoint(SCAN_ORIGIN_X + 100, SCAN_ORIGIN_Y + 11), TextColor); // Measurement frequency line
    LCD_Line(LCD_MakePoint(SCAN_ORIGIN_X + 50, SCAN_ORIGIN_Y + 1), LCD_MakePoint(SCAN_ORIGIN_X + 50, SCAN_ORIGIN_Y + 11), TextColor);
    LCD_Line(LCD_MakePoint(SCAN_ORIGIN_X + 150, SCAN_ORIGIN_Y + 1), LCD_MakePoint(SCAN_ORIGIN_X + 150, SCAN_ORIGIN_Y + 11), TextColor);
    LCD_Line(LCD_MakePoint(SCAN_ORIGIN_X, SCAN_ORIGIN_Y + 17), LCD_MakePoint(SCAN_ORIGIN_X + 200, SCAN_ORIGIN_Y + 17), TextColor); // VSWR 2.0 line
    for (idx = 0; idx < 100; idx++)
    {
        if (TOUCH_IsPressed())
            return;
        vswr = vswr500[idx];
        if (vswr != 9999.0)
        {
            if (vswr > 12.0 || isnan(vswr) || isinf(vswr) || vswr < 1.0) //Graph limit is VSWR 3.0
                vswr = 12.0;
            vswr = 10.2f * log10f(vswr); // smooth curve ** WK **                                               //Including uninitialized values

            if (idx == 0)
                p1 = LCD_MakePoint(SCAN_ORIGIN_X + (idx - 1) * 2, SCAN_ORIGIN_Y + 11 - (int)((vswr * 30 - 140) / 11));
            else
            {
                p2 = LCD_MakePoint(SCAN_ORIGIN_X + idx * 2, SCAN_ORIGIN_Y + 11 - (int)((vswr * 30 - 140) / 11));
                LCD_Line(p1, p2, CurvColor);
                LCD_Line((LCDPoint){p1.x, p1.y + 1}, (LCDPoint){p2.x, p2.y + 1}, CurvColor);
                p1 = p2;
            }
        }
        else if (idx == 0)
            p1 = LCD_MakePoint(SCAN_ORIGIN_X - 2, SCAN_ORIGIN_Y - 9);
    }
}

static void MEASUREMENT_Exit(void)
{
    MeasRqExit = 1;
}
static uint32_t fx = 14000000ul; //Scan range start frequency, in Hz

void FDecr(uint32_t step)
{
    uint32_t MeasurementFreq = CFG_GetParam(CFG_PARAM_MEAS_F);
    MeasurementFreq -= step;
    if (MeasurementFreq < CFG_GetParam(CFG_PARAM_BAND_FMIN))
        MeasurementFreq = CFG_GetParam(CFG_PARAM_BAND_FMIN);
    ;
    CFG_SetParam(CFG_PARAM_MEAS_F, MeasurementFreq);
    fChanged = 1;
    freqMHzf = MeasurementFreq / 1000000.;
    fx = MeasurementFreq;
    Sleep(50);
}

void FIncr(uint32_t step)
{
    uint32_t MeasurementFreq = CFG_GetParam(CFG_PARAM_MEAS_F);
    MeasurementFreq += step;
    if (MeasurementFreq > CFG_GetParam(CFG_PARAM_BAND_FMAX))
        MeasurementFreq = CFG_GetParam(CFG_PARAM_BAND_FMAX);
    ;
    CFG_SetParam(CFG_PARAM_MEAS_F, MeasurementFreq);
    fChanged = 1;
    freqMHzf = MeasurementFreq / 1000000.;
    fx = MeasurementFreq;
    Sleep(50);
}

static void MEASUREMENT_FDecr_500k(void)
{
    FDecr(meas_maxstep);
}
static void MEASUREMENT_FDecr_100k(void)
{
    FDecr(100000);
}
static void MEASUREMENT_FDecr_10k(void)
{
    FDecr(10000);
}
static void MEASUREMENT_FIncr_10k(void)
{
    FIncr(10000);
}
static void MEASUREMENT_FIncr_100k(void)
{
    FIncr(100000);
}
static void MEASUREMENT_FIncr_500k(void)
{
    FIncr(meas_maxstep);
}
static void MEASUREMENT_SmithMatch(void)
{
    isMatch = !isMatch;
    MeasRedrawWindow = 1;
    TOUCH_WaitRelease(); // WK
    Sleep(10);
}

static uint32_t fxkHz; //Scan range start frequency, in kHz
static BANDSPAN pBs1;

static void MEASUREMENT_SetFreq(void)
{
    //    TOUCH_WaitRelease(); WK
    fx = CFG_GetParam(CFG_PARAM_MEAS_F);
    fxkHz = fx / 1000;
    if (PanFreqWindow(&fxkHz, &pBs1, false))
    {
        //Span or frequency has been changed
        CFG_SetParam(CFG_PARAM_MEAS_F, fxkHz * 1000);
    }
    // uint32_t val = NumKeypad(CFG_GetParam(CFG_PARAM_MEAS_F)/1000, BAND_FMIN/1000, CFG_GetParam(CFG_PARAM_BAND_FMAX)/1000, "Set measurement frequency, kHz");
    freqMHzf = fxkHz / 1000.;
    CFG_Flush();
    fChanged = 1;
    Sleep(200);
}

static void DrawBottomButtons(void);

static void MEASUREMENT_Screenshot(void)
{
    char *fname = 0;
    fname = SCREENSHOT_SelectFileName();

    if (strlen(fname) == 0)
        return;

    SCREENSHOT_DeleteOldest();
    LCD_FillRect(LCD_MakePoint(0, 236), LCD_MakePoint(276, 271), BackGrColor); // date and file name instead of the buttons
    Date_Time_Stamp();
    if (CFG_GetParam(CFG_PARAM_SCREENSHOT_FORMAT))
        SCREENSHOT_SavePNG(fname);
    else
        SCREENSHOT_Save(fname);
    LCD_FillRect(LCD_MakePoint(0, 236), LCD_MakePoint(479, 271), BackGrColor);
    UI_Box(277, 90, 203, 182, BackGrColor, UI_EDGE, 1);
    DrawBottomButtons();
    MeasRedrawWindow = 1; // draws the chart again
}

// The first six buttons are the frequency steps at the top, see DrawHeader()
#define SMALL_BTN(x0, y0, width, height, txt) \
    {.x = (x0) + 1, .y = (y0) + 1, .w = (width) - 2, .h = (height) - 2, .label = (txt), .flags = UI_F_CENTER | UI_F_SMALL}
#define FREQ_STEP_BTNS                                                        \
    SMALL_BTN(0, 0, 80, 35, "-500 kHz"), SMALL_BTN(80, 0, 80, 35, "-100 kHz"),   \
        SMALL_BTN(160, 0, 80, 35, "-10 kHz"), SMALL_BTN(240, 0, 80, 35, "+10 kHz"), \
        SMALL_BTN(320, 0, 80, 35, "+100 kHz"), SMALL_BTN(400, 0, 80, 35, "+500 kHz")
#define FREQ_STEP_ACTS                                                      \
    MEASUREMENT_FDecr_500k, MEASUREMENT_FDecr_100k, MEASUREMENT_FDecr_10k, \
        MEASUREMENT_FIncr_10k, MEASUREMENT_FIncr_100k, MEASUREMENT_FIncr_500k

#define MEAS_NBTN 12
static UI_Button_t MeasBtn[MEAS_NBTN] = {
    FREQ_STEP_BTNS,
    UI_AREA_BTN(0, 236, 72, 36, "EXIT"),
    UI_AREA_BTN(72, 236, 102, 36, "FREQ"),
    UI_AREA_BTN(174, 236, 102, 36, "SNAP"),
    SMALL_BTN(278, 58, 100, 31, "LC MATCH"),                       // label set in the loop
    {.x = 278, .y = 90, .w = 201, .h = 181, .flags = UI_F_HIDDEN}, // Smith chart
    {.x = 1, .y = 63, .w = 244, .h = 89, .flags = UI_F_HIDDEN},    // parallel / serial
};
static void (*const MeasAct[MEAS_NBTN])(void) = {
    FREQ_STEP_ACTS, MEASUREMENT_Exit, MEASUREMENT_SetFreq, MEASUREMENT_Screenshot,
    MEASUREMENT_SmithMatch, MEASUREMENT_SmithMatch, MEASUREMENT_ParSerial};

// A tap on the measurement window: 1 if a button was hit (and its action run)
static int MeasHit(LCDPoint pt)
{
    const int i = UI_HitHeld(MeasBtn, MEAS_NBTN, pt);
    if (i < 0)
        return 0;
    MeasAct[i]();
    return 1;
}

static void DrawBottomButtons(void)
{
    UI_DrawButtons(&MeasBtn[6], 3);
}

static void DrawHeader(void)
{
    UI_DrawButtons(MeasBtn, 6);
}

//Measurement mode window. To change it to VSWR tap the lower part of display.
//To change frequency, in steps of +/- 500, 100 and 10 kHz, tap top part of the display,
//the step depends on how far you tap from the center.

void Single_Frequency_Proc(void)
{
    float delta, r, im;
    uint32_t fbkup, f_mess;

    int l, k;
    uint32_t speedcnt = 0;
    bool first = true;
    DSP_RX rx, rx0, rmid;
    LCDPoint pt;
    parallel = 0; // selects parallel/serial calculation
    DrawFine = 0;
    MeasRqExit = 0;
    MeasRedrawWindow = 0;
    fChanged = 1;
    isMatch = 0;
    SetColours();
    BSP_LCD_SelectLayer(0);
    LCD_FillAll(BackGrColor);
    BSP_LCD_SelectLayer(1);
    LCD_FillAll(BackGrColor);
    LCD_ShowActiveLayerOnly();

    //Load saved middle frequency value from BKUP registers 2, 3
    //to MeasurementFreq
    TOUCH_WaitRelease();
    fbkup = CFG_GetParam(CFG_PARAM_MEAS_F);
    if (!(fbkup >= BAND_FMIN &&
          fbkup <= CFG_GetParam(CFG_PARAM_BAND_FMAX) &&
          (fbkup % 1000) == 0))
    {
        CFG_SetParam(CFG_PARAM_MEAS_F, 14000000ul);
        CFG_Flush();
    }

    LCD_FillRect(LCD_MakePoint(1, 1), LCD_MakePoint(479, 271), BackGrColor); // Graph rectangle
    if (-1 == OSL_GetSelected())
    {
        FONT_Write(FONT_FRANBIG, LCD_RED, BackGrColor, 80, 120, "No calibration file selected!");
        Sleep(200);
    }

    DrawBottomButtons();
    DrawHeader();
    //Smith chart area
    UI_Box(277, 90, 203, 182, BackGrColor, UI_EDGE, 1);

    freqOld = 0; //to ensure that frequency is shown in next step
    ShowF();

    //   LCD_Rectangle(LCD_MakePoint(SCAN_ORIGIN_X - 1, SCAN_ORIGIN_Y-10), LCD_MakePoint(SCAN_ORIGIN_X + 201, SCAN_ORIGIN_Y + 22), LCD_BLUE);
    InitScan500();

    //MEASUREMENT_REDRAW:
    for (;;)
    {
        while (TOUCH_Poll(&pt))
        {
            if (MeasHit(pt))
            { //any button pressed?
                if (fChanged)
                {
                    MeasRedrawWindow = 1;
                    ShowF();
                }
                if (MeasRqExit + MeasRedrawWindow)
                    break;
            }
            speedcnt++;
            if (speedcnt < 20)
                Sleep(100);
            else
                Sleep(30);
            if (speedcnt > 50)
                meas_maxstep = 2000000;
        }

        MeasRedrawWindow = 0;
        LCD_FillRect(LCD_MakePoint(SCAN_ORIGIN_X, SCAN_ORIGIN_Y - 9), LCD_MakePoint(SCAN_ORIGIN_X + 200, SCAN_ORIGIN_Y + 21), BackGrColor); // Graph rectangle
        LCD_Rectangle(LCD_MakePoint(SCAN_ORIGIN_X - 5, SCAN_ORIGIN_Y - 10), LCD_MakePoint(SCAN_ORIGIN_X + 201, SCAN_ORIGIN_Y + 22), UI_EDGE);
        MeasBtn[9].label = isMatch ? "SMITH" : "LC MATCH";
        UI_DrawButton(&MeasBtn[9], 0);
        FONT_Write(FONT_FRAN, TextColor, BackGrColor, SCAN_ORIGIN_X - 20, SCAN_ORIGIN_Y - 35, "VSWR (1.0 ... 12.0), F +/- 500 kHz, step 10 kHz:");
        ShowF();
        if (-1 == OSL_GetSelected())
        {
            FONT_Write(FONT_FRAN, LCD_RED, BackGrColor, 385, 54, "No OSL"); // WK
        }
        else
        {
            OSL_CorrectZ(BAND_FMIN, 0 + 0 * I); //To force lazy loading OSL file if it has not been loaded yet
            if (OSL_IsSelectedValid())
            {
                FONT_Print(FONT_FRAN, Color1, BackGrColor, 385, 54, "OSL: %s, OK", OSL_GetSelectedName()); // WK
            }
            else
            {
                FONT_Print(FONT_FRAN, UI_ACC, BackGrColor, 385, 54, "OSL: %s, BAD", OSL_GetSelectedName()); // WK
            }
        }

        if (OSL_IsErrCorrLoaded())
        {
            FONT_Write(FONT_FRAN, Color1, BackGrColor, 385, 70, "HW cal: OK"); // WK
        }
        else
        {
            FONT_Write(FONT_FRAN, LCD_RED, BackGrColor, 385, 70, "HW cal: NO"); // WK
        }
        f_mess = CFG_GetParam(CFG_PARAM_MEAS_F);
        GEN_SetMeasurementFreq(f_mess);
        DSP_Measure(f_mess, 1, 1, 1);
        Sleep(2);
        rmid = rx = DSP_MeasuredZ();

        DrawSmallSmith(380, 180, 80, rx);
        MeasurementModeDraw(rx);

        if (MeasMagDif >= 10.5f)
        { // nothing connected: wait a second, but a touch ends the wait at
          // once (the loop below reads it), so that no tap is lost
            for (int t = 0; t < 100 && !TOUCH_IsPressed(); t++)
                Sleep(10);
        }
        speedcnt = 0; // ********************** ??
                      //Main window cycle
        l = k = 0;
        while (!MeasRedrawWindow)
        {
            while (TOUCH_Poll(&pt))
            {
                if (MeasHit(pt))
                { //any button pressed?
                    if (fChanged)
                    {
                        MeasRedrawWindow = 1;
                        ShowF();
                    }
                    if (MeasRqExit + MeasRedrawWindow)
                        break;
                }
                speedcnt++;
                if (speedcnt < 20)
                    Sleep(100);
                else
                    Sleep(30);
                if (speedcnt > 50)
                    meas_maxstep = 2000000;
            }
            Scan500(l++, k);

            f_mess = CFG_GetParam(CFG_PARAM_MEAS_F);
            GEN_SetMeasurementFreq(f_mess);
            Sleep(2);
            DSP_Measure(f_mess, 1, 1, GEN_Scans(f_mess, CFG_GetParam(CFG_PARAM_MEAS_NSCANS)));
            rx0 = DSP_MeasuredZ();
            if (first || (l == 1))
            {
                first = false;
                rmid = rx0;
            }
            else
            {
                r = crealf(rx0);
                im = cimagf(rx0);
                rmid = 0.95 * crealf(rmid) + 0.05f * r + I * (0.95f * cimagf(rmid) + 0.05f * im);
            }
            if (l >= 20)
            {
                l = 0;
                k = (k + 2) % 5; //0 2 4 1 3 0...

                MeasurementModeDraw(rmid);
                if (MeasMagDif < 10.5f)
                {
                    DrawSmallSmith(380, 180, 80, rx);
                    MeasurementModeGraph(rx);
                }
                else
                    Sleep(10); // open - nothing connected
            }

            // DSP_Measure(CFG_GetParam(CFG_PARAM_MEAS_F), 1, 1, CFG_GetParam(CFG_PARAM_MEAS_NSCANS));
            // rx0 = DSP_MeasuredZ();
            delta = fabsf(crealf(rx0) - crealf(rx));
            delta += fabsf(cimagf(rx0) - cimagf(rx));
            delta = delta / (crealf(rx0) + crealf(rx));
            if (delta > 0.4)
            { // was 0.06
                MeasRedrawWindow = 1;
                InitScan500();
                rx = rx0;
            }
            //if (DSP_MeasuredMagVmv() < 1.)
            if (DSP_MeasuredMagVmv() < 0.3f)
            {
                FONT_Write(FONT_FRAN, LCD_RED, BackGrColor, 385, 38, "No signal  "); // WK
            }
            else
            {
                FONT_Write(FONT_FRAN, Color1, BackGrColor, 385, 38, "Signal OK  "); // WK
            }

            uint32_t speedcnt = 0;
            meas_maxstep = 500000;

            while (TOUCH_Poll(&pt))
            {
                if (MeasHit(pt))
                { //any button pressed?
                    if (fChanged)
                    {
                        MeasRedrawWindow = 1;
                        ShowF();
                    }
                    if (MeasRqExit + MeasRedrawWindow)
                        break;
                }
                speedcnt++;
                if (speedcnt < 20)
                    Sleep(100);
                else
                    Sleep(30);
                if (speedcnt > 50)
                    meas_maxstep = 2000000;
            }

            if (MeasRqExit)
            {
                GEN_SetMeasurementFreq(0); // the EXIT button has clicked already
                return;
            }
            speedcnt = 0;
            meas_maxstep = 500000;
            if (fChanged)
            {
                MeasRedrawWindow = 1;
                InitScan500();
                CFG_Flush();
                fChanged = 0;
            }
            Sleep(5);
        }
    }
}

void setup_GPIO(void) // GPIO I Pin 2 for buzzer
{
    GPIO_InitTypeDef gpioInitStructure;

    __HAL_RCC_GPIOI_CLK_ENABLE();
    gpioInitStructure.Pin = GPIO_PIN_2;
    gpioInitStructure.Mode = GPIO_MODE_OUTPUT_PP;
    gpioInitStructure.Pull = GPIO_NOPULL;
    gpioInitStructure.Speed = GPIO_SPEED_MEDIUM;
    HAL_GPIO_Init(GPIOI, &gpioInitStructure);
    HAL_GPIO_WritePin(GPIOI, GPIO_PIN_2, 0);
    //AUDIO1=0;
}

static int muted;
static uint32_t ToneFreq;
static int ToneTrigger;
uint8_t SWRLimit;
extern float freqMHzf;

//extern void ShowFr(int);

static void DrawTuneButtons(void);

void SWR_Mute(void)
{
    if (muted == 1)
    {
        muted = 0;
        SWRTone = 1; //tone
        SWRLimit = 1;
        UB_TIMER2_Init_FRQ(ToneFreq); //100...1000 Hz
        UB_TIMER2_Start();
        SND_Tone(ToneFreq);
    }
    else
    {
        muted = 1;
        SWRTone = 0;
        UB_TIMER2_Stop();
        SND_ToneOff();
    }
    DrawTuneButtons();
    TOUCH_WaitRelease();
    Sleep(50);
}

static void SetSWRLimit(int limit)
{ // a second tap on the same button switches the limit off
    SWRLimit = (SWRLimit == limit) ? 1 : limit;
    SWRTone = 1;
    muted = 0;
    ToneTrigger = 1;
    DrawTuneButtons();
    TOUCH_WaitRelease();
    Sleep(50);
}

static void SWR_2(void)
{
    SetSWRLimit(2);
}

static void SWR_3(void)
{
    SetSWRLimit(3);
}

#define TUNE_NBTN 11
static UI_Button_t TuneBtn[TUNE_NBTN] = {
    FREQ_STEP_BTNS,
    UI_AREA_BTN(0, 228, 96, 44, "EXIT"), // five buttons of one size
    UI_AREA_BTN(96, 228, 96, 44, "FREQ"),
    UI_AREA_BTN(192, 228, 96, 44, "MUTE"),
    UI_AREA_BTN(288, 228, 96, 44, "SWR 2"),
    UI_AREA_BTN(384, 228, 96, 44, "SWR 3"),
};
static void (*const TuneAct[TUNE_NBTN])(void) = {
    FREQ_STEP_ACTS, MEASUREMENT_Exit, MEASUREMENT_SetFreq, SWR_Mute, SWR_2, SWR_3};

static void DrawTuneButtons(void)
{
    TuneBtn[8].label = muted ? "TONE" : "MUTE";
    TuneBtn[9].style = SWRLimit == 2 ? UI_SELECTED : UI_NORMAL;
    TuneBtn[10].style = SWRLimit == 3 ? UI_SELECTED : UI_NORMAL;
    UI_DrawButtons(&TuneBtn[6], 5);
}

//==============================================================================
//                     Tune SWR: shaded bar, drawn column by column
//==============================================================================
#define LCD_W_PIX 480
#define LCD_H_PIX 272
#define TB_X0 10
#define TB_X1 469
#define TB_Y0 122
#define TB_Y1 188
#define TB_W (TB_X1 - TB_X0 + 1)
#define TB_H (TB_Y1 - TB_Y0 + 1)

static uint32_t tb_col[TB_W];   // bar colour of every column (by its SWR)
static uint16_t tb_shade[TB_H]; // vertical shading, 256 = 1.0
static uint8_t tb_tick[TB_W];   // 1: scale line in this column

// Bar position (0..1) of a SWR: log of the return loss, as the old bar
static float tb_frac(float swr)
{
    if (!(swr > 1.f))
        swr = 1.f;
    float f = (log10f(10.f * log10f(swr) + 5.f) - 0.69897f) / 0.69897f; // SWR 1 .. 100
    return f < 0.f ? 0.f : (f > 1.f ? 1.f : f);
}

static uint32_t tb_mix(uint32_t a, uint32_t b, float t)
{
    int r = (int)(((a >> 16) & 255) + t * ((int)((b >> 16) & 255) - (int)((a >> 16) & 255)));
    int g = (int)(((a >> 8) & 255) + t * ((int)((b >> 8) & 255) - (int)((a >> 8) & 255)));
    int bl = (int)((a & 255) + t * ((int)(b & 255) - (int)(a & 255)));
    return 0xFF000000u | (r << 16) | (g << 8) | bl;
}

static void tb_init(void)
{ // colour stops: green up to SWR 1.5, yellow at 2, amber at 3, red from 5
    static const float sw[5] = {1.f, 1.5f, 2.f, 3.f, 5.f};
    static const uint32_t sc[5] = {0x50C86E, 0x50C86E, 0xE6C828, 0xFF8C00, 0xEB5040};
    static const float ticks[6] = {1.5f, 2.f, 3.f, 5.f, 10.f, 30.f};
    float sf[5];
    for (int k = 0; k < 5; k++)
        sf[k] = tb_frac(sw[k]);
    for (int x = 0; x < TB_W; x++)
    {
        const float f = (float)x / (TB_W - 1);
        int k = 0;
        while (k < 3 && f > sf[k + 1])
            k++;
        float t = (f - sf[k]) / (sf[k + 1] - sf[k] + 1e-6f);
        tb_col[x] = (f >= sf[4]) ? (0xFF000000u | sc[4]) : tb_mix(sc[k], sc[k + 1], t < 0.f ? 0.f : (t > 1.f ? 1.f : t));
        tb_tick[x] = 0;
    }
    for (int k = 0; k < 6; k++)
        tb_tick[(int)(tb_frac(ticks[k]) * (TB_W - 1) + 0.5f)] = 1;
    for (int r = 0; r < TB_H; r++)
    { // light edge at the top, then a soft fall-off to the bottom (rounded look)
        const float y = (float)r / (TB_H - 1);
        float sh = 1.25f - 0.55f * y;
        if (r < 3)
            sh = 1.55f - 0.1f * r;
        else if (r >= TB_H - 2)
            sh = 0.55f;
        tb_shade[r] = (uint16_t)(sh * 256.f);
    }
}

static inline uint32_t tb_shaded(uint32_t c, uint32_t s)
{
    uint32_t r = (((c >> 16) & 255) * s) >> 8, g = (((c >> 8) & 255) * s) >> 8, b = ((c & 255) * s) >> 8;
    return 0xFF000000u | ((r > 255 ? 255 : r) << 16) | ((g > 255 ? 255 : g) << 8) | (b > 255 ? 255 : b);
}

// Redraw columns x1..x2 (bar coordinates) for a bar filled up to 'fill' columns
static void tb_draw(int x1, int x2, int fill)
{
    if (x1 < 0)
        x1 = 0;
    if (x2 > TB_W - 1)
        x2 = TB_W - 1;
    if (x1 > x2)
        return;
    const int rot = LCD_Get_Orientation() != 0;
    uint32_t *fb = LCD_BeginRaw();
    for (int r = 0; r < TB_H; r++)
    {
        const int y = TB_Y0 + r;
        uint32_t *row = fb + (rot ? (LCD_H_PIX - 1 - y) : y) * LCD_W_PIX;
        const uint32_t s = tb_shade[r];
        for (int x = x1; x <= x2; x++)
        {
            uint32_t c;
            if (x < fill)
                c = tb_shaded(tb_tick[x] ? tb_mix(tb_col[x], 0, 0.35f) : tb_col[x], s);
            else // empty track: dark, ticks a little lighter
                c = tb_shaded(tb_tick[x] ? 0x50607A : 0x222A38, (s + 256) / 2);
            const int px = TB_X0 + x;
            row[rot ? (LCD_W_PIX - 1 - px) : px] = c;
        }
    }
    if (rot)
        LCD_EndRaw(LCD_W_PIX - 1 - (TB_X0 + x2), LCD_H_PIX - 1 - TB_Y1, LCD_W_PIX - 1 - (TB_X0 + x1), LCD_H_PIX - 1 - TB_Y0);
    else
        LCD_EndRaw(TB_X0 + x1, TB_Y0, TB_X0 + x2, TB_Y1);
}

static void tb_scale(void)
{
    static const float v[7] = {1.f, 1.5f, 2.f, 3.f, 5.f, 10.f, 30.f};
    static const char *const t[7] = {"1", "1.5", "2", "3", "5", "10", "30"};
    LCD_FillRect(LCD_MakePoint(0, TB_Y1 + 1), LCD_MakePoint(479, TB_Y1 + 22), BackGrColor);
    for (int k = 0; k < 7; k++)
    {
        int x = TB_X0 + (int)(tb_frac(v[k]) * (TB_W - 1) + 0.5f) - FONT_GetStrPixelWidth(FONT_FRAN, t[k]) / 2;
        if (x < 0)
            x = 0;
        FONT_Write(FONT_FRAN, TextColor, BackGrColor, x, TB_Y1 + 5, t[k]);
    }
}

void Tune_SWR_Proc(void)
{ // ==========================================================================

    char str[20], txt[20] = "";
    float vswrf = 1.f, vswrf_old, SwrDiff;
    uint32_t SWRToneOld = 0, tText = 0;
    static LCDPoint pt;
    float pos = 0.f; // shown bar length in columns (follows the measurement smoothly)
    int shown = -1;  // columns drawn as filled, -1: nothing drawn yet

    meas_maxstep = 500000;
    freqMHzf = CFG_GetParam(CFG_PARAM_MEAS_F) / 1000000.;
    SWRLimit = 1;
    ToneTrigger = 0;
    setup_GPIO(); // GPIO I Pin 2 for buzzer
    MeasRqExit = 0;
    SetColours();
    tb_init();
    LCD_FillAll(BackGrColor);
    TOUCH_WaitRelease();
    ShowFr(2); //reads frequency from file
    muted = 0;   // begin without mute
    SWRTone = 1; //tone on
    SWRToneOld = 0;
    vswrf_old = 0;
    DrawTuneButtons();
    DrawHeader();
    tb_scale();
    ToneFreq = 440;
    UB_TIMER2_Init_FRQ(ToneFreq); //100...1000 Hz
    UB_TIMER2_Start();
    SND_Tone(ToneFreq);
    // a few blocks per reading: about 50 readings per second, the bar smooths them
    uint32_t nscans = CFG_GetParam(CFG_PARAM_MEAS_NSCANS);
    if (nscans > 4)
        nscans = 4;
    if (nscans < 1)
        nscans = 1;

    int cfgDirty = 0;
    for (;;)
    {
        Sleep(0); //for autosleep to work
        if ((SWRToneOld != SWRTone) || (ToneTrigger == 1))
        {
            SWRToneOld = SWRTone;
            ToneTrigger = 0;
            if (SWRTone == 0)
            {
                UB_TIMER2_Stop();
                SND_ToneOff();
            }
        }
        if (TOUCH_Poll(&pt))
        {
            const int hit = UI_HitHeld(TuneBtn, TUNE_NBTN, pt);
            if (hit >= 0)
            { //any button pressed?
                TuneAct[hit]();

                if (fChanged)
                {
                    fChanged = 0;
                    ShowFr(2);
                    cfgDirty = 1; // saved after release, not at every step
                }
                if (MeasRqExit == 1)
                {
                    if (cfgDirty)
                        CFG_Flush();
                    SWRTone = 0;
                    MeasRqExit = 0;
                    GEN_SetMeasurementFreq(0);
                    UB_TIMER2_Stop();
                    SND_ToneOff();
                    return;
                }
                if (TuneAct[hit] == MEASUREMENT_SetFreq)
                { // FREQ window: the screen was restored, draw the bar again
                    shown = -1;
                    tb_scale();
                    txt[0] = 0; // and the value
                }
            }
        }
        else if (cfgDirty)
        { // finger up: save once, not at every step of a held button
            cfgDirty = 0;
            CFG_Flush();
        }
        DSP_Measure(freqMHzf * 1000000., 1, 1, GEN_Scans((uint32_t)(freqMHzf * 1000000.), nscans));
        vswrf = DSP_CalcVSWR(DSP_MeasuredZ());
        const float vswLogf = 200.0f * log10f(10.0f * log10f(vswrf) + 5.0f);
        ToneFreq = (uint32_t)(6.0f * vswLogf - 250.0f);
        SwrDiff = fabsf(vswrf_old - vswrf);
        if (SwrDiff > 0.01f * vswrf)
        { // Difference more than 1 %
            ToneTrigger = 1;
            vswrf_old = vswrf;
            if (muted == 0)
            {
                SWRTone = 1;
                if ((SWRLimit == 2 && vswrf > 2.0f) || (SWRLimit == 3 && vswrf > 3.0f))
                    SWRTone = 0;
            }
            if ((SWRTone == 1) && (muted == 0))
            {
                UB_TIMER2_Init_FRQ(ToneFreq); //100...1000 Hz
                UB_TIMER2_Start();
                SND_Tone(ToneFreq);
            }
            else
            {
                UB_TIMER2_Stop();
                SND_ToneOff();
            }
        }
        if (HAL_GetTick() - tText >= 150)
        { // the number at most ~7 times a second, so that it is readable
            tText = HAL_GetTick();
            sprintf(str, "SWR: %.1f  ", vswrf);
            if (strcmp(str, txt) != 0)
            {
                strcpy(txt, str);
                LCD_FillRect(LCD_MakePoint(200, 70), LCD_MakePoint(470, 115), BackGrColor);
                FONT_Write(FONT_FRANBIG, TextColor, BackGrColor, 200, 70, str);
            }
        }

        // bar: glides toward the new value, only the changed columns are drawn
        const float target = 4.f + tb_frac(vswrf) * (TB_W - 4); // a stub is always visible
        pos += (target - pos) * 0.35f;
        if (fabsf(target - pos) < 0.5f)
            pos = target;
        const int fill = (int)(pos + 0.5f);
        if (shown < 0)
            tb_draw(0, TB_W - 1, fill);
        else if (fill > shown)
            tb_draw(shown, fill - 1, fill);
        else if (fill < shown)
            tb_draw(fill, shown - 1, fill);
        shown = fill;
    }
}
