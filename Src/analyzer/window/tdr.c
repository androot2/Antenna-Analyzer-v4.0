/*
 *   (c) Yury Kuchura
 *   kuchura@gmail.com
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <complex.h>
#include "arm_math.h"

#include "LCD.h"
#include "touch.h"
#include "font.h"
#include "config.h"
#include "crash.h"
#include "dsp.h"
#include "gen.h"
#include "oslfile.h"
#include "stm32746g_discovery_lcd.h"
#include "screenshot.h"
#include "tdr.h"
#include "ui.h"
#include "main.h"


#define NUMTDRSAMPLES 512
//#define NUMTDRSAMPLES 256
#define X0 40
#define Y0 147
#define WWIDTH 400

//Modified by KD8CEC for reduce memory use rate
/*
static float time_domain[NUMTDRSAMPLES*2];
static float step_response[NUMTDRSAMPLES*2];
static float Ztv[NUMTDRSAMPLES*2];
static float complex freq_domain[NUMTDRSAMPLES];
*/
static float *time_domain;
static float *step_response;
static float *Ztv;
static float complex *freq_domain;

static uint32_t rqExit = 0;
static float normFactor = 1.f; //Factor for calculating graph magnitude scale. Calculated from maximum value in time domain.
static float normFactor_SR = 1.f;
static int TDR_cursorChangeCount;
static uint32_t TDR_isScanned = 0;
static uint32_t TDR_cursorPos = WWIDTH / 2;
static int TDR_Length = 150;    // length of measure WK
static int MaxTDR_Length = 150; // length of measure WK
static int Vf;                  // copy of Parameter VF
static int variant;             // 0: y linear, normiert  1: y^1/3

