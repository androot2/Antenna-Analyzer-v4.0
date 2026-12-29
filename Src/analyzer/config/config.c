#include "config.h"
#include "ff.h"
#include "crash.h"
#include "gen.h"
#include "dsp.h"
#include "ui.h"
#include <string.h>
#include <stdint.h>
#include <stdio.h>
#include "main.h"

static uint32_t g_cfg_array[CFG_NUM_PARAMS] = {0};
const char *g_aa_dir = "/analyzer";
static const char *g_cfg_dir = "/analyzer/config";
static const char *g_cfg_fpath = "/analyzer/config/config.bin";
const char *g_cfg_osldir = "/analyzer/osl";
static uint32_t resetRequired = 0;
uint8_t ColourSelection;
bool FatLines;
int BeepOn1;
static uint32_t rqExit;
uint32_t BackGrColor;
uint32_t CurvColor;
uint32_t TextColor;
uint32_t Color1;
uint32_t Color2;
uint32_t Color3;
uint32_t Color4;

typedef enum
{
    CFG_PARAM_T_U8,  //8-bit unsigned
    CFG_PARAM_T_U16, //16-bit unsigned
    CFG_PARAM_T_U32, //32-bit unsigned
    CFG_PARAM_T_S8,  //8-bit signed
    CFG_PARAM_T_S16, //16-bit signed
    CFG_PARAM_T_S32, //32-bit signed
    CFG_PARAM_T_F32, //32-bit float
    CFG_PARAM_T_CH,  //char**[]
} CFG_PARAM_TYPE_t;

// Parameter groups shown in the configuration editor (group 0 = default)
typedef enum
{
    CFG_GRP_SYNTH = 0,
    CFG_GRP_OSL,
    CFG_GRP_HW,
    CFG_GRP_MEAS,
    CFG_GRP_SYS,
    CFG_GRP_COMM,
    CFG_GRP_COUNT
} CFG_GROUP_t;

static const char *const grpNames[CFG_GRP_COUNT] = {"Si5351", "OSL values", "Analog/HW",
													"Measure","Display", "Communic.",};

typedef struct
{
    CFG_PARAM_t id;            //ID of the configuration parameter, see CFG_PARAM_t
    const char *idstring;      //Short parameter name to be displayed
    uint32_t nvalues;          //Number of values in allowed values array. Can be 0 if not relevant.
    const int32_t *values;     //Array of integer values that can be selected for parameter. Length is specified in .values
    const char **strvalues;    //Array of alternative string representations for values that can be selected for parameter. Length of the array must be in .values
    CFG_PARAM_TYPE_t type;     //Parameter value type, see CFG_PARAM_TYPE_t
    const char *dstring;       //Detailed description of the parameter
    uint32_t repeatdelay;      //Nonzero if continuous tap of value should be detected. Number of ms to sleep between callbacks
    uint32_t (*isvalid)(void); //Optional callback that can be defined. This function should return zero if parameter should not be displayed.
    uint32_t resetRequired;    //Nonzero if reset is required to apply parameter
    uint8_t group;             //CFG_GROUP_t this parameter belongs to
} CFG_CHANGEABLE_PARAM_DESCR_t;

//Integer array macro
#define CFG_IARR(...) \
    (const int32_t[]) { __VA_ARGS__ }
//Character array macro
#define CFG_SARR(...) \
    (const char *[]) { __VA_ARGS__ }
//Float array macro
#define CFG_FARR(...) \
    (const float[]) { __VA_ARGS__ }

static uint32_t isShowHidden(void)
{
    return 1 == CFG_GetParam(CFG_PARAM_SHOW_HIDDEN);
}

