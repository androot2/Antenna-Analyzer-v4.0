/*
 *   Audio spectrum (FFT) and waterfall of the on-board microphones
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

#ifndef AUDIOFFT_H_
#define AUDIOFFT_H_

/// Spectrum and waterfall window. Returns on Back.
void AUDIOFFT_Proc(void);

// The same picture for another source (SDR_Proc): the caller owns the buttons (y < SPEC_Y) and the axis
#define SPEC_Y 38        // spectrum
#define SPEC_AX_Y 126    // frequency axis, 16 px
#define SPEC_DMA 49152u  // DMA ring, halfwords (2 per sample frame)
#include <stdint.h>
extern uint16_t SPEC_dma[SPEC_DMA];
uint32_t SPEC_DmaPos(void);                      // next halfword the DMA writes
void SPEC_Start(float fs, float span, float range, int hop); // sample rate, 0..span Hz on the screen, dB, samples per line
void SPEC_Reset(void);                           // forget the samples (after a gap)
int SPEC_Sample(float x);                        // 0 dB = sine of amplitude 1; returns 1 when a new line is ready
void SPEC_Draw(void);                            // spectrum and waterfall, inside a frame of the caller
void SPEC_Shift(int px);                         // the picture moves left by px (tuning)
float SPEC_Level(float f0, float f1);            // strongest bin between f0 and f1 Hz, dB
float SPEC_Floor(void);                          // noise floor of a column, dB

#endif
