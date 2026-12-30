#include <math.h>
#include <float.h>
#include <string.h>
#include <stddef.h>
#include "oslfile.h"
#include "ff.h"
#include "crash.h"
#include "config.h"
#include "font.h"
#include "LCD.h"
#include "gen.h"
#include "dsp.h"
#include "si5351.h"

#define MAX_OSLFILES 16
#define OSL_BASE_R0 50.0f // Note: all OSL calibration coefficients are calculated using G based on 50 Ohms, not on CFG_PARAM_R0 !!!

#define OSL_SMALL_SCAN_STEP (100000)
#define OSL_SCAN_STEP (300000)
//#define OSL_SMALL_SCAN_STEP (100000)
//#define OSL_SCAN_STEP (300000)

// result: 1499 + 6167 = 7666 scan steps (100 kHz ... 2000 MHz)

#define OSL_TABLES_IN_SDRAM (1)

#define OSL_FREQUENCY_BORDER (150000000)		// 150 MHZ
// maximal possible entries:
#define OSL_ENTRIES ((MAX_BAND_FREQ - OSL_FREQUENCY_BORDER) / OSL_SCAN_STEP + (OSL_FREQUENCY_BORDER - BAND_FMIN) / OSL_SMALL_SCAN_STEP + 1)
// used entries:
#define OSL_NUM_VALID_ENTRIES ((CFG_GetParam(CFG_PARAM_BAND_FMAX) - OSL_FREQUENCY_BORDER) / OSL_SCAN_STEP + (OSL_FREQUENCY_BORDER - CFG_GetParam(CFG_PARAM_BAND_FMIN)) / OSL_SMALL_SCAN_STEP + 1)
// X.osl until 2026-12-24 held the whole table of that time (up to 1450 MHz): 5833 points
#define OSL_LEGACY_FULL (((1450000000ul - OSL_FREQUENCY_BORDER) / OSL_SCAN_STEP + (OSL_FREQUENCY_BORDER - BAND_FMIN) / OSL_SMALL_SCAN_STEP + 1) * sizeof(S_OSLDATA))
#define MID_IDX ((OSL_FREQUENCY_BORDER - CFG_GetParam(CFG_PARAM_BAND_FMIN)) / OSL_SMALL_SCAN_STEP)

extern void progress_cb(uint32_t new_percent);

static float _nonz(float f) __attribute__((unused));
static float complex _cnonz(float complex f) __attribute__((unused));

typedef float complex COMPLEX;

//static S_OSLDATA osl_data[OSL_ENTRIES];

//Hardware error correction structure

typedef enum
{
    OSL_FILE_EMPTY = 0x00,
    OSL_FILE_VALID = 0x01,
    OSL_FILE_SCANNED_SHORT = 0x02,
    OSL_FILE_SCANNED_LOAD = 0x04,
    OSL_FILE_SCANNED_OPEN = 0x08,
    OSL_FILE_SCANNED_ALL = OSL_FILE_SCANNED_SHORT | OSL_FILE_SCANNED_LOAD | OSL_FILE_SCANNED_OPEN
} OSL_FILE_STATUS;

#if (1 == OSL_TABLES_IN_SDRAM)
#define MEMATTR_OSL __attribute__((section(".user_sdram")))
#else
#define MEMATTR_OSL
#endif

//=================================================
//FOR LC METER
//-------------------------------------------------
//100,000 ~ 30Mhz
//100Khz Step ->
#define LC_MAX_FREQ (30000000)    //30Mhz
#define LC_MIN_FREQ (100000)      //100Khz
#define LC_OSL_SCAN_STEP (100000) //100Khz
//added KD8CEC for LC Measure
#define LC_OSL_ENTRIES (LC_MAX_FREQ / LC_OSL_SCAN_STEP + 2) //2 is buffer

static OSL_FILE_STATUS osl_file_status = OSL_FILE_EMPTY;

static OSL_ERRCORR MEMATTR_OSL osl_errCorr[OSL_ENTRIES] = {0};
static S_OSLDATA MEMATTR_OSL osl_data[OSL_ENTRIES] = {0};

static float MEMATTR_OSL WORK_BUFF[OSL_ENTRIES * sizeof(OSL_ERRCORR) / sizeof(float)] = {0};

float *WORK_Ptr = &WORK_BUFF[0];

int WorkBuffMode = 0; //0: Not use, 1:OSL, 2:VNA, 3:LC, 4...
OSL_ERRCORR *osl_txCorr = (OSL_ERRCORR *)&WORK_BUFF[0];
static S_OSLDATA *lc_osl_data = (S_OSLDATA *)&WORK_BUFF[0];

#ifdef _DEBUG_UART
void PrintOSLSize(void)
{
    DBG_Printf("1)err: OSL_ENTRIES:%u, OSL_ERRCORR:%u, osl_errCorr:%u", OSL_ENTRIES, sizeof(OSL_ERRCORR), sizeof(osl_errCorr));
    DBG_Printf("2)osl: OSL_ENTRIES:%u, S_OSLDATA:%u, osl_data:%u", OSL_ENTRIES, sizeof(S_OSLDATA), sizeof(osl_data));
    DBG_Printf("3)vna: OSL_ENTRIES:%u, OSL_ERRCORR:%u, osl_txCorr:%u", OSL_ENTRIES, sizeof(OSL_ERRCORR), sizeof(osl_txCorr));
    DBG_Printf("4)lc : LC_OSL_ENTRIES:%u, S_OSLDATA:%u, osl_txCorr:%u", LC_OSL_ENTRIES, sizeof(S_OSLDATA), sizeof(lc_osl_data));
}
#endif

static int32_t osl_file_loaded = -1;
static int32_t osl_err_loaded = 0;
static int32_t osl_tx_loaded = 0; //TX Calibration (Network Analyzer)
static int32_t osl_lc_loaded = 0; //LC Calibration

static const COMPLEX cmplus1 = 1.0f + 0.0fi;
static const COMPLEX cmminus1 = -1.0f + 0.0fi;

static int32_t OSL_LoadFromFile(void);

// Calibration file header (files written since 2026-12-25): which firmware and point grid made it.
// Files without it (older firmware) are still used when their size fits, with a note to recalibrate.
#define CAL_MAGIC 0x4C41434Bu // "KCAL"
#define CAL_VER 2             // 2: IQ measurement firmware
typedef struct
{
    uint32_t magic;
    uint16_t ver, kind;                // kind: CAL_HW, CAL_OSL, CAL_S21, CAL_LC
    uint32_t fmin, fmax;               // Band FMIN / FMAX at calibration, Hz
    uint32_t border, step_lo, step_hi; // grid: step_lo up to border, step_hi above
    uint32_t count, esize;             // points, bytes per point
} CAL_HDR;

enum { CAL_HW, CAL_OSL, CAL_S21, CAL_LC, CAL_KINDS, CAL_RAW = -1 }; // CAL_RAW: no header
enum { CS_NONE, CS_OK, CS_OLD, CS_BAD };                   // result of the last load
static const char *const cal_name[CAL_KINDS] = {"HW", "OSL", "S21", "L/C"};
static struct
{
    uint8_t st, warned;
    CAL_HDR h; // header of the file (magic 0: old format)
    char file[16];
} s_cal[CAL_KINDS];
static int s_calDefer; // startup: collect, then one message (OSL_ReportDefer)