//Array of user changeable parameters descriptors
static const CFG_CHANGEABLE_PARAM_DESCR_t cfg_ch_descr_table[] =
    {
// GROUP Measure
		{.id = CFG_PARAM_IQ_NSAMPLES,
		 .idstring = "IQ N samples",
		 .nvalues = 4,
		 .values = CFG_IARR(96, 192, 384, 768),
		 .type = CFG_PARAM_T_U32,
		 .dstring = "Audio samples per IQ measurement. More: less noise, slower scans",
		 .group = CFG_GRP_MEAS},
		{.id = CFG_PARAM_IQ_WINDOW,
		 .idstring = "IQ window",
		 .nvalues = 2,
		 .values = CFG_IARR(0, 1),
		 .strvalues = CFG_SARR("Off", "Hann"),
		 .type = CFG_PARAM_T_U32,
		 .dstring = "Hann window in IQ: rejects strong signals near the IF better, a little more noise",
		 .group = CFG_GRP_MEAS},
		{.id = CFG_PARAM_CUBIC,
		 .idstring = "Cubic interp",
		 .nvalues = 2,
		 .values = CFG_IARR(0, 1),
		 .strvalues = CFG_SARR("Off", "On"),
		 .type = CFG_PARAM_T_U32,
		 .dstring = "Cubic (4-point) interpolation of OSL data and FAST sweep points. Off: parabola (3 points)",
		 .group = CFG_GRP_MEAS},
		{.id = CFG_PARAM_PAN_CENTER_F,
		 .idstring = "Sweep center",
		 .nvalues = 2,
		 .values = CFG_IARR(0, 1),
		 .strvalues = CFG_SARR("Start F", "Center F"),
		 .type = CFG_PARAM_T_U32,
		 .dstring = "Select start or center f in FREQ SWEEP",
		 .group = CFG_GRP_MEAS},
		{.id = CFG_PARAM_MEAS_NSCANS,
		 .idstring = "Meas. N scans",
		 .nvalues = 8,
		 .values = CFG_IARR(1, 3, 5, 7, 9, 11, 13, 15),
		 .type = CFG_PARAM_T_U32,
		 .dstring = "Measurement: scans per point on the 7th harmonic; 5th: N-2, 3rd: N-4, fundamental: N-6 (at least 1)",
		 .group = CFG_GRP_MEAS},
		{.id = CFG_PARAM_PAN_NSCANS,
		 .idstring = "Sweep N scans",
		 .nvalues = 8,
		 .values = CFG_IARR(1, 3, 5, 7, 9, 11, 13, 15),
		 .type = CFG_PARAM_T_U32,
		 .dstring = "Sweep: scans per point on the 7th harmonic; 5th: N-2, 3rd: N-4, fundamental: N-6 (at least 1)",
		 .group = CFG_GRP_MEAS},
		{.id = CFG_PARAM_PAN_AUTOSPEED,
		 .idstring = "Sweep speed",
		 .nvalues = 7,
		 .values = CFG_IARR(4, 8, 10, 12, 14, 16, 20),
		 .type = CFG_PARAM_T_U32,
		 .dstring = "Automatic measuring speed in FREQ SWEEP",
		 .group = CFG_GRP_MEAS},
		{.id = CFG_PARAM_S21_AUTOSPEED,
		 .idstring = "S21 speed",
		 .nvalues = 7,
		 .values = CFG_IARR(4, 8, 10, 12, 14, 16, 20),
		 .type = CFG_PARAM_T_U32,
		 .dstring = "Automatic measuring speed in VNA |S21| Gain",
		 .group = CFG_GRP_MEAS},
		{.id = CFG_PARAM_ATTENUATOR,       // added by DH1AKF
		 .idstring = "Attenuator for S21", // 03.11.2020 / 19.11.2020
		 .type = CFG_PARAM_T_U32,
		 .nvalues = 7,
		 .values = CFG_IARR(10, 16, 20, 30, 40, 50, 60),
		 .strvalues = CFG_SARR("10 dB", "16 dB", "20 dB", "30 dB", "40 dB", "50 dB", "60 dB"),
		 .dstring = "Calibrate S21 with additional Attenuator",
		 .group = CFG_GRP_MEAS},
		{.id = CFG_PARAM_R0,
		 .idstring = "Z0",
		 .nvalues = 6,
		 .values = CFG_IARR(28, 50, 75, 100, 150, 300),
		 .type = CFG_PARAM_T_U32,
		 .dstring = "Selected base impedance (Z0) for Smith Chart and VSWR",
		 .group = CFG_GRP_MEAS},
		{.id = CFG_PARAM_S11_SHOW,
		 .idstring = "S11 graph show",
		 .type = CFG_PARAM_T_U32,
		 .nvalues = 2,
		 .values = CFG_IARR(0, 1),
		 .strvalues = CFG_SARR("No", "Yes"),
		 .dstring = "Set to Yes to show S11 graph in the FREQ SWEEP",
		 .group = CFG_GRP_MEAS},
		{.id = CFG_PARAM_S1P_TYPE,
		 .idstring = "S1P file type",
		 .type = CFG_PARAM_T_U32,
		 .nvalues = 3,
		 .values = CFG_IARR(CFG_S1P_TYPE_S_MA, CFG_S1P_TYPE_S_RI, CFG_S1P_TYPE_Z_RI),
		 .strvalues = CFG_SARR("S MA R 50", "S RI R 50", "Z RI R50"),
		 .dstring = "Touchstone S1P file type saved with screenshot. Default is S MA R 50.",
		 .group = CFG_GRP_MEAS},
		{.id = CFG_PARAM_TDR_VF,
		 .idstring = "TDR Vf",
		 .dstring = "Velocity factor for TDR, percent (1..100)",
		 .type = CFG_PARAM_T_U8,
		 //.repeatdelay = 100,
		 .group = CFG_GRP_MEAS},
// GROUP OSL calib.
	   {.id = CFG_PARAM_OSL_SELECTED,
		 .idstring = "OSL selected",
		 .nvalues = 17,
		 .values = CFG_IARR(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, -1),
		 .strvalues = CFG_SARR("A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O", "P", "None"),
		 .type = CFG_PARAM_T_S32,
		 .dstring = "Selected OSL (calibration) file",
		 .group = CFG_GRP_OSL},
		{.id = CFG_PARAM_OSL_NSCANS,
		 .idstring = "OSL N scans",
		 .nvalues = 8,
		 .values = CFG_IARR(1, 3, 5, 7, 9, 11, 13, 15),
		 .type = CFG_PARAM_T_U32,
		 .dstring = "OSL and HW calibration: scans per point on the 7th harmonic; 5th: N-2, 3rd: N-4, fundamental: N-6 (at least 1)",
		 .group = CFG_GRP_OSL},
		{.id = CFG_PARAM_OSL_RLOAD,
		 .idstring = "OSL R load",
		 .nvalues = 4,
		 .values = CFG_IARR(50, 75, 100, 150),
		 .type = CFG_PARAM_T_U32,
		 .dstring = "LOAD R for OSL calibration, Ohm",
		 .group = CFG_GRP_OSL},
		{.id = CFG_PARAM_OSL_RSHORT,
		 .idstring = "OSL R short",
		 .nvalues = 3,
		 .values = CFG_IARR(0, 5, 10),
		 .type = CFG_PARAM_T_U32,
		 .dstring = "SHORT R for OSL calibration, Ohm",
		 .group = CFG_GRP_OSL},
		{.id = CFG_PARAM_OSL_ROPEN,
		 .idstring = "OSL R open",
		 .nvalues = 6,
		 .values = CFG_IARR(300, 333, 500, 750, 1000, 999999),
		 .strvalues = CFG_SARR("300", "333", "500", "750", "1000", "Open"),
		 .type = CFG_PARAM_T_U32,
		 .dstring = "OPEN R for OSL calibration, Ohm",
		 .group = CFG_GRP_OSL},
// GROUP Analog/HW
		{.id = CFG_PARAM_PGA_GAIN,
		 .idstring = "PGA gain",
		 .nvalues = 16,
		 .values = CFG_IARR(-15, -12, -9, -6, -3, 0, 3, 6, 9, 12, 15, 18, 21, 24, 27, 30),
		 .type = CFG_PARAM_T_S8,
		 .dstring = "Audio inputs analog gain, dB. Requires reset.",
		 .isvalid = isShowHidden,
		 .resetRequired = 1,
		 .group = CFG_GRP_HW},
		{.id = CFG_PARAM_LIN_ATTENUATION,
	     .idstring = "LIN attenuation",
		 .nvalues = 11,
		 .values = CFG_IARR(0, 3, 6, 9, 12, 15, 18, 21, 24, 27, 30),
		 .type = CFG_PARAM_T_U8,
		 .dstring = "Audio inputs digital attenuation, dB. Requires reset.",
		 .isvalid = isShowHidden,
		 .resetRequired = 1,
		 .group = CFG_GRP_HW},
		{.id = CFG_PARAM_BRIDGE_RM,
		 .idstring = "RF bridge Rm",
		 .nvalues = 4,
		 .values = (int32_t *)CFG_FARR(1.f, 2.f, 5.1f, 10.f),
		 .type = CFG_PARAM_T_F32,
		 .dstring = "Bridge Rm value, Ohm",
		 .isvalid = isShowHidden,
		 .group = CFG_GRP_HW},
		{.id = CFG_PARAM_BRIDGE_RADD,
		 .idstring = "RF bridge Radd",
		 .nvalues = 7,
		 .values = (int32_t *)CFG_FARR(33.f, 51.f, 75.f, 100.f, 120.f, 150.f, 200.f),
		 .type = CFG_PARAM_T_F32,
		 .dstring = "Bridge Radd value, Ohm",
		 .isvalid = isShowHidden,
		 .group = CFG_GRP_HW},
		{.id = CFG_PARAM_BAND_FMIN,
		 .idstring = "Band f min",
		 .type = CFG_PARAM_T_U32,
		 .nvalues = 5,                                                                     // ** WK **
		 .values = CFG_IARR(100000ul, 200000ul, 300000ul, 400000ul, 500000ul),             // ** WK **
		 .strvalues = CFG_SARR("100 kHz", "200 kHz*", "300 kHz*", "400 kHz*", "500 kHz*"), // ** WK **
		 .isvalid = isShowHidden,
		 .dstring = "Lower frequency band limit. If changed, full recalibration is required.",
		 .resetRequired = 1,
		 .group = CFG_GRP_HW},
		{.id = CFG_PARAM_BAND_FMAX,
		 .idstring = "Band f max",
		 .type = CFG_PARAM_T_U32,
		 .nvalues = 23, // ** WK **; above 1450 MHz: 7th harmonic (1820 / 1890 / 1960 = 7 x 260 / 270 / 280 MHz)
		 .values = CFG_IARR(150000000ul, 200000000ul, 300000000ul, 450000000ul, 480000000ul, 500000000ul, 550000000ul,
							590000000ul, 600000000ul, 810000000ul, 870000000ul, 1000000000ul, 1300000000ul, 1350000000ul, 1400000000ul, 1450000000ul,
							1500000000ul, 1600000000ul, 1700000000ul, 1820000000ul, 1890000000ul, 1960000000ul, 2000000000ul),
		 .strvalues = CFG_SARR("150 MHz", "200 MHz*", "300 MHz*", "450 MHz*", "480 MHz*", "500 MHz*", "550 MHz*",
							   "590 MHz*", "600 MHz*", "810 MHz*", "870 MHz*", "1000 MHz*", "1300 MHz*", "1350 MHz*", "1400 MHz*", "1450 MHz*",
							   "1500 MHz*", "1600 MHz*", "1700 MHz*", "1820 MHz*", "1890 MHz*", "1960 MHz*", "2000 MHz*"),
		 .isvalid = isShowHidden,
		 .dstring = "Upper frequency band limit. If changed, full recalibration is required.",
		 .resetRequired = 1,
		 .group = CFG_GRP_HW},
// GROUP SI5351
        {.id = CFG_PARAM_SI5351_XTAL_FREQ,
         .idstring = "SI5351 crystal freq",
         .nvalues = 6,
		 .strvalues = CFG_SARR("25 MHz", "26 MHz", "27 MHz", "30 MHz", "32 MHz", "33 MHz"),
         .values = CFG_IARR(25000000ul, 26000000ul, 27000000ul, 30000000ul, 32000000ul, 33000000ul),
         .type = CFG_PARAM_T_U32,
         .dstring = "Si5351 crystal frequency, Hz",
         .isvalid = isShowHidden,
         .group = CFG_GRP_SYNTH},
        {.id = CFG_PARAM_SI5351_BUS_BASE_ADDR,
         .idstring = "SI5351 I2C address",
         .nvalues = 4,
         .values = CFG_IARR(0x00, 0xC0, 0xC4, 0xCE),
         .strvalues = CFG_SARR("Autodetect", "C0h", "C4h", "CEh"),
         .type = CFG_PARAM_T_U8,
         .dstring = "Si5351 I2C device address (default C0h)",
         .isvalid = isShowHidden,
         .group = CFG_GRP_SYNTH},
        {.id = CFG_PARAM_SI5351_CORR,
         .idstring = "SI5351 freq corr.",
         .type = CFG_PARAM_T_S16,
         .dstring = "Si5351 crystal frequency correction, Hz",
         .isvalid = isShowHidden,
         //.repeatdelay = 2, // Modifed for more speed adjust
         .group = CFG_GRP_SYNTH},
        {.id = CFG_PARAM_SI5351_MAX_FREQ,
         .idstring = "SI5351 max freq",
         .type = CFG_PARAM_T_U32,
         .nvalues = 6,
         .strvalues = CFG_SARR("160 MHz", "200 MHz", "260 MHz", "270 MHz", "280 MHz", "290 MHz"),
         .values = CFG_IARR(160000000ul, 200000000ul, 260000000ul, 270000000ul, 280000000ul, 290000000ul),
         .dstring = "Maximum frequency that Si5351 can output (160/200/270/280/290 MHz)",
         .isvalid = isShowHidden,
         .group = CFG_GRP_SYNTH},
        {.id = CFG_PARAM_SI5351_CAPS,
         .idstring = "SI5351 crystal caps",
         .type = CFG_PARAM_T_U8,
         .nvalues = 3,
         .strvalues = CFG_SARR("6 pF", "8 pF", "10 pF"),
         .values = CFG_IARR(1, 2, 3),
         .dstring = "Crystal internal load capacitance. Needs oscillator test if changed.",
         .isvalid = isShowHidden,
         .resetRequired = 1,
         .group = CFG_GRP_SYNTH},
// GROUP Comm
        {.id = CFG_PARAM_HTTP_ENABLE,
         .idstring = "HTTP screen",
         .nvalues = 2,
         .values = CFG_IARR(0, 1),
         .strvalues = CFG_SARR("Off", "On"),
         .type = CFG_PARAM_T_U32,
         .dstring = "Screen view in a web browser via LAN. Address: main menu, bottom left",
         .group = CFG_GRP_COMM},
		{.id = CFG_PARAM_COM_PORT,
		 .idstring = "COM port",
		 .nvalues = 2,
		 .values = CFG_IARR(COM1, COM2),
		 .strvalues = CFG_SARR("COM1 (ST-Link)", "COM2 (on the shield)"),
		 .type = CFG_PARAM_T_U32,
		 .dstring = "Select serial port to be used for remote control. Requires reset.",
		 .isvalid = isShowHidden,
		 .resetRequired = 1,
		 .group = CFG_GRP_COMM},
		{.id = CFG_PARAM_COM_SPEED,
		 .idstring = "COM baudrate",
		 .nvalues = 5,
		 .values = CFG_IARR(9600, 19200, 38400, 57600, 115200),
		 .type = CFG_PARAM_T_U32,
		 .dstring = "Serial port baudrate. Requires reset.",
		 .isvalid = isShowHidden,
		 .resetRequired = 1,
		 .group = CFG_GRP_COMM},
		{//additions 19.09.2020 DH1AKF (DG2DRF, VE7IT)
		 .id = CFG_PARAM_SEREMUL, // added by VE7IT
		 .idstring = "Serial emulation",
		 .type = CFG_PARAM_T_U32,
		 .nvalues = 3,
		 .values = CFG_IARR(CFG_PROTO_AA600, CFG_PROTO_LINSMITH, CFG_PROTO_NANOVNA),
		 .strvalues = CFG_SARR("AA600", "N2PK Linsmith", "NanoVNA"),
		 .dstring = "Serial remote protocol emulation",
		 .group = CFG_GRP_COMM},
		{.id = CFG_PARAM_HARM7,
		 .idstring = "7th harmonic",
		 .nvalues = 2,
		 .values = CFG_IARR(0, 1),
		 .strvalues = CFG_SARR("Off", "On"),
		 .type = CFG_PARAM_T_U32,
		 .dstring = "Above 5 x Si5351 max freq use the 7th harmonic (Si5351 within its limit, weaker signal). Recalibrate after a change",
		 .group = CFG_GRP_SYNTH},
// GROUP Display
		{.id = CFG_PARAM_SHOW_HIDDEN,
		 .idstring = "Show hidden",
		 .type = CFG_PARAM_T_U32,
		 .nvalues = 2,
		 .values = CFG_IARR(0, 1),
		 .strvalues = CFG_SARR("No", "Yes"),
		 .dstring = "Show hidden menu parameters.",
		 .group = CFG_GRP_SYS},
        {.id = CFG_PARAM_LOWPWR_TIME,
         .idstring = "Low power timer",
         .nvalues = 6,
         .values = CFG_IARR(0, 30000, 60000, 120000, 180000, 300000),
         .strvalues = CFG_SARR("Off", "30s", "1 min", "2 min", "3 min", "5 min"),
         .type = CFG_PARAM_T_U32,
         .dstring = "Enter low power mode (display off) after this period of inactivity. Tap to wake up.",
         .group = CFG_GRP_SYS},
        {.id = CFG_PARAM_SCREENSHOT_FORMAT,
         .idstring = "SNAP .bmp or .png",
         .type = CFG_PARAM_T_U32,
         .nvalues = 2,
         .values = CFG_IARR(0, 1),
         .strvalues = CFG_SARR("BMP", "PNG"),
         .isvalid = isShowHidden,
         .dstring = "Snapshot file format",
         .group = CFG_GRP_SYS},
        {.id = CFG_PARAM_REGION, // added by DG2DRF
         .idstring = "IARU Region",
         .type = CFG_PARAM_T_U32,
         .nvalues = 4,
         .values = CFG_IARR(0, 1, 2, 3),
         .strvalues = CFG_SARR("REGION 1", "REGION 2", "REGION 3", "SRD"), // Short Range Devices
         .dstring = "Select IARU Region",
         .group = CFG_GRP_SYS},
        {.id = CFG_PARAM_ORIENTATION,         // added by DH1AKF
         .idstring = "Screen flip", // 29.09.2020
         .type = CFG_PARAM_T_U32,
         .nvalues = 2,
         .values = CFG_IARR(0, 1),
         .strvalues = CFG_SARR("0 degrees", "180 degrees"),
         .dstring = "Choose screen orientation",
         .group = CFG_GRP_SYS},
        {.id = CFG_PARAM_LOGLOG,         // added by DH1AKF
         .idstring = "SWR Log / LogLog", // 05.10.2020
         .type = CFG_PARAM_T_U32,
         .nvalues = 2,
         .values = CFG_IARR(0, 1),
         .strvalues = CFG_SARR("Logarithmic", "Double Log"),
         .dstring = "SWR scale in FREQ SWEEP",
         .group = CFG_GRP_SYS},
        {.id = CFG_PARAM_CURSOR,  // added by DH1AKF
         .idstring = "Cursor",    // 05.10.2020
         .type = CFG_PARAM_T_U32, // extended 03.11.2020 (Strict Auto Cursor)
         .nvalues = 3,
         .values = CFG_IARR(0, 1, 2),
         .strvalues = CFG_SARR("No Auto Cursor", "Auto Cursor", "Strict Auto Cursor"),
         .dstring = "AutoCursor behavior",
         .group = CFG_GRP_SYS},
        {.id = CFG_PARAM_ShowLogoTime, // added by DH1AKF
         .idstring = "Show logo time", // 16.11.2020
         .type = CFG_PARAM_T_U32,
         .nvalues = 4,
         .values = CFG_IARR(0, 5, 10, 20),
         .strvalues = CFG_SARR("2 s", "5 s", "10 s", "20 s"),
         .dstring = "Choose the time for logo view",
         .group = CFG_GRP_SYS},
};