//Half of Kaiser Bessel Derived (beta=3.5) window
static const float halfKBDwnd[] =
    {
        0.99999436304, 0.999949268201, 0.999859083001, 0.999723816398, 0.999543481825, 0.999318097191, 0.999047684879, 0.998732271741,
        0.998371889095, 0.997966572724, 0.997516362868, 0.997021304218, 0.996481445916, 0.995896841543, 0.995267549113, 0.994593631069,
        0.993875154272, 0.993112189992, 0.992304813902, 0.991453106066, 0.990557150929, 0.989617037306, 0.988632858372, 0.987604711648,
        0.986532698992, 0.985416926582, 0.984257504904, 0.98305454874, 0.981808177151, 0.980518513461, 0.979185685243, 0.977809824304,
        0.976391066665, 0.974929552546, 0.973425426348, 0.971878836631, 0.970289936102, 0.96865888159, 0.966985834026, 0.965270958426,
        0.963514423869, 0.961716403473, 0.959877074374, 0.957996617707, 0.956075218577, 0.954113066041, 0.952110353079, 0.950067276575,
        0.947984037286, 0.945860839822, 0.943697892616, 0.9414954079, 0.939253601676, 0.936972693691, 0.934652907407, 0.932294469974,
        0.9298976122, 0.927462568525, 0.924989576986, 0.922478879191, 0.919930720286, 0.917345348927, 0.914723017246, 0.912063980819,
        0.909368498635, 0.906636833063, 0.903869249818, 0.901066017929, 0.898227409703, 0.895353700693, 0.892445169662, 0.889502098546,
        0.886524772423, 0.883513479473, 0.880468510944, 0.877390161113, 0.874278727253, 0.871134509591, 0.867957811274, 0.864748938329,
        0.861508199624, 0.858235906832, 0.854932374389, 0.851597919456, 0.848232861879, 0.844837524149, 0.841412231361, 0.837957311176,
        0.834473093776, 0.830959911826, 0.827418100429, 0.82384799709, 0.820249941666, 0.816624276333, 0.812971345533, 0.809291495941,
        0.805585076414, 0.801852437954, 0.798093933658, 0.794309918679, 0.790500750182, 0.786666787295, 0.78280839107, 0.778925924436,
        0.775019752152, 0.771090240765, 0.767137758564, 0.763162675534, 0.759165363309, 0.75514619513, 0.751105545796, 0.747043791617,
        0.74296131037, 0.738858481252, 0.734735684835, 0.730593303013, 0.726431718965, 0.722251317099, 0.718052483011, 0.713835603434,
        0.709601066192, 0.705349260155, 0.701080575189, 0.696795402108, 0.692494132627, 0.688177159317, 0.683844875555, 0.679497675473,
        0.675135953919, 0.670760106399, 0.666370529037, 0.661967618523, 0.657551772066, 0.653123387346, 0.648682862468, 0.644230595912,
        0.639766986483, 0.63529243327, 0.630807335591, 0.626312092948, 0.62180710498, 0.617292771415, 0.612769492021, 0.60823766656,
        0.603697694737, 0.599149976159, 0.59459491028, 0.59003289636, 0.585464333414, 0.580889620164, 0.576309154997, 0.571723335912,
        0.567132560478, 0.562537225783, 0.557937728393, 0.553334464298, 0.548727828872, 0.544118216825, 0.539506022157, 0.534891638108,
        0.530275457121, 0.525657870789, 0.521039269811, 0.51642004395, 0.511800581985, 0.507181271668, 0.502562499676, 0.497944651573,
        0.493328111759, 0.488713263431, 0.484100488535, 0.479490167727, 0.474882680326, 0.470278404275, 0.465677716093, 0.461080990836,
        0.456488602056, 0.451900921754, 0.447318320343, 0.442741166606, 0.43816982765, 0.433604668874, 0.429046053918, 0.424494344632,
        0.419949901029, 0.415413081252, 0.410884241527, 0.40636373613, 0.401851917346, 0.39734913543, 0.392855738572, 0.388372072855,
        0.38389848222, 0.379435308429, 0.374982891028, 0.370541567311, 0.366111672282, 0.361693538624, 0.357287496659, 0.352893874316,
        0.348512997094, 0.344145188033, 0.339790767672, 0.335450054026, 0.331123362543, 0.32681100608, 0.322513294865, 0.318230536467,
        0.313963035767, 0.309711094925, 0.305475013349, 0.301255087667, 0.297051611696, 0.292864876411, 0.288695169924, 0.284542777444,
        0.28040798126, 0.276291060707, 0.272192292142, 0.268111948915, 0.264050301347, 0.260007616701, 0.255984159157, 0.25198018979,
        0.247995966544, 0.244031744206, 0.240087774389, 0.236164305502, 0.232261582733, 0.228379848025, 0.224519340055, 0.220680294213,
        0.216862942583, 0.21306751392, 0.209294233634, 0.20554332377, 0.201815002987, 0.198109486544, 0.194426986283, 0.190767710607,
        0.187131864468, 0.18351964935, 0.179931263253, 0.176366900678, 0.172826752616, 0.169311006528, 0.165819846336, 0.16235345241,
        0.158912001554, 0.155495666994, 0.152104618371, 0.148739021723, 0.14539903948, 0.142084830453, 0.138796549824, 0.135534349139};

static const float KBD_td_factor = 1.571921; //1.43502708f; //Factor for the above window to normalize time-domain cumulative power to 1.0

static float max1, Zmax;

// Z scale (log): 600 Ohm at the top of the graph, 10 Ohm above the cursor keys
#define Z_TOPY (Y0 - 89)
#define Z_BOTY (Y0 + 12)
static int TDR_ZY(float z)
{
    if (!(z < 600.f))
        return Z_TOPY;
    if (!(z > 10.f))
        return Z_BOTY;
    return Z_TOPY + (int)lroundf(log10f(600.f / z) * (float)(Z_BOTY - Z_TOPY) / 1.778151f); // log10(60)
}
int max_idx;

// Work buffer in SDRAM: the inverse FFT destroys its input
static float __attribute__((section(".user_sdram"), aligned(8))) td_work[NUMTDRSAMPLES * 2];

