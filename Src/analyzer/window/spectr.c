/*
 *   (c) Wolfgang Kiefer, DH1AKF, 2018
 *   woki@online.de
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <stdlib.h>
#include <math.h>
#include "arm_math.h"
#include <complex.h>
#include <string.h>

#include "stm32f7xx_hal.h"
#include "LCD.h"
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
#include "main.h"
#include "panvswr2.h"
#include "panfreq.h"
#include "ui.h"
#include "spectr.h"

extern void GEN_SetLOFreq(uint32_t frqu1);
extern unsigned long GetUpper(int i);
extern unsigned long GetLower(int i);

// Own FFT of the receiver audio: 512 points at 48 kHz, 93.75 Hz per bin.
// The measurement (dsp.c) now uses a short IQ block of NSAMPLES (96) samples,
// too short for this search, so the signal search samples its own block.
#define SP_N 512
static int16_t __attribute__((section(".user_sdram"), aligned(4))) sp_audio[(SP_N + NDUMMY) * 2];
static float __attribute__((section(".user_sdram"), aligned(4))) sp_in[SP_N];
static float __attribute__((section(".user_sdram"), aligned(4))) sp_out[SP_N];
static float __attribute__((section(".user_sdram"), aligned(4))) sp_win[SP_N];
static float __attribute__((section(".user_sdram"), aligned(4))) rfft_mags[SP_N / 2];
static arm_rfft_fast_instance_f32 sp_fft;
static int sp_ready;

static void SP_Init(void)
{
    if (sp_ready)
        return;
    for (int i = 0; i < SP_N; i++) // Blackman window
        sp_win[i] = 0.42f - 0.5f * cosf(2.f * PI * i / (SP_N - 1)) + 0.08f * cosf(4.f * PI * i / (SP_N - 1));
    arm_rfft_fast_init_f32(&sp_fft, SP_N);
    sp_ready = 1;
}

// Sample one block and compute rfft_mags[] (bins 0 .. SP_N/2 - 1)
static void SP_SampleFFT(int ch)
{
    SP_Init();
    DSP_SampleBuf(sp_audio, SP_N + NDUMMY);
    const int16_t *pBuf = &sp_audio[NDUMMY * 2 + (ch != 0)];
    for (int i = 0; i < SP_N; i++)
    {
        sp_in[i] = (float)*pBuf * sp_win[i];
        pBuf += 2;
    }
    arm_rfft_fast_f32(&sp_fft, sp_in, sp_out, 0);
    rfft_mags[0] = fabsf(sp_out[0]) / (SP_N / 2); // sp_out[1] is the Nyquist bin
    for (int i = 1; i < SP_N / 2; i++)
        rfft_mags[i] = sqrtf(sp_out[2 * i] * sp_out[2 * i] + sp_out[2 * i + 1] * sp_out[2 * i + 1]) / (SP_N / 2);
}

int SpectrumExec(int graph);

// Buttons of tb_Scan[]: shown as active (accent frame) or normal
static void MarkButton(int idx, int active);
static void Spectrum_Show(void);
#define SCAN_NBTN 8
static const UI_Button_t tb_Scan[SCAN_NBTN];

#define Fieldw1 70
#define FieldH 36

static const uint32_t Scale_Factors[] = {10, 8, 10, 10, 8, 10, 10, 8, 10, 10, 8, 10, 10, 8, 10, 10};
//static int16_t maxMag;
//static int16_t mag;
static int AreaSelected, cycl3;
static unsigned long upper, lower;
static BANDSPAN span;
static int selector, sExit;
static int auto1, sScan_Meas, sRepaint;
static LCDPoint pt;
static int FreqFound;
static uint32_t f1; // kHz
static unsigned long actFreq;
//static uint32_t  power00;
static float SumVal;
float value1, value2, value3;

static float Maxmag, Average;

int CalcMaxBin(unsigned long frqu1)
{
    int n, idxmax = -1;
    float Val;

    if (frqu1 != 0) // 0: don't toggle frequency
        GEN_SetLOFreq(frqu1);
    SP_SampleFFT(0);
    //Calculate max magnitude bin
    SumVal = 0.0;
    for (n = 4; n < 193; n++) // 400 Hz .. 18 kHz
    {
        Val = rfft_mags[n];
        SumVal += Val;
        if (Val > Maxmag) // over full search area
        {
            Maxmag = Val;
            idxmax = n;
        }
    }
    if (idxmax < 0)
        return 0; // nothing above the current maximum
    // calculate noise background:
    SumVal -= Maxmag;                       //exclude maximum
    SumVal -= fabsf(rfft_mags[idxmax - 1]); // exclude neighbors of maximum
    SumVal -= fabsf(rfft_mags[idxmax + 1]);
    Average = (2 * Average + SumVal / 186) / 3;

    if (Maxmag > 2 * Average) // Maximum minus medium value/ Maximum
        return idxmax;
    else
        return 0; // no peak in the bin's
}


float DSP_GetValue(uint32_t freq, int iterations)
{
    float val;
    val = DSP_MeasureTrack(freq, 0, 0, 2); //TX Via S2
    return val;
    /* if (val < 0.0000001f)// was 0.3
            val= 0.0000001f;
        return val;*/
}