static const uint32_t cfg_ch_descr_table_num = sizeof(cfg_ch_descr_table) / sizeof(CFG_CHANGEABLE_PARAM_DESCR_t);

static uint8_t s_flushWarned = 0; // "cannot save settings" already shown

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wstrict-aliasing"
//CFG module initialization
void CFG_Init(void)
{
    //Set defaults for all parameters
    CFG_SetParam(CFG_PARAM_VERSION, FW_VERSION_NUM);
    CFG_SetParam(CFG_PARAM_PAN_F1, 14000000ul);
    CFG_SetParam(CFG_PARAM_PAN_SPAN, 0); // kHz; 0: about f/3 (panvswr2.c)
    CFG_SetParam(CFG_PARAM_MEAS_F, 14000000ul);
    CFG_SetParam(CFG_PARAM_SI5351_XTAL_FREQ, 27000000ul);
    CFG_SetParam(CFG_PARAM_SI5351_BUS_BASE_ADDR, 0xC0); // wk 22.01.2019  (Changed Default value)
    CFG_SetParam(CFG_PARAM_SI5351_CORR, 0);
    CFG_SetParam(CFG_PARAM_OSL_SELECTED, 0ul); // wk 21.01.2019
    CFG_SetParam(CFG_PARAM_R0, 50);
    CFG_SetParam(CFG_PARAM_OSL_RLOAD, 50);
    CFG_SetParam(CFG_PARAM_OSL_RSHORT, 5);
    CFG_SetParam(CFG_PARAM_OSL_ROPEN, 500);
    CFG_SetParam(CFG_PARAM_OSL_NSCANS, 5);
    CFG_SetParam(CFG_PARAM_MEAS_NSCANS, 5);
    CFG_SetParam(CFG_PARAM_PAN_NSCANS, 5);
    CFG_SetParam(CFG_PARAM_LIN_ATTENUATION, 0);
    CFG_SetParam(CFG_PARAM_F_LO_DIV_BY_TWO, 0);
    CFG_SetParam(CFG_PARAM_GEN_F, 14000000ul);
    CFG_SetParam(CFG_PARAM_PAN_CENTER_F, 0);
    float tmp = 5.1f;
    CFG_SetParam(CFG_PARAM_BRIDGE_RM, *((uint32_t *)&tmp));
    tmp = 200.f;
    CFG_SetParam(CFG_PARAM_BRIDGE_RADD, *((uint32_t *)&tmp));
    tmp = 51.f;
    CFG_SetParam(CFG_PARAM_BRIDGE_RLOAD, *((uint32_t *)&tmp));
    CFG_SetParam(CFG_PARAM_COM_PORT, COM1);
    CFG_SetParam(CFG_PARAM_COM_SPEED, 38400);
    CFG_SetParam(CFG_PARAM_LOWPWR_TIME, 0);
    CFG_SetParam(CFG_PARAM_3RD_HARMONIC_ENABLED, 0);
    CFG_SetParam(CFG_PARAM_S11_SHOW, 1);
    CFG_SetParam(CFG_PARAM_S1P_TYPE, 0);
    CFG_SetParam(CFG_PARAM_SHOW_HIDDEN, 1);
    CFG_SetParam(CFG_PARAM_SCREENSHOT_FORMAT, 0);

    CFG_SetParam(CFG_PARAM_BAND_FMIN, 100000ul);
    CFG_SetParam(CFG_PARAM_BAND_FMAX, 1250000000ul);
    CFG_SetParam(CFG_PARAM_SI5351_MAX_FREQ, 250000000ul);
    CFG_SetParam(CFG_PARAM_SI5351_CAPS, 3);
    CFG_SetParam(CFG_PARAM_TDR_VF, 82);
    CFG_SetParam(CFG_PARAM_Volt_max_Display, 4200);
    CFG_SetParam(CFG_PARAM_Volt_min_Display, 3100);

    CFG_SetParam(CFG_PARAM_Daylight, 0);    // Daylight (1)  Inhouse  (0)
    CFG_SetParam(CFG_PARAM_Fatlines, 0);    // Fat Lines (1) Thin Lines (0)
    CFG_SetParam(CFG_PARAM_BeepOn, 1);      // Beep on (1) Beep off (0)
    CFG_SetParam(CFG_PARAM_Date, 20261226); // Date yyyymmdd
    CFG_SetParam(CFG_PARAM_Time, 2137);

    //Added by wk 2019
    CFG_SetParam(CFG_PARAM_MULTI_F1, 3600);
    CFG_SetParam(CFG_PARAM_MULTI_BW1, 0); // kHz, 0: none

    //Added by KD8CEC
    CFG_SetParam(CFG_PARAM_LC_OSL_SELECTED, 0); //OSL file for LC meter
    CFG_SetParam(CFG_PARAM_LC_INDEX, 3);        //3~5Mhz

    CFG_SetParam(CFG_PARAM_S21_F1, 14000000ul);
    CFG_SetParam(CFG_PARAM_S21_SPAN, 400); // kHz

    //Antenna Select
    CFG_SetParam(CFG_PARAM_MULTI_ANT, 0); //Default Antenna Index is 0

    CFG_SetParam(CFG_PARAM_MULTI_2F1, 14000);
    CFG_SetParam(CFG_PARAM_MULTI_2BW1, 0); // kHz, 0: none

    CFG_SetParam(CFG_PARAM_MULTI_3F1, 14000);
    CFG_SetParam(CFG_PARAM_MULTI_3BW1, 100000);

    CFG_SetParam(CFG_PARAM_MULTI_4F1, 14000);
    CFG_SetParam(CFG_PARAM_MULTI_4BW1, 100000);

    CFG_SetParam(CFG_PARAM_MULTI_5F1, 14000);
    CFG_SetParam(CFG_PARAM_MULTI_5BW1, 100000);

    CFG_SetParam(CFG_PARAM_PAN_AUTOSPEED, 8);
    CFG_SetParam(CFG_PARAM_S21_AUTOSPEED, 8);

    CFG_SetParam(CFG_PARAM_SEREMUL, 0);     // VE7IT default serial emulation is AA600
    CFG_SetParam(CFG_PARAM_HARM7, 0);
    CFG_SetParam(CFG_PARAM_REGION, 0);      // default: Region 1
    CFG_SetParam(CFG_PARAM_ORIENTATION, 0); // DH1AKF Screen orientation 29.09.2020
    CFG_SetParam(CFG_PARAM_LOGLOG, 1);
    CFG_SetParam(CFG_PARAM_CURSOR, 1);
    CFG_SetParam(CFG_PARAM_ATTENUATOR, 40);
    CFG_SetParam(CFG_PARAM_ShowLogoTime, 10);
    CFG_SetParam(CFG_PARAM_IQ_NSAMPLES, NSAMPLES);
    CFG_SetParam(CFG_PARAM_IQ_WINDOW, 0);
    CFG_SetParam(CFG_PARAM_CUBIC, 1);
    CFG_SetParam(CFG_PARAM_HTTP_ENABLE, 0);
    CFG_SetParam(CFG_PARAM_PGA_GAIN, 12);

    //Load parameters from file to the SD card
    FRESULT res;
    FIL fo = {0};

    FILINFO finfo;
    res = f_stat(g_cfg_fpath, &finfo);
    if (FR_NOT_ENABLED == res || FR_NOT_READY == res || FR_DISK_ERR == res || FR_NO_FILESYSTEM == res)
    {
        WARNING("No SD card", "Insert an SD card and restart.\n"
                              "Working with default settings now,\n"
                              "nothing can be loaded or saved.");
        s_flushWarned = 1; // do not repeat it for every CFG_Flush()
        return;
    }
    if (FR_OK == res)
    {
        //Configuration file has been found on the SD card
        if (0 == finfo.fsize)
        {
            //Configuration file is empty - flush default configuration to it
            CFG_Flush();
        }
        //Open configuration file for reading
        res = f_open(&fo, g_cfg_fpath, FA_READ);
        if (finfo.fsize < sizeof(g_cfg_array))
        {
            //The configuration file on the SD card is smaller than configuration structure
            //Read partially (parameters missing in the file keep their defaults)
            UINT br;
            f_read(&fo, g_cfg_array, finfo.fsize, &br);
            f_close(&fo);
            //Replace configuration version to current
            CFG_SetParam(CFG_PARAM_VERSION, FW_VERSION_NUM);
            //And write extended file
            CFG_Flush();
        }
        else
        {
            //The configuration file on the SD card is equal or bigger in size than configuration structure
            //Read the whole structure
            UINT br;
            f_read(&fo, g_cfg_array, sizeof(g_cfg_array), &br);
            f_close(&fo);
            //Replace configuration version to current, but don't flush it
            CFG_SetParam(CFG_PARAM_VERSION, FW_VERSION_NUM);
        }
    }
    else
    {
        //Configuration file has not been found on the SD card
        res = f_mkdir(g_aa_dir);
        res = f_mkdir(g_cfg_dir);
        CFG_Flush();
        return;
    }
    //Verify critical parameters
    if (CFG_GetParam(CFG_PARAM_SI5351_MAX_FREQ) != 160000000ul && CFG_GetParam(CFG_PARAM_SI5351_MAX_FREQ) != 200000000ul && CFG_GetParam(CFG_PARAM_SI5351_MAX_FREQ) != 260000000ul && CFG_GetParam(CFG_PARAM_SI5351_MAX_FREQ) != 270000000ul && CFG_GetParam(CFG_PARAM_SI5351_MAX_FREQ) != 280000000ul && CFG_GetParam(CFG_PARAM_SI5351_MAX_FREQ) != 290000000ul)
        CFG_SetParam(CFG_PARAM_SI5351_MAX_FREQ, 160000000ul);


    // both limits size the OSL tables (OSL_ENTRIES): outside them the scans would overrun
    const uint32_t fmin = CFG_GetParam(CFG_PARAM_BAND_FMIN);
    if (fmin < BAND_FMIN || fmin > 500000ul || fmin % 100000ul)
        CFG_SetParam(CFG_PARAM_BAND_FMIN, BAND_FMIN);
    if (CFG_GetParam(CFG_PARAM_BAND_FMAX) > MAX_BAND_FREQ)
        CFG_SetParam(CFG_PARAM_BAND_FMAX, MAX_BAND_FREQ);
    if ((CFG_GetParam(CFG_PARAM_BAND_FMAX) <= BAND_FMIN) || (CFG_GetParam(CFG_PARAM_BAND_FMAX) % 1000000 != 0))
        CFG_SetParam(CFG_PARAM_BAND_FMAX, 150000000ul);
    if (CFG_GetParam(CFG_PARAM_TDR_VF) < 1 || CFG_GetParam(CFG_PARAM_TDR_VF) > 100)
        CFG_SetParam(CFG_PARAM_TDR_VF, 82);

    {
        uint32_t n = CFG_GetParam(CFG_PARAM_IQ_NSAMPLES);
        if (n != 96 && n != 192 && n != 384 && n != 768)
            CFG_SetParam(CFG_PARAM_IQ_NSAMPLES, NSAMPLES);
        if (CFG_GetParam(CFG_PARAM_IQ_WINDOW) > 1)
            CFG_SetParam(CFG_PARAM_IQ_WINDOW, 0);
        if (CFG_GetParam(CFG_PARAM_HTTP_ENABLE) > 1)
            CFG_SetParam(CFG_PARAM_HTTP_ENABLE, 0);
        if (CFG_GetParam(CFG_PARAM_CUBIC) > 1)
            CFG_SetParam(CFG_PARAM_CUBIC, 1);
        if (CFG_GetParam(CFG_PARAM_HARM7) > 1) // old files: BT speed (9600 ...) in this slot
            CFG_SetParam(CFG_PARAM_HARM7, 0);
    }
    if (CFG_GetParam(CFG_PARAM_PAN_AUTOSPEED) < 4 || CFG_GetParam(CFG_PARAM_PAN_AUTOSPEED) > 20)
        CFG_SetParam(CFG_PARAM_PAN_AUTOSPEED, 8);

    if (CFG_GetParam(CFG_PARAM_S21_AUTOSPEED) < 4 || CFG_GetParam(CFG_PARAM_S21_AUTOSPEED) > 20)
        CFG_SetParam(CFG_PARAM_S21_AUTOSPEED, 8);

    // PGA gain: signed dB, limit to the range supported by the codec (-16.5 .. +30 dB)
    {
        int32_t g = (int32_t)(int8_t)CFG_GetParam(CFG_PARAM_PGA_GAIN);
        if (g < -15 || g > 30)
            CFG_SetParam(CFG_PARAM_PGA_GAIN, 12);
    }
}
#pragma GCC diagnostic pop