static CAL_HDR cal_now(int kind, UINT esize, UINT count)
{
    if (kind == CAL_LC) // own grid, not the band
        return (CAL_HDR){CAL_MAGIC, CAL_VER, CAL_LC, LC_MIN_FREQ, LC_MAX_FREQ, LC_MAX_FREQ, LC_OSL_SCAN_STEP, LC_OSL_SCAN_STEP, count, esize};
    CAL_HDR h = {CAL_MAGIC, CAL_VER, (uint16_t)kind, CFG_GetParam(CFG_PARAM_BAND_FMIN), CFG_GetParam(CFG_PARAM_BAND_FMAX),
                 OSL_FREQUENCY_BORDER, OSL_SMALL_SCAN_STEP, OSL_SCAN_STEP, count, esize};
    return h;
}

static void cal_fmt_f(char *buf, uint32_t f)
{
    if (f % 1000000)
        sprintf(buf, "%lu kHz", (unsigned long)(f / 1000));
    else
        sprintf(buf, "%lu MHz", (unsigned long)(f / 1000000));
}

static int cal_fmt_range(char *buf, const CAL_HDR *h)
{
    char a[16], b[16];
    cal_fmt_f(a, h->fmin);
    cal_fmt_f(b, h->fmax);
    return sprintf(buf, "%s - %s, %lu points", a, b, (unsigned long)h->count);
}

// One message for all calibrations that do not fit the settings (each file once per session)
static void cal_report(void)
{
    char txt[320], *p = txt, kinds[24] = "";
    int bad = 0, n = 0;
    CAL_HDR now = cal_now(0, 0, OSL_NUM_VALID_ENTRIES);
    for (int k = 0; k < CAL_LC; k++) // "Now" is the band: not for L/C alone
        if ((s_cal[k].st == CS_OLD || s_cal[k].st == CS_BAD) && !s_cal[k].warned)
        {
            p += sprintf(p, "Now: ");
            p += cal_fmt_range(p, &now);
            break;
        }
    for (int k = 0; k < CAL_KINDS; k++)
    {
        if ((s_cal[k].st != CS_OLD && s_cal[k].st != CS_BAD) || s_cal[k].warned)
            continue;
        s_cal[k].warned = 1;
        bad |= s_cal[k].st == CS_BAD;
        p += sprintf(p, "%s%s %s: ", p > txt ? "\n" : "", cal_name[k], s_cal[k].file);
        if (s_cal[k].h.magic == CAL_MAGIC)
            p += cal_fmt_range(p, &s_cal[k].h);
        else
            p += sprintf(p, s_cal[k].st == CS_OLD ? "old format, used" : "old format, other settings");
        sprintf(kinds + strlen(kinds), "%s%s", n ? " + " : "", cal_name[k]);
        n++;
    }
    if (n == 0)
        return;
    sprintf(p, "\n%s: %s", bad ? "Calibrate again" : "Recalibration advised", kinds);
    WARNING(bad ? "Calibration does not match" : "Old calibration files", txt);
}

void OSL_ReportDefer(int on)
{
    s_calDefer = on;
    if (!on)
        cal_report();
}

// Writes a calibration file (header + 'count' points). On error shows a warning (the data
// stays valid in memory for this session, only the file is missing) and returns -1.
static int osl_save(const TCHAR *path, int kind, const void *data, UINT esize, UINT count)
{
    FIL fp;
    UINT bw = 0, bh = 0;
    const UINT size = esize * count;
    CAL_HDR h = cal_now(kind, esize, count);
    FRESULT res = f_open(&fp, path, FA_WRITE | FA_CREATE_ALWAYS);
    if (FR_OK == res)
    {
        if (kind != CAL_RAW)
            res = f_write(&fp, &h, sizeof h, &bh);
        if (FR_OK == res)
            res = f_write(&fp, data, size, &bw);
        FRESULT rc = f_close(&fp);
        if (FR_OK == res && (bw != size || (kind != CAL_RAW && bh != sizeof h)))
            res = FR_DENIED; // disk full
        if (FR_OK == res)
            res = rc;
    }
    if (FR_OK != res)
    {
        WARNINGF("Calibration not saved", "Cannot write %s (error %d).\n"
                                          "The calibration is used until power off,\n"
                                          "but it is not stored. Check the SD card.", path, (int)res);
        return -1;
    }
    if (kind != CAL_RAW)
    {
        s_cal[kind].st = CS_OK;
        s_cal[kind].h = h;
    }
    return 0;
}

// Reads 'count' points of a calibration file.
// - With a header: the grid (band start, steps) must be the same and the file must have at
//   least 'count' points (a higher Band FMAX at calibration is fine: same points first).
// - Old format (no header): the size must be 'count' points or 'full' bytes (X.osl until 2026-12-25).
// Otherwise its points would belong to other frequencies: not used, and a message shows the
// settings now and in the file. Returns 0 OK, 1 no file, 2 read error or does not fit.
static int osl_load(const TCHAR *path, int kind, void *data, UINT esize, UINT count, UINT full)
{
    FIL fp;
    UINT br = 0, hb = 0;
    const UINT size = esize * count;
    CAL_HDR h = {0};
    if (FR_OK != f_open(&fp, path, FA_READ | FA_OPEN_EXISTING))
    {
        if (kind != CAL_RAW)
            s_cal[kind].st = CS_NONE;
        return 1;
    }
    const DWORD fsize = f_size(&fp);
    int st = CS_BAD;
    FRESULT res = FR_OK;
    if (kind != CAL_RAW && fsize >= sizeof h)
        res = f_read(&fp, &h, sizeof h, &hb);
    if (FR_OK == res && hb == sizeof h && h.magic == CAL_MAGIC)
    {
        const CAL_HDR n = cal_now(kind, esize, count);
        if (h.ver == CAL_VER && h.kind == kind && h.fmin == n.fmin && h.border == n.border && h.step_lo == n.step_lo &&
            h.step_hi == n.step_hi && h.esize == esize && h.count >= count && fsize == sizeof h + h.count * esize)
        {
            st = CS_OK;
            res = f_read(&fp, data, size, &br);
        }
    }
    else if (FR_OK == res && (fsize == size || (full && fsize == full)))
    { // old format: what was read as a header is the first point(s)
        st = CS_OLD;
        memcpy(data, &h, hb);
        res = f_read(&fp, (uint8_t *)data + hb, size - hb, &br);
        br += hb;
        memset(&h, 0, sizeof h);
    }
    else
        memset(&h, 0, sizeof h);
    f_close(&fp);
    if (st != CS_BAD && (FR_OK != res || br != size))
        st = CS_NONE; // read error: not used
    if (kind == CAL_RAW)
    {
        if (st == CS_BAD)
            WARNINGF("Calibration does not match", "%s was made with other\n"
                                                   "settings. Calibrate again.", path);
        return st == CS_OLD ? 0 : 2;
    }
    const char *fn = strrchr(path, '/');
    fn = fn ? fn + 1 : path;
    if (strcmp(s_cal[kind].file, fn) != 0 || st != s_cal[kind].st || memcmp(&h, &s_cal[kind].h, sizeof h) != 0)
        s_cal[kind].warned = 0; // another file or another result: tell again
    strncpy(s_cal[kind].file, fn, sizeof s_cal[kind].file - 1);
    s_cal[kind].st = st;
    s_cal[kind].h = h;
    if (!s_calDefer)
        cal_report();
    return (st == CS_OK || st == CS_OLD) ? 0 : 2;
}