static int counter;
//static char string1[40];
static unsigned long fx;
static int binx, found;

// ---- Result card (right of the search buttons) -------------------------------
#define CX 136
#define CY 56
#define CW 336
#define CH 172
#define DBM_MIN (-80.f) // level bar range
#define DBM_MAX (10.f)

static void Card_Begin(const char *label)
{
    LCD_BeginFrame();
    UI_Card(CX, CY, CW, CH, 0);
    UI_Text(FONT_FRAN, CX + 14, CY + 8, label, UI_SUB);
}

// Big number (FONT_BDIGITS) with its unit after it
static void Card_Big(const char *num, const char *unit, LCDColor c)
{
    int w = FONT_GetStrPixelWidth(FONT_BDIGITS, num);
    UI_Text(FONT_BDIGITS, CX + 14, CY + 28, num, c);
    UI_Text(FONT_FRANBIG, CX + 14 + w + 8, CY + 28 + FONT_GetHeight(FONT_BDIGITS) - FONT_GetHeight(FONT_FRANBIG) - 4, unit, c);
}

static void Card_Msg(const char *label, const char *line1, const char *line2)
{
    Card_Begin(label);
    UI_Text(FONT_FRANBIG, CX + 14, CY + 40, line1, UI_TXT);
    if (line2)
        UI_Text(FONT_FRAN, CX + 14, CY + 80, line2, UI_SUB);
    LCD_EndFrame();
}

static void Card_Idle(void)
{
    char s[48];
    Card_Begin("Ready");
    UI_Text(FONT_FRANBIG, CX + 14, CY + 34, "Choose a search", UI_TXT);
    UI_Text(FONT_FRAN, CX + 14, CY + 76, "FULL:  0.5 - 30 MHz", UI_SUB);
    UI_Text(FONT_FRAN, CX + 14, CY + 98, "HAM:  HF amateur bands", UI_SUB);
    sprintf(s, "BAND:  %lu - %lu kHz", lower / 1000, upper / 1000);
    UI_Text(FONT_FRAN, CX + 14, CY + 120, s, UI_SUB);
    UI_Text(FONT_FRAN, CX + 14, CY + 142, "Touch the screen to stop a search", UI_SUB);
    LCD_EndFrame();
}

// Search progress: frequency being tested
static void Card_Scan(unsigned long hz)
{
    char s[16];
    Card_Begin("Searching...");
    sprintf(s, "%lu", hz / 1000);
    Card_Big(s, "kHz", UI_SUB);
    UI_Text(FONT_FRAN, CX + 14, CY + 142, "Touch the screen to stop", UI_SUB);
    LCD_EndFrame();
}

// Three significant digits: 1.23, 12.3, 123
static void fmt3(char *s, float v, const char *unit)
{
    sprintf(s, v >= 99.95f ? "%.0f %s" : (v >= 9.995f ? "%.1f %s" : "%.2f %s"), v, unit);
}

static void fmt_power(char *s, float mw)
{
    if (mw >= 1.f)
        fmt3(s, mw, "mW");
    else if (mw >= 0.001f)
        fmt3(s, mw * 1000.f, "uW");
    else
        fmt3(s, mw * 1e6f, "nW");
}

// Raw peak value (Maxmag * 5, * 1.5 above the Si5351 maximum) to millivolts
static float raw_to_mv(float raw)
{
    if (raw > 500.0f)
        return raw * 0.0149f - 0.5587f; // must be better calibrated !!
    return raw * 0.0137f - 0.0462f;
}

void FX_ShowResult(void)
{
    char s[24];
    float PowerMax, powermw, powerdb;
    unsigned long testFreq, fmaxSIhz = CFG_GetParam(CFG_PARAM_SI5351_MAX_FREQ);

    PowerMax = Maxmag * 5.0f;
    if (fx > fmaxSIhz)
        PowerMax *= 1.5;
    if ((found == 1) && (PowerMax > 164.0))
    {   // trigger value: ~ 2.2mV <=>      -40 dBm: 164
        // trigger value: ~ 0.7mV <=>   -50 dBm: 51.4
        // trigger value: 0.5 mV        -53 dBm  36.7
        // trigger value: ~ 0.224mV <=> -60 dBm: 16.4

        testFreq = fx - (int)(float)(binx * 93.75f);
        PowerMax = raw_to_mv(PowerMax);
        powermw = PowerMax * PowerMax / 50000.0f;
        powerdb = 10.0 * log10f(powermw);

        Card_Begin("Signal found");
        if (testFreq >= 100000000ul)
        {
            sprintf(s, "%.3f", (float)(testFreq + 500) / 1000000);
            Card_Big(s, "MHz", UI_ACC);
        }
        else
        {
            sprintf(s, "%.1f", (float)(testFreq) / 1000);
            Card_Big(s, "kHz", UI_ACC);
        }
        LCD_HLine(LCD_MakePoint(CX + 14, CY + 84), CW - 28, UI_EDGE);

        // three columns: voltage, level in dBm, power
        static const char *const lab[3] = {"Voltage", "Level", "Power"};
        for (int i = 0; i < 3; i++)
            UI_Text(FONT_FRAN, CX + 14 + i * 104, CY + 90, lab[i], UI_SUB);
        fmt3(s, PowerMax, "mV");
        UI_Text(FONT_FRANBIG, CX + 14, CY + 108, s, UI_TXT);
        sprintf(s, "%.0f dBm", powerdb);
        UI_Text(FONT_FRANBIG, CX + 14 + 104, CY + 108, s, UI_TXT);
        fmt_power(s, powermw);
        UI_Text(FONT_FRANBIG, CX + 14 + 208, CY + 108, s, UI_TXT);

        // level bar DBM_MIN .. DBM_MAX, a tick every 10 dB
        int bx = CX + 14, bw = CW - 28, by = CY + 148, bh = 12;
        float r = (powerdb - DBM_MIN) / (DBM_MAX - DBM_MIN);
        if (r < 0.f)
            r = 0.f;
        if (r > 1.f)
            r = 1.f;
        int fw = (int)(r * bw + 0.5f);
        LCDColor bc = powerdb > 0.f ? UI_WARN : (powerdb > -20.f ? UI_ACC : UI_GOOD);
        UI_Box(bx, by, bw, bh, UI_TILE, UI_TILE, 0);
        if (fw > 2)
            UI_Box(bx, by, fw, bh, bc, bc, 0);
        for (int d = 1; d < (int)((DBM_MAX - DBM_MIN) / 10.f); d++)
            LCD_VLine(LCD_MakePoint(bx + d * bw * 10 / (int)(DBM_MAX - DBM_MIN), by + bh + 1), 3, UI_EDGE);
        LCD_EndFrame();
    }
    else
        Card_Msg("Result", "No signal found", "Nothing above about -40 dBm in this range");
}

