/*
  LCR Meater for EU1KY's AA

  by KD8CEC
  kd8cec@gmail.com
  -----------------------------------------------------------------------------
   This program is free software: you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation, either version 3 of the License, or
   (at your option) any later version.

   This program is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.

   You should have received a copy of the GNU General Public License
   along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *******************************************************************************/

#include <stdlib.h>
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
#include "dsp.h"
#include "gen.h"
#include "stm32f746xx.h"
#include "oslfile.h"
#include "stm32746g_discovery_lcd.h"
#include "match.h"
#include "num_keypad.h"
#include "screenshot.h"
#include "smith.h"
#include "main.h"
#include "crash.h"
#include "measurement.h"
#include "panfreq.h"
#include "bitmaps/bitmaps.h"

// This screen is always dark, like the menus
#define BACK_COLOR UI_BG
#define SELECT_FREQ_COLOR UI_ACC

//==============================================================================

//static uint32_t meas_maxstep = 500000;


extern int32_t OSL_IsLCCorrLoaded(void);

extern void LC_OSL_ScanShort(void);
extern void LC_OSL_ScanLoad(void);
extern void LC_OSL_ScanOpen(void);
extern void LC_OSL_Save(void);
extern int32_t LC_OSL_LoadFromFile(void);
extern const char *LC_OSL_GetSelectedName(void);

extern uint8_t lc_cal_status;

uint8_t LC_Mode = 2; // 0 L, 1 C, 2 AUTO; MODE: AUTO -> L -> C
static int s_kind;    // element shown: 0 L, 1 C (AUTO: found in the last scan)
static int s_cfgOpen; // CONFIG panel (probe and calibration) open

/*
#define LC_STEP1    100000
#define LC_STEP2    500000
#define LC_STEP3   1000000
#define LC_STEP4   5000000
#define LC_STEP5  10000000
#define LC_STEP6  15000000
#define LC_STEP7  30000000
*/

#define LC_STEP1 100000
#define LC_STEP2 5000000
#define LC_STEP3 10000000
#define LC_STEP4 15000000
#define LC_STEP5 20000000
#define LC_STEP6 25000000
#define LC_STEP7 30000000

#define LC_STEP 7
static const uint32_t LC_MEASURE_FREQS[LC_STEP] = {LC_STEP1, LC_STEP2, LC_STEP3, LC_STEP4, LC_STEP5, LC_STEP6, LC_STEP7};


//int GetLCMeasureFreq1(uint32_t targetIndex)
int GetLCStepFreq(uint32_t targetIndex)
{
    return LC_MEASURE_FREQS[targetIndex];
}

// Mode box with a coil or a capacitor symbol (left side)
static void DrawSymbol(void)
{
    const int x = 4, y = 94, w = 92, h = 138, cx = x + w / 2;
    const int top = y + 26, bot = y + 108;
    UI_Box(x, y, w, h, UI_TILE, UI_EDGE, 1);
    UI_TextC(FONT_FRAN, x, y + 4, w, 16, LC_Mode == 2 ? "AUTO" : "MODE", LC_Mode == 2 ? UI_ACC : UI_SUB);
    if (s_kind == 0)
    { // coil: 4 turns to the right
        const int r = 9, n = 4, y0 = (top + bot) / 2 - n * r;
        LCD_FillRect(LCD_MakePoint(cx - 1, top), LCD_MakePoint(cx, y0), UI_ACC);
        LCD_FillRect(LCD_MakePoint(cx - 1, y0 + 2 * n * r), LCD_MakePoint(cx, bot), UI_ACC);
        for (int k = 0; k < n; k++)
        {
            const int yc = y0 + r + 2 * r * k;
            for (int a = -90; a < 90; a += 15)
            {
                const float a0 = a * 3.14159f / 180.f, a1 = (a + 15) * 3.14159f / 180.f;
                for (int t = 0; t < 2; t++)
                    LCD_Line(LCD_MakePoint(cx - 1 + t + (int)(r * cosf(a0)), yc + (int)(r * sinf(a0))),
                             LCD_MakePoint(cx - 1 + t + (int)(r * cosf(a1)), yc + (int)(r * sinf(a1))), UI_ACC);
            }
        }
    }
    else
    { // capacitor: two plates
        const int cy = (top + bot) / 2;
        LCD_FillRect(LCD_MakePoint(cx - 1, top), LCD_MakePoint(cx, cy - 6), UI_ACC);
        LCD_FillRect(LCD_MakePoint(cx - 22, cy - 7), LCD_MakePoint(cx + 22, cy - 4), UI_ACC);
        LCD_FillRect(LCD_MakePoint(cx - 22, cy + 4), LCD_MakePoint(cx + 22, cy + 7), UI_ACC);
        LCD_FillRect(LCD_MakePoint(cx - 1, cy + 6), LCD_MakePoint(cx, bot), UI_ACC);
    }
    UI_TextC(FONT_FRANBIG, x, y + h - 28, w, 24, s_kind ? "C" : "L", UI_TXT);
}

