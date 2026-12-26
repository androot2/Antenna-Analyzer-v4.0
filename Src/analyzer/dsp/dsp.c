/*
 *   (c) Yury Kuchura
 *   kuchura@gmail.com
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 *
 *   Refactored I/Q (fs/4) version:
 *    - the SAI receiver is restarted before every block, so each block starts at
 *      a frame boundary (slot 0 = left): no stale FIFO data, no L/R swap;
 *      a block with an SAI overrun is discarded and acquired again
 *    - V/I are averaged as vectors (sum V*conj(I)) with robust (median/MAD)
 *      rejection of outlier blocks; no phase wrap problems, no retry loops
 *    - single-bin DFT at fs/4 needs no multiplications
 *    - the three DSP_Measure* variants share one acquisition / finish path
 *
 *   NOTE: the absolute phase of the IF versus the sampling clock does not matter:
 *   Z is computed from |V|/|I| and arg(I) - arg(V) of the SAME block, so a common
 *   phase offset (generator, block start, clock offset) cancels.
 */

#include <string.h>
#include <math.h>
#include <float.h>
#include <limits.h>
#include <complex.h>
#include "stm32f7xx_hal.h"
#include "stm32746g_discovery.h"
#include "stm32746g_discovery_audio.h"
#include "arm_math.h"

#include "dsp.h"
#include "gen.h"
#include "oslfile.h"
#include "config.h"
#include "crash.h"
#include "si5351.h"
#include "si5351_hs.h"
#include "sound.h"

//==============================================================================
//                              Configuration
//==============================================================================
// 1: restart the SAI receiver before each block (see header comment).
// Set to 0 if audio input stops working with your BSP configuration.
#ifndef DSP_SAI_RESYNC
#define DSP_SAI_RESYNC 1
#endif

// How many times a block with an SAI overrun is acquired again
#define DSP_SAMPLE_RETRIES 4

// 1: fill dbg_phase / dbg_delta (absolute phase of V between blocks)
#ifndef DSP_DEBUG
#define DSP_DEBUG 0
#endif

// Measuring bridge parameters
//#define Rmeas 5.1f : moved to configuration variable
//#define RmeasAdd 200.0f : moved to configuration variable
//#define Rload 51.0f : moved to configuration variable
#define Rtotal (RmeasAdd + Rmeas + Rload)
#define DSP_Z0 50.0f

// Maximum number of measurements to average
#define MAXNMEAS 20

#define IQ_FREQ 12000.0f

extern SAI_HandleTypeDef haudio_in_sai;
void GEN_SetTXFreq(uint32_t fhz);

static float Rmeas = 5.1f;
static float RmeasAdd = 200.0f;
static float Rload = 51.0f;


int16_t audioBuf[(NSAMPLES_MAX + NDUMMY) * 2];
static uint32_t s_nsamp = NSAMPLES; // frames in the last block in audioBuf
static uint8_t s_hann;              // window of the last block: 0 rectangular, 1 Hann
static float s_win[NSAMPLES_MAX];   // Hann window for s_win_n frames
static uint32_t s_win_n;

// Measurement results
static float magmv_v = 1.;                     // Measured magnitude in millivolts for V channel
static float magmv_i = 1.;                     // Measured magnitude in millivolts for I channel
static float magdif = 1.f;                     // Measured magnitude ratio
static float magdifdb = 0.f;                   // Measured magnitude ratio in dB
static float phdif = 0.f;                      // Measured phase difference in radians
static float phdifdeg = 0.f;                   // Measured phase difference in degrees
static DSP_RX mZ = DSP_Z0 + 0.0fi;

static float DSP_CalcR(void);
float DSP_CalcX(void);

// Debug / diagnostic values (watch them in the debugger)
#if DSP_DEBUG
volatile float dbg_phase;
volatile float dbg_delta;
#endif
volatile uint32_t dbg_overruns; // blocks discarded because of an SAI overrun
volatile uint32_t dbg_rejected; // blocks rejected as outliers (cumulative)
volatile uint32_t dbg_blocks;   // blocks acquired (cumulative)
volatile float dbg_spread;      // rms spread of the per-block V/I ratio, relative to |V/I| (needs >= 2 blocks)
volatile float dbg_phsd;        // rms spread of the per-block phase, degrees (needs >= 2 blocks)
volatile int16_t dbg_min[2], dbg_max[2]; // codec input range since dbg_start(), [0] I, [1] V channel

