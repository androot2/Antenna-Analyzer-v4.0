/*
 *   Morse (CW) decoder using the on-board MEMS microphones of the
 *   STM32F746G-Discovery (WM8994 codec, DMIC input, SAI2 + DMA).
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 *
 *   Signal chain:
 *     mic L+R, about 16 kHz -> Goertzel filters 300..1200 Hz every 25 Hz,
 *     256 samples with a Hann window, two sets shifted by half a block, so a
 *     new spectrum comes every 128 samples (8 ms), bandwidth about 125 Hz.
 *   - Tone: the bin with the strongest peaks (or the one the user tapped).
 *   - Key: envelope of the tone bin (and its neighbours) against two
 *     thresholds between the noise floor and the signal peak (hysteresis),
 *     debounced by two blocks.
 *   - Speed: dot length from the recent marks (two clusters: dots and
 *     dashes); if all recent marks are alike, the gaps between them decide.
 *     Gap > 2 dots ends a character, gap > 5 dots ends a word.
 *   - Phrase: the marks and gaps since the last long silence are kept and
 *     decoded again after every character with the newest speed, so the
 *     first characters after a change of speed are corrected on the screen.
 *     A phrase of a single mark is not shown (noise peaks after a silence).
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "stm32f7xx_hal.h"
#include "stm32746g_discovery_audio.h"
#include "LCD.h"
#include "font.h"
#include "touch.h"
#include "ui.h"
#include "config.h"
#include "dsp.h"
#include "gen.h"
#include "crash.h"
#include "ff.h"
#include "morse.h"
#include "net.h"

extern SAI_HandleTypeDef haudio_in_sai;

//==============================================================================
//                                 Constants
//==============================================================================
// Real SAI sample rate for I2S_AUDIOFREQ_16K, see sstv.c
#define FS 15997.02f

#define DMA_HW 49152u // DMA ring, halfwords (2 per sample frame): 1.5 s

#define NBLK 256                  // Goertzel block, samples
#define HOP (NBLK / 2)            // a spectrum every HOP samples
#define T_BLK (HOP * 1000.0f / FS) // ms per spectrum, about 8 ms
#define F_LO 300.0f
#define F_STEP 25.0f
#define NBIN 37 // 300 .. 1200 Hz

#define DOT_MIN 20.0f  // ms, 60 WPM
#define DOT_MAX 400.0f // ms, 3 WPM
#define HIST 10        // recent marks and gaps kept for the speed estimate

// Layout
#define TXT_X 10
#define TXT_Y 52
#define TXT_W 460
#define NLINES 4
#define LINE_H 34
#define LINE_W (TXT_W - 40) // usable text width, px (room for the cursor)
#define LINE_LEN 80
#define INFO_Y 198
#define SPEC_X 10
#define SPEC_Y 230
#define SPEC_W 310
#define SPEC_H 38
#define BAR_W 8
#define BAR_X0 (SPEC_X + (SPEC_W - NBIN * BAR_W) / 2)

#define HIST_SIZE 8192 // decoded text kept for saving

//==============================================================================
//                                 Buffers
//==============================================================================
// SDRAM is not cacheable (MPU), so the DMA buffer needs no cache maintenance.
static uint16_t __attribute__((section(".user_sdram"), aligned(32))) s_dma[DMA_HW];
static char __attribute__((section(".user_sdram"))) s_hist[HIST_SIZE];

//==============================================================================
//                                 State
//==============================================================================
// filter bank
static float s_coef[NBIN];
static float s_win[NBLK];
static float s_q1[2][NBIN], s_q2[2][NBIN]; // two staggered Goertzel sets
static int s_pos[2];                       // sample index within each set's block
static float s_amp[NBIN];                  // last spectrum
static float s_score[NBIN];                // peak hold for the tone search

// tone and key
static int s_tone;      // bin index
static int s_auto = 1;  // search the tone automatically
static float s_sig, s_noise;
static int s_key, s_raw_cnt;
static int s_warm; // blocks left to learn the noise level after a (re)start
static uint32_t s_blk;          // spectrum counter
static uint32_t s_t_on, s_t_off; // block of the last key down / key up

// speed
static float s_dot = 60.0f; // ms
static float s_marks[HIST];
static int s_nmarks, s_imark;
static float s_gaps[HIST];
static int s_ngaps, s_igap;

// phrase: marks since the last long silence (length and gap before, ms)
#define MAXEL 10 // longest character, marks
#define PH 48    // longest phrase, marks
static float s_pl[PH], s_pg[PH];
static int s_np;            // marks in the phrase
static int s_char0;         // first mark of the character being received
static int s_inchar;        // a character is being received
static int s_word_pending;  // a word space may follow
static float s_gap_pending; // gap before the next mark, ms

// text: everything decoded is kept in s_hist; the phrase is its tail from
// s_ph0 and is rewritten when it is decoded again
static int s_hlen, s_saved, s_ph0;
static int s_disp0; // first character shown on the screen (start of a line)
static char s_lines[NLINES][LINE_LEN];
static uint8_t s_dirty[NLINES];
static char s_note[48];

//==============================================================================
//                                 Morse table
//==============================================================================
static const char *const s_table[][2] = {
    {".-", "A"}, {"-...", "B"}, {"-.-.", "C"}, {"-..", "D"}, {".", "E"}, {"..-.", "F"}, {"--.", "G"}, {"....", "H"}, {"..", "I"}, {".---", "J"}, {"-.-", "K"}, {".-..", "L"}, {"--", "M"}, {"-.", "N"}, {"---", "O"}, {".--.", "P"}, {"--.-", "Q"}, {".-.", "R"}, {"...", "S"}, {"-", "T"}, {"..-", "U"}, {"...-", "V"}, {".--", "W"}, {"-..-", "X"}, {"-.--", "Y"}, {"--..", "Z"},
    {"-----", "0"}, {".----", "1"}, {"..---", "2"}, {"...--", "3"}, {"....-", "4"}, {".....", "5"}, {"-....", "6"}, {"--...", "7"}, {"---..", "8"}, {"----.", "9"},
    {".-.-.-", "."}, {"--..--", ","}, {"..--..", "?"}, {"-..-.", "/"}, {"-...-", "="}, {".-.-.", "+"}, {"-....-", "-"}, {"-.--.", "("}, {"-.--.-", ")"}, {".----.", "'"}, {"---...", ":"}, {"-.-.-.", ";"}, {".-..-.", "\""}, {".--.-.", "@"}, {"-.-.--", "!"}, {"..--.-", "_"}, {".-...", "&"},
    {"...-.-", "<SK>"}, {"-.-.-", "<KA>"}, {"...-.", "<SN>"}, {"........", "<HH>"},
};

static const char *lookup(const char *code)
{
    for (unsigned i = 0; i < sizeof(s_table) / sizeof(s_table[0]); i++)
        if (strcmp(code, s_table[i][0]) == 0)
            return s_table[i][1];
    return "*";
}

//==============================================================================
//                                 Text
//==============================================================================
// Break s_hist from s_disp0 into lines of LINE_W pixels (at word boundaries)
// and keep the last NLINES of them on the screen.
static void relayout(void)
{
    static char ln[NLINES + 1][LINE_LEN];
    static int start[NLINES + 1];
    int n, len;

    if (s_disp0 > s_hlen)
        s_disp0 = 0; // text before the screen was rewritten: lay it out again
again:
    n = 0;
    len = 0;
    start[0] = s_disp0;
    ln[0][0] = 0;
    for (int i = s_disp0; i < s_hlen; i++)
    {
        char c = s_hist[i];
        if (c == ' ' && len == 0)
        { // no space at the start of a line
            start[n] = i + 1;
            continue;
        }
        ln[n][len] = c;
        ln[n][len + 1] = 0;
        if (len + 1 < LINE_LEN - 1 && FONT_GetStrPixelWidth(FONT_FRANBIG, ln[n]) <= LINE_W)
        {
            len++;
            continue;
        }
        // too wide: break before the last word, or before this character
        ln[n][len] = 0;
        int cut = len;
        if (c != ' ')
        {
            char *sp = strrchr(ln[n], ' ');
            if (sp && sp != ln[n])
                cut = sp - ln[n];
        }
        if (n == NLINES)
        { // a line too many: the screen starts one line later
            s_disp0 = start[1];
            goto again;
        }
        n++;
        int from = start[n - 1] + cut;
        while (from < i && s_hist[from] == ' ')
            from++;
        start[n] = from;
        ln[n - 1][cut] = 0;
        len = 0;
        ln[n][0] = 0;
        i = from - 1; // go on with the moved word
    }
    if (n == NLINES)
    { // the last line made it one too many
        s_disp0 = start[1];
        goto again;
    }
    for (int k = 0; k < NLINES; k++)
    {
        const char *t = (k <= n) ? ln[k] : "";
        if (strcmp(t, s_lines[k]))
        {
            strcpy(s_lines[k], t);
            s_dirty[k] = 1;
        }
    }
}

static void clear_text(void)
{
    s_hlen = s_saved = s_ph0 = s_disp0 = 0;
    s_np = s_inchar = s_word_pending = 0;
    memset(s_lines, 0, sizeof(s_lines));
    memset(s_dirty, 1, sizeof(s_dirty));
}

//==============================================================================
//                                 Speed
//==============================================================================
static void add_hist(float *buf, int *n, int *i, float v)
{
    buf[*i] = v;
    *i = (*i + 1) % HIST;
    if (*n < HIST)
        (*n)++;
}

// Estimate the dot length from the recent marks (and gaps)
static void update_speed(void)
{
    if (s_nmarks < 2)
        return;
    float mn = 1e9f, mx = 0.0f;
    for (int i = 0; i < s_nmarks; i++)
    {
        if (s_marks[i] < mn)
            mn = s_marks[i];
        if (s_marks[i] > mx)
            mx = s_marks[i];
    }

    float est;
    if (mx >= 2.0f * mn)
    { // dots and dashes: split in two clusters
        float thr = 0.5f * (mn + mx), dot = mn, dash = mx;
        for (int it = 0; it < 4; it++)
        {
            float sd = 0, sh = 0;
            int nd = 0, nh = 0;
            for (int i = 0; i < s_nmarks; i++)
            {
                if (s_marks[i] < thr)
                    sd += s_marks[i], nd++;
                else
                    sh += s_marks[i], nh++;
            }
            if (!nd || !nh)
                break;
            dot = sd / nd;
            dash = sh / nh;
            thr = 0.5f * (dot + dash);
        }
        est = 0.5f * (dot + dash / 3.0f);
    }
    else
    { // all alike: dots or dashes? Compare with the shortest gaps
        if (s_ngaps < 3)
            return;
        float g[HIST];
        memcpy(g, s_gaps, sizeof(float) * s_ngaps);
        for (int i = 1; i < s_ngaps; i++) // insertion sort, few values
            for (int j = i; j > 0 && g[j] < g[j - 1]; j--)
            {
                float t = g[j];
                g[j] = g[j - 1];
                g[j - 1] = t;
            }
        float gap = g[s_ngaps / 4]; // lower quartile: gaps inside characters
        float avg = 0.5f * (mn + mx);
        est = (avg > 2.0f * gap) ? avg / 3.0f : avg;
    }
    s_dot = 0.6f * s_dot + 0.4f * est;
    if (s_dot < DOT_MIN)
        s_dot = DOT_MIN;
    if (s_dot > DOT_MAX)
        s_dot = DOT_MAX;
}

//==============================================================================
//                                 Decoder
//==============================================================================
// Decode the phrase with the current speed into s_hist (from s_ph0).
// word: the phrase ends with a word space.
// Text of the first n marks of the phrase (complete characters);
// word: a word space follows. Returns the length.
static int phrase_text(int n, int word, char *out)
{
    char code[MAXEL + 2];
    int no = 0, nc = 0;

    for (int i = 0; i <= n; i++)
    {
        if (i == n || (i > 0 && s_pg[i] > 2.0f * s_dot))
        { // end of a character
            if (nc)
            {
                code[nc] = 0;
                const char *t = (nc > MAXEL) ? "*" : lookup(code);
                while (*t)
                    out[no++] = *t++;
                nc = 0;
            }
            if (i < n && s_pg[i] > 5.0f * s_dot)
                out[no++] = ' ';
        }
        if (i < n && nc <= MAXEL)
            code[nc++] = (s_pl[i] < 2.0f * s_dot) ? '.' : '-';
    }
    if (word)
        out[no++] = ' ';
    return no;
}

// Put the phrase text into s_hist from s_ph0
static void set_phrase_text(const char *out, int no)
{
    if (s_ph0 + no >= HIST_SIZE)
    { // the buffer is full: start again (it can be saved before)
        s_hlen = s_saved = s_ph0 = s_disp0 = 0;
    }
    if (s_ph0 + no == s_hlen && memcmp(s_hist + s_ph0, out, no) == 0)
        return; // no change
    memcpy(s_hist + s_ph0, out, no);
    s_hlen = s_ph0 + no;
    if (s_saved > s_hlen)
        s_saved = s_hlen;
    relayout();
    TOUCH_KeepAwake(); // keep the display on
}

// Decode the whole phrase with the current speed. A phrase of one mark is
// not shown: after a silence that is nearly always a noise peak.
static void decode_phrase(int word)
{
    char out[PH * 6 + 2];
    const int n = (s_np == 1) ? 0 : s_np;
    set_phrase_text(out, phrase_text(n, word && n > 0, out));
}

// The phrase is full: the marks before keep (the start of a character) are
// final, the rest begins a new phrase
static void trim_phrase(int keep)
{
    char out[PH * 6 + 2];
    if (keep <= 0)
        keep = s_np;
    const int word = (keep < s_np) ? (s_pg[keep] > 5.0f * s_dot) : (s_gap_pending > 5.0f * s_dot);
    set_phrase_text(out, phrase_text(keep, word, out));
    s_ph0 = s_hlen;
    memmove(s_pl, s_pl + keep, sizeof(float) * (s_np - keep));
    memmove(s_pg, s_pg + keep, sizeof(float) * (s_np - keep));
    s_np -= keep;
    s_char0 -= keep;
    if (s_np)
        s_pg[0] = 0.0f;
}

// The phrase is final: what is on the screen stays
static void end_phrase(void)
{
    if (s_np == 1)
        decode_phrase(0); // drop it
    else if (s_np && s_hlen && s_hist[s_hlen - 1] != ' ')
        decode_phrase(1);
    s_np = 0;
    s_inchar = s_word_pending = 0;
    s_ph0 = s_hlen;
}

static void key_down(uint32_t t)
{
    float gap = (t - s_t_off) * T_BLK;
    if (s_np && gap > 10.0f * s_dot && gap > 1000.0f)
    { // a long silence: a new phrase, maybe at another speed
        end_phrase();
        s_nmarks = s_ngaps = 0;
    }
    else if (gap < 10.0f * s_dot)
        add_hist(s_gaps, &s_ngaps, &s_igap, gap);
    s_gap_pending = gap;
    s_t_on = t;
}

static void key_up(uint32_t t)
{
    float len = (t - s_t_on) * T_BLK;
    s_t_off = t;
    if (len > 12.0f * s_dot && len > 1000.0f)
        return; // a carrier, not a symbol
    // the speed learns from a phrase's first mark only when a second one
    // follows (a lone mark after a silence is mostly noise)
    if (s_np == 1)
        add_hist(s_marks, &s_nmarks, &s_imark, s_pl[0]);
    if (s_np >= 1)
    {
        add_hist(s_marks, &s_nmarks, &s_imark, len);
        update_speed();
    }
    const int newchar = (s_np == 0 || s_gap_pending > 2.0f * s_dot);
    if (s_np == PH)
        trim_phrase(newchar ? s_np : s_char0);
    if (newchar)
        s_char0 = s_np;
    s_pl[s_np] = len;
    s_pg[s_np] = s_np ? s_gap_pending : 0.0f;
    s_np++;
    s_inchar = 1;
    s_word_pending = 0;
}

// Tone search: the bin with the highest peaks, well above the median
static void find_tone(void)
{
    float s[NBIN];
    int best = 0;
    for (int k = 0; k < NBIN; k++)
    {
        s[k] = s_score[k];
        if (s_score[k] > s_score[best])
            best = k;
    }
    for (int i = 1; i < NBIN; i++)
        for (int j = i; j > 0 && s[j] < s[j - 1]; j--)
        {
            float t = s[j];
            s[j] = s[j - 1];
            s[j - 1] = t;
        }
    float median = s[NBIN / 2];
    if (best != s_tone && s_score[best] > 4.0f * median && s_score[best] > 1.4f * s_score[s_tone])
        s_tone = best;
}

// One spectrum (every 8 ms)
static void process_block(void)
{
    s_blk++;
    for (int k = 0; k < NBIN; k++)
    {
        s_score[k] *= 0.99f;
        if (s_amp[k] > s_score[k])
            s_score[k] = s_amp[k];
    }
    if (s_auto && !s_key)
        find_tone();

    float e = s_amp[s_tone]; // allow a small drift
    if (s_tone > 0 && s_amp[s_tone - 1] > e)
        e = s_amp[s_tone - 1];
    if (s_tone < NBIN - 1 && s_amp[s_tone + 1] > e)
        e = s_amp[s_tone + 1];

    // levels
    if (s_warm > 0)
    { // learn the noise level first (mean), do not key yet
        s_warm--;
        s_noise = (s_noise <= 0.0f) ? e : 0.9f * s_noise + 0.1f * e;
        s_sig = s_noise;
        return;
    }
    s_sig = (e > s_sig) ? e : s_sig * 0.995f;
    if (e < s_noise)
        s_noise = 0.7f * s_noise + 0.3f * e;
    else if (!s_key)
        s_noise = 0.97f * s_noise + 0.03f * e;
    if (s_noise < 1e-7f)
        s_noise = 1e-7f;

    int raw = 0;
    if (s_sig > 4.0f * s_noise) // about 12 dB
    {
        float thr = s_noise + (s_key ? 0.35f : 0.55f) * (s_sig - s_noise);
        raw = e > thr;
    }

    // debounce: a change must last two blocks; its time is the first one
    if (raw != s_key)
    {
        if (++s_raw_cnt >= 2)
        {
            s_key = raw;
            s_raw_cnt = 0;
            if (s_key)
                key_down(s_blk - 1);
            else
                key_up(s_blk - 1);
        }
    }
    else
        s_raw_cnt = 0;

    if (!s_key)
    {
        float gap = (s_blk - s_t_off) * T_BLK;
        if (s_inchar && gap > 2.0f * s_dot)
        {
            decode_phrase(0);
            s_inchar = 0;
            s_word_pending = 1;
        }
        if (s_word_pending && gap > 5.0f * s_dot)
        {
            decode_phrase(1);
            s_word_pending = 0;
        }
    }
}

static void process_sample(float x)
{
    for (int b = 0; b < 2; b++)
    {
        float xw = x * s_win[s_pos[b]];
        float *q1 = s_q1[b], *q2 = s_q2[b];
        for (int k = 0; k < NBIN; k++)
        {
            float q0 = s_coef[k] * q1[k] - q2[k] + xw;
            q2[k] = q1[k];
            q1[k] = q0;
        }
        if (++s_pos[b] == NBLK)
        {
            for (int k = 0; k < NBIN; k++)
            {
                float p = q1[k] * q1[k] + q2[k] * q2[k] - s_coef[k] * q1[k] * q2[k];
                s_amp[k] = sqrtf(p > 0.0f ? p : 0.0f) * (4.0f / NBLK); // Hann gain 0.5
                q1[k] = q2[k] = 0.0f;
            }
            s_pos[b] = 0;
            process_block();
        }
    }
}

static void decoder_init(void)
{
    for (int k = 0; k < NBIN; k++)
        s_coef[k] = 2.0f * cosf(2.0f * (float)M_PI * (F_LO + k * F_STEP) / FS);
    for (int i = 0; i < NBLK; i++)
        s_win[i] = 0.5f - 0.5f * cosf(2.0f * (float)M_PI * i / NBLK);
    memset(s_q1, 0, sizeof(s_q1));
    memset(s_q2, 0, sizeof(s_q2));
    memset(s_score, 0, sizeof(s_score));
    memset(s_amp, 0, sizeof(s_amp));
    s_pos[0] = 0;
    s_pos[1] = HOP;
    s_sig = s_noise = 0.0f;
    s_key = s_raw_cnt = 0;
    s_warm = 40; // 0.3 s
    end_phrase();
    s_nmarks = s_imark = s_ngaps = s_igap = 0;
    s_t_on = s_t_off = s_blk;
    if (s_auto)
        s_tone = (700.0f - F_LO) / F_STEP;
}

//==============================================================================
//                                 Drawing
//==============================================================================
static void draw_lines(void)
{
    static int last_cursor = -1;
    int last = 0; // the last line with text, the cursor is there
    for (int i = 0; i < NLINES; i++)
        if (s_lines[i][0])
            last = i;
    if (last_cursor >= 0 && last_cursor != last)
        s_dirty[last_cursor] = 1;
    s_dirty[last] = 1;
    last_cursor = last;

    for (int i = 0; i < NLINES; i++)
    {
        if (!s_dirty[i])
            continue;
        const int y = TXT_Y + 4 + i * LINE_H;
        LCD_FillRect(LCD_MakePoint(TXT_X + 2, y), LCD_MakePoint(TXT_X + TXT_W - 3, y + LINE_H - 1), UI_BAR);
        UI_Text(FONT_FRANBIG, TXT_X + 10, y, s_lines[i], UI_TXT);
        s_dirty[i] = 0;
    }
    // cursor after the text
    const int y = TXT_Y + 4 + last * LINE_H + LINE_H - 5;
    int x = TXT_X + 10 + FONT_GetStrPixelWidth(FONT_FRANBIG, s_lines[last]);
    if (x > TXT_X + TXT_W - 20)
        x = TXT_X + TXT_W - 20;
    LCD_FillRect(LCD_MakePoint(x + 2, y), LCD_MakePoint(x + 13, y + 2), UI_ACC);
}

// Tone frequency: peak of the bins around the tone (parabola)
static int tone_hz(void)
{
    float p = 0.0f;
    if (s_tone > 0 && s_tone < NBIN - 1)
    {
        const float a = s_score[s_tone - 1], b = s_score[s_tone], c = s_score[s_tone + 1];
        const float d = a - 2.0f * b + c;
        if (d < 0.0f)
            p = 0.5f * (a - c) / d;
        if (p > 1.0f)
            p = 1.0f;
        if (p < -1.0f)
            p = -1.0f;
    }
    return (int)(F_LO + (s_tone + p) * F_STEP + 0.5f);
}

static void draw_info(void)
{
    char str[64];
    LCD_FillRect(LCD_MakePoint(0, INFO_Y), LCD_MakePoint(479, INFO_Y + 27), UI_BG);
    // key lamp
    UI_Box(TXT_X, INFO_Y + 2, 24, 24, s_key ? UI_ACC : UI_BAR, s_key ? UI_ACC : UI_EDGE, 1);

    const int snr = (s_noise > 0.0f && s_sig > 0.0f) ? (int)(20.0f * log10f(s_sig / s_noise)) : 0;
    sprintf(str, "%d Hz   %d WPM   SNR %d dB", tone_hz(), (int)(1200.0f / s_dot + 0.5f), snr);
    UI_Text(FONT_FRAN, TXT_X + 34, INFO_Y + 6, str, snr >= 12 ? UI_TXT : UI_SUB);

    // the character being received
    char code[MAXEL + 1];
    int nc = 0;
    for (int i = s_char0; s_inchar && i < s_np && nc < MAXEL; i++)
        code[nc++] = (s_pl[i] < 2.0f * s_dot) ? '.' : '-';
    code[nc] = 0;
    UI_Text(FONT_FRANBIG, 300, INFO_Y - 4, code, UI_ACC);
    if (s_note[0])
        UI_Text(FONT_FRAN, 380, INFO_Y + 6, s_note, UI_GOOD);
}

static void draw_spectrum(void)
{
    float top = 1e-6f;
    for (int k = 0; k < NBIN; k++)
        if (s_score[k] > top)
            top = s_score[k];
    LCD_FillRect(LCD_MakePoint(SPEC_X + 1, SPEC_Y + 1), LCD_MakePoint(SPEC_X + SPEC_W - 2, SPEC_Y + SPEC_H - 2), UI_BAR);
    for (int k = 0; k < NBIN; k++)
    { // 40 dB range
        float db = 20.0f * log10f((s_amp[k] + 1e-9f) / top);
        int h = (int)((db + 40.0f) * (SPEC_H - 10) / 40.0f);
        if (h < 1)
            h = 1;
        if (h > SPEC_H - 10)
            h = SPEC_H - 10;
        const int x = BAR_X0 + k * BAR_W;
        const int yb = SPEC_Y + SPEC_H - 7;
        LCD_FillRect(LCD_MakePoint(x + 1, yb - h + 1), LCD_MakePoint(x + BAR_W - 2, yb), k == s_tone ? UI_ACC : UI_SUB);
    }
    // tone marker
    const int x = BAR_X0 + s_tone * BAR_W;
    LCD_FillRect(LCD_MakePoint(x, SPEC_Y + SPEC_H - 5), LCD_MakePoint(x + BAR_W - 1, SPEC_Y + SPEC_H - 3), UI_ACC);
}

//==============================================================================
//                                 Saving
//==============================================================================
static void save_text(void)
{
    char path[48];
    FIL f = {0};
    UINT bw = 0;

    end_phrase(); // the saved text must not change afterwards
    if (s_hlen == s_saved)
    {
        strcpy(s_note, "Nothing new");
        return;
    }
    sprintf(path, "%s/morse.txt", g_aa_dir);
    f_mkdir(g_aa_dir);
    FRESULT res = f_open(&f, path, FA_OPEN_ALWAYS | FA_WRITE);
    if (res == FR_OK)
    {
        res = f_lseek(&f, f_size(&f));
        if (res == FR_OK)
            res = f_write(&f, s_hist + s_saved, s_hlen - s_saved, &bw);
        if (res == FR_OK)
            res = f_write(&f, "\r\n", 2, &bw);
        FRESULT rc = f_close(&f);
        if (res == FR_OK)
            res = rc;
    }
    if (res != FR_OK)
    {
        WARNINGF("Text not saved", "Writing %s failed\n(error %d). Check the SD card.", path, (int)res);
        return;
    }
    s_saved = s_hlen;
    strcpy(s_note, "Saved");
}

//==============================================================================
//                               Window
//==============================================================================
static uint32_t __attribute__((noinline)) dma_write_pos(void)
{
    uint32_t ndtr = __HAL_DMA_GET_COUNTER(haudio_in_sai.hdmarx);
    uint32_t pos = (DMA_HW - ndtr) & ~1u;
    if (pos >= DMA_HW)
        pos = 0;
    return pos;
}

enum
{
    B_BACK,
    B_CLEAR,
    B_AUTO,
    B_SAVE,
    B_COUNT
};

static void draw_screen(UI_Button_t *b)
{
    UI_Begin("Morse decoder");
    UI_DrawButtons(b, B_COUNT);
    UI_Card(TXT_X, TXT_Y, TXT_W, NLINES * LINE_H + 8, 0);
    UI_Box(SPEC_X, SPEC_Y, SPEC_W, SPEC_H, UI_BAR, UI_EDGE, 1);
    memset(s_dirty, 1, sizeof(s_dirty));
    draw_lines();
    draw_info();
    draw_spectrum();
    UI_End();
}

void MORSE_Proc(void)
{
    UI_Button_t b[B_COUNT];
    b[B_BACK] = UI_BarButton(0, "EXIT", UI_NORMAL);
    b[B_CLEAR] = UI_BarButton(1, "CLEAR", UI_NORMAL);
    b[B_AUTO] = (UI_Button_t){.x = SPEC_X + SPEC_W + 8, .y = SPEC_Y, .w = 72, .h = SPEC_H, .label = "AUTO", .sub = 0, .flags = UI_F_CENTER};
    b[B_SAVE] = (UI_Button_t){.x = SPEC_X + SPEC_W + 84, .y = SPEC_Y, .w = 470 - (SPEC_X + SPEC_W + 84), .h = SPEC_H, .label = "SAVE", .flags = UI_F_CENTER};

    TOUCH_WaitRelease();

    s_note[0] = 0;
    clear_text();
    decoder_init();
    b[B_AUTO].style = s_auto ? UI_PRIMARY : UI_NORMAL;
    draw_screen(b);

    memset(s_dma, 0, sizeof(s_dma));
    if (BSP_AUDIO_IN_Init(INPUT_DEVICE_DIGITAL_MICROPHONE_2, 100, I2S_AUDIOFREQ_16K) != AUDIO_OK ||
        BSP_AUDIO_IN_Record(s_dma, DMA_HW) != AUDIO_OK)
    {
        WARNING_HOME("Audio codec error", "The microphone could not be started.");
        DSP_Init();
        return;
    }

    uint32_t rd = dma_write_pos();
    uint32_t last_service = HAL_GetTick();
    uint32_t last_draw = 0, last_spec = 0, last_touch = 0, note_time = 0;

    for (;;)
    {
        uint32_t now = HAL_GetTick();

        // The DMA ring holds 1.5 s. After a longer stall (SD card, warning
        // popup) its contents are unusable: start over from the write position.
        if (now - last_service > 1200)
        {
            rd = dma_write_pos();
            decoder_init();
        }
        last_service = now;

        uint32_t wr = dma_write_pos();
        int budget = 4096; // keep the UI responsive while catching up
        while (rd != wr && budget-- > 0)
        {
            float x = ((float)(int16_t)s_dma[rd] + (float)(int16_t)s_dma[rd + 1]) * (1.0f / 65536.0f);
            process_sample(x);
            rd += 2;
            if (rd >= DMA_HW)
                rd = 0;
        }

        now = HAL_GetTick();
        if (now - last_draw >= 50)
        {
            last_draw = now;
            if (s_note[0] && !note_time)
                note_time = now;
            if (note_time && now - note_time > 2000)
            {
                s_note[0] = 0;
                note_time = 0;
            }
            LCD_BeginFrame();
            draw_lines();
            draw_info();
            if (now - last_spec >= 100)
            {
                last_spec = now;
                draw_spectrum();
            }
            LCD_EndFrame();
        }

        if (now - last_touch >= 40)
        {
            last_touch = now;
            LCDPoint pt;
            if (TOUCH_Poll(&pt) && pt.x >= BAR_X0 && pt.x < BAR_X0 + NBIN * BAR_W &&
                pt.y >= SPEC_Y && pt.y < SPEC_Y + SPEC_H)
            { // tap on the spectrum: use that tone
                s_tone = (pt.x - BAR_X0) / BAR_W;
                s_auto = 0;
                b[B_AUTO].style = UI_NORMAL;
                UI_DrawButton(&b[B_AUTO], 0);
                draw_spectrum();
                LCD_Present();
                TRACK_Beep(1);
                TOUCH_WaitRelease();
            }
            else
            {
                int i = UI_HitTest(b, B_COUNT);
                if (i == B_BACK)
                    break;
                if (i == B_CLEAR)
                    clear_text();
                else if (i == B_AUTO)
                {
                    s_auto = !s_auto;
                    b[B_AUTO].style = s_auto ? UI_PRIMARY : UI_NORMAL;
                    UI_DrawButton(&b[B_AUTO], 0);
                    LCD_Present();
                }
                else if (i == B_SAVE)
                {
                    save_text();
                    draw_screen(b); // a warning may have covered the screen
                }
            }
        }

        NET_Poll(); // web screen view, every pass: the DMA is never idle here (1.5 s ring)
        if (rd == dma_write_pos())
            HAL_Delay(1);
    }

    BSP_AUDIO_IN_Stop(CODEC_PDWN_SW);
    TOUCH_WaitRelease();
    TOUCH_KeepAwake();
    GEN_SetMeasurementFreq(0);
    DSP_Init(); // back to the line input for measurements
}