static void DrawMeasureLC(DSP_RX rx, int findedIndex, uint32_t findedFreq, int isFinded, float qualityValue, int isFirstDraw)
{
#define LC_TXT_X 104
    char str[40] = "";

    float r = fabsf(crealf(rx));
    float im = cimagf(rx);
    if (im * im <= 0.0025)
        im = 10000.0;

    LCD_FillRect(LCD_MakePoint(0, 89), LCD_MakePoint(238, 235), BACK_COLOR);
    DrawSymbol();

    sprintf(str, "Range %.1f - %.1f MHz", GetLCStepFreq(CFG_GetParam(CFG_PARAM_LC_INDEX)) / 1e6f,
            GetLCStepFreq(CFG_GetParam(CFG_PARAM_LC_INDEX) + 1) / 1e6f); // the test frequency is chosen inside
    FONT_Write(FONT_FRAN, UI_SUB, BACK_COLOR, LC_TXT_X, 98, str);
    sprintf(str, "Test F  %.2f MHz", findedFreq / 1e6f);
    FONT_Write(FONT_FRAN, UI_TXT, BACK_COLOR, LC_TXT_X, 124, str);

    if (r >= 5000.0f)
        sprintf(str, "Rs  > 5k");
    else if (r >= 999.5f)
        sprintf(str, "Rs  %.1f k", r / 1000.0f);
    else if (r >= 99.5f)
        sprintf(str, "Rs  %.1f", r);
    else
        sprintf(str, "Rs  %.2f", r);
    FONT_Write(FONT_FRAN, UI_TXT, BACK_COLOR, LC_TXT_X, 150, str);

    if (fabsf(im) > 999.5f)
        sprintf(str, "Xs  %.1f k", im / 1000.0f);
    else if (fabsf(im) >= 199.5f)
        sprintf(str, "Xs  %.1f", im);
    else
        sprintf(str, "Xs  %.2f", im);
    FONT_Write(FONT_FRAN, UI_TXT, BACK_COLOR, LC_TXT_X, 176, str);

    if (isFinded)
        sprintf(str, "E  %.1f %%", qualityValue > 999.f ? 999.f : qualityValue); // spread of the values in the scan
    else
        sprintf(str, "E  n/a");
    FONT_Write(FONT_FRAN, qualityValue > 40 ? UI_WARN : UI_TXT, BACK_COLOR, LC_TXT_X, 202, str);

    float Luh = 1e6 * fabsf(im) / (2.0 * 3.1415926 * GEN_GetLastFreq());
    float Cpf = 1e12 / (2.0 * 3.1415926 * GEN_GetLastFreq() * fabs(im));

    uint8_t isOutofRange = 0;
    if (s_kind == 0) //L
    {
        if (Luh < 0 || im < 1.0)
        {
            Luh = 0;
            isOutofRange = 1;
        }
        sprintf(str, qualityValue > 40 ? "[E] %.3f uH" : "%.3f uH", Luh);
        if (im > 5000.0f)
            isOutofRange = 1;
    }
    else //C
    {
        if (Cpf < 0)
            Cpf = 0;
        if (qualityValue > 40)
            sprintf(str, "[E] %.2f pF", Cpf);
        else
            sprintf(str, "%.1f pF", Cpf); //DH1AKF  3 digits make no sense
        if (im > -1.0 || im < -5000.0f)
            isOutofRange = 1;
    }

    //BY KD8CEC
    //DISPLAY Result of Measure
    UI_Box(0, 38, 480, 52, UI_BAR, UI_EDGE, 1);
    if (isOutofRange == 1 || (!isFinded) || (qualityValue > 100))
        UI_TextC(FONT_FRANBIG, 0, 38, 480, 52, "Out of range", UI_WARN);
    else
        FONT_Write_RightAlign(FONT_BDIGITS, (qualityValue > 40) ? UI_WARN : UI_TXT, UI_BAR, 4, 40, 470, str);
}