static void warn_no_osl_file(void)
{
    WARNING("No calibration file selected", "Select an OSL file (A, B, ...) in the\n"
                                            "calibration menu first.");
}

uint32_t OSL_GetCalFreqByIdx(int32_t idx)
{
    if ((idx < 0) || (idx >= OSL_NUM_VALID_ENTRIES))
        return 0;
    if (idx <= MID_IDX)
        return CFG_GetParam(CFG_PARAM_BAND_FMIN) + idx * OSL_SMALL_SCAN_STEP;
    else
        return OSL_FREQUENCY_BORDER + (idx - MID_IDX) * OSL_SCAN_STEP;
}

//Fix by OM0IM: now returns floor instead of round in order to linearly interpolate
//HW calibration in OSL_CorrectErr(). This improves precision on low frequencies.
int GetIndexForFreq(uint32_t fhz)
{
    int idx = -1;
    if (fhz < CFG_GetParam(CFG_PARAM_BAND_FMIN))
        return idx;
    if (fhz <= CFG_GetParam(CFG_PARAM_BAND_FMAX))
    {
        //idx = (int)roundf((float)fhz / OSL_SCAN_STEP) - BAND_FMIN / OSL_SCAN_STEP;
        if (fhz <= OSL_FREQUENCY_BORDER)
            idx = (int)(fhz - CFG_GetParam(CFG_PARAM_BAND_FMIN)) / OSL_SMALL_SCAN_STEP;
        else
            idx = (int)(fhz - OSL_FREQUENCY_BORDER) / OSL_SCAN_STEP + MID_IDX;
    }
    return idx;
}

//------------------------------------------------------------------------------
static volatile int s_abort; // CANCEL touched during a calibration scan (OSL_Abort from the progress callback)

void OSL_Abort(void)
{
    s_abort = 1;
}

int OSL_Aborted(void)
{
    return s_abort;
}

// repeat.bin: bit n = OSL file n ('A' + n) was made before the last HW calibration.
// File dates are no use here: the clock may be not set.
static uint16_t repeat_read(void)
{
    TCHAR path[64];
    uint16_t mask = 0;
    sprintf(path, "%s/repeat.bin", g_cfg_osldir);
    return osl_load(path, CAL_RAW, &mask, sizeof mask, 1, 0) == 0 ? mask : 0; // no file: nothing to repeat
}

static void repeat_write(uint16_t mask)
{
    TCHAR path[64];
    sprintf(path, "%s/repeat.bin", g_cfg_osldir);
    osl_save(path, CAL_RAW, &mask, sizeof mask, 1);
}

int OSL_NeedsRepeat(void)
{
    const int32_t n = OSL_GetSelected();
    return n >= 0 && n < MAX_OSLFILES && ((repeat_read() >> n) & 1);
}

int32_t OSL_IsErrCorrLoaded(void)
{
    return osl_err_loaded;
}

void OSL_LoadErrCorr(void)
{
    TCHAR path[64];

    osl_err_loaded = 0;

    sprintf(path, "%s/errcorr.osl", g_cfg_osldir);
    if (osl_load(path, CAL_HW, osl_errCorr, sizeof(*osl_errCorr), OSL_NUM_VALID_ENTRIES, 0) == 0)
        osl_err_loaded = 1;
}

void OSL_ScanErrCorr(void (*progresscb)(uint32_t))
{
    uint32_t i;
    s_abort = 0;
    for (i = 0; i < OSL_NUM_VALID_ENTRIES && !s_abort; i++)
    {
        uint32_t freq = OSL_GetCalFreqByIdx(i);
        GEN_SetMeasurementFreq(freq);
        DSP_Measure(freq, 0, 0, GEN_Scans(freq, CFG_GetParam(CFG_PARAM_OSL_NSCANS)));

        osl_errCorr[i].mag0 = 1.0f / DSP_MeasuredDiff();
        osl_errCorr[i].phase0 = DSP_MeasuredPhase();
        if (progresscb)
            progresscb((i * 100) / OSL_NUM_VALID_ENTRIES);
    }
    GEN_SetMeasurementFreq(0);
    if (s_abort)
    { // cancelled: the stored calibration again (the table is half overwritten)
        OSL_LoadErrCorr();
        return;
    }
    osl_err_loaded = 1; // valid in memory, stored by OSL_SaveErrCorr
}

void OSL_SaveErrCorr(void)
{
    TCHAR path[64];
    sprintf(path, "%s/errcorr.osl", g_cfg_osldir);
    f_mkdir(g_cfg_osldir);
    if (osl_save(path, CAL_HW, osl_errCorr, sizeof(*osl_errCorr), OSL_NUM_VALID_ENTRIES) == 0)
        repeat_write(0xFFFF); // every OSL file is older now
}

//Linear interpolation; idea: OM0IM, DH1AKF
void OSL_CorrectErr(uint32_t fhz, float *magdif, float *phdif)
{
    if (!osl_err_loaded)
        return;
    int idx = GetIndexForFreq(fhz);
    if (-1 == idx)
        return;
    float correct = 0.f, v0 = 0.f, diff = 0.f, factor;
    if (fhz >= CFG_GetParam(CFG_PARAM_BAND_FMAX))
        correct = 0.0f;
    else
    {
        v0 = osl_errCorr[idx].mag0;
        diff = osl_errCorr[idx + 1].mag0 - v0;
    }
    if (idx >= MID_IDX)
        factor = (float)(fhz - OSL_FREQUENCY_BORDER) / OSL_SCAN_STEP - (idx - MID_IDX);
    //factor=(float)(fhz-OSL_FREQUENCY_BORDER)/OSL_SCAN_STEP;
    else
        factor = (float)(fhz - CFG_GetParam(CFG_PARAM_BAND_FMIN)) / OSL_SMALL_SCAN_STEP - idx; // was FMIN / step only: no HW correction below 150 MHz
    //factor=(float)(fhz-CFG_GetParam(CFG_PARAM_BAND_FMIN)/OSL_SMALL_SCAN_STEP);

    // factor -= trunc(factor);
    if ((-1.f <= factor) && (factor <= 1.f))
    {

        *magdif *= (v0 + diff * factor);

        if (fhz == CFG_GetParam(CFG_PARAM_BAND_FMAX))
            correct = 0.0f;
        else
        {
            v0 = osl_errCorr[idx].phase0;
            diff = osl_errCorr[idx + 1].phase0 - v0;
        }

        correct = v0 + diff * factor;

        *phdif -= correct;
    }
}

//---------------------------------------------------------------------------------

// Function to calculate determinant of 3x3 matrix
// Input: 3x3 matrix [[a, b, c],
//                    [m, n, k],
//                    [u, v, w]]
static COMPLEX Determinant3(const COMPLEX a, const COMPLEX b, const COMPLEX c,
                            const COMPLEX m, const COMPLEX n, const COMPLEX k,
                            const COMPLEX u, const COMPLEX v, const COMPLEX w)
{
    return a * n * w + b * k * u + m * v * c - c * n * u - b * m * w - a * k * v;
}

