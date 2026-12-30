/*
 *   CALCULATOR: a menu of calculators, each a window with fields and results.
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

#include "wframe.h"
#include "page3.h"

extern uint32_t KeyboardWindow(char *buffer, uint32_t max_len, const char *header_text);

static double sq(double x) { return x * x; }

// Runs a window without an action: the last argument draws the results after every change
#define CALC(title, f, ...)                               \
    W_OPEN(title, f, NULL);                               \
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())   \
        if (ev != EV_NONE)                                \
        {                                                 \
            w_frame();                                    \
            __VA_ARGS__;                                  \
            UI_End();                                     \
        }                                                 \
    w_close();

static double s_fq = 14.2; // MHz, common to the calculators

static void antenna(void)
{
    static double vf = 95;
    const FLD f[] = {F_ONE("MHz", &s_fq, 0), {"Wire factor, %", &vf, 50, 100, 1}};
    CALC("Antenna lengths", f, {
        const double w = C0 / (s_fq * 1e6), k = w * vf / 100;
        row(0, "Wavelength", UI_TXT, "%.3f m", w);
        row(1, "Dipole", UI_ACC, "%.3f m = 2 x %.3f m", k / 2, k / 4);
        row(2, "Vertical, radials", UI_TXT, "%.3f m", k / 4);
        row(3, "5/8 wave vertical", UI_TXT, "%.3f m", k * 5 / 8);
        row(4, "End fed half wave", UI_TXT, "%.3f m", k / 2);
        row(5, "Loop, whole wire", UI_TXT, "%.3f m, side %.3f m", w * 1.02, w * 1.02 / 4);
        say(16, 246, UI_SUB, "Bare wire about 95 %%, insulated 91 ... 93 %%. Cut longer, then trim.");
    })
}

static void power(void)
{
    static double w = 5, dbm = 37, z = 50;
    const FLD f[] = {{"Power, W", &w, 1e-12, 1e5, 4}, {"or dBm", &dbm, -120, 80, 2}, {"Impedance, Ohm", &z, 1, 10000, 0}};
    W_OPEN("Power and voltage", f, NULL);
    for (int ev = EV_FLD; ev != EV_EXIT; ev = w_poll())
    {
        if (ev == EV_NONE)
            continue;
        if (ev == EV_FLD)
            dbm = 10 * log10(w * 1000);
        else if (ev == EV_FLD + 1)
            w = pow(10, dbm / 10) / 1000;
        const double u = sqrt(w * z), s = 9 + (dbm + 73) / 6;
        w_frame();
        row(0, "Power", UI_ACC, "%.4g W = %.2f dBm", w, dbm);
        row(1, "Voltage", UI_TXT, "%.4g V rms", u);
        row(2, "", UI_TXT, "%.4g V peak, %.4g V peak to peak", u * M_SQRT2, 2 * u * M_SQRT2);
        row(3, "Current", UI_TXT, "%.4g A rms", u / z);
        row(4, "S meter below 30 MHz", UI_TXT, s <= 9 ? "S%.1f" : "S9 + %.0f dB", s <= 9 ? fmax(s, 0) : (s - 9) * 6);
        row(5, "S meter above 30 MHz", UI_TXT, s + 20 / 6. <= 9 ? "S%.1f" : "S9 + %.0f dB", s + 20 / 6. <= 9 ? fmax(s + 20 / 6., 0) : (s + 20 / 6. - 9) * 6);
        UI_End();
    }
    w_close();
}

static void swr(void)
{
    static double pf = 100, pr = 4;
    const FLD f[] = {{"Forward, W", &pf, 0.001, 1e5, 3}, {"Reflected, W", &pr, 0, 1e5, 3}};
    CALC("SWR and power", f, {
        const double g = sqrt(pr / pf);
        if (g >= 1)
            row(1, NULL, UI_WARN, "Reflected power must be smaller than forward power");
        else
        {
            row(0, "SWR", UI_ACC, "%.2f", (1 + g) / (1 - g));
            row(1, "Reflection", UI_TXT, "%.3f", g);
            if (g > 0)
                row(2, "Return loss", UI_TXT, "%.1f dB", -20 * log10(g));
            row(3, "To the antenna", UI_TXT, "%.3g W = %.1f %%", pf - pr, 100 * (1 - g * g));
            row(4, "Mismatch loss", UI_TXT, "%.2f dB", -10 * log10(1 - g * g));
        }
    })
}

static void pad(void)
{
    static double db = 6, z = 50, w = 1;
    const FLD f[] = {{"dB", &db, 0.1, 80, 1}, {"Impedance, Ohm", &z, 1, 1000, 0}, {"Power, W", &w, 0, 1000, 2}};
    CALC("Attenuator pad", f, {
        const double k = pow(10, db / 20);
        const double pp = z * (k + 1) / (k - 1);          // pi: to the ground
        const double ps = z * (k * k - 1) / (2 * k);      // pi: between
        const double ts = z * (k - 1) / (k + 1);          // T: in series
        const double tp = z * 2 * k / (k * k - 1);        // T: to the ground
        row(0, "Pi, in series", UI_ACC, "%.2f Ohm", ps);
        row(1, "Pi, 2 x to the ground", UI_ACC, "%.2f Ohm", pp);
        row(2, "T, 2 x in series", UI_TXT, "%.2f Ohm", ts);
        row(3, "T, to the ground", UI_TXT, "%.2f Ohm", tp);
        row(5, "Heat, Pi, first resistor", UI_TXT, "%.2f W of %.2f W", w * z / pp, w * (1 - 1 / (k * k)));
    })
}

static void filter(void)
{
    static double fc = 7.3, n = 1, r = 1, z = 50, hp = 0;
    static const char *const no[4] = {"3", "5", "7", "9"}, *const ro[4] = {"0.01 dB", "0.1 dB", "0.5 dB", "Butterw."}, *const ho[2] = {"LOW", "HIGH"};
    static const double rv[4] = {0.01, 0.1, 0.5, 0};
    const FLD f[] = {{"Cut-off, MHz", &fc, 0.01, 2000, 3}, {"Order", &n, 0, 3, 0, no, 4}, {"Ripple", &r, 0, 3, 0, ro, 4}, {"Pass", &hp, 0, 1, 0, ho, 2}, {"Ohm", &z, 1, 1000, 0}};
    CALC("LC filter", f, {
        const int N = 3 + 2 * (int)n;
        const double w = 2 * PId * fc * 1e6;
        double g[10];
        double b = 0;
        if (rv[(int)r] > 0)
            b = sinh(log(1 / tanh(rv[(int)r] / 17.37)) / (2 * N));
        double ap = 0;
        double bp = 0;
        for (int k = 1; k <= N; k++)
        { // prototype elements, sources 1 Ohm, w = 1
            const double a = sin((2 * k - 1) * PId / (2 * N));
            if (rv[(int)r] > 0)
                g[k] = k == 1 ? 2 * a / b : 4 * ap * a / (bp * g[k - 1]);
            else
                g[k] = 2 * a;
            ap = a;
            bp = b * b + sq(sin(k * PId / N));
        }
        for (int k = 1; k <= N; k++)
        {
            const int x = 16 + (k - 1) / 5 * 236;
            const int y = 100 + (k - 1) % 5 * 22;
            // to the ground first: C in a low pass, L in a high pass
            const int c = (k & 1) != (int)hp;
            const double e = hp ? 1 / g[k] : g[k];
            say(x, y, UI_SUB, "%c%d %s", c ? 'C' : 'L', k, k & 1 ? "ground" : "series");
            if (c)
                say(x + 100, y, UI_ACC, "%.1f pF", e / (w * z) * 1e12);
            else
                say(x + 100, y, UI_TXT, "%.3f uH", e * z / w * 1e6);
        }
        say(16, 218, UI_SUB, "2 f: about %.0f dB weaker (in a high pass: f / 2).", rv[(int)r] > 0 ? 10 * log10(1 + (pow(10, rv[(int)r] / 10) - 1) * sq(cosh(N * acosh(2)))) : 10 * log10(1 + pow(2, 2 * N)));
        say(16, 236, UI_SUB, "Cut-off: %s", rv[(int)r] > 0 ? "the end of the ripple" : "-3 dB");
    })
}

static void lc(void)
{
    static double l = 1, c = 100, fr = 0;
    const FLD f[] = {{"L, uH", &l, 1e-4, 1e6, 4}, {"C, pF", &c, 0.01, 1e9, 2}, {"or MHz (finds C)", &fr, 1e-4, 3000, 4}};
    W_OPEN("Resonance", f, NULL);
    for (int ev = EV_FLD; ev != EV_EXIT; ev = w_poll())
    {
        if (ev == EV_NONE)
            continue;
        if (ev == EV_FLD + 2)
            c = 1e6 / (sq(2 * PId * fr) * l);
        else
            fr = 1e3 / (2 * PId * sqrt(l * c));
        const double x = 2 * PId * fr * l;
        w_frame();
        row(0, "Resonance", UI_ACC, "%.4f MHz", fr);
        row(1, "L and C", UI_TXT, "%.4g uH, %.4g pF", l, c);
        row(2, "Reactance there", UI_TXT, "%.1f Ohm", x);
        row(3, "Loaded Q in series, 50 Ohm", UI_TXT, "%.2f", x / 50);
        row(4, "Loaded Q parallel, 50 Ohm", UI_TXT, "%.2f", 50 / x);
        UI_End();
    }
    w_close();
}

static void coil(void)
{
    static double d = 25, len = 30, n = 12, dw = 1;
    const FLD f[] = {{"Coil dia, mm", &d, 1, 1000, 1}, {"Length, mm", &len, 1, 2000, 1}, {"Turns", &n, 1, 1000, 1}, {"Wire dia, mm", &dw, 0.05, 50, 2}};
    CALC("Air coil", f, {
        const double l = sq(d * n) / (457.2 * d + 1016 * len); // Wheeler, uH, mm; d: middle of the wire
        const double wire = hypot(PId * d * n, len) / 1000;
        row(0, "Inductance", UI_ACC, "%.3f uH", l);
        row(1, "Wire", UI_TXT, "%.2f m and the ends", wire);
        row(2, "Reactance", UI_TXT, "%.1f Ohm at %.3f MHz", 2 * PId * s_fq * l, s_fq);
        if (n * dw > len)
            row(4, NULL, UI_WARN, "The turns do not fit in this length");
        else if (len < 0.4 * d)
            row(4, NULL, UI_WARN, "Short coil: the formula is less exact");
    })
}

static void loop(void)
{
    static double d = 1, t = 22, w = 10;
    const FLD f[] = {F_ONE("MHz", &s_fq, 0), {"Loop dia, m", &d, 0.1, 20, 2}, {"Pipe dia, mm", &t, 1, 200, 1}, {"Power, W", &w, 0.1, 2000, 1}};
    CALC("Magnetic loop", f, {
        const double fh = s_fq * 1e6;
        const double wl = C0 / fh;
        const double u = PId * d;
        const double a = PId * sq(d) / 4;
        const double rr = 31171 * sq(a / sq(wl));                   // radiation
        const double rs = sqrt(PId * fh * 4e-7 * PId / 5.8e7);      // skin effect in copper
        const double rl = rs * u / (PId * t / 1000);
        const double l = 4e-7 * PId * d / 2 * (log(8 * d / (t / 1000)) - 2);
        const double x = 2 * PId * fh * l;
        const double q = x / (2 * (rr + rl));
        const double i = sqrt(w / (rr + rl));
        row(0, "Tuning capacitor", UI_ACC, "%.1f pF", 1e12 / (2 * PId * fh * x));
        row(1, "Efficiency", UI_ACC, "%.1f %% (%.1f dB)", 100 * rr / (rr + rl), 10 * log10(rr / (rr + rl)));
        row(2, "Band width", UI_TXT, "%.1f kHz (SWR 2.6)", fh / q / 1000);
        row(3, "Capacitor voltage", UI_WARN, "%.0f V peak", i * x * M_SQRT2);
        row(4, "Loop", UI_TXT, "%.2f uH, current %.1f A", l * 1e6, i);
        row(5, "Small coupling loop", UI_TXT, "about %.2f m", d / 5);
        if (u > wl / 4)
            say(16, 246, UI_WARN, "Longer than 1/4 wave: not a small loop any more.");
        else
            say(16, 246, UI_SUB, "Copper pipe, no losses in the capacitor and the joints.");
    })
}

static void cable(void)
{
    static double len = 20, a = 5, s = 2, w = 100;
    const FLD f[] = {{"Length, m", &len, 0, 5000, 1}, {"dB / 100 m", &a, 0, 300, 2}, {"SWR at antenna", &s, 1, 100, 2}, {"Power, W", &w, 0, 1e5, 1}};
    CALC("Cable loss", f, {
        const double m = len * a / 100;
        const double g = (s - 1) / (s + 1);
        const double k = pow(10, -m / 10);
        const double t = 10 * log10((1 - sq(g * k)) / (k * (1 - g * g)));
        const double gi = g * k;
        row(0, "Loss, matched", UI_TXT, "%.2f dB", m);
        row(1, "Added by the SWR", UI_TXT, "%.2f dB", t - m);
        row(2, "Together", UI_ACC, "%.2f dB", t);
        row(3, "To the antenna", UI_ACC, "%.1f W of %.1f W", w * pow(10, -t / 10), w);
        row(4, "SWR at the transmitter", UI_TXT, "%.2f", (1 + gi) / (1 - gi));
        say(16, 246, UI_SUB, "CABLE LOSS on the main page measures dB / 100 m of a real cable.");
    })
}

// Middle of a locator (4 or 6 characters), degrees; 0 = wrong
static int locator(const char *s, double *lat, double *lon)
{
    const int n = (int)strlen(s);
    if ((n != 4 && n != 6) || s[0] < 'A' || s[0] > 'R' || s[1] < 'A' || s[1] > 'R' || s[2] < '0' || s[2] > '9' || s[3] < '0' || s[3] > '9')
        return 0;
    *lon = (s[0] - 'A') * 20 - 180 + (s[2] - '0') * 2;
    *lat = (s[1] - 'A') * 10 - 90 + (s[3] - '0');
    if (n == 4)
    {
        *lon += 1;
        *lat += 0.5;
        return 1;
    }
    if (s[4] < 'A' || s[4] > 'X' || s[5] < 'A' || s[5] > 'X')
        return 0;
    *lon += (s[4] - 'A' + 0.5) / 12;
    *lat += (s[5] - 'A' + 0.5) / 24;
    return 1;
}

static void qth(void)
{
    static char me[7] = "JO90", dx[7] = "FN31";
    const FLD f[] = {{"MY LOCATOR"}, {"OTHER LOCATOR"}};
    W_OPEN("QTH locator", f, NULL);
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        if (ev == EV_NONE)
            continue;
        if (ev == EV_FLD || ev == EV_FLD + 1)
        {
            char *p = ev == EV_FLD ? me : dx, b[7];
            double x, y;
            strcpy(b, p);
            if (KeyboardWindow(b, 6, "Locator, e.g. JO90 or JO90XA"))
            {
                if (locator(b, &x, &y))
                    strcpy(p, b);
                else
                    WARNING("Wrong locator", "Two letters A-R, two digits,\nthen perhaps two letters A-X.");
            }
        }
        double a1, o1, a2, o2;
        w_frame();
        locator(me, &a1, &o1);
        locator(dx, &a2, &o2);
        row(0, me, UI_TXT, "%.3f %c  %.3f %c", fabs(a1), a1 < 0 ? 'S' : 'N', fabs(o1), o1 < 0 ? 'W' : 'E');
        row(1, dx, UI_TXT, "%.3f %c  %.3f %c", fabs(a2), a2 < 0 ? 'S' : 'N', fabs(o2), o2 < 0 ? 'W' : 'E');
        const double r = PId / 180, d = (o2 - o1) * r;
        a1 *= r;
        a2 *= r;
        const double h = sq(sin((a2 - a1) / 2)) + cos(a1) * cos(a2) * sq(sin(d / 2)), km = 2 * 6371 * asin(sqrt(h > 1 ? 1 : h));
        const double az = atan2(sin(d) * cos(a2), cos(a1) * sin(a2) - sin(a1) * cos(a2) * cos(d)) / r;
        row(2, "Distance", UI_ACC, "%.0f km", km);
        row(3, "Direction", UI_ACC, "%.0f deg", fmod(az + 360, 360));
        row(4, "Long path", UI_TXT, "%.0f km, %.0f deg", 40030 - km, fmod(az + 540, 360));
        UI_End();
    }
    w_close();
}

void P3_Calc(void)
{
    static const struct { const char *name; void (*fn)(void); } c[] = {
        {"ANTENNA LENGTHS", antenna}, {"POWER, dBm, V", power}, {"SWR", swr}, {"ATTENUATOR PAD", pad}, {"LC FILTER", filter},
        {"RESONANCE", lc}, {"AIR COIL", coil}, {"MAGNETIC LOOP", loop}, {"CABLE LOSS", cable}, {"QTH LOCATOR", qth}};
    enum { N = sizeof c / sizeof *c };
    UI_Button_t b[N + 1];
    b[0] = UI_BarButton(0, "EXIT", UI_NORMAL);
    for (int i = 0; i < N; i++)
        b[1 + i] = (UI_Button_t){.x = 10 + i % 2 * 234, .y = 54 + i / 2 * 43, .w = 226, .h = 38, .label = c[i].name, .flags = UI_F_CENTER};
    TOUCH_WaitRelease();
    for (int draw = 1;;)
    {
        if (draw)
        {
            SetColours();
            UI_Begin("Calculators");
            UI_DrawButtons(b, N + 1);
            UI_End();
            draw = 0;
        }
        const int i = UI_HitTest(b, N + 1);
        if (i == 0)
            break;
        if (i > 0)
        {
            c[i - 1].fn();
            draw = 1;
        }
        Sleep(10);
    }
    TOUCH_WaitRelease();
}