//BOTTOM: four buttons of one width
#define MENU_EXIT 0
#define MENU_LC 1
#define MENU_SNAP 2
#define MENU_CONFIG 3
//CONFIG panel (right side, only while it is open)
#define MENU_PDOWN 4 //Probe Select Down
#define MENU_PUP 5   //Probe Select Up
#define MENU_SHORT 6
#define MENU_LOAD 7
#define MENU_OPEN 8
#define MENU_APPLY 9
//FREQ SELECT MENU
#define MENU_FREQ1 10
#define MENU_FREQ2 11
#define MENU_FREQ3 12
#define MENU_FREQ4 13
#define MENU_FREQ5 14
#define MENU_FREQ6 15

#define lcMenus_Length 16

const int lcMenus[lcMenus_Length][4] = {
    {0, 237, 119, 271},   //Exit
    {120, 237, 239, 271}, //Mode
    {240, 237, 359, 271}, //Screen Shot
    {360, 237, 479, 271}, //Config

    {246, 96, 290, 130},   //Prior Probe
    {430, 96, 474, 130},   //Next Probe
    {246, 136, 357, 170},  //Short
    {363, 136, 474, 170},  //Load
    {246, 176, 357, 210},  //Open
    {363, 176, 474, 210},  //Apply & Save

    {0, 0, 79, 37},    //FREQ1      (six buttons of one size)
    {80, 0, 159, 37},  //FREQ2
    {160, 0, 239, 37}, //FREQ3
    {240, 0, 319, 37}, //FREQ4
    {320, 0, 399, 37}, //FREQ5
    {400, 0, 479, 37}, //FREQ6
};

//Display Calibration Information (right side), or the CONFIG panel when it is open
static void DisplayCalInfo()
{
#define CALINFO_LEFT 248
    char str[40] = "";

    LCD_FillRect(LCD_MakePoint(240, 89), LCD_MakePoint(479, 235), BACK_COLOR);
    if (!s_cfgOpen)
    {
        FONT_Write(FONT_FRAN, OSL_IsErrCorrLoaded() ? UI_GOOD : UI_WARN, BACK_COLOR, CALINFO_LEFT, 98,
                   OSL_IsErrCorrLoaded() ? "HW cal: OK" : "HW cal: NO");
        sprintf(str, "Probe: %s", LC_OSL_GetSelectedName());
        FONT_Write(FONT_FRAN, SELECT_FREQ_COLOR, BACK_COLOR, CALINFO_LEFT, 124, str);
        FONT_Write(FONT_FRAN, OSL_IsLCCorrLoaded() ? UI_GOOD : UI_WARN, BACK_COLOR, CALINFO_LEFT, 150,
                   OSL_IsLCCorrLoaded() ? "Probe cal: OK" : "Probe cal: NO");
        FONT_Write(FONT_FRAN, UI_SUB, BACK_COLOR, CALINFO_LEFT, 202, "CONFIG: probe, calibration");
        return;
    }
    UI_Box(240, 90, 240, 145, UI_BAR, UI_ACC, 1);
    UI_AreaButton(lcMenus[MENU_PDOWN], "-", UI_NORMAL);
    UI_AreaButton(lcMenus[MENU_PUP], "+", UI_NORMAL);
    sprintf(str, "Probe %s", LC_OSL_GetSelectedName());
    UI_TextC(FONT_FRANBIG, lcMenus[MENU_PDOWN][2], lcMenus[MENU_PDOWN][1], lcMenus[MENU_PUP][0] - lcMenus[MENU_PDOWN][2],
             lcMenus[MENU_PDOWN][3] - lcMenus[MENU_PDOWN][1], str, UI_TXT);
    static const char *const cal[4] = {"SHORT", "LOAD", "OPEN", "APPLY"};
    const int allDone = (lc_cal_status != 0x80) && ((lc_cal_status & 0x07) == 0x07);
    for (int i = 0; i < 4; i++)
    {
        int style = UI_NORMAL;
        if (i < 3 && lc_cal_status != 0x80 && (lc_cal_status & (1 << i)))
            style = UI_SELECTED; // measured, not saved yet
        else if (i == 3 && allDone)
            style = UI_PRIMARY;
        UI_AreaButton(lcMenus[MENU_SHORT + i], cal[i], style);
    }
    const char *st = OSL_IsLCCorrLoaded() ? "Probe calibration OK" : "No probe calibration";
    if (lc_cal_status != 0x80 && (lc_cal_status & 0x07))
        st = allDone ? "Tap APPLY to save" : "Short, load, open, then APPLY";
    UI_TextC(FONT_FRAN, 240, 214, 240, 16, st, allDone ? UI_ACC : UI_SUB);
}