uint32_t CFG_GetParam(CFG_PARAM_t param)
{
    assert_param(param >= 0 && param < CFG_NUM_PARAMS);
    return g_cfg_array[param];
}

void CFG_SetParam(CFG_PARAM_t param, uint32_t value)
{
    assert_param(param >= 0 && param < CFG_NUM_PARAMS);
    g_cfg_array[param] = value;
}

void CFG_Flush(void)
{
#ifdef _DEBUG_UART
    DBG_Str("Flush !!!");
#endif

    FRESULT res;
    FIL fo = {0};
    res = f_open(&fo, g_cfg_fpath, FA_OPEN_ALWAYS | FA_WRITE);
    if (FR_OK == res)
    {
        UINT bw;
        CFG_SetParam(CFG_PARAM_VERSION, FW_VERSION_NUM);
        res = f_write(&fo, g_cfg_array, sizeof(g_cfg_array), &bw);
        FRESULT rc = f_close(&fo);
        if (FR_OK == res && FR_OK == rc && bw == sizeof(g_cfg_array))
        {
            s_flushWarned = 0;
            return;
        }
        if (FR_OK == res)
            res = rc;
    }
    if (!s_flushWarned)
    {
        s_flushWarned = 1;
        WARNINGF("Settings not saved", "Cannot write the configuration file\n%s (error %d).\n"
                                       "Check the SD card.", g_cfg_fpath, (int)res);
    }
}