//Cramer's rule implementation (see Wikipedia article)
//Solves three equations with three unknowns
static void CramersRule(const COMPLEX a11, const COMPLEX a12, const COMPLEX a13, const COMPLEX b1,
                        const COMPLEX a21, const COMPLEX a22, const COMPLEX a23, const COMPLEX b2,
                        const COMPLEX a31, const COMPLEX a32, const COMPLEX a33, const COMPLEX b3,
                        COMPLEX *pResult)
{
    COMPLEX div = Determinant3(a11, a12, a13, a21, a22, a23, a31, a32, a33);
    div = _cnonz(div);
    pResult[0] = Determinant3(b1, a12, a13, b2, a22, a23, b3, a32, a33) / div;
    pResult[1] = Determinant3(a11, b1, a13, a21, b2, a23, a31, b3, a33) / div;
    pResult[2] = Determinant3(a11, a12, b1, a21, a22, b2, a31, a32, b3) / div;
}

//Ensure f is nonzero (to be safely used as denominator)
static float _nonz(float f)
{
    if (0.f == f || -0.f == f)
        return 1e-30; //Small, but much larger than __FLT_MIN__ to avoid INF result
    return f;
}

static float complex _cnonz(float complex f)
{
    if (0.f == cabsf(f))
        return 1e-30 + 0.fi; //Small, but much larger than __FLT_MIN__ to avoid INF result
    return f;
}

//Parabolic interpolation
// Let (x1,y1), (x2,y2), and (x3,y3) be the three "nearest" points and (x,y)
// be the "concerned" point, with x2 < x < x3. If (x,y) is to lie on the
// parabola through the three points, you can express y as a quadratic function
// of x in the form:
//    y = a*(x-x2)^2 + b*(x-x2) + y2
// where a and b are:
//    a = ((y3-y2)/(x3-x2)-(y2-y1)/(x2-x1))/(x3-x1)
//    b = ((y3-y2)/(x3-x2)*(x2-x1)+(y2-y1)/(x2-x1)*(x3-x2))/(x3-x1)
float complex OSL_ParabolicInterpolation(float complex y1, float complex y2, float complex y3, //values for frequencies x1, x2, x3
                                         float x1, float x2, float x3,                         //frequencies of respective y values
                                         float x)                                              //Frequency between x2 and x3 where we want to interpolate result
{
    float complex z1 = (y3 - y2) / (x3 - x2);
    float complex z2 = (y2 - y1) / (x2 - x1);
    //float complex a = ((y3-y2)/(x3-x2)-(y2-y1)/(x2-x1))/(x3-x1);// a may be zero (if all points are collinear)
    float complex a = (z1 - z2) / (x3 - x1); // a may be zero (if all points are collinear)
    float complex b = (z1 * (x2 - x1) + z2 * (x3 - x2)) / (x3 - x1);
    // float complex res = a * (x - x2) * (x - x2) + b * (x - x2) + y2;// avoid powf function
    float complex res = (x - x2) * (a * (x - x2) + b) + y2; // avoid the powf function
    return res;
}

float complex OSL_CubicInterpolation(float complex y0, float complex y1, float complex y2, float complex y3, float t)
{
    const float a = t + 1.f, b = t - 1.f, c = t - 2.f;
    return y0 * (-t * b * c / 6.f) + y1 * (a * b * c / 2.f) + y2 * (-a * t * c / 2.f) + y3 * (a * t * b / 6.f);
}

int32_t OSL_GetSelected(void)
{
    return (int32_t)CFG_GetParam(CFG_PARAM_OSL_SELECTED);
}

int32_t OSL_IsSelectedValid(void)
{
    if (OSL_GetSelected() >= 0 && osl_file_loaded != OSL_GetSelected()) // another file was selected
        OSL_LoadFromFile();
    if (-1 == OSL_GetSelected() || osl_file_status != OSL_FILE_VALID)
        return 0;
    return 1;
}

const char *OSL_GetSelectedName(void)
{
    static char fn[2];
    if (OSL_GetSelected() < 0 || OSL_GetSelected() >= MAX_OSLFILES)
        return "None";
    fn[0] = (char)(OSL_GetSelected() + (int32_t)'A');
    fn[1] = '\0';
    return fn;
}

void OSL_Select(int32_t index)
{
    if (index >= 0 && index < MAX_OSLFILES)
        CFG_SetParam(CFG_PARAM_OSL_SELECTED, index);
    else
        CFG_SetParam(CFG_PARAM_OSL_SELECTED, ~0);
    CFG_Flush();
    OSL_LoadFromFile();
}

// One standard (short / load / open) into the field at byte offset 'off' of S_OSLDATA
static void osl_scan_std(void (*progresscb)(uint32_t), size_t off, uint32_t scannedFlag)
{
#define OSL_G(i) (*(COMPLEX *)((uint8_t *)&osl_data[i] + off))
    if (OSL_GetSelected() < 0)
    {
        warn_no_osl_file();
        return;
    }

    osl_file_status &= ~OSL_FILE_VALID;
    s_abort = 0;

    int i;
    for (i = 0; i < OSL_NUM_VALID_ENTRIES && !s_abort; i++)
    {
        uint32_t oslCalFreqHz = OSL_GetCalFreqByIdx(i);
        if (oslCalFreqHz == 0)
            break;
        if (i == 0)
            DSP_Measure(oslCalFreqHz, 1, 0, GEN_Scans(oslCalFreqHz, CFG_GetParam(CFG_PARAM_OSL_NSCANS))); //First run is fake to let the filter stabilize

        DSP_Measure(oslCalFreqHz, 1, 0, GEN_Scans(oslCalFreqHz, CFG_GetParam(CFG_PARAM_OSL_NSCANS)));
        OSL_G(i) = OSL_GFromZ(DSP_MeasuredZ(), OSL_BASE_R0);
        if (progresscb)
            progresscb((i * 100) / OSL_NUM_VALID_ENTRIES);
    }
    GEN_SetMeasurementFreq(0);
    if (s_abort)
        return; // the caller reloads the stored file
    osl_file_status |= scannedFlag;
#undef OSL_G
}

void OSL_ScanShort(void (*progresscb)(uint32_t))
{
    osl_scan_std(progresscb, offsetof(S_OSLDATA, gshort), OSL_FILE_SCANNED_SHORT);
}

void OSL_ScanLoad(void (*progresscb)(uint32_t))
{
    osl_scan_std(progresscb, offsetof(S_OSLDATA, gload), OSL_FILE_SCANNED_LOAD);
}

void OSL_ScanOpen(void (*progresscb)(uint32_t))
{
    osl_scan_std(progresscb, offsetof(S_OSLDATA, gopen), OSL_FILE_SCANNED_OPEN);
}

static void OSL_StoreFile(void)
{
    TCHAR path[64];

    if ((-1 == OSL_GetSelected()) || (osl_file_status != OSL_FILE_VALID))
        return;
    sprintf(path, "%s/%s.osl", g_cfg_osldir, OSL_GetSelectedName());
    f_mkdir(g_cfg_osldir);
    if (osl_save(path, CAL_OSL, osl_data, sizeof(*osl_data), OSL_NUM_VALID_ENTRIES) == 0 && OSL_NeedsRepeat())
        repeat_write(repeat_read() & ~(1u << OSL_GetSelected()));
}