// New measurement: input range from here on, spread unknown until 2 blocks
static void dbg_start(void)
{
    dbg_min[0] = dbg_min[1] = INT16_MAX;
    dbg_max[0] = dbg_max[1] = INT16_MIN;
    dbg_spread = dbg_phsd = NAN;
}

// Ensure f is nonzero (to be safely used as denominator)
static float _nonz(float f)
{
    if (0.f == f || -0.f == f)
        return 1e-30; // Small, but much larger than __FLT_MIN__ to avoid INF result
    return f;
}

//==============================================================================
//                          Acquisition and demodulation
//==============================================================================
// IQ block length from Config / Measure (96, 192, 384 or 768 frames at 48 kHz)
uint32_t DSP_NSamples(void)
{
    uint32_t n = CFG_GetParam(CFG_PARAM_IQ_NSAMPLES);
    if (n < 16 || n > NSAMPLES_MAX)
        n = NSAMPLES;
    return n;
}

// Single-bin DFT at fs/4 over the s_nsamp stereo frames of one channel.
// Only whole periods of fs/4 (4 frames) are used.
// Reference: cos = {1, 0, -1, 0}, sin = {0, 1, 0, -1}  ->  adds / subtracts only.
// Same scaling as before: a tone A*cos(wn + phi) gives A*exp(-j*phi).
static float complex DSP_IQ(int channel)
{
    const int16_t *p = &audioBuf[NDUMMY + channel];
    int32_t i_acc = 0;
    int32_t q_acc = 0;

#if DSP_DEBUG
 debug values
    volatile int16_t debug_min = 32767;
    volatile int16_t debug_max = -32768;

    for(uint32_t i = 0; i < s_nsamp; i+=2)
    {
        if(p[i] < debug_min) debug_min = p[i];
        if(p[i] > debug_max) debug_max = p[i];
    }
#endif

    const uint32_t nuse = s_nsamp & ~3u;
    if (s_hann)
    { // Hann window: much lower side lobes (better rejection of strong signals
      // near the IF), noise bandwidth 1.5 times wider. Coherent gain 0.5 is
      // compensated, so the amplitude is the same as without the window.
        const float *w = s_win;
        float fi = 0.0f, fq = 0.0f;
        for (uint32_t n = 0; n < nuse; n += 4)
        {
            fi += w[0] * p[0] - w[2] * p[4];
            fq += w[1] * p[2] - w[3] * p[6];
            p += 8;
            w += 4;
        }
        const float sc = 4.0f / (float)nuse;
        return (fi * sc) + (fq * sc) * I;
    }
    for (uint32_t n = 0; n < nuse; n += 4)
    {
        i_acc += (int32_t)p[0] - (int32_t)p[4]; // samples n and n+2   (cos = +1, -1)
        q_acc += (int32_t)p[2] - (int32_t)p[6]; // samples n+1 and n+3 (sin = +1, -1)
        p += 8;                                 // interleaved stereo: 2 words per sample
    }

    const float scale = 2.0f / (float)nuse;
    return ((float)i_acc * scale) + ((float)q_acc * scale) * I;
}

// Audio input failed: measure silence (zeros) instead of halting, tell the user once
static void sample_failed(HAL_StatusTypeDef res, int16_t *buf, uint32_t frames)
{
    static uint8_t warned = 0;
    memset(buf, 0, frames * 2 * sizeof(int16_t));
    if (!warned)
    {
        warned = 1;
        WARNINGF("Audio input error", "Reading the audio codec failed (error %d).\n"
                                      "Measured values are not valid.\n"
                                      "Restart the analyzer.", (int)res);
    }
}

// Reads (DSP_NSamples() + NDUMMY) stereo frames from the codec.
void DSP_Sample(void)
{
    s_nsamp = DSP_NSamples();
    s_hann = CFG_GetParam(CFG_PARAM_IQ_WINDOW) == 1;
    const uint32_t nuse = s_nsamp & ~3u;
    if (s_hann && s_win_n != nuse)
    { // periodic Hann over the samples used: sum = nuse / 2, sum * (-1)^n = 0
        for (uint32_t n = 0; n < nuse; n++)
            s_win[n] = 0.5f - 0.5f * cosf(2.0f * PI * (float)n / (float)nuse);
        s_win_n = nuse;
    }
    DSP_SampleBuf(audioBuf, s_nsamp + NDUMMY);

    const int16_t *p = &audioBuf[NDUMMY]; // the samples DSP_IQ uses, L R L R ...
    for (uint32_t k = 0; k < 2 * nuse; k++)
    {
        const int ch = (int)(k & 1u);
        if (p[k] < dbg_min[ch])
            dbg_min[ch] = p[k];
        if (p[k] > dbg_max[ch])
            dbg_max[ch] = p[k];
    }
}