static uint32_t CFG_GetNextValue(uint32_t param_idx, uint32_t param_value)
{
    if (param_idx >= cfg_ch_descr_table_num)
        return param_value + 1;

    const CFG_CHANGEABLE_PARAM_DESCR_t *pd = &cfg_ch_descr_table[param_idx];
    if (0 == pd->nvalues)
    {
        //If no default values specified:
        return param_value + 1;
    }

    uint32_t i;
    for (i = 0; i < pd->nvalues; i++)
    {
        if (param_value == (uint32_t)pd->values[i])
        {
            //Value is among the defaults
            if (i == pd->nvalues - 1)
                return pd->values[0]; //Wrap around the last one
            return pd->values[i + 1];
        }
    }
    //Oops, if we get here then the value is not among default ones
    //Just return the last default value
    return pd->values[pd->nvalues - 1];
}

static uint32_t CFG_GetPrevValue(uint32_t param_idx, uint32_t param_value)
{
    if (param_idx >= cfg_ch_descr_table_num)
        return param_value - 1;

    const CFG_CHANGEABLE_PARAM_DESCR_t *pd = &cfg_ch_descr_table[param_idx];
    if (0 == pd->nvalues)
    {
        //If no default values specified:
        return param_value - 1;
    }

    uint32_t i;
    for (i = 0; i < pd->nvalues; i++)
    {
        if (param_value == (uint32_t)pd->values[i])
        {
            //Value is among the defaults
            if (i == 0)
                return pd->values[pd->nvalues - 1]; //Wrap around 0
            return pd->values[i - 1];
        }
    }
    //Oops, if we get here then the value is not among default ones
    //Just return the first default value
    return pd->values[0];
}

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wstrict-aliasing"
//Get string representation of parameter
const char *CFG_GetStringValue(uint32_t param_idx)
{
    if (param_idx >= cfg_ch_descr_table_num)
        return "";

    const CFG_CHANGEABLE_PARAM_DESCR_t *pd = &cfg_ch_descr_table[param_idx];

    uint32_t uval = CFG_GetParam(pd->id); //Current parameter value
    uint32_t i;

    if (0 != pd->strvalues)
    {
        for (i = 0; i < pd->nvalues; i++)
        {
            if (uval == (uint32_t)pd->values[i])
                return pd->strvalues[i]; //Found string for default value
        }
    }

    //Print value to the static buffer and return it
    static char tstr[32];

    switch (pd->type)
    {
    case CFG_PARAM_T_U8:
        sprintf(tstr, "%u (%02Xh)", (unsigned int)((uint8_t)uval), (unsigned int)((uint8_t)uval));
        break;
    case CFG_PARAM_T_U16:
        sprintf(tstr, "%u", (unsigned int)((uint16_t)uval));
        break;
    case CFG_PARAM_T_U32:
        sprintf(tstr, "%u", (unsigned int)((uint32_t)uval));
        break;
    case CFG_PARAM_T_S8:
        sprintf(tstr, "%d", (int)((int8_t)uval));
        break;
    case CFG_PARAM_T_S16:
        sprintf(tstr, "%d", (int)((int16_t)uval));
        break;
    case CFG_PARAM_T_S32:
        sprintf(tstr, "%d", (int)((int32_t)uval));
        break;
    case CFG_PARAM_T_F32:
        sprintf(tstr, "%f", *(float *)&uval);
        break;
    case CFG_PARAM_T_CH:
        memcpy(tstr, &uval, 4);
        tstr[4] = '\0';
        break;
    default:
        return "";
    }
    return tstr;
}
#pragma GCC diagnostic pop