static int test;

// Whole screen: title bar, buttons, idle card
static void DrawScreen(void)
{
    UI_Begin("Find signal");
    UI_DrawButtons(tb_Scan, SCAN_NBTN);
    Card_Idle();
    if (test)
        UI_Frame(tb_Scan[6].x, tb_Scan[6].y, tb_Scan[6].w, tb_Scan[6].h, UI_ACC);
    UI_End();
}

void SetUpperLower(void)
{
    if (span > BS4M)
        span = BS4M; // max. 4 MHz
    if (span >= 5)
    {
        if (CFG_GetParam(CFG_PARAM_PAN_CENTER_F) == 0)
        {
            lower = f1 * 1000;
            upper = (f1 + BSVALUES[span]) * 1000;
        }
        else
        {
            uint32_t half = BSVALUES[span] / 2;
            if (f1 < half + 100)
                f1 = half + 100; // keep the lower edge at 100 kHz or more
            upper = (f1 + half) * 1000;
            lower = (f1 - half) * 1000;
        }
    }
    else
    {
        lower = f1 * 1000;
        upper = (f1 + BSVALUES[span]) * 1000;
    }
}

int OneBandExec(void)
{
    int res;
    found = 0;
    Maxmag = 0.5;
    res = SpectrumExec(0);
    if (res >= 2)
    {
        if (fx > 100000000ul)
        {
            upper = fx + 20000ul;
            lower = fx - 20000ul;
            res = SpectrumExec(0); // fine tuning
        }
        if (res == -1)
            return found;
        found = 1;
        FX_ShowResult();
        FreqFound = 1; //
    }
    else
    {
        if (res == -1)
        {
            Card_Msg("Result", "Search stopped", 0);
            return -1; // touch interrupt
        }
    }
    return 0;
}

int ScanFull(void)
{
    int res;
    //unsigned long fx1;
    //int binx1;

    found = 0;
    Maxmag = 0.005;
    FreqFound = 0;

    upper = 30000000ul;
    lower = 500000ul;
    res = SpectrumExec(0); // coarse tuning
    if (res >= 2)
    {
        upper = fx + 100000ul;
        lower = fx - 100000ul;
        res = SpectrumExec(0); // fine tuning
    }
    if (res == -1)
        return found;
    found = 1;
    FX_ShowResult(); //show result
    FreqFound = 1;
    return found;
}

void Full(void)
{

    if (sScan_Meas == 1)
        return;
    TOUCH_WaitRelease();
    Sleep(100);
    if (selector == 3)
        selector = 0;
    else
    {
        selector = 3;
        MarkButton(0, 1);
        MarkButton(5, 0);
        MarkButton(1, 0);
        ScanFull();
    }
    selector = 0;
    MarkButton(0, 0);
}

int OneBand(void)
{
    int ret = 0;

    if (sScan_Meas == 1)
        return 0;
    FreqFound = 0;
    cycl3 = 49;
    TOUCH_WaitRelease();
    Sleep(100);
    if (selector == 1)
        selector = 0;
    else
    {
        selector = 1;
        MarkButton(5, 1);
        MarkButton(0, 0);
        MarkButton(1, 0);
        SetUpperLower();
        if (auto1 == 0)
            ret = OneBandExec();
        else
        {
            while (ret >= 0)
            {
                ret = OneBandExec();
                cycl3 = 0;
                while (++cycl3 < 50)
                {
                    if (TOUCH_IsPressed())
                        ret = -1;
                    Sleep(20);
                }
                cycl3 = 0;
            }
        }
    }
    selector = 0;
    MarkButton(5, 0);
    if (ret == -1)
    {
    }
    return ret;
}

