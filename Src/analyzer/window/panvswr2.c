/*
 *   (c) Yury Kuchura
 *   kuchura@gmail.com
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 *
 *   Refactored panoramic VSWR / R-X / S11 / Smith screen:
 *    - every frame is rendered in the hidden buffer, cleared first, and
 *      shown only when complete (LCD_BeginFrame / LCD_EndFrame, vsync flip)
 *    - smoothed data is computed once per frame, band marking uses spans
 *    - bounds / NaN / overflow fixes, duplicated code folded into helpers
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
#include "mainwnd.h"

//==============================================================================
//                              Configuration
//==============================================================================
#define X0 26 // the right scales (|Z|, X) fit between the graph and the right column
#define Y0 19 // below the top bar (0..17)
#define WWIDTH 400
#define WHEIGHT 200
#define WY(offset) ((WHEIGHT + Y0) - (offset))
#define TOPBAR_H 17
// Right column of buttons: M1..M3, then "<", Z-, ">", Z+
#define RC_X 454
#define RC_W 25
#define RC_H 24

#define SW_NAVY LCD_RGB(12, 20, 32) // background of the sweep screen (night colours)
#define WGRIDCOLOR LCD_RGB(32, 44, 62)
#define WGRIDCOLOR_DAY LCD_RGB(220, 220, 220)
#define GRID_MAJOR ((ColourSelection == 1) ? LCD_RGB(175, 175, 175) : LCD_RGB(58, 76, 102))
#define AXIS_LABEL ((ColourSelection == 1) ? TextColor : LCD_RGB(200, 206, 216))
#define MARK_COLOR ((ColourSelection == 1) ? UI_ACC_DAY : UI_ACC)

uint32_t axisColor = WGRIDCOLOR;

#define WGRIDCOLORBR LCD_RGB(160, 160, 96)
#define RED1 LCD_RGB(245, 0, 0)
#define RED2 LCD_RGB(235, 0, 0)

#define RX_FILE_HEADER_LEN 100
#define RXP_MAGIC 58 // memory file header; 57: older files with the span as a table index

// Please read the article why smoothing looks beautiful but actually
// decreases precision, and averaging increases precision though looks ugly:
// http://www.microwaves101.com/encyclopedias/smoothing-is-cheating
#define SMOOTHOFS 1    // window 3
#define SMOOTHOFS_HI 3 // window 7

#define LIMIT_R 1999.f

// Smith chart centre / radius
#define cx0 240
#define cy0 126 // the j50 / -j50 labels fit between the top bar and the footer
#define smithradius 96

#define M_BGCOLOR LCD_RGB(0, 0, 64)    // Menu item background color
#define M_FGCOLOR LCD_RGB(255, 255, 0) // Menu item foreground color



void DrawFootText(void);
void DrawLoadStoreStatus(void);

typedef enum
{
    GRAPH_VSWR,
    GRAPH_VSWR_Z,
    GRAPH_VSWR_RX,
    GRAPH_RX,
    GRAPH_S11,
    GRAPH_SMITH,
    GRAPH_Smooth
} GRAPHTYPE;

//==============================================================================
//                      IARU region band tables
//==============================================================================
// Region 1            10.04.2020 DG2DRF
static const HAM_BANDS hamBands1[] =
    {
        {135ul, 138ul},
        {472ul, 479ul},
        {1810ul, 2000ul},
        {3500ul, 3800ul},
        {5351ul, 5366ul},
        {7000ul, 7200ul},
        {10100ul, 10150ul},
        {14000ul, 14350ul},
        {18068ul, 18168ul},
        {21000ul, 21450ul},
        {24890ul, 24990ul},
        {28000ul, 29700ul},
        {50000ul, 52000ul},
        {70000ul, 70500ul},
        {144000ul, 146000ul},
        {222000ul, 222000ul}, // not allowed
        {430000ul, 440000ul},
        {902000ul, 902000ul}, // not allowed
        {1240000ul, 1300000ul},
};

// Region 2    10.04.2020 DG2DRF
static const HAM_BANDS hamBands2[] =
    {
        {135ul, 138ul},
        {472ul, 479ul},
        {1800ul, 2000ul},
        {3500ul, 4000ul},
        {5351ul, 5366ul},
        {7000ul, 7300ul},
        {10100ul, 10150ul},
        {14000ul, 14350ul},
        {18068ul, 18168ul},
        {21000ul, 21450ul},
        {24890ul, 24990ul},
        {28000ul, 29700ul},
        {50000ul, 54000ul},
        {70000ul, 70000ul}, // not allowed
        {144000ul, 148000ul},
        {222000ul, 225000ul},
        {430000ul, 450000ul},
        {902000ul, 928000ul},
        {1240000ul, 1300000ul},
};

// Region 3          10.04.2020 DG2DRF
static const HAM_BANDS hamBands3[] =
    {
        {135ul, 138ul},
        {472ul, 479ul},
        {1800ul, 2000ul},
        {3500ul, 3900ul},
        {5351ul, 5366ul},
        {7000ul, 7300ul},
        {10100ul, 10150ul},
        {14000ul, 14350ul},
        {18068ul, 18168ul},
        {21000ul, 21450ul},
        {24890ul, 24990ul},
        {28000ul, 29700ul},
        {50000ul, 54000ul},
        {70000ul, 70000ul}, // not allowed
        {144000ul, 148000ul},
        {222000ul, 222000ul}, // not allowed
        {430000ul, 450000ul},
        {902000ul, 902000ul}, // not allowed
        {1240000ul, 1300000ul},
};

// LPD bands; not verified "low power devices"
static const HAM_BANDS lpd[] =
    {
        {50000ul, 54000ul},
        {144000ul, 148000ul},
        {220000ul, 225000ul},
        {430000ul, 450000ul},
        {902000ul, 928000ul},
        {1240000ul, 1300000ul}};

typedef struct
{
    const HAM_BANDS *bands;
    uint32_t count;
} BandRegion;

#define REGION(t) {(t), sizeof(t) / sizeof(*(t))}
static const BandRegion regions[] = {REGION(hamBands1), REGION(hamBands2), REGION(hamBands3), REGION(lpd)};
#define NUM_REGIONS (sizeof(regions) / sizeof(*regions))

// DG2DRF Regionsauswahl
static const BandRegion *CurrentRegion(void)
{
    uint32_t r = CFG_GetParam(CFG_PARAM_REGION);
    return (r < NUM_REGIONS) ? &regions[r] : NULL;
}

unsigned long GetUpper(int i)
{
    const BandRegion *r = CurrentRegion();
    if (!r || i < 0 || (uint32_t)i >= r->count)
        return 0;
    return 1000ul * r->bands[i].fhi;
}

unsigned long GetLower(int i)
{
    const BandRegion *r = CurrentRegion();
    if (!r || i < 0 || (uint32_t)i >= r->count)
        return 0;
    return 1000ul * r->bands[i].flo;
}

int IsFinHamBands(uint32_t f_kHz)
{
    const BandRegion *r = CurrentRegion();
    if (!r)
        return 0;
    for (uint32_t i = 0; i < r->count; i++)
    {
        if ((f_kHz >= r->bands[i].flo) && (f_kHz <= r->bands[i].fhi))
            return 1;
    }
    return 0;
}

//==============================================================================
//                            Span / frequency tables
//==============================================================================
// ** WK ** / DL8MBY:
const char *BSSTR[] =	   {"2 kHz",   "4 kHz",   "10 kHz",  "20 kHz",  "40 kHz",  "100 kHz", "200 kHz", "400 kHz",
					   	   	"1 MHz",   "2 MHz",   "4 MHz",   "10 MHz",  "20 MHz",  "40 MHz",
					        "100 MHz", "200 MHz", "400 MHz", "500 MHz", "700 MHz", "1.0 GHz"};
const char *BSSTR_HALF[] = {"1 kHz",   "2 kHz",   "5 kHz",   "10 kHz",  "20 kHz",  "50 kHz",  "100 kHz", "200 kHz",
					        "500 kHz", "1 MHz",   "2 MHz",   "5 MHz",   "10 MHz",  "20 MHz",
					        "50 MHz",  "100 MHz", "200 MHz", "250 MHz", "350 MHz", "0.5 GHz"};
const uint32_t BSVALUES[] = {2, 		4, 		   10, 		  20,        40,        100,       200,       400,
						     1000,      2000,      4000,      10000,     20000,     40000,
							 100000,    200000,    400000, 	  500000,    700000,    1000000};
#define NUM_BSVALUES (sizeof(BSVALUES) / sizeof(*BSVALUES))
_Static_assert(NUM_BSVALUES == BS_COUNT, "BANDSPAN enum (panvswr2.h) does not match BSVALUES");
_Static_assert(sizeof(BSSTR) / sizeof(*BSSTR) == BS_COUNT, "BSSTR size");
_Static_assert(sizeof(BSSTR_HALF) / sizeof(*BSSTR_HALF) == BS_COUNT, "BSSTR_HALF size");

BANDSPAN SpanNear(uint32_t khz)
{
    int i = 0;
    while (i < BS_COUNT - 1 && BSVALUES[i + 1] <= khz)
        i++;
    // khz between BSVALUES[i] and BSVALUES[i + 1]: the nearer one by ratio
    if (i < BS_COUNT - 1 && khz > BSVALUES[i] &&
        (uint64_t)khz * khz >= (uint64_t)BSVALUES[i] * BSVALUES[i + 1])
        i++;
    return (BANDSPAN)i;
}

bool SpanFits(uint32_t fHz, BANDSPAN s)
{
    const uint32_t w = 1000u * BSVALUES[s];
    const bool center = CFG_GetParam(CFG_PARAM_PAN_CENTER_F) != 0;
    const uint32_t fstart = center ? fHz - w / 2 : fHz;
    const uint32_t fend = center ? fHz + w / 2 : fHz + w;
    return fstart < fend && fstart >= BAND_FMIN && fend <= CFG_GetParam(CFG_PARAM_BAND_FMAX); // fstart < fend: no wrap
}

BANDSPAN SpanFromKhz(uint32_t khz, BANDSPAN dflt)
{
    for (int i = 0; i < BS_COUNT; i++)
    {
        if (BSVALUES[i] == khz)
            return (BANDSPAN)i;
    }
    return dflt;
}

BANDSPAN SpanCover(uint32_t khz)
{
    int i = 0;
    while (i < BS_COUNT - 1 && BSVALUES[i] < khz)
        i++;
    return (BANDSPAN)i;
}

//==============================================================================
//                                 State
//==============================================================================

static int holdScale; // hold scale for "Auto" mode
static float MIN_S11;

static char autoScanFactor = 0;
static uint32_t f1 = 14000000; // Scan range start frequency, in Hz
static BANDSPAN span = BS4M;
static LCDPoint pt;
static int tapPending; // the tap that aborted a scan (pt): handled even if the finger is already up
static int viewHeld;   // a scan ended with the finger of a view tap still down: the loop ignores it
void Switch_Menu(void);
void Store(void);
void DiagType(void);
static void Btn3(void);

static float complex values[WWIDTH + 1];
static int drawEnd = WWIDTH; // last valid column (less only during the first scan)
static int scanning;         // a scan is drawn point by point: the automatic cursor waits
static float complex smoothVals[WWIDTH + 1];

uint32_t RXPHeader[5][5] = {};

// Memory slots M1..M3 (one malloc'ed block while the screen is active)
static float complex *savedValues[3];
static int isMLoaded[3];
static int s_cmp;                          // COMPARE: 0 off, 1..3 = memory drawn under the measured curve
static float complex s_cmpZ[WWIDTH + 1];   // that memory at the frequencies of the present columns, NAN outside of its range
#define CMP_COLOR ((ColourSelection == 1) ? LCD_RGB(0, 90, 200) : LCD_RGB(90, 200, 255))
#define CMP_COLOR_X ((ColourSelection == 1) ? LCD_RGB(170, 0, 170) : LCD_RGB(240, 130, 230))

static int isMeasured = 0;
static uint32_t cursorPos;
static GRAPHTYPE grType = GRAPH_VSWR;
static uint32_t isSaved = 0;
static uint32_t cursorChangeCount = 0;
static uint32_t autofast = 0; // 0 stopped, 1 FAST (repeated fast scans), 2 FINE (repeated full scans)

// Footer: six buttons of one size
#define FB_Y 238
#define FB_H 33
#define FB_W 77
#define FB_X(i) ((i) * (FB_W + 3))
static int loglog = 0; // scale for SWR
static int ManualCursor;
static int redrawRequired;
static int scanRequest; // 0 = none, 1 = fast scan, 2 = full scan (every column)
static int genRunning;  // generator left on between scans
static float complex scanBuf[WWIDTH + 1];
static int Switch;
#define PV_NBTN 11
static UI_Button_t tb_PANVSWR[PV_NBTN]; // the buttons of the sweep screen, see below


int cursorVisible;
uint32_t AutoCursor;
float freqMHzf;

#define MEMMODE_LOAD 0
#define MEMMODE_STORE 1
uint8_t memMode = 0; // 0 :Load Mode, 1 :Store Mode

static bool rqExitSWR;

uint32_t fxkHzs;          // Scan range start frequency, in kHz

void SWR_Exit0(void) //                     Button 0
{
    rqExitSWR = true; // exit program
}

void DrawX_Scale(float maxRXi, float minRXi);

static void DrawRX(int SelQu, int SelEqu);

//==============================================================================
//                               Small helpers
//==============================================================================
// float -> int that is safe for NaN / inf / out of range values
int ClampInt(float v, int lo, int hi)
{
    if (!(v > (float)lo))
        return lo;
    if (v >= (float)hi)
        return hi;
    return (int)v;
}

static float ClampF(float v, float lo, float hi)
{
    if (!(v > lo))
        return lo;
    return (v > hi) ? hi : v;
}

static int swroffset(float swr)
{
    if (!(swr > 1.0f)) // also catches NaN
        return 0;
    // LOG: SWR 30 at the top (WHEIGHT / log10(30)); LOG2 is scaled the same way below
    float offs = roundf(135.4f * log10f(swr));
    if (offs >= WHEIGHT)
        return WHEIGHT - 1;
    return (int)offs;
}

// SWR -> vertical offset in the current (linear or log-log) scale
static int swrCurveOffset(float swr)
{
    if (loglog == 1) // LOG2: unchanged scale up to SWR 20 (150 log10(14 log10(swr) + 1))
        return swroffset(powf(14.0f * log10f(swr) + 1.0f, 150.0f / 135.4f));
    return swroffset(swr);
}

static float S11Calc(float swr)
{
    if (isinf(swr))
        return 0.0f;
    float g = (swr - 1.0f) / (swr + 1.0f);
    if (!(g > 1e-5f)) // swr == 1 (or garbage): avoid -inf
        return -100.0f;
    return 20.0f * log10f(g);
}

// Start frequency of the scan range, Hz
static uint32_t FStart(void)
{
    if (CFG_GetParam(CFG_PARAM_PAN_CENTER_F) == 0)
        return f1;
    uint32_t half = 500u * BSVALUES[span];
    return (f1 > half) ? (f1 - half) : 0;
}

// Frequency step between two screen columns, Hz (exact: all BSVALUES are even)
static uint32_t DeltaF(void)
{
    return (BSVALUES[span] * 1000u) / WWIDTH;
}

// Memory n (1..3) at the columns of the present sweep -> s_cmpZ. Returns the number of columns in its range
static int CmpFill(int n)
{
    const uint32_t mf = RXPHeader[n][1], ms = RXPHeader[n][2]; // f1 Hz, span kHz (0: old file)
    const int ok = isMLoaded[n - 1] && ms != 0;
    const float half = CFG_GetParam(CFG_PARAM_PAN_CENTER_F) ? 500.f * (float)ms : 0.f; // same rule as FStart()
    const float d0 = (float)((int32_t)(FStart() - mf)) + half;                          // Hz from the start of the memory
    const float k = ok ? (float)WWIDTH / (1000.f * (float)ms) : 0.f;
    int cnt = 0;
    for (int i = 0; i <= WWIDTH; i++)
    {
        const float p = (d0 + (float)i * (float)DeltaF()) * k;
        if (!ok || !(p >= -0.01f) || p > WWIDTH + 0.01f)
        {
            s_cmpZ[i] = NAN;
            continue;
        }
        const int j = ClampInt(p, 0, WWIDTH - 1);
        const float t = p - (float)j;
        const float complex a = OSL_GFromZ(savedValues[n - 1][j], 50.f), b = OSL_GFromZ(savedValues[n - 1][j + 1], 50.f);
        s_cmpZ[i] = OSL_ZFromG(a + (b - a) * t, 50.f);
        cnt++;
    }
    return cnt;
}

// The memory as a line: y[i] in px, INT16_MIN where there is no data
static void CmpLine(const int16_t *y, LCDColor c)
{
    for (int i = 1; i <= WWIDTH; i++)
        if (y[i - 1] != INT16_MIN && y[i] != INT16_MIN)
            LCD_Line(LCD_MakePoint(X0 + i - 1, y[i - 1]), LCD_MakePoint(X0 + i, y[i]), c);
}

static int ScanStep(void)
{
    int s = autoScanFactor;
    if (s < 1)
        s = 1;
    if (s > WWIDTH / 2)
        s = WWIDTH / 2;
    return s;
}

static void ApplyAutoCursor(uint32_t idx)
{
    if (scanning)
        return; // moved only when the whole graph is new
    if ((AutoCursor == 2) || ((AutoCursor == 1) && (ManualCursor == 0)))
        cursorPos = idx;
}

// Smoothed copy of the measured data, computed once per frame.
// Averaged on G, not on Z: a Z average is pulled by high impedances and moves the SWR minimum.
static void UpdateSmooth(void)
{
    const int half = (f1 > CFG_GetParam(CFG_PARAM_BAND_FMAX)) ? SMOOTHOFS_HI : SMOOTHOFS;
    const float inv = 1.0f / (float)(2 * half + 1);

    for (int idx = 0; idx <= WWIDTH; idx++)
    {
        float re = 0.f, im = 0.f;
        for (int k = -half; k <= half; k++)
        {
            int j = idx + k;
            if (j < 0)
                j = 0;
            else if (j > drawEnd)
                j = drawEnd;
            const float complex g = OSL_GFromZ(values[j], 50.f);
            re += crealf(g);
            im += cimagf(g);
        }
        smoothVals[idx] = OSL_ZFromG((re * inv) + (im * inv) * I, 50.f);
    }
}

/*
   This function is based on:
   "Nice Numbers for Graph Labels" article by Paul Heckbert
   from "Graphics Gems", Academic Press, 1990
   nicenum: find a "nice" number approximately equal to x.
   Round the number if round=1, take ceiling if round=0
 */
