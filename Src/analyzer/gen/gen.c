/*
 *   (c) Yury Kuchura
 *   kuchura@gmail.com
 *
 *   Modified by KD8CEC for CLK2
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */
#include "si5351.h"
#include "gen.h"
#include "dsp.h"
#include "config.h"
#include "stm32746g_discovery_audio.h"
#include "crash.h"
#include "main.h"

static uint32_t lastSetFreq = 14000000ul;

//Generator driver descriptor
typedef struct
{
    void (*Init)(void);      //Initialize generator
    void (*Off)(void);       //Shutdown generator
    void (*SetF0)(uint32_t); //Set F0 frequency (i.e. measurement frequency)
    void (*SetLO)(uint32_t); //Set LO frequency (i.e. F0 + IF)
    void (*SetTX)(uint32_t); //Set TX frequency (i.e. measurement frequency)
} GenDrv_t;

static GenDrv_t gen = {0}; //Generator driver descriptor

void GEN_Init(void)
{
    // Si5351 only (the ADF4350 / ADF4351 / Si5338A drivers were never selectable: removed 2026-12-25)
    gen.Init = si5351_Init;
    gen.Off = si5351_Off;
    gen.SetF0 = si5351_SetF0;
    gen.SetLO = si5351_SetLO;
    gen.SetTX = si5351_SetF2;

    //Initialize generator
    gen.Init();
}

// Harmonic of the Si5351 output used for fhz: 1 up to Si5351 max freq, then 3, 5 and,
// with Config "7th harmonic", 7 above 5 x max (else the 5th up to the band limit)
uint32_t GEN_Harmonic(uint32_t fhz)
{
    const uint32_t fmax = CFG_GetParam(CFG_PARAM_SI5351_MAX_FREQ);
    if (fhz <= fmax)
        return 1;
    if (fhz <= 3 * fmax)
        return 3;
    if (fhz <= 5 * fmax || !CFG_GetParam(CFG_PARAM_HARM7))
        return 5;
    return 7;
}

// Blocks per measurement point: n (Config "... N scans") is for the 7th harmonic, 2 fewer for each
// lower harmonic (the weaker signal up high needs more averaging): 7th n, 5th n-2, 3rd n-4,
// fundamental n-6, at least 1. fhz 0: the frequency set last.
uint32_t GEN_Scans(uint32_t fhz, uint32_t n)
{
    const uint32_t less = 7 - GEN_Harmonic(fhz ? fhz : lastSetFreq);
    return (n > less) ? n - less : 1;
}

void GEN_SetMeasurementFreq(uint32_t fhz)
{
    uint32_t IF = DSP_GetIF(); //Required IF frequency
    if (fhz == 0)
    {
        gen.Off();
        return;
    }

    const uint32_t h = GEN_Harmonic(fhz);
    gen.SetF0(fhz / h);
    gen.SetLO((fhz - IF) / h);

    lastSetFreq = fhz;
    Sleep(0); // was 2 WK
}

//KD8CEC
void GEN_SetTXFreq(uint32_t fhz)
{
    uint32_t IF = DSP_GetIF(); //Required IF frequency
    if (fhz == 0)
    {
        gen.Off();
        return;
    }

    const uint32_t h = GEN_Harmonic(fhz);
    gen.SetTX(fhz / h);
    gen.SetLO((fhz - IF) / h);

    lastSetFreq = fhz;
    //Sleep(0);// was 2 WK
}

void GEN_SetLOFreq(uint32_t frqu1)
{ // ** WK ** 02.04.2018

    gen.SetLO(frqu1 / GEN_Harmonic(frqu1));
}

void GEN_SetF0Freq(uint32_t frqu1)
{ // ** WK ** 02.04.2018
    if (frqu1 == 0)
    {
        gen.Off();
        return;
    }

    gen.SetF0(frqu1 / GEN_Harmonic(frqu1));
}

void GEN_SetClk2Freq(uint32_t frqu1)
{ // ** WK ** 22.10.2020
    if (frqu1 == 0)
    {
        gen.Off();
        return;
    }

    gen.SetTX(frqu1 / GEN_Harmonic(frqu1));
}

uint32_t GEN_GetLastFreq()
{
    return lastSetFreq;
}
