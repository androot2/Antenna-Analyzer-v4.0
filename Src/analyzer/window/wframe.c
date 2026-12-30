/*
 *   Frame of the newer windows and their measurements, see wframe.h
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

#include "wframe.h"

//==============================================================================
//                                Window frame
//==============================================================================
UI_Button_t s_b[2 + NFLD];
char s_txt[NFLD][24];
const char *s_title, *s_act;
const FLD *s_f;
int s_nf, s_exit;

int s_gn, s_cur; // points (0: no graph on the screen), cursor index

// Text at x, y, printf style
void __attribute__((format(printf, 4, 5))) say(int x, int y, LCDColor c, const char *fmt, ...)
{
    char s[80];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s, sizeof s, fmt, ap);
    va_end(ap);
    UI_Text(FONT_FRAN, x, y, s, c);
}

// Result line i: name and value, or only a text (name NULL)
void __attribute__((format(printf, 4, 5))) row(int i, const char *name, LCDColor c, const char *fmt, ...)
{
    char s[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s, sizeof s, fmt, ap);
    va_end(ap);
    if (name)
        UI_Text(FONT_FRAN, 16, 104 + i * 22, name, UI_SUB);
    UI_Text(FONT_FRAN, name ? 190 : 16, 104 + i * 22, s, c);
}

void big(int y, const char *s, LCDColor c)
{
    UI_TextC(FONT_FRANBIG, 0, y, UI_W, 34, s, c);
}

// Opens the frame; the caller draws the contents and calls UI_End()
void w_frame(void)
{
    s_gn = 0;
    s_b[0] = UI_BarButton(0, "EXIT", UI_NORMAL);
    s_b[1] = UI_BarButton(1, s_act ? s_act : "", UI_PRIMARY);
    if (!s_act)
        s_b[1].flags = UI_F_OFF;
    UI_Begin(s_title);
    const int w = s_nf ? (UI_W - 12 - (s_nf - 1) * 6) / s_nf : 0;
    for (int i = 0; i < s_nf; i++)
    {
        const FLD *f = &s_f[i];
        if (!f->v)
            s_txt[i][0] = 0;
        else if (f->to)
            snprintf(s_txt[i], sizeof s_txt[i], "%.3f - %.3f", *f->v, *f->to);
        else if (f->freq)
            snprintf(s_txt[i], sizeof s_txt[i], "%.3f", *f->v);
        else if (f->opts)
            snprintf(s_txt[i], sizeof s_txt[i], "%s", f->opts[(int)*f->v]);
        else
            snprintf(s_txt[i], sizeof s_txt[i], "%.*f", f->dec, *f->v);
        s_b[2 + i] = (UI_Button_t){.x = 6 + i * (w + 6), .y = 50, .w = w, .h = 40, .label = "", .flags = UI_F_CENTER | UI_F_SMALL};
    }
    UI_DrawButtons(s_b, 2 + s_nf);
    for (int i = 0; i < s_nf; i++)
    {
        const UI_Button_t *b = &s_b[2 + i];
        UI_TextC(FONT_FRAN, b->x, b->y + (s_f[i].v ? 2 : 11), b->w, 18, s_f[i].name, s_f[i].v ? UI_SUB : UI_TXT);
        UI_TextC(FONT_FRAN, b->x, b->y + 20, b->w, 18, s_txt[i], UI_ACC);
    }
}

void w_open(const char *title, const FLD *f, int nf, const char *act)
{
    s_title = title;
    s_f = f;
    s_nf = nf;
    s_act = act;
    s_exit = 0;
    s_cur = -1;
    for (int i = 0; i < nf; i++)
        if (f[i].cfg && CFG_GetParam(f[i].cfg))
        { // the last frequency; f_ok() of the window keeps it in the band
            *f[i].v = CFG_GetParam(f[i].cfg) / 1000.0;
            if (f[i].to)
                *f[i].to = CFG_GetParam(f[i].cfg + 1) / 1000.0;
        }
    SetColours();
    TOUCH_WaitRelease();
    w_frame();
    UI_End();
}

void w_close(void)
{
    CLK2_drive = 3;
    GEN_SetMeasurementFreq(0);
    TOUCH_WaitRelease();
}

// The frequency window of the other functions; with the span for a range. 0: nothing changed
int freq_entry(const FLD *f)
{
    const int mid = f->to && CFG_GetParam(CFG_PARAM_PAN_CENTER_F);
    uint32_t khz = (uint32_t)((mid ? (*f->v + *f->to) / 2 : *f->v) * 1000 + 0.5);
    BANDSPAN bs = f->to ? SpanNear((uint32_t)((*f->to - *f->v) * 1000 + 0.5)) : BS2;
    const int ok = PanFreqWindow(&khz, f->to ? &bs : NULL, false);
    TOUCH_WaitRelease();
    if (!ok)
        return 0;
    *f->v = khz / 1000.0;
    if (f->to)
    {
        const double w = BSVALUES[bs] / 1000.0;
        *f->v -= mid ? w / 2 : 0;
        *f->to = *f->v + w;
    }
    if (f->cfg)
    {
        CFG_SetParam(f->cfg, (uint32_t)(*f->v * 1000 + 0.5));
        if (f->to)
            CFG_SetParam(f->cfg + 1, (uint32_t)(*f->to * 1000 + 0.5));
        CFG_Flush();
    }
    return 1;
}

int w_poll(void)
{
    if (s_exit)
        return EV_EXIT;
    Sleep(5);
    LCDPoint p;
    if (s_gn && TOUCH_Poll(&p) && p.y >= GY - 6 && p.y < GY + GH + 16)
    {
        int c = (((int)p.x - GX) * (s_gn - 1) + GW / 2) / GW;
        c = c < 0 ? 0 : (c > s_gn - 1 ? s_gn - 1 : c);
        if (c == s_cur)
            return EV_NONE;
        s_cur = c;
        return EV_CUR;
    }
    const int i = UI_HitTest(s_b, 2 + s_nf);
    if (i >= 0)
        SND_Wait(); // the click must not get into the next measurement
    if (i < EV_FLD)
        return i;
    const FLD *f = &s_f[i - EV_FLD];
    if (f->opts)
        *f->v = ((int)*f->v + 1) % f->nopt;
    else if (f->v)
    {
        SND_StreamStop(); // nobody feeds it during the entry; the window starts it again
        if (!(f->freq ? freq_entry(f) : num_entry(f)))
            return EV_CUR; // cancelled: only a redraw
    }
    SND_Wait(); // the OK of the entry
    return i;
}

// During a scan: progress in the line under the title, EXIT. 1 = stop
int scan_stop(int i, int n)
{
    static uint32_t last;
    const uint32_t now = HAL_GetTick();
    if (i > 0 && now - last < 60)
        return s_exit;
    last = now;
    LCDPoint p;
    if (TOUCH_Poll(&p) && UI_FindButton(s_b, 1, p) == 0)
        s_exit = 1;
    LCD_FillRect(LCD_MakePoint(0, UI_BAR_H), LCD_MakePoint(UI_W - 1, UI_BAR_H + 1), UI_EDGE);
    LCD_FillRect(LCD_MakePoint(0, UI_BAR_H), LCD_MakePoint((UI_W - 1) * i / n, UI_BAR_H + 1), UI_ACC);
    LCD_Present();
    Sleep(0);
    return s_exit;
}

// ---- Number entry -------------------------------------------------------------
int num_entry(const FLD *f)
{
    static const char *const key[12] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", ".", "0", "<"};
    UI_Button_t b[14];
    char t[14] = "", s[48];
    b[0] = UI_BarButton(0, "CANCEL", UI_NORMAL);
    b[1] = UI_BarButton(1, "OK", UI_PRIMARY);
    for (int i = 0; i < 12; i++)
        b[2 + i] = (UI_Button_t){.x = 272 + (i % 3) * 68, .y = UI_TOP + (i / 3) * 54, .w = 62, .h = 48, .label = key[i], .flags = UI_F_CENTER};
    TOUCH_WaitRelease();
    for (int draw = 1;;)
    {
        const double v = t[0] ? strtod(t, NULL) : *f->v;
        const int ok = v >= f->lo && v <= f->hi;
        if (draw)
        {
            UI_Begin(f->name);
            UI_DrawButtons(b, 14);
            UI_Card(UI_M, UI_TOP, 250, 70, 0);
            snprintf(s, sizeof s, "%.*f", f->dec, *f->v); // the old value, grey, until a key is touched
            UI_Text(FONT_FRANBIG, UI_M + 16, UI_TOP + 18, t[0] ? t : s, !t[0] ? UI_SUB : (ok ? UI_TXT : UI_WARN));
            say(UI_M + 4, UI_TOP + 84, ok ? UI_SUB : UI_WARN, "Range  %.*f ... %.*f", f->dec, f->lo, f->dec, f->hi);
            UI_End();
            draw = 0;
        }
        const int i = UI_HitTest(b, 14), n = (int)strlen(t);
        if (i == 0)
            return 0;
        if (i == 1 && ok)
        {
            *f->v = v;
            return 1;
        }
        if (i == 13 && n > 0)
            t[n - 1] = 0;
        else if (i >= 2 && i < 13 && n < 12 && !(i == 11 && (strchr(t, '.') || f->dec == 0)))
        {
            t[n] = key[i - 2][0];
            t[n + 1] = 0;
        }
        draw |= i > 0;
        Sleep(10);
    }
}

// ---- Graph ----------------------------------------------------------------------
// v[0..n-1] over f0..f1 MHz (or seconds). lo, hi: smallest range shown; lg: v is log10 of the value
void plot(const float *v, int n, double f0, double f1, float lo, float hi, int lg, const char *xu)
{
    for (int i = 0; i < n; i++)
        if (isfinite(v[i]))
        {
            lo = fminf(lo, v[i]);
            hi = fmaxf(hi, v[i]);
        }
    float d = 1.0f;
    if (!lg)
    { // step 1, 2, 5 * 10^k, 3 .. 6 lines
        d = powf(10.0f, floorf(log10f((hi - lo) / 4.0f)));
        const float r = (hi - lo) / 4.0f / d;
        d *= r > 5.0f ? 10.0f : (r > 2.0f ? 5.0f : (r > 1.0f ? 2.0f : 1.0f));
    }
    lo = floorf(lo / d) * d;
    hi = ceilf(hi / d) * d;
    if (hi <= lo)
        hi = lo + d;
    const float k = GH / (hi - lo);
    LCD_FillRect(LCD_MakePoint(GX, GY), LCD_MakePoint(GX + GW, GY + GH), UI_BAR);
    for (int j = 0; j <= (int)((hi - lo) / d + 0.5f); j++)
    {
        char s[16];
        const float a = lo + j * d;
        const int y = GY + GH - (int)(j * d * k + 0.5f);
        LCD_HLine(LCD_MakePoint(GX, y), GW, UI_EDGE);
        const float t = lg ? powf(10.0f, a) : a;
        if (lg && t >= 999.0f)
            snprintf(s, sizeof s, "%.0fk", t / 1000.0f);
        else
            snprintf(s, sizeof s, "%.*f", (lg ? t : d) >= 0.99f ? 0 : ((lg ? t : d) >= 0.099f ? 1 : 2), t);
        UI_Text(FONT_FRAN, GX - 4 - FONT_GetStrPixelWidth(FONT_FRAN, s), y - 8, s, UI_SUB);
    }
    for (int j = 0; j <= 4; j++)
    {
        char s[24];
        const int x = GX + j * GW / 4;
        LCD_VLine(LCD_MakePoint(x, GY), GH, UI_EDGE);
        const double f = f0 + (f1 - f0) * j / 4;
        snprintf(s, sizeof s, "%.*f%s", f1 - f0 < 1 ? 3 : (f1 - f0 < 40 ? 2 : 0), f, j == 4 ? xu : "");
        const int w = FONT_GetStrPixelWidth(FONT_FRAN, s);
        UI_Text(FONT_FRAN, j == 4 ? UI_W - 4 - w : x - w / 2, GY + GH + 4, s, UI_SUB);
    }
    s_gn = n;
    if (s_cur >= n)
        s_cur = n - 1;
    if (s_cur >= 0)
        LCD_VLine(LCD_MakePoint(GX + s_cur * GW / (n - 1), GY), GH, UI_ACC);
    for (int i = 1; i < n; i++)
        if (isfinite(v[i - 1]) && isfinite(v[i]))
            for (int t = 0; t < 2; t++)
                LCD_Line(LCD_MakePoint(GX + (i - 1) * GW / (n - 1), GY + GH - (int)((v[i - 1] - lo) * k) - t),
                         LCD_MakePoint(GX + i * GW / (n - 1), GY + GH - (int)((v[i] - lo) * k) - t), UI_BTN_ICO);
}

//==============================================================================
//                               Measurements
//==============================================================================
double fmax_mhz(void) { return CFG_GetParam(CFG_PARAM_BAND_FMAX) / 1e6; }
double r0(void) { return CFG_GetParam(CFG_PARAM_R0); }

// Fields with a frequency (MHz) into the band of the device, from < to
void f_ok(double *a, double *b)
{
    const double m = fmax_mhz();
    if (*a < FMIN)
        *a = FMIN;
    if (*a > m)
        *a = m;
    if (!b)
        return;
    if (*b > m)
        *b = m;
    if (*b <= *a)
    {
        *b = *a * 1.1 < m ? *a * 1.1 : m;
        *a = *b / 1.1;
    }
}

float complex z_at(double mhz)
{
    const uint32_t f = (uint32_t)(mhz * 1e6 + 0.5);
    DSP_Measure(f, 1, 1, (int)GEN_Scans(f, CFG_GetParam(CFG_PARAM_PAN_NSCANS)));
    float complex z = DSP_MeasuredZ();
    float re = crealf(z), im = cimagf(z);
    if (!isfinite(re) || !isfinite(im))
    {
        re = 1e5f;
        im = 0;
    }
    return re + im * I;
}

float complex s_z[NP], s_z2[NP];
float s_y[NP];

// n points from a to b MHz; 0 = stopped with EXIT
int scan_z(double a, double b, int n, float complex *z)
{
    z_at(a); // lets the circuit settle
    for (int i = 0; i < n; i++)
    {
        if (scan_stop(i, n))
            return 0;
        z[i] = z_at(a + (b - a) * i / (n - 1));
    }
    GEN_SetMeasurementFreq(0);
    return 1;
}

float swr_of(float complex z)
{
    const float g = cabsf(OSL_GFromZ(z, (float)r0()));
    return g < 0.98f ? (1 + g) / (1 - g) : 99.f;
}

LCDColor swr_col(float s) { return s < 1.5f ? UI_GOOD : (s < 3.0f ? UI_ACC : UI_WARN); }

void z_txt(char *s, int n, float complex z)
{
    snprintf(s, n, "%.1f %c j%.1f", (double)crealf(z), cimagf(z) < 0 ? '-' : '+', (double)fabsf(cimagf(z)));
}

// Where v crosses lim, going from index i in steps of dir (v is better than lim at i); -1: not in the scan
float cross(const float *v, int n, int i, int dir, float lim)
{
    const int up = v[i] < lim;
    for (int j = i + dir; j >= 0 && j < n; j += dir)
        if ((v[j] >= lim) == up)
            return j - dir * (v[j] - lim) / (v[j] - v[j - dir]);
    return -1;
}

int cmp_f(const void *a, const void *b)
{
    const float x = *(const float *)a, y = *(const float *)b;
    return (x > y) - (x < y);
}

float median(const float *v, int n)
{
    float t[NP];
    memcpy(t, v, n * sizeof *t);
    qsort(t, n, sizeof *t, cmp_f);
    return t[n / 2];
}

//==============================================================================
//                             Receiver (signals)
//==============================================================================
int16_t __attribute__((section(".user_sdram"), aligned(4))) s_rx[(NRX + NDUMMY) * 2];

// Receiver only, LO 12 kHz below f. Returns the real LO frequency
double rx_take(uint32_t f)
{
    static uint32_t last;
    const uint32_t h = GEN_Harmonic(f - 12000);
    GEN_SetMeasurementFreq(0);
    GEN_SetLOFreq(f - 12000);
    if (last != f)
        Sleep(3);
    last = f;
    DSP_SampleBuf(s_rx, NRX + NDUMMY);
    return (double)((f - 12000) / h) * h;
}

// Amplitude (LSB) of the signal at the tuned frequency in a band of 48 kHz / m (m = 8 k), from the last rx_take
float rx_amp(int m)
{
    float p = 0;
    for (int i = 0; i < NRX; i += m)
    { // * exp(-j pi n / 2), mean of m
        int32_t re = 0, im = 0;
        for (int j = i; j < i + m; j += 4)
        {
            re += RXS(j) - RXS(j + 2);
            im += RXS(j + 3) - RXS(j + 1);
        }
        p += (float)re * re + (float)im * im;
    }
    return 2.0f * sqrtf(p / ((float)NRX * m));
}

// Frequency (Hz above the LO) of the strongest signal in the last block, 0 = nothing above the noise
double rx_freq(void)
{
#define NF 2048
    static float __attribute__((section(".user_sdram"), aligned(4))) in[NF], out[NF];
    static arm_rfft_fast_instance_f32 fft;
    double ph[2], w = 0;
    int m = 0;
    arm_rfft_fast_init_f32(&fft, NF);
    for (int i = 0; i < NF; i++)
        in[i] = RXS(i) * (0.5f - 0.5f * cosf(2 * PI * i / NF));
    arm_rfft_fast_f32(&fft, in, out, 0);
    float sum = 0, best = 0;
    for (int i = 85; i < NF / 2 - 40; i++) // 2 .. 23 kHz
    {
        const float a = sqrtf(out[2 * i] * out[2 * i] + out[2 * i + 1] * out[2 * i + 1]);
        out[i] = a; // i < 2 i: not needed any more
        sum += a;
        if (a > best)
        {
            best = a;
            m = i;
        }
    }
    if (best < 8 * sum / (NF / 2 - 125) || m < 86 || m > NF / 2 - 42)
        return 0;
    // Hann window: the ratio to the larger neighbour gives the part of a bin
    const float l = out[m - 1], r = out[m + 1], q = r > l ? r / best : l / best;
    w = 2 * PId * (m + (r > l ? 1 : -1) * (2 * q - 1) / (1 + q)) / NF;
    for (int k = 0; k < 2; k++)
    { // phase in both halves: 43 ms apart
        float re = 0, im = 0;
        for (int i = 0; i < NF; i++)
        {
            const float a = (float)fmod(w * (i + k * NF), 2 * PId), h = RXS(i + k * NF) * (0.5f - 0.5f * cosf(2 * PI * i / NF));
            re += h * cosf(a);
            im -= h * sinf(a);
        }
        ph[k] = atan2f(im, re);
    }
    double d = ph[1] - ph[0];
    d -= 2 * PId * floor(d / (2 * PId) + 0.5);
    return (w + d / NF) * 48000 / (2 * PId);
}


// S2 -> S1, dB against the S21 calibration
float s21_db(double mhz)
{
    const uint32_t f = (uint32_t)(mhz * 1e6 + 0.5);
    const int n = (int)CFG_GetParam(CFG_PARAM_PAN_NSCANS);
    if (OSL_HasTXAttenuator())
    {
        float a, b, c;
        return -CalcBin107(f, n, &a, &b, &c);
    }
    return 20 * log10f(DSP_MeasureTrack(f, 0, 0, n) / osl_txCorr[GetIndexForFreq(f)].val0 + 1e-6f);
}