//static uint32_t fx = 14000000ul; //Scan range start frequency, in Hz
//static uint32_t fxkHz;//Scan range start frequency, in kHz
//static BANDSPAN pBs1;

static void MEASUREMENT_Screenshot(void)
{
    char *fname = 0;
    fname = SCREENSHOT_SelectFileName();

    if (strlen(fname) == 0)
        return;

    SCREENSHOT_DeleteOldest();
    LCD_FillRect(LCD_MakePoint(0, 236), LCD_MakePoint(479, 271), BackGrColor); // date and file name instead of the buttons
    Date_Time_Stamp();
    if (CFG_GetParam(CFG_PARAM_SCREENSHOT_FORMAT))
        SCREENSHOT_SavePNG(fname);
    else
        SCREENSHOT_Save(fname);
    LCD_FillRect(LCD_MakePoint(0, 236), LCD_MakePoint(479, 271), BACK_COLOR);
}

static void lcMenuDraw(void)
{
    static const char *const txt[4] = {"EXIT", "MODE", "SNAP", "CONFIG"};
    static const char *const ftxt[6] = {"0.1M", "5M", "10M", "15M", "20M", "25M"};
    for (int i = 0; i < 4; i++)
        UI_AreaButton(lcMenus[i], txt[i], (i == MENU_CONFIG && s_cfgOpen) ? UI_SELECTED : UI_NORMAL);
    for (int i = 0; i < 6; i++)
        UI_AreaButton(lcMenus[MENU_FREQ1 + i], ftxt[i], (int)CFG_GetParam(CFG_PARAM_LC_INDEX) == i ? UI_SELECTED : UI_NORMAL);
}

extern void DSP_MeasureLC(uint32_t freqHz, int applyErrCorr, int applyOSL, int nMeasurements);
extern int32_t LC_OSL_GetSelected(void);

uint32_t MeasureStartFreq = 0;
uint32_t MeasureEndFreq = 0;

float *MeasureIM; //Max 10Mhz per 1 Step
uint32_t *MeasureFreq;

static void ShowWait(const char *what)
{
    char str[40];
    sprintf(str, "Please wait, measuring %s", what);
    UI_Box(0, 38, 480, 52, UI_BAR, UI_ACC, 1);
    UI_TextC(FONT_FRANBIG, 0, 38, 480, 52, str, UI_ACC);
    LCD_Present();
}

