/*
 *   (c) Yury Kuchura
 *   kuchura@gmail.com
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

#ifndef PANVSWR2_H_
#define PANVSWR2_H_
#include <stdbool.h>
#include <stdint.h>
// ** WK ** // DL8MBY:
typedef enum
{ // must match BSVALUES / BSSTR / BSSTR_HALF in panvswr2.c (checked at compile time)
    BS2,
    BS4,
    BS10,
    BS20,
    BS40,
    BS100,
    BS200,
    BS400,
    BS1000,
    BS2M,
    BS4M,
    BS10M,
    BS20M,
    BS40M,
    BS100M,
    BS200M,
    BS400M,
    BS500M,
    BS700M,
    BS1000M,
    BS_COUNT
} BANDSPAN;

extern const char *BSSTR[];
extern const char *BSSTR_HALF[];
extern const uint32_t BSVALUES[];
/// Span closest to khz (log scale) / smallest span >= khz
BANDSPAN SpanNear(uint32_t khz);
BANDSPAN SpanCover(uint32_t khz);
/// Span stored in kHz (settings, files) -> enum; dflt when it is no table value
BANDSPAN SpanFromKhz(uint32_t khz, BANDSPAN dflt);
/// Sweep from fHz (start, or center in center mode) with span s is within the band limits
bool SpanFits(uint32_t fHz, BANDSPAN s);
int ClampInt(float v, int lo, int hi); // NaN -> lo
extern float freqMHzf;

void PANVSWR2_Proc(void);

typedef struct
{
    uint32_t flo;
    uint32_t fhi;
} HAM_BANDS;

unsigned long GetUpper(int i);
unsigned long GetLower(int i);

void Quartz_proc(void);
/// One measurement of the QUARTZ window at CFG_PARAM_MEAS_F, with its progress screen. 1: OK, 0: none found, -1: EXIT
int Quartz_One(uint32_t *fs, float *rs, float *q);

void ShowFr(int digits);
int IsFinHamBands(uint32_t f_kHz);

#endif
