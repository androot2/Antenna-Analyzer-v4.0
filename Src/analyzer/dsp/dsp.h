/*
 *   (c) Yury Kuchura
 *   kuchura@gmail.com
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

#ifndef DSP_H_INCLUDED
#define DSP_H_INCLUDED

#include <stdint.h>
#include <complex.h>
#include "stm32746g_discovery_audio.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef float complex DSP_RX;

    void DSP_Init(void);

    void DSP_Measure(uint32_t freqHz, int applyErrCorr, int applyOSL, int nMeasurements);
    void DSP_Measure2(void);

    DSP_RX DSP_MeasuredZ(void);
    float DSP_MeasuredPhase(void);
    float DSP_MeasuredDiff(void);
    float DSP_MeasuredDiffdB(void);
    float DSP_MeasuredPhaseDeg(void);
    float DSP_MeasuredMagVmv(void);
    float DSP_MeasuredMagImv(void);
    float DSP_CalcX(void);

    float DSP_CalcVSWR(DSP_RX Z);
    uint32_t DSP_GetIF(void);
    void DSP_Sample(void);
    uint32_t DSP_NSamples(void); // IQ block length from the configuration
    void DSP_SampleBuf(int16_t *buf, uint32_t frames); // frames of L, R
    void DSP_Sample16(void);
    float DSP_GetValue(uint32_t frequency, int iterations);

    //KD8CEC
    float DSP_MeasureTrack(uint32_t freqHz, int applyErrCorr, int applyOSL, int nMeasurements);
    float DSP_MeasuredTrackValue();
    float DSP_MeasureTrackCal(void);

    // Quality of the last measurement (shown during calibration, oslcal.c)
    extern volatile float dbg_spread; // block-to-block spread of V/I, relative; NAN with 1 block
    extern volatile float dbg_phsd;   // block-to-block phase spread, degrees; NAN with 1 block
    extern volatile int16_t dbg_min[2], dbg_max[2]; // codec input range, [0] I, [1] V channel

#define NSAMPLES 192              //Default IQ block length (frames); the one used is set in
                                 //Config / Measure "IQ_NSAMPLES", see DSP_NSamples()
#define NSAMPLES_MAX 768         //Largest selectable IQ block
#define NDUMMY 8                 //Dummy samples are needed to minimize influence of filter settling after invoking the SAI
#define FSAMPLE I2S_AUDIOFREQ_48K //Sampling frequency
//#define FFTBIN 107                //Bin 107 determines 10031 Hz intermediate frequency at 512 samples at 48 kHz.

//Magnitude correction factor @ max linear input gain
#define MCF 0.013077f

//#if (FFTBIN >= ((NSAMPLES) / 2))
//#error FFT bin is selected incorrectly
//#endif

#ifdef __cplusplus
}
#endif

#endif //DSP_H_INCLUDED