static void TDR_DrawGrid(void);
static void TDR_DrawGraph(void);
static void TDR_DrawCursor(void);
static void TDR_DrawCursorText(void);

static int TDR_MaxCount(void)
{
    return (TDR_Length == 300) ? NUMTDRSAMPLES : NUMTDRSAMPLES / 2;
}

// Time domain, step response and Z from freq_domain (bins not measured yet are 0)
static void TDR_Compute(void)
{
    float c, d, e, Z0;
    int i;
    const int maxCount = TDR_MaxCount();
    Z0 = (float)CFG_GetParam(CFG_PARAM_R0);

    memcpy(td_work, freq_domain, sizeof(float complex) * maxCount);
    arm_rfft_fast_instance_f32 S;
    arm_rfft_fast_init_f32(&S, maxCount * 2);
    arm_rfft_fast_f32(&S, td_work, time_domain, 1);

    //Time domain data is in rfft_input now
    //Normalize
    Zmax = max1 = -9999999.f;
    float max_SR = -9999999.f;
    for (i = 0; i < maxCount * 2; i++)
    {
        time_domain[i] *= KBD_td_factor; //Normalization to compensate windowing
        d = fabs(time_domain[i]);
        if (d > max1)
        {
            max1 = d;
            max_idx = i;
        }
        if (i != 0)
        {
            if ((time_domain[i - 1] + time_domain[i]) >= 0)
            {
                step_response[i] = step_response[i - 1] + fabs((time_domain[i] - time_domain[i - 1]) * 0.5f);
            }
            else
            {
                step_response[i] = step_response[i - 1] - fabs((time_domain[i] - time_domain[i - 1]) * 0.5f);
            }
        }
        else
        {
            step_response[i] = (time_domain[i] * 0.5f);
        }

        if (step_response[i] >= 1.f)
            step_response[i] = 0.99999f;
        if (step_response[i] <= -1.f)
            step_response[i] = -0.99999f;

        c = fabs(step_response[i]);
        if (c > max_SR)
        {
            max_SR = c;
        }

        // calculate Z of the cable
        e = Ztv[i] = Z0 * (1.f + step_response[i]) / (1.f - step_response[i]);
        if (e < 0.f)
        {
            e = -e;
            Ztv[i] = e;
        }
        if (e > 2999.f)
            Ztv[i] = 2999.f;

        if (e > Zmax)
        {
            Zmax = e;
        }
    }
    normFactor = 1.f;
    // normFactor = 1.f / fabs(max1);
    normFactor_SR = 1.f / fabs(max_SR);
}

// Frame shown while the scan runs: the graph from the bins measured so far
// (its resolution grows with the scan) and the progress in the header
static void TDR_DrawScanFrame(int done, int total)
{
    LCD_BeginFrame();
    TDR_DrawGrid();
    TDR_DrawGraph();
    FONT_Print(FONT_FRAN, UI_ACC, BackGrColor, 0, 0, "Scanning... %d %%   touch the screen to stop", done * 100 / total);
    LCD_EndFrame();
}