static float nicenum(float x, int round)
{
    if (!(x > 0.f))
        return 1.f;

    int expv = (int)floorf(log10f(x)); /* exponent of x */
    float p = powf(10.f, (float)expv);
    float f = x / p; /* between 1 and 10 */
    float nf;        /* nice, rounded fraction */

    if (round)
    {
        if (f < 1.5f)
            nf = 1.f;
        else if (f < 3.f)
            nf = 2.f;
        else if (f < 7.f)
            nf = 5.f;
        else
            nf = 10.f;
    }
    else
    {
        if (f <= 1.f)
            nf = 1.f;
        else if (f <= 2.f)
            nf = 2.f;
        else if (f <= 5.f)
            nf = 5.f;
        else
            nf = 10.f;
    }
    return nf * p;
}

// A "nice" vertical axis
typedef struct
{
    float gmin, gmax, grange, d;
    int nfrac;
} Axis;

static void AxisInit(Axis *a, float vmin, float vmax, int nticks, int maxFrac)
{
    float range = nicenum(vmax - vmin, 0);
    a->d = nicenum(range / (float)(nticks - 1), 1);
    a->gmin = floorf(vmin / a->d) * a->d;
    a->gmax = ceilf(vmax / a->d) * a->d;
    a->grange = a->gmax - a->gmin;
    if (!(a->grange > 0.f))
        a->grange = a->d;
    int nfrac = (int)fmaxf(-floorf(log10f(a->d)), 0.f);
    a->nfrac = (nfrac > maxFrac) ? maxFrac : nfrac;
}

// Unclamped vertical offset (for grid lines and labels)
static int AxisYRaw(const Axis *a, float v)
{
    return ClampInt(((v - a->gmin) * WHEIGHT) / a->grange, -1000, 1000) + 1;
}

// Vertical offset limited to the plot area (for curves)
static int AxisY(const Axis *a, float v)
{
    int y = AxisYRaw(a, v);
    if (y < 0)
        return 0;
    return (y > WHEIGHT) ? WHEIGHT : y;
}

// Number of grid intervals of the axis
static int AxisSteps(const Axis *a)
{
    int n = (int)lroundf(a->grange / a->d);
    return (n > 40) ? 40 : n;
}

// Comet: while a sweep runs, the last measured columns are drawn brighter,
// fading back into the curve colour, so the reading position is visible
#define COMET_LEN 24
static int cometHead = -1; // column measured last, -1: no sweep running