const char *CFG_GetStringDescr(uint32_t param_idx)
{
    if (param_idx >= cfg_ch_descr_table_num)
        return "";
    return cfg_ch_descr_table[param_idx].dstring;
}

const char *CFG_GetStringName(uint32_t param_idx)
{
    if (param_idx >= cfg_ch_descr_table_num)
        return "";
    return cfg_ch_descr_table[param_idx].idstring;
}

//===============================================================================
// Configuration parameters setting windows (group list + parameters of a group)
//===============================================================================
#include "LCD.h"
#include "touch.h"
#include "font.h"

#define RQ_NONE 0
#define RQ_BACK 1  // back to the group list
#define RQ_SAVED 2 // leave the whole configuration window

static uint32_t selected_param = 0;
static uint32_t cur_group = 0;

// Parameter belongs to the current group and is not hidden
static int in_view(uint32_t i)
{
    const CFG_CHANGEABLE_PARAM_DESCR_t *p = &cfg_ch_descr_table[i];
    return p->group == cur_group && (p->isvalid == 0 || p->isvalid());
}

// Next visible parameter of the current group, dir = +1 / -1. Returns -1 if there is none.
static int find_param(int start, int dir)
{
    int n = (int)cfg_ch_descr_table_num;
    int i = start;
    for (int k = 0; k < n; k++)
    {
        i = (i + n + dir) % n;
        if (in_view((uint32_t)i))
            return i;
    }
    return -1;
}