// Scan up to 127.5 MHz (or 255 MHz for 300 m); a touch stops it, what is measured so far stays
static int TDR_Scan(void)
{
    int i, fstep;
    const int maxCount = TDR_MaxCount();
    int armed = !TOUCH_IsPressed(); // a finger that started the scan must not stop it
    uint32_t lastDraw = HAL_GetTick();

    memset(freq_domain, 0, sizeof(float complex) * NUMTDRSAMPLES);
    DSP_Measure(BAND_FMIN, 1, 1, 1); //Fake initial run to let the circuit stabilize

    if (TDR_Length == 300)
        fstep = 250000;
    else if (TDR_Length == 150)
        fstep = 500000;
    else
        fstep = 1000000;

    for (i = 1; i < maxCount; i++)
    {
        uint32_t freqHz = i * fstep;
        DSP_Measure(freqHz, 1, 1, CFG_GetParam(CFG_PARAM_PAN_NSCANS));
        float complex G = OSL_GFromZ(DSP_MeasuredZ(), (float)CFG_GetParam(CFG_PARAM_R0));
        if (TDR_Length == 300)
        {
            if (i % 2 == 0)
                freq_domain[i] = G * halfKBDwnd[i / 2];
            else
                freq_domain[i] = G * (halfKBDwnd[i / 2] + halfKBDwnd[i / 2 - 1]) / 2.0f;
        }
        else
            freq_domain[i] = G * halfKBDwnd[i];

        if (!TOUCH_IsPressed())
            armed = 1;
        else if (armed)
        { // stopped: keep what is measured so far (lower resolution)
            GEN_SetMeasurementFreq(0);
            break;
        }
        if (HAL_GetTick() - lastDraw >= 120)
        {
            TDR_Compute();
            TDR_DrawScanFrame(i, maxCount);
            lastDraw = HAL_GetTick();
        }
    }
    GEN_SetMeasurementFreq(0);
    while (TOUCH_IsPressed()) // the touch that stopped the scan
        Sleep(5);
    TDR_Compute();
    TDR_cursorPos = max_idx * MaxTDR_Length / TDR_Length;
    return 1;
}

static void TDR_Exit(void)
{
    rqExit = 1;
}

static void TDR_DrawButtons(void);

static void TDR_Screenshot(void)
{
    char *fname = 0;
    fname = SCREENSHOT_SelectFileName();

    if (strlen(fname) == 0)
        return;

    SCREENSHOT_DeleteOldest();

    LCD_FillRect((LCDPoint){0, 240}, (LCDPoint){479, 271}, BackGrColor);
    Date_Time_Stamp();
    if (CFG_GetParam(CFG_PARAM_SCREENSHOT_FORMAT))
        SCREENSHOT_SavePNG(fname);
    else
        SCREENSHOT_Save(fname);
    LCD_FillRect((LCDPoint){0, 240}, (LCDPoint){479, 271}, BackGrColor);
    TDR_DrawButtons();
}

static void TDR_DrawCursorText(void)
{
    if (!TDR_isScanned)
        return; // no data yet
    float val = time_domain[(uint16_t)(TDR_cursorPos * ((float)TDR_Length / (float)MaxTDR_Length))];
    float ns = (float)(TDR_cursorPos) * (2000.f / 512.f) * ((float)TDR_Length / (float)MaxTDR_Length); //2000 ns is the period of 500 kHz scan step, 512 is number of equivalent time domain samples
    if (TDR_Length == 300)
        ns *= 1.f;
    else if (TDR_Length < 150)
        ns /= 2.f;
    float vf = (float)Vf / 100.f; // use the local copy of VF
    if (vf < 0.01f || vf > 1.00f)
        vf = 0.66f;
    float lenm = vf * (0.299792458f * ns) * 0.5f;
    const int th = FONT_GetHeight(FONT_FRAN); // the whole line, descenders (g) included
    LCD_FillRect(LCD_MakePoint(0, 0), LCD_MakePoint(302, th - 1), BackGrColor);
    FONT_Print(FONT_FRAN, TextColor, BackGrColor, 0, 0, "T: %.1f ns, Mag: %.5f  Vf=%.2f",
               ns, val, vf);
    LCD_FillRect(LCD_MakePoint(0, th), LCD_MakePoint(302, 47), BackGrColor);
    // instead CursorPosition: no. 2
    float Zt = (float)CFG_GetParam(CFG_PARAM_R0) * (1 + step_response[(uint16_t)(2 * (TDR_Length / (float)MaxTDR_Length))]) / (1 - step_response[(uint16_t)(2 * (TDR_Length / (float)MaxTDR_Length))]);
    if (Zt > 2999.f)
        Zt = 2999.f;
    //FONT_Print(FONT_FRAN, LCD_YELLOW, LCD_BLACK, 0, 31, "Z: %.1f   %.5f", Zt, step_response[(uint16_t)(TDR_cursorPos*(TDR_Length/(float)MaxTDR_Length))]);

    FONT_Print(FONT_FRANBIG, LCD_RED, BackGrColor, 0, th + 1, "Z: %.1f Ohm", Zt);
    FONT_Print(FONT_FRANBIG, TextColor, BackGrColor, 170, th + 1, "%.2f m", lenm);
    LCD_Rectangle(LCD_MakePoint(X0 - 4, Y0 - 90), LCD_MakePoint(X0 + WWIDTH - 1, Y0 + 90), TextColor);
}