// Reads 'frames' stereo frames (L, R interleaved) from the codec into buf.
void DSP_SampleBuf(int16_t *buf, uint32_t frames)
{
    SAI_HandleTypeDef *h = &haudio_in_sai;
    HAL_StatusTypeDef res = HAL_OK;

    for (int attempt = 0; attempt < DSP_SAMPLE_RETRIES; attempt++)
    {
#if DSP_SAI_RESYNC
        // Restart the receiver: it (re)starts on the next frame sync, so the first
        // word is the left slot and the FIFO holds no old data.
        __HAL_SAI_DISABLE(h);
        uint32_t t0 = HAL_GetTick();
        while ((h->Instance->CR1 & SAI_xCR1_SAIEN) && ((HAL_GetTick() - t0) < 3))
            ;
        h->Instance->CR2 |= SAI_xCR2_FFLUSH;
        __HAL_SAI_CLEAR_FLAG(h, SAI_FLAG_OVRUDR | SAI_FLAG_AFSDET | SAI_FLAG_LFSDET | SAI_FLAG_WCKCFG);
#endif
        res = HAL_SAI_Receive(h, (uint8_t *)buf, frames * 2, HAL_MAX_DELAY);
        if (HAL_OK != res)
        {
            sample_failed(res, buf, frames);
            return;
        }
#if DSP_SAI_RESYNC
        if (!__HAL_SAI_GET_FLAG(h, SAI_FLAG_OVRUDR))
            return; // clean block
        dbg_overruns++;
#else
        return;
#endif
    }
    // Still overruns after several attempts: use the last block anyway
}

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wstrict-aliasing"
// Prepare ADC for sampling two channels
void DSP_Init(void)
{
    uint8_t ret;
    uint32_t tmp;

    tmp = CFG_GetParam(CFG_PARAM_BRIDGE_RM);
    Rmeas = *(float *)&tmp;
    tmp = CFG_GetParam(CFG_PARAM_BRIDGE_RADD);
    RmeasAdd = *(float *)&tmp;
    tmp = CFG_GetParam(CFG_PARAM_BRIDGE_RLOAD);
    Rload = *(float *)&tmp;

    OSL_ReportDefer(1); // one message for HW + OSL files that do not fit the settings
    OSL_Select(CFG_GetParam(CFG_PARAM_OSL_SELECTED));
    OSL_LoadErrCorr();
    OSL_ReportDefer(0);

#if SND_CODEC
    // line input for the measurements and the headphone output for the sounds
    ret = BSP_AUDIO_IN_OUT_Init(INPUT_DEVICE_INPUT_LINE_1, OUTPUT_DEVICE_HEADPHONE, 100 - CFG_GetParam(CFG_PARAM_LIN_ATTENUATION), FSAMPLE);
#else
    ret = BSP_AUDIO_IN_Init(INPUT_DEVICE_INPUT_LINE_1, 100 - CFG_GetParam(CFG_PARAM_LIN_ATTENUATION), FSAMPLE);
#endif
    ret += wm8994_SetGain(CFG_GetParam(CFG_PARAM_PGA_GAIN));
    if (ret == AUDIO_OK)
        SND_Start(FSAMPLE);
    else
    {
        WARNING("Audio codec error", "The audio codec could not be initialized.\n"
                                     "Measurements will not work.");
    }
}
#pragma GCC diagnostic pop

//==============================================================================
//                              Robust statistics
//==============================================================================
// Median of n (<= MAXNMEAS) values; the array is sorted in place
static float median_inplace(float *a, int n)
{
    for (int i = 1; i < n; i++)
    {
        float key = a[i];
        int j = i - 1;
        while (j >= 0 && a[j] > key)
        {
            a[j + 1] = a[j];
            j--;
        }
        a[j + 1] = key;
    }
    return (n & 1) ? a[n / 2] : 0.5f * (a[n / 2 - 1] + a[n / 2]);
}