static void HamBandsExec(void)
{
    int k, ret;
    unsigned long fx1 = 0;
    int binx1 = 0;
    float Maxmag1;

    Maxmag1 = 0.5;
    found = 0;
    Maxmag = 0.5;
    if (AreaSelected == 1)
    { // HF
        for (k = 0; k <= 7; k++)
        {
            upper = GetUpper(k);
            lower = GetLower(k);
            ret = SpectrumExec(0);
            if (ret >= 2)
            {
                if (Maxmag > 1.1f * Maxmag1)
                {
                    Maxmag1 = Maxmag;
                    fx1 = fx;
                    binx1 = binx;
                    found = 1;
                }
            }
            else if (ret == -1)
            {
                ret = -2;
                break;
            }
        }
        if (ret == -2)
            return;
        Maxmag = Maxmag1;
        fx = fx1;
        binx = binx1;
        FX_ShowResult(); //show result
        FreqFound = 1;
        return;
    }
}

void HamBands(void)
{
    if (sScan_Meas == 1)
        return;
    FreqFound = 0;
    TOUCH_WaitRelease();
    Sleep(100);
    if (selector == 2)
        selector = 0;
    else
    {
        selector = 2;
        MarkButton(1, 1);
        MarkButton(0, 0);
        MarkButton(5, 0);
        HamBandsExec();
    }
    selector = 0;
    MarkButton(1, 0);
}

void SCExit(void)
{
    if (sScan_Meas == 1)
        sRepaint = 1;
    else
        sExit = 1;
}

void freq(void)
{
    //int band;
    TOUCH_WaitRelease();
    Sleep(100);
    if (span > BS4M)
        span = BS4M; // (max. 4 MHz)
    // PanFreqWindow sets the frequency to 0 on Cancel: work on copies and
    // take them only when OK changed something
    uint32_t nf = f1;
    BANDSPAN nspan = span;
    if (PanFreqWindow(&nf, &nspan, false) && nf != 0)
    {
        f1 = nf;
        span = nspan;
        CFG_SetParam(CFG_PARAM_FIND_F, f1);
        CFG_SetParam(CFG_PARAM_FIND_SPAN, BSVALUES[span]);
        CFG_Flush();
    }
    SetUpperLower(); // the same range rule as One band and Spectrum
    AreaSelected = 1;
    if (sScan_Meas == 1)
    { // came from the graph: show it again with the new range
        LCD_BeginFrame();
        LCD_FillAll(UI_BG);
        UI_DrawButtons(tb_Scan, SCAN_NBTN);
        if (test)
            MarkButton(6, 1);
        Spectrum_Show();
        LCD_EndFrame();
        SpectrumExec(1);
    }
    else
        DrawScreen();
}
void Test(void)
{
    TOUCH_WaitRelease();
    Sleep(100);
    if (test == 0)
    {
        test = 1;
        GEN_SetF0Freq(3500000ul);                                              // **** 3500 kHz ****
        MarkButton(6, 1);
    }
    else
    {
        test = 0;
        GEN_SetF0Freq(0);
        MarkButton(6, 0);
    }
}

static const int dBs[] = {10, 0, -10, -20, -30, -40, -50, -60, -70};
//static uint32_t color;// for testing purposes
static float signal;
static int breaker;

int Delta(int binMax0, int binMax1, int binMax2)
{
    breaker = 0;
    if ((binMax0 + binMax1 + binMax2 == 0))
    {
        breaker = 9;
        return 0;
    }
    if ((binMax0 != 0) && (binMax1 != 0))
    {
        if ((binMax1 <= 16) && (binMax0 - binMax1 >= 158) && (binMax0 - binMax1 <= 162))
        {
            //color=LCD_COLOR_LIGHTMAGENTA;
            return -binMax0;
        }
        else if ((binMax1 >= 164) && (binMax1 - binMax0 >= 158) && (binMax1 - binMax0 <= 162))
        { // ????****
            //color=LCD_COLOR_YELLOW;
            return binMax0;
        }
    }
    if ((binMax1 != 0) && (binMax2 != 0))
    {
        if ((binMax2 - binMax1 >= 14) && (binMax2 - binMax1 <= 18))
        {
            //color=LCD_COLOR_GREEN;
            return binMax2 - 176;
        }
        else
        {
            if ((binMax1 - binMax2 >= 14) && (binMax1 - binMax2 <= 18))
                //color=LCD_COLOR_BLUE;
                return -(176 + binMax2);
        }
    }
    if ((binMax0 >= 32) && (binMax1 + binMax2 == 0))
    {
        //color=LCD_COLOR_RED;
        return binMax0;
    }
    if ((binMax0 != 0) && ((binMax1 != 0) || (binMax2 != 0)))
    {
        //color=LCD_COLOR_LIGHTYELLOW;
        return -binMax0;
    }

    if ((binMax0 + binMax1 == 0) && (binMax2 >= 176))
    {
        //color=LCD_COLOR_LIGHTGREEN;
        return -(binMax2 + 176);
    }

    if ((binMax0 != 0) && (binMax2 != 0) && (binMax0 + binMax2 >= 174) && (binMax0 + binMax2 <= 178))
    {
        //color=LCD_COLOR_ORANGE;
        return binMax2 - 176;
    }
    return 0;
}