static int32_t OSL_LoadFromFile(void)
{
    TCHAR path[64];
    if (-1 == OSL_GetSelected())
    {
        osl_file_status = OSL_FILE_EMPTY;
        osl_file_loaded = -1;
        return -1;
    }

    osl_file_loaded = OSL_GetSelected(); //It's OK here, at least we tried to load it

    sprintf(path, "%s/%s.osl", g_cfg_osldir, OSL_GetSelectedName());
    const int lr = osl_load(path, CAL_OSL, osl_data, sizeof(*osl_data), OSL_NUM_VALID_ENTRIES, OSL_LEGACY_FULL);
    if (lr != 0)
    {
        osl_file_status = OSL_FILE_EMPTY;
        return lr;
    }
    osl_file_status = OSL_FILE_VALID;
    return 0;
}

//Calculate OSL correction coefficients and write to flash in place of original values
void OSL_Calculate(void)
{
    if (OSL_GetSelected() < 0)
    {
        warn_no_osl_file();
        return;
    }

    if ((osl_file_status & OSL_FILE_SCANNED_ALL) != OSL_FILE_SCANNED_ALL)
    {
        WARNING("Calibration incomplete", "Measure SHORT, LOAD and OPEN first,\nthen save.");
        return;
    }

    float r = (float)CFG_GetParam(CFG_PARAM_OSL_RLOAD);
    COMPLEX gammaLoad = (r - OSL_BASE_R0) / (r + OSL_BASE_R0) + 0.0fi;
    r = CFG_GetParam(CFG_PARAM_OSL_RSHORT);
    COMPLEX gammaShort = (r - OSL_BASE_R0) / (r + OSL_BASE_R0) + 0.0fi;
    r = CFG_GetParam(CFG_PARAM_OSL_ROPEN);
    COMPLEX gammaOpen = (r - OSL_BASE_R0) / (r + OSL_BASE_R0) + 0.0fi;

    //Calculate calibration coefficients from measured reflection coefficients
    int i;
    for (i = 0; i < OSL_NUM_VALID_ENTRIES; i++)
    {
        S_OSLDATA *pd = &osl_data[i];
        COMPLEX result[3]; //[e00, e11, de]
        COMPLEX a12 = gammaShort * pd->gshort;
        COMPLEX a22 = gammaLoad * pd->gload;
        COMPLEX a32 = gammaOpen * pd->gopen;
        COMPLEX a13 = cmminus1 * gammaShort;
        COMPLEX a23 = cmminus1 * gammaLoad;
        COMPLEX a33 = cmminus1 * gammaOpen;
        CramersRule(cmplus1, a12, a13, pd->gshort,
                    cmplus1, a22, a23, pd->gload,
                    cmplus1, a32, a33, pd->gopen,
                    result);
        pd->e00 = result[0];
        pd->e11 = result[1];
        pd->de = result[2];
    }

    //Now store calculated data to file
    osl_file_status = OSL_FILE_VALID;
    osl_file_loaded = OSL_GetSelected();
    OSL_StoreFile();
}

float complex OSL_GFromZ(float complex Z, float Rbase)
{
    float complex Z0 = Rbase + 0.0 * I;
    float complex G = (Z - Z0) / (Z + Z0);
    if (isnan(crealf(G)) || isnan(cimagf(G)))
    {
        return 0.99999999f + 0.0fi;
    }
    return G;
}

float complex OSL_ZFromG(float complex G, float Rbase)
{
    float gr2 = powf(crealf(G), 2);
    float gi2 = powf(cimagf(G), 2);
    float dg = _nonz(powf((1.0f - crealf(G)), 2) + gi2);

    float r = Rbase * (1.0f - gr2 - gi2) / dg;
    if (r < 0.0f) //Sometimes it overshoots a little due to limited calculation accuracy
        r = 0.0f;
    float x = Rbase * 2.0f * cimagf(G) / dg;
    return r + x * I;
}

//Correct measured G (vs OSL_BASE_R0) using selected OSL calibration file
static float complex OSL_CorrectG(uint32_t fhz, float complex gMeasured)
{
    uint32_t fr1;
    float prop;
    if (fhz < BAND_FMIN || fhz > CFG_GetParam(CFG_PARAM_BAND_FMAX)) //We can't do anything with frequencies beyond the range
    {
        return gMeasured;
    }

    if (OSL_GetSelected() < 0 || !OSL_IsSelectedValid())
    {
        return gMeasured;
    }

    int i, k = 0;
    S_OSLDATA oslData;
    COMPLEX gResult;
    //i = (fhz - BAND_FMIN) / OSL_SCAN_STEP; //Nearest lower OSL file record index
    i = GetIndexForFreq(fhz);
    fr1 = OSL_GetCalFreqByIdx(i);
    if ((fr1 == fhz) && (i != MID_IDX))
    {
        k = 1; // No interpolation necessary.
        oslData = osl_data[i];
    }
    else
    {
        if (i == 0)
        { // first interval
            //Corner cases. Linearly interpolate two OSL factors for two nearby records
            //(there is no third point for this interval)
            prop = (float)(fhz - fr1) / OSL_SMALL_SCAN_STEP; //proportion
            k = 2;
        }
        else if (i == MID_IDX - 1)
        {        // discontinuity: linear interpolation
            i--; // to avoid MID_IDX
            k = 2;
            prop = (float)(fhz - fr1) / OSL_SMALL_SCAN_STEP + 1.0f;
        }
        else if (i == MID_IDX)
        { // discontinuity: linear interpolation
            i += 2;
            k = 2;
            prop = (float)(fhz - fr1) / OSL_SCAN_STEP - 2.0f;
        }
        else if (i == MID_IDX + 1)
        { // discontinuity: linear interpolation
            i++;
            k = 2;
            prop = (float)(fhz - fr1) / OSL_SCAN_STEP - 1.0f;
        }
        else if (fr1 > CFG_GetParam(CFG_PARAM_BAND_FMAX) - OSL_SCAN_STEP)
        { //Last interval
            prop = (float)(fhz - fr1) / OSL_SCAN_STEP;
            k = 2;
        }
        if (k == 2)
        { // linear interpolation
            oslData.e00 = (osl_data[i + 1].e00 - osl_data[i].e00) * prop + osl_data[i].e00;
            oslData.e11 = (osl_data[i + 1].e11 - osl_data[i].e11) * prop + osl_data[i].e11;
            oslData.de = (osl_data[i + 1].de - osl_data[i].de) * prop + osl_data[i].de;
        }
    }
    if (k == 0 && CFG_GetParam(CFG_PARAM_CUBIC) && i + 2 < (int)OSL_NUM_VALID_ENTRIES)
    { // 4 equally spaced points i-1 .. i+2 (the 150 MHz step change and the ends are linear above)
        const float t = (float)(fhz - fr1) / (float)(OSL_GetCalFreqByIdx(i + 1) - fr1);
        oslData.e00 = OSL_CubicInterpolation(osl_data[i - 1].e00, osl_data[i].e00, osl_data[i + 1].e00, osl_data[i + 2].e00, t);
        oslData.e11 = OSL_CubicInterpolation(osl_data[i - 1].e11, osl_data[i].e11, osl_data[i + 1].e11, osl_data[i + 2].e11, t);
        oslData.de = OSL_CubicInterpolation(osl_data[i - 1].de, osl_data[i].de, osl_data[i + 1].de, osl_data[i + 2].de, t);
    }
    else if (k == 0)
    { //We have three OSL points near fhz, thusly using parabolic interpolation
        float f1, f2, f3;
        f1 = (float)OSL_GetCalFreqByIdx(i - 1);
        f2 = (float)fr1; // =f[i]                  // f2 <= fhz < f3
        f3 = (float)OSL_GetCalFreqByIdx(i + 1);

        oslData.e00 = OSL_ParabolicInterpolation(osl_data[i - 1].e00, osl_data[i].e00, osl_data[i + 1].e00,
                                                 f1, f2, f3, (float)(fhz));
        oslData.e11 = OSL_ParabolicInterpolation(osl_data[i - 1].e11, osl_data[i].e11, osl_data[i + 1].e11,
                                                 f1, f2, f3, (float)(fhz));
        oslData.de = OSL_ParabolicInterpolation(osl_data[i - 1].de, osl_data[i].de, osl_data[i + 1].de,
                                                f1, f2, f3, (float)(fhz));
    }
    //At this point oslData contains correction structure for given frequency fhz

    gResult = gMeasured * oslData.e11 - oslData.de; //Denominator
    gResult = (gMeasured - oslData.e00) / _cnonz(gResult);
    return gResult;
}