static LCDColor CometCol(int i, LCDColor c)
{
    const int d = cometHead - i;
    if (cometHead < 0 || d < 0 || d >= COMET_LEN)
        return c;
    const uint32_t a = (uint32_t)(256 * (COMET_LEN - d) / COMET_LEN), na = 256u - a; // white share
    const uint32_t r = (((c >> 16) & 0xFF) * na + 255u * a) >> 8;
    const uint32_t g = (((c >> 8) & 0xFF) * na + 255u * a) >> 8;
    const uint32_t b = ((c & 0xFF) * na + 255u * a) >> 8;
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

// Curve segment, thickened if "fat lines" are selected
static void DrawSeg(int x0, int y0, int x1, int y1, LCDColor c)
{
    const int i = x1 - X0;
    const int d = cometHead - i;
    if (cometHead >= 0 && d >= 0 && d < COMET_LEN)
    { // comet: bright and thick at the head, thinner and darker along the tail
        c = CometCol(i, c);
        const int t = (d < COMET_LEN / 3) ? 2 : 1;
        for (int k = -t; k <= t; k++)
            LCD_Line(LCD_MakePoint(x0, y0 + k), LCD_MakePoint(x1, y1 + k), c);
        if (d == 0)
            LCD_FillCircle(LCD_MakePoint(x1, y1), 4, LCD_WHITE);
        return;
    }
    LCD_Line(LCD_MakePoint(x0, y0), LCD_MakePoint(x1, y1), c);
    if (FatLines)
    {
        LCD_Line(LCD_MakePoint(x0, y0 - 1), LCD_MakePoint(x1, y1 - 1), c);
        LCD_Line(LCD_MakePoint(x0, y0 + 1), LCD_MakePoint(x1, y1 + 1), c);
    }
}

//==============================================================================
//                                  Beeps
//==============================================================================

static int Beeper = 0;

static uint32_t beepOffTick;
static int beepActive;

static void BeepService(void)
{
    if (beepActive && (int32_t)(HAL_GetTick() - beepOffTick) >= 0)
    {
        UB_TIMER2_Stop();
        beepActive = 0;
    }
}

void OneBeep(int repeatNumber) // always one short beep now
{
    (void)repeatNumber;
    if ((BeepOn1 == 1) && (Beeper == 1) && !beepActive)
    {
        SND_Play(SND_TICK);
        UB_TIMER2_Init_FRQ(880);
        UB_TIMER2_Start();
        beepOffTick = HAL_GetTick() + 60;
        beepActive = 1;
    }
}

#define CURSOR_COLOR LCD_RGB(40, 40, 255)

// y of the main curve in each column (diamond of the cursor), valid while curveOk
static int16_t curveY[WWIDTH + 1];
static int curveOk;

// Cursor: a dashed accent line with a diamond on the curve (Smith: a cross), drawn as part of the frame
static void ShowCursor(void)
{
    cursorVisible = 1;
    if (grType == GRAPH_SMITH)
    {
        if (!isMeasured)
            return;
        float complex g = OSL_GFromZ(values[cursorPos], (float)CFG_GetParam(CFG_PARAM_R0));
        int x = (int)roundf(cx0 + crealf(g) * smithradius);
        int y = (int)roundf(cy0 - cimagf(g) * smithradius);
        LCD_FillRect(LCD_MakePoint(x - 5, y), LCD_MakePoint(x + 5, y + 1), CURSOR_COLOR);
        LCD_FillRect(LCD_MakePoint(x, y - 5), LCD_MakePoint(x + 1, y + 5), CURSOR_COLOR);
        return;
    }
    const int x = X0 + (int)cursorPos;
    for (int y = Y0; y < Y0 + WHEIGHT; y += 6)
        LCD_VLine(LCD_MakePoint(x, y), 3, MARK_COLOR);
    if (curveOk && isMeasured && (int)cursorPos <= drawEnd)
    {
        const int cy = curveY[cursorPos];
        for (int k = -5; k <= 5; k++) // diamond: accent edge, light centre
        {
            const int h = 5 - abs(k);
            LCD_HLine(LCD_MakePoint(x - h, cy + k), 2 * h + 1, MARK_COLOR);
            if (h > 1)
                LCD_HLine(LCD_MakePoint(x - h + 2, cy + k), 2 * h - 3, LCD_RGB(255, 236, 200));
        }
    }
}

// Text in the top bar at x; returns the x after it
static int BarText(int x, const char *t, LCDColor c)
{
    UI_Text(FONT_FRAN, x, 0, t, c);
    return x + FONT_GetStrPixelWidth(FONT_FRAN, t);
}

// Top bar: graph type in the colours of its curves, Z0, the values at the cursor, battery icon
static void DrawTopBar(void)
{
    char buf[40];
    const int r0 = (int)CFG_GetParam(CFG_PARAM_R0);

    LCD_FillRect(LCD_MakePoint(0, 0), LCD_MakePoint(479, TOPBAR_H - 1), UI_BAR);
    LCD_HLine(LCD_MakePoint(0, TOPBAR_H), 480, UI_EDGE);
    LCD_VLine(LCD_MakePoint(3, 2), 12, UI_SUB); // icon: axes and a curve
    LCD_HLine(LCD_MakePoint(3, 13), 13, UI_SUB);
    LCD_Line(LCD_MakePoint(5, 11), LCD_MakePoint(8, 5), UI_ACC);
    LCD_Line(LCD_MakePoint(8, 5), LCD_MakePoint(11, 9), UI_ACC);
    LCD_Line(LCD_MakePoint(11, 9), LCD_MakePoint(15, 3), UI_ACC);

    int x = 22;
    switch (grType)
    {
    case GRAPH_RX:
        x = BarText(x, "R", CurvColor);
        x = BarText(x, " / ", UI_SUB);
        x = BarText(x, "X", LCD_RED);
        break;
    case GRAPH_S11:
        x = BarText(x, "S11", CurvColor);
        break;
    case GRAPH_SMITH:
        x = BarText(x, "SMITH", UI_TXT);
        break;
    default:
        x = BarText(x, "SWR", CurvColor);
        if (grType == GRAPH_VSWR_Z)
            x = BarText(x, "  |Z|", LCD_RED);
        else if (grType == GRAPH_VSWR_RX)
        {
            x = BarText(x, "  R", UI_TXT);
            x = BarText(x, " X", LCD_RED);
        }
        break;
    }
    x = BarText(x + 12, "Z0 ", UI_SUB);
    snprintf(buf, sizeof buf, "%d", r0);
    x = BarText(x, buf, UI_TXT);

    if (isMeasured && (int)cursorPos <= drawEnd)
    {
        const float complex rx = values[cursorPos];
        const float swr = DSP_CalcVSWR(rx);
        const double fcur = FStart() / 1000.0 + (double)cursorPos * BSVALUES[span] / WWIDTH; // kHz
        if (fcur * 1000.0 > (double)(CFG_GetParam(CFG_PARAM_BAND_FMAX) + 1))
            snprintf(buf, sizeof buf, "--- MHz");
        else
            snprintf(buf, sizeof buf, "%.3f MHz", fcur / 1000);
        x = BarText(x + 12, buf, UI_ACC);
        if ((grType == GRAPH_S11) && (CFG_GetParam(CFG_PARAM_S11_SHOW) == 1))
        {
            x = BarText(x + 12, "S11 ", UI_SUB);
            snprintf(buf, sizeof buf, "%.2f dB", S11Calc(swr));
        }
        else
        {
            x = BarText(x + 12, "SWR ", UI_SUB);
            snprintf(buf, sizeof buf, "%.2f", swr);
        }
        x = BarText(x, buf, UI_ACC);
        snprintf(buf, sizeof buf, "%.1f %c j%.1f", crealf(rx), cimagf(rx) < 0 ? '-' : '+', fabsf(cimagf(rx)));
        x = BarText(x + 12, buf, UI_TXT);

        if (s_cmp)
        { // the memory at the cursor and how much the measured value is above it
            snprintf(buf, sizeof buf, "M%d ", s_cmp);
            x = BarText(x + 12, buf, CMP_COLOR);
            const float ms = DSP_CalcVSWR(s_cmpZ[cursorPos]);
            if (isnan(crealf(s_cmpZ[cursorPos])))
                snprintf(buf, sizeof buf, "---");
            else if ((grType == GRAPH_S11) && (CFG_GetParam(CFG_PARAM_S11_SHOW) == 1))
                snprintf(buf, sizeof buf, "%.1f (%+.1f)", S11Calc(ms), S11Calc(swr) - S11Calc(ms));
            else
                snprintf(buf, sizeof buf, "%.2f (%+.2f)", ms, swr - ms);
            BarText(x, buf, UI_TXT);
            BarBatteryAt(450, 3, UI_BAR);
            return;
        }

        // MCL (matched cable loss) and Q, each only if it fits left of the battery
        const float ga = cabsf(OSL_GFromZ(rx, (float)r0)); // |G|
        float q = 0.f;
        if ((crealf(rx) > 0.1f) && (fabsf(cimagf(rx)) > crealf(rx)))
            q = fminf(fabsf(cimagf(rx) / crealf(rx)), 2000.f);
        char mcl[16], qs[16];
        snprintf(mcl, sizeof mcl, "%.2f", (ga > 0.01f) ? (-10.f * log10f(ga)) : 99.f);
        snprintf(qs, sizeof qs, "%.1f", q);
        const int lim = 446, wl = FONT_GetStrPixelWidth(FONT_FRAN, "MCL ");
        if (x + 12 + wl + FONT_GetStrPixelWidth(FONT_FRAN, mcl) <= lim)
        {
            x = BarText(x + 12, "MCL ", UI_SUB);
            x = BarText(x, mcl, UI_TXT);
            if (x + 12 + FONT_GetStrPixelWidth(FONT_FRAN, "Q ") + FONT_GetStrPixelWidth(FONT_FRAN, qs) <= lim)
            {
                x = BarText(x + 12, "Q ", UI_SUB);
                BarText(x, qs, UI_TXT);
            }
        }
    }
    BarBatteryAt(450, 3, UI_BAR);
}

static void RedrawWindow(void);

// Moves the cursor: the whole frame is drawn again (hidden buffer, then shown)
static void SetCursor(uint32_t idx)
{
    if (idx > WWIDTH)
        idx = WWIDTH;
    if (idx == cursorPos && cursorVisible)
        return;
    ManualCursor = 1;
    cursorPos = idx;
    const uint32_t saved = isSaved;
    RedrawWindow();
    isSaved = saved;
}

static void CursorStep(int dir, int n)
{
    int t = (int)cursorPos + dir * n;
    if (t < 0)
        t = 0;
    if (t > WWIDTH)
        t = WWIDTH;
    SetCursor((uint32_t)t);
}

// Tap = exactly one step; holding repeats after a pause and speeds up
static void CursorHold(int dir)
{
    const uint32_t t0 = HAL_GetTick();
    uint32_t next = t0 + 350;
    CursorStep(dir, 1);
    while (TOUCH_IsPressed())
    {
        const uint32_t now = HAL_GetTick();
        BeepService();
        if ((int32_t)(now - next) >= 0)
        {
            const uint32_t held = now - t0;
            CursorStep(dir, (held > 2500) ? 4 : (held > 1200) ? 2 : 1);
            next = now + 25;
        }
    }
}

static void DrawFootMsg(const char *txt, uint32_t color)
{
    UI_Box(130, FB_Y, 220, FB_H, UI_BAR, color, 1);
    UI_TextC(FONT_FRAN, 130, FB_Y, 220, FB_H, txt, color);
    LCD_Present();
    Sleep(2000);
    DrawFootText();
}

static void DrawSavedText(void)
{
    DrawFootMsg("Snapshot saved", UI_GOOD);
}

//==============================================================================
//                                   Grid
//==============================================================================
// Label of a horizontal grid line at y, right aligned left of the graph
static void YLabel(const char *s, int y, LCDColor c)
{
    int ty = y - 8;
    if (ty < TOPBAR_H + 1)
        ty = TOPBAR_H + 1;
    UI_Text(FONT_FRAN, X0 - 4 - FONT_GetStrPixelWidth(FONT_FRAN, s), ty, s, c);
}

// Label of the right scale (|Z|, X) at y, right aligned left of the right column
static void RLabel(const char *s, int y, LCDColor c)
{
    int ty = y - 8;
    if (ty < TOPBAR_H + 1)
        ty = TOPBAR_H + 1;
    UI_Text(FONT_FRAN, RC_X - 3 - FONT_GetStrPixelWidth(FONT_FRAN, s), ty, s, c);
}

static void DrawGrid(GRAPHTYPE type)
{
    const uint32_t fstart = FStart();
    const LCDColor major = GRID_MAJOR;

    // Mark ham bands with colored background (runs of columns, not column by column)
    {
        int run = -1;
        for (int i = 0; i <= WWIDTH + 1; i++)
        {
            int in = (i <= WWIDTH) && IsFinHamBands(fstart / 1000 + (i * BSVALUES[span]) / WWIDTH);
            if (in && run < 0)
                run = i;
            else if (!in && run >= 0)
            {
                LCD_FillRect(LCD_MakePoint(X0 + run, Y0), LCD_MakePoint(X0 + i - 1, Y0 + WHEIGHT - 1), (ColourSelection == 1) ? Color3 : LCD_RGB(18, 66, 46));
                run = -1;
            }
        }
    }
    LCD_Rectangle(LCD_MakePoint(X0, Y0), LCD_MakePoint(X0 + WWIDTH, Y0 + WHEIGHT), major);

    // F grid and labels: a vertical line every 50 pixels, "MHz" after the first label
    // label digits: enough that neighbouring labels differ (narrow spans), labels 100 px apart when long
    const double fTop = (fstart + 1000.0 * BSVALUES[span]) / 1e6;
    int dec = (fTop > 999.99) ? 0 : (fTop > 99.99) ? 1 : 2;
    int need = 0;
    while (need < 3 && (BSVALUES[span] / 8000.0) * pow(10, need) < 2.0)
        need++;
    if (need > dec)
        dec = need;
    const int intd = (fTop >= 1000) ? 4 : (fTop >= 100) ? 3 : (fTop >= 10) ? 2 : 1;
    const int every = (intd + 1 + dec > 5) ? 2 : 1; // in grid lines
    const int nlines = WWIDTH / 50;
    int freeX = 0; // labels never overlap
    for (int i = 0; i <= nlines; i++)
    {
        const int x = X0 + i * 50;
        const double fMHz = (fstart / 1000.0 + (double)i * BSVALUES[span] / nlines) / 1000.0;
        if (fMHz * 1e6 > (double)(CFG_GetParam(CFG_PARAM_BAND_FMAX) + 1))
            continue;
        if (i > 0 && i < nlines)
            LCD_VLine(LCD_MakePoint(x, Y0 + 1), WHEIGHT - 1, major);
        if ((i % every) != 0)
            continue;
        char fr[16];
        snprintf(fr, sizeof fr, "%.*f", dec, fMHz);
        const int w = FONT_GetStrPixelWidth(FONT_FRAN, fr);
        int lx = (i == 0) ? x : x - w / 2;
        if (lx + w > RC_X - 2)
            lx = RC_X - 2 - w; // left of the right column
        if (lx < freeX)
            continue;
        UI_Text(FONT_FRAN, lx, Y0 + WHEIGHT + 2, fr, AXIS_LABEL);
        freeX = lx + w + 6;
        if (i == 0)
        {
            UI_Text(FONT_FRAN, freeX - 2, Y0 + WHEIGHT + 2, "MHz", UI_SUB);
            freeX += FONT_GetStrPixelWidth(FONT_FRAN, "MHz") + 4;
        }
    }

    // SWR grid and labels: labelled lines brighter
    if ((type == GRAPH_VSWR) || (type == GRAPH_VSWR_Z) || (type == GRAPH_VSWR_RX) || (type == GRAPH_Smooth))
    {
        static const float swrs[] = {1.0, 1.1, 1.2, 1.3, 1.4, 1.5, 2.0, 2.5, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 9.0, 10., 15., 20., 30.};
        static const char labelsLin[] = {1, 0, 0, 0, 0, 1, 1, 0, 1, 1, 1, 0, 0, 0, 0, 1, 1, 1, 1};
        static const char labelsLog[] = {1, 1, 1, 0, 0, 1, 1, 0, 1, 0, 1, 0, 0, 0, 0, 1, 0, 1, 0};
        const char *labels = (loglog == 0) ? labelsLin : labelsLog;
        const int nswrs = sizeof(swrs) / sizeof(swrs[0]);

        for (int i = 0; i < nswrs; i++)
        {
            if (loglog == 1 && swrs[i] > 20.f)
                break; // LOG2 ends at SWR 20
            const int y = WY(swrCurveOffset(swrs[i]));
            if (i > 0 && y > Y0)
                LCD_HLine(LCD_MakePoint(X0 + 1, y), WWIDTH - 1, labels[i] ? major : axisColor);
            if (labels[i])
            {
                char s[12];
                if ((int)(10 * swrs[i]) % 10 == 0)
                    snprintf(s, sizeof s, "%d", (int)swrs[i]);
                else
                    snprintf(s, sizeof s, "%.1f", swrs[i]);
                YLabel(s, y, AXIS_LABEL);
            }
        }
    }
}

//==============================================================================
//                                Measurements
//==============================================================================
static uint32_t Fs, Fp; // in Hz
static float Cp, Rs;

static float complex SanitizeZ(float complex z)
{
    float re = crealf(z), im = cimagf(z);
    if (!isfinite(re))
        re = 0.0f;
    if (!isfinite(im))
        im = 0.0f;
    return re + im * I;
}

// The graph is updated point by point: each measured point replaces the old
// value of its column (columns skipped by the fast scan get a straight line
// for now) and the frame is drawn again every SCAN_DRAW_MS.
// Returns 1 when the scan is complete (values[] updated), 0 when a new touch
// interrupted it (the previous values[] are restored and redrawn).
#define SCAN_DRAW_MS 80
// Columns between the measured points a and b: parabola through t0, t1, t2
static void InterpSeg(int a, int b, int t0, int t1, int t2)
{
    if (b - a <= 1)
        return;
    const float complex G0 = OSL_GFromZ(values[t0], 50.f);
    const float complex G1 = OSL_GFromZ(values[t1], 50.f);
    const float complex G2 = OSL_GFromZ(values[t2], 50.f);
    for (int k = a + 1; k < b; k++)
    {
        float complex Gi = OSL_ParabolicInterpolation(G0, G1, G2, (float)t0, (float)t1, (float)t2, (float)k);
        values[k] = OSL_ZFromG(Gi, 50.f);
    }
}

// Columns between the measured points t1 and t2: cubic on G through t0..t3
// (parabola when the spacing is not even, i.e. next to the shortened last step)
static void InterpSeg4(int t0, int t1, int t2, int t3)
{
    if (t2 - t1 <= 1)
        return;
    if (t1 - t0 != t2 - t1 || t3 - t2 != t2 - t1)
    {
        InterpSeg(t1, t2, t0, t1, t2);
        return;
    }
    const float complex G0 = OSL_GFromZ(values[t0], 50.f), G1 = OSL_GFromZ(values[t1], 50.f);
    const float complex G2 = OSL_GFromZ(values[t2], 50.f), G3 = OSL_GFromZ(values[t3], 50.f);
    for (int k = t1 + 1; k < t2; k++)
        values[k] = OSL_ZFromG(OSL_CubicInterpolation(G0, G1, G2, G3, (float)(k - t1) / (float)(t2 - t1)), 50.f);
}

// Taps that only change the view (MENU, LOG, TYPE, the graph) during a scan: done at once, the scan goes on
static int ViewTap(void)
{
    const int b = UI_FindButton(tb_PANVSWR, PV_NBTN, pt);
    if (b == 1 || (b == 2 && Switch == 0) || b == 3)
    { // MENU, LOG scale, TYPE: pressed look and click as in UI_HitTap
        UI_Flash(&tb_PANVSWR[b]);
        if (b == 1)
            Switch_Menu();
        else if (b == 2)
            Store();
        else
            Btn3();
    }
    else if (b < 0 && pt.y >= 60 && pt.y < 190 && pt.x > 60 && pt.x < 400)
    {
        DiagType();
        UI_Click();
    }
    else
        return 0;
    return 1;
}

static int ScanRXFast(int step)
{
    const uint32_t fstart = FStart();
    const uint32_t deltaF = DeltaF();
    const uint32_t nscans = CFG_GetParam(CFG_PARAM_PAN_NSCANS);
    const int cubic = CFG_GetParam(CFG_PARAM_CUBIC) != 0;
    const int first = !isMeasured; // nothing to show behind the new curve
    int meas[WWIDTH + 2];
    int m = 0;
    uint32_t lastPoll = HAL_GetTick();
    uint32_t lastDraw = HAL_GetTick();
    int held = 0; // finger of a view tap still down

    if (!first)
        memcpy(scanBuf, values, sizeof values); // restored if the scan is interrupted
    if (!genRunning)
        DSP_Measure(fstart, 1, 1, 1); // settle only after the generator was off

    scanning = 1;
    for (int i = 0;;)
    {
        uint32_t freq = fstart + (uint32_t)i * deltaF;
        if (freq == 0)
            freq = 1;
        DSP_Measure(freq, 1, 1, GEN_Scans(freq, nscans)); // "Sweep N scans" on the 7th harmonic
        const float complex z = SanitizeZ(DSP_MeasuredZ());
        if (m > 0)
        { // columns between two measured points: straight line until the end
            const int a = meas[m - 1];
            for (int k = a + 1; k < i; k++)
                values[k] = values[a] + (z - values[a]) * ((float)(k - a) / (float)(i - a));
        }
        values[i] = z;
        meas[m++] = i;
        if (step > 1 && m >= 3)
        { // the segment just closed gets its final shape now, not at the end
          // of the sweep (otherwise the whole curve changes at once)
            if (m == 3)
                InterpSeg(meas[0], meas[1], meas[0], meas[1], meas[2]);
            if (!cubic)
                InterpSeg(meas[m - 2], meas[m - 1], meas[m - 3], meas[m - 2], meas[m - 1]);
            else
            { // a segment needs a point on each side: final one step later; the last one: parabola
                if (m >= 4)
                    InterpSeg4(meas[m - 4], meas[m - 3], meas[m - 2], meas[m - 1]);
                if (i >= WWIDTH)
                    InterpSeg(meas[m - 2], meas[m - 1], meas[m - 3], meas[m - 2], meas[m - 1]);
            }
        }
        genRunning = 1;
        if (first)
        {
            isMeasured = 1;
            drawEnd = i;
        }

        if (i >= WWIDTH)
            break;

        const uint32_t now = HAL_GetTick();
        if ((now - lastDraw) >= SCAN_DRAW_MS)
        {
            cometHead = i;
            RedrawWindow();
            lastDraw = HAL_GetTick();
        }
        if ((now - lastPoll) >= 20) // time based, independent of NSCANS
        {
            lastPoll = now;
            BeepService();
            if (!TOUCH_Poll(&pt))
                held = 0;
            else if (held)
                ; // the finger of a view tap: once per tap
            else if (ViewTap())
            {
                held = 1;
                lastDraw = 0; // shown with the next column
            }
            else // other taps: the loop never starts a scan with a finger still down (touchLatched)
            { // interrupted: back to the previous complete scan
                tapPending = 1; // a short tap is over before the next loop poll: keep it (pt)
                if (first)
                    isMeasured = 0;
                else
                    memcpy(values, scanBuf, sizeof values);
                drawEnd = WWIDTH;
                scanning = 0;
                cometHead = -1;
                redrawRequired = 1;
                return 0;
            }
        }
        i += step;
        if (i > WWIDTH)
            i = WWIDTH;
    }
    drawEnd = WWIDTH;
    scanning = 0; // the next frame places the automatic cursor
    cometHead = -1;
    viewHeld = held;

    isMeasured = 1;
    return 1;
}

// Quartz: full scan (every column) of the range set by f1 / span; selector == 1: only compute Cp (C0).
// poll(i) is called at every point (progress, EXIT); nonzero stops the scan. Returns 0 when stopped.
static int ScanRX(int selector, int (*poll)(int i))
{
    float complex rx, rx0;
    float newX = 0.f, oldX = 0.f, MaxX = 0.f, absX;
    uint32_t sel = 0, imax = 0;
    uint32_t freq1;

    const uint32_t fstart = FStart(); // f1 / span set by the caller (was overwritten with the sweep's PAN_F1)
    const uint32_t deltaF = DeltaF();
    const uint32_t k = CFG_GetParam(CFG_PARAM_PAN_NSCANS);

    freq1 = (fstart > 150000u) ? (fstart - 150000u) : 0u;
    if (freq1 < 100000u)
        freq1 = 100000u;
    DSP_Measure(freq1, 1, 1, 3); // Fake initial run to let the circuit stabilize

    DSP_Measure(freq1, 1, 1, 3);
    rx0 = DSP_MeasuredZ();

    float r = fabsf(crealf(rx0)); // calculate Cp (quartz)
    float im = cimagf(rx0);
    float xp = 1.0f;

    if (im * im > 0.0025f)
        xp = im + r * (r / im);

    Cp = -1.0f / (6.2832f * (float)freq1 * xp);

    if (selector == 1)
        return 1;

    for (uint32_t i = 0; i <= WWIDTH; i++)
    {
        freq1 = fstart + i * deltaF;
        if (freq1 == 0) // To overcome special case in DSP_Measure, where 0 is valid value
            freq1 = 1;
        DSP_Measure(freq1, 1, 1, k);
        rx = DSP_MeasuredZ();

        if (!isfinite(crealf(rx)))
        {
            if (i > 0)
                rx = crealf(values[i - 1]) + cimagf(rx) * I;
            else
                rx = 0.0f + cimagf(rx) * I;
        }
        if (!isfinite(cimagf(rx)))
        {
            if (i > 0)
                rx = crealf(rx) + cimagf(values[i - 1]) * I;
            else
                rx = crealf(rx) + 99999.0f * I;
            if (sel == 1)
            {
                Fp = freq1; // first pole above Fs
                sel = 3;
            }
        }
        else
        {
            newX = cimagf(rx);
            absX = fabsf(newX);
            if ((sel == 0) && (newX >= 0) && (oldX < 0)) // serial frequency of a quartz
            {
                Fs = freq1 - (uint32_t)((float)deltaF * newX / (newX - oldX)); // X = 0 between the points
                Rs = crealf(rx);
                sel = 1;
            }
            else if ((sel == 1) || (sel == 2))
            {
                if (absX > MaxX)
                {
                    MaxX = absX;
                    imax = i;
                    sel = 2; // increasing X
                }
                else if (sel == 2)
                {
                    if ((newX < MaxX) && (i == imax + 1)) // first decrease of X
                    {
                        Fp = freq1;
                        sel = 3;
                    }
                }
            }
        }
        values[i] = rx;
        oldX = newX;
        if (poll && poll((int)i))
        {
            GEN_SetMeasurementFreq(0);
            return 0;
        }
    }
    GEN_SetMeasurementFreq(0);
    isMeasured = 1;
    drawEnd = WWIDTH;
    return 1;
}

//==============================================================================
//                                   Graphs
//==============================================================================
static void DrawVSWR(void)
{
    if (!isMeasured)
        return;

    UpdateSmooth();

    if (s_cmp)
    {
        int16_t y[WWIDTH + 1];
        for (int i = 0; i <= WWIDTH; i++)
            y[i] = isnan(crealf(s_cmpZ[i])) ? INT16_MIN : (int16_t)WY(swrCurveOffset(DSP_CalcVSWR(s_cmpZ[i])));
        CmpLine(y, CMP_COLOR);
    }

    float minSwr = INFINITY;
    int minIdx = 0, lastOff = 0;
    for (int i = 0; i <= drawEnd; i++)
    {
        const int off = swrCurveOffset(DSP_CalcVSWR(smoothVals[i]));
        const float swr = DSP_CalcVSWR(values[i]); // minimum from the measured, not the smoothed data
        if (swr < minSwr)
        {
            minSwr = swr;
            minIdx = i;
        }
        if (i > 0)
            DrawSeg(X0 + i - 1, WY(lastOff), X0 + i, WY(off), CurvColor);
        lastOff = off;
        curveY[i] = (int16_t)WY(off);
    }
    curveOk = 1;
    ApplyAutoCursor(minIdx);

    if (grType == GRAPH_VSWR_Z)
    {
        float zmag[WWIDTH + 1];
        float maxZ = 0.f, minZ = 999999.f;

        for (int i = 0; i <= drawEnd; i++)
        {
            float re = crealf(values[i]), im = cimagf(values[i]);
            zmag[i] = sqrtf(re * re + im * im);
            if (zmag[i] < minZ)
                minZ = zmag[i];
            if (zmag[i] > maxZ)
                maxZ = zmag[i];
        }
        if (minZ < 2)
            minZ = 2;
        if (maxZ / minZ < 2)
        {
            maxZ = 1.5f * minZ;
            minZ = 0.5f * minZ;
        }
        const float factorA = 200.f / (maxZ - minZ);
        const float factorB = -200.f * minZ / (maxZ - minZ);
        int lastY = 0;
        for (int i = 0; i <= drawEnd; i++)
        {
            const int yofs = ClampInt(factorA * zmag[i] + factorB, 0, WHEIGHT);
            if (i > 0)
                DrawSeg(X0 + i - 1, WY(lastY), X0 + i, WY(yofs), LCD_RED);
            lastY = yofs;
        }
        DrawX_Scale(maxZ, minZ);
    }
    else if (grType == GRAPH_VSWR_RX)
    {
        DrawRX(0, 1);
    }
}

static void DrawS11(void)
{
    static float s11v[WWIDTH + 1];
    char buf[48];

    if (!isMeasured)
        return;

    for (int i = 0; i <= drawEnd; i++)
        s11v[i] = S11Calc(DSP_CalcVSWR(values[i]));

    // Find min value among scanned S11 to set up scale. A held scale (continuous scan) only
    // grows: it may come from other data (e.g. TYPE changed while scanning) and cut the curve.
    float minS11 = 0.f;
    for (int i = 0; i <= drawEnd; i++)
    {
        if (s11v[i] < minS11)
            minS11 = s11v[i];
    }
    for (int i = 0; s_cmp && i <= WWIDTH; i++)
        if (!isnan(crealf(s_cmpZ[i])))
            minS11 = fminf(minS11, S11Calc(DSP_CalcVSWR(s_cmpZ[i])));
    if (minS11 < -60.f)
        minS11 = -60.f;
    if (minS11 > -1.f)
        minS11 = -1.f;
    if (holdScale == 0 || minS11 < MIN_S11)
        MIN_S11 = minS11;
    else
        minS11 = MIN_S11;

    const int nticks = 14; // Max number of intermediate ticks of labels
    const float range = nicenum(-minS11, 0);
    const float d = nicenum(range / (nticks - 1), 1);
    const float graphmin = floorf(minS11 / d) * d;
    const float grange = -graphmin; // graphmax = 0
    int nfrac = (int)fmaxf(-floorf(log10f(d)), 0.f);
    if (nfrac > 4)
        nfrac = 4;

    // Horizontal lines and labels
    for (int n = 0; n < 60; n++)
    {
        const float labelValue = graphmin + (float)n * d;
        if (labelValue >= 0.5f * d)
            break;
        const int yofs = ClampInt(((labelValue - graphmin) * WHEIGHT) / grange, -1000, 1000) + 1;
        snprintf(buf, sizeof buf, "%.*f", nfrac, (double)labelValue);
        YLabel(buf, WY(yofs), AXIS_LABEL);
        LCD_HLine(LCD_MakePoint(X0 + 1, WY(yofs)), WWIDTH - 1, GRID_MAJOR);
    }

    if (s_cmp)
    {
        int16_t y[WWIDTH + 1];
        for (int i = 0; i <= WWIDTH; i++)
            y[i] = isnan(crealf(s_cmpZ[i])) ? INT16_MIN : (int16_t)(Y0 + (int)((WHEIGHT / graphmin) * ClampF(S11Calc(DSP_CalcVSWR(s_cmpZ[i])), graphmin, 0.f)));
        CmpLine(y, CMP_COLOR);
    }

    int lasty = 0, maxY = 0, maxJ = 0;
    for (int j = 0; j <= drawEnd; j++)
    {
        const float s = ClampF(s11v[j], graphmin, 0.f);
        const int offset = (int)roundf((WHEIGHT / (-graphmin)) * s); // <= 0
        int y = Y0 - offset;
        if (y > WHEIGHT + Y0)
            y = WHEIGHT + Y0;
        if (maxY < y)
        {
            maxY = y;
            maxJ = j;
        }
        if (j > 0)
            DrawSeg(X0 + j - 1, lasty, X0 + j, y, CurvColor);
        lasty = y;
        curveY[j] = (int16_t)y;
    }
    curveOk = 1;
    ApplyAutoCursor(maxJ);
}

void DrawX_Scale(float MaxZ, float MinZ)
{
    char buf[24];
    const int nticks = 7; // Max number of intermediate ticks of labels
    const float range = nicenum(MaxZ - MinZ, 0);
    const float d = nicenum(range / (nticks - 1), 1);
    const float graphmin = floorf(MinZ / d) * d;
    const float graphmax = MaxZ * 0.95f;
    int nfrac = (int)fmaxf(-floorf(log10f(d)), 0.f);
    if (nfrac > 3)
        nfrac = 3;

    const float factorA = 200.f / (MaxZ - MinZ);
    const float factorB = -200.f * MinZ / (MaxZ - MinZ);

    for (int n = 0; n < 40; n++)
    {
        const float labelValue = graphmin + (float)n * d;
        if (labelValue >= graphmax + 0.5f * d)
            break;
        if (graphmax >= 10000)
            snprintf(buf, sizeof buf, "%.0f k", (double)(labelValue / 1000));
        else
            snprintf(buf, sizeof buf, "%.*f", nfrac, (double)labelValue);
        const int yofs = ClampInt(factorA * labelValue + factorB, -1000, 1000);
        if (yofs >= 12 && yofs < WHEIGHT - 12) // not over the F labels
            RLabel(buf, WY(yofs), LCD_RED);
    }
}

// SelQu=1: quartz measurement (X scale left, R scale right, both outside the graph)   SelEqu=1: equal R and X scales
static void DrawRX(int SelQu, int SelEqu)
{
    char buf[24];
    const int rxx0 = X0; // as the grid of DrawGrid (the quartz graph used 21: curves 30 px left of the grid)
    const float limitX = SelQu ? 99999.f : LIMIT_R;
    const LCDColor rColor = SelEqu ? TextColor : CurvColor;

    if (!isMeasured)
        return;

    UpdateSmooth();

    // Find min and max values among scanned R and X to set up scale
    float minR = 1000000.f, minI = 1000000.f;
    float maxR = -1000000.f, maxI = -1000000.f;
    for (int i = 0; i <= drawEnd; i++)
    {
        const float re = crealf(values[i]), im = cimagf(values[i]);
        if (re < minR)
            minR = re;
        if (im < minI)
            minI = im;
        if (re > maxR)
            maxR = re;
        if (im > maxI)
            maxI = im;
    }
    const int cmp = s_cmp && !SelQu && !SelEqu; // with the SWR only the SWR of the memory is drawn
    for (int i = 0; cmp && i <= WWIDTH; i++)
    {
        if (isnan(crealf(s_cmpZ[i])))
            continue;
        minR = fminf(minR, crealf(s_cmpZ[i]));
        maxR = fmaxf(maxR, crealf(s_cmpZ[i]));
        minI = fminf(minI, cimagf(s_cmpZ[i]));
        maxI = fmaxf(maxI, cimagf(s_cmpZ[i]));
    }
    minR = fmaxf(minR, -LIMIT_R);
    maxR = fminf(maxR, LIMIT_R);
    minI = fmaxf(minI, -limitX);
    maxI = fminf(maxI, limitX);

    if (SelEqu == 1)
    {
        maxR = maxI = fmaxf(maxR, maxI);
        minR = minI = fminf(minR, minI);
    }
    if (maxR - minR < 40)
    {
        maxR += 20;
        minR -= 10;
    }
    if (maxI - minI < 40)
    {
        maxI += 20;
        minI -= 10;
    }

    Axis ar, ax;
    AxisInit(&ar, minR, maxR, 8, 4);
    AxisInit(&ax, minI, maxI, 8, 4);

    // R grid and labels
    for (int n = 0, nn = AxisSteps(&ar); n <= nn; n++)
    {
        const float v = ar.gmin + (float)n * ar.d;
        const int yofs = AxisYRaw(&ar, v);
        if (SelEqu == 0) // print only if we don't have equal scales
        {
            if (SelQu && fabsf(v) >= 1000.f) // 28 px right of the graph
                snprintf(buf, sizeof buf, fabsf(v) >= 10000.f ? "%.0fk" : "%.1fk", (double)(v / 1000));
            else
                snprintf(buf, sizeof buf, "%.*f", ar.nfrac, (double)v);
            if (SelQu)
                FONT_Write(FONT_FRAN, rColor, BackGrColor, X0 + WWIDTH + 3, WY(yofs) - 7, buf); // right of the graph
            else
                YLabel(buf, WY(yofs), rColor);
        }
        if (roundf(v) == 0)
            LCD_HLine(LCD_MakePoint(rxx0, WY(AxisYRaw(&ar, 0.f))), WWIDTH, axisColor);
        else
            LCD_HLine(LCD_MakePoint(rxx0, WY(yofs)), WWIDTH, axisColor);
    }

    if (cmp)
    {
        int16_t yr[WWIDTH + 1], yx[WWIDTH + 1];
        for (int i = 0; i <= WWIDTH; i++)
        {
            const int none = isnan(crealf(s_cmpZ[i]));
            yr[i] = none ? INT16_MIN : (int16_t)WY(AxisY(&ar, ClampF(crealf(s_cmpZ[i]), -LIMIT_R, LIMIT_R)));
            yx[i] = none ? INT16_MIN : (int16_t)WY(AxisY(&ax, ClampF(cimagf(s_cmpZ[i]), -limitX, limitX)));
        }
        CmpLine(yr, CMP_COLOR);
        CmpLine(yx, CMP_COLOR_X);
    }

    // R graph (raw and smoothed)
    {
        int lastRaw = 0, lastSm = 0;
        for (int i = 0; i <= drawEnd; i++)
        {
            const int yRaw = AxisY(&ar, ClampF(crealf(values[i]), -LIMIT_R, LIMIT_R));
            const int ySm = AxisY(&ar, ClampF(crealf(smoothVals[i]), -LIMIT_R, LIMIT_R));
            const int x = rxx0 + i;
            if (i > 0)
            {
                DrawSeg(x - 1, WY(lastRaw), x, WY(yRaw), rColor);
                DrawSeg(x - 1, WY(lastSm), x, WY(ySm), rColor);
                LCD_Line(LCD_MakePoint(x, WY(lastSm)), LCD_MakePoint(x + 1, WY(ySm)), rColor);
            }
            lastRaw = yRaw;
            lastSm = ySm;
            if (!SelEqu) // SWR + R/X: the diamond stays on the SWR curve
                curveY[i] = (int16_t)WY(ySm);
        }
        if (!SelEqu)
            curveOk = 1;
    }

    // right scale (X)
    for (int n = 0, nn = AxisSteps(&ax); n <= nn; n++)
    {
        const float v = ax.gmin + (float)n * ax.d;
        if (ax.gmax >= 10000)
            snprintf(buf, sizeof buf, "%.0f k", (double)(v / 1000));
        else
            snprintf(buf, sizeof buf, "%.*f", ax.nfrac, (double)v);
        const int yofs = AxisYRaw(&ax, v);
        if (SelQu)
            FONT_Write_RightAlign(FONT_FRAN, LCD_RED, BackGrColor, 0, WY(yofs) - 7, X0 - 3, buf); // left of the graph
        else if (yofs >= 12 && yofs < WHEIGHT - 12)
            RLabel(buf, WY(yofs), LCD_RED); // left of the right column
    }

    // X graph (raw and smoothed)
    {
        int lastRaw = 0, lastSm = 0;
        for (int i = 0; i <= drawEnd; i++)
        {
            const int yRaw = AxisY(&ax, ClampF(cimagf(values[i]), -limitX, limitX));
            const int ySm = AxisY(&ax, ClampF(cimagf(smoothVals[i]), -limitX, limitX));
            const int x = rxx0 + i;
            if (i > 0)
            {
                DrawSeg(x - 1, WY(lastRaw), x, WY(yRaw), LCD_RED);
                DrawSeg(x - 1, WY(lastSm), x, WY(ySm), LCD_RED);
                LCD_Line(LCD_MakePoint(x, WY(lastSm)), LCD_MakePoint(x + 1, WY(ySm)), LCD_RED);
            }
            lastRaw = yRaw;
            lastSm = ySm;
        }
    }
}

static void DrawSmith(void)
{
    SMITH_DrawGrid(cx0, cy0, smithradius, axisColor, BackGrColor, SMITH_R50 | SMITH_R25 | SMITH_R10 | SMITH_R100 | SMITH_R200 | SMITH_R500 | SMITH_J50 | SMITH_J100 | SMITH_J200 | SMITH_J25 | SMITH_J10 | SMITH_J500 | SMITH_SWR2 | SMITH_Y50);

    const float r0f = (float)CFG_GetParam(CFG_PARAM_R0);

    SMITH_DrawLabels(TextColor, BackGrColor, SMITH_R10 | SMITH_R25 | SMITH_R50 | SMITH_R100 | SMITH_R200 | SMITH_R500 | SMITH_J10 | SMITH_J25 | SMITH_J50 | SMITH_J100 | SMITH_J200 | SMITH_J500);

    for (int i = 0, k = 0; s_cmp && i <= WWIDTH; i++)
        if (!isnan(crealf(s_cmpZ[i])))
            SMITH_DrawG(k++, OSL_GFromZ(s_cmpZ[i], r0f), CMP_COLOR);

    // Draw measured data
    if (isMeasured)
    {
        for (int i = 0; i <= drawEnd; i++)
        {
            float complex g = OSL_GFromZ(values[i], r0f);
            SMITH_DrawG(i, g, CometCol(i, CurvColor));
        }
        // Mark the end of sweep range with red cross
        SMITH_DrawGEndMark(LCD_RED);
    }
}

// Renders one complete frame on the hidden layer and shows it after vsync.
// The whole layer is cleared first, so the result never depends on what the
// layer contained before (stale texts of other graph types etc.).
static void RedrawWindow(void)
{
    isSaved = 0;
    axisColor = (ColourSelection == 1) ? WGRIDCOLOR_DAY : WGRIDCOLOR;
    curveOk = 0;
    if (s_cmp)
        CmpFill(s_cmp); // the range may have changed since the last frame

    LCD_BeginFrame(); // drawn in the hidden buffer, never shown half finished
    LCD_FillAll(BackGrColor);

    if ((grType == GRAPH_VSWR) || (grType == GRAPH_VSWR_Z) || (grType == GRAPH_VSWR_RX))
    {
        DrawGrid(GRAPH_VSWR);
        DrawVSWR();
    }
    else if (grType == GRAPH_RX)
    {
        DrawGrid(GRAPH_RX);
        DrawRX(0, 0);
    }
    else if (grType == GRAPH_S11)
    {
        DrawGrid(GRAPH_S11);
        DrawS11();
    }
    else
        DrawSmith();

    ShowCursor();
    DrawTopBar();
    DrawFootText();

    LCD_EndFrame(); // presented at the next vertical blank
}

//==============================================================================
//                         Snapshot / memories (SD card)
//==============================================================================
static void save_snapshot_files(void)
{
    static const TCHAR *sndir = "/aa/snapshot";
    char path[64];
    char wbuf[256];
    char *fname = 0;
    FRESULT fr = FR_OK;

    if (!isMeasured || isSaved)
        return;

    // The picture gets the date in place of the footer buttons
    LCD_FillRect(LCD_MakePoint(0, FB_Y - 1), LCD_MakePoint(479, 271), BackGrColor);
    Date_Time_Stamp();

    fname = SCREENSHOT_SelectFileName();

    if (strlen(fname) == 0)
        return;

    SCREENSHOT_DeleteOldest();
    int shot;
    if (CFG_GetParam(CFG_PARAM_SCREENSHOT_FORMAT))
        shot = SCREENSHOT_SavePNG(fname);
    else
        shot = SCREENSHOT_Save(fname);
    if (shot != 0)
        return; // warning already shown, the SD card is not usable

    // Now write measured data to S1P file
    snprintf(path, sizeof path, "%s/%s.s1p", sndir, fname);
    FIL fo = {0};
    UINT bw;
    fr = f_open(&fo, path, FA_CREATE_ALWAYS | FA_WRITE);
    if (FR_OK != fr)
    {
        WARNINGF("Data not saved", "Cannot create %s\n(error %d). Check the SD card.", path, (int)fr);
        return;
    }

    const uint32_t s1pType = CFG_GetParam(CFG_PARAM_S1P_TYPE);
    if (CFG_S1P_TYPE_S_RI == s1pType)
    {
        snprintf(wbuf, sizeof wbuf, "! Touchstone file by EU1KY antenna analyzer\r\n"
                                    "# MHz S RI R 50\r\n"
                                    "! Format: Frequency S-real S-imaginary (normalized to 50 Ohm)\r\n");
    }
    else if (CFG_S1P_TYPE_S_MA == s1pType)
    {
        snprintf(wbuf, sizeof wbuf, "! Touchstone file by EU1KY antenna analyzer\r\n"
                                    "# MHz S MA R 50\r\n"
                                    "! Format: Frequency S-magnitude S-angle (normalized to 50 Ohm, angle in degrees)\r\n");
    }
    else // CFG_S1P_TYPE_Z_RI
    {
        snprintf(wbuf, sizeof wbuf, "! Touchstone file by EU1KY antenna analyzer\r\n"
                                    "# MHz Z RI R 50\r\n"
                                    "! Format: Frequency Z-real Z-imaginary\r\n");
    }
    fr = f_write(&fo, wbuf, strlen(wbuf), &bw);
    if (FR_OK != fr)
        goto CRASH_WR;

    const uint32_t fstart = FStart();
    const uint32_t deltaF = DeltaF();

    for (uint32_t i = 0; i <= WWIDTH; i++)
    {
        float complex g = OSL_GFromZ(values[i], 50.f);
        double fmhz = ((double)fstart + (double)i * deltaF) / 1e6;
        if (CFG_S1P_TYPE_S_RI == s1pType)
        {
            snprintf(wbuf, sizeof wbuf, "%.6f %.6f %.6f\r\n", fmhz, crealf(g), cimagf(g));
        }
        else if (CFG_S1P_TYPE_S_MA == s1pType)
        {
            g = OSL_GtoMA(g); // Convert G to magnitude and angle in degrees
            snprintf(wbuf, sizeof wbuf, "%.6f %.6f %.6f\r\n", fmhz, crealf(g), cimagf(g));
        }
        else // CFG_S1P_TYPE_Z_RI
        {
            snprintf(wbuf, sizeof wbuf, "%.6f %.6f %.6f\r\n", fmhz, crealf(values[i]) / 50.f, cimagf(values[i]) / 50.f);
        }
        fr = f_write(&fo, wbuf, strlen(wbuf), &bw);
        if (FR_OK != fr)
            goto CRASH_WR;
    }
    fr = f_close(&fo);
    if (FR_OK != fr)
        goto CRASH_WR;

    isSaved = 1;
    return;
CRASH_WR:
    f_close(&fo);
    WARNINGF("Data not saved", "Writing %s failed\n(error %d). Check the SD card.", path, (int)fr);
}

// Save measured data to SD card by KD8CEC
static void StoreRXP(uint8_t memoryIndex, float complex *loadMemSpace)
{
    FRESULT res;
    FIL fp;
    TCHAR path[64];
    uint32_t tmpHeader[RX_FILE_HEADER_LEN] = {0};

    snprintf(path, sizeof path, "%s/rx%03d.yhw", g_aa_dir, memoryIndex);
    f_mkdir(g_aa_dir);
    res = f_open(&fp, path, FA_WRITE | FA_CREATE_ALWAYS);
    if (FR_OK != res)
    {
        WARNINGF("Memory not saved", "Cannot create %s (error %d).\n"
                                     "The memory is kept until power off.\nCheck the SD card.", path, (int)res);
        return;
    }
    UINT bw;

    // Write Header
    tmpHeader[0] = RXP_MAGIC;
    tmpHeader[1] = 0; // reserved (was the pixel width of a version text before the title)
    tmpHeader[2] = f1;
    tmpHeader[3] = BSVALUES[span]; // kHz

    // just use before reboot
    RXPHeader[memoryIndex][0] = tmpHeader[1];
    RXPHeader[memoryIndex][1] = tmpHeader[2];
    RXPHeader[memoryIndex][2] = tmpHeader[3];

    uint32_t loadLength = sizeof(uint32_t) * (RX_FILE_HEADER_LEN);
    res = f_write(&fp, tmpHeader, loadLength, &bw);

    if (FR_OK == res && bw == loadLength)
    {
        loadLength = sizeof(float complex) * (WWIDTH + 1);
        res = f_write(&fp, loadMemSpace, loadLength, &bw);
    }
    if (FR_OK == res && bw != loadLength)
        res = FR_DENIED; // disk full
    FRESULT rc = f_close(&fp);
    if (FR_OK == res)
        res = rc;
    if (FR_OK != res)
        WARNINGF("Memory not saved", "Writing %s failed (error %d).\n"
                                     "The memory is kept until power off.\nCheck the SD card.", path, (int)res);
}

// Load Stored File; returns 0 on success
uint8_t LoadRXP(uint8_t memoryIndex, float complex *loadMemSpace)
{
    FRESULT res;
    FIL fp;
    TCHAR path[64];
    uint32_t tmpHeader[RX_FILE_HEADER_LEN] = {0};

    snprintf(path, sizeof path, "%s/rx%03d.yhw", g_aa_dir, memoryIndex);
    res = f_open(&fp, path, FA_READ | FA_OPEN_EXISTING);
    if (FR_OK != res)
        return 1;

    // Read Header
    UINT br = 0;
    uint32_t loadLength = sizeof(uint32_t) * (RX_FILE_HEADER_LEN);
    res = f_read(&fp, tmpHeader, loadLength, &br);
    if (FR_OK != res || (loadLength != br))
    {
        f_close(&fp);
        return 2;
    }

    // Read Data
    loadLength = sizeof(float complex) * (WWIDTH + 1);
    res = f_read(&fp, loadMemSpace, loadLength, &br);
    f_close(&fp);
    if (FR_OK != res || (loadLength != br))
        return 2;

    // memoryIndex = 1 ~ 3 (0 would be "current")
    RXPHeader[memoryIndex][0] = tmpHeader[1];
    RXPHeader[memoryIndex][1] = tmpHeader[2];
    // older files (magic 57) hold a span index of another table: not used
    RXPHeader[memoryIndex][2] = (tmpHeader[0] == RXP_MAGIC) ? tmpHeader[3] : 0;

    return 0;
}

// Stored and Load using SD-Card by KD8CEC
// ianlee
static const int memBoxY[3] = {30, 56, 82};

static void MemSlot(int n) // n = 0..2
{
    if (memMode == MEMMODE_LOAD && isMLoaded[n])
    {
        // Show the stored curve with its own range; Auto would overwrite it at once
        autofast = 0;
        scanRequest = 0;
        memcpy(values, savedValues[n], sizeof values);
        const uint32_t mf = RXPHeader[n + 1][1], ms = RXPHeader[n + 1][2];
        if (mf >= BAND_FMIN && mf <= CFG_GetParam(CFG_PARAM_BAND_FMAX))
        { // a valid header only (a damaged one would break the following scans)
            f1 = mf;
            span = SpanFromKhz(ms, span); // kHz; unknown: the span stays
        }
        isMeasured = 1;
        drawEnd = WWIDTH;
        redrawRequired = 1;
    }
    else if (memMode == MEMMODE_STORE && isMeasured)
    {
        memcpy(savedValues[n], values, sizeof values);
        // the range belongs to the memory even if the SD card cannot be written
        RXPHeader[n + 1][0] = 0; // reserved
        RXPHeader[n + 1][1] = f1;
        RXPHeader[n + 1][2] = BSVALUES[span];
        UI_Frame(RC_X, memBoxY[n], RC_W, RC_H, UI_WARN);
        LCD_Present();
        StoreRXP(n + 1, savedValues[n]);
        isMLoaded[n] = 1;
        memMode = MEMMODE_LOAD; // stored: back to Load
        redrawRequired = 1;
    }

    while (TOUCH_IsPressed())
    {
    }
    DrawLoadStoreStatus();
}

void Mem1(void)
{
    MemSlot(0);
}

void Mem2(void)
{
    MemSlot(1);
}

void Mem3(void)
{
    MemSlot(2);
}

void DrawLoadStoreStatus(void)
{
    const int store = (memMode != MEMMODE_LOAD);

    LCD_BeginFrame();
    // remove old frame corners (they lie outside the rounded buttons)
    LCD_FillRect(LCD_MakePoint(FB_X(2), FB_Y), LCD_MakePoint(FB_X(2) + FB_W, FB_Y + FB_H), BackGrColor);
    for (int n = 0; n < 3; n++)
        LCD_FillRect(LCD_MakePoint(RC_X, memBoxY[n]), LCD_MakePoint(RC_X + RC_W - 1, memBoxY[n] + RC_H - 1), BackGrColor);
    if (Switch == 0)
    { // menu 1: scale, LOG or LOG with a small superscript 2
        tb_PANVSWR[2].icon = UI_IcoGraph;
        if (loglog == 1)
        {
            UI_SetLabel(&tb_PANVSWR[2], "LOG "); // the space makes room for the small 2
            const int x = UI_IconLabelX(&tb_PANVSWR[2], FONT_FRAN) + FONT_GetStrPixelWidth(FONT_FRAN, "LOG") + 1;
            UI_Text(FONT_SDIGITS, x, FB_Y + 9, "2", UI_TXT);
        }
        else
            UI_SetLabel(&tb_PANVSWR[2], "LOG");
    }
    else
    {
        tb_PANVSWR[2].icon = UI_IcoCard;
        UI_SetLabel(&tb_PANVSWR[2], store ? "STORE" : "LOAD");
        if (store)
            UI_Frame(FB_X(2), FB_Y, FB_W + 1, FB_H + 1, UI_WARN);
    }

    UI_SetLabel(&tb_PANVSWR[8], "M1");
    UI_SetLabel(&tb_PANVSWR[9], "M2");
    UI_SetLabel(&tb_PANVSWR[10], "M3");

    // Used memories are framed: green can be loaded, red would be overwritten
    for (int n = 0; n < 3; n++)
    {
        if (isMLoaded[n])
            UI_Frame(RC_X, memBoxY[n], RC_W, RC_H, store ? UI_WARN : UI_GOOD);
    }
    LCD_EndFrame();
}

//==============================================================================
//                             Buttons / callbacks
//==============================================================================
// Span of about f/3 that keeps the sweep inside the band limits
static BANDSPAN DefaultSpan(uint32_t fHz)
{
    BANDSPAN s = SpanNear(fHz / 3000);
    while (s > BS2 && !SpanFits(fHz, s))
        s--;
    return s;
}

// Sweep settings (own to this window): PAN_F1 in Hz, PAN_SPAN in kHz (a BSVALUES
// entry; anything else, e.g. an index from an older version, means "not set")
static void LoadBkups(void)
{
    uint32_t fbkup = CFG_GetParam(CFG_PARAM_PAN_F1);
    if (fbkup != 0 && fbkup >= BAND_FMIN && fbkup <= CFG_GetParam(CFG_PARAM_BAND_FMAX) && (fbkup % 100) == 0)
        f1 = fbkup;
    else
        f1 = 14000000;

    span = SpanFromKhz(CFG_GetParam(CFG_PARAM_PAN_SPAN), DefaultSpan(f1));
    autoScanFactor = CFG_GetParam(CFG_PARAM_PAN_AUTOSPEED);
}

static void SaveBkups(void)
{
    if (CFG_GetParam(CFG_PARAM_PAN_F1) != f1 || CFG_GetParam(CFG_PARAM_PAN_SPAN) != BSVALUES[span])
    {
        CFG_SetParam(CFG_PARAM_PAN_F1, f1);
        CFG_SetParam(CFG_PARAM_PAN_SPAN, BSVALUES[span]);
        CFG_Flush();
    }
}

void ShowFr(int digits) // digits: 0 ...3
{
    static const char *const fmt[4] = {"F: %4.0f MHz ", "F: %4.1f MHz ", "F: %4.2f MHz ", "F: %4.3f MHz "};
    char str[24];

    if (digits < 0)
        digits = 0;
    if (digits > 3)
        digits = 3;
    freqMHzf = (float)(CFG_GetParam(CFG_PARAM_MEAS_F) / 1000000.);
    snprintf(str, sizeof str, fmt[digits], freqMHzf);

    LCD_FillRect(LCD_MakePoint(0, 70), LCD_MakePoint(200, 125), BackGrColor);
    FONT_Write(FONT_FRANBIG, TextColor, BackGrColor, 8, 70, str); // WK
}

void ZoomMinus(void)
{
    if (span > 0)
    {
        span--;
        scanRequest = 1; // several quick taps are merged into one scan
    }
}

void ZoomPlus(void)
{
    if (span < BS1000M)
    {
        span++;
        scanRequest = 1;
    }
}

void Switch_Menu(void) // Button 1
{
    Switch = !Switch;
    UI_SetLabel(&tb_PANVSWR[1], "MENU");
    redrawRequired = 1;
}

void Store(void) // Button 2: LOG scale (menu 1) or LOAD / STORE (menu 2)
{
    if (Switch == 0)
    {
        loglog = !loglog;
        CFG_SetParam(CFG_PARAM_LOGLOG, loglog);
        CFG_Flush();
        DrawLoadStoreStatus();
        redrawRequired = 1;
        return;
    }
    autofast = 0;

    {
        if (memMode == MEMMODE_LOAD)
        {
            // Change to Store Mode
            if (isMeasured == 1)
                memMode = MEMMODE_STORE;
        }
        else
        {
            // Change to Load Mode
            memMode = MEMMODE_LOAD;
        }
    }
    DrawLoadStoreStatus();
    redrawRequired = 1;
}

void DiagType(void) // Button 3 (central), or a tap on the graph
{
    // toggle Diagram Type; FAST / FINE go on (they stopped here, so a tap on the graph stopped the measurement)
    if (grType == GRAPH_VSWR)
        grType = GRAPH_VSWR_Z;
    else if (grType == GRAPH_VSWR_Z)
        grType = GRAPH_VSWR_RX;
    else if (grType == GRAPH_VSWR_RX)
        grType = GRAPH_RX;
    else if ((grType == GRAPH_RX) && (CFG_GetParam(CFG_PARAM_S11_SHOW) == 1))
        grType = GRAPH_S11;
    else if (grType == GRAPH_RX)
        grType = GRAPH_SMITH;
    else if (grType == GRAPH_S11)
        grType = GRAPH_SMITH;
    else
        grType = GRAPH_VSWR;

    redrawRequired = 1; // RedrawWindow() renders on the hidden layer
}

// COMPARE (menu 2): the next memory that has data in the present range, after the last one off
static void Compare(void)
{
    int any = 0;
    for (int n = s_cmp + 1; n <= 3; n++)
    {
        any |= isMLoaded[n - 1];
        if (CmpFill(n) > 1)
        {
            s_cmp = n;
            redrawRequired = 1;
            return;
        }
    }
    if (s_cmp == 0) // never silent: the reason is shown
        DrawFootMsg(any ? "M1-M3: other frequency range" : "No memory: use STORE first", UI_WARN);
    s_cmp = 0;
    redrawRequired = 1;
}

// Button 3: TYPE (menu 1) or COMPARE (menu 2; the type changes with a tap on the graph)
static void Btn3(void)
{
    if (Switch == 0)
        DiagType();
    else
        Compare();
}

void Save_Snap(void) // Button 4
{
    if (!isMeasured || isSaved)
    { // never silent: the reason is shown
        DrawFootMsg(isSaved ? "Already saved" : "No complete scan yet", UI_WARN);
        return;
    }
    const uint32_t mode = autofast; // FAST / FINE paused while saving (the saved data is what is shown), then resumed
    autofast = 0;
    LCD_BeginFrame(); // the date stamp is only for the file, never shown
    save_snapshot_files();
    DrawFootText(); // the buttons come back on every path (saved, error, no name)
    LCD_EndFrame();
    if (isSaved)
        DrawSavedText();
    autofast = mode;
}

static void Frequency(void);

// Button 4: FREQ (menu 1) or SNAP (menu 2)
void Btn4(void)
{
    if (Switch == 0)
        Frequency();
    else
        Save_Snap();
}

// Button 5: STOP -> FAST -> FINE -> STOP (both menus)
void Btn5(void)
{
    autofast = (autofast + 1) % 3;
    holdScale = 0;
    redrawRequired = 1;
    DrawFootText();
}

// Used by Frequency Sweep Measurement
static void Frequency(void)
{
    uint32_t FreqkHz = f1 / 1000;
    if (PanFreqWindow(&FreqkHz, &span, true))
    {
        // Span or frequency has been changed
        f1 = 1000 * FreqkHz;
        isMeasured = 0;
        SaveBkups();
    }
    redrawRequired = 1;
}

// Cursor buttons: "<" above Z-, ">" above Z+
#define CUR_L_Y 120
#define CUR_R_Y 172

void DrawFootText(void)
{
    static const UI_Button_t cur[2] = {
        {.x = RC_X, .y = CUR_L_Y, .w = RC_W, .h = RC_H, .label = "<", .flags = UI_F_CENTER | UI_F_SMALL},
        {.x = RC_X, .y = CUR_R_Y, .w = RC_W, .h = RC_H, .label = ">", .flags = UI_F_CENTER | UI_F_SMALL}};

    LCD_BeginFrame();
    // the accent / warning frames reach outside the rounded buttons: clear the
    // footer first, so that no frame corner stays when a button is switched off
    LCD_FillRect(LCD_MakePoint(0, FB_Y - 1), LCD_MakePoint(479, 271), BackGrColor);
    UI_DrawButtons(tb_PANVSWR, PV_NBTN);
    UI_DrawButtons(cur, 2);

    static const char *const run[3] = {"STOP", "FAST", "FINE"};
    static const char *const cmp[4] = {"COMPARE", "vs M1", "vs M2", "vs M3"};
    tb_PANVSWR[3].icon = Switch == 0 ? UI_IcoWave : NULL; // COMPARE needs the whole width
    UI_SetLabel(&tb_PANVSWR[3], Switch == 0 ? "TYPE" : cmp[s_cmp]);
    if (Switch != 0 && s_cmp)
        UI_Frame(FB_X(3), FB_Y, FB_W + 1, FB_H + 1, CMP_COLOR);
    tb_PANVSWR[4].icon = Switch == 0 ? UI_IcoFreq : UI_IcoSnap;
    UI_SetLabel(&tb_PANVSWR[4], Switch == 0 ? "FREQ" : "SNAP");
    UI_SetLabel(&tb_PANVSWR[5], run[autofast % 3]);
    DrawLoadStoreStatus();
    if (autofast != 0) // running: accent frame
        UI_Frame(FB_X(5), FB_Y, FB_W + 1, FB_H + 1, UI_ACC);
    LCD_EndFrame();
}

#define FOOT_BTN(i, txt, ico) \
    {.x = FB_X(i), .y = FB_Y, .w = FB_W + 1, .h = FB_H + 1, .label = (txt), .flags = UI_F_CENTER | UI_F_SMALL, .icon = (ico)}
#define RC_BTN(y0, txt) {.x = RC_X, .y = (y0), .w = RC_W, .h = RC_H, .label = (txt), .flags = UI_F_CENTER | UI_F_SMALL}
static UI_Button_t tb_PANVSWR[PV_NBTN] = {
    FOOT_BTN(0, "EXIT", UI_IcoBack),
    FOOT_BTN(1, "MENU", UI_IcoMenu),
    FOOT_BTN(2, "LOG", UI_IcoGraph),
    FOOT_BTN(3, "TYPE", UI_IcoWave),
    FOOT_BTN(4, "FREQ", UI_IcoFreq),
    FOOT_BTN(5, "STOP", UI_IcoSliders),
    RC_BTN(146, "Z-"),
    RC_BTN(198, "Z+"),
    RC_BTN(30, "M1"),
    RC_BTN(56, "M2"),
    RC_BTN(82, "M3"),
};
static void (*const pv_act[PV_NBTN])(void) = {
    SWR_Exit0, Switch_Menu, Store, Btn3, Btn4, Btn5, ZoomMinus, ZoomPlus, Mem1, Mem2, Mem3};

//==============================================================================
//                         Panoramic scan: main procedure
//==============================================================================
void PANVSWR2_Proc(void)
{
    rqExitSWR = false;
    BSP_LCD_SelectLayer(1);
    LCD_ShowActiveLayerOnly();
    cursorVisible = 0; // in the beginning not visible
    autofast = 0;      // no fast mode
    redrawRequired = 0;
    SetColours();
    const LCDColor bg0 = BackGrColor; // restored on exit (other screens use the plain colours)
    if (ColourSelection != 1)
        BackGrColor = SW_NAVY;
    loglog = CFG_GetParam(CFG_PARAM_LOGLOG);
    AutoCursor = CFG_GetParam(CFG_PARAM_CURSOR);
    ManualCursor = 0;
    cursorPos = (CFG_GetParam(CFG_PARAM_PAN_CENTER_F) == 1) ? (WWIDTH / 2) : 0;
    Switch = 0; // menu 1
    s_cmp = 0;
    holdScale = 0;
    memMode = MEMMODE_LOAD;
    f1 = CFG_GetParam(CFG_PARAM_PAN_F1);
    LCD_FillAll(BackGrColor);

    // ianlee: memory slots, one block allocated while this screen is active
    float complex *block = (float complex *)malloc(3 * sizeof(float complex) * (WWIDTH + 1));
    if (!block)
    {
        FONT_Write(FONT_FRANBIG, LCD_RED, BackGrColor, 120, 130, "Out of memory");
        Sleep(2000);
        BackGrColor = bg0;
        return;
    }
    for (int n = 0; n < 3; n++)
    {
        savedValues[n] = block + (size_t)n * (WWIDTH + 1);
        isMLoaded[n] = (LoadRXP(n + 1, savedValues[n]) == 0);
    }

    LoadBkups();
    grType = GRAPH_VSWR;



    autofast = 1; // the sweep starts at once in FAST
    isSaved = 0;
    while (TOUCH_IsPressed()) // the tap that opened this window
        Sleep(0);

    // clear both layers, then draw the first real frame
    {
        uint32_t l = BSP_LCD_GetActiveLayer();
        BSP_LCD_SelectLayer(!l);
        LCD_FillAll(BackGrColor);
        BSP_LCD_SelectLayer(l);
        LCD_FillAll(BackGrColor);
    }
    redrawRequired = 1;

    int touchLatched = 0;
    while (!rqExitSWR)
    {
        Sleep(0); // for autosleep to work
        BeepService();
        const int pend = tapPending;
        tapPending = 0;
        if (viewHeld)
        { // finger of a view tap done during the scan: not a new tap
            viewHeld = 0;
            touchLatched = 1;
        }
        if (pend)
        { // tap that aborted the last scan
            const int b = UI_FindButton(tb_PANVSWR, PV_NBTN, pt);
            if (b >= 0)
            {
                UI_Flash(&tb_PANVSWR[b]); // as UI_HitTap; this tap came through the scan instead
                if (pv_act[b])
                    pv_act[b]();
                TOUCH_WaitRelease();
                touchLatched = 1;
            }
        }
        else if (!touchLatched && UI_HitTap(tb_PANVSWR, pv_act, PV_NBTN) >= 0)
            Sleep(10);
        if (rqExitSWR)
            break; // EXIT: no further sweep (FAST/FINE would start one more)

        if (touchLatched) // one action per tap instead of Sleep(100)
        {
            if (!TOUCH_IsPressed())
                touchLatched = 0;
        }
        else if (pend || TOUCH_Poll(&pt))
        {
            Beeper = 1;
            if ((pt.y < 60) && (pt.x < RC_X - 10))
                Frequency(); // Special Functions (invisible); not next to M1 (a near miss is ignored)
            else if ((pt.y < 190) && (pt.x > 60) && (pt.x < 400))
            {
                DiagType(); // next diagram type
                OneBeep(1);
                touchLatched = 1;
            }
            else if ((pt.y > 205) && (pt.y < 235) && (pt.x >= X0) && (pt.x < RC_X)) // not Z+
            { // Set Cursor: follows the finger
                OneBeep(1);
                do
                {
                    int x = (int)pt.x - X0;
                    if (x < 0)
                        x = 0;
                    if (x > WWIDTH - 10)
                        x = WWIDTH - 10;
                    SetCursor((uint32_t)x);
                } while (TOUCH_Poll(&pt));
            }
            else if ((pt.x >= RC_X) && (((pt.y >= CUR_L_Y) && (pt.y < CUR_L_Y + RC_H)) ||
                                        ((pt.y >= CUR_R_Y) && (pt.y < CUR_R_Y + RC_H))))
            { // "<" above Z-, ">" above Z+
                autofast = 0;
                redrawRequired = 0;
                OneBeep(1);
                CursorHold((pt.y < CUR_R_Y) ? -1 : 1);
            }
        }

        if (!autofast)
            holdScale = 0;

        if (scanRequest)
        {
            const int full = (scanRequest == 2);
            scanRequest = 0;
            if (ScanRXFast(full ? 1 : ScanStep()))
                redrawRequired = 1;
        }
        else if (autofast && !touchLatched) // a finger left on the graph would abort the scan at once
        {
            if (ScanRXFast(autofast == 2 ? 1 : ScanStep())) // FINE: every column
            {
                RedrawWindow(); // hidden layer -> vsync -> visible
                holdScale = 1;
                redrawRequired = 0;
                autosleep_timer = 30000;
            }
        }

        if (!autofast && genRunning)
        {
            GEN_SetMeasurementFreq(0);
            genRunning = 0;
        }

        if (redrawRequired != 0)
        {
            RedrawWindow();
            redrawRequired = 0;
        }
    }
    if (genRunning)
    {
        GEN_SetMeasurementFreq(0);
        genRunning = 0;
    }
    s_cmp = 0; // the quartz graph uses the same drawing
    SaveBkups(); // span changed by ZOOM is kept for the next time
    Sleep(100);
    for (int n = 0; n < 3; n++)
        savedValues[n] = NULL;
    free(block);
    BackGrColor = bg0;
}

//================================================================================================
//                                       Quartz
//------------------------------------------------------------------------------------------------
// Steps: FREQ (expected frequency), CAL (fixture capacitance Cfix, no quartz), MEASURE (wide scan
// of 1 MHz for Fs / Fp and the parallel capacitance, then 10 kHz scans around Fs (Fs, Rs) and
// around Fp (maximum of R)). Cs = 2 Ctot (Fp - Fs) / Fs with Ctot = quartz C0 + Cfix, the whole
// capacitance across the motional arm. EXIT works at any time, also during the scans. GRAPH: R / X of the last scan.
enum { QB_EXIT, QB_ACT, QB_FREQ, QB_GRAPH, QB_N };
static UI_Button_t s_qb[QB_N];
static int s_quCal, s_quRes, s_quExit; // C0 measured, results valid, EXIT touched
static float s_quCfix, s_quC0, s_quCs, s_quLs, s_quQ;
static const char *s_quWhat = "";      // scan shown in the progress line

#define QU_STEP_Y (UI_TOP + 50)
#define QU_RES_Y (UI_TOP + 124)

// Every scan point: progress bar, EXIT. Nonzero: stop.
static int QuPoll(int i)
{
    static uint32_t last;
    LCDPoint p;
    if (TOUCH_Poll(&p) && UI_FindButton(s_qb, 1, p) == QB_EXIT)
        s_quExit = 1;
    if (s_quExit)
        return 1;
    if (i == 0 || i == WWIDTH || HAL_GetTick() - last >= 100)
    {
        last = HAL_GetTick();
        const int x0 = UI_M + 12, w = UI_W - 2 * UI_M - 24;
        LCD_FillRect(LCD_MakePoint(x0, QU_STEP_Y + 56), LCD_MakePoint(x0 + w, QU_STEP_Y + 59), UI_EDGE);
        LCD_FillRect(LCD_MakePoint(x0, QU_STEP_Y + 56), LCD_MakePoint(x0 + (w * i) / WWIDTH, QU_STEP_Y + 59), UI_ACC);
        LCD_Present();
    }
    return 0;
}

static void QuSetRange(uint32_t center, BANDSPAN bs)
{ // f1 as FStart() expects it (start or centre frequency, Config "Sweep center")
    span = bs;
    const uint32_t half = 500u * BSVALUES[span];
    f1 = CFG_GetParam(CFG_PARAM_PAN_CENTER_F) ? center : (center > half ? center - half : 0);
}

static void QuRow(int col, int row, const char *name, const char *val)
{
    const int x = UI_M + 12 + col * 228, y = QU_RES_Y + 6 + row * 21;
    UI_Text(FONT_FRAN, x, y, name, UI_SUB);
    UI_Text(FONT_FRAN, x + 40, y, val, s_quRes ? UI_TXT : UI_SUB);
}

static void QuDraw(void)
{
    char buf[48];
    const uint32_t f = CFG_GetParam(CFG_PARAM_MEAS_F);
    s_qb[QB_ACT].label = s_quCal ? "MEASURE" : "CAL";
    s_qb[QB_GRAPH].flags = s_quRes ? UI_F_CENTER : UI_F_OFF;
    UI_Begin("Quartz");

    UI_Box(UI_M, UI_TOP, UI_W - 2 * UI_M, 44, UI_TILE, UI_EDGE, 1);
    UI_Text(FONT_FRAN, UI_M + 12, UI_TOP + 2, "Expected frequency", UI_SUB);
    snprintf(buf, sizeof buf, "%lu.%06lu MHz", (unsigned long)(f / 1000000), (unsigned long)(f % 1000000));
    UI_Text(FONT_FRANBIG, UI_M + 12, UI_TOP + 16, buf, UI_TXT);

    UI_Box(UI_M, QU_STEP_Y, UI_W - 2 * UI_M, 68, UI_TILE, UI_EDGE, 1);
    UI_Text(FONT_FRAN, UI_M + 12, QU_STEP_Y + 6, "1. CAL without the quartz (fixture capacitance)", s_quCal ? UI_SUB : UI_ACC);
    if (s_quCal)
    {
        snprintf(buf, sizeof buf, "Cfix %.2f pF", 1e12f * s_quCfix);
        UI_Text(FONT_FRAN, UI_W - UI_M - 110, QU_STEP_Y + 6, buf, UI_GOOD);
    }
    UI_Text(FONT_FRAN, UI_M + 12, QU_STEP_Y + 28, "2. Insert the quartz, then MEASURE", s_quCal ? UI_ACC : UI_SUB);
    UI_Text(FONT_FRAN, UI_W - UI_M - 110, QU_STEP_Y + 28, s_quWhat, UI_SUB);

    UI_Box(UI_M, QU_RES_Y, UI_W - 2 * UI_M, 92, UI_TILE, UI_EDGE, 1);
    const char *na = "-";
    snprintf(buf, sizeof buf, "%lu Hz", (unsigned long)Fs);
    QuRow(0, 0, "Fs", s_quRes && Fs ? buf : na);
    snprintf(buf, sizeof buf, "%lu Hz", (unsigned long)Fp);
    QuRow(0, 1, "Fp", s_quRes && Fp ? buf : na);
    snprintf(buf, sizeof buf, "%.1f Ohm", Rs);
    QuRow(0, 2, "Rs", s_quRes && Fs ? buf : na);
    snprintf(buf, sizeof buf, "%.0f", s_quQ);
    QuRow(0, 3, "Q", s_quRes && s_quQ > 0.f ? buf : na);
    snprintf(buf, sizeof buf, "%.2f mH", 1e3f * s_quLs);
    QuRow(1, 0, "Ls", s_quRes && s_quLs > 0.f ? buf : na);
    snprintf(buf, sizeof buf, "%.2f fF", 1e15f * s_quCs);
    QuRow(1, 1, "Cs", s_quRes && s_quCs > 0.f ? buf : na);
    snprintf(buf, sizeof buf, "%.2f pF", 1e12f * s_quC0);
    QuRow(1, 2, "C0", s_quRes && Fs ? buf : na);
    if (s_quRes && !Fs)
        UI_Text(FONT_FRAN, UI_M + 240, QU_RES_Y + 69, "No resonance found", UI_WARN);
    UI_DrawButtons(s_qb, QB_N); // over the cards
    UI_End();
}

static void QuCalibrate(void)
{
    QuSetRange(CFG_GetParam(CFG_PARAM_MEAS_F), BS1000);
    s_quWhat = "";
    QuPoll(0);
    if (ScanRX(1, QuPoll))
    {
        s_quCfix = Cp;
        s_quCal = 1;
        s_quRes = 0;
    }
}

static void QuMeasure(void)
{
    const uint32_t f = CFG_GetParam(CFG_PARAM_MEAS_F);
    Fs = Fp = 0;
    s_quRes = 0;
    s_quWhat = "wide scan";
    QuDraw();
    QuSetRange(f, BS1000); // +- 500 kHz: Fs and Fp
    if (!ScanRX(0, QuPoll))
        return;
    const float ctot = Cp; // 650 kHz below the range: quartz C0 + Cfix (+ a little of the motional arm)
    if (Fs)
    { // narrow scan around Fs: Fs and Rs more exactly
        s_quWhat = "fine scan Fs";
        QuDraw();
        QuSetRange(Fs, BS10);
        if (!ScanRX(0, QuPoll))
            return;
    }
    if (Fs && Fp > Fs)
    { // narrow scan around Fp (wide scan: one column is 2.5 kHz): Fp at the maximum of R
        s_quWhat = "fine scan Fp";
        QuDraw();
        const uint32_t fs = Fs;
        QuSetRange(Fp, BS10);
        if (!ScanRX(0, QuPoll))
            return;
        Fs = fs; // no Fs in this range
        int im = 0;
        for (int i = 1; i <= WWIDTH; i++)
            if (crealf(values[i]) > crealf(values[im]))
                im = i;
        Fp = FStart() + (uint32_t)im * DeltaF();
    }
    s_quC0 = ctot - s_quCfix;
    s_quCs = s_quLs = s_quQ = 0.f;
    if (Fs && Fp > Fs)
    {
        s_quCs = 2.0f * ctot * (float)(Fp - Fs) / (float)Fs;
        if (s_quCs > 0.f)
        {
            s_quLs = 1 / (s_quCs * 39.478f * (float)Fs * (float)Fs);
            if (Rs > 0.f)
                s_quQ = (1 / Rs) * sqrtf(s_quLs / s_quCs);
        }
    }
    s_quWhat = "";
    s_quRes = 1;
}

static void QuGraph(void)
{ // R / X of the last scan; any touch goes back
    static const UI_Button_t back = UI_EDGE_BTN(FB_X(0), FB_Y, FB_W, FB_H, "BACK");
    LCD_FillAll(BackGrColor);
    DrawGrid(GRAPH_RX);
    DrawRX(1, 0);
    UI_DrawButton(&back, 0);
    LCD_Present();
    TOUCH_WaitRelease();
    LCDPoint p;
    while (!TOUCH_Poll(&p))
        Sleep(10);
    TOUCH_WaitRelease();
}

static void QuButtons(void)
{
    s_qb[QB_EXIT] = UI_BarButton(0, "EXIT", UI_NORMAL);
    s_qb[QB_ACT] = UI_BarButton(1, "CAL", UI_PRIMARY);
    s_qb[QB_ACT].x -= 50; // wide enough for MEASURE in the big font
    s_qb[QB_ACT].w += 50;
    s_qb[QB_FREQ] = (UI_Button_t){.x = UI_W - UI_M - 96, .y = UI_TOP + 6, .w = 86, .h = 32, .label = "FREQ", .flags = UI_F_CENTER};
    s_qb[QB_GRAPH] = (UI_Button_t){.x = UI_W - UI_M - 190, .y = UI_TOP + 6, .w = 86, .h = 32, .label = "GRAPH", .flags = UI_F_CENTER};
}

int Quartz_One(uint32_t *fs, float *rs, float *q)
{
    QuButtons();
    s_quExit = 0;
    QuMeasure();
    isMeasured = 0; // values[] hold the quartz scan
    if (s_quExit)
        return -1;
    if (!s_quRes || !Fs)
        return 0;
    *fs = Fs;
    *rs = Rs;
    *q = s_quQ;
    return 1;
}

void Quartz_proc(void)
{
    QuButtons();
    s_quCal = s_quRes = s_quExit = 0;
    s_quWhat = "";
    SetColours();
    TOUCH_WaitRelease();
    QuDraw();
    while (!s_quExit)
    {
        const int b = UI_HitTest(s_qb, QB_N);
        if (b == QB_EXIT)
            break;
        if (b == QB_FREQ)
        {
            fxkHzs = CFG_GetParam(CFG_PARAM_MEAS_F) / 1000;
            if (PanFreqWindow(&fxkHzs, NULL, false))
            {
                CFG_SetParam(CFG_PARAM_MEAS_F, fxkHzs * 1000);
                CFG_Flush();
                s_quCal = s_quRes = 0; // C0 belongs to the old frequency
            }
        }
        else if (b == QB_ACT)
        {
            if (s_quCal)
                QuMeasure();
            else
                QuCalibrate();
        }
        else if (b == QB_GRAPH)
            QuGraph();
        if (b >= 0 && !s_quExit)
            QuDraw();
        Sleep(5);
    }
    GEN_SetMeasurementFreq(0);
    isMeasured = 0; // values[] hold the quartz scan: the sweep measures again
    TOUCH_WaitRelease();
}