// Mean of the values that are within 3 robust sigmas (MAD) of the median
static float DSP_RobustMean(const float *arr, int n)
{
    float tmp[MAXNMEAS];

    if (n <= 0)
        return 0.0f;
    if (n > MAXNMEAS)
        n = MAXNMEAS;

    float sum = 0.0f;
    for (int i = 0; i < n; i++)
        sum += arr[i];
    if (n < 5)
        return sum / (float)n;

    for (int i = 0; i < n; i++)
        tmp[i] = arr[i];
    const float med = median_inplace(tmp, n);
    for (int i = 0; i < n; i++)
        tmp[i] = fabsf(arr[i] - med);
    const float sigma = 1.4826f * median_inplace(tmp, n);
    const float lim = 3.0f * sigma + FLT_EPSILON * fabsf(med);

    int kept = 0;
    sum = 0.0f;
    for (int i = 0; i < n; i++)
    {
        if (fabsf(arr[i] - med) <= lim)
        {
            sum += arr[i];
            kept++;
        }
    }
    return kept ? (sum / (float)kept) : med;
}

// Acquires n blocks and computes magdif, phdif, magmv_v, magmv_i.
//   magdif = mean|V| / mean|I|            (same definition as before)
//   phdif  = arg(I) - arg(V)              (vector average: arg of sum V*conj(I))
// Blocks whose V/I ratio is an outlier (median / MAD, 3 sigma) are left out.
static void DSP_Acquire(int n)
{
    float complex v[MAXNMEAS], c[MAXNMEAS]; // V and I of every block
    float qr[MAXNMEAS], qi[MAXNMEAS];       // per-block V/I (for outlier detection only)
    float d[MAXNMEAS], tmp[MAXNMEAS];
    uint8_t use[MAXNMEAS];
    int cnt = 0;

    if (n < 1)
        n = 1;
    if (n > MAXNMEAS)
        n = MAXNMEAS;

    dbg_start();
    for (int k = 0; k < n; k++)
    {
        DSP_Sample();

        // NB: if DMA is ever used instead of HAL_SAI_Receive, SCB_InvalidateDCache()
        // must be called before reading audioBuf (EU1KY)
        c[k] = DSP_IQ(0); // I channel
        v[k] = DSP_IQ(1); // V channel

#if DSP_DEBUG
        {
            static float prev = 0;
            float phase = atan2f(cimagf(v[k]), crealf(v[k]));
            float delta = phase - prev;
            while (delta > PI)
                delta -= 2.0f * PI;
            while (delta < -PI)
                delta += 2.0f * PI;
            dbg_phase = phase;
            dbg_delta = delta * 180.0f / PI;
            prev = phase;
        }
#endif

        const float p = crealf(c[k]) * crealf(c[k]) + cimagf(c[k]) * cimagf(c[k]);
        if (p > 0.0f)
        {
            float complex q = v[k] * conjf(c[k]) / p;
            qr[k] = crealf(q);
            qi[k] = cimagf(q);
            use[k] = 1;
            cnt++;
        }
        else
        {
            qr[k] = qi[k] = 0.0f;
            use[k] = 0;
        }
    }
    dbg_blocks += (uint32_t)n;

    // Raw block-to-block jitter (before any rejection) for diagnostics
    if (cnt >= 2)
    {
        float mr = 0.0f, mi = 0.0f;
        for (int k = 0; k < n; k++)
        {
            if (use[k])
            {
                mr += qr[k];
                mi += qi[k];
            }
        }
        mr /= (float)cnt;
        mi /= (float)cnt;

        const float complex qm = mr + mi * I;
        float dev = 0.0f, ph2 = 0.0f;
        for (int k = 0; k < n; k++)
        {
            if (use[k])
            {
                const float dr = qr[k] - mr, di = qi[k] - mi;
                dev += dr * dr + di * di;
                const float complex rel = (qr[k] + qi[k] * I) * conjf(qm);
                const float ph = atan2f(cimagf(rel), crealf(rel));
                ph2 += ph * ph;
            }
        }
        dbg_spread = sqrtf(dev / (float)cnt) / _nonz(sqrtf(mr * mr + mi * mi));
        dbg_phsd = sqrtf(ph2 / (float)cnt) * 180.0f / PI;
    }

    // Outlier rejection (needs a few blocks to be meaningful)
    if (cnt >= 5)
    {
        int m = 0;
        for (int k = 0; k < n; k++)
        {
            if (use[k])
                tmp[m++] = qr[k];
        }
        const float mr = median_inplace(tmp, m);
        m = 0;
        for (int k = 0; k < n; k++)
        {
            if (use[k])
                tmp[m++] = qi[k];
        }
        const float mi = median_inplace(tmp, m);

        m = 0;
        for (int k = 0; k < n; k++)
        {
            if (use[k])
            {
                const float dr = qr[k] - mr, di = qi[k] - mi;
                d[k] = sqrtf(dr * dr + di * di);
                tmp[m++] = d[k];
            }
        }
        const float mq = sqrtf(mr * mr + mi * mi);
        const float sigma = 1.4826f * median_inplace(tmp, m);
        const float lim = 3.0f * sigma + 1e-6f * mq;

        for (int k = 0; k < n; k++)
        {
            if (use[k] && d[k] > lim)
            {
                use[k] = 0;
                dbg_rejected++;
            }
        }
    }

    float complex Svi = 0.0f;
    float Sii = 0.0f, sumV = 0.0f, sumI = 0.0f;
    int nk = 0;
    for (int k = 0; k < n; k++)
    {
        if (use[k])
        {
            Svi += v[k] * conjf(c[k]);
            Sii += crealf(c[k]) * crealf(c[k]) + cimagf(c[k]) * cimagf(c[k]);
            sumV += cabsf(v[k]);
            sumI += cabsf(c[k]);
            nk++;
        }
    }

    if (nk == 0 || !(Sii > 0.0f))
    {
        // No usable I signal (e.g. nothing connected): keep the old behaviour
        float mv = 0.0f, mi = 0.0f;
        for (int k = 0; k < n; k++)
        {
            mv += cabsf(v[k]);
            mi += cabsf(c[k]);
        }
        mv /= (float)n;
        mi /= (float)n;
        magdif = mv / _nonz(mi);
        phdif = 0.0f;
        magmv_v = mv * MCF;
        magmv_i = mi * MCF;
        return;
    }

    magdif = sumV / _nonz(sumI);
    phdif = atan2f(-cimagf(Svi), crealf(Svi)); // = arg(I * conj(V))
    magmv_v = (sumV / (float)nk) * MCF;
    magmv_i = (sumI / (float)nk) * MCF;
}