float complex OSL_CorrectZ(uint32_t fhz, float complex zMeasured)
{
    COMPLEX g = OSL_GFromZ(zMeasured, OSL_BASE_R0);
    g = OSL_CorrectG(fhz, g);
    if (crealf(g) > 1.0f)
        g = 1.0f + cimagf(g) * I;
    else if (crealf(g) < -1.0f)
        g = -1.0f + cimagf(g) * I;
    if (cimagf(g) > 1.0f)
        g = crealf(g) + 1.0f * I;
    else if (cimagf(g) < -1.0f)
        g = crealf(g) - 1.0f * I;
    g = OSL_ZFromG(g, OSL_BASE_R0);
    return g;
}

//Convert G to magnitude (-1 .. 1) and angle in degrees (-180 .. 180)
//returning complex just for convenience, with magnitude in its real part, and angle in imaginary
float complex OSL_GtoMA(float complex G)
{
    float mag = cabsf(G);
    if (0.f == fabs(mag)) //Handle special case where atan2 is undefined
        return 0.f + 0.fi;
    float phaseDegrees = cargf(G) * 180. / M_PI;
    return mag + phaseDegrees * I;
}

//===========================================================
//KD8CEC'S CALIBRATION
//for S21 Gain, LC Meter
//-----------------------------------------------------------

//===========================================================
//Network Analyzer (S21 Gain)Calibration
//KD8CEC
//-----------------------------------------------------------
int32_t OSL_HasTXAttenuator(void)
{
    return OSL_IsTXCorrLoaded() && osl_txCorr[0].valAtt > 0;
}

int32_t OSL_IsTXCorrLoaded(void)
{
    return (osl_tx_loaded == 1) && (WorkBuffMode == 2);
}

void OSL_LoadTXCorr(void)
{
    TCHAR path[64];

    osl_tx_loaded = 0;
    WorkBuffMode = 0;

    osl_txCorr = (OSL_ERRCORR *)&WORK_BUFF[0]; // DH1AKF
    WORK_Ptr = &WORK_BUFF[0];

    sprintf(path, "%s/txcorr.osl", g_cfg_osldir);
    if (osl_load(path, CAL_S21, osl_txCorr, sizeof(OSL_ERRCORR), OSL_NUM_VALID_ENTRIES, 0) != 0)
        return;
    osl_tx_loaded = 1;
    WorkBuffMode = 2;
}

// Returns 0 on success, -1 when there is no signal (calibration cancelled)
int32_t OSL_ScanTXCorr(void (*progresscb)(uint32_t))
{
    uint32_t i;
    float trackCalValue;

    WorkBuffMode = 2;
    osl_tx_loaded = 0; // the buffer is being overwritten
    osl_txCorr = (OSL_ERRCORR *)&WORK_BUFF[0];
    S21progress_cb(0);

    CLK2_drive = 0; // CLK2: 2mA => -4 dBm   ((8 mA => +5 dBm ))
    s_abort = 0;

    for (i = 0; i < OSL_NUM_VALID_ENTRIES; i++)
    {
        uint32_t freq = OSL_GetCalFreqByIdx(i);
        if (s_abort)
        { // cancelled: nothing saved, the stored file is loaded again when needed
            GEN_SetMeasurementFreq(0);
            CLK2_drive = 3;
            WorkBuffMode = 0;
            return -2;
        }

        trackCalValue = DSP_MeasureTrack(freq, 0, 0, 2); //TX Via S2

        if (trackCalValue < 0.0000001) // was 0.3
        {
            GEN_SetMeasurementFreq(0);
            CLK2_drive = 3;   // back to the normal +5 dBm
            WorkBuffMode = 0; // force reloading the stored file (if any)
            WARNINGF("No signal", "No S21 signal at %lu kHz.\n"
                                  "Connect the S21 output to the input\n"
                                  "and start the calibration again.",
                     (unsigned long)(freq / 1000));
            return -1;
        }

        osl_txCorr[i].val0 = trackCalValue;
        osl_txCorr[i].valAtt = 0;

        S21progress_cb((i * 100) / OSL_NUM_VALID_ENTRIES);
    }
    GEN_SetMeasurementFreq(0);
    CLK2_drive = 3; // the window can be left without step 2
    return 0;
}

void OSL_ScanTXAttenuator(void (*progresscb)(uint32_t))
{
    uint32_t i;

    S21progress_cb(0);

    CLK2_drive = 0; // CLK2: 2 mA => -4 dBm
    s_abort = 0;

    for (i = 0; i < OSL_NUM_VALID_ENTRIES; i++)
    {
        uint32_t freq = OSL_GetCalFreqByIdx(i);
        if (s_abort)
        { // cancelled: nothing saved
            GEN_SetMeasurementFreq(0);
            CLK2_drive = 3;
            WorkBuffMode = 0;
            return;
        }

        osl_txCorr[i].valAtt = DSP_MeasureTrack(freq, 0, 0, 2);

        S21progress_cb((i * 100) / OSL_NUM_VALID_ENTRIES);
    }

    GEN_SetMeasurementFreq(0);
    CLK2_drive = 3; // CLK2: 8 mA => +5 dBm
}

void SaveS21CorrToFile(void)
{
    GEN_SetMeasurementFreq(0);
    // Valid in memory even if saving fails
    osl_tx_loaded = 1;
    WorkBuffMode = 2;
    //Store to file
    TCHAR path[64];
    sprintf(path, "%s/txcorr.osl", g_cfg_osldir);
    f_mkdir(g_cfg_osldir);
    osl_save(path, CAL_S21, osl_txCorr, sizeof(OSL_ERRCORR), OSL_NUM_VALID_ENTRIES);
}

//-----------------------------------------------------------------------------

//===========================================================
//LC Meter Calibration
//KD8CEC
//-----------------------------------------------------------