// ---- Spectrum graph -------------------------------------------------------------
// The scan stores one value per screen column; the whole graph (header with the
// peak, grid, columns) is drawn as one frame, so nothing is wiped while updating.
#define G_X0 30
#define G_X1 470               // columns G_X0 .. G_X1 - 1
#define G_TOP (UI_BAR_H + 6)   // below the header bar
#define G_BOT (LCD_GetHeight() - 70)
#define SP_COL LCD_RGB(120, 190, 255)
static float s_col[480];       // signal per column, 0: none
static int s_peak_x = -1;      // column of the peak
static char s_peak_f[20];      // peak frequency, "" when no peak
static char s_peak_db[16];     // peak level
static int s_state;            // 0: first scan running, 1: done
static uint32_t s_last_draw;

// The old full-height scale (dB label n at y = n * 27 + 16, bottom G_BOT)
// squeezed into G_TOP .. G_BOT
static int gy(int y_old)
{
    return G_TOP + (y_old - 2) * (G_BOT - G_TOP) / (G_BOT - 2);
}

static int col_y(float v)
{
    int y = (int)(LCD_GetHeight() - 23 - (int)(60 * log10f(v)));
    if (y < 2)
        y = 2;
    if (y > G_BOT)
        y = G_BOT;
    return gy(y);
}

static void Graph_Clear(void)
{
    memset(s_col, 0, sizeof(s_col));
    s_peak_x = -1;
    s_peak_f[0] = 0;
    s_state = 0;
}

static void Graph_Header(void)
{
    LCD_FillRect(LCD_MakePoint(0, 0), LCD_MakePoint(479, UI_BAR_H - 1), UI_BAR);
    LCD_FillRect(LCD_MakePoint(0, UI_BAR_H), LCD_MakePoint(479, UI_BAR_H + 1), UI_ACC);
    if (s_peak_f[0])
    { // "Peak  3601.2 kHz   -8 dBm", centred
        const char *p = "Peak";
        int w1 = FONT_GetStrPixelWidth(FONT_FRANBIG, p);
        int w2 = FONT_GetStrPixelWidth(FONT_FRANBIG, s_peak_f);
        int w3 = FONT_GetStrPixelWidth(FONT_FRANBIG, s_peak_db);
        int x = (480 - (w1 + 14 + w2 + 24 + w3)) / 2;
        int y = (UI_BAR_H - FONT_GetHeight(FONT_FRANBIG)) / 2;
        UI_Text(FONT_FRANBIG, x, y, p, UI_SUB);
        UI_Text(FONT_FRANBIG, x + w1 + 14, y, s_peak_f, UI_ACC);
        UI_Text(FONT_FRANBIG, x + w1 + 14 + w2 + 24, y, s_peak_db, UI_TXT);
    }
    else
        UI_TextC(FONT_FRANBIG, 0, 0, 480, UI_BAR_H, s_state ? "No peak above about -40 dBm" : "Spectrum: scanning...", UI_SUB);
}

static void Graph_Draw(void)
{
    char s[8];
    LCD_BeginFrame();
    LCD_FillRect(LCD_MakePoint(0, UI_BAR_H + 2), LCD_MakePoint(479, G_BOT), UI_BG);
    Graph_Header();
    for (int n = 0; n < 7; n++)
    { // dB scale and grid
        int yofs = gy(n * 27 + 16);
        sprintf(s, "%d", (int)dBs[n]);
        FONT_Write(FONT_FRAN, UI_SUB, UI_BG, 5, yofs - 9, s);
        LCD_HLine(LCD_MakePoint(G_X0, yofs), G_X1 - G_X0, UI_EDGE);
    }
    for (int x = G_X0; x < G_X1; x++)
        if (s_col[x] > 0.f)
        {
            int y = col_y(s_col[x]);
            LCD_VLine(LCD_MakePoint(x, y), G_BOT - y + 1, SP_COL);
        }
    if (s_peak_x >= G_X0 && s_peak_x < G_X1 && s_peak_f[0])
    {
        int y = col_y(s_col[s_peak_x]);
        for (int x = s_peak_x - 1; x <= s_peak_x + 1; x++)
            LCD_VLine(LCD_MakePoint(x, y), G_BOT - y + 1, UI_ACC);
    }
    LCD_EndFrame();
    s_last_draw = HAL_GetTick();
}

// Store the current 'signal' for column x; the graph is redrawn every 150 ms
void ShowSpectLine(int x)
{
    if (x < G_X0 || x >= G_X1)
        return;
    s_col[x] = signal > 0.f ? signal : 0.f;
    if (HAL_GetTick() - s_last_draw > 150)
        Graph_Draw();
}