#define MEASURE_INTERVAL 5 // * 100 ms
void Measure_LCR_Proc(void)
{
    //float MeasureIM[100] = {0}; //Max 10Mhz per 1 Step
    //uint32_t MeasureFreq[100] = {0};
    int i;

    int firstDraw = 1;

    DSP_RX rx;
    LCDPoint pt;

    //int checkCount = 0;     //Check Measure Interval
    int NowMesaureIndex = 0;
    uint32_t NowMeasureFreq = MeasureStartFreq;

    MeasureIM = (float *)malloc(sizeof(float) * 55); //Max 10Mhz per 1 Step
    MeasureFreq = (uint32_t *)malloc(sizeof(uint32_t) * 55);

    //Check Range
    if (CFG_GetParam(CFG_PARAM_LC_INDEX) < 0 || CFG_GetParam(CFG_PARAM_LC_INDEX) > 6)
    {
        CFG_SetParam(CFG_PARAM_LC_INDEX, 5); //Default Value
        MeasureStartFreq = GetLCStepFreq(CFG_GetParam(CFG_PARAM_LC_INDEX));
        MeasureEndFreq = GetLCStepFreq(CFG_GetParam(CFG_PARAM_LC_INDEX) + 1);

        CFG_Flush();
    }

    if (LC_OSL_GetSelected() == -1)
    {
        CFG_SetParam(CFG_PARAM_LC_OSL_SELECTED, 0); //Default Value, Cal File Name : 'A'
        CFG_Flush();
    }

    if (LC_OSL_LoadFromFile() == 1)
        WARNING("No L/C calibration", "The L/C meter has its own calibration\n"
                                      "(not the OSL one). Connect the L/C probe,\n"
                                      "tap CONFIG, then SHORT, LOAD, OPEN, APPLY.");
    OSL_CorrectZ(BAND_FMIN, 0 + 0 * I); //To force lazy loading OSL file if it has not been loaded yet

    s_kind = LC_Mode == 1 ? 1 : 0;
    SetColours();
    BSP_LCD_SelectLayer(0);
    LCD_FillAll(BACK_COLOR);
    BSP_LCD_SelectLayer(1);
    LCD_FillAll(BACK_COLOR);
    LCD_ShowActiveLayerOnly();

    //Set Default Start, End Frequency
    MeasureStartFreq = GetLCStepFreq(CFG_GetParam(CFG_PARAM_LC_INDEX));
    MeasureEndFreq = GetLCStepFreq(CFG_GetParam(CFG_PARAM_LC_INDEX) + 1);

    //Load saved middle frequency value from BKUP registers 2, 3
    //to MeasurementFreq
    TOUCH_WaitRelease();

    lcMenuDraw(); //Draw Menu
    DisplayCalInfo();

    //Init Start Frequency
    NowMeasureFreq = MeasureStartFreq;

    //MEASUREMENT_REDRAW:
    for (;;)
    {
        if (TOUCH_Poll(&pt))
        {
            int touchIndex = UI_AreaTouch(pt, lcMenus, lcMenus_Length);
            int fChanged = 0;
            if (!s_cfgOpen && touchIndex >= MENU_PDOWN && touchIndex <= MENU_APPLY)
                touchIndex = -1; // the CONFIG panel is closed

            //Play Beep
            if (touchIndex != -1)
            {
                TRACK_Beep(1);
                TOUCH_WaitRelease();
            }

            if (touchIndex == MENU_EXIT) //EXIT
            {
                break;
            }
            else if (touchIndex == MENU_LC)
            { // AUTO -> L -> C
                LC_Mode = LC_Mode == 2 ? 0 : LC_Mode == 0 ? 1 : 2;
                if (LC_Mode != 2)
                    s_kind = LC_Mode;
                DrawSymbol();
            }
            else if (touchIndex == MENU_CONFIG)
            {
                s_cfgOpen = !s_cfgOpen;
            }
            else if (touchIndex == MENU_SNAP)
            {
                MEASUREMENT_Screenshot();
            }
            else if (touchIndex == MENU_PDOWN || touchIndex == MENU_PUP)
            {
                int nowCalIndex = LC_OSL_GetSelected();

                if (touchIndex == MENU_PDOWN)
                {
                    if (nowCalIndex > 0)
                    {
                        nowCalIndex--;
                    }
                }
                else
                {
                    if (nowCalIndex < 25)
                    {
                        nowCalIndex++;
                    }
                }

                CFG_SetParam(CFG_PARAM_LC_OSL_SELECTED, nowCalIndex); //Default Value, Cal File Name : 'A'
                CFG_Flush();
                LC_OSL_LoadFromFile();
            }
            else if (touchIndex == MENU_SHORT)
            {
                ShowWait("short");
                LC_OSL_ScanShort();
            }
            else if (touchIndex == MENU_LOAD)
            {
                ShowWait("load");
                LC_OSL_ScanLoad();
            }
            else if (touchIndex == MENU_OPEN)
            {
                ShowWait("open");
                LC_OSL_ScanOpen();
            }
            else if (touchIndex == MENU_APPLY)
            {
                LC_OSL_Save();
            }
            else if (touchIndex == MENU_FREQ1)
            {
                CFG_SetParam(CFG_PARAM_LC_INDEX, 0);
                fChanged = 1;
            }
            else if (touchIndex == MENU_FREQ2)
            {
                CFG_SetParam(CFG_PARAM_LC_INDEX, 1);
                fChanged = 1;
            }
            else if (touchIndex == MENU_FREQ3)
            {
                CFG_SetParam(CFG_PARAM_LC_INDEX, 2);
                fChanged = 1;
            }
            else if (touchIndex == MENU_FREQ4)
            {
                CFG_SetParam(CFG_PARAM_LC_INDEX, 3);
                fChanged = 1;
            }
            else if (touchIndex == MENU_FREQ5)
            {
                CFG_SetParam(CFG_PARAM_LC_INDEX, 4);
                fChanged = 1;
            }
            else if (touchIndex == MENU_FREQ6)
            {
                CFG_SetParam(CFG_PARAM_LC_INDEX, 5);
                fChanged = 1;
            }

            //if Select Measured Index, Change to Frequency
            if (fChanged)
            {
                MeasureStartFreq = GetLCStepFreq(CFG_GetParam(CFG_PARAM_LC_INDEX));
                MeasureEndFreq = GetLCStepFreq(CFG_GetParam(CFG_PARAM_LC_INDEX) + 1);
                NowMesaureIndex = 0;
                NowMeasureFreq = MeasureStartFreq;

                fChanged = 0;
                //MeasurementFreq = GetLCMeasureFreq(0);
                CFG_Flush();
            }

            DisplayCalInfo();
            lcMenuDraw();
        }

#define LC_OSL_SCAN_STEP (100000) //100Khz
        //Realtime Measuring
        //int MesaureIndex = 0;
        GEN_SetMeasurementFreq(NowMeasureFreq);
        DSP_MeasureLC(NowMeasureFreq, 1, 1, 1);
        rx = DSP_MeasuredZ();

        //Init Screen at first boot
        if (firstDraw)
        {
            firstDraw = 0;
            DrawMeasureLC(rx, 0, NowMeasureFreq, 0, 0, 0);
        }

        //Calculate im
        float r = fabsf(crealf(rx));
        float im = cimagf(rx);
        float rp __attribute__((unused));
        float xp __attribute__((unused));
        if (r > 0.05)
            rp = r + im * (im / r);
        else
            rp = 10000.0;
        if (im * im > 0.0025)
            xp = im + r * (r / im);
        else
            im = 10000.0;

        if (r > 0.05)
            rp = r + im * (im / r);
        else
            rp = 10000.0;

        if (im * im > 0.0025)
            xp = im + r * (r / im);
        else
            im = 10000.0;

        MeasureIM[NowMesaureIndex] = im;
        MeasureFreq[NowMesaureIndex] = NowMeasureFreq;

        NowMesaureIndex++;
        NowMeasureFreq += LC_OSL_SCAN_STEP;

        float qualityValue = 0.0;
        float qualitySum = 0.0;

        if (NowMeasureFreq >= MeasureEndFreq)
        {
            //Find Frequency
            int isFinded = 0;
            int findedIndex = 0; //default Value is 0
            int validCount = 0;
            int validStartIndex = -1;
            //int validEndIndex = 0;

#define VALID_FIELD_MIN_NUMBER 10 //for noise
            int mode = LC_Mode;
            if (mode == 2)
            { // AUTO: the sign of most valid reactances in the range
                int nl = 0, nc = 0;
                for (i = 0; i < NowMesaureIndex; i++)
                {
                    if (MeasureIM[i] > 1.0f && MeasureIM[i] <= 5000.0f)
                        nl++;
                    else if (MeasureIM[i] < -1.0f)
                        nc++;
                }
                mode = nc > nl ? 1 : 0;
            }
            s_kind = mode;
            if (mode == 0)
            {
                //Case L
                //Found valid value and Index
                for (i = NowMesaureIndex - 1; i >= 0; i--)
                {
                    im = MeasureIM[i];

                    //not valid or last check row
                    if ((im <= 1.0) || (im > 5000.0f) || i == 0)
                    {
                        if (validCount > VALID_FIELD_MIN_NUMBER) //Valid
                        {
                            //Get AVG Value
                            float qualityAVG = qualitySum / validCount;

                            for (int j = i + 1; j <= validStartIndex; j++)
                            {
                                qualityValue += powf((1e6 * fabsf(MeasureIM[j]) / (2.0 * 3.1415926 * MeasureFreq[j])) - qualityAVG, 2); // was im of the point that ended the run
                            }

                            qualityValue = sqrtf(qualityValue / (validCount - 1));
                            qualityValue = qualityValue / qualityAVG * 100;

                            findedIndex = validStartIndex - 2; //2 :Buffer
                            isFinded = 1;

                            break;
                        }

                        validCount = 0;
                        qualitySum = 0;
                        validStartIndex = -1;
                    }
                    else
                    {
                        if (validCount == 0)
                        {
                            validStartIndex = i;
                        }

                        float Luh = 1e6 * fabsf(im) / (2.0 * 3.1415926 * MeasureFreq[i]);
                        validCount++;
                        qualitySum += Luh;
                    }
                }
            }
            else
            {
                //Case C
                //Found valid value and Index
                //Case L
                //Found valid value and Index

                for (i = 0; i < NowMesaureIndex; i++)
                {
                    im = MeasureIM[i];

                    //not valid or last check row
                    //if ((im < -1.0) && (im > -5000.0f))
                    if ((im >= -1.0) || (im < -5000.0f) || i == NowMesaureIndex - 1)
                    {
                        if (validCount > VALID_FIELD_MIN_NUMBER) //Valid
                        {
                            //Get AVG Value
                            float qualityAVG = qualitySum / validCount;

                            for (int j = validStartIndex; j < i; j++)
                            {
                                qualityValue += powf((1e12 / (2.0 * 3.1415926 * MeasureFreq[j] * fabs(MeasureIM[j]))) - qualityAVG, 2);
                            }
                            qualityValue = sqrtf(qualityValue / (validCount - 1));
                            qualityValue = qualityValue / qualityAVG * 100;

                            isFinded = 1;
                            findedIndex = validStartIndex + 2; //2 :Buffer

                            break;
                        }

                        validCount = 0;
                        qualitySum = 0;
                        validStartIndex = -1;
                    }
                    else
                    {
                        if (validCount == 0)
                        {
                            validStartIndex = i;
                        }

                        //float Luh = 1e6 * fabsf(im) / (2.0 * 3.1415926 * MeasureFreq[i]);
                        float Cpf = 1e12 / (2.0 * 3.1415926 * MeasureFreq[i] * fabs(im));

                        validCount++;
                        qualitySum += Cpf;
                    }
                } //end of for
            }

            //Init
            NowMesaureIndex = 0;
            NowMeasureFreq = MeasureStartFreq;
            ;

            //Re Measure
            GEN_SetMeasurementFreq(MeasureFreq[findedIndex]);
            DSP_MeasureLC(MeasureFreq[findedIndex], 1, 1, 1);
            rx = DSP_MeasuredZ();

            //Draw
            DrawMeasureLC(rx, findedIndex, MeasureFreq[findedIndex], isFinded, qualityValue, 0);
        }

        //Sleep(50);
        Sleep(2);
    } //end of for

    //Release Memory
    free(MeasureIM);
    free(MeasureFreq);

    //Sleep(100);
    GEN_SetMeasurementFreq(0);
    return;
}