// Derived results (after Acquire): error correction, dB, degrees, Z
static void DSP_Finish(uint32_t freqHz, int applyErrCorr)
{
    if (applyErrCorr)
        OSL_CorrectErr(freqHz, &magdif, &phdif);

    phdifdeg = (phdif * 180.f) / PI;
    magdifdb = 20 * log10f(_nonz(magdif));
    mZ = DSP_CalcR() + DSP_CalcX() * I;
}

// Sets the measurement frequency. Returns 0 when the frequency is out of band
// (defaults are stored in the results then).
// txOnly: use GEN_SetTXFreq (CLK2 / tracking) instead of GEN_SetMeasurementFreq
static int DSP_SetFreq(uint32_t *freqHz, int checkBand, int txOnly)
{
    if (*freqHz == 0)
    {
        *freqHz = GEN_GetLastFreq();
        return 1;
    }
    if (checkBand && (*freqHz < BAND_FMIN || *freqHz > CFG_GetParam(CFG_PARAM_BAND_FMAX)))
    { // Set defaults for out of band measurements
        magmv_v = 500.f;
        magmv_i = 500.f;
        phdifdeg = 0.f;
        magdifdb = 0.f;
        mZ = 50.0f + 0.0fi;
        return 0;
    }
    if (txOnly)
        GEN_SetTXFreq(*freqHz);
    else
        GEN_SetMeasurementFreq(*freqHz);
    return 1;
}

//==============================================================================
//                              Measurement API
//==============================================================================
// Measurement without calculating Z (magnitude ratio and phase only)
void DSP_Measure2(void)
{
    DSP_Acquire((int)GEN_Scans(0, CFG_GetParam(CFG_PARAM_MEAS_NSCANS)));
}