int SpectrumExec(int graph)
{

    float sum1, flabel, MaxiMag, steps, MaxMag0, MaxMag1, MaxMag2, Faktor, testFreq, fraction;
    int AggregatedPoints, x, l, w, k, delta, n;
    int LastX;
    //uint32_t power, t;
    //unsigned long FLow;
    char f[25];
    int MaxiBin = 0, binMax0, binMax1, binMax2, linediv = 0, lmod = 0;
    unsigned long MaxiFreq = 0, fmaxSIhz = CFG_GetParam(CFG_PARAM_SI5351_MAX_FREQ);

    Maxmag = 0.0;
    MaxiMag = 0.0;
    Average = 0.0;
    //uint32_t h=LCD_GetHeight();
    LastX = LCD_GetWidth() + 1;
    steps = (upper - lower) / 17500.0f; // in 17.5 kHz steps
    if (graph == 1)
    {
        if (Scale_Factors[span] == 8)
        {
            linediv = 11;
            lmod = 40;
        }
        else
        {
            linediv = 9;
            lmod = 50;
        }
        k = linediv * lmod;
    }
    else
        k = 450;

    if (graph == 0)
        Card_Scan(upper);
    Faktor = (float)((float)k / (upper - lower));
    AggregatedPoints = (steps + 225) / k; // number of measures, aggregated to 1 point (rounded)
    if (AggregatedPoints <= 1)
        AggregatedPoints = 1;

    if (graph == 1)
    {
        fraction = (float)((upper - lower) / Scale_Factors[span]) / 5000000.f;
        k = 470 - k;
        for (n = 0; n <= lmod; n++)
        { //Scale_Factors[span]
            x = k + n * linediv;
            if (n % 5 == 0)
            {
                if (n % 10 == 0)
                {
                    flabel = (float)(lower / 1000000.f + n * fraction); // ??
                    if (fraction < 0.001)
                        sprintf(f, "%.4f", flabel);
                    else if (flabel > 99.99)
                        sprintf(f, "%.2f", flabel);
                    else if (flabel > 9.99)
                        sprintf(f, "%.2f", flabel);
                    else
                        sprintf(f, "%.3f", flabel);

                    w = FONT_GetStrPixelWidth(FONT_SDIGITS, f);
                    l = x - 8 - w / 2;
                    if (l < 0)
                        l = 0;

                    if (l + w > 460)
                        l = 460 - w;
                    FONT_Write(FONT_FRAN, UI_TXT, UI_BG, l, 210, f);
                    LCD_VLine(LCD_MakePoint(x - 1, 205), 5, LCD_COLOR_RED);
                    LCD_VLine(LCD_MakePoint(x + 1, 205), 5, LCD_COLOR_RED);
                }
                LCD_VLine(LCD_MakePoint(x, 205), 5, LCD_COLOR_RED);
            }
            else
            {
                LCD_VLine(LCD_MakePoint(x, 205), 5, LCD_COLOR_YELLOW);
            }
        }
        if (upper - lower < 50000)
        {
            GEN_SetLOFreq(lower);
            Faktor = (float)(upper - lower) / 40000;
            if (Faktor == 1)
            {
                if (TOUCH_IsPressed())
                {
                    if (TOUCH_Poll(&pt))
                        return -1;
                }
                SP_SampleFFT(0);
                for (n = 0; n < 225; n++) // 0 Hz .. 20.625 kHz
                {
                    signal = rfft_mags[n];
                    x = 30 + n * 0.975f;
                    ShowSpectLine(x);
                }
                GEN_SetLOFreq(upper);
                if (TOUCH_IsPressed())
                {
                    if (TOUCH_Poll(&pt))
                        return -1;
                }
                SP_SampleFFT(0);
                for (n = 0; n < 225; n++) // 0 Hz .. 20.625 kHz
                {
                    signal = rfft_mags[n];
                    x = 470 - n * 0.975f;
                    ShowSpectLine(x);
                }
            }
            else if (Faktor == 0.5f)
            {
                if (TOUCH_IsPressed())
                {
                    if (TOUCH_Poll(&pt))
                        return -1;
                }
                SP_SampleFFT(0);
                for (n = 0; n < 225; n++) // 0 Hz .. 20.625 kHz
                {
                    signal = rfft_mags[n];
                    x = 30 + 2 * n * 0.975f;
                    ShowSpectLine(x);
                }
            }

            else
            {
                for (k = 0; k < 1 / Faktor; k++)
                {
                    GEN_SetLOFreq(lower + k * 97.5 * Faktor);
                    if (TOUCH_IsPressed())
                    {
                        if (TOUCH_Poll(&pt))
                            return -1;
                    }
                    SP_SampleFFT(0);
                    for (n = 0; n < 2 * 225 * Faktor; n++) // 0 Hz .. 20.625 kHz
                    {
                        signal = rfft_mags[n];
                        x = 30 + ((float)n / Faktor + k) * 0.975f;
                        ShowSpectLine(x);
                    }
                }
            }

            s_peak_x = -1;
            s_peak_f[0] = 0;
            s_state = 1;
            Graph_Draw();
            return 2;
        }
    }
    k = 0;
    Maxmag = 0;
    Average = 0.;
    if (AggregatedPoints > 1)
    {
        for (actFreq = upper + 18000; actFreq >= lower - 18000;)
        { // 3 ms per step
            sum1 = 0.;
            for (l = 0; l < AggregatedPoints; l++)
            {
                if (TOUCH_IsPressed())
                {
                    if (TOUCH_Poll(&pt))
                        return -1;
                }
                sum1 = 0.0; //Maxmag/1000;//++++++++++++++++++++++++++++++++++++++++++
                binMax0 = CalcMaxBin(actFreq);
                if (Maxmag > sum1)
                    sum1 = Maxmag;
                if (Maxmag > MaxiMag)
                {
                    MaxiMag = Maxmag;
                    MaxiBin = binMax0;
                    MaxiFreq = actFreq;
                }
                actFreq -= 17500ul;
            } // end inner "for"

            if (TOUCH_IsPressed())
            {
                if (TOUCH_Poll(&pt))
                    return -1;
            }
            Maxmag = 0;
            actFreq += 17500ul;
            if (actFreq > fmaxSIhz)
                sum1 *= 1.5;
            signal = sum1;
            x = 470 - (int)((double)(upper - actFreq) * Faktor);
            if (graph == 1)
            {
                if ((x > 470 - linediv * lmod) && (x != LastX))
                {
                    ShowSpectLine(x);
                    LastX = x;
                }
            }
            else
            {
                k++;
                if (k > 20)
                {
                    k = 0;
                    Card_Scan(actFreq);
                }
            }
            actFreq -= 17500ul;
            if (x < 28)
                break;
        } // end for{}
    }

    else
    {
        breaker = 0;
        LastX = LCD_GetWidth() + 1;
        for (actFreq = upper + 18000; actFreq >= lower - 18000;)
        { // 3 ms per step
            if (TOUCH_IsPressed())
            {
                if (TOUCH_Poll(&pt))
                    return -1;
            }
            Maxmag = 0;
            binMax0 = CalcMaxBin(actFreq);
            MaxMag0 = Maxmag;
            Maxmag = 0;
            binMax1 = CalcMaxBin(actFreq - 15000);
            MaxMag1 = Maxmag;
            Maxmag = 0;
            binMax2 = CalcMaxBin(actFreq - 16500);
            MaxMag2 = Maxmag;
            if (MaxMag0 > MaxMag1)
                signal = MaxMag0;
            else
                signal = MaxMag1;
            if (MaxMag2 > signal)
                signal = MaxMag2;
            if (MaxMag0 < signal * 0.6)
                binMax0 = 0;
            if (MaxMag1 < signal * 0.6)
                binMax1 = 0;
            if (MaxMag2 < signal * 0.6)
                binMax2 = 0;
            delta = Delta(binMax0, binMax1, binMax2);
            if (breaker == 9)
                signal = Average;
            breaker = 0;
            if (signal > MaxiMag)
            {
                MaxiMag = signal;
                MaxiBin = -delta;
                MaxiFreq = actFreq;
            }
            x = 470 - (int)((double)(upper - actFreq - delta * 93.75f) * Faktor + 0.5f);
            if (graph == 1)
            {
                if (actFreq > fmaxSIhz)
                    signal *= 1.5;
                if (x < LastX)
                {
                    for (n = x; n < LastX; n++)
                    {
                        if ((n < 470) && (n > 29))
                        {
                            s_col[n] = 0.f; //delete old content
                        }
                        else
                            break;
                    }
                }
                LastX = x;
                ShowSpectLine(x);
            }
            else
            {
                k++;
                if (k > 20)
                {
                    k = 0;
                    Card_Scan(actFreq);
                }
            }
            actFreq -= 52500;
        } // end "for"
    }
    MaxMag0 = MaxiMag;

    binx = CalcMaxBin(MaxiFreq - 16000); //5000
    if (binx != 0)
    {
        if (Maxmag > MaxiMag)
        {
            MaxiMag = Maxmag;
            MaxiFreq = MaxiFreq - 16000;
            MaxiBin = binx;
        }
    }
    binx = CalcMaxBin(MaxiFreq + 14000); //2500
    if (binx != 0)
    {
        if (Maxmag > MaxiMag)
        {
            MaxiMag = Maxmag;
            MaxiFreq = MaxiFreq + 14000;
            MaxiBin = binx;
        }
    }
    binx = CalcMaxBin(MaxiFreq + 8000); //1000
    if (binx != 0)
    {
        if (Maxmag > MaxiMag)
        {
            MaxiMag = Maxmag;
            MaxiFreq = MaxiFreq + 8000;
            MaxiBin = binx;
        }
    }
    if (MaxiFreq > fmaxSIhz)
        signal = 1.5 * MaxiMag;
    else
        signal = MaxiMag;
    fx = MaxiFreq;
    binx = MaxiBin;
    if (graph == 1)
    {
        x = 470 - (int)((double)(upper - MaxiFreq + binx * 93.75f) * Faktor + 0.5f);
        testFreq = (float)(fx - (int)(float)(binx * 93.75f + 0.05)) / 1000;
        if (signal * 5.0f > 164.0f) // same trigger as the result card: about -40 dBm
        {
            if (testFreq < 100000)
                sprintf(s_peak_f, "%.1f kHz", (float)testFreq);
            else
                sprintf(s_peak_f, "%.3f MHz", (float)testFreq / 1000);
            float mv = raw_to_mv(signal * 5.0f);
            sprintf(s_peak_db, "%.0f dBm", 10.0f * log10f(mv * mv / 50000.0f));
            s_peak_x = x;
        }
        else
        {
            s_peak_f[0] = 0;
            s_peak_x = -1;
        }
        s_state = 1;
        if (x >= G_X0 && x < G_X1)
            s_col[x] = signal; // correction
        Graph_Draw();
    }
    Maxmag = MaxiMag;
    found = 1;
    return 2;
}