// Number of visible parameters of the current group, and the position of param in it (1-based)
static int count_params(uint32_t param, int *pos)
{
    int n = 0;
    for (uint32_t i = 0; i < cfg_ch_descr_table_num; i++)
    {
        if (in_view(i))
        {
            n++;
            if (i == param && pos)
                *pos = n;
        }
    }
    return n;
}

static void _hit_save(void)
{
    CFG_Flush();
    GEN_Init(); //In case if synthesizer type has changed
    if (0 != resetRequired)
    {
        Sleep(200);
        NVIC_SystemReset();
    }
    rqExit = RQ_SAVED;
}

static void step_value(int dir)
{
    uint32_t cur = CFG_GetParam(cfg_ch_descr_table[selected_param].id);
    uint32_t v = (dir > 0) ? CFG_GetNextValue(selected_param, cur) : CFG_GetPrevValue(selected_param, cur);
    CFG_SetParam(cfg_ch_descr_table[selected_param].id, v);
    resetRequired |= cfg_ch_descr_table[selected_param].resetRequired;
}

//added by KD8CEC: +/-200 steps for the Si5351 correction
static void step_value_big(int dir)
{
    uint32_t cur = CFG_GetParam(cfg_ch_descr_table[selected_param].id);
    CFG_SetParam(cfg_ch_descr_table[selected_param].id, dir > 0 ? cur + 200 : cur - 200);
    resetRequired |= cfg_ch_descr_table[selected_param].resetRequired;
}

extern uint8_t NotSleepMode;

//------------------------------------------------------------------------------
// Editor of the parameters of one group
//------------------------------------------------------------------------------
enum
{
    IB_BACK,
    IB_SAVE,
    IB_PREV,
    IB_NEXT,
    IB_MINUS,
    IB_PLUS,
    IB_MINUS200,
    IB_PLUS200,
    IB_COUNT
};

#define VAL_X (UI_M + 72)
#define VAL_Y 130
#define VAL_W (UI_W - 2 * UI_M - 144)
#define VAL_H 66

static UI_Button_t ib[IB_COUNT];

// FONT_FRANBIG if the text fits into w pixels, else FONT_FRAN
static FONTS fit_font(const char *txt, int w)
{
    return FONT_GetStrPixelWidth(FONT_FRANBIG, txt) <= w ? FONT_FRANBIG : FONT_FRAN;
}

static void items_draw_value(void)
{
    const char *v = CFG_GetStringValue(selected_param);
    UI_Card(VAL_X, VAL_Y, VAL_W, VAL_H, 0);
    UI_TextC(fit_font(v, VAL_W - 16), VAL_X, VAL_Y, VAL_W, VAL_H, v, UI_ACC);
}

