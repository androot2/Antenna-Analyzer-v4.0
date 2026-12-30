/*
 *   (c) Yury Kuchura
 *   kuchura@gmail.com
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

#ifndef PANFREQ_H_
#define PANFREQ_H_

#include <stdint.h>
#include <stdbool.h>
#include "panvswr2.h"

/// autoSpan: a frequency change sets the span to about f/3 (until << >> or a band key)
/// pBs NULL: only the frequency, no span on the screen
bool PanFreqWindow(uint32_t *pFkhz, BANDSPAN *pBs, bool autoSpan);

#endif