// New, empty graph over the search screen (bottom buttons stay)
static void Spectrum_Show(void)
{
    SetUpperLower();
    sScan_Meas = 1;
    selector = 4;
    LCD_FillRect(LCD_MakePoint(0, 0), LCD_MakePoint(479, 232), UI_BG);
    Graph_Clear();
    breaker = 0;
}

// Auto: a new scan about every second, until the screen is touched.
// A touch on Exit leaves the graph at once, any other touch only stops Auto.
static void Spectrum_Auto(void)
{
    auto1 = 1;
    MarkButton(3, 1);
    for (;;)
    {
        if (SpectrumExec(1) == -1)
            break; // touched during the scan
        int i;
        for (i = 0; i < 25 && !TOUCH_IsPressed(); i++)
            Sleep(20);
        if (i < 25)
            break;
    }
    TOUCH_Poll(&pt);
    while (TOUCH_IsPressed())
        TOUCH_Poll(&pt);
    if (UI_FindButton(&tb_Scan[2], 1, pt) == 0) // EXIT
        sRepaint = 1;
    auto1 = 0;
    MarkButton(3, 0);
}

// Spectrum: one scan (or Auto scans when Auto was selected before)
void Spectrum(void)
{
    TOUCH_WaitRelease();
    Sleep(100);
    if (sScan_Meas == 0 || auto1)
        Spectrum_Show(); // first time: new graph; again: rescan over the old one
    if (auto1)
        Spectrum_Auto();
    else
        SpectrumExec(1);
}

