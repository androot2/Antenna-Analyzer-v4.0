/*
 *   Frame of the newer windows (page2.c, page3.c) and the measurements they share.
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 *
 *   Every window: EXIT and one action in the title bar, a row of fields (tap:
 *   number or next choice), then results and / or a graph with a cursor.
 */

#ifndef WFRAME_H_
#define WFRAME_H_

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#include <complex.h>
#include "stm32f7xx_hal.h"
#include "arm_math.h"
#include "LCD.h"
#include "font.h"
#include "touch.h"
#include "ui.h"
#include "config.h"
#include "dsp.h"
#include "sound.h"
#include "gen.h"
#include "si5351_hs.h"
#include "ff.h"
#include "main.h"
#include "crash.h"
#include "oslfile.h"
#include "panvswr2.h"
#include "panfreq.h"
#include "spectr.h"

extern uint8_t CLK2_drive;
extern void Sleep(uint32_t nms);

#define C0 299792458.0
#define PId 3.14159265358979
#define NP 201 // most points of a scan

typedef struct
{
    const char *name;
    double *v; // NULL: a plain button
    double lo, hi;
    int dec;
    const char *const *opts; // choices, v = index
    int nopt;
    char freq;  // MHz, entered in the frequency window
    double *to; // with freq: end of a range v .. to, the window shows the span
    int cfg;    // with freq: parameter that keeps it, kHz (a range: the next one keeps the end); 0: none
} FLD;
#define F_ONE(name, v, par) {name, v, .freq = 1, .cfg = par}
#define F_RANGE(a, b, par) {"Range, MHz", a, .freq = 1, .to = b, .cfg = par}

enum { EV_NONE = -1, EV_EXIT, EV_ACT, EV_FLD }; // EV_FLD + i: field i
#define EV_CUR 100                             // cursor of the graph moved
#define NFLD 6
// graph
#define GX 46
#define GW 424
#define GY 134
#define GH 118
#define W_OPEN(title, f, act) w_open(title, f, sizeof(f) / sizeof(f)[0], act)

#define FMIN (BAND_FMIN / 1e6)
#define NRX 4096
#define RXS(i) s_rx[2 * (NDUMMY + (i))] // channel 0, as in FIND SIGNAL
#define DBM(a) (20.0f * log10f((a) / 32768.0f + 1e-7f) + 12.5f) // amplitude in LSB; the scale of sdr.c


void __attribute__((format(printf, 4, 5))) say(int x, int y, LCDColor c, const char *fmt, ...);
void __attribute__((format(printf, 4, 5))) row(int i, const char *name, LCDColor c, const char *fmt, ...);
void big(int y, const char *s, LCDColor c);
void w_frame(void);
void w_open(const char *title, const FLD *f, int nf, const char *act);
void w_close(void);
int freq_entry(const FLD *f);
int w_poll(void);
int scan_stop(int i, int n);
int num_entry(const FLD *f);
void plot(const float *v, int n, double f0, double f1, float lo, float hi, int lg, const char *xu);
double fmax_mhz(void);
double r0(void);
void f_ok(double *a, double *b);
float complex z_at(double mhz);
int scan_z(double a, double b, int n, float complex *z);
float swr_of(float complex z);
LCDColor swr_col(float s);
void z_txt(char *s, int n, float complex z);
float cross(const float *v, int n, int i, int dir, float lim);
int cmp_f(const void *a, const void *b);
float median(const float *v, int n);
double rx_take(uint32_t f);
float rx_amp(int m);
double rx_freq(void);
float s21_db(double mhz);

extern UI_Button_t s_b[2 + NFLD];
extern char s_txt[NFLD][24];
extern const char *s_title, *s_act;
extern const FLD *s_f;
extern int s_nf, s_exit;
extern int s_gn, s_cur;
extern float complex s_z[NP], s_z2[NP];
extern float s_y[NP];
extern int16_t s_rx[(NRX + NDUMMY) * 2];

#endif
