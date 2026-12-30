/*
 *   Functions of the main menu: sending, decoding of sounds
 *   from the microphones, observing a band, workshop. (The calculators: calc.c,
 *   SSTV TX: sstv.c.)
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

#include "wframe.h"
#include "stm32746g_discovery_audio.h"
#include "si5351.h"
#include "page3.h"
#include "cube.h"
#include "net.h"
#include "sdram_heap.h"
#include "stm32746g_discovery_sdram.h"

extern SAI_HandleTypeDef haudio_in_sai;
extern uint32_t RTCpresent;
extern float VoltFloat;
extern char *wsCallSign; // of the WSPR window
extern uint32_t GetInternTime(uint8_t *seconds);
extern void getTime(uint32_t *rtctime, unsigned char *second, short *AMPM, short hour_format);
extern uint32_t KeyboardWindow(char *buffer, uint32_t max_len, const char *header_text);

#define PIf 3.14159265f
#define FSM 15997.02f // real rate of the microphones, see sstv.c

//==============================================================================
//                                 Microphone
//==============================================================================
#define MIC_N 32768u // DMA ring, halfwords (2 per sample): 1 s
#define LAST_N 4096  // samples kept for a spectrum: 256 ms
static uint16_t __attribute__((section(".user_sdram"), aligned(32))) s_mic[MIC_N];
static float __attribute__((section(".user_sdram"), aligned(4))) s_last[LAST_N], s_fin[LAST_N], s_fout[LAST_N];
static uint32_t s_rd, s_wr, s_mic_t; // read up to s_wr
static int s_lp; // next place in s_last
static float s_pw; // mean power

uint32_t __attribute__((noinline)) P3_MicPos(void)
{
    const uint32_t p = (MIC_N - __HAL_DMA_GET_COUNTER(haudio_in_sai.hdmarx)) & ~1u;
    return p >= MIC_N ? 0 : p;
}

static void mic_close(void)
{
    BSP_AUDIO_IN_Stop(CODEC_PDWN_SW);
    w_close();
    DSP_Init(); // back to the line input for measurements
}

static int mic_open(void)
{
    memset(s_mic, 0, sizeof s_mic);
    memset(s_last, 0, sizeof s_last);
    s_lp = s_rd = s_wr = 0;
    s_pw = 0;
    s_mic_t = HAL_GetTick();
    if (SND_MicStart(s_mic, MIC_N))
        return 1;
    WARNING_HOME("Audio codec error", "The microphone could not be started.");
    DSP_Init();
    return 0;
}

// Next sample; 0 = end of what had come before the last 0, so a loop over the samples always ends
static int mic_get(float *x)
{
    if (s_rd == s_wr)
    {
        s_wr = P3_MicPos();
        if (HAL_GetTick() - s_mic_t > 800) // the ring went round (an entry was open)
            s_rd = s_wr;
        s_mic_t = HAL_GetTick();
        return 0;
    }
    *x = ((int16_t)s_mic[s_rd] + (int16_t)s_mic[s_rd + 1]) * (1.0f / 65536.0f);
    s_rd = (s_rd + 2) % MIC_N;
    s_last[s_lp] = *x;
    s_lp = (s_lp + 1) % LAST_N;
    s_pw += (*x * *x - s_pw) * 0.0005f;
    return 1;
}

static void mic_level(int y)
{
    const float db = 10 * log10f(s_pw + 1e-12f) + 3;
    const int w = (int)((db + 60) * 100 / 60);
    say(300, y, UI_SUB, "Level %.0f dB", (double)(db < -99 ? -99 : db));
    LCD_FillRect(LCD_MakePoint(388, y + 3), LCD_MakePoint(388 + 80, y + 12), UI_TILE);
    if (w > 0)
        LCD_FillRect(LCD_MakePoint(388, y + 3), LCD_MakePoint(388 + (w > 100 ? 100 : w) * 80 / 100, y + 12), db > -3 ? UI_WARN : UI_GOOD);
}

// Amplitudes of the last 256 ms into s_fout[0 .. LAST_N / 2 - 1], BIN Hz apart; 1 = sine of amplitude 1
#define BIN (FSM / LAST_N)
static void mic_spectrum(void)
{
    static arm_rfft_fast_instance_f32 fft;
    arm_rfft_fast_init_f32(&fft, LAST_N);
    for (int i = 0; i < LAST_N; i++)
        s_fin[i] = s_last[(s_lp + i) % LAST_N] * (0.5f - 0.5f * cosf(2 * PIf * i / LAST_N));
    arm_rfft_fast_f32(&fft, s_fin, s_fout, 0);
    s_fout[0] = 0;
    for (int i = 1; i < LAST_N / 2; i++)
        s_fout[i] = sqrtf(s_fout[2 * i] * s_fout[2 * i] + s_fout[2 * i + 1] * s_fout[2 * i + 1]) * 4 / LAST_N;
}

// Received text: TL lines, scrolled
#define TL 8
#define TC 56
static char s_tx[TL][TC + 1];
static int s_tc;
static void tx_clear(void)
{
    memset(s_tx, 0, sizeof s_tx);
    s_tc = 0;
}
static void tx_put(char c)
{
    if (c == '\n' || s_tc == TC)
    {
        if (s_tc == 0)
            return; // no empty lines
        memmove(s_tx[0], s_tx[1], sizeof s_tx - sizeof s_tx[0]);
        memset(s_tx[TL - 1], 0, sizeof s_tx[0]);
        s_tc = 0;
    }
    if (c >= ' ' && c < 127)
        s_tx[TL - 1][s_tc++] = c;
}
static void tx_str(const char *s)
{
    while (*s)
        tx_put(*s++);
}
static void tx_draw(void)
{
    UI_Box(6, 114, 468, 152, UI_BAR, UI_EDGE, 1);
    for (int i = 0; i < TL; i++)
        UI_Text(FONT_FRAN, 14, 118 + i * 18, s_tx[i], UI_TXT);
}

//==============================================================================
//                              Sound decoders
//==============================================================================
static const char s_ita_l[] = "\0E\nA SIU\rDRJNFCKTZLWHYPQOBG\1MXV\2", s_ita_f[] = "\0003\n- '87\r$4',!:(5\")2#6019?&\1./;\2"; // 1: figures, 2: letters

typedef struct
{
    uint32_t ph, step;
    int64_t i, q;             // sums over the window, exact integers: no drift
    int32_t ri[512], rq[512]; // what leaves it
} TONE_t;
static TONE_t s_tn[2];
static int s_win, s_wp;

static void tone_init(float f0, float f1, int win)
{
    memset(s_tn, 0, sizeof s_tn);
    s_tn[0].step = (uint32_t)(f0 / FSM * 4294967296.0f);
    s_tn[1].step = (uint32_t)(f1 / FSM * 4294967296.0f);
    s_win = win;
    s_wp = 0;
}

// Amplitudes of the two tones over the last s_win samples
static void tone_step(float x, float *a)
{
    for (int k = 0; k < 2; k++)
    {
        TONE_t *t = &s_tn[k];
        const float w = t->ph * (2 * PIf / 4294967296.0f);
        const int32_t i = (int32_t)(x * 1e6f * cosf(w)), q = (int32_t)(x * 1e6f * sinf(w));
        t->ph += t->step;
        t->i += i - t->ri[s_wp];
        t->q += q - t->rq[s_wp];
        t->ri[s_wp] = i;
        t->rq[s_wp] = q;
        const float fi = (float)t->i, fq = (float)t->q;
        a[k] = sqrtf(fi * fi + fq * fq) * 2e-6f / s_win;
    }
    if (++s_wp >= s_win)
        s_wp = 0;
}

static const char *const s_shift_txt[4] = {"170", "200", "450", "850"}, *const s_baud_txt[3] = {"45.45", "50", "75"};
static const float s_shift[4] = {170, 200, 450, 850}, s_baud[3] = {45.45f, 50, 75};

void P3_RttyRx(void)
{
    static double mark = 2125, sh = 0, bd = 0, rev = 0;
    static const char *const ro[2] = {"NORMAL", "REVERSE"};
    const FLD f[] = {{"Mark, Hz", &mark, 300, 3500, 0}, {"Shift, Hz", &sh, 0, 3, 0, s_shift_txt, 4}, {"Baud", &bd, 0, 2, 0, s_baud_txt, 3}, {"Tones", &rev, 0, 1, 0, ro, 2}, {"CLEAR"}};
    float pk[2] = {0, 0}, a[2] = {0, 0}, q = 0, prev = 0, next = 0;
    int bit = -1, code = 0, figs = 0, L = 0;
    uint32_t n = 0, last = 0;
    if (!mic_open())
        return;
    tx_clear();
    W_OPEN("RTTY receive", f, "FIND");
    for (int ev = EV_FLD; ev != EV_EXIT; ev = w_poll())
    {
        if (ev == EV_ACT)
        { // the pair of tones with the strongest weaker one
            const int d = (int)(s_shift[(int)sh] / BIN + 0.5f);
            float best = 0;
            mic_spectrum();
            for (int i = (int)(300 / BIN); i < (int)(3500 / BIN) - d; i++)
            {
                const float v = fminf(s_fout[i] + s_fout[i + 1], s_fout[i + d] + s_fout[i + d + 1]);
                if (v > best)
                {
                    best = v;
                    mark = round((i + 0.5) * BIN + (rev ? s_shift[(int)sh] : 0));
                }
            }
        }
        if (ev == EV_FLD + 4)
            tx_clear();
        if (ev != EV_NONE && ev != EV_CUR)
        {
            L = (int)(FSM / s_baud[(int)bd] + 0.5f);
            tone_init((float)mark, (float)mark + (rev ? -1 : 1) * s_shift[(int)sh], L);
            pk[0] = pk[1] = q = prev = 0;
            bit = -1;
            figs = 0;
        }
        for (float x; mic_get(&x); n++)
        {
            tone_step(x, a);
            for (int k = 0; k < 2; k++) // each tone against its own peak: selective fading
                pk[k] = a[k] > pk[k] ? a[k] : pk[k] * (1 - 1 / (0.5f * FSM));
            const float d = (a[0] - 0.5f * pk[0]) * pk[0] - (a[1] - 0.5f * pk[1]) * pk[1];
            const float m = fmaxf(a[0], a[1]);
            q += (m * m / (2 * s_pw + 1e-9f) - q) * 0.0003f; // 1: nothing but the tones
            if (bit < 0)
            {
                if (prev > 0 && d <= 0 && q > 0.2f)
                { // the window is half way into the start bit
                    bit = 0;
                    code = 0;
                    next = n + 0.5f * L;
                }
            }
            else if ((float)n >= next)
            {
                next += FSM / s_baud[(int)bd];
                if (bit == 0 && d > 0)
                    bit = -2; // a spike
                else if (bit >= 1 && bit <= 5)
                    code |= (d > 0) << (bit - 1);
                else if (bit == 6 && d > 0)
                {
                    const char c = (figs ? s_ita_f : s_ita_l)[code];
                    if (c == 1 || c == 2)
                        figs = c == 1;
                    else
                        tx_put(c);
                    if (c == ' ')
                        figs = 0;
                }
                bit = bit == 6 ? -1 : bit + 1;
            }
            prev = d;
            if (n > 8000000)
            { // float keeps whole samples up to 16 M
                n -= 4000000;
                next -= 4000000;
            }
        }
        if (ev == EV_NONE && HAL_GetTick() - last < 200)
            continue;
        last = HAL_GetTick();
        w_frame();
        for (int k = 0; k < 2; k++)
        {
            const int w = (int)(100 * a[k] / (fmaxf(pk[0], pk[1]) + 1e-6f));
            say(12 + k * 134, 94, UI_SUB, k ? "S" : "M");
            LCD_FillRect(LCD_MakePoint(28 + k * 134, 98), LCD_MakePoint(28 + k * 134 + (w > 100 ? 100 : w), 107), q > 0.2f ? UI_GOOD : UI_EDGE);
        }
        mic_level(94);
        tx_draw();
        UI_End();
    }
    mic_close();
}

// ---- PSK31 -------------------------------------------------------------------
// Varicode of the characters 0 .. 127, the first bit sent is the highest one
static const uint16_t s_vari[128] = {0x2AB, 0x2DB, 0x2ED, 0x377, 0x2EB, 0x35F, 0x2EF, 0x2FD, 0x2FF, 0xEF, 0x1D, 0x36F, 0x2DD, 0x1F, 0x375, 0x3AB, 0x2F7, 0x2F5, 0x3AD, 0x3AF, 0x35B, 0x36B, 0x36D, 0x357, 0x37B, 0x37D, 0x3B7, 0x355, 0x35D, 0x3BB, 0x2FB, 0x37F, 0x1, 0x1FF, 0x15F, 0x1F5, 0x1DB, 0x2D5, 0x2BB, 0x17F, 0xFB, 0xF7, 0x16F, 0x1DF, 0x75, 0x35, 0x57, 0x1AF, 0xB7, 0xBD, 0xED, 0xFF, 0x177, 0x15B, 0x16B, 0x1AD, 0x1AB, 0x1B7, 0xF5, 0x1BD, 0x1ED, 0x55, 0x1D7, 0x2AF, 0x2BD, 0x7D, 0xEB, 0xAD, 0xB5, 0x77, 0xDB, 0xFD, 0x155, 0x7F, 0x1FD, 0x17D, 0xD7, 0xBB, 0xDD, 0xAB, 0xD5, 0x1DD, 0xAF, 0x6F, 0x6D, 0x157, 0x1B5, 0x15D, 0x175, 0x17B, 0x2AD, 0x1F7, 0x1EF, 0x1FB, 0x2BF, 0x16D, 0x2DF, 0xB, 0x5F, 0x2F, 0x2D, 0x3, 0x3D, 0x5B, 0x2B, 0xD, 0x1EB, 0xBF, 0x1B, 0x3B, 0xF, 0x7, 0x3F, 0x1BF, 0x15, 0x17, 0x5, 0x37, 0x7B, 0x6B, 0xDF, 0x5D, 0x1D5, 0x2B7, 0x1BB, 0x2B5, 0x2D7, 0x3B5};

void P3_Psk31(void)
{
#define SUB 32 // samples per step, 16 steps per symbol
#define FL 20  // steps in the filter
    static double tone = 1000;
    const FLD f[] = {{"Tone, Hz", &tone, 300, 3500, 0}, {"CLEAR"}};
    float h[FL], ri[FL], rq[FL], en[16], ph = 0, si = 0, sq = 0, pi = 0, pq = 0, met = 0, ai = 0, aq = 0, fr = 1000;
    int n = 0, step = 0, since = 0, rp = 0, best = 0;
    uint32_t reg = 0, last = 0;
    for (int i = 0; i < FL; i++)
        h[i] = 0.5f - 0.5f * cosf(2 * PIf * (i + 0.5f) / FL);
    if (!mic_open())
        return;
    tx_clear();
    W_OPEN("PSK31 receive", f, "FIND");
    for (int ev = EV_FLD; ev != EV_EXIT; ev = w_poll())
    {
        if (ev == EV_ACT)
        {
            int m = 0;
            float top = 0, c = 0, p = 0;
            mic_spectrum();
            for (int i = (int)(300 / BIN); i < (int)(3500 / BIN); i++)
            { // most power in 47 Hz
                float v = 0;
                for (int k = -6; k <= 6; k++)
                    v += s_fout[i + k] * s_fout[i + k];
                if (v > top)
                {
                    top = v;
                    m = i;
                }
            }
            for (int k = -8; m && k <= 8; k++)
            {
                c += (m + k) * s_fout[m + k] * s_fout[m + k];
                p += s_fout[m + k] * s_fout[m + k];
            }
            if (p > 0)
                tone = round(c / p * BIN);
        }
        if (ev == EV_FLD + 1)
            tx_clear();
        if (ev == EV_ACT || ev == EV_FLD)
        {
            fr = (float)tone;
            memset(ri, 0, sizeof ri);
            memset(rq, 0, sizeof rq);
            memset(en, 0, sizeof en);
            met = ai = aq = 0;
            reg = 0;
        }
        for (float x; mic_get(&x);)
        {
            si += x * cosf(ph);
            sq -= x * sinf(ph);
            ph += 2 * PIf * fr / FSM;
            if (ph > 2 * PIf)
                ph -= 2 * PIf;
            if (++n < SUB)
                continue;
            n = 0;
            ri[rp] = si;
            rq[rp] = sq;
            si = sq = 0;
            rp = (rp + 1) % FL;
            float zi = 0, zq = 0;
            for (int i = 0; i < FL; i++)
            {
                zi += h[i] * ri[(rp + i) % FL];
                zq += h[i] * rq[(rp + i) % FL];
            }
            // the amplitude is highest in the middle of a symbol
            step = (step + 1) & 15;
            en[step] += (zi * zi + zq * zq - en[step]) * 0.05f;
            if (++since < 8 || step != best)
                continue;
            since = 0;
            for (int i = 0; i < 16; i++) // once per symbol: changed in between, a symbol could be lost
                if (en[i] > en[best])
                    best = i;
            const float re = zi * pi + zq * pq, im = zq * pi - zi * pq, mag = re * re + im * im + 1e-20f;
            pi = zi;
            pq = zq;
            // the square has the same angle for steps of 0 and 180 degrees: twice the error of the frequency
            ai += ((re * re - im * im) / mag - ai) * 0.05f;
            aq += (2 * re * im / mag - aq) * 0.05f;
            met = sqrtf(ai * ai + aq * aq); // 1: a clean signal, 0: noise
            if (met > 0.4f)
                fr += 0.03f * 0.5f * atan2f(aq, ai) * (FSM / 512 / (2 * PIf));
            if (fabsf(fr - (float)tone) > 20)
                fr = (float)tone; // ran away
            reg = reg << 1 | (re > 0);
            if ((reg & 3) == 0)
            {
                const uint32_t v = reg >> 2;
                for (int i = 0; v && met > 0.5f && i < 128; i++)
                    if (s_vari[i] == v)
                        tx_put((char)(i == '\r' ? '\n' : i));
                reg = 0;
            }
        }
        if (ev == EV_NONE && HAL_GetTick() - last < 200)
            continue;
        last = HAL_GetTick();
        w_frame();
        say(12, 94, met > 0.5f ? UI_GOOD : UI_SUB, "%s  %.1f Hz  quality %d %%", met > 0.5f ? "Signal" : "No signal", (double)fr, (int)(100 * fmaxf(met, 0)));
        mic_level(94);
        tx_draw();
        UI_End();
    }
    mic_close();
}

// ---- APRS: AFSK 1200 baud, AX.25 UI frames -------------------------------------
static uint8_t s_fr[340];
static int s_frames;

static uint16_t crc_x25(const uint8_t *p, int n)
{
    uint16_t c = 0xFFFF;
    while (n-- > 0)
    {
        c ^= *p++;
        for (int i = 0; i < 8; i++)
            c = c & 1 ? (c >> 1) ^ 0x8408 : c >> 1;
    }
    return (uint16_t)~c;
}

static void ax25_call(const uint8_t *p)
{
    char s[12];
    int n = 0;
    for (int i = 0; i < 6; i++)
        if ((p[i] >> 1) != ' ')
            s[n++] = (char)(p[i] >> 1);
    const int id = p[6] >> 1 & 15;
    snprintf(s + n, sizeof s - n, id ? "-%d" : "", id);
    tx_str(s);
}

// n bytes with the check sum between two flags
static void ax25_frame(int n)
{
    if (n < 18 || crc_x25(s_fr, n - 2) != (s_fr[n - 2] | s_fr[n - 1] << 8))
        return;
    n -= 2;
    int e = 6; // last byte of the addresses has bit 0 set
    while (e < n && !(s_fr[e] & 1))
        e += 7;
    if (e < 13 || e >= n)
        return;
    s_frames++;
    tx_put('\n');
    ax25_call(&s_fr[7]);
    tx_put('>');
    ax25_call(&s_fr[0]);
    for (int i = 14; i < e; i += 7)
    {
        tx_put(',');
        ax25_call(&s_fr[i]);
        if (s_fr[i + 6] & 0x80)
            tx_put('*');
    }
    tx_put(':');
    for (int i = e + 3; i < n; i++) // control and PID skipped
        if (s_fr[i] >= ' ')
            tx_put((char)s_fr[i]);
    tx_put('\n');
}

void P3_Aprs(void)
{
    const FLD f[] = {{"CLEAR"}};
    float a[2] = {0, 0};
    uint32_t pll = 0, sh = 0, last = 0;
    int lvl = 0, was = 0, ones = 0, nb = 0, in = 0;
    if (!mic_open())
        return;
    tx_clear();
    s_frames = 0;
    tone_init(1200, 2200, 13); // one bit
    W_OPEN("APRS receive", f, NULL);
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        if (ev == EV_FLD)
            tx_clear();
        for (float x; mic_get(&x);)
        {
            tone_step(x, a);
            const int l = a[0] > a[1];
            if (l != lvl)
            { // an edge lies half way between two samples
                lvl = l;
                pll = (uint32_t)((int32_t)pll - (int32_t)pll / 4);
            }
            const uint32_t p = pll;
            pll += (uint32_t)(1200 / FSM * 4294967296.0f);
            if (!((p ^ pll) & 0x80000000u) || !(pll & 0x80000000u))
                continue; // bits are taken where the counter passes the half
            const int bit = l == was; // NRZI
            was = l;
            sh = sh >> 1 | (uint32_t)bit << 7;
            if ((sh & 0xFF) == 0x7E)
            { // flag: its first 7 bits were counted as data
                if (in && nb % 8 == 7)
                    ax25_frame(nb / 8);
                in = 1;
                nb = ones = 0;
                continue;
            }
            if (bit)
            {
                if (++ones > 6)
                    in = 0;
            }
            else if (ones == 5)
            { // stuffed 0
                ones = 0;
                continue;
            }
            else
                ones = 0;
            if (in && nb / 8 < (int)sizeof s_fr)
            {
                s_fr[nb / 8] = (uint8_t)(s_fr[nb / 8] >> 1 | bit << 7);
                nb++;
            }
        }
        if (ev == EV_NONE && HAL_GetTick() - last < 200)
            continue;
        last = HAL_GetTick();
        w_frame();
        say(12, 94, UI_ACC, "Frames: %d", s_frames);
        say(110, 94, UI_SUB, "FM radio, 144.800 MHz (EU)");
        mic_level(94);
        tx_draw();
        UI_End();
    }
    mic_close();
}

// ---- DTMF ------------------------------------------------------------------------
void P3_Dtmf(void)
{
    static const float fq[8] = {697, 770, 852, 941, 1209, 1336, 1477, 1633};
    static const char key[] = "123A456B789C*0#D";
    const FLD f[] = {{"CLEAR"}};
    float s1[8] = {0}, s2[8] = {0}, c[8], p = 0;
    char d[25] = "";
    int n = 0, was = -1, held = -1;
    uint32_t last = 0;
    for (int k = 0; k < 8; k++)
        c[k] = 2 * cosf(2 * PIf * fq[k] / FSM);
    if (!mic_open())
        return;
    W_OPEN("DTMF decoder", f, NULL);
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        if (ev == EV_FLD)
            d[0] = 0;
        for (float x; mic_get(&x);)
        {
            for (int k = 0; k < 8; k++)
            {
                const float v = x + c[k] * s1[k] - s2[k];
                s2[k] = s1[k];
                s1[k] = v;
            }
            p += x * x;
            if (++n < 400) // 25 ms
                continue;
            float e[8];
            int r = 0, q = 4;
            for (int k = 0; k < 8; k++)
            {
                e[k] = (s1[k] * s1[k] + s2[k] * s2[k] - c[k] * s1[k] * s2[k]) * 2 / n; // energy of the tone in the block
                s1[k] = s2[k] = 0;
                if (k < 4 && e[k] > e[r])
                    r = k;
                if (k > 4 && e[k] > e[q])
                    q = k;
            }
            // both tones make up most of the sound, and one is not much stronger than the other
            const int ok = e[r] + e[q] > 0.6f * p && p > 1e-5f && e[r] < 10 * e[q] && e[q] < 10 * e[r];
            const int now = ok ? r * 4 + q - 4 : -1;
            if (now == was && now != held)
            { // twice the same: valid
                held = now;
                if (now >= 0)
                {
                    const int len = (int)strlen(d);
                    if (len == 24)
                        memmove(d, d + 1, 24);
                    d[len == 24 ? 23 : len] = key[now];
                    d[len == 24 ? 24 : len + 1] = 0;
                }
            }
            was = now;
            n = 0;
            p = 0;
        }
        if (ev == EV_NONE && HAL_GetTick() - last < 100)
            continue;
        last = HAL_GetTick();
        w_frame();
        mic_level(94);
        UI_Box(6, 116, 468, 52, UI_BAR, UI_EDGE, 1);
        big(126, d, UI_ACC);
        if (held >= 0)
            say(16, 190, UI_GOOD, "Key %c:  %.0f + %.0f Hz", key[held], (double)fq[held / 4], (double)fq[4 + held % 4]);
        else
            say(16, 190, UI_SUB, "No tone");
        say(16, 232, UI_SUB, "Hold the loudspeaker of the radio or phone close to the analyzer.");
        UI_End();
    }
    mic_close();
}

// ---- Audio scope -------------------------------------------------------------------
void P3_Scope(void)
{
    static double td = 2, gain = 0;
    static const char *const to[5] = {"0.5 ms", "1 ms", "2 ms", "5 ms", "10 ms"}, *const go[4] = {"AUTO", "x 1", "x 10", "x 100"};
    static const float tv[5] = {0.5f, 1, 2, 5, 10}, gv[4] = {0, 1, 10, 100};
    const FLD f[] = {{"Time / div", &td, 0, 4, 0, to, 5}, {"Gain", &gain, 0, 3, 0, go, 4}};
    static float __attribute__((section(".user_sdram"), aligned(4))) w[LAST_N];
    float fr = 0, thd = 0, db = -99;
    int hold = 0;
    uint32_t last = 0;
    memset(w, 0, sizeof w);
    if (!mic_open())
        return;
    W_OPEN("Audio scope", f, "HOLD");
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        for (float x; mic_get(&x);)
            ;
        if (ev == EV_ACT)
            hold = !hold;
        if (ev == EV_NONE && HAL_GetTick() - last < 150)
            continue;
        last = HAL_GetTick();
        s_act = hold ? "RUN" : "HOLD";
        if (!hold)
        {
            float e[6] = {0}, all = 0;
            int m = 1;
            for (int i = 0; i < LAST_N; i++)
                w[i] = s_last[(s_lp + i) % LAST_N];
            mic_spectrum();
            for (int i = (int)(50 / BIN); i < LAST_N / 2 - 4; i++)
                if (s_fout[i] > s_fout[m])
                    m = i;
            const float l = s_fout[m - 1], r = s_fout[m + 1], q = (r > l ? r : l) / (s_fout[m] + 1e-12f);
            fr = (m + (r > l ? 1 : -1) * (2 * q - 1) / (1 + q)) * BIN;
            for (int k = 1; k <= 5; k++)
            {
                const int c = (int)(k * fr / BIN + 0.5f);
                for (int i = c - 3; i <= c + 3 && c < LAST_N / 2 - 4; i++)
                    e[k] += i > 0 ? s_fout[i] * s_fout[i] : 0;
            }
            thd = 100 * sqrtf((e[2] + e[3] + e[4] + e[5]) / (e[1] + 1e-12f));
            for (int i = 0; i < LAST_N; i++)
                all += w[i] * w[i];
            db = 10 * log10f(2 * all / LAST_N + 1e-10f);
        }
        w_frame();
        say(12, 94, UI_ACC, "%.1f Hz", (double)fr);
        say(110, 94, UI_TXT, "THD %.1f %%", (double)thd);
        say(220, 94, UI_TXT, "%.1f dB", (double)db);
        // 10 x 8 divisions of 44 x 18 px
        const float spd = tv[(int)td] * FSM / 1000; // samples per division
        const int need = (int)(10 * spd) + 2;
        LCD_FillRect(LCD_MakePoint(20, 118), LCD_MakePoint(460, 262), UI_BAR);
        for (int i = 0; i <= 10; i++)
            LCD_VLine(LCD_MakePoint(20 + i * 44, 118), 144, UI_EDGE);
        for (int i = 0; i <= 8; i++)
            LCD_HLine(LCD_MakePoint(20, 118 + i * 18), 440, i == 4 ? UI_SUB : UI_EDGE);
        int t0 = 0;
        while (t0 < LAST_N - need - 1 && !(w[t0] <= 0 && w[t0 + 1] > 0)) // trigger: rising through 0
            t0++;
        if (t0 >= LAST_N - need - 1)
            t0 = 0;
        const float t1 = w[t0 + 1] > w[t0] ? t0 - w[t0] / (w[t0 + 1] - w[t0]) : t0; // the crossing between two samples
        float mx = 1e-4f;
        for (int i = t0; i < t0 + need; i++)
            mx = fmaxf(mx, fabsf(w[i]));
        const float g = gain ? gv[(int)gain] : 0.9f / mx;
        int yo = 0;
        for (int x = 0; x <= 440; x++)
        {
            const float t = t1 + x * spd / 44;
            const int i = (int)t;
            const float v = (w[i] + (w[i + 1] - w[i]) * (t - i)) * g;
            const int y = 190 - (int)(72 * (v > 1 ? 1 : (v < -1 ? -1 : v)));
            if (x)
                LCD_Line(LCD_MakePoint(19 + x, yo), LCD_MakePoint(20 + x, y), UI_BTN_ICO);
            yo = y;
        }
        UI_End();
    }
    mic_close();
}

//==============================================================================
//                                  Sending
//==============================================================================
void P3_AudioGen(void)
{
    static double f1 = 1000, f2 = 0, lv = 30, wv = 0;
    static const char *const wo[3] = {"SINE", "SQUARE", "NOISE"};
    const FLD f[] = {{"Tone 1, Hz", &f1, 20, 20000, 1}, {"Tone 2, Hz", &f2, 0, 20000, 1}, {"Level, %", &lv, 0, 100, 0}, {"Wave", &wv, 0, 2, 0, wo, 3}};
    uint32_t p1 = 0, p2 = 0;
    int run = 0;
    W_OPEN("Audio generator", f, "START");
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        if (ev == EV_ACT)
            run = !run;
        if (ev != EV_NONE)
        {
            if (run)
                SND_StreamStart();
            else
                SND_StreamStop();
        }
        if (run)
        {
            const uint32_t s1 = (uint32_t)(f1 / 48000 * 4294967296.0), s2 = (uint32_t)(f2 / 48000 * 4294967296.0);
            const float a = (float)lv * 0.01f * 0.3f * 32767; // more is distorted in the headphones
            for (int left = SND_StreamRoom(); left > 0;)
            {
                int16_t b[256];
                const int n = left > 256 ? 256 : left;
                for (int i = 0; i < n; i++)
                {
                    float v = (p1 += s1) * (2 * PIf / 4294967296.0f), u = (p2 += s2) * (2 * PIf / 4294967296.0f);
                    if (wv == 2)
                        v = rand() * (2.0f / RAND_MAX) - 1;
                    else
                    {
                        v = wv == 1 ? (v < PIf ? 1 : -1) : sinf(v);
                        if (f2 > 0) // the sum has the same peak
                            v = 0.5f * (v + (wv == 1 ? (u < PIf ? 1 : -1) : sinf(u)));
                    }
                    b[i] = (int16_t)(a * v);
                }
                SND_StreamWrite(b, n);
                left -= n;
            }
        }
        if (ev == EV_NONE)
            continue;
        s_act = run ? "STOP" : "START";
        w_frame();
        big(120, run ? "Sound is on" : "Off", run ? UI_ACC : UI_SUB);
        say(16, 180, UI_SUB, "Headphone output, the same on both channels. Tone 2 = 0: one tone only.");
        say(16, 198, UI_SUB, "Two-tone test of an SSB transmitter: 700 and 1900 Hz, sine.");
        UI_End();
    }
    SND_StreamStop();
    w_close();
}

// ---- Morse -------------------------------------------------------------------------
static const char *morse(char c)
{
    static const char *const l[26] = {".-", "-...", "-.-.", "-..", ".", "..-.", "--.", "....", "..", ".---", "-.-", ".-..", "--", "-.", "---", ".--.", "--.-", ".-.", "...", "-", "..-", "...-", ".--", "-..-", "-.--", "--.."};
    static const char *const d[10] = {"-----", ".----", "..---", "...--", "....-", ".....", "-....", "--...", "---..", "----."};
    if (c >= 'A' && c <= 'Z')
        return l[c - 'A'];
    if (c >= '0' && c <= '9')
        return d[c - '0'];
    return c == '/' ? "-..-." : (c == '?' ? "..--.." : (c == '=' ? "-...-" : ""));
}

// Key up / down, one entry per dot length; the pause of a letter (3) or a word (7) at the end. Returns the number
static int morse_units(const char *s, uint8_t *u, int max)
{
    int n = 0;
    for (; *s && n < max - 24; s++)
    {
        const char *m = morse(*s);
        for (; *m; m++)
        {
            for (int k = *m == '-' ? 3 : 1; k > 0; k--)
                u[n++] = 1;
            u[n++] = 0;
        }
        for (int k = *s == ' ' ? 4 : 2; k > 0; k--)
            u[n++] = 0;
    }
    return n;
}

static int s_stop;
// Waits until the tick t, looks at the screen. 1: EXIT or STOP (the left or right title button)
static int send_wait(uint32_t t)
{
    LCDPoint p;
    if (TOUCH_Poll(&p))
    {
        const int i = UI_FindButton(s_b, 2, p);
        if (i >= 0)
        {
            s_stop = 1;
            s_exit = i == 0;
        }
    }
    while (!s_stop && (int32_t)(HAL_GetTick() - t) < 0)
        ;
    return s_stop;
}

#define MSG 32
static char s_msg[MSG + 1];
static void msg_file(int save)
{
    char path[48];
    FIL fo = {0};
    UINT n;
    snprintf(path, sizeof path, "%s/beacon.txt", g_aa_dir);
    if (save)
    {
        f_mkdir(g_aa_dir);
        FRESULT r = f_open(&fo, path, FA_CREATE_ALWAYS | FA_WRITE);
        if (r == FR_OK)
        {
            r = f_write(&fo, s_msg, strlen(s_msg), &n);
            const FRESULT c = f_close(&fo);
            r = r == FR_OK ? c : r;
        }
        if (r != FR_OK)
            WARNINGF("Text not saved", "Writing %s failed\n(error %d). It is kept until the power goes off.", path, (int)r);
        return;
    }
    if (s_msg[0])
        return;
    if (f_open(&fo, path, FA_READ) == FR_OK)
    {
        n = 0;
        f_read(&fo, s_msg, MSG, &n);
        s_msg[n <= MSG ? n : 0] = 0;
        f_close(&fo);
    }
    for (char *p = s_msg; *p; p++)
        if (*p < ' ' || *p > 'Z')
            *p = ' ';
    if (!s_msg[0])
        snprintf(s_msg, sizeof s_msg, wsCallSign[0] ? "VVV DE %.10s" : "VVV TEST", wsCallSign);
}

static void msg_entry(void)
{
    char b[MSG + 1];
    strcpy(b, s_msg);
    for (char *p = b; *p; p++)
        if (*p == ' ')
            *p = '_';
    if (!KeyboardWindow(b, MSG, "Text (_ = space)") || !b[0])
        return;
    for (char *p = b; *p; p++)
        if (*p == '_')
            *p = ' ';
    strcpy(s_msg, b);
    msg_file(1);
}

// Keyed tone in the headphones: fills the stream, *pos = samples of the n elements sent so far
static void key_audio(const uint8_t *u, int n, int *pos, int dot, float tone, float amp)
{
    static float ph, env;
    for (int left = SND_StreamRoom(); left > 0;)
    {
        int16_t b[256];
        const int m = left > 256 ? 256 : left;
        for (int i = 0; i < m; i++)
        {
            const int k = *pos / dot, on = k < n && u[k];
            *pos += k < n;
            env += ((on ? 1.0f : 0.0f) - env) * 0.005f; // 4 ms, no clicks
            ph += 2 * PIf * tone / 48000;
            if (ph > 2 * PIf)
                ph -= 2 * PIf;
            b[i] = (int16_t)(amp * env * sinf(ph));
        }
        SND_StreamWrite(b, m);
        left -= m;
    }
}

static const char *const s_out[2] = {"RF, S2", "AUDIO"};
static const char *const s_ma[4] = {"2 mA", "4 mA", "6 mA", "8 mA"};

void P3_CwBeacon(void)
{
    static double fq = 14.06, wpm = 12, gap = 10, p = 3, out = 0, tone = 700, lev = 30;
    static uint8_t u[MSG * 24];
    static const FLD f0[2] = {F_ONE("MHz", &fq, CFG_PARAM_P3_CW), {"Tone, Hz", &tone, 300, 3000, 0}};
    static const FLD f3[2] = {{"Level", &p, 0, 3, 0, s_ma, 4}, {"Level, %", &lev, 1, 100, 0}};
    FLD f[] = {f0[(int)out], {"WPM", &wpm, 5, 40, 0}, {"Pause, s", &gap, 0, 3600, 0}, f3[(int)out], {"TEXT"}, {"Output", &out, 0, 1, 0, s_out, 2}};
    int run = 0;
    uint32_t t0 = 0;
    msg_file(0);
    W_OPEN("CW beacon", f, "START");
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        f_ok(&fq, NULL);
        if (ev == EV_ACT)
        {
            run = !run;
            t0 = HAL_GetTick();
        }
        else if (ev != EV_NONE)
            run = 0;
        if (ev == EV_FLD + 4)
            msg_entry();
        const int au = (int)out;
        f[0] = f0[au];
        f[3] = f3[au];
        const int due = run && (int32_t)(HAL_GetTick() - t0) >= 0;
        if (ev == EV_NONE && !due)
            continue;
        s_act = run ? "STOP" : "START";
        w_frame();
        UI_TextC(FONT_FRANBIG, 0, 112, UI_W, 34, s_msg, UI_TXT);
        big(160, due ? "Sending" : (run ? "Pause" : "Off"), due ? UI_ACC : UI_SUB);
        say(16, 214, UI_SUB, au ? "Headphone output: for listening, or to the input of a transmitter." : "Output S2, square wave: a low-pass filter is needed before an antenna.");
        say(16, 232, UI_SUB, "Send only on bands and with a power your licence allows.");
        UI_End();
        if (!due)
            continue;
        const int n = morse_units(s_msg, u, sizeof u);
        const float dot = 1200 / (float)wpm; // ms
        s_stop = 0;
        if (au)
        {
            const int ds = (int)(48 * dot);
            int pos = 0;
            uint32_t end = 0; // the sound kept ahead has been played
            SND_StreamStart();
            while (!send_wait(HAL_GetTick()) && !(end && (int32_t)(HAL_GetTick() - end) >= 0))
            {
                key_audio(u, n, &pos, ds, (float)tone, (float)(lev * 0.01 * 0.3 * 32767)); // more is distorted in the headphones
                if (!end && pos >= n * ds)
                    end = (HAL_GetTick() + 200) | 1;
            }
            SND_StreamStop();
        }
        else
        {
            CLK2_drive = (uint8_t)p;
            GEN_SetMeasurementFreq(0);
            GEN_SetClk2Freq((uint32_t)(fq * 1e6 + 0.5));
            HS_SetPower(2, CLK2_drive, 1);
            si5351_Key(0);
            t0 = HAL_GetTick() + 50;
            for (int i = 0; i < n && !send_wait(t0 + (uint32_t)(i * dot)); i++)
                if (i == 0 || u[i] != u[i - 1])
                    si5351_Key(u[i]);
            GEN_SetMeasurementFreq(0); // off
        }
        if (s_stop)
        {
            run = 0;
            TOUCH_WaitRelease();
        }
        t0 = HAL_GetTick() + (uint32_t)(gap * 1000);
        s_act = run ? "STOP" : "START";
        w_frame();
        UI_TextC(FONT_FRANBIG, 0, 112, UI_W, 34, s_msg, UI_TXT);
        big(160, run ? "Pause" : "Off", UI_SUB);
        UI_End();
    }
    w_close();
}

// ITA2 codes with the shifts; returns the number of codes
static int ita2(const char *s, uint8_t *o, int max)
{
    int n = 0, figs = 0;
    o[n++] = 31;
    for (; *s && n < max - 1; s++)
        for (int k = 1; k < 31; k++)
        {
            const int l = s_ita_l[k] == *s, g = s_ita_f[k] == *s;
            if (!l && !g)
                continue;
            if (!(figs ? g : l))
            {
                figs = !figs;
                o[n++] = figs ? 27 : 31;
            }
            o[n++] = (uint8_t)k;
            if (*s == ' ')
                figs = 0; // the receivers go back to letters after a space
            break;
        }
    return n;
}

// The codes as two tones in the headphones, without jumps of the phase
static void rtty_audio(const uint8_t *c, int n, float baud, float mark, float space, float amp)
{
    const float half = 24000 / baud;      // samples of half a bit; a character has 15
    const int lead = 24000;               // 0.5 s of mark first
    const int all = lead + (int)(n * 15 * half);
    int pos = 0;
    float ph = 0, env = 0;
    uint32_t end = 0; // the sound kept ahead has been played
    SND_StreamStart();
    while (!send_wait(HAL_GetTick()) && !(end && (int32_t)(HAL_GetTick() - end) >= 0))
    {
        for (int left = SND_StreamRoom(); left > 0;)
        {
            int16_t b[256];
            const int m = left > 256 ? 256 : left;
            for (int i = 0; i < m; i++)
            {
                int v = 1;
                if (pos >= lead && pos < all)
                {
                    const int h = (int)((pos - lead) / half), k = h % 15 / 2; // start, 5 bits, stop of 1.5 bits
                    v = h / 15 >= n || k >= 6 ? 1 : (k == 0 ? 0 : c[h / 15] >> (k - 1) & 1);
                }
                env += ((pos < all ? 1.0f : 0.0f) - env) * 0.005f;
                pos += pos < all;
                ph += 2 * PIf * (v ? mark : space) / 48000;
                if (ph > 2 * PIf)
                    ph -= 2 * PIf;
                b[i] = (int16_t)(amp * env * sinf(ph));
            }
            SND_StreamWrite(b, m);
            left -= m;
        }
        if (!end && pos >= all)
            end = (HAL_GetTick() + 300) | 1;
    }
    SND_StreamStop();
}

void P3_RttyTx(void)
{
    static double fq = 14.08, sh = 0, bd = 0, p = 3, out = 0, tone = 2125, lev = 30;
    static const FLD f0[2] = {F_ONE("Mark, MHz", &fq, CFG_PARAM_P3_RTTY), {"Mark, Hz", &tone, 300, 3000, 0}};
    static const FLD f3[2] = {{"Level", &p, 0, 3, 0, s_ma, 4}, {"Level, %", &lev, 1, 100, 0}};
    FLD f[] = {f0[(int)out], {"Shift, Hz", &sh, 0, 3, 0, s_shift_txt, 4}, {"Baud", &bd, 0, 2, 0, s_baud_txt, 3}, f3[(int)out], {"TEXT"}, {"Output", &out, 0, 1, 0, s_out, 2}};
    msg_file(0);
    W_OPEN("RTTY transmit", f, "SEND");
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        if (ev == EV_NONE)
            continue;
        f_ok(&fq, NULL);
        if (ev == EV_FLD + 4)
            msg_entry();
        const int au = (int)out;
        f[0] = f0[au];
        f[3] = f3[au];
        s_act = ev == EV_ACT ? "STOP" : "SEND";
        w_frame();
        UI_TextC(FONT_FRANBIG, 0, 112, UI_W, 34, s_msg, UI_TXT);
        big(160, ev == EV_ACT ? "Sending" : "Off", ev == EV_ACT ? UI_ACC : UI_SUB);
        say(16, 214, UI_SUB, au ? "Headphone output: for listening, or to the input of a transmitter (LSB)." : "Output S2, square wave: a low-pass filter is needed before an antenna.");
        say(16, 232, UI_SUB, au ? "Space is higher than mark: in LSB lower on the air, as usual." : "Space is lower than mark, as usual on the air.");
        UI_End();
        if (ev != EV_ACT)
            continue;
        char t[2 * MSG + 24];
        uint8_t c[2 * sizeof t];
        snprintf(t, sizeof t, "\r\nRYRYRYRY %s\r\n", s_msg);
        const int n = ita2(t, c, sizeof c);
        s_stop = 0;
        if (au)
            rtty_audio(c, n, s_baud[(int)bd], (float)tone, (float)(tone + s_shift[(int)sh]), (float)(lev * 0.01 * 0.3 * 32767));
        else
        {
            const uint32_t m = (uint32_t)(fq * 1e6 + 0.5), s = m - (uint32_t)s_shift[(int)sh];
            const float bit = 1000 / s_baud[(int)bd];
            float at = 500; // ms; begins with mark
            CLK2_drive = (uint8_t)p;
            GEN_SetMeasurementFreq(0);
            GEN_SetClk2Freq(m);
            HS_SetPower(2, CLK2_drive, 1);
            const uint32_t t0 = HAL_GetTick();
            for (int i = 0; i < n && !s_stop; i++)
            {
                int was = 1;
                for (int b = 0; b < 7; b++) // start, 5 bits, stop
                {
                    if (send_wait(t0 + (uint32_t)(at + 0.5f)))
                        break;
                    const int v = b == 0 ? 0 : (b == 6 ? 1 : c[i] >> (b - 1) & 1);
                    if (v != was)
                        GEN_SetClk2Freq(v ? m : s);
                    was = v;
                    at += b == 6 ? 1.5f * bit : bit;
                }
            }
            send_wait(t0 + (uint32_t)at);
            GEN_SetMeasurementFreq(0);
        }
        TOUCH_WaitRelease();
        s_act = "SEND";
        w_frame();
        UI_TextC(FONT_FRANBIG, 0, 112, UI_W, 34, s_msg, UI_TXT);
        big(160, s_stop ? "Stopped" : "Sent", UI_GOOD);
        UI_End();
    }
    w_close();
}

void P3_CwTrainer(void)
{
    static const char koch[] = "KMRSUAPTLOWINJEF0YVG5/Q9ZH38B?427C1D6X";
    static double wpm = 18, lev = 5;
    static uint8_t u[32];
    char lab[4][2] = {"", "", "", ""};
    FLD f[] = {{"WPM", &wpm, 5, 40, 0}, {"Letters", &lev, 4, sizeof koch - 1, 0}, {lab[0]}, {lab[1]}, {lab[2]}, {lab[3]}};
    int good = 0, all = 0, cur = 0, n = 0, pos = 0, wrong = 0, fresh = 1;
    uint32_t next = 0; // tick of the next letter, 0: waits for the answer
    srand(HAL_GetTick());
    W_OPEN("CW trainer", f, "REPEAT");
    SND_StreamStart();
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        const int ans = ev - EV_FLD - 2;
        if (ev == EV_FLD || ev == EV_FLD + 1)
            fresh = 1;
        if (next && (int32_t)(HAL_GetTick() - next) >= 0)
            fresh = 1;
        if (ans >= 0 && ans < 4 && !next)
        {
            all += !wrong;
            if (ans == cur)
            {
                good += !wrong;
                next = (HAL_GetTick() + 500) | 1;
            }
            wrong = ans != cur;
        }
        if (fresh)
        { // four different letters, one of them is played
            for (int i = 0; i < 4; i++)
            {
                int same;
                do
                {
                    lab[i][0] = koch[rand() % (int)lev];
                    same = 0;
                    for (int j = 0; j < i; j++)
                        same |= lab[j][0] == lab[i][0];
                } while (same);
            }
            cur = rand() & 3;
            next = fresh = wrong = 0;
        }
        else if (ev == EV_NONE)
            goto sound;
        if (ev == EV_ACT || (ans >= 0 && wrong) || (!next && (ans < 0 || ans > 3)))
        { // play
            n = morse_units(lab[cur], u, sizeof u);
            pos = 0;
        }
        if (ev >= EV_FLD && ev <= EV_FLD + 1)
            SND_StreamStart();
        w_frame();
        big(112, next ? "Right!" : (wrong ? "No, listen again" : "Which letter is it?"), next ? UI_GOOD : (wrong ? UI_WARN : UI_TXT));
        row(3, "Right answers", UI_TXT, "%d of %d", good, all);
        say(16, 214, UI_SUB, "Headphones. The four buttons on the right are the answers.");
        say(16, 232, UI_SUB, "Letters: how many to learn, in the order of Koch (K M R S U A ...).");
        UI_End();
    sound:
        key_audio(u, n, &pos, (int)(48000 * 1.2 / wpm), 700, 4000);
    }
    SND_StreamStop();
    w_close();
}

//==============================================================================
//                              Observing a band
//==============================================================================
void P3_Ncdxf(void)
{
    static const char *const call[18] = {"4U1UN", "VE8AT", "W6WX", "KH6RS", "ZL6B", "VK6RBP", "JA2IGY", "RR9O", "VR2B", "4S7B", "ZS6DN", "5Z4B", "4X6TU", "OH2B", "CS3B", "LU4AA", "OA4B", "YV5B"};
    static const char *const where[18] = {"New York", "Canada", "California", "Hawaii", "N. Zealand", "Australia", "Japan", "Russia", "Hong Kong", "Sri Lanka", "S. Africa", "Kenya", "Israel", "Finland", "Madeira", "Argentina", "Peru", "Venezuela"};
    static const char *const bo[5] = {"14.100", "18.110", "21.150", "24.930", "28.200"};
    static const uint32_t bf[5] = {14100000, 18110000, 21150000, 24930000, 28200000};
    static double band = 0;
    static float lv[5][18]; // dBm, 0: not yet
    static int32_t corr;    // ms added to the clock by SYNC
    const FLD f[] = {{"Band, MHz", &band, 0, 4, 0, bo, 5}, {"SYNC: tap at :00"}, {"CLEAR"}};
    uint32_t base = HAL_GetTick(), t;
    uint8_t sec = 0;
    int slot = -1;
    W_OPEN("NCDXF beacons", f, NULL);
    // the clock once at the start, then the tick: only minutes and seconds count, so any time zone will do
    if (RTCpresent)
    {
        short ap;
        getTime(&t, &sec, &ap, 0);
    }
    else
        t = GetInternTime(&sec);
    const uint32_t ms0 = (t % 100 * 60 + sec) * 1000;
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        int32_t ms = (int32_t)((ms0 + (HAL_GetTick() - base)) % 180000) + corr;
        if (ev == EV_FLD + 1)
        { // to the nearest full minute
            const int32_t r = ((ms % 60000) + 60000) % 60000;
            corr += r < 30000 ? -r : 60000 - r;
            ms += r < 30000 ? -r : 60000 - r;
        }
        if (ev == EV_FLD + 2)
            memset(lv, 0, sizeof lv);
        ms = ((ms % 180000) + 180000) % 180000;
        const int s = ms / 10000, b = (int)band, on = (s - b + 18) % 18;
        rx_take(bf[b]);
        const float d = DBM(rx_amp(64)); // 750 Hz
        if (s != slot || ev != EV_NONE)
            slot = s; // the first block of a slot may still hold the last beacon
        else if (lv[b][on] == 0 || d > lv[b][on])
            lv[b][on] = d;
        w_frame();
        say(12, 94, UI_ACC, "%s  %s", call[on], where[on]);
        say(220, 94, UI_TXT, "%.0f dBm", (double)d);
        say(300, 94, UI_SUB, "%d:%02d of 3:00, next in %d s", (int)(ms / 60000), (int)(ms / 1000 % 60), (int)(10 - ms / 1000 % 10));
        for (int i = 0; i < 18; i++)
        {
            const int x = 10 + i / 6 * 156, y = 116 + i % 6 * 25;
            if (i == on)
                UI_Box(x - 4, y - 3, 152, 22, UI_TILE, UI_ACC, 1);
            UI_Text(FONT_FRAN, x, y, call[i], i == on ? UI_ACC : UI_TXT);
            if (lv[b][i] != 0)
            {
                const int w = (int)((lv[b][i] + 110) * 50 / 60);
                say(x + 60, y, UI_SUB, "%.0f", (double)lv[b][i]);
                LCD_FillRect(LCD_MakePoint(x + 92, y + 4), LCD_MakePoint(x + 92 + (w < 0 ? 0 : (w > 50 ? 50 : w)), y + 12), UI_BTN_ICO);
            }
        }
        UI_End();
        Sleep(20);
    }
    w_close();
}

void P3_BandNoise(void)
{
    enum { NB = 16, NS = 24 };
    static float v[NB];
    static int n;
    w_open("Band noise", NULL, 0, "SCAN");
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        if (ev == EV_NONE)
            continue;
        if (ev == EV_ACT)
        {
            n = 0;
            for (int i = 0; i < NB && GetLower(i) && GetLower(i) < 150000000 && !s_exit; i++)
            {
                float s[NS];
                for (int k = 0; k < NS && !scan_stop(i * NS + k, NB * NS); k++)
                {
                    rx_take(GetLower(i) + (GetUpper(i) - GetLower(i)) / (NS + 1) * (k + 1));
                    s[k] = rx_amp(8);
                }
                if (s_exit)
                    break;
                qsort(s, NS, sizeof *s, cmp_f);
                v[n++] = DBM(s[NS / 4]) - 4; // the quiet quarter, between the stations; 6 -> 2.4 kHz
            }
        }
        w_frame();
        if (n == 0)
        {
            say(12, 100, UI_TXT, "Antenna to S1, no transmitter near, then SCAN.");
            say(12, 120, UI_SUB, "Shows the noise of every amateur band as an SSB receiver hears it (2.4 kHz).");
        }
        for (int i = 0; i < n; i++)
        {
            const uint32_t k = GetLower(i) / 1000;
            const int x = 8 + i % 2 * 236, y = 60 + i / 2 * 24, w = (int)(v[i] + 120);
            const float s = 9 + (v[i] + (k > 30000 ? 93 : 73)) / 6; // S9 = -73 dBm, above 30 MHz -93 dBm
            say(x, y, UI_TXT, "%lu.%03lu", (unsigned long)(k / 1000), (unsigned long)(k % 1000));
            say(x + 60, y, UI_SUB, "%.0f dBm", (double)v[i]);
            if (s <= 9)
                say(x + 118, y, UI_ACC, "S%.0f", (double)fmaxf(s, 0));
            else
                say(x + 118, y, UI_WARN, "S9+%.0f", (double)(s - 9) * 6);
            LCD_FillRect(LCD_MakePoint(x + 164, y + 3), LCD_MakePoint(x + 164 + (w < 1 ? 1 : (w > 64 ? 64 : w)), y + 12), s > 9 ? UI_WARN : UI_BTN_ICO);
        }
        if (n)
            say(12, 252, UI_SUB, "The noise of the analyzer itself: the reading with the antenna taken off.");
        UI_End();
    }
    w_close();
}

// Level at f, dBm, mean power of n blocks of 85 ms; -200 = stopped
static float rx_mean(double mhz, int n)
{
    float p = 0;
    rx_take((uint32_t)(mhz * 1e6 + 0.5));
    for (int i = 0; i < n; i++)
    {
        if (scan_stop(i, n))
            return -200;
        rx_take((uint32_t)(mhz * 1e6 + 0.5));
        const float a = rx_amp(8);
        p += a * a / n;
    }
    return DBM(sqrtf(p));
}

void P3_Pattern(void)
{
    static double fq = 14.2, st = 2;
    static const char *const so[5] = {"5", "10", "15", "30", "45"};
    static const int sv[5] = {5, 10, 15, 30, 45};
    static float v[72];
    static int n;
    const FLD f[] = {F_ONE("MHz", &fq, CFG_PARAM_P3_PATTERN), {"Step, deg", &st, 0, 4, 0, so, 5}, {"UNDO"}, {"CLEAR"}};
    W_OPEN("Pattern", f, "MEASURE");
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        if (ev == EV_NONE)
            continue;
        f_ok(&fq, NULL);
        const int step = sv[(int)st], N = 360 / step;
        if (ev == EV_FLD || ev == EV_FLD + 1 || ev == EV_FLD + 3)
            n = 0;
        if (ev == EV_FLD + 2 && n > 0)
            n--;
        if (ev == EV_ACT && n < N)
        {
            const float d = rx_mean(fq, 6);
            if (!s_exit)
                v[n++] = d;
        }
        w_frame();
        enum { CX = 384, CY = 180, R = 82 };
        for (int r = R; r > 0; r -= R / 3 + 1)
            LCD_Circle(LCD_MakePoint(CX, CY), r, UI_EDGE);
        LCD_HLine(LCD_MakePoint(CX - R, CY), 2 * R, UI_EDGE);
        LCD_VLine(LCD_MakePoint(CX, CY - R), 2 * R, UI_EDGE);
        if (n < N)
            say(12, 98, UI_ACC, "Turn the antenna to %d deg, MEASURE", n * step);
        else
            say(12, 98, UI_GOOD, "Complete");
        if (n)
        {
            int m = 0;
            for (int i = 1; i < n; i++)
                if (v[i] > v[m])
                    m = i;
            int xo = 0, yo = 0;
            for (int i = 0; i <= n && (i < n || n == N); i++)
            { // 0 deg up, clockwise; the edge = the strongest, the middle = 30 dB less
                const float d = 1 + (v[i % n] - v[m]) / 30, a = i * step * PIf / 180, r = R * (d < 0 ? 0 : d);
                const int x = CX + (int)(r * sinf(a)), y = CY - (int)(r * cosf(a));
                if (i)
                    LCD_Line(LCD_MakePoint(xo, yo), LCD_MakePoint(x, y), UI_BTN_ICO);
                LCD_FillCircle(LCD_MakePoint(x, y), 2, i % n == m ? UI_ACC : UI_BTN_ICO);
                xo = x;
                yo = y;
            }
            row(1, "Last", UI_TXT, "%.1f dBm", (double)v[n - 1]);
            row(2, "Strongest", UI_TXT, "%d deg", m * step);
            if (n == N)
            {
                if (N % 2 == 0)
                    row(3, "Front / back", UI_ACC, "%.1f dB", (double)(v[m] - v[(m + N / 2) % N]));
                float w = 0;
                int ok = 1;
                for (int s = -1; s <= 1; s += 2)
                { // -3 dB on both sides
                    int k = 1;
                    while (k < N && v[(m + s * k + N * k) % N] > v[m] - 3)
                        k++;
                    ok &= k < N;
                    const float a = v[(m + s * (k - 1) + N * k) % N], b = v[(m + s * k + N * k) % N];
                    w += (k - 1 + (a - v[m] + 3) / (a - b + 1e-6f)) * step;
                }
                if (ok)
                    row(4, "Beam width -3 dB", UI_TXT, "%.0f deg", (double)w);
            }
        }
        say(12, 232, UI_SUB, "A steady transmitter some wave-");
        say(12, 248, UI_SUB, "lengths away, 30 dB to the middle.");
        UI_End();
    }
    w_close();
}

void P3_AbTest(void)
{
    static double fq = 14.2;
    static float v[2][NP];
    static int n[2];
    const FLD f[] = {F_ONE("MHz", &fq, CFG_PARAM_P3_AB), {"MEASURE A"}, {"MEASURE B"}, {"CLEAR"}};
    W_OPEN("Antenna A / B", f, NULL);
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        if (ev == EV_NONE)
            continue;
        f_ok(&fq, NULL);
        if (ev == EV_FLD || ev == EV_FLD + 3)
            n[0] = n[1] = 0;
        const int k = ev - EV_FLD - 1;
        if ((k == 0 || k == 1) && n[k] < NP)
        {
            const float d = rx_mean(fq, 24); // 2 s: over the fading
            if (!s_exit)
                v[k][n[k]++] = d;
        }
        float m[2] = {0, 0};
        w_frame();
        for (int i = 0; i < 2; i++)
        {
            float lo = 200, hi = -200;
            for (int j = 0; j < n[i]; j++)
            {
                m[i] += v[i][j] / n[i];
                lo = fminf(lo, v[i][j]);
                hi = fmaxf(hi, v[i][j]);
            }
            if (n[i])
                row(i, i ? "Antenna B" : "Antenna A", UI_TXT, "%.1f dBm,  %d x,  %.1f ... %.1f", (double)m[i], n[i], (double)lo, (double)hi);
            else
                row(i, i ? "Antenna B" : "Antenna A", UI_SUB, "not measured");
        }
        if (n[0] && n[1])
        {
            char s[40];
            const float d = m[0] - m[1];
            snprintf(s, sizeof s, fabsf(d) < 0.5f ? "The same" : "%c is better by %.1f dB", d > 0 ? 'A' : 'B', (double)fabsf(d));
            big(160, s, UI_ACC);
        }
        say(16, 214, UI_SUB, "Change the antennas in turn and measure each several times: A B A B ...");
        say(16, 232, UI_SUB, "One measurement takes 2 s. The signal should be a steady carrier.");
        UI_End();
    }
    w_close();
}

//==============================================================================
//                                 Workshop
//==============================================================================
void P3_Trap(void)
{
    static double a = 1, b = 41;
    const FLD f[] = {F_RANGE(&a, &b, CFG_PARAM_P3_TRAP)};
    int ok = 0;
    double f0 = 0, l = 0, rp = 0;
    W_OPEN("Trap", f, "SCAN");
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        if (ev == EV_NONE)
            continue;
        f_ok(&a, &b);
        const double df = (b - a) / (NP - 1);
        if (ev == EV_ACT)
        {
            f0 = 0;
            ok = scan_z(a, b, NP, s_z);
            int m = -1;
            for (int i = 1; ok && i < NP; i++) // inductive below the resonance, capacitive above
                if (cimagf(s_z[i - 1]) > 0 && cimagf(s_z[i]) <= 0 && cabsf(s_z[i]) > 100 && (m < 0 || cabsf(s_z[i]) > cabsf(s_z[m])))
                    m = i;
            if (m > 0)
            { // again, 41 points between the neighbours
                double lo = a + (m - 1.5) * df, d = 2 * df / 40;
                lo = lo < FMIN ? FMIN : lo;
                ok = scan_z(lo, lo + 40 * d, 41, s_z2);
                for (int i = 1; ok && i < 41; i++)
                {
                    const float x0 = cimagf(s_z2[i - 1]), x1 = cimagf(s_z2[i]);
                    if (x0 > 0 && x1 <= 0)
                    {
                        f0 = lo + (i - 1 + x0 / (x0 - x1)) * d;
                        break;
                    }
                }
                for (int i = 0; i < 41; i++)
                    rp = i == 0 ? cabsf(s_z2[0]) : fmax(rp, cabsf(s_z2[i]));
                if (ok && f0 > 0)
                { // far below the resonance X = w L / (1 - (f / f0)^2)
                    const double fl = fmax(f0 / 2, FMIN);
                    l = cimagf(z_at(fl)) * (1 - fl * fl / (f0 * f0)) / (2 * PId * fl); // uH
                    GEN_SetMeasurementFreq(0);
                }
            }
        }
        else if (ev != EV_CUR)
            ok = 0;
        w_frame();
        if (!ok)
            row(1, NULL, UI_SUB, "Trap alone between the contacts of S1, short leads, then SCAN");
        else
        {
            if (f0 > 0 && l > 0)
            {
                const double w = 2 * PId * f0;
                say(12, 94, UI_ACC, "Resonance %.3f MHz", f0);
                say(170, 94, UI_TXT, "L %.3f uH   C %.1f pF", l, 1e6 / (w * w * l));
                say(12, 110, UI_TXT, "Rp %.0f Ohm%s   Q %.0f", rp, rp > 5000 ? " (rough)" : "", rp / (w * l));
            }
            else
                say(12, 94, UI_WARN, "No resonance in this range");
            if (s_cur >= 0)
                say(270, 110, UI_SUB, "%.2f MHz: |Z| %.0f Ohm", a + s_cur * df, (double)cabsf(s_z[s_cur]));
            for (int i = 0; i < NP; i++)
                s_y[i] = log10f(fmaxf(cabsf(s_z[i]), 1));
            plot(s_y, NP, a, b, 1, 3, 1, " MHz");
        }
        UI_End();
    }
    w_close();
}

void P3_Ferrite(void)
{
    static double od = 35.6, id = 22.9, h = 12.7, t = 3; // FT140
    // initial permeability from the data sheets of Fair-Rite and Micrometals
    static const struct { const char *name; float mu; } mix[] = {{"75", 5000}, {"73", 2500}, {"77", 2000}, {"31", 1500}, {"43", 800}, {"52", 250}, {"61", 125}, {"26 iron", 75}, {"67", 40}, {"1 iron", 20}, {"68", 16}, {"2 iron", 10}, {"6 iron", 8.5f}};
    const FLD f[] = {{"Outer, mm", &od, 2, 200, 1}, {"Inner, mm", &id, 1, 199, 1}, {"Height, mm", &h, 1, 200, 1}, {"Turns", &t, 1, 100, 0}};
    enum { N = 101 };
    const double a = 0.5, b = 50.5;
    int ok = 0;
    W_OPEN("Ferrite", f, "SCAN");
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        if (ev == EV_NONE)
            continue;
        if (ev == EV_ACT)
            ok = scan_z(a, b, N, s_z);
        w_frame();
        if (id >= od)
            row(1, NULL, UI_WARN, "The inner diameter must be smaller than the outer one");
        else if (!ok)
            row(1, NULL, UI_SUB, "A few turns on the core, short leads, to S1, then SCAN");
        else
        {
            const double l0 = 0.2e-3 * t * t * h * log(od / id); // uH, the same coil without a core (mm)
            static float y2[N];
            double fx = 0;
            for (int i = 0; i < N; i++)
            {
                const double w = 2 * PId * (a + i * (b - a) / (N - 1)) * l0;
                s_y[i] = (float)(cimagf(s_z[i]) / w);
                y2[i] = (float)(crealf(s_z[i]) / w);
                if (fx == 0 && i && y2[i] > s_y[i])
                    fx = a + i * (b - a) / (N - 1);
            }
            const float mu = median(s_y, 5); // 0.5 .. 2.5 MHz
            int m = 0;
            for (int i = 1; i < (int)(sizeof mix / sizeof *mix); i++)
                if (fabsf(logf(mu / mix[i].mu)) < fabsf(logf(mu / mix[m].mu)))
                    m = i;
            if (mu < 1)
                say(12, 94, UI_WARN, "No core found, check the contacts");
            else
            {
                say(12, 94, UI_ACC, "Permeability %.0f, closest to mix %s (%.0f)", (double)mu, mix[m].name, (double)mix[m].mu);
                if (fx > 0)
                    say(12, 110, UI_TXT, "Losses prevail above %.1f MHz: chokes there", fx);
                else
                    say(12, 110, UI_TXT, "Low losses up to 50 MHz: coils, transformers");
                const int c = s_cur < 0 ? 0 : s_cur;
                say(330, 94, UI_SUB, "%.1f MHz:", a + c * (b - a) / (N - 1));
                say(330, 110, UI_SUB, "u' %.0f  u\" %.0f", (double)s_y[c], (double)y2[c]);
                plot(s_y, N, a, b, 0, 10, 0, " MHz");
            }
        }
        UI_End();
    }
    w_close();
}

void P3_Attenuator(void)
{
    static double a = 1, b = 101;
    static const float std[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 12, 15, 16, 20, 25, 30, 40, 50, 60};
    const FLD f[] = {F_RANGE(&a, &b, CFG_PARAM_P3_ATT)};
    enum { N = 101 };
    int ok = 0;
    if (!OSL_IsTXCorrLoaded())
        OSL_LoadTXCorr();
    if (!OSL_IsTXCorrLoaded())
    {
        WARNING_HOME("No S21 calibration file!", "Please run the S21 (TX) calibration first.");
        return;
    }
    W_OPEN("Attenuator", f, "SCAN");
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        if (ev == EV_NONE)
            continue;
        f_ok(&a, &b);
        if (ev == EV_ACT)
        {
            CLK2_drive = 0; // as in the calibration
            s21_db(a);
            for (ok = 0; ok < N && !scan_stop(ok, N); ok++)
                s_y[ok] = -s21_db(a + ok * (b - a) / (N - 1));
            ok = ok == N;
            GEN_SetMeasurementFreq(0);
        }
        else if (ev != EV_CUR)
            ok = 0;
        w_frame();
        if (!ok)
            row(1, NULL, UI_SUB, "Attenuator (or any two-port) between S2 and S1, then SCAN");
        else
        {
            const float md = median(s_y, N);
            float lo = s_y[0], hi = s_y[0];
            int m = 0;
            for (int i = 0; i < N; i++)
            {
                lo = fminf(lo, s_y[i]);
                hi = fmaxf(hi, s_y[i]);
            }
            for (int i = 1; i < (int)(sizeof std / sizeof *std); i++)
                if (fabsf(md - std[i]) < fabsf(md - std[m]))
                    m = i;
            say(12, 94, UI_ACC, "%.2f dB", (double)md);
            say(100, 94, UI_TXT, "%.2f ... %.2f dB in this range", (double)lo, (double)hi);
            say(12, 110, UI_TXT, "Power left %.3g %%", 100 * pow(10, -md / 10));
            if (fabsf(md - std[m]) < 1)
                say(160, 110, UI_GOOD, "%.0f dB pad %+.2f dB", (double)std[m], (double)(md - std[m]));
            if (s_cur >= 0)
                say(320, 110, UI_SUB, "%.2f MHz: %.2f dB", a + s_cur * (b - a) / (N - 1), (double)s_y[s_cur]);
            plot(s_y, N, a, b, md - 1, md + 1, 0, " MHz");
        }
        UI_End();
    }
    w_close();
}

void P3_BandInfo(void)
{
    static const char *const bo[11] = {"160 m", "80 m", "60 m", "40 m", "30 m", "20 m", "17 m", "15 m", "12 m", "10 m", "6 m"};
    static const char *const what[7] = {"CW QRP", "WSPR (dial, USB)", "FT8 (dial, USB)", "FT4 (dial, USB)", "SSTV", "SSB QRP", "NCDXF beacons"};
    static const float fq[11][7] = {// MHz, IARU region 1 and common use; 0: none
        {1.836f, 1.8366f, 1.840f, 0, 0, 0, 0}, {3.560f, 3.5686f, 3.573f, 3.575f, 3.735f, 3.690f, 0}, {0, 5.3647f, 5.357f, 0, 0, 0, 0}, {7.030f, 7.0386f, 7.074f, 7.0475f, 7.165f, 7.090f, 0},
        {10.116f, 10.1387f, 10.136f, 10.140f, 0, 0, 0}, {14.060f, 14.0956f, 14.074f, 14.080f, 14.230f, 14.285f, 14.100f}, {18.086f, 18.1046f, 18.100f, 18.104f, 0, 18.130f, 18.110f},
        {21.060f, 21.0946f, 21.074f, 21.140f, 21.340f, 21.285f, 21.150f}, {24.906f, 24.9246f, 24.915f, 24.919f, 0, 24.950f, 24.930f}, {28.060f, 28.1246f, 28.074f, 28.180f, 28.680f, 28.360f, 28.200f},
        {50.060f, 50.293f, 50.313f, 50.318f, 50.510f, 0, 0}};
    static double band = 5;
    float sw[7] = {0};
    const FLD f[] = {{"Band", &band, 0, 10, 0, bo, 11}};
    W_OPEN("Band info", f, "SWR");
    for (int ev = EV_CUR; ev != EV_EXIT; ev = w_poll())
    {
        if (ev == EV_NONE)
            continue;
        const float *q = fq[(int)band];
        if (ev == EV_FLD)
            memset(sw, 0, sizeof sw);
        for (int i = 0; ev == EV_ACT && i < 7; i++)
            sw[i] = q[i] > 0 ? swr_of(z_at(q[i])) : 0;
        GEN_SetMeasurementFreq(0);
        w_frame();
        for (int i = 0, k = 0; i < 7; i++)
            if (q[i] > 0)
            {
                const int y = 98 + k++ * 20;
                say(16, y, UI_SUB, "%s", what[i]);
                say(190, y, UI_TXT, "%.4f MHz", (double)q[i]);
                if (sw[i] > 0)
                    say(320, y, swr_col(sw[i]), sw[i] > 50 ? "SWR > 50" : "SWR %.2f", (double)sw[i]);
            }
        say(16, 246, UI_SUB, "Region 1 and common use. SWR measures the antenna at S1 there.");
        UI_End();
    }
    w_close();
}

// A list higher than the screen, drawn once into s_list (whole rows of the screen, turned with
// it) and copied from there by DMA2D in every frame: it follows the finger at the full frame rate
#define LIST_Y (UI_BAR_H + 3)
#define LIST_H (UI_H - LIST_Y)
#define LIST_ROW 24
static uint32_t *s_list;
static int s_list_h, s_list_moved;
static float s_list_off;

// moving: only into the buffer shown next; the last frame of a move goes into both
static void list_show(int moving)
{
    const int off = (int)(s_list_off + 0.5f), rot = LCD_Get_Orientation() ? 1 : 0;
    const int y = rot ? 0 : LIST_Y;
    LCD_BeginFrame();
    uint32_t *fb = LCD_BeginRaw(); // waits until the previous frame is on the screen
    LCD_DMA2D_CopyStart(s_list + (rot ? s_list_h - LIST_H - off : off) * UI_W, fb + y * UI_W, UI_W, LIST_H, UI_W, UI_W);
    LCD_DMA2D_Wait();
    if (moving)
        LCD_EndRawNoCopy(0, y, UI_W - 1, y + LIST_H - 1);
    else
        LCD_EndRaw(0, y, UI_W - 1, y + LIST_H - 1);
    const int h = LIST_H * LIST_H / s_list_h, b = LIST_Y + (LIST_H - h) * off / (s_list_h - LIST_H);
    LCD_FillRect(LCD_MakePoint(UI_W - 4, b), LCD_MakePoint(UI_W - 2, b + h - 1), UI_SUB);
    LCD_EndFrame();
    s_list_moved = moving;
}

static int list_move(float d)
{
    const float o = s_list_off, m = (float)(s_list_h - LIST_H);
    s_list_off = fmaxf(0, fminf(m, o + d));
    return s_list_off != o;
}

// w_poll() of a window with the list
static int list_poll(void)
{
    static float v; // px per ms
    static int drag, y0;
    static uint32_t t0;
    LCDPoint p;
    if (!s_list)
        return w_poll();
    const uint32_t t = HAL_GetTick();
    const float dt = (float)(t - t0);
    const int down = TOUCH_Poll(&p);
    if (down && (drag || p.y >= LIST_Y))
    {
        if (drag && dt < 12) // more often than the panel measures: the speed would be wrong
            return EV_NONE;
        if (drag)
        {
            const int d = y0 - (int)p.y;
            v += ((float)d / dt - v) * 0.4f;
            if (list_move((float)d))
                list_show(1);
        }
        else
            v = 0;
        y0 = p.y;
        t0 = t;
        drag = 1;
        Sleep(0);
        return EV_NONE;
    }
    if (drag)
    {
        drag = 0;
        t0 = t;
        return EV_NONE;
    }
    if (!down && fabsf(v) > 0.02f)
    { // runs on and slows down
        if (dt > 0)
        {
            const int more = list_move(v * dt);
            v = more ? v * expf(-dt / 300) : 0;
            t0 = t;
            list_show(1);
        }
        Sleep(0);
        return EV_NONE;
    }
    v = 0;
    if (s_list_moved)
        list_show(0);
    return w_poll();
}

// The rows drawn by draw(i, y) for i = 0 .. n - 1, higher than LIST_H together. Uses the hidden buffer: call
// inside LCD_BeginFrame, then draw the window. 0: no memory
static int list_make(int n, void (*draw)(int i, int y))
{
    const int per = LIST_H / LIST_ROW, rot = LCD_Get_Orientation() ? 1 : 0;
    s_list_h = n * LIST_ROW + 8;
    s_list_off = 0;
    s_list = SDRH_malloc(s_list_h * UI_W * 4);
    if (!s_list)
        return 0;
    LCD_DMA2D_Wait();
    for (int y = 0, a = 0; a < s_list_h; a += per * LIST_ROW, y += per)
    {
        const int h = s_list_h - a < per * LIST_ROW ? s_list_h - a : per * LIST_ROW;
        LCD_FillAll(UI_BG); // a screen of rows at a time
        for (int i = y; i < y + per && i < n; i++)
            draw(i, LIST_Y + (i - y) * LIST_ROW + 6);
        const uint32_t *fb = LCD_BeginRaw();
        LCD_DMA2D_CopyStart(fb + (rot ? UI_H - LIST_Y - h : LIST_Y) * UI_W, s_list + (rot ? s_list_h - a - h : a) * UI_W, UI_W, h, UI_W, UI_W);
        LCD_DMA2D_Wait();
        LCD_EndRaw(1, 1, 0, 0); // only read
    }
    return 1;
}

enum { SELF_N = 14 };
static char s_self[SELF_N][44];
static int s_self_ok[SELF_N]; // 1 good, 0 only a note, -1 bad
static void self_row(int i, int y)
{
    static const char *const name[SELF_N] = {"SD card", "HW calibration", "OSL calibration", "S21 calibration", "Clock", "Battery", "Generator and detector", "Receiver noise", "Codec, microphones", "SDRAM", "IP address", "Free RAM", "Free SDRAM", "Screen refresh"};
    const int ok = s_self_ok[i];
    say(12, y, UI_SUB, "%s", name[i]);
    say(180, y, ok > 0 ? UI_GOOD : (ok ? UI_WARN : UI_ACC), "%s", ok > 0 ? "OK" : (ok ? "BAD" : "note"));
    say(224, y, UI_TXT, "%s", s_self[i]);
}

void P3_SelfTest(void)
{
    extern char __heap_start__, __sdram_heap_end__, *heap_end;
    char (*const t)[44] = s_self;
    int *const st = s_self_ok;
    w_open("Self test", NULL, 0, "TEST");
    for (int ev = EV_CUR; ev != EV_EXIT; ev = list_poll())
    {
        if (ev == EV_NONE)
            continue;
        if (ev == EV_ACT)
        {
            int i = 0;
            FATFS *fs;
            DWORD fre = 0;
            unsigned char sec;
            uint32_t tm;
            short ap;
            SDRH_free(s_list);
            s_list = NULL;
            TOUCH_WaitRelease();
            const float fps = CUBE_Fps(2000);
            w_frame();
            UI_Toast("Testing...", UI_ACC);
            UI_End();
            const FRESULT r = f_getfree("", &fre, &fs);
            st[i] = r == FR_OK ? 1 : -1;
            if (r == FR_OK)
                snprintf(t[i++], sizeof *t, "%lu MB free", (unsigned long)((uint64_t)fre * fs->csize / 2048));
            else
                snprintf(t[i++], sizeof *t, "no card or not readable (error %d)", (int)r);
            st[i] = OSL_IsErrCorrLoaded() ? 1 : -1;
            strcpy(t[i], st[i] > 0 ? "loaded" : "missing: run it in CONFIG");
            i++;
            st[i] = OSL_IsSelectedValid() ? (OSL_NeedsRepeat() ? 0 : 1) : -1;
            strcpy(t[i], st[i] > 0 ? "loaded" : (st[i] ? "missing: run it in CONFIG" : "older than the HW calibration"));
            i++;
            if (!OSL_IsTXCorrLoaded())
                OSL_LoadTXCorr();
            st[i] = OSL_IsTXCorrLoaded() ? 1 : 0;
            strcpy(t[i], st[i] ? "loaded" : "missing: only S2 measurements need it");
            i++;
            st[i] = RTCpresent ? 1 : 0;
            if (RTCpresent)
            {
                getTime(&tm, &sec, &ap, 0);
                snprintf(t[i], sizeof *t, "%02d:%02d:%02d", (int)tm / 100, (int)tm % 100, sec);
            }
            else
                strcpy(t[i], "no clock module");
            i++;
            st[i] = VoltFloat > 3.5f ? 1 : 0;
            snprintf(t[i++], sizeof *t, "%.2f V", (double)VoltFloat);
            // open input: the full voltage at the detector on three frequencies
            float lo = 1e9f;
            for (int k = 0; k < 3; k++)
            {
                z_at((const double[]){2, 14.2, 50}[k]);
                lo = fminf(lo, DSP_MeasuredMagVmv());
            }
            st[i] = lo > 1 ? 1 : -1;
            snprintf(t[i], sizeof *t, st[i] > 0 ? "%.0f mV" : "no signal (%.2f mV)", (double)lo);
            i++;
            rx_take(14200000);
            const float n = DBM(rx_amp(8));
            st[i] = n < -50 ? 1 : 0;
            snprintf(t[i], sizeof *t, st[i] ? "%.0f dBm" : "%.0f dBm: high, is an antenna connected?", (double)n);
            i++;
            GEN_SetMeasurementFreq(0);
            { // the microphones always hear something
                float x, m = 0;
                memset(s_mic, 0, sizeof s_mic);
                const int ok = SND_MicStart(s_mic, MIC_N);
                s_rd = s_wr = 0;
                s_mic_t = HAL_GetTick();
                for (const uint32_t t0 = HAL_GetTick(); ok && HAL_GetTick() - t0 < 400;)
                    while (mic_get(&x))
                        m = fmaxf(m, fabsf(x));
                BSP_AUDIO_IN_Stop(CODEC_PDWN_SW);
                DSP_Init();
                st[i] = m > 0 ? 1 : -1;
                strcpy(t[i], !ok ? "codec does not answer" : (m > 0 ? "working" : "no sound"));
                i++;
            }
            {
                volatile uint32_t *p = (volatile uint32_t *)s_fin;
                int bad = 0;
                for (int k = 0; k < LAST_N; k++)
                    p[k] = k * 2654435761u;
                for (int k = 0; k < LAST_N; k++)
                    bad += p[k] != k * 2654435761u;
                st[i] = bad ? -1 : 1;
                snprintf(t[i], sizeof *t, bad ? "%d errors" : "16 kB written and read", bad);
                i++;
            }
            const char *ip = NET_StatusText(); // address, or why there is none
            st[i] = strncmp(ip, "http://", 7) == 0;
            snprintf(t[i++], sizeof *t, "%s", !*ip ? "web view is off in CONFIG" : ip + (strncmp(ip, "http://", 7) ? 0 : 7));
            // behind the variables: the part of the heap never used and the rest up to the end of the RAM
            const uint32_t ram = 0x20050000 - (uint32_t)(heap_end ? heap_end : &__heap_start__);
            st[i] = ram > 8192 ? 1 : 0;
            snprintf(t[i++], sizeof *t, "%lu of 320 kB", (unsigned long)(ram / 1024));
            const uint32_t sd = SDRAM_DEVICE_ADDR + SDRAM_DEVICE_SIZE - (uint32_t)&__sdram_heap_end__ + SDRH_avail();
            st[i] = 1;
            snprintf(t[i++], sizeof *t, "%lu of %lu kB", (unsigned long)(sd / 1024), (unsigned long)(SDRAM_DEVICE_SIZE / 1024));
            st[i] = fps >= 50 ? 1 : 0;
            snprintf(t[i], sizeof *t, "%.1f frames per second", (double)fps);
            LCD_BeginFrame();
            list_make(SELF_N, self_row);
        }
        w_frame();
        if (s_list)
            list_show(0);
        else
            say(12, 100, UI_TXT, ev == EV_ACT ? "Out of memory" : "Take everything off S1 and S2, then TEST.");
        UI_End();
        if (ev == EV_ACT)
            LCD_EndFrame();
    }
    SDRH_free(s_list);
    s_list = NULL;
    w_close();
}
