#ifndef _OSLFILE_H_
#define _OSLFILE_H_

#include <complex.h>
#include <stdint.h>
#include "config.h"

typedef union
{
    struct
    {
        float mag0;   //Magnitude ratio correction coefficient
        float phase0; //Phase correction value
    };
    struct
    {
        float val0;
        float valAtt;
    };
} OSL_ERRCORR;

//OSL calibration data structure
typedef union
{
    struct
    {
        float complex e00; //e00 correction coefficient
        float complex e11; //e11 correction coefficient
        float complex de;  //delta-e correction coefficient
    };
    struct
    {
        float complex gshort; //measured gamma for short load
        float complex gload;  //measured gamma for 50 Ohm load
        float complex gopen;  //measured gamma for open load
    };
} S_OSLDATA;

extern OSL_ERRCORR *osl_txCorr;
extern float *WORK_Ptr;

float complex OSL_GFromZ(float complex Z, float Rbase);
float complex OSL_ZFromG(float complex Z, float Rbase);
float complex OSL_CorrectZ(uint32_t fhz, float complex zMeasured);
float complex OSL_GtoMA(float complex G);
float complex OSL_ParabolicInterpolation(float complex y1, float complex y2, float complex y3, //values for frequencies x1, x2, x3
                                         float x1, float x2, float x3,                         //frequencies of respective y values
                                         float x);                                             //Frequency between x2 and x3 where we want to interpolate result
// Cubic through 4 equally spaced values y0..y3 (Lagrange), at t (0..1) between y1 and y2
float complex OSL_CubicInterpolation(float complex y0, float complex y1, float complex y2, float complex y3, float t);

int32_t OSL_GetSelected(void);
const char *OSL_GetSelectedName(void);
void OSL_Select(int32_t index);
int32_t OSL_IsSelectedValid(void);

void OSL_ScanOpen(void (*progresscb)(uint32_t));
void OSL_ScanShort(void (*progresscb)(uint32_t));
void OSL_ScanLoad(void (*progresscb)(uint32_t));
void OSL_Calculate(void);
void OSL_LoadErrCorr(void);
void OSL_Abort(void);  // stop the running calibration scan (from its progress callback)
int OSL_Aborted(void); // the last calibration scan was stopped
void OSL_ReportDefer(int on); // 1: collect calibration file messages, 0: show them as one
void OSL_ScanErrCorr(void (*progresscb)(uint32_t)); // in memory only
void OSL_SaveErrCorr(void);
int OSL_NeedsRepeat(void); // the selected OSL file is older than the HW calibration
void OSL_CorrectErr(uint32_t fhz, float *magdif, float *phdif);
int32_t OSL_IsErrCorrLoaded(void);
//KD8CEC
void OSL_LoadTXCorr(void);
int32_t OSL_ScanTXCorr(void (*progresscb)(uint32_t)); // in memory only; 0 = OK, -1 = no signal (warning shown)
void OSL_ScanTXAttenuator(void (*progresscb)(uint32_t)); // in memory only
float OSL_CorrectTX(float inp, float Corr0dB, float CorrAtt);
int32_t OSL_IsTXCorrLoaded(void);
int32_t OSL_HasTXAttenuator(void); // the loaded S21 calibration has step 2 (attenuator)
int OSL_Calc_dBPix(float inp);
extern void progress_cb(uint32_t new_percent);
extern void S21progress_cb(uint32_t new_percent);
void SaveS21CorrToFile(void);
uint32_t OSL_GetCalFreqByIdx(int32_t idx);
int GetIndexForFreq(uint32_t fhz);
void SmoothOSL(void);

#endif //_OSLFILE_H_