static void TDR_DrawCursor(void)
{
    LCDPoint p;
    if (!TDR_isScanned)
        return;

    //Draw cursor line as inverted image
    if (TDR_Length == 300)
        p = LCD_MakePoint(X0 + TDR_cursorPos / 2, Y0 - 90);
    else
        p = LCD_MakePoint(X0 + TDR_cursorPos, Y0 - 90);
    while (p.y < Y0 + 90)
    {
        LCD_InvertPixel(p);
        p.y++;
    }
}
static const int zlab[] = {600, 300, 150, 75, 50, 25, 10};

static void TDR_DrawGrid(void)
{
    LCD_FillRect(LCD_MakePoint(0, Y0 - 90 - 8), LCD_MakePoint(LCD_GetWidth() - 1, Y0 + 90 + 2), BackGrColor);
    LCD_FillRect(LCD_MakePoint(0, 0), LCD_MakePoint(302, Y0 - 90 - 9), BackGrColor);
    LCD_Rectangle(LCD_MakePoint(X0 - 4, Y0 - 90), LCD_MakePoint(X0 + WWIDTH - 1, Y0 + 90), TextColor);
    LCD_Line(LCD_MakePoint(X0, Y0), LCD_MakePoint(X0 + WWIDTH - 1, Y0), LCD_RGB(110, 110, 110)); // magnitude 0
    TDR_DrawButtons();
    const int h = FONT_GetHeight(FONT_FRAN);
    for (int i = 0; i < (int)(sizeof zlab / sizeof zlab[0]); i++)
    {
        const int y = TDR_ZY((float)zlab[i]);
        char t[8];
        LCD_Line(LCD_MakePoint(X0, y), LCD_MakePoint(X0 + WWIDTH - 1, y), LCD_RGB(80, 80, 80));
        sprintf(t, "%d", zlab[i]);
        UI_Text(FONT_FRAN, X0 + WWIDTH + 3, y - h / 2, t, LCD_RED); // centre of the label on its line
    }
}

static void TDR_DecrCursor(void)
{
    if (!TDR_isScanned)
        return;
    if (TDR_cursorPos == 0)
        return;
    TDR_DrawCursor();
    TDR_cursorPos--;
    TDR_DrawCursor();
    TDR_DrawCursorText();
    if (TDR_cursorChangeCount++ < 10)
        Sleep(100); //Slow down at first steps
}

static void TDR_AdvCursor(void)
{
    uint32_t wd;
    if (!TDR_isScanned)
        return;
    if (TDR_Length == 300)
        wd = (WWIDTH * 2 - 1);
    else
        wd = (WWIDTH - 1);
    if (TDR_cursorPos >= wd)
        return;
    TDR_DrawCursor();
    TDR_cursorPos++;
    TDR_DrawCursor();
    TDR_DrawCursorText();
    if (TDR_cursorChangeCount++ < 10)
        Sleep(100); //Slow down at first steps
}