// Set frequency, run measurement sampling and calculate phase, magnitude ratio
// and Z from sampled data, applying hardware error correction and OSL correction
// if requested. Note that clock source remains turned on after the measurement!
void DSP_Measure(uint32_t freqHz, int applyErrCorr, int applyOSL, int nMeasurements)
{
    assert_param(nMeasurements > 0);

    if (!DSP_SetFreq(&freqHz, 1, 0))
        return;

    DSP_Acquire(nMeasurements);
    DSP_Finish(freqHz, applyErrCorr);

    // Apply OSL correction if needed
    if (applyOSL)
        mZ = OSL_CorrectZ(freqHz, mZ);
}

// KD8CEC : CLK2 TX
// Returns the measured magnitude of the I channel
float DSP_MeasureTrack(uint32_t freqHz, int applyErrCorr, int applyOSL, int nMeasurements)
{
    float mag_i[MAXNMEAS];

    (void)applyErrCorr;
    (void)applyOSL;

    if (nMeasurements < 1)
        nMeasurements = 1;
    if (nMeasurements > MAXNMEAS)
        nMeasurements = MAXNMEAS;

    GEN_SetTXFreq(freqHz);
    HS_SetPower(2, CLK2_drive, 1); // CLK2: 2 mA .. 8 mA

    DSP_Sample(); // first block only lets the circuit settle, it is not used
    dbg_start();

    for (int i = 0; i < nMeasurements; i++)
    {
        DSP_Sample();
        mag_i[i] = cabsf(DSP_IQ(0)); // Input
    }
    return DSP_RobustMean(mag_i, nMeasurements);
}

// extern float complex OSL_CorrectZ_LC(uint32_t fhz, float complex zMeasured);
extern float complex LC_OSL_CorrectZ(uint32_t fhz, float complex zMeasured);

void DSP_MeasureLC(uint32_t freqHz, int applyErrCorr, int applyOSL, int nMeasurements)
{
    assert_param(nMeasurements > 0);

    DSP_SetFreq(&freqHz, 0, 0); // no band check for LC measurements

    DSP_Acquire(nMeasurements);
    DSP_Finish(freqHz, applyErrCorr);

    if (applyOSL)
        mZ = LC_OSL_CorrectZ(freqHz, mZ);
}

// END OF KD8CEC's LOGIC
//------------------------------------------------------------------

// Return last measured Z
DSP_RX DSP_MeasuredZ(void)
{
    return mZ;
}

// Return last measured phase shift
float DSP_MeasuredPhase(void)
{
    return phdif;
}

float DSP_MeasuredPhaseDeg(void)
{
    return phdifdeg;
}

float DSP_MeasuredDiffdB(void)
{
    return magdifdb;
}

float DSP_MeasuredDiff(void)
{
    return magdif;
}

float DSP_MeasuredMagVmv(void)
{
    // from WM8994 spec & from the driver
    uint8_t attvalue = VOLUME_IN_CONVERT(100 - CFG_GetParam(CFG_PARAM_LIN_ATTENUATION));
    float dbatt = (239 - attvalue) * 0.375f;
    float fatt = powf(10.f, dbatt / 20);
    return magmv_v * fatt;
}

float DSP_MeasuredMagImv(void)
{
    // from WM8994 spec & from the driver
    uint8_t attvalue = VOLUME_IN_CONVERT(100 - CFG_GetParam(CFG_PARAM_LIN_ATTENUATION));
    float dbatt = (239 - attvalue) * 0.375f;
    float fatt = powf(10.f, dbatt / 20);
    return magmv_i * fatt;
}

static float DSP_CalcR(void)
{
    float RR = (cosf(phdif) * Rtotal * magdif) - (Rmeas + RmeasAdd);
    // NB: It can be negative here! OSL calibration gets rid of the sign.
    return RR;
}

float DSP_CalcX(void)
{
    return sinf(phdif) * Rtotal * magdif;
}

// Calculate VSWR from Z, based on Z0 from configuration
float DSP_CalcVSWR(DSP_RX Z)
{
    const float z0 = (float)CFG_GetParam(CFG_PARAM_R0);
    const float X2 = cimagf(Z) * cimagf(Z);
    float R = crealf(Z);
    if (R < 0.0f)
        R = 0.0f;

    const float num = (R - z0) * (R - z0) + X2;
    const float den = (R + z0) * (R + z0) + X2;
    float ro = sqrtf(num / _nonz(den));
    if (ro > .999f)
        ro = 0.999f;
    return (1.0f + ro) / (1.0f - ro);
}

uint32_t DSP_GetIF(void) // MOD
{
    return (uint32_t)IQ_FREQ;
}