// Everything below the title bar, for the selected parameter
static void items_draw_param(void)
{
    char str[16];
    int pos = 1;
    int n = count_params(selected_param, &pos);
    const char *name = CFG_GetStringName(selected_param);
    const char *descr = CFG_GetStringDescr(selected_param);
    int big = (cfg_ch_descr_table[selected_param].id == CFG_PARAM_SI5351_CORR);
    uint16_t rep = (uint16_t)cfg_ch_descr_table[selected_param].repeatdelay;

    ib[IB_MINUS].repeat = rep;
    ib[IB_PLUS].repeat = rep;
    ib[IB_MINUS200].flags = big ? UI_F_CENTER : UI_F_OFF;
    ib[IB_PLUS200].flags = big ? UI_F_CENTER : UI_F_OFF;

    LCD_BeginFrame();
    LCD_FillRect(LCD_MakePoint(0, UI_BAR_H + 2), LCD_MakePoint(UI_W - 1, UI_H - 1), UI_BG);
    UI_DrawButtons(&ib[IB_PREV], IB_COUNT - IB_PREV);

    FONTS nf = fit_font(name, UI_W - 2 * UI_M - 144);
    UI_TextC(nf, 0, UI_TOP - 2, UI_W, 32, name, UI_TXT);
    sprintf(str, "%d / %d", pos, n);
    UI_TextC(FONT_FRAN, 0, UI_TOP + 30, UI_W, 16, str, UI_SUB);
    if (FONT_GetStrPixelWidth(FONT_FRAN, descr) <= UI_W - 2 * UI_M)
        UI_TextC(FONT_FRAN, 0, UI_TOP + 54, UI_W, 16, descr, UI_SUB);
    else
        UI_Text(FONT_FRAN, UI_M, UI_TOP + 54, descr, UI_SUB);
    items_draw_value();
    LCD_EndFrame();
}

// Returns 1 if the whole configuration window should be closed (settings saved).
static int CFG_ItemsWnd(uint32_t group)
{
    cur_group = group;
    int first = find_param((int)cfg_ch_descr_table_num - 1, +1); // first visible one
    if (first < 0)
        return 0;
    selected_param = (uint32_t)first;

    ib[IB_BACK] = UI_BarButton(0, "BACK", UI_NORMAL);
    ib[IB_SAVE] = UI_BarButton(1, "SAVE", UI_PRIMARY);
    ib[IB_PREV] = (UI_Button_t){.x = UI_M, .y = UI_TOP, .w = 52, .h = 44, .label = "<", .flags = UI_F_CENTER};
    ib[IB_NEXT] = (UI_Button_t){.x = UI_W - UI_M - 52, .y = UI_TOP, .w = 52, .h = 44, .label = ">", .flags = UI_F_CENTER};
    ib[IB_MINUS] = (UI_Button_t){.x = UI_M, .y = VAL_Y, .w = 64, .h = VAL_H, .label = "-", .flags = UI_F_CENTER};
    ib[IB_PLUS] = (UI_Button_t){.x = UI_W - UI_M - 64, .y = VAL_Y, .w = 64, .h = VAL_H, .label = "+", .flags = UI_F_CENTER};
    ib[IB_MINUS200] = (UI_Button_t){.x = UI_M, .y = VAL_Y + VAL_H + 8, .w = 110, .h = 40, .label = "-200", .flags = UI_F_CENTER};
    ib[IB_PLUS200] = (UI_Button_t){.x = UI_W - UI_M - 110, .y = VAL_Y + VAL_H + 8, .w = 110, .h = 40, .label = "+200", .flags = UI_F_CENTER};

    rqExit = RQ_NONE;
    TOUCH_WaitRelease();

    UI_Begin(grpNames[group]);
    UI_DrawButtons(ib, 2);
    UI_End();
    items_draw_param();

    for (;;)
    {
        Sleep(0);
        int i = UI_HitTest(ib, IB_COUNT);
        if (i < 0)
            continue;
        switch (i)
        {
        case IB_BACK:
            return 0;
        case IB_SAVE:
            _hit_save();
            return 1;
        case IB_PREV:
        case IB_NEXT:
        {
            int k = find_param((int)selected_param, i == IB_NEXT ? +1 : -1);
            if (k >= 0)
                selected_param = (uint32_t)k;
            items_draw_param();
            break;
        }
        case IB_MINUS:
        case IB_PLUS:
            step_value(i == IB_PLUS ? +1 : -1);
            items_draw_value();
            LCD_Present();
            break;
        default:
            step_value_big(i == IB_PLUS200 ? +1 : -1);
            items_draw_value();
            LCD_Present();
            break;
        }
    }
}

//------------------------------------------------------------------------------
// Group list window
//------------------------------------------------------------------------------
// At least one parameter of the group is visible
static int group_count(uint32_t g)
{
    uint32_t keep = cur_group;
    cur_group = g;
    int r = count_params(0xFFFFFFFFul, 0);
    cur_group = keep;
    return r;
}

// Returns group index, -2 = cancel, -3 = saved (leave configuration)
static int CFG_GroupWnd(void)
{
    static char sub[CFG_GRP_COUNT][16];
    UI_Button_t b[2 + CFG_GRP_COUNT];
    int grp[2 + CFG_GRP_COUNT];
    int n = 2;

    b[0] = UI_BarButton(0, "BACK", UI_NORMAL);
    b[1] = UI_BarButton(1, "SAVE", UI_PRIMARY);
    for (uint32_t g = 0; g < CFG_GRP_COUNT; g++)
    {
        int cnt = group_count(g);
        if (cnt == 0)
            continue; // e.g. hidden-only groups while SHOW_HIDDEN = 0
        int pos = n - 2;
        sprintf(sub[g], cnt == 1 ? "%d parameter" : "%d parameters", cnt);
        b[n] = (UI_Button_t){.x = UI_TILE_X(pos % 3), .y = UI_TILE_Y(pos / 3), .w = UI_TILE_W, .h = UI_TILE_H,
                             .label = grpNames[g], .sub = sub[g]};
        grp[n] = (int)g;
        n++;
    }

    rqExit = RQ_NONE;
    TOUCH_WaitRelease();

    UI_Begin("Parameters");
    UI_DrawButtons(b, n);
    UI_TextC(FONT_FRAN, 0, UI_TILE_Y(2) + 20, UI_W, 16, "BACK discards unsaved changes", UI_SUB);
    UI_End();

    for (;;)
    {
        Sleep(0);
        int i = UI_HitTest(b, n);
        if (i < 0)
            continue;
        if (i == 0)
            return -2;
        if (i == 1)
        {
            _hit_save();
            return -3;
        }
        return grp[i];
    }
}

// Changeable parameters editor: group list -> parameters of the selected group
// See these parameters described in cfg_ch_descr_table
void CFG_ParamWnd(void)
{
    resetRequired = 0;
    NotSleepMode = 1;
    for (;;)
    {
        int g = CFG_GroupWnd();
        if (g == -3) // saved
            break;
        if (g == -2) // cancel: drop changes made in RAM, reload from SD
        {
            CFG_Init();
            break;
        }
        if (g >= 0 && CFG_ItemsWnd((uint32_t)g))
            break; // saved from inside a group
    }
    NotSleepMode = 0;
}
