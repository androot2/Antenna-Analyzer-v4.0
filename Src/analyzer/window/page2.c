/*
 *   The newer measuring functions of the main menu (the tiles: s_tiles in mainwnd.c).
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

#include "wframe.h"
#include "page2.h"

//==============================================================================
//                           1. Antennas and matching
//==============================================================================
void P2_AntReport(void)
{
    static struct { float lo, hi, swr, f, a, b; } r[14];
    int n = 0, done = 0;
    w_open("Antenna report", NULL, 0, "SCAN");
    for (int i = 0; n < 14 && GetUpper(i); i++)
        if (GetLower(i) >= 1000000 && GetUpper(i) > GetLower(i) && GetUpper(i) <= CFG_GetParam(CFG_PARAM_BAND_FMAX))
        {
            r[n].lo = GetLower(i) / 1e6f;
            r[n++].hi = GetUpper(i) / 1e6f;
        }
    for (int ev = EV_ACT; ev != EV_EXIT; ev = w_poll())
    {
        if (ev != EV_ACT)
            continue;
        done = 0;
        for (int k = 0; k <= n; k++)
        {
            w_frame();
            static const int x[4] = {12, 130, 210, 320};
            static const char *const h[4] = {"Band, MHz", "SWR", "at MHz", "SWR < 2"};
            for (int c = 0; c < 4; c++)
                say(x[c], 47, UI_SUB, "%s", h[c]);
            for (int i = 0; i < n; i++)
            {
                const int y = 62 + i * 15;
                say(x[0], y, UI_TXT, "%.*f - %.*f", r[i].hi < 100 ? 2 : 0, r[i].lo, r[i].hi < 100 ? 2 : 0, r[i].hi);
                if (i >= done)
                    continue;
                say(x[1], y, swr_col(r[i].swr), r[i].swr > 50 ? "> 50" : "%.2f", r[i].swr);
                say(x[2], y, UI_TXT, "%.3f", r[i].f);
                if (r[i].swr >= 2)
                    say(x[3], y, UI_SUB, "-");
                else // < and >: the band width goes on outside of the scan
                    say(x[3], y, UI_TXT, "%s%.3f - %s%.3f", r[i].a < 0 ? "<" : "", fabsf(r[i].a), r[i].b < 0 ? ">" : "", fabsf(r[i].b));
            }
            UI_End();
            if (k == n)
                break;
            // half a band more on both sides
            const double w = r[k].hi - r[k].lo;
            double a = r[k].lo - w / 2, b = r[k].hi + w / 2;
            f_ok(&a, &b);
            const int m = 61;
            if (!scan_z(a, b, m, s_z))
                break;
            int best = -1;
            for (int i = 0; i < m; i++)
            {
                s_y[i] = swr_of(s_z[i]);
                const double f = a + (b - a) * i / (m - 1);
                if (f >= r[k].lo - 1e-3 && f <= r[k].hi + 1e-3 && (best < 0 || s_y[i] < s_y[best]))
                    best = i;
            }
            r[k].swr = s_y[best];
            r[k].f = a + (b - a) * best / (m - 1);
            const float i1 = cross(s_y, m, best, -1, 2), i2 = cross(s_y, m, best, 1, 2);
            r[k].a = i1 < 0 ? -a : a + (b - a) * i1 / (m - 1);
            r[k].b = i2 < 0 ? -b : a + (b - a) * i2 / (m - 1);
            done = k + 1;
        }
    }
    w_close();
}

void P2_DipoleTrim(void)
{
    static double ft = 14.2, len = 10.0;
    const FLD f[] = {F_ONE("Target, MHz", &ft, CFG_PARAM_P2_DIPOLE), {"Wire now, m (both arms)", &len, 0.05, 500, 3}};
    int st = 0; // 1: result, 2: nothing found
    double fr = 0;
    float swr = 0;
    W_OPEN("Dipole trim", f, "MEASURE");
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        if (ev == EV_NONE)
            continue;
        f_ok(&ft, NULL);
        if (ev == EV_ACT)
        {
            double a = ft * 0.7, b = ft * 1.4;
            st = 0;
            for (int pass = 0; pass < 2; pass++)
            { // wide, then +-3 % around the minimum
                f_ok(&a, &b);
                const int n = 141;
                if (!scan_z(a, b, n, s_z))
                    break;
                int m = 0;
                for (int i = 0; i < n; i++)
                    if (swr_of(s_z[i]) < swr_of(s_z[m]))
                        m = i;
                swr = swr_of(s_z[m]);
                fr = a + (b - a) * m / (n - 1);
                st = (swr > 6 || (pass == 0 && (m < 2 || m > n - 3))) ? 2 : 1;
                if (st == 2)
                    break;
                a = fr * 0.97;
                b = fr * 1.03;
            }
        }
        else if (ev == EV_FLD)
            st = st == 1 ? 1 : 0; // the other target: the same resonance
        w_frame();
        if (st == 0)
            row(1, NULL, UI_SUB, "Connect the antenna and touch MEASURE");
        else if (st == 2)
            row(1, NULL, UI_WARN, "No resonance between %.2f and %.2f MHz", ft * 0.7, ft * 1.4);
        else
        {
            char s[48];
            const double d = len * (fr / ft - 1); // resonance too high: the wire is too short
            row(0, "Resonance (lowest SWR)", UI_TXT, "%.3f MHz, SWR %.2f", fr, (double)swr);
            row(1, "Wire needed", UI_TXT, "%.3f m", len + d);
            snprintf(s, sizeof s, fabs(d) < 0.003 ? "Length is right" : (d < 0 ? "CUT %.1f cm on each arm" : "ADD %.1f cm to each arm"), fabs(d) * 50);
            big(166, s, fabs(d) < 0.003 ? UI_GOOD : UI_ACC);
            say(16, 214, UI_SUB, "Vertical with radials: change the radiator by %.1f cm.", fabs(d) * 100);
            say(16, 232, UI_SUB, "Cut in small steps and measure again: height and ground change the result.");
        }
        UI_End();
    }
    w_close();
}

static double cfg_vf(void) { return CFG_GetParam(CFG_PARAM_TDR_VF); }

void P2_Feedpoint(void)
{
    static double fq = 14.2, len = 10, vf, loss = 17;
    if (vf == 0)
        vf = cfg_vf();
    const FLD f[] = {F_ONE("MHz", &fq, CFG_PARAM_P2_FEED), {"Cable, m", &len, 0, 1000, 2}, {"Vf, %", &vf, 10, 100, 1}, {"dB/100m 100MHz", &loss, 0, 200, 1}};
    W_OPEN("Feedpoint Z", f, NULL);
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        char s[40];
        f_ok(&fq, NULL);
        const float complex zm = z_at(fq);
        const double db = loss * sqrt(fq / 100) * len / 100;
        const float complex t = ctanhf((float)(db / 8.686) + (float)fmod(2 * PId * fq * 1e6 * len / (C0 * vf / 100), PId) * I);
        const float z0 = (float)r0();
        const float complex za = z0 * (zm - z0 * t) / (z0 - zm * t);
        w_frame();
        z_txt(s, sizeof s, zm);
        row(0, "At the analyzer", UI_TXT, "%s", s);
        row(1, "", swr_col(swr_of(zm)), "SWR %.2f", (double)swr_of(zm));
        z_txt(s, sizeof s, za);
        row(3, "At the antenna", UI_ACC, "%s", s);
        const float g = cabsf(OSL_GFromZ(za, z0));
        if (g > 1.02f)
            row(4, "", UI_WARN, "impossible: check the length and the loss");
        else
            row(4, "", swr_col(swr_of(za)), "SWR %.2f", (double)swr_of(za));
        row(6, "Cable loss (matched)", UI_TXT, "%.2f dB", db);
        UI_End();
    }
    w_close();
}

void P2_Unun(void)
{
    static double rl = 450, a = 1, b = 41;
    const FLD f[] = {{"Load, Ohm", &rl, 1, 100000, 0}, F_RANGE(&a, &b, CFG_PARAM_P2_UNUN)};
    const int n = 141;
    int ok = 0;
    W_OPEN("Unun / balun", f, "SCAN");
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        if (ev == EV_NONE)
            continue;
        f_ok(&a, &b);
        if (ev == EV_ACT)
            ok = scan_z(a, b, n, s_z);
        else if (ev > EV_FLD && ev != EV_CUR)
            ok = 0;
        w_frame();
        if (!ok)
            row(1, NULL, UI_SUB, "Load resistor at the output, input to S1, SCAN");
        else
        {
            int m = 0;
            for (int i = 0; i < n; i++)
            {
                s_y[i] = fminf(swr_of(s_z[i]), 10);
                if (s_y[i] < s_y[m])
                    m = i;
            }
            const int c = s_cur < 0 ? m : s_cur;
            const float i1 = cross(s_y, n, m, -1, 2), i2 = cross(s_y, n, m, 1, 2);
            const double df = (b - a) / (n - 1);
            say(12, 94, UI_TXT, "%.2f MHz: ratio %.1f : 1, SWR %.2f", a + c * df, rl / (double)cabsf(s_z[c]), (double)swr_of(s_z[c]));
            if (s_y[m] >= 2)
                say(12, 110, UI_WARN, "SWR above 2 everywhere");
            else
                say(12, 110, UI_GOOD, "SWR < 2: %s%.2f ... %s%.2f MHz", i1 < 0 ? "< " : "", i1 < 0 ? a : a + i1 * df, i2 < 0 ? "> " : "", i2 < 0 ? b : a + i2 * df);
            plot(s_y, n, a, b, 1, 3, 0, " MHz");
        }
        UI_End();
    }
    w_close();
}

void P2_RfLevel(void)
{
    static double fq = 14.2, bw = 0;
    static const char *const wo[3] = {"6 kHz", "750 Hz", "94 Hz"};
    const FLD f[] = {F_ONE("Frequency, MHz", &fq, CFG_PARAM_P2_LEVEL), {"Bandwidth", &bw, 0, 2, 0, wo, 3}};
    float mx = -200;
    double off = 0; // Hz; the narrow bands follow the signal, the entry has steps of 1 kHz
    W_OPEN("RF level", f, "RESET");
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        char s[32];
        f_ok(&fq, NULL);
        if (ev >= EV_ACT)
            mx = -200;
        if (bw == 0 || ev == EV_FLD)
            off = 0;
        if (bw && off == 0)
        {
            const double lo = rx_take((uint32_t)(fq * 1e6 + 0.5)), i = rx_freq(), d = lo + i - fq * 1e6;
            if (i != 0 && fabs(d) < 1000)
                off = d;
        }
        rx_take((uint32_t)(fq * 1e6 + off + 0.5));
        if (ev >= EV_ACT) // the first block after a touch does not count
            rx_take((uint32_t)(fq * 1e6 + off + 0.5));
        const float d = DBM(rx_amp(8 << (3 * (int)bw)));
        mx = fmaxf(mx, d);
        w_frame();
        snprintf(s, sizeof s, "%.1f dBm", (double)d);
        big(96, s, UI_ACC);
        row(2, "Voltage (50 Ohm)", UI_TXT, "%.3f mV", 223.6 * pow(10, d / 20));
        if (bw)
            say(300, 148, UI_SUB, "at %.5f MHz", fq + off / 1e6);
        row(3, "Highest since RESET", UI_TXT, "%.1f dBm", (double)mx);
        // bar -80 .. +10 dBm
        UI_Box(16, 206, 448, 22, UI_TILE, UI_EDGE, 1);
        const float r = (d + 80) / 90, rm = (mx + 80) / 90;
        const int w = (int)(444 * (r < 0 ? 0 : (r > 1 ? 1 : r))), xm = (int)(443 * (rm < 0 ? 0 : (rm > 1 ? 1 : rm)));
        if (w > 0)
            LCD_FillRect(LCD_MakePoint(18, 208), LCD_MakePoint(17 + w, 225), d > 0 ? UI_WARN : (d > -20 ? UI_ACC : UI_GOOD));
        LCD_VLine(LCD_MakePoint(18 + xm, 207), 20, UI_TXT);
        for (int k = -80; k <= 10; k += 10)
        {
            snprintf(s, sizeof s, "%d", k);
            UI_TextC(FONT_FRAN, 18 + (k + 80) * 444 / 90 - 20, 232, 40, 16, s, UI_SUB);
        }
        UI_End();
        Sleep(30);
    }
    w_close();
}

void P2_FreqMeter(void)
{
    static double fq = 14.2;
    static float y[NP];
    const FLD f[] = {F_ONE("About, MHz (+-10 kHz)", &fq, CFG_PARAM_P2_METER)};
    int n = 0, lost = 1;
    double ref = 0, avg = 0;
    uint32_t t0 = HAL_GetTick(), last = 0;
    W_OPEN("Frequency meter", f, "ZERO");
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        char s[48];
        f_ok(&fq, NULL);
        const double lo = rx_take((uint32_t)(fq * 1e6 + 0.5)), i = rx_freq(), v = lo + i;
        const int jump = lost || fabs(v - avg) > 20;
        lost = i == 0;
        if (!lost)
        {
            avg = jump ? v : avg + (v - avg) * 0.2;
            if (ev == EV_ACT || ev == EV_FLD || ref == 0)
            {
                ref = avg;
                n = 0;
                t0 = HAL_GetTick();
            }
            if (n == 0 || HAL_GetTick() - last >= 1000)
            { // a point per second, the last 200
                last = HAL_GetTick();
                if (n == NP)
                    memmove(y, y + 1, (NP - 1) * sizeof *y);
                y[n == NP ? n - 1 : n++] = (float)(avg - ref);
            }
        }
        w_frame();
        if (lost)
            big(92, "No signal", UI_WARN);
        else
        {
            const uint32_t hz = (uint32_t)avg;
            snprintf(s, sizeof s, "%lu.%03lu.%03lu.%lu Hz", (unsigned long)(hz / 1000000), (unsigned long)(hz / 1000 % 1000), (unsigned long)(hz % 1000), (unsigned long)((avg - hz) * 10));
            UI_Text(FONT_FRANBIG, 12, 92, s, UI_ACC);
            say(320, 94, UI_TXT, "drift %+.1f Hz", avg - ref);
            say(320, 110, UI_SUB, "in %lu s", (unsigned long)((HAL_GetTick() - t0) / 1000));
        }
        if (n > 1)
        {
            plot(y, n, 0, n - 1, -1, 1, 0, " s");
            s_gn = 0; // no cursor here
        }
        UI_End();
    }
    w_close();
}

void P2_Harmonics(void)
{
    static double fq = 7.1;
    const FLD f[] = {F_ONE("Signal, MHz (+-10 kHz)", &fq, CFG_PARAM_P2_HARM)};
    W_OPEN("Harmonics", f, NULL);
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        float d[5];
        f_ok(&fq, NULL);
        const double lo = rx_take((uint32_t)(fq * 1e6 + 0.5)), i = rx_freq();
        const uint32_t f1 = (uint32_t)(lo + i + 0.5);
        int n = 0, over = 0;
        for (int k = 0; k < NRX; k++)
            over |= abs(RXS(k)) > 32000;
        while (i != 0 && n < 5 && (n + 1) * (double)f1 <= CFG_GetParam(CFG_PARAM_BAND_FMAX))
        {
            rx_take((n + 1) * f1);
            d[n++] = DBM(rx_amp(512)); // 94 Hz: the frequency is known
        }
        w_frame();
        if (i == 0)
            big(130, "No signal", UI_WARN);
        for (int k = 0; k < n; k++)
        {
            const int y = 98 + k * 26;
            say(12, y, UI_SUB, "%d f", k + 1);
            say(44, y, UI_TXT, "%.3f MHz", (k + 1) * (double)f1 / 1e6);
            say(150, y, UI_TXT, "%.0f dBm", (double)d[k]);
            if (k)
                say(220, y, UI_ACC, "%.0f dBc", (double)(d[k] - d[0]));
            int w = (int)((d[k] - d[0] + 60) * 170 / 60);
            w = w < 1 ? 1 : (w > 180 ? 180 : w);
            LCD_FillRect(LCD_MakePoint(290, y + 1), LCD_MakePoint(289 + w, y + 14), k ? UI_BTN_ICO : UI_ACC);
        }
        say(12, 232, UI_WARN, "Transmitter: only through an attenuator, below 0 dBm at S1.");
        say(12, 250, UI_SUB, "The noise of the analyzer limits the range at the bottom.");
        if (over)
            say(390, 250, UI_WARN, "OVERLOAD");
        UI_End();
    }
    w_close();
}

void P2_SweepGen(void)
{
    static double a = 14, b = 14.4, t = 1, p = 3;
    static const char *const po[4] = {"2 mA", "4 mA", "6 mA", "8 mA"};
    const FLD f[] = {F_RANGE(&a, &b, CFG_PARAM_P2_SWEEP), {"Time, s", &t, 0.1, 600, 1}, {"Level", &p, 0, 3, 0, po, 4}};
    int run = 0;
    uint32_t t0 = 0, last = 0;
    W_OPEN("Sweep generator", f, "START");
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        if (ev == EV_ACT)
        {
            run = !run;
            t0 = HAL_GetTick();
            GEN_SetMeasurementFreq(0);
        }
        f_ok(&a, &b);
        CLK2_drive = (uint8_t)p;
        const double x = run ? fmod((HAL_GetTick() - t0) / 1000.0, t) / t : 0;
        if (run)
        {
            GEN_SetClk2Freq((uint32_t)((a + (b - a) * x) * 1e6));
            HS_SetPower(2, CLK2_drive, 1);
        }
        if (ev == EV_NONE && (!run || HAL_GetTick() - last < 150))
            continue;
        last = HAL_GetTick();
        char s[32];
        s_act = run ? "STOP" : "START";
        w_frame();
        snprintf(s, sizeof s, "%.3f MHz", a + (b - a) * x);
        big(110, run ? s : "Output off", run ? UI_ACC : UI_SUB);
        UI_Box(16, 156, 448, 16, UI_TILE, UI_EDGE, 1);
        LCD_FillRect(LCD_MakePoint(18 + (int)(436 * x), 158), LCD_MakePoint(25 + (int)(436 * x), 169), run ? UI_ACC : UI_SUB);
        say(16, 190, UI_SUB, "Output S2, square wave, sawtooth sweep: fast back to the start.");
        say(16, 208, UI_SUB, "One frequency step takes a few ms.");
        UI_End();
    }
    w_close();
}

void P2_TimeLog(void)
{
    static double fq = 14.2, iv = 1, what = 0, sd = 0;
    static const char *const wo[4] = {"SWR", "R, Ohm", "X, Ohm", "dBm"}, *const so[2] = {"OFF", "ON"};
    static float y[NP];
    const FLD f[] = {F_ONE("MHz", &fq, CFG_PARAM_P2_LOG), {"Every, s", &iv, 1, 3600, 0}, {"Value", &what, 0, 3, 0, wo, 4}, {"SD card", &sd, 0, 1, 0, so, 2}};
    int n = 0, run = 0;
    uint32_t t0 = 0, next = 0;
    W_OPEN("Time log", f, "START");
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        const uint32_t now = HAL_GetTick();
        f_ok(&fq, NULL);
        if (ev == EV_ACT)
        {
            run = !run;
            if (run)
            {
                n = 0;
                t0 = next = now;
            }
        }
        else if (ev == EV_FLD || ev == EV_FLD + 1 || ev == EV_FLD + 2)
            n = run = 0; // another quantity: a new graph
        const int due = run && (int32_t)(now - next) >= 0;
        if (ev == EV_NONE && !due)
            continue;
        if (due)
        {
            next += (uint32_t)(iv * 1000);
            if ((int32_t)(now - next) >= 0) // a message or a number entry was open
                next = now + (uint32_t)(iv * 1000);
            float v;
            if (what == 3)
            {
                rx_take((uint32_t)(fq * 1e6 + 0.5));
                v = DBM(rx_amp(8));
            }
            else
            {
                const float complex z = z_at(fq);
                v = what == 0 ? swr_of(z) : (what == 1 ? crealf(z) : cimagf(z));
                GEN_SetMeasurementFreq(0);
            }
            if (n == NP)
                memmove(y, y + 1, (NP - 1) * sizeof *y);
            y[n == NP ? n - 1 : n++] = v;
            if (sd)
            { // one line per value, the file is closed at once: safe when the power goes
                char path[48], l[64];
                FIL fo = {0};
                UINT bw;
                snprintf(path, sizeof path, "%s/timelog.csv", g_aa_dir);
                const int len = snprintf(l, sizeof l, "%lu;%.3f;%s;%.3f\r\n", (unsigned long)((now - t0) / 1000), fq, wo[(int)what], (double)v);
                f_mkdir(g_aa_dir);
                FRESULT r = f_open(&fo, path, FA_OPEN_ALWAYS | FA_WRITE);
                if (r == FR_OK)
                {
                    r = f_lseek(&fo, f_size(&fo));
                    if (r == FR_OK)
                        r = f_write(&fo, l, len, &bw);
                    const FRESULT c = f_close(&fo);
                    if (r == FR_OK)
                        r = bw == (UINT)len ? c : FR_DENIED;
                }
                if (r != FR_OK)
                {
                    sd = 0;
                    WARNINGF("Log not saved", "Writing %s failed\n(error %d). The log goes on without the SD card.", path, (int)r);
                }
            }
        }
        s_act = run ? "STOP" : "START";
        w_frame();
        if (n)
        {
            float lo = y[0], hi = y[0];
            for (int i = 1; i < n; i++)
            {
                lo = fminf(lo, y[i]);
                hi = fmaxf(hi, y[i]);
            }
            say(12, 94, UI_ACC, "%s  %.2f", wo[(int)what], (double)y[n - 1]);
            say(170, 94, UI_TXT, "min %.2f   max %.2f", (double)lo, (double)hi);
            if (sd)
                say(12, 110, UI_SUB, "%s/timelog.csv", g_aa_dir);
            if (s_cur >= 0 && s_cur < n)
                say(300, 110, UI_TXT, "%d s ago: %.2f", (int)((n - 1 - s_cur) * iv), (double)y[s_cur]);
        }
        if (n > 1)
            plot(y, n, -(n - 1) * iv, 0, y[0] - 0.1f, y[0] + 0.1f, 0, " s");
        UI_End();
    }
    w_close();
}

//==============================================================================
//                             2. Cables and lines
//==============================================================================
// CABLE LOSS and CABLE Z0: the same two scans (far end open, then shorted).
// tanh(gamma l) = sqrt(Zshort / Zopen), Z0 = sqrt(Zshort Zopen): exact for any Z0
static void cable_two(int loss)
{
    static double a = 1, b = 101, len = 10;
    static int have; // 1: open, 2: both
    static double ha, hb;
    const FLD f[] = {F_RANGE(&a, &b, CFG_PARAM_P2_CABLE), {"Length, m", &len, 0.1, 1000, 2}};
    const int n = 101;
    static float y[NP];
    W_OPEN(loss ? "Cable loss" : "Cable Z0", f, "");
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        if (ev == EV_NONE)
            continue;
        f_ok(&a, &b);
        if (a != ha || b != hb)
            have = 0;
        if (ev == EV_ACT)
        {
            const int second = have == 1;
            have = 0;
            if (scan_z(a, b, n, second ? s_z2 : s_z))
                have = second ? 2 : 1;
            ha = a;
            hb = b;
        }
        s_act = have == 1 ? "SHORT" : "OPEN";
        w_frame();
        if (have < 2)
        {
            row(0, "Step 1", have ? UI_GOOD : UI_TXT, have ? "done" : "far end open, touch OPEN");
            row(1, "Step 2", have ? UI_TXT : UI_SUB, "far end shorted, touch SHORT");
            UI_End();
            continue;
        }
        float t[NP];
        for (int i = 0; i < n; i++)
        {
            const float complex q = csqrtf(loss ? s_z2[i] / s_z[i] : s_z2[i] * s_z[i]);
            t[i] = loss ? 4.343f * fabsf(logf(cabsf((1 + q) / (1 - q)))) : cabsf(q);
        }
        for (int i = 0; i < n; i++)
        { // near the resonances the values jump: median of 7
            const int j = i < 3 ? 0 : (i > n - 4 ? n - 7 : i - 3);
            y[i] = median(&t[j], 7);
        }
        const int c = s_cur < 0 ? n - 1 : s_cur;
        const double fc = a + (b - a) * c / (n - 1);
        if (loss)
        {
            say(12, 94, UI_ACC, "%.1f MHz: %.2f dB", fc, (double)y[c]);
            say(200, 94, UI_TXT, "%.1f dB / 100 m", y[c] / len * 100);
            say(12, 110, UI_SUB, "One way loss of the matched cable");
            plot(y, n, a, b, 0, 0.5f, 0, " MHz");
        }
        else
        {
            const float z0 = median(t, n);
            say(12, 94, UI_ACC, "Z0 = %.1f Ohm", (double)z0);
            say(200, 94, UI_TXT, "%.1f MHz: %.1f Ohm", fc, (double)y[c]);
            say(12, 110, UI_SUB, "Median of the whole range");
            plot(y, n, a, b, z0 * 0.9f, z0 * 1.1f, 0, " MHz");
        }
        UI_End();
    }
    w_close();
}
void P2_CableLoss(void) { cable_two(1); }
void P2_CableZ0(void) { cable_two(0); }

void P2_CableVf(void)
{
    static double len = 10;
    const FLD f[] = {{"Length, m", &len, 0.2, 1000, 3}, {"USE FOR TDR"}};
    double vf = 0, dl = 0;
    int st = 0; // 1: result, 2: no reflection, 3: stored
    W_OPEN("Cable Vf", f, "MEASURE");
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        if (ev == EV_NONE)
            continue;
        if (ev == EV_FLD)
            st = 0;
        if (ev == EV_FLD + 1 && (st == 1 || st == 3) && vf < 100.5)
        {
            CFG_SetParam(CFG_PARAM_TDR_VF, (uint32_t)(vf + 0.5));
            CFG_Flush();
            st = 3;
        }
        if (ev == EV_ACT)
        { // phase of the reflection against frequency: slope = 4 pi l / (Vf c)
            const int n = NP;
            const double a = 1;
            double step = C0 / (16 * len) / 1e6; // 90 degrees per point at Vf = 0.5
            const double top = fmin(fmax_mhz(), 150);
            step = fmin(step, (top - a) / (n - 1));
            st = 0;
            if (scan_z(a, a + step * (n - 1), n, s_z))
            {
                double p = 0, sx = 0, sy = 0, sxx = 0, sxy = 0, rho = 0;
                float complex g0 = 1;
                for (int i = 0; i < n; i++)
                {
                    const float complex g = OSL_GFromZ(s_z[i], 50);
                    p += i ? cargf(g * conjf(g0)) : 0;
                    g0 = g;
                    rho += cabsf(g) / n;
                    sx += i;
                    sy += p;
                    sxx += (double)i * i;
                    sxy += i * p;
                }
                const double k = (n * sxy - sx * sy) / (n * sxx - sx * sx) / (step * 1e6); // rad / Hz
                dl = -k / (4 * PId);                                                      // s, one way
                vf = 100 * len / (C0 * dl);
                st = rho > 0.2 && vf > 10 && vf < 110 ? 1 : 2;
            }
        }
        w_frame();
        if (st == 0)
        {
            row(0, NULL, UI_SUB, "Far end open or shorted, nothing connected");
            row(1, NULL, UI_SUB, "Type the exact length, then MEASURE");
        }
        else if (st == 2)
            row(1, NULL, UI_WARN, "No result: check the cable and its length");
        else
        {
            char s[32];
            snprintf(s, sizeof s, "Vf = %.1f %%", vf);
            big(104, s, UI_ACC);
            row(3, "Delay", UI_TXT, "%.2f ns", dl * 1e9);
            row(4, "Electrical length", UI_TXT, "%.3f m", dl * C0);
            if (st == 3)
                row(6, "", UI_GOOD, "Stored as Vf of the TDR (%lu %%)", (unsigned long)CFG_GetParam(CFG_PARAM_TDR_VF));
        }
        UI_End();
    }
    w_close();
}

void P2_StubCut(void)
{
    static double fq = 14.2, type = 0, end = 0, vf;
    static const char *const ty[2] = {"1/4 wave", "1/2 wave"}, *const en[2] = {"OPEN", "SHORT"};
    if (vf == 0)
        vf = cfg_vf();
    const FLD f[] = {F_ONE("MHz", &fq, CFG_PARAM_P2_CUT), {"Stub", &type, 0, 1, 0, ty, 2}, {"Far end", &end, 0, 1, 0, en, 2}, {"Vf, %", &vf, 10, 100, 1}};
    W_OPEN("Stub cut", f, NULL);
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        char s[48];
        f_ok(&fq, NULL);
        const float complex g = OSL_GFromZ(z_at(fq), 50);
        const double want = type ? 180 : 90, wl = C0 * vf / 100 / (fq * 1e6); // m
        double th = (end ? PId - cargf(g) : -cargf(g)) / 2 * 180 / PId;       // degrees, known modulo 180
        th -= 180 * floor((th - want + 90) / 180);
        const double d = (th - want) / 360 * wl;
        w_frame();
        if (cabsf(g) < 0.3f)
            big(110, "No stub connected", UI_WARN);
        else
        {
            const int ok = fabs(th - want) < 0.5;
            snprintf(s, sizeof s, ok ? "READY" : (d > 0 ? "CUT %.1f cm" : "TOO SHORT: %.1f cm"), fabs(d) * 100);
            big(100, s, ok ? UI_GOOD : (d > 0 ? UI_ACC : UI_WARN));
            row(2, "Works now at", UI_TXT, "%.3f MHz", fq * want / th);
            row(3, "Length now", UI_TXT, "%.3f m (%.1f deg)", th / 360 * wl, th);
            row(4, "Length wanted", UI_TXT, "%.3f m", want / 360 * wl);
            say(16, 218, UI_SUB, "Start less than 1/4 wave too long: every 1/2 wave looks the same.");
            say(16, 236, UI_SUB, "Cut only a part of the value, then measure again.");
        }
        UI_End();
        Sleep(50);
    }
    w_close();
}

void P2_StubMatch(void)
{
    static double fq = 14.2, vf;
    if (vf == 0)
        vf = cfg_vf();
    const FLD f[] = {F_ONE("MHz", &fq, CFG_PARAM_P2_MATCH), {"Vf of the cable, %", &vf, 10, 100, 1}};
    W_OPEN("Stub match", f, NULL);
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        char s[40];
        f_ok(&fq, NULL);
        const float complex z = z_at(fq), g = OSL_GFromZ(z, 50);
        const double rho = cabsf(g), wl = C0 * vf / 100 / (fq * 1e6);
        w_frame();
        z_txt(s, sizeof s, z);
        say(16, 96, UI_TXT, "Load %s Ohm, SWR %.2f", s, (double)swr_of(z));
        if (rho < 0.05)
            big(140, "Already matched", UI_GOOD);
        else if (rho > 0.98)
            big(140, "No load", UI_WARN);
        else
        {
            static const int x[4] = {16, 60, 210, 340};
            say(x[1], 122, UI_SUB, "Distance from load");
            say(x[2], 122, UI_SUB, "Open stub");
            say(x[3], 122, UI_SUB, "Shorted stub");
            for (int k = 0; k < 2; k++)
            { // y = 1 + jb where the angle of the reflection has cos = -rho
                const double ph = (k ? -1 : 1) * acos(-rho), b = -2 * rho * sin(ph) / (1 - rho * rho);
                double d = (cargf(g) - ph) / 2, lo = atan(-b), ls = atan(1 / b);
                d -= PId * floor(d / PId);
                lo -= PId * floor(lo / PId);
                ls -= PId * floor(ls / PId);
                const int y = 144 + k * 24;
                say(x[0], y, UI_SUB, "%d", k + 1);
                say(x[1], y, UI_ACC, "%.3f m", d / (2 * PId) * wl);
                say(x[2], y, UI_TXT, "%.3f m", lo / (2 * PId) * wl);
                say(x[3], y, UI_TXT, "%.3f m", ls / (2 * PId) * wl);
            }
        }
        say(16, 204, UI_SUB, "Measure at the load (short lead). Line and stub: 50 Ohm cable, the stub");
        say(16, 220, UI_SUB, "in parallel (T piece). Take one row and one of the two stubs.");
        UI_End();
        Sleep(50);
    }
    w_close();
}

//==============================================================================
//                           3. Filters and parts
//==============================================================================
void P2_Filter(void)
{
    static double a = 1, b = 41;
    const FLD f[] = {F_RANGE(&a, &b, CFG_PARAM_P2_FILTER)};
    static float y[NP];
    int ok = 0;
    if (!OSL_IsTXCorrLoaded())
        OSL_LoadTXCorr();
    if (!OSL_IsTXCorrLoaded())
    {
        WARNING_HOME("No S21 calibration file!", "Please run the S21 (TX) calibration first.");
        return;
    }
    W_OPEN("Filter", f, "SCAN");
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        if (ev == EV_NONE)
            continue;
        f_ok(&a, &b);
        const double df = (b - a) / (NP - 1);
        if (ev == EV_ACT)
        {
            CLK2_drive = 0; // as in the calibration
            s21_db(a);
            for (ok = 0; ok < NP && !scan_stop(ok, NP); ok++)
                y[ok] = s21_db(a + ok * df);
            ok = ok == NP;
            GEN_SetMeasurementFreq(0);
        }
        else if (ev != EV_CUR)
            ok = 0;
        w_frame();
        if (!ok)
            row(1, NULL, UI_SUB, "Filter between S2 and S1, then SCAN");
        else
        {
            int m = 0;
            for (int i = 0; i < NP; i++)
                if (y[i] > y[m])
                    m = i;
            const float l3 = cross(y, NP, m, -1, y[m] - 3), r3 = cross(y, NP, m, 1, y[m] - 3);
            const float l30 = cross(y, NP, m, -1, y[m] - 30), r30 = cross(y, NP, m, 1, y[m] - 30);
            const double fl = a + l3 * df, fr = a + r3 * df;
            if (l3 < 0 && r3 < 0)
                say(12, 94, UI_TXT, "No -3 dB point in this range, loss %.1f dB", (double)-y[m]);
            else
            {
                // ripple: middle 70 % of the pass band
                const float p0 = l3 < 0 ? 0 : l3, p1 = r3 < 0 ? NP - 1 : r3;
                float mn = y[m];
                for (int i = (int)(p0 + 0.15f * (p1 - p0)) + 1; i < p1 - 0.15f * (p1 - p0); i++)
                    mn = fminf(mn, y[i]);
                if (l3 >= 0 && r3 >= 0)
                    say(12, 94, UI_ACC, "Band-pass %.3f MHz, -3 dB: %.3f ... %.3f = %.3f MHz", (fl + fr) / 2, fl, fr, fr - fl);
                else
                    say(12, 94, UI_ACC, "%s, -3 dB at %.3f MHz", l3 < 0 ? "Low-pass" : "High-pass", l3 < 0 ? fr : fl);
                say(12, 110, UI_TXT, "Loss %.1f dB  ripple %.1f dB", (double)-y[m], (double)(y[m] - mn));
                if (l3 >= 0 && r3 >= 0 && l30 >= 0 && r30 >= 0)
                    say(200, 110, UI_TXT, "30 / 3 dB: %.2f", (double)((r30 - l30) / (r3 - l3)));
                else if ((l3 < 0 ? r30 : l30) >= 0)
                    say(200, 110, UI_TXT, "-30 dB: %.3f MHz", a + (l3 < 0 ? r30 : l30) * df);
            }
            if (s_cur >= 0)
                say(330, 110, UI_SUB, "%.3f: %.1f dB", a + s_cur * df, (double)y[s_cur]);
            plot(y, NP, a, b, -40, 0, 0, " MHz");
        }
        UI_End();
    }
    w_close();
}

void P2_AmpGain(void)
{
    static double a = 1, b = 41, att = 20;
    const FLD f[] = {F_RANGE(&a, &b, CFG_PARAM_P2_AMP), {"Attenuator, dB", &att, 0, 80, 1}};
    enum { N = 81 };
    static float ref[N + 4], y[N + 4]; // the scan at the lowest level, then the 4 levels in the middle
    int st = 0, over = 0;              // 1: reference, 2: amplifier
    W_OPEN("Amp gain", f, "REF");
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        if (ev == EV_NONE)
            continue;
        f_ok(&a, &b);
        if (ev == EV_FLD)
            st = 0;
        if (ev == EV_ACT)
        {
            float *d = st == 0 ? ref : y;
            const int old = st;
            int i;
            over = 0;
            CLK2_drive = 0;
            DSP_MeasureTrack((uint32_t)(a * 1e6), 0, 0, 1);
            for (i = 0; i < N + 4 && !scan_stop(i, N + 4); i++)
            {
                CLK2_drive = i < N ? 0 : (uint8_t)(i - N);
                d[i] = 20 * log10f(DSP_MeasureTrack((uint32_t)((i < N ? a + (b - a) * i / (N - 1) : (a + b) / 2) * 1e6), 0, 0, 4) + 1e-6f);
                over |= dbg_max[0] > 32000 || dbg_min[0] < -32000;
            }
            GEN_SetMeasurementFreq(0);
            st = i < N + 4 ? old : (old == 0 ? 1 : 2);
        }
        s_act = st == 0 ? "REF" : "MEASURE";
        w_frame();
        if (st < 2)
        {
            row(0, "Step 1", st ? UI_GOOD : UI_TXT, st ? "done" : "S2 - attenuator - S1, touch REF");
            row(1, "Step 2", st ? UI_TXT : UI_SUB, "S2 - amplifier - attenuator - S1, MEASURE");
            row(3, NULL, UI_WARN, "Output of the amplifier after the attenuator:");
            row(4, NULL, UI_WARN, "below 0 dBm, or the input can be damaged");
            row(5, NULL, UI_SUB, "Attenuator only in step 2: type its value, else 0");
        }
        else
        {
            float g[N], c[4];
            for (int i = 0; i < N; i++)
                g[i] = y[i] - ref[i] + (float)att;
            for (int i = 0; i < 4; i++)
                c[i] = y[N + i] - ref[N + i] + (float)att;
            const int k = s_cur < 0 ? N / 2 : s_cur;
            say(12, 94, UI_ACC, "%.2f MHz: %.1f dB", a + (b - a) * k / (N - 1), (double)g[k]);
            say(12, 110, UI_TXT, "Drive 2 / 4 / 6 / 8 mA: %.1f  %.1f  %.1f  %.1f dB", (double)c[0], (double)c[1], (double)c[2], (double)c[3]);
            if (over)
                say(200, 94, UI_WARN, "Input overloaded: more attenuation");
            else
                say(200, 94, c[3] < c[0] - 1 ? UI_WARN : UI_GOOD, c[3] < c[0] - 1 ? "Gain falls with the level: saturates" : "Gain does not depend on the level");
            plot(g, N, a, b, g[k] - 1, g[k] + 1, 0, " MHz");
        }
        UI_End();
    }
    w_close();
}

void P2_Coil(void)
{
    static double a = 1, b = 101;
    const FLD f[] = {F_RANGE(&a, &b, CFG_PARAM_P2_COIL)};
    int ok = 0;
    W_OPEN("Coil / choke", f, "SCAN");
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        if (ev == EV_NONE)
            continue;
        f_ok(&a, &b);
        const double df = (b - a) / (NP - 1);
        if (ev == EV_ACT)
            ok = scan_z(a, b, NP, s_z);
        else if (ev != EV_CUR)
            ok = 0;
        w_frame();
        if (!ok)
            row(1, NULL, UI_SUB, "Coil between the contacts of S1, then SCAN");
        else
        {
            int srf = 0;
            for (int i = 0; i < NP; i++)
            {
                s_y[i] = log10f(fmaxf(cabsf(s_z[i]), 1));
                if (!srf && i && cimagf(s_z[i]) < 0 && cimagf(s_z[i - 1]) > 0)
                    srf = i;
            }
            const int c = s_cur < 0 ? 0 : s_cur;
            const double fc = a + c * df, x = cimagf(s_z[c]), r = fmax(crealf(s_z[c]), 0.01);
            say(12, 94, UI_ACC, "%.2f MHz: |Z| %.0f Ohm   R %.1f   X %.1f", fc, (double)cabsf(s_z[c]), r, x);
            if (x > 0)
                say(12, 110, UI_TXT, "L %.3f uH   Q %.0f", x / (2 * PId * fc), x / r);
            else
                say(12, 110, UI_WARN, "capacitive here, C %.1f pF", -1e6 / (2 * PId * fc * x));
            if (srf)
                say(210, 110, UI_TXT, "Self resonance %.2f MHz", a + (srf - 0.5) * df);
            else
                say(210, 110, UI_SUB, "No self resonance in this range");
            plot(s_y, NP, a, b, 1, 3, 1, " MHz");
        }
        UI_End();
    }
    w_close();
}

void P2_Core(void)
{
    static double fq = 1, turns = 10, lw = 10;
    const FLD f[] = {F_ONE("Test, MHz", &fq, CFG_PARAM_P2_CORE), {"Turns", &turns, 1, 500, 0}, {"Wanted L, uH", &lw, 0.01, 100000, 2}};
    W_OPEN("Core", f, NULL);
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        char s[48];
        f_ok(&fq, NULL);
        const float complex z = z_at(fq);
        const double l = cimagf(z) / (2 * PId * fq), al = l * 1000 / (turns * turns); // uH, nH
        w_frame();
        if (l < 0.01 || cabsf(z) > 5000)
            big(110, "No coil connected", UI_WARN);
        else
        {
            const double n = sqrt(lw * 1000 / al);
            snprintf(s, sizeof s, "AL = %.*f nH / n2", al < 100 ? 1 : 0, al);
            big(98, s, UI_ACC);
            row(2, "Measured", UI_TXT, "%.3f uH, Q %.0f", l, cimagf(z) / fmax(crealf(z), 0.01));
            row(3, "Turns for the wanted L", UI_GOOD, "%.0f  (%.2f)", fmax(n, 1), n);
            row(4, "Gives", UI_TXT, "%.3f uH", al * pow(fmax(round(n), 1), 2) / 1000);
            say(16, 232, UI_SUB, "10 turns or more; reactance 20 ... 500 Ohm is the most exact (now %.0f).", (double)cimagf(z));
        }
        UI_End();
        Sleep(50);
    }
    w_close();
}

void P2_XtalSort(void)
{
    enum { MAXQ = 16 };
    static struct { uint32_t fs; float rs, q; } x[MAXQ];
    static int n;
    static double fq, set = 4;
    fq = CFG_GetParam(CFG_PARAM_MEAS_F) / 1e6;
    const FLD f[] = {F_ONE("Expected, MHz", &fq, 0), {"Set of", &set, 2, 10, 0}, {"DELETE LAST"}, {"CLEAR"}};
    W_OPEN("Crystal sort", f, "MEASURE");
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        if (ev == EV_NONE)
            continue;
        if (ev == EV_FLD && (uint32_t)(fq * 1e6 + 0.5) != CFG_GetParam(CFG_PARAM_MEAS_F))
        {
            CFG_SetParam(CFG_PARAM_MEAS_F, (uint32_t)(fq * 1000 + 0.5) * 1000);
            CFG_Flush();
        }
        if (ev == EV_FLD + 2 && n > 0)
            n--;
        if (ev == EV_FLD + 3)
            n = 0;
        if (ev == EV_ACT)
        {
            const int r = n == MAXQ ? 2 : Quartz_One(&x[n].fs, &x[n].rs, &x[n].q);
            if (r == 2)
                WARNING("Table full", "Delete some crystals first.");
            else if (r == 1)
                n++;
            else if (r == 0)
                WARNING("No crystal found", "Check the expected frequency and the contacts.");
        }
        // the set with the smallest spread: neighbours in the sorted order
        int o[MAXQ], best = -1;
        const int k = (int)set;
        for (int i = 0; i < n; i++)
        {
            int j = i;
            for (; j > 0 && x[o[j - 1]].fs > x[i].fs; j--)
                o[j] = o[j - 1];
            o[j] = i;
        }
        for (int i = 0; i + k <= n; i++)
            if (best < 0 || x[o[i + k - 1]].fs - x[o[i]].fs < x[o[best + k - 1]].fs - x[o[best]].fs)
                best = i;
        w_frame();
        if (n == 0)
            row(1, NULL, UI_SUB, "Insert the first crystal, then MEASURE");
        for (int c = 0; c < 2 && n > c * 8; c++)
            say(12 + c * 236, 94, UI_SUB, "No   Fs, kHz         Rs         Q");
        for (int i = 0; i < n; i++)
        {
            LCDColor col = UI_TXT;
            for (int j = best; best >= 0 && j < best + k; j++)
                if (o[j] == i)
                    col = UI_GOOD;
            const int xx = 12 + (i / 8) * 236, y = 112 + (i % 8) * 16;
            say(xx, y, col, "%d", i + 1);
            say(xx + 28, y, col, "%.3f", x[i].fs / 1000.0);
            say(xx + 112, y, col, "%.1f", (double)x[i].rs);
            say(xx + 164, y, col, "%.0f", (double)x[i].q);
        }
        if (best >= 0)
            say(12, 250, UI_GOOD, "Green: best %d, spread %lu Hz", k, (unsigned long)(x[o[best + k - 1]].fs - x[o[best]].fs));
        UI_End();
    }
    w_close();
}