// Auto: on the graph it starts the repeated scans at once; on the search
// screen it switches the repetition of "One band" on or off.
void Auto(void)
{
    TOUCH_WaitRelease();
    Sleep(100);
    if (sScan_Meas == 1)
    {
        Spectrum_Auto();
        return;
    }
    auto1 = !auto1;
    MarkButton(3, auto1);
}

static const UI_Button_t tb_Scan[SCAN_NBTN] = {
    UI_EDGE_BTN(2, 60, 126, FieldH, "FULL"),
    UI_EDGE_BTN(2, 110, 126, FieldH, "HAM"),
    UI_EDGE_BTN(2, 234, 91, FieldH, "EXIT"),
    UI_EDGE_BTN(98, 234, 91, FieldH, "AUTO"),
    UI_EDGE_BTN(194, 234, 91, FieldH, "FREQ"),
    UI_EDGE_BTN(2, 160, 126, FieldH, "BAND"),
    UI_EDGE_BTN(290, 234, 91, FieldH, "TEST"),
    UI_EDGE_BTN(386, 234, 91, FieldH, "SPECT"), // five buttons of one size, 96 px apart
};
static void OneBandBtn(void)
{
    OneBand();
}
static void (*const scan_act[SCAN_NBTN])(void) = {Full, HamBands, SCExit, Auto, freq, OneBandBtn, Test, Spectrum};

static void MarkButton(int idx, int active)
{
    const UI_Button_t *tb = &tb_Scan[idx];
    LCD_BeginFrame();
    // the frame's corners lie outside the rounded button: clear them first
    LCD_FillRect(LCD_MakePoint(tb->x, tb->y), LCD_MakePoint(tb->x + tb->w - 1, tb->y + tb->h - 1), UI_BG);
    UI_DrawButton(tb, 0);
    if (active)
        UI_Frame(tb->x, tb->y, tb->w, tb->h, UI_ACC);
    LCD_EndFrame();
}

void SPECTR_FindFreq(void)
{
    int cycl1;

    AreaSelected = 1;


    upper = 3900000ul;
    lower = 3500000ul;
    span = BS200;
    selector = 0;
    if (CFG_GetParam(CFG_PARAM_PAN_CENTER_F) == 0)
        f1 = 3500;
    else
        f1 = 3700;
    if (CFG_GetParam(CFG_PARAM_FIND_F))
    { // the last range
        f1 = CFG_GetParam(CFG_PARAM_FIND_F);
        span = SpanFromKhz(CFG_GetParam(CFG_PARAM_FIND_SPAN), BS200);
        SetUpperLower();
    }
    GEN_Init(); // fOsc, fLO off
    SetColours();
Repaint:
    GEN_SetF0Freq(0); // switch to off
    sScan_Meas = 0;
    sRepaint = 0;
    test = 0;
    cycl1 = 0;
    counter = 0;
    auto1 = 0;
    sExit = 0;
    FreqFound = 0;
    DrawScreen();
    Sleep(300);
    //PanFreqWindow(&f1, &span);
    TOUCH_WaitRelease();

    for (;;)
    {

        if (UI_HitTap(tb_Scan, scan_act, SCAN_NBTN) >= 0)
        {
            Sleep(50);
        }
        if (sExit == 1)
        {
            TOUCH_WaitRelease();

            return;
        }
        if (sRepaint == 1)
        {
            TOUCH_WaitRelease();
            goto Repaint;
        }

        if (auto1 == 1)
        {
            if (selector == 1)
            {
                cycl1++;
                if (cycl1 >= 20)
                { // 20 * 50 ms = 1s
                    cycl1 = 0;
                    ;
                    if (OneBandExec() == -1)
                        continue;
                }
            }
        }
        FreqFound = 0;
        Sleep(50);
    }
}