uint8_t lc_cal_status = 0;
#define LC_CAL_SHORT 1
#define LC_CAL_LOAD 2
#define LC_CAL_OPEN 4

#define LC_CAL_COUNT 3 //Count of Calibration for LC Meter

int32_t OSL_IsLCCorrLoaded(void)
{
    return osl_lc_loaded;
}

int GetLCOSLFreq(uint32_t targetIndex)
{
    return targetIndex * LC_OSL_SCAN_STEP + LC_MIN_FREQ;
}

int GetLCOSLIndex(uint32_t targetFrequency)
{
    return (targetFrequency - LC_MIN_FREQ) / LC_OSL_SCAN_STEP;
}

int32_t LC_OSL_GetSelected(void)
{
    return (int32_t)CFG_GetParam(CFG_PARAM_LC_OSL_SELECTED);
}

void LC_OSL_ScanShort(void)
{
    if (LC_OSL_GetSelected() < 0)
    {
        WARNING("No LC calibration file selected", "Select an LC calibration file first.");
        return;
    }

    WorkBuffMode = 0;

    //osl_file_status &= ~OSL_FILE_VALID;
    int i;
    for (i = 0; i < LC_OSL_ENTRIES; i++)
    {
        uint32_t oslCalFreqHz = GetLCOSLFreq(i);

        if (oslCalFreqHz == 0)
            break;

        if (i == 0)
            DSP_Measure(oslCalFreqHz, 1, 0, LC_CAL_COUNT); //First run is fake to let the filter stabilize

        DSP_Measure(oslCalFreqHz, 1, 0, LC_CAL_COUNT);

        COMPLEX rx = DSP_MeasuredZ();
        COMPLEX gamma = OSL_GFromZ(rx, OSL_BASE_R0);

        lc_osl_data[i].gshort = gamma;
    }

    GEN_SetMeasurementFreq(0);
    lc_cal_status |= LC_CAL_SHORT;
}

void LC_OSL_ScanLoad(void)
{
    if (LC_OSL_GetSelected() < 0)
    {
        WARNING("No LC calibration file selected", "Select an LC calibration file first.");
        return;
    }

    WorkBuffMode = 0;
    int i;
    for (i = 0; i < LC_OSL_ENTRIES; i++)
    {
        //uint32_t oslCalFreqHz = GetLCMeasureFreq(i);
        uint32_t oslCalFreqHz = GetLCOSLFreq(i);

        if (oslCalFreqHz == 0)
            break;
        if (i == 0)
            DSP_Measure(oslCalFreqHz, 1, 0, LC_CAL_COUNT); //First run is fake to let the filter stabilize

        DSP_Measure(oslCalFreqHz, 1, 0, LC_CAL_COUNT);

        COMPLEX rx = DSP_MeasuredZ();
        COMPLEX gamma = OSL_GFromZ(rx, OSL_BASE_R0);

        lc_osl_data[i].gload = gamma;
    }
    GEN_SetMeasurementFreq(0);
    lc_cal_status |= LC_CAL_LOAD;
}

void LC_OSL_ScanOpen(void)
{
    if (LC_OSL_GetSelected() < 0)
    {
        WARNING("No LC calibration file selected", "Select an LC calibration file first.");
        return;
    }

    int i;

    WorkBuffMode = 0;
    for (i = 0; i < LC_OSL_ENTRIES; i++)
    {
        //uint32_t oslCalFreqHz = GetLCMeasureFreq(i);
        uint32_t oslCalFreqHz = GetLCOSLFreq(i);

        if (oslCalFreqHz == 0)
            break;

        if (i == 0)
            DSP_Measure(oslCalFreqHz, 1, 0, LC_CAL_COUNT); //First run is fake to let the filter stabilize

        DSP_Measure(oslCalFreqHz, 1, 0, LC_CAL_COUNT);

        COMPLEX rx = DSP_MeasuredZ();
        COMPLEX gamma = OSL_GFromZ(rx, OSL_BASE_R0);

        lc_osl_data[i].gopen = gamma;
    }

    GEN_SetMeasurementFreq(0);
    lc_cal_status |= LC_CAL_OPEN;
}

const char *LC_OSL_GetSelectedName(void)
{
    static char fn[2];
    fn[0] = (char)(LC_OSL_GetSelected() + (int32_t)'A');
    fn[1] = '\0';
    return fn;
}

static void LC_OSL_StoreFile(void)
{
    TCHAR path[64];

    WorkBuffMode = 0;
    //if ((-1 == OSL_GetSelected()) || (osl_file_status != OSL_FILE_VALID))
    //    return;
    sprintf(path, "%s/%s.lc", g_cfg_osldir, LC_OSL_GetSelectedName());
    f_mkdir(g_cfg_osldir);
    osl_save(path, CAL_LC, lc_osl_data, sizeof(*lc_osl_data), LC_OSL_ENTRIES);
    WorkBuffMode = 3; // valid in memory even if saving failed
}

int32_t LC_OSL_LoadFromFile(void)
{
    TCHAR path[64];

    osl_lc_loaded = 0;
    lc_cal_status = 0;

    if (-1 == LC_OSL_GetSelected())
    {
        return -1;
    }

    //osl_file_loaded = OSL_GetSelected(); //It's OK here, at least we tried to load it

    sprintf(path, "%s/%s.lc", g_cfg_osldir, LC_OSL_GetSelectedName());
    WorkBuffMode = 0;
    const int lr = osl_load(path, CAL_LC, lc_osl_data, sizeof(*lc_osl_data), LC_OSL_ENTRIES, 0);
    if (lr != 0)
    {
        lc_cal_status = 0;
        return lr;
    }
    lc_cal_status = 0x80;
    osl_lc_loaded = 1;
    WorkBuffMode = 3;

    return 0;
}

//Calculate OSL correction coefficients and write to flash in place of original values
void LC_OSL_Calculate(void)
{
    if (LC_OSL_GetSelected() < 0)
    {
        WARNING("No LC calibration file selected", "Select an LC calibration file first.");
        return;
    }

    //ianlee
    float r = (float)CFG_GetParam(CFG_PARAM_OSL_RLOAD);                //50ohm
    COMPLEX gammaLoad = (r - OSL_BASE_R0) / (r + OSL_BASE_R0) + 0.0fi; //50 - 50 / 50 + 50 + i
    r = CFG_GetParam(CFG_PARAM_OSL_RSHORT);
    COMPLEX gammaShort = (r - OSL_BASE_R0) / (r + OSL_BASE_R0) + 0.0fi; //50 - 50 / 50 + 50 + i
    r = CFG_GetParam(CFG_PARAM_OSL_ROPEN);
    COMPLEX gammaOpen = (r - OSL_BASE_R0) / (r + OSL_BASE_R0) + 0.0fi; //50 - 50 / 50 + 50 + i

    int i;
    for (i = 0; i < LC_OSL_ENTRIES; i++)
    {
        S_OSLDATA *pd = &lc_osl_data[i];
        COMPLEX result[3];                     //[e00, e11, de]
        COMPLEX a12 = gammaShort * pd->gshort; //adj gammashort
        COMPLEX a22 = gammaLoad * pd->gload;   //adj gammaLoad
        COMPLEX a32 = gammaOpen * pd->gopen;   //adj gammaOpen

        /*
        static const COMPLEX cmplus1 = 1.0f + 0.0fi;
        static const COMPLEX cmminus1 = -1.0f + 0.0fi;
        */
        COMPLEX a13 = cmminus1 * gammaShort;
        COMPLEX a23 = cmminus1 * gammaLoad;
        COMPLEX a33 = cmminus1 * gammaOpen;

        CramersRule(cmplus1, a12, a13, pd->gshort,
                    cmplus1, a22, a23, pd->gload,
                    cmplus1, a32, a33, pd->gopen,
                    result);

        pd->e00 = result[0];
        pd->e11 = result[1];
        pd->de = result[2];
    }

    LC_OSL_StoreFile();
}

