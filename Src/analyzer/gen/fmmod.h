/*
 *   FM of the Si5351 output: a 1 kHz sine, given deviation
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

#ifndef FMMOD_H_
#define FMMOD_H_

#include <stdint.h>

/// Start FM on the frequency set last with GEN_SetMeasurementFreq / GEN_SetClk2Freq
/// (fhz: that frequency, dev_hz: peak deviation at the output).
/// Returns 0 when the synthesizer is not a Si5351 or does not answer.
int FMMOD_Start(uint32_t fhz, uint32_t dev_hz);

/// Stop FM: the carrier is left on its frequency, the I2C bus is back at 100 kHz.
void FMMOD_Stop(void);

int FMMOD_Running(void);

/// AM 100 % with a 1 kHz square (CLK0 and CLK2 switched on and off, the LO stays).
/// Returns 0 when the synthesizer is not a Si5351 or its outputs are off.
/// FMMOD_Stop ends it too.
int AMMOD_Start(void);
int AMMOD_Running(void);

/// Register writes sent in the last second (FM about 6000, AM about 2000)
uint32_t FMMOD_UpdatesPerSec(void);

#endif