static void TDR_DrawGraph(void)
{
    uint32_t i, factor;
    uint32_t lasty = Y0;
    uint32_t lastz = Y0;
    uint32_t y;
    uint32_t z;
    float w;
    normFactor = 1.f;
    Zmax = 600; // 600 Ohm
    if (TDR_Length == 300)
        factor = 2;
    else
        factor = 1;
    for (i = 0; i * MaxTDR_Length / (TDR_Length * factor) <= WWIDTH + 1; i++)
    {
        if (variant == 0)
            y = Y0 - (int32_t)(time_domain[i] * normFactor * 90.f);
        else
        { //if (variant==1){
            w = time_domain[i] * normFactor;
            if (w >= 0)
                y = (int32_t)(Y0 - (powf(w, 1.f / 3.f) * 90.f));
            else
            {
                w = -w;
                y = (int32_t)(Y0 + (int32_t)(powf(w, 1.f / 3.f) * 90.f));
            }
        }
        //  z = Y0 - (int32_t)(step_response[i] * normFactor_SR * 90.f);
        //z = Y0 - (int32_t)(log10f(Ztv[i]+1) * 25.88f);//logarithmic scale
        z = (uint32_t)TDR_ZY(Ztv[i]); // logarithmic scale

        if (0 != i)
        {
            LCD_Line(LCD_MakePoint(X0 + (i - 1) * MaxTDR_Length / (TDR_Length * factor), lasty), LCD_MakePoint(X0 + i * MaxTDR_Length / (TDR_Length * factor), y), Color1);
            LCD_Line(LCD_MakePoint(X0 + (i - 1) * MaxTDR_Length / (TDR_Length * factor), lasty + 1), LCD_MakePoint(X0 + i * MaxTDR_Length / (TDR_Length * factor), y + 1), Color1);
            LCD_Line(LCD_MakePoint(X0 + (i - 1) * MaxTDR_Length / (TDR_Length * factor) - 1, lasty), LCD_MakePoint(X0 + i * MaxTDR_Length / (TDR_Length * factor) - 1, y + 1), Color1);
            LCD_Line(LCD_MakePoint(X0 + (i - 1) * MaxTDR_Length / (TDR_Length * factor), lastz), LCD_MakePoint(X0 + i * MaxTDR_Length / (TDR_Length * factor), z), LCD_RED);
            LCD_Line(LCD_MakePoint(X0 + (i - 1) * MaxTDR_Length / (TDR_Length * factor), lastz + 1), LCD_MakePoint(X0 + i * MaxTDR_Length / (TDR_Length * factor), z + 1), LCD_RED);
            LCD_Line(LCD_MakePoint(X0 + (i - 1) * MaxTDR_Length / (TDR_Length * factor) - 1, lastz), LCD_MakePoint(X0 + i * MaxTDR_Length / (TDR_Length * factor) - 1, z + 1), LCD_RED);
        }
        lasty = y;
        lastz = z;
    }
    { // centred on the top and the bottom line (the bottom one stays above the buttons)
        const int h = FONT_GetHeight(FONT_FRAN);
        int yb = Y0 + 90 - h / 2;
        if (yb > 239 - h)
            yb = 239 - h;
        char t1[24], t2[24];
        snprintf(t1, sizeof t1, "%g", 1. / normFactor);
        snprintf(t2, sizeof t2, "%g", -1. / normFactor);
        // halfway between the screen edge and the graph frame (X0 - 4)
        const int x1 = (X0 - 4 - FONT_GetStrPixelWidth(FONT_FRAN, t1)) / 2;
        const int x2 = (X0 - 4 - FONT_GetStrPixelWidth(FONT_FRAN, t2)) / 2;
        FONT_Write(FONT_FRAN, TextColor, BackGrColor, x1, Y0 - 90 - h / 2, t1);
        FONT_Write(FONT_FRAN, TextColor, BackGrColor, x2, yb, t2);
    }
    //FONT_Print(FONT_FRAN, LCD_RED, BackGrColor, 445, Y0 - 90+1, "%.3f", 1./normFactor_SR);
    //FONT_Print(FONT_FRAN, LCD_RED, BackGrColor, 440, Y0 + 90 - 15, "%.3f", -1./normFactor_SR);

    /* FONT_Print(FONT_SDIGITS, LCD_WHITE, LCD_BLACK, 10, Y0 - 100, "%.5f", 1./normFactor);
    FONT_Print(FONT_SDIGITS, LCD_WHITE, LCD_BLACK, 5, Y0 + 100 - 5, "%.5f", -1./normFactor);*/
}