void LC_OSL_Save(void)
{
    if (!(lc_cal_status & LC_CAL_SHORT && lc_cal_status & LC_CAL_LOAD && lc_cal_status & LC_CAL_OPEN))
        return;

    LC_OSL_Calculate();

    lc_cal_status = 0x80;
    osl_lc_loaded = 1;
}

//======================================================
//Calibration for LC
//------------------------------------------------------

int32_t LC_OSL_IsSelectedValid(void)
{
    if (-1 == LC_OSL_GetSelected() || lc_cal_status != 0x80)
        return 0;

    return 1;
}

//Correct measured G (vs OSL_BASE_R0) using selected OSL calibration file
static float complex LC_OSL_CorrectG(uint32_t fhz, float complex gMeasured)
{
    //if (OSL_GetSelected() >= 0 && osl_file_loaded != OSL_GetSelected()) //Reload OSL file if needed
    //    OSL_LoadFromFile();
    if (LC_OSL_GetSelected() < 0 || !LC_OSL_IsSelectedValid())
    {
        return gMeasured;
    }

    int lcIndex = GetLCOSLIndex(fhz);

    S_OSLDATA oslData;
    oslData = lc_osl_data[lcIndex];

    //At this point oslData contains correction structure for given frequency fhz
    COMPLEX gResult = gMeasured * oslData.e11 - oslData.de; //Denominator
    gResult = (gMeasured - oslData.e00) / _cnonz(gResult);
    return gResult;
}

float complex LC_OSL_CorrectZ(uint32_t fhz, float complex zMeasured)
{
    if (WorkBuffMode != 3)
    {
        return zMeasured;
    }

    COMPLEX g = OSL_GFromZ(zMeasured, OSL_BASE_R0);

    g = LC_OSL_CorrectG(fhz, g);

    if (crealf(g) > 1.0f)
        g = 1.0f + cimagf(g) * I;
    else if (crealf(g) < -1.0f)
        g = -1.0f + cimagf(g) * I;
    if (cimagf(g) > 1.0f)
        g = crealf(g) + 1.0f * I;
    else if (cimagf(g) < -1.0f)
        g = crealf(g) - 1.0f * I;

    g = OSL_ZFromG(g, OSL_BASE_R0);
    return g;
}

/*  ********** test *****************
S_OSLDATA oslDataMax, oslData1, oslData2, oslData3;
int MaxIndex[4];
float MaxDiff[4];

void SmoothOSL(void){// find local singularities
float d, d1,d2,d3;
uint32_t f1;
int i, k=0;

    oslDataMax.e00=oslDataMax.e11=oslDataMax.de=0;

    for (i = 0; i < OSL_NUM_VALID_ENTRIES; i++){

        oslData1.e00 = fabs(osl_data[i+1].e00 - osl_data[i].e00);
        oslData1.e11 = fabs(osl_data[i+1].e11 - osl_data[i].e11);
        oslData1.de = fabs(osl_data[i+1].de - osl_data[i].de);
        d1=oslData1.e00+oslData1.e11+oslData1.de;

        oslData2.e00 = fabs(osl_data[i+2].e00 - osl_data[i+1].e00);
        oslData2.e11 = fabs(osl_data[i+2].e11 - osl_data[i+1].e11);
        oslData2.de = fabs(osl_data[i+2].de - osl_data[i+1].de);
        d2=oslData2.e00+oslData2.e11+oslData2.de;

        oslData3.e00 = fabs(osl_data[i+3].e00 - osl_data[i+2].e00);
        oslData3.e11 = fabs(osl_data[i+3].e11 - osl_data[i+2].e11);
        oslData3.de = fabs(osl_data[i+3].de - osl_data[i+2].de);
        d3=oslData3.e00+oslData3.e11+oslData3.de;

        if (d1>d2) {
            if((d2>d3)||(d1>d3)) {//d1 is maximum
                MaxIndex[0]=i;
                MaxDiff[0]=d1;
            }
        }
        else if(d2>d3) {// d2 is maximum
                MaxIndex[0]=i+1;
                MaxDiff[0]=d2;
        }
        else {// d3 is maximum
                MaxIndex[0]=i+2;
                MaxDiff[0]=d3;
        }
    }

int breaker=0, r, pos=30;
char buf[50];

    for(r=1;r<4;r++){
        for (i = 0; i < OSL_NUM_VALID_ENTRIES; i++){
            for(k=0;k<4;k++)
                if((i>=MaxIndex[k]-2)&&(i<=MaxIndex[k])) {
                        breaker=1;
                        break;
                };
            }
            if(breaker==1){
                breaker=0;
                continue;
            }

            oslData1.e00 = fabs(osl_data[i+1].e00 - osl_data[i].e00);
            oslData1.e11 = fabs(osl_data[i+1].e11 - osl_data[i].e11);
            oslData1.de = fabs(osl_data[i+1].de - osl_data[i].de);
            d1=oslData1.e00+oslData1.e11+oslData1.de;

            oslData2.e00 = fabs(osl_data[i+2].e00 - osl_data[i+1].e00);
            oslData2.e11 = fabs(osl_data[i+2].e11 - osl_data[i+1].e11);
            oslData2.de = fabs(osl_data[i+2].de - osl_data[i+1].de);
            d2=oslData2.e00+oslData2.e11+oslData2.de;

            oslData3.e00 = fabs(osl_data[i+3].e00 - osl_data[i+2].e00);
            oslData3.e11 = fabs(osl_data[i+3].e11 - osl_data[i+2].e11);
            oslData3.de = fabs(osl_data[i+3].de - osl_data[i+2].de);
            d3=oslData3.e00+oslData3.e11+oslData3.de;

            d=oslDataMax.e00+oslDataMax.e11+oslDataMax.de;

            if (d1>d2) {
                if((d2>d3)||(d1>d3)) {//d1 is maximum
                    MaxIndex[r]=i;
                    MaxDiff[r]=d1;
            }
            else if(d2>d3) {// d2 is maximum
                    MaxIndex[r]=i+1;
                    MaxDiff[r]=d2;
            }
            else {// d3 is maximum
                    MaxIndex[r]=i+2;
                    MaxDiff[r]=d3;
            }
        }
        f1=OSL_GetCalFreqByIdx(MaxIndex[r]);
        sprintf(buf, " Problems %.2f kHz %diff %.3g", (float)f1/1000, MaxDiff[r]);
        FONT_Write(FONT_FRAN, TextColor, BackGrColor, 0, pos, buf);//LCD_BLUE
        pos+=32;
    }
}

*/