static void TDR_DoScan(void)
{
    if (TDR_Scan())
        TDR_isScanned = 1;
    LCD_BeginFrame();
    TDR_DrawGrid();
    if (TDR_isScanned)
    {
        TDR_DrawGraph();
        TDR_DrawCursor();
        TDR_DrawCursorText();
    }
    else
        UI_TextC(FONT_FRAN, X0, Y0 - 50, WWIDTH, 16, "Connect the cable, then tap SCAN", TextColor);
    LCD_EndFrame();
}

static void TDR_10m(void)
{
    TOUCH_WaitRelease();
    Sleep(100);
    TDR_Length = 10;
    MaxTDR_Length = 75;
    TDR_DoScan();
}

static void TDR_50m(void)
{
    TOUCH_WaitRelease();
    Sleep(100);
    TDR_Length = 50;
    MaxTDR_Length = 75;
    TDR_DoScan();
}

static void TDR_155m(void)
{
    TOUCH_WaitRelease();
    Sleep(100);
    MaxTDR_Length = 150;
    TDR_Length = 150;
    TDR_DoScan();
}

static void TDR_310m(void)
{
    TOUCH_WaitRelease();
    Sleep(100);
    MaxTDR_Length = 300;
    TDR_Length = 300;
    TDR_DoScan();
}

// Sub-window: velocity factor
static void TDR_Vf(void)
{
    static const char *const help[2] = {"Use now: valid until the TDR screen is left", "Save: also stored in the configuration"};
    const int oldVf = Vf;
    char str[8];
    UI_Button_t b[5];

    b[0] = UI_BarButton(0, "CANCEL", UI_NORMAL);
    b[1] = UI_BarButton(1, "SAVE", UI_PRIMARY);
    b[2] = (UI_Button_t){.x = 60, .y = 72, .w = 90, .h = 64, .label = "-", .flags = UI_F_CENTER, .repeat = 60};
    b[3] = (UI_Button_t){.x = 330, .y = 72, .w = 90, .h = 64, .label = "+", .flags = UI_F_CENTER, .repeat = 60};
    b[4] = (UI_Button_t){.x = 160, .y = 152, .w = 160, .h = 44, .label = "Use now", .flags = UI_F_CENTER};

    TOUCH_WaitRelease();
    LCD_Push();
    UI_Begin("Velocity factor");
    UI_DrawButtons(b, 5);
    UI_Text(FONT_FRAN, 60, 214, help[0], UI_SUB);
    UI_Text(FONT_FRAN, 60, 234, help[1], UI_SUB);
    for (int redraw = 1;;)
    {
        if (redraw)
        {
            UI_Card(160, 72, 160, 64, 0);
            sprintf(str, "%.2f", (float)Vf / 100.f);
            UI_TextC(FONT_FRANBIG, 160, 72, 160, 64, str, UI_TXT);
            redraw = 0;
            UI_End(); // the first pass completes the frame, later it only presents
        }
        const int i = UI_HitTest(b, 5);
        if (i == 0)
            Vf = oldVf;
        else if (i == 1)
        {
            CFG_SetParam(CFG_PARAM_TDR_VF, Vf);
            CFG_Flush();
        }
        else if (i == 2 && Vf > 2)
        {
            Vf--;
            redraw = 1;
        }
        else if (i == 3 && Vf < 100)
        {
            Vf++;
            redraw = 1;
        }
        if (i == 0 || i == 1 || i == 4)
            break;
        Sleep(10);
    }
    LCD_Pop();
    TDR_DrawCursorText();
}

static void TDR_Variant(void)
{
    TOUCH_WaitRelease();
    Sleep(100);
    if (variant == 0)
    { // Daylight){
        variant = 1;
    }
    else
    {
        variant = 0;
    }
    if (!TDR_isScanned)
        return;
    TDR_DrawGrid();
    TDR_DrawGraph();
    TDR_DrawCursor();
    TDR_DrawCursorText();
    Sleep(500);
}

#define TDR_NBTN 11
static UI_Button_t TDR_btn[TDR_NBTN] = {
    //          x0,  y0, width, height, label
    UI_AREA_BTN(0, 240, 96, 32, "EXIT"), // five buttons of one size
    UI_AREA_BTN(96, 240, 96, 32, "SET Vf"),
    UI_AREA_BTN(192, 240, 96, 32, "SAVE"),
    UI_AREA_BTN(288, 240, 96, 32, "SCAN"),
    UI_AREA_BTN(384, 240, 96, 32, "SCALE"),
    UI_AREA_BTN(304, Y0 - 135, 44, 34, "10m"), // four of one size
    UI_AREA_BTN(348, Y0 - 135, 44, 34, "50m"),
    UI_AREA_BTN(392, Y0 - 135, 44, 34, "150m"),
    UI_AREA_BTN(436, Y0 - 135, 44, 34, "300m"),
    // cursor keys beside the graph: touch areas larger than the keys drawn
    {.x = 430, .y = Y0 + 28, .w = 50, .h = 52, .flags = UI_F_HIDDEN},
    {.x = 0, .y = Y0 + 28, .w = 50, .h = 52, .flags = UI_F_HIDDEN},
};
static void (*const TDR_act[TDR_NBTN])(void) = {
    TDR_Exit, TDR_Vf, TDR_Screenshot, TDR_DoScan, TDR_Variant,
    TDR_10m, TDR_50m, TDR_155m, TDR_310m, TDR_AdvCursor, TDR_DecrCursor};

static void TDR_DrawButtons(void)
{
    static const int lens[4] = {10, 50, 150, 300};
    static const UI_Button_t cur[2] = {
        {.x = 0, .y = Y0 + 32, .w = 34, .h = 42, .label = "<", .flags = UI_F_CENTER},
        {.x = 444, .y = Y0 + 32, .w = 34, .h = 42, .label = ">", .flags = UI_F_CENTER}};

    for (int i = 0; i < 4; i++)
        TDR_btn[5 + i].style = TDR_Length == lens[i] ? UI_SELECTED : UI_NORMAL;
    UI_DrawButtons(TDR_btn, TDR_NBTN);
    UI_DrawButtons(cur, 2);
}

void TDR_Proc(void)
{
    rqExit = 0;
    SetColours();

    //Prepare Memory
    time_domain = (float *)malloc(sizeof(float) * NUMTDRSAMPLES * 2);
    step_response = (float *)malloc(sizeof(float) * NUMTDRSAMPLES * 2);
    Ztv = (float *)malloc(sizeof(float) * NUMTDRSAMPLES * 2);
    freq_domain = (float complex *)malloc(sizeof(float complex) * NUMTDRSAMPLES);

    TDR_cursorChangeCount = 0;
    TDR_isScanned = 0; // the buffers are new, there is nothing to show yet

    TOUCH_WaitRelease();
    LCD_FillAll(BackGrColor);

    Vf = CFG_GetParam(CFG_PARAM_TDR_VF);
    TDR_DrawGrid();
    UI_TextC(FONT_FRAN, X0, Y0 - 50, WWIDTH, 16, "Connect the cable, then tap SCAN", TextColor);
    for (;;)
    {
        LCDPoint pt;
        if (TOUCH_Poll(&pt))
        {
            const int hit = UI_HitHeld(TDR_btn, TDR_NBTN, pt);
            if (hit >= 0)
                TDR_act[hit]();
            if (rqExit)
            {
                GEN_SetMeasurementFreq(0);
                Sleep(20);
                // TOUCH_WaitRelease();

                //Release memory
                free(time_domain);
                free(step_response);
                free(Ztv);
                free(freq_domain);

                return;
            }
        }
        else
        {
            TDR_cursorChangeCount = 0;
        }
        Sleep(20);
    }
}
