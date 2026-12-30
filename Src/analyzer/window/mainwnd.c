/*
 *   (c) Yury Kuchura
 *   kuchura@gmail.com
 *
 *   Modified by KD8CEC
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

#include <stdio.h>
#include <string.h>
#include <ctype.h>

#include "font.h"
#include "touch.h"
#include "mainwnd.h"

#include "ui.h"
#include "config.h"
#include "generator.h"
#include "measurement.h"
#include "oslcal.h"
#include "panvswr2.h"
#include "panfreq.h"
#include "multiswr.h"
#include "siglevel.h"
#include "main.h"
#include "usbd_storage.h"
#include "ff_gen_drv.h"
#include "sd_diskio.h"
#include "crash.h"
#include "dsp.h"
#include "gen.h"
#include "aauart.h"
#include "build_timestamp.h"
#include "tdr.h"
#include "screenshot.h"
#include "spectr.h"
#include "sstv.h"
#include "morse.h"
#include "tetris.h"
#include "cube.h"
#include "audiofft.h"
#include "page2.h"
#include "sdr.h"
#include "page3.h"
#include "stm32_ub_adc3_single.h"
#include "DS3231.h"
#include "net.h"

//KD8CEC
#include "guicontrol.h"
#include "aaprotocol.h"

//#include "trackspectr.h"
extern void Track_Proc(void);
extern void WeakSignal_Proc(void);
void DisplayVoltage();

uint32_t date, time;
uint32_t RTCpresent;

void Voltage(void);
void InitVoltage(void);

// MainWnd
static const char *const s_version = "ANDROOT v" FW_VERSION; // bottom left of the menu, with the build date; the clock: DateTime()
static uint8_t s_clockSet; // date / time set in Date/Time since the reset (no RTC): shown in orange until the next reset

// MenuTools,  MenuSettings
static void MenuSettings(void);
static void Rotate(void);

// MenuCalibration
static void MenuCalibration(void);



volatile int NoDate;

// Voltage
static int Volt_max_Display, Volt_min_Display, Volt_max_Factor;
// Battery display hidden: kept in the top bit of CFG_PARAM_Volt_max_Display,
// so the calibrated full voltage stays. A stored 0 (old "display off") is
// read as hidden with the default 4.000 V.
#define BAT_HIDDEN_BIT 0x80000000u
static int bat_hidden;
static int bat_in_menu; // in the Battery menu the reading is always shown

int BattVoltage, Batt;
float VoltFloat, percent;
int cntr, CountMax;

static void Colours(void);

#define M_BGCOLOR LCD_RGB(0, 0, 64)    //Menu item background color
#define M_FGCOLOR LCD_RGB(255, 255, 0) //Menu item foreground color

#define COL1 10  //Column 1 x coordinate
#define COL2 230 //Column 2 x coordinate

static USBD_HandleTypeDef USBD_Device;
extern char SDPath[4];
extern FATFS SDFatFs;
extern uint8_t second;
static void USBD_Proc()
{
    TOUCH_WaitRelease();

    UI_Button_t exitButton = {.x = 120, .y = 190, .w = 240, .h = 56, .label = "EXIT", .sub = "restarts the analyzer", .flags = UI_F_CENTER};
    UI_Begin("USB storage");
    UI_Card(UI_M, UI_TOP + 8, UI_W - 2 * UI_M, 110, 0);
    UI_TextC(FONT_FRANBIG, UI_M, UI_TOP + 24, UI_W - 2 * UI_M, 32, "SD card is available to the PC", UI_TXT);
    UI_TextC(FONT_FRAN, UI_M, UI_TOP + 66, UI_W - 2 * UI_M, 16, "Connect the USB HS port to the computer.", UI_SUB);
    UI_TextC(FONT_FRAN, UI_M, UI_TOP + 86, UI_W - 2 * UI_M, 16, "Eject the disk on the computer before leaving this screen.", UI_SUB);
    UI_DrawButton(&exitButton, 0);
    UI_End();

    FATFS_UnLinkDriver(SDPath);
    BSP_SD_DeInit();
    Sleep(100);

    USBD_Init(&USBD_Device, &MSC_Desc, 0);
    USBD_RegisterClass(&USBD_Device, USBD_MSC_CLASS);
    USBD_MSC_RegisterStorage(&USBD_Device, &USBD_DISK_fops);
    USBD_Start(&USBD_Device);

    //USBD works in interrupts only, no need to leave CPU running in main.
    for (;;)
    {
        Sleep(50); //To enter low power if necessary
        if (UI_HitTest(&exitButton, 1) == 0)
        {
            USBD_Stop(&USBD_Device);
            USBD_DeInit(&USBD_Device);
            BSP_LCD_DisplayOff();
            BSP_SD_DeInit();
            Sleep(100);
            NVIC_SystemReset(); //Never returns
        }
    }
}

static uint16_t Line;
static uint16_t Pmax;
static uint8_t EndFlag;

static uint16_t rqExit, rqExitR, newLoad;
uint16_t FileNo;
volatile int Page;

#define TBX0 190
#define Fieldw1 70
#define TBX1 300
#define Fieldw2 60
#define FieldH 36
#define TBY 90

void(Delete(void))
{
    if (Pmax == 0)
        return; // no files

    SCREENSHOT_DeleteFile(Line % 12);

    newLoad = 1;
}

void(ShowP(void))
{
    if (Pmax == 0)
        return;

    SCREENSHOT_ShowPicture(Line % 12);
    newLoad = 1;
}

void(Next(void))
{
    uint16_t idx = Line % 12;
    LCD_Rectangle(LCD_MakePoint(0, idx * 16 + 31), LCD_MakePoint(280, idx * 16 + 16 + 32), BackGrColor);

    if (idx >= 11)
    {
        FileNo += 12;
        Page += 1;
        Line = 0;
        newLoad = 1;
        return;
    }
    if (idx >= Pmax - 1)
    {
        EndFlag = 0;
        Page = 1;
        Line = 0;
        FileNo = 0;
        newLoad = 1;
        return;
    }
    Line++;
    idx = Line % 12;
    LCD_Rectangle(LCD_MakePoint(0, idx * 16 + 31), LCD_MakePoint(280, idx * 16 + 16 + 32), CurvColor);
}

void(NextPage(void))
{
    uint16_t idx = Line % 12;
    LCD_Rectangle(LCD_MakePoint(0, idx * 16 + 31), LCD_MakePoint(280, idx * 16 + 16 + 32), BackGrColor);
    newLoad = 1;
    if (EndFlag == 1)
    {
        EndFlag = 0;
        Page = 1;
        FileNo = 0;
    }
    else
    {
        FileNo += 12;
        Page += 1;
    }
    Line = 0;
}

void(Prev(void))
{
    uint16_t idx = Line % 12;

    LCD_Rectangle(LCD_MakePoint(0, idx * 16 + 31), LCD_MakePoint(280, idx * 16 + 16 + 32), BackGrColor); // delete the "cursor"
    if ((idx == 0) && (Page == 1))
    {
        do
        {
            Pmax = SCREENSHOT_SelectFileNames(12 * (Page - 1));
            Page++;
            FileNo += 12;
        } while (11 < Pmax); // up from first element --> go to end
        Page--;
        EndFlag = 1;
        newLoad = 1;
    }
    else if (idx > 0)
    {
        Line--;
        idx = Line % 12;
        LCD_Rectangle(LCD_MakePoint(0, idx * 16 + 31), LCD_MakePoint(280, idx * 16 + 16 + 32), CurvColor);
    }
    else
    {
        Page--;
        FileNo -= 12;
        newLoad = 1;
    }
}

void Exit(void)
{
    rqExitR = 1;
    InitVoltage();
}

#define RELOAD_NBTN 6
static const UI_Button_t tb_reload[RELOAD_NBTN] = {
    UI_EDGE_BTN(376, 34, 100, 44, "UP"),
    UI_EDGE_BTN(376, 82, 100, 44, "DOWN"),
    {.x = 376, .y = 178, .w = 101, .h = 45, .label = "DELETE", .style = UI_DANGER, .flags = UI_F_CENTER},
    {.x = 376, .y = 130, .w = 101, .h = 45, .label = "SHOW", .style = UI_PRIMARY, .flags = UI_F_CENTER},
    UI_EDGE_BTN(2, 234, 80, FieldH, "EXIT"),
    UI_EDGE_BTN(86, 234, 150, FieldH, "NEXT"),
};
static void (*const reload_act[RELOAD_NBTN])(void) = {Prev, Next, Delete, ShowP, Exit, NextPage};

// Title bar of the Snapshots list (the list starts at y = 31) and the page number next to NEXT
static void Reload_Title(void)
{
    LCD_FillRect(LCD_MakePoint(0, 0), LCD_MakePoint(479, 27), UI_BAR);
    LCD_FillRect(LCD_MakePoint(0, 28), LCD_MakePoint(479, 29), UI_ACC);
    UI_Text(FONT_FRANBIG, 8, 0, "Snapshots", UI_TXT);
}

static void Reload_Page(int page)
{
    char str[16];
    snprintf(str, sizeof str, "Page %d", page);
    LCD_FillRect(LCD_MakePoint(242, 234), LCD_MakePoint(372, 234 + FieldH), BackGrColor);
    UI_TextC(FONT_FRANBIG, 242, 234, 130, FieldH + 1, str, UI_SUB); // info, not a button: no frame
}

void Reload_Proc(void)
{ // WK ***************************************************************************************
    LCDPoint pt;
    uint32_t idx;

    SetColours();
    rqExitR = 0;
    FileNo = 0;
    Page = 1;
    Line = 0;
    LCD_FillAll(BackGrColor);
    UI_DrawButtons(tb_reload, RELOAD_NBTN);
    Reload_Title();
    newLoad = 0;
    EndFlag = 0;

    if (SCREENSHOT_SelectFileNames(0) < 11)
        EndFlag = 1;
    LCD_Rectangle(LCD_MakePoint(0, 31), LCD_MakePoint(280, 16 + 32), CurvColor);
    Reload_Page(Page);
    do
    {
        Pmax = SCREENSHOT_SelectFileNames(12 * (Page - 1));
        Page++;
        FileNo += 12;
    } while (11 < Pmax); // --> go to end
    Page--;
    EndFlag = 1;
    newLoad = 1;
    Line = Pmax ? Pmax - 1 : 0;
    idx = Line % 12;
    LCD_Rectangle(LCD_MakePoint(0, idx * 16 + 31), LCD_MakePoint(280, idx * 16 + 16 + 32), CurvColor);

    for (;;)
    {
        if (UI_HitTap(tb_reload, reload_act, RELOAD_NBTN) >= 0)
        {
            Sleep(50);
        }
        if (rqExitR)
        {
            LCD_FillAll(BackGrColor);
            break;
        }
        Sleep(10);
        if (newLoad == 1)
        {
            newLoad = 0;

            LCD_FillAll(BackGrColor);

            UI_DrawButtons(tb_reload, RELOAD_NBTN);
            Reload_Title();
            Pmax = SCREENSHOT_SelectFileNames(12 * (Page - 1));
            if (11 > Pmax)
                EndFlag = 1;
            if (Line >= Pmax)
                Line = Pmax ? Pmax - 1 : 0; // the last file was deleted
            LCD_Rectangle(LCD_MakePoint(0, (Line % 12) * 16 + 31), LCD_MakePoint(280, (Line % 12) * 16 + 16 + 32), CurvColor);
            Reload_Page(Page);
        }

        //Check Touch FileName
        if (TOUCH_Poll(&pt))
        {
            if (pt.x < 300 && pt.y > 32 && pt.y < ((Pmax)*16 + 32))
            {
                TRACK_Beep(1);
                //Select
                TOUCH_WaitRelease();

                idx = Line % 12;
                LCD_Rectangle(LCD_MakePoint(0, idx * 16 + 31), LCD_MakePoint(280, idx * 16 + 16 + 32), BackGrColor);
                int newIdx = (pt.y - 32) / 16;
                idx = newIdx;
                //Line = Page * 12 + idx;
                Line = idx;
                LCD_Rectangle(LCD_MakePoint(0, idx * 16 + 31), LCD_MakePoint(280, idx * 16 + 16 + 32), CurvColor);
            }
        }
    }
}

static uint8_t second1;

uint8_t TestDate(void)
{
    int dd, mm, yyyy;
    char txt[10], txt1[5];

    if ((date <= 19800101) || (date > 20803112))
        return 7;
    sprintf(txt, "%08u", (unsigned int)date); // date
    dd = atoi(&txt[6]);
    if ((dd == 0) || (dd > 31))
        return 1;              // day false
    strncpy(txt1, &txt[4], 2); // test month 0..12
    txt1[2] = 0;
    mm = atoi(txt1);
    if ((mm == 0) || (mm > 12))
        return 2;              // month false
    strncpy(txt1, &txt[4], 4); // test month 0..12
    txt1[4] = 0;
    yyyy = atoi(txt1);
    if (mm == 2)
    {
        if ((yyyy % 4 == 0) && (yyyy % 100 != 0))
        { // leap-year ?
            if (dd > 29)
                return 3;
        }
        else if (dd > 28)
            return 4;
    }
    switch (mm)
    {
    case 4:
    case 6:
    case 9:
    case 11:
        if (dd > 30)
            return 5;
    default:
        if (dd > 31)
            return 6;
    }
    return 0;
}

void SetInternTime(uint32_t timx)
{
    secondsCounter = second1 + (timx % 100) * 60 + (timx / 100) * 3600;
}
void NextDay(void)
{
    if (NoDate == 1)
        return;
    date += 1;
    if (TestDate() == 0)
        return;
    date = date - (date % 100) + 101; // month +1; day =1
    if (TestDate() == 0)
        return;
    date = date - (date % 10000) + 10101; // year +1; moth = day = 1
}

uint32_t GetInternTime(uint8_t *secondsx)
{
    uint32_t minutes;
    if (secondsCounter > 86400)
    { // 24 * 3600
        NextDay();
        CFG_SetParam(CFG_PARAM_Date, date);
        CFG_Flush();
        secondsCounter -= 86400;
    }
    minutes = secondsCounter / 60;
    *secondsx = (uint8_t)(secondsCounter % 60);
    return (minutes % 60 + (minutes / 60) * 100);
}

//KD8CEC : RESIZE FONT AND CHANGE POSITION
static void DateTime(void)
{
    uint32_t mon;
    short AMPM1;
    char text1[20];

    if (!RTCpresent && !s_clockSet)
        return; // no clock: only the build date (next to the version)
    if (RTCpresent)
    {
        getTime(&time, &second1, &AMPM1, 0);
        getDate(&date);
    }
    else
        time = GetInternTime(&second1); // set on the device, counts until the reset
    mon = date % 10000;
    sprintf(text1, "%04d %02d %02d  ", (int)date / 10000, (int)mon / 100, (int)mon % 100);
    FONT_Write(FONT_FRAN, CurvColor, LCD_RGB(64, 64, 64), 220, 257, text1);

    sprintf(text1, "%02d:%02d:%02d  ", (int)time / 100, (int)time % 100, (int)second1);
    FONT_Write(FONT_FRAN, CurvColor, LCD_RGB(64, 64, 64), 305, 257, text1);
}

void Measure_LCR_Proc(void);

#ifdef _DEBUG_UART
extern void PrintOSLSize(void);
#endif

// ================================================================================================
// Main window procedure (never returns)

// The version at the bottom of the menu (where the web address goes)
static void DrawVersion(void)
{
    const LCDColor bg = LCD_RGB(64, 64, 64);
    char ts[48];
    snprintf(ts, sizeof ts, "%s   %s", s_version, DatumDDMMYYYY ? BUILD_TIMESTAMP_D : BUILD_TIMESTAMP_US);
    char *ut = strstr(ts, " UT");
    if (ut)
        *ut = 0;
    LCD_FillRect(LCD_MakePoint(10, 257), LCD_MakePoint(10 + FONT_GetStrPixelWidth(FONT_FRAN, ts), 257 + FONT_GetHeight(FONT_FRAN)), bg);
    FONT_Write(FONT_FRAN, LCD_GRAY, bg, 10, 257, ts);
}

// Ethernet status in place of the version text (bottom left) while the web
// screen view is enabled. force: the screen was redrawn, draw it again.
static void DrawNetStatus(int force)
{
    static uint32_t seq = 0xFFFFFFFFu;
    static uint8_t shown;
    const char *t = NET_StatusText();
    if (!force && seq == NET_StatusSeq())
        return;
    seq = NET_StatusSeq();
    if (!*t)
    {
        if (shown && !force) // just disabled: bring the version text back
        {
            LCD_BeginFrame();
            LCD_FillRect(LCD_MakePoint(8, 255), LCD_MakePoint(216, 270), LCD_RGB(64, 64, 64));
            DrawVersion();
            LCD_EndFrame();
        }
        shown = 0;
        return;
    }
    LCD_BeginFrame();
    LCD_FillRect(LCD_MakePoint(8, 255), LCD_MakePoint(216, 270), LCD_RGB(64, 64, 64));
    FONT_Write(FONT_FRAN, strncmp(t, "http", 4) == 0 ? UI_GOOD : LCD_GRAY, LCD_RGB(64, 64, 64), 10, 257, t);
    LCD_EndFrame();
    shown = 1;
}

//------------------------------------------------------------------------------
// Pages of the main menu: a finger moved left / right slides to the next / previous one
//------------------------------------------------------------------------------
#define MENU_PAGES 3
#define TILES_Y1 6     // the rows y1 .. y2 - 1 slide; the page dots above and the
#define TILES_Y2 256   // status bar below stay in place
#define SWIPE_MIN 15   // px, a shorter move is a tap
#define SLIDE_MS 250   // the rest of the way after the release

// The tiles row by row: to move one, move its line
static const struct
{
    const unsigned char *img;
    void (*proc)(void);
} s_tiles[MENU_PAGES][4 * 5] = {
    { // left: workshop
        // parts
        {tile_l_c_meter, Measure_LCR_Proc},
        {tile_coil_choke, P2_Coil},
        {tile_core, P2_Core},
        {tile_ferrite, P3_Ferrite},
        {tile_quartz_data, Quartz_proc},
        // two-ports, S2 to S1
        {tile_xtal_sort, P2_XtalSort},
        {tile_filter, P2_Filter},
        {tile_s21_gain, Track_Proc},
        {tile_amp_gain, P2_AmpGain},
        {tile_attenuator, P3_Attenuator},
        // signals: generators and measuring
        {tile_rf_gen, GENERATOR_Window_Proc},
        {tile_sweep_gen, P2_SweepGen},
        {tile_rf_level, P2_RfLevel},
        {tile_freq_meter, P2_FreqMeter},
        {tile_harmonics, P2_Harmonics},
        // sound, tools
        {tile_audio_gen, P3_AudioGen},
        {tile_scope, P3_Scope},
        {tile_band_info, P3_BandInfo},
        {tile_calculator, P3_Calc},
        {tile_self_test, P3_SelfTest},
    },
    { // middle: antennas and cables
        // antenna: SWR
        {tile_freq_sweep, PANVSWR2_Proc},
        {tile_single_freq, Single_Frequency_Proc},
        {tile_multi_swr, MultiSWR_Proc},
        {tile_tune_swr, Tune_SWR_Proc},
        {tile_ant_report, P2_AntReport},
        // antenna: tuning
        {tile_dipole_trim, P2_DipoleTrim},
        {tile_feedpoint_z, P2_Feedpoint},
        {tile_unun_balun, P2_Unun},
        {tile_stub_match, P2_StubMatch},
        {tile_time_log, P2_TimeLog},
        // cables
        {tile_tdr_mode, TDR_Proc},
        {tile_cable_loss, P2_CableLoss},
        {tile_cable_vf, P2_CableVf},
        {tile_cable_z0, P2_CableZ0},
        {tile_stub_cut, P2_StubCut},
        // antenna in use
        {tile_trap, P3_Trap},
        {tile_ant_pattern, P3_Pattern},
        {tile_a_b_test, P3_AbTest},
        {tile_band_noise, P3_BandNoise},
        {tile_ncdxf, P3_Ncdxf},
    },
    { // right: receiving, sending, device
        // receiver, decoders
        {tile_sdr_rx, SDR_Proc},
        {tile_find_signal, SPECTR_FindFreq},
        {tile_dsp, AUDIOFFT_Proc},
        {tile_dtmf, P3_Dtmf},
        {tile_aprs_rx, P3_Aprs},
        // decoders, learning
        {tile_sstv, SSTV_Proc},
        {tile_morse, MORSE_Proc},
        {tile_rtty_rx, P3_RttyRx},
        {tile_psk31_rx, P3_Psk31},
        {tile_cw_trainer, P3_CwTrainer},
        // sending, below its receiver
        {tile_sstv_tx, SSTV_Tx},
        {tile_cw_beacon, P3_CwBeacon},
        {tile_rtty_tx, P3_RttyTx},
        {tile_wspr, WeakSignal_Proc},
        {tile_snapshot, Reload_Proc},
        // device
        {tile_usb_hs, USBD_Proc},
        {tile_tetris, TETRIS_Proc},
        {tile_3d_cube, CUBE_Proc},
        {tile_flip_screen, Rotate},
        {tile_config, MenuSettings},
    },
};
static int s_page = 1; // the main page is in the middle

static void DrawMain(void)
{
    LCD_BeginFrame();
    LCD_FillAll(LCD_RGB(64, 64, 64)); // as around the tiles
    for (int i = 0; i < 4 * 5; i++)
    {
        const unsigned char *t = s_tiles[s_page][i].img;
        LCD_DrawPacked(LCD_MakePoint(TILE_X(i % 5), TILE_Y(i / 5)), TILE_W, TILE_H, t + 1, tile_pal[t[0]]);
    }
    for (int i = 0; i < MENU_PAGES; i++)
        LCD_FillCircle(LCD_MakePoint(UI_W / 2 + 12 * i - 6 * (MENU_PAGES - 1), 3), 2, i == s_page ? CurvColor : LCD_GRAY);
    DrawVersion();
    DrawNetStatus(1);
    DateTime();
    DisplayVoltage();
    LCD_EndFrame();
}

static void MenuTap(LCDPoint p)
{
    const int col = ((int)p.x - TILE_X(0) + TILE_GAP / 2) / (TILE_W + TILE_GAP), row = ((int)p.y - TILE_Y(0) + TILE_GAP / 2) / (TILE_H + TILE_GAP);
    if ((int)p.x < TILE_X(0) - TILE_GAP / 2 || col > 4 || row > 3)
        return;
    TRACK_Beep(1);
    s_tiles[s_page][row * 5 + col].proc();
    TOUCH_WaitRelease();
    Sleep(50);
    DrawMain();
    PROTOCOL_Reset();
}

// One frame of the slide. from, to: whole screens as stored by LCD_Push; off: shift of
// 'from' in px; side: 1 = 'to' lies on the right of it, -1 = on the left
static void SlideFrame(const uint32_t *from, const uint32_t *to, int off, int side)
{
    const uint32_t *near = abs(off) > UI_W / 2 ? to : from;
    int y1 = TILES_Y1, y2 = TILES_Y2;
    if (LCD_Get_Orientation())
    { // the buffers are in physical coordinates: turned by 180 degrees
        off = -off;
        side = -side;
        y1 = UI_H - TILES_Y2;
        y2 = UI_H - TILES_Y1;
    }
    const int n = abs(off), top = y1 * UI_W; // n columns of 'to' are visible
    LCD_BeginFrame();
    uint32_t *fb = LCD_BeginRaw();
    LCD_DMA2D_CopyStart(near, fb, UI_W, y1, UI_W, UI_W);
    LCD_DMA2D_CopyStart(near + y2 * UI_W, fb + y2 * UI_W, UI_W, UI_H - y2, UI_W, UI_W);
    if (n < UI_W)
        LCD_DMA2D_CopyStart(from + top + (side > 0 ? n : 0), fb + top + (side > 0 ? 0 : n), UI_W - n, y2 - y1, UI_W, UI_W);
    if (n > 0)
        LCD_DMA2D_CopyStart(to + top + (side > 0 ? 0 : UI_W - n), fb + top + (side > 0 ? UI_W - n : 0), n, y2 - y1, UI_W, UI_W);
    LCD_DMA2D_Wait();
    LCD_EndRawNoCopy(0, 0, UI_W - 1, UI_H - 1); // every frame is drawn whole
    LCD_EndFrame();
}

// The screen was touched at p0: waits for the release. Returns 0 for a tap, 1 when the
// finger moved sideways (the page followed it, then slid on or back)
static int MenuSwipe(LCDPoint p0)
{
    const uint32_t t0 = HAL_GetTick();
    LCDPoint p = p0;
    do
    {
        if (!TOUCH_Poll(&p))
            return 0;
    } while (abs((int)p.x - (int)p0.x) < SWIPE_MIN);

    const int side = p.x < p0.x ? 1 : -1, old = s_page;
    if (old + side < 0 || old + side >= MENU_PAGES)
    { // no page there
        TOUCH_WaitRelease();
        return 1;
    }

    LCD_BeginFrame(); // nothing is shown until the first frame of the slide
    const uint32_t *from = (const uint32_t *)LCD_Push();
    s_page = old + side;
    DrawMain();
    const uint32_t *to = (const uint32_t *)LCD_Push();
    if (!to)
    { // the screen stack is full: change the page without the slide
        if (from)
            LCD_Pop();
        DrawMain();
        LCD_EndFrame();
        TOUCH_WaitRelease();
        return 1;
    }
    int way = 0, last = -1; // px towards the new page
    do
    {
        way = side * ((int)p0.x - (int)p.x) - SWIPE_MIN; // starts from 0, without a jump
        way = way < 0 ? 0 : (way > UI_W ? UI_W : way);
        if (way != last)
            SlideFrame(from, to, -side * way, side);
        if (last < 0)
            LCD_EndFrame();
        last = way;
    } while (TOUCH_Poll(&p));

    // far enough, or a quick flick: on to the new page, otherwise back
    const int go = way > UI_W / 3 || (way > 20 && HAL_GetTick() - t0 < 400);
    const uint32_t t1 = HAL_GetTick();
    float t;
    do
    {
        t = (float)(HAL_GetTick() - t1) / SLIDE_MS;
        const float u = t < 1.f ? 1.f - t : 0.f; // slows down towards the end
        SlideFrame(from, to, -side * (int)((go ? UI_W : 0) + (way - (go ? UI_W : 0)) * u * u * u), side);
    } while (t < 1.f);

    LCD_BeginFrame();
    LCD_Pop();
    LCD_Pop(); // the old page, whole
    if (go)
        DrawMain();
    else
        s_page = old;
    LCD_EndFrame();
    return 1;
}

void MainWnd(void)
{
    //uint8_t i;
    int counter11;
//By KD8CEC
#ifdef _DEBUG_UART
    DBGUART_Init();
    DBG_Str("Debug Start for Antenna Analyzer!!! \r\n");
#endif

    SetColours();
    BSP_LCD_SelectLayer(0);
    SetColours();

    //modified by KD8CEC
    //LCD_FillAll(LCD_BLACK);
    SetColours();
    //KD8CEC
    BSP_LCD_SelectLayer(1);
    LCD_ShowActiveLayerOnly();

    DrawMain();

    TOUCH_WaitRelease();

    PROTOCOL_Reset();
    InitVoltage();

    counter11 = 98;

    for (;;)
    {

        Voltage();
        if (++counter11 > 100)
        {
            DateTime();
            counter11 = 0;
        }
        Sleep(10); //for autosleep to work
        DrawNetStatus(0);

        //KD8CEC
        LCDPoint pt;
        if (TOUCH_Poll(&pt))
        {
            if (!MenuSwipe(pt))
                MenuTap(pt);
        }

        PROTOCOL_Handler(); // UART communication USB AA600 emulation or LinSmith
    }
}
#define XXa 2

void SetColours(void)
{
    if (ColourSelection == 1)
    { // Daylight
        BackGrColor = LCD_WHITE;
        CurvColor = LCD_COLOR_ORANGE; // dark blue
        TextColor = LCD_BLACK;
        Color1 = LCD_COLOR_DARKGREEN; //LCD_COLOR_DARKBLUE;
        Color2 = LCD_COLOR_GRAY;
        Color3 = LCD_MakeRGB(128, 255, 128); // -ham bands area at daylight
        Color4 = LCD_MakeRGB(128, 255, 128); //Light green
    }
    else
    { // Inhouse
        BackGrColor = LCD_BLACK;
        CurvColor = LCD_COLOR_ORANGE;
        TextColor = LCD_WHITE;
        Color1 = LCD_COLOR_LIGHTBLUE;
        Color2 = LCD_COLOR_GRAY;
        Color3 = LCD_COLOR_DARKGREEN; // very dark blue -ham bands area
        Color4 = LCD_MakeRGB(0, 64, 0); // very dark green
    }
    CFG_SetParam(CFG_PARAM_Daylight, ColourSelection);
    CFG_Flush();
}

//==============================================================================
//            Settings branch, drawn with the common menu look (ui.h)
//==============================================================================
static int VoltageSample(void);

// Battery at the right of the title bar
static void BarBattery(void)
{
    if (Volt_max_Display != 0 && (!bat_hidden || bat_in_menu))
        UI_Battery(VoltFloat, percent);
}

// Keeps the battery reading going inside a menu; 1 when there is a new value
static int VoltageBar(void)
{
    if (VoltageSample() > 0)
    {
        BarBattery();
        return 1;
    }
    return 0;
}

static void WaitRelease(void)
{
    TOUCH_WaitRelease();
}

//------------------------------------------------------------------------------
// Colours & Beep
//------------------------------------------------------------------------------
#define SEG_ROW_Y(r) (UI_TOP + 8 + (r) * 60)

static void ColoursRow(int r)
{
    switch (r)
    {
    case 0:
        UI_Segmented(SEG_ROW_Y(0), "Theme", "LIGHT", "DARK", ColourSelection == 1 ? 0 : 1);
        break;
    case 1:
        UI_Segmented(SEG_ROW_Y(1), "Lines", "THIN", "FAT", FatLines ? 1 : 0);
        break;
    default:
        UI_Segmented(SEG_ROW_Y(2), "Sounds", "OFF", "ON", BeepOn1 == 1 ? 1 : 0);
        break;
    }
}

static void Colours(void)
{
    UI_Button_t b[7];
    b[0] = UI_BarButton(0, "BACK", UI_NORMAL);
    for (int r = 0; r < 3; r++)
    {
        b[1 + 2 * r] = UI_SegButton(SEG_ROW_Y(r), 0);
        b[2 + 2 * r] = UI_SegButton(SEG_ROW_Y(r), 1);
    }

    WaitRelease();
    SetColours();
    UI_Begin("Appearance");
    UI_DrawButton(&b[0], 0);
    BarBattery();
    for (int r = 0; r < 3; r++)
        ColoursRow(r);
    UI_TextC(FONT_FRAN, 0, UI_TOP + 190, UI_W, 16, "Changes are saved immediately", UI_SUB);
    UI_End();

    for (;;)
    {
        VoltageBar();
        Sleep(0); //for autosleep to work
        int i = UI_HitTest(b, 7);
        if (i < 0)
            continue;
        switch (i)
        {
        case 0:
            return;
        case 1: // Daylight
        case 2: // Inhouse
            ColourSelection = (i == 1) ? 1 : 0;
            SetColours(); // includes CFG_Flush
            break;
        case 3: // Thin
        case 4: // Fat
            FatLines = (i == 4);
            CFG_SetParam(CFG_PARAM_Fatlines, FatLines ? 1 : 0);
            CFG_Flush();
            break;
        default: // Beep Off / On
            BeepOn1 = (i == 6) ? 1 : 0;
            CFG_SetParam(CFG_PARAM_BeepOn, BeepOn1);
            CFG_Flush();
            break;
        }
        LCD_BeginFrame();
        ColoursRow((i - 1) / 2);
        LCD_EndFrame();
    }
}

static void Rotate(void)
{
    LCD_Set_Orientation(LCD_Get_Orientation() == 0 ? 1 : 0);
    CFG_Flush();
}

//------------------------------------------------------------------------------
// Battery voltage
//------------------------------------------------------------------------------
void InitVoltage(void)
{
    uint32_t vmax = CFG_GetParam(CFG_PARAM_Volt_max_Display);
    bat_hidden = (vmax & BAT_HIDDEN_BIT) != 0 || vmax == 0;
    vmax &= ~BAT_HIDDEN_BIT;
    Volt_max_Display = vmax ? (int)vmax : 4000;
    Volt_min_Display = CFG_GetParam(CFG_PARAM_Volt_min_Display);
    Volt_max_Factor = CFG_GetParam(CFG_PARAM_Volt_max_Factor);
    if (Volt_max_Factor == 0)
        Volt_max_Factor = 614.f; // default factor
    BattVoltage = 0;
    CountMax = 100;
    cntr = 0;
    SetColours();
}

// Battery icon at x, y without the voltage (sweep top bar); the last reading
void BarBatteryAt(int x, int y, uint32_t bg)
{
    if (!bat_hidden && Volt_max_Display != 0 && VoltFloat > 0.f)
        UI_BatteryIcon(x, y, percent, bg);
}

//KD8CEC : for Visible Voltage indicator from hidden by other screen
void DisplayVoltage()
{
    // battery icon and voltage on black, bottom right of the main screen
    if (bat_hidden || Volt_max_Display == 0 || VoltFloat <= 0.f)
        return; // battery display hidden, or no reading yet
    LCD_BeginFrame();
    LCD_FillRect(LCD_MakePoint(372, 255), LCD_MakePoint(475, 270), LCD_RGB(64, 64, 64));
    UI_BatteryAt(442, 257, VoltFloat, percent, LCD_RGB(64, 64, 64), percent <= 25 ? UI_WARN : UI_TXT);
    LCD_EndFrame();
}

// Accumulate one ADC reading. Returns 1 when a new averaged value is ready,
// 0 when not yet, -1 when the display is off or the ADC failed.
static int VoltageSample(void)
{
    int VoltRaw;
    if (Volt_max_Display == 0)
        return -1;

    cntr++;
    VoltRaw = UB_ADC3_SINGLE_Read_MW(ADC_PF9);
    if (VoltRaw <= 0)
        return -1;
    BattVoltage += VoltRaw;
    if (cntr < CountMax)
        return 0;

    Batt = BattVoltage / CountMax;             // value for calibration
    VoltFloat = (float)Batt / Volt_max_Factor; //614.f  563.0f
    cntr = 0;
    CountMax = 3200;
    BattVoltage = 0;

    if (VoltFloat > (float)Volt_max_Display / 1000.0f)
        percent = 100;
    else
        percent = (int)100.f * ((1000.f * VoltFloat - (float)Volt_min_Display) / (Volt_max_Display - Volt_min_Display));
    return 1;
}

//KD8CEC : RESIZE FONT AND CHANGE POSITION
void Voltage(void)
{
    if (Volt_max_Display == 0)
        return;
    int r = VoltageSample();
    if (r > 0)
        DisplayVoltage();
    else if (r < 0 && !bat_hidden)
    {
        char text1[16];
        sprintf(text1, "ADC error ");
        FONT_Write(FONT_FRAN, TextColor, LCD_RED, 340, 230, text1);
    }
}

#define BAT_CW ((UI_W - 2 * UI_M - UI_G) / 2)
#define BAT_STEP_W ((UI_W - 2 * UI_M - 5 * UI_G) / 6)
#define BAT_INFO_Y (UI_TOP + 128)

static int bat_sel; // 0: full (max) voltage, 1: empty (min) voltage

static void BatCard(int i)
{
    char txt[16];
    int x = UI_M + i * (BAT_CW + UI_G);
    UI_Box(x, UI_TOP, BAT_CW, 64, UI_TILE, i == bat_sel ? UI_ACC : UI_EDGE, i == bat_sel ? 2 : 1);
    UI_Text(FONT_FRAN, x + 12, UI_TOP + 6, i ? "Empty (Min V)" : "Full (Max V)", UI_SUB);
    sprintf(txt, "%.3f V", (float)(i ? Volt_min_Display : Volt_max_Display) / 1000.f);
    UI_Text(FONT_FRANBIG, x + 12, UI_TOP + 24, txt, i == bat_sel ? UI_ACC : UI_TXT);
}

static void BatInfo(const char *note)
{
    char txt[48];
    LCD_FillRect(LCD_MakePoint(UI_M, BAT_INFO_Y), LCD_MakePoint(UI_W - 1 - UI_M, BAT_INFO_Y + 16), UI_BG);
    if (note)
    {
        UI_Text(FONT_FRAN, UI_M + 4, BAT_INFO_Y, note, UI_ACC);
        return;
    }
    if (VoltFloat > 0.0f && Volt_max_Display != 0)
        sprintf(txt, "Measured %.2f V    factor %d", VoltFloat, Volt_max_Factor);
    else
        sprintf(txt, "Measured  ---    factor %d", Volt_max_Factor);
    UI_Text(FONT_FRAN, UI_M + 4, BAT_INFO_Y, txt, UI_SUB);
}

// Hide / Show battery button, label after the current state
static void BatHideButton(UI_Button_t *b)
{
    b->label = bat_hidden ? "Show battery" : "Hide battery";
    b->sub = bat_hidden ? "Show the voltage on the screens" : "Turn the voltage display off";
    b->flags = bat_hidden ? 0 : UI_F_SUBWARN;
}

static void BatSave(void)
{
    CFG_SetParam(CFG_PARAM_Volt_max_Display, (uint32_t)Volt_max_Display | (bat_hidden ? BAT_HIDDEN_BIT : 0));
    CFG_SetParam(CFG_PARAM_Volt_min_Display, Volt_min_Display);
    CFG_Flush();
}

static void MenuAccu(void)
{
    static const int step[6] = {-1000, -100, -10, 10, 100, 1000};
    static const char *const step_txt[6] = {"-1.0", "-0.1", "-0.01", "+0.01", "+0.1", "+1.0"};
    UI_Button_t b[11];

    b[0] = UI_BarButton(0, "BACK", UI_NORMAL);
    for (int i = 0; i < 2; i++)
        b[1 + i] = (UI_Button_t){.x = UI_M + i * (BAT_CW + UI_G), .y = UI_TOP, .w = BAT_CW, .h = 64, .flags = UI_F_HIDDEN};
    for (int i = 0; i < 6; i++)
        b[3 + i] = (UI_Button_t){.x = UI_M + i * (BAT_STEP_W + UI_G), .y = UI_TOP + 74, .w = BAT_STEP_W, .h = 44,
                                 .label = step_txt[i], .flags = UI_F_CENTER, .repeat = 60};
    b[9] = (UI_Button_t){.x = UI_M, .y = UI_TOP + 152, .w = BAT_CW, .h = 58,
                         .label = "Calibrate full", .sub = "Battery is fully charged now"};
    b[10] = (UI_Button_t){.x = UI_M + BAT_CW + UI_G, .y = UI_TOP + 152, .w = BAT_CW, .h = 58};

    WaitRelease();
    InitVoltage();
    bat_in_menu = 1;
    BatHideButton(&b[10]);
    bat_sel = 0;
    UI_Begin("Battery");
    UI_DrawButtons(b, 11);
    BatCard(0);
    BatCard(1);
    BatInfo(0);
    BarBattery();
    UI_End();

    for (;;)
    {
        if (VoltageBar() > 0)
            BatInfo(0);
        Sleep(0); //for autosleep to work
        int i = UI_HitTest(b, 11);
        if (i < 0)
            continue;
        if (i == 0)
        { // Back: keep the values
            BatSave();
            bat_in_menu = 0;
            InitVoltage();
            return;
        }
        LCD_BeginFrame();
        if (i <= 2)
        {
            bat_sel = i - 1;
            BatCard(0);
            BatCard(1);
        }
        else if (i <= 8)
        {
            int *v = bat_sel ? &Volt_min_Display : &Volt_max_Display;
            *v += step[i - 3];
            if (*v < 0)
                *v = 0;
            if (*v > 30000)
                *v = 30000;
            BatCard(bat_sel);
        }
        else if (i == 9)
        {
            if (Batt <= 0 || Volt_max_Display <= 0)
                BatInfo("No battery reading yet - set Full first and wait a moment");
            else
            {
                Volt_max_Factor = (int)((float)Batt * 1000.f / Volt_max_Display);
                CFG_SetParam(CFG_PARAM_Volt_max_Factor, Volt_max_Factor);
                CFG_Flush();
                BatInfo("Full voltage calibrated");
            }
        }
        else
        { // Hide / Show battery: switch, save at once, stay in the menu
            bat_hidden = !bat_hidden;
            BatSave();
            BatHideButton(&b[10]);
            UI_DrawButton(&b[10], 0);
            BatInfo(bat_hidden ? "Battery hidden on the other screens" : "Battery shown on the screens");
        }
        LCD_EndFrame();
    }
}

//------------------------------------------------------------------------------
// Date / Time
//------------------------------------------------------------------------------
extern uint32_t NumKeypad(uint32_t initial, uint32_t min_value, uint32_t max_value, const char *header_text);

bool TestRTCpresent(void)
{
    unsigned char second1, secondOld;
    short AMPM;
    uint32_t date2;
    uint32_t rtctime;

    getTime(&rtctime, &secondOld, &AMPM, 0); // time from RTC
    getDate(&date2);
    Sleep(1500);
    getTime(&rtctime, &second1, &AMPM, 0);
    getDate(&date2);

    if (second1 != secondOld)
    {
        RTCpresent = true;
    }
    else
        RTCpresent = false;
    return RTCpresent;
}

static void MenuRTC(void)
{ // Date/Time real time clock
    uint32_t date3, time3;
    short AMPM;
    char txt[24];
    int k;
    uint8_t second = 0;

    WaitRelease();
    if (NoDate == 1)
        date = 20261226;
    else if (!TestRTCpresent())
    {
        date3 = CFG_GetParam(CFG_PARAM_Date);
        time3 = CFG_GetParam(CFG_PARAM_Time);

        if ((date3 <= 19800101) || (date3 > 20803112))
        {
            date3 = 20261226;
            time3 = 2137;
        }
        date = date3;
        time3 = GetInternTime(&second);
        if (time3 > 2359)
            time3 = 1200;
        time = time3;
    }
    date3 = NumKeypad(date, 19800101, 20801231, "Date");
    if (date3 != 0)
        date = date3;
    else
    { // Cancel: no date
        s_clockSet = 0;
        CFG_SetParam(CFG_PARAM_Date, date3);
        CFG_Flush();
        return;
    }
    if (RTCpresent)
    {
        setDate(date);
    }
    time = NumKeypad(time, 0, 2359, "Time");
    if (RTCpresent == 1)
    {
        setTime(time, 0, 0, 0);
    }
    else
    {
        SetInternTime(time);
        s_clockSet = 1; // shown on the main screen until the reset
    }
    NoDate = 0;

    UI_Begin("Date/Time");
    UI_End();
    for (k = 0; k < 2; k++)
    {
        if (RTCpresent == 1)
        {
            getTime(&time, &second, &AMPM, 0);
            getDate(&date);
        }
        else
        {
            time = GetInternTime(&second);
        }
        LCD_BeginFrame();
        UI_Box(UI_M, UI_TOP, UI_W - 2 * UI_M, 104, UI_TILE, UI_EDGE, 1);
        UI_Text(FONT_FRAN, UI_M + 12, UI_TOP + 6, "Clock set to", UI_SUB);
        sprintf(txt, "%02d:%02d:%02d", (int)time / 100, (int)time % 100, (int)second);
        UI_Text(FONT_FRANBIG, UI_M + 12, UI_TOP + 26, txt, UI_ACC);
        sprintf(txt, "%04d-%02d-%02d", (int)date / 10000, (int)(date / 100) % 100, (int)date % 100);
        UI_Text(FONT_FRANBIG, UI_M + 12, UI_TOP + 62, txt, UI_TXT);
        LCD_EndFrame();
        Sleep(1000);
    }

    CFG_SetParam(CFG_PARAM_Date, date);
    CFG_SetParam(CFG_PARAM_Time, time);
    CFG_Flush(); // write config data into file
}

//------------------------------------------------------------------------------
// Settings menu
//------------------------------------------------------------------------------
static const char *const set_lbl[5] = {"Appearance", "Parameters", "Calibration",
                                       "Battery", "Clock"};
static const char *const set_sub[5] = {"Theme, lines, beep", "All parameters", "Max F, HW, OSL, s21",
                                       "Voltage display", "Clock setting"};

static void MenuSettings(void)
{
    UI_Button_t b[6];
    b[0] = UI_BarButton(0, "BACK", UI_NORMAL);
    for (int i = 0; i < 5; i++)
        b[1 + i] = (UI_Button_t){.x = UI_TILE_X(i % 3), .y = UI_TILE_Y(i / 3), .w = UI_TILE_W, .h = UI_TILE_H,
                                 .label = set_lbl[i], .sub = set_sub[i]};

    WaitRelease();
    InitVoltage();
    for (;;)
    {
        UI_Begin("Configuration");
        UI_DrawButtons(b, 6);
        BarBattery();
        UI_End();

        int i;
        do
        {
            VoltageBar();
            Sleep(0); //for autosleep to work
            i = UI_HitTest(b, 6);
        } while (i < 0);

        switch (i)
        {
        case 0:
            return;
        case 1:
            Colours();
            break;
        case 2:
            CFG_ParamWnd();
            break;
        case 3:
            MenuCalibration();
            break;
        case 4:
            MenuAccu();
            break;
        default:
            MenuRTC();
            break;
        }
        rqExitR = 0; // sub screens return here, not to the main menu
        WaitRelease();
        InitVoltage();
    }
}

//------------------------------------------------------------------------------
// Oscillator test
//------------------------------------------------------------------------------
static uint32_t SImax, fmax, f5;
static int osc_phase;  // 0..5, for the progress bar
static int osc_cancel; // CANCEL touched during the test
static UI_Button_t s_oscBtn[2];
#define OSC_TOP_F 300000000ul // highest frequency tried on the fundamental
#define OSC_PASS_Y (UI_TOP + 78)

static void OscProgress(const char *freq, int ok, float progress)
{
    int w = UI_W - 2 * UI_M;
    LCD_BeginFrame();
    UI_Box(UI_M, UI_TOP, w, 70, UI_TILE, UI_EDGE, 1);
    UI_Text(FONT_FRAN, UI_M + 12, UI_TOP + 6, "Searching the highest working frequency...", UI_SUB);
    UI_Text(FONT_FRANBIG, UI_M + 12, UI_TOP + 24, freq, UI_TXT);
    UI_Text(FONT_FRANBIG, UI_W - UI_M - 150, UI_TOP + 24, ok ? "Signal OK" : "No signal", ok ? UI_GOOD : UI_WARN);
    if (progress < 0.f)
        progress = 0.f;
    if (progress > 1.f)
        progress = 1.f;
    LCD_FillRect(LCD_MakePoint(UI_M + 12, UI_TOP + 60), LCD_MakePoint(UI_W - UI_M - 12, UI_TOP + 63), UI_EDGE);
    LCD_FillRect(LCD_MakePoint(UI_M + 12, UI_TOP + 60), LCD_MakePoint(UI_M + 12 + (int)((w - 24) * progress), UI_TOP + 63), UI_ACC);
    LCD_EndFrame();
}

// Result line n (0..3) in the "Passes" box
// Last frequency with a signal, MHz rounded: f_end is the first failing point (or past the range)
static int osc_mhz(uint32_t f_end, uint32_t step)
{
    return (int)((f_end - step + 500000) / 1000000);
}

static void OscPassLine(int n, const char *txt)
{
    UI_Text(FONT_FRAN, UI_M + 12, OSC_PASS_Y + 4 + 16 * n, txt, UI_TXT);
}

// CANCEL touched? (polled during the test, which takes tens of seconds)
static int osc_check_cancel(void)
{
    LCDPoint pt;
    if (!osc_cancel && TOUCH_Poll(&pt) && UI_FindButton(s_oscBtn, 2, pt) == 0)
        osc_cancel = 1;
    return osc_cancel;
}

static void osc_pause(uint32_t ms)
{
    for (uint32_t t = 0; t < ms && !osc_check_cancel(); t += 20)
        Sleep(20);
}

// Steps up from f_begin until there is no signal
uint32_t TestLoopOsci(uint32_t f_begin, uint32_t f_stop)
{
    uint32_t fhz1, step;
    char txt[24];

    step = (f_begin > 600000000) ? 5000000 : 1000000;
    for (fhz1 = f_begin; fhz1 <= f_stop && !osc_check_cancel(); fhz1 += step)
    {
        GEN_SetMeasurementFreq(fhz1); // waits for the PLL lock, as every measurement
        DSP_Measure2();
        int ok = DSP_MeasuredMagVmv() > 0.3f;
        float pr = ((float)osc_phase + (float)(fhz1 - f_begin) / (float)(f_stop - f_begin + 1)) / 6.0f;
        sprintf(txt, "Fosc  %d MHz", (int)(fhz1 / 1000000));
        OscProgress(txt, ok, pr);
        if (!ok)
            break;
    }
    osc_phase++;
    return fhz1;
}

// New limits change the OSL tables and the harmonic used: as Config does for Band FMAX,
// the analyzer restarts and the calibrations have to be repeated
static int osc_changes(void)
{
    return fmax != SImax || f5 != CFG_GetParam(CFG_PARAM_BAND_FMAX);
}

void hit_save1(void)
{
    const int changed = osc_changes();
    CFG_SetParam(CFG_PARAM_SI5351_MAX_FREQ, fmax);
    CFG_SetParam(CFG_PARAM_BAND_FMAX, f5);
    CFG_Flush();
    if (changed)
    {
        WARNING("Calibrate again", "Si5351 max freq and the band limit changed.\n"
                                   "Repeat the HW, OSL, S21 and L/C calibration.\n"
                                   "The analyzer restarts now.");
        Sleep(200);
        NVIC_SystemReset();
    }
    rqExit = 1;
}
void hit_ex1(void)
{
    CFG_SetParam(CFG_PARAM_SI5351_MAX_FREQ, SImax);
    CFG_Flush();
    rqExit = 1;
}

uint32_t SI5351_MAX_FREQ[] = {160000000, 200000000, 260000000, 270000000, 280000000, 290000000, 300000000};

void OsciTest(void)
{
    static const char *const pname[3] = {"1st pass", "2nd pass", "3rd pass"};
    uint32_t fm[3], f5m[3], k;
    const uint32_t h = CFG_GetParam(CFG_PARAM_HARM7) ? 7 : 5; // harmonic for the band limit (Config "7th harmonic")
    char txt[64];

    s_oscBtn[0] = UI_BarButton(0, "CANCEL", UI_NORMAL);
    s_oscBtn[1] = UI_BarButton(1, "SAVE", UI_PRIMARY);
    s_oscBtn[1].flags |= UI_F_OFF; // until there is a result

    rqExit = 0;
    osc_cancel = 0;
    WaitRelease();
    UI_Begin("Oscillator Test");
    UI_DrawButtons(s_oscBtn, 2);
    UI_Box(UI_M, OSC_PASS_Y, UI_W - 2 * UI_M, 70, UI_TILE, UI_EDGE, 1);
    UI_TextC(FONT_FRAN, 0, UI_TOP + 204, UI_W, 16, "Save stores the limits, CANCEL keeps the old ones", UI_SUB);
    UI_End();
    osc_phase = 0;
    OscProgress("Fosc  ---", 1, 0.f);

    GEN_Init();
    SImax = CFG_GetParam(CFG_PARAM_SI5351_MAX_FREQ);
    CFG_SetParam(CFG_PARAM_SI5351_MAX_FREQ, OSC_TOP_F);
    // Fundamental: 3 passes, each from 90 % of the previous result
    uint32_t start = 200000000;
    for (int p = 0; p < 3 && !osc_cancel; p++)
    {
        fm[p] = TestLoopOsci(start, OSC_TOP_F);
        if (osc_cancel)
            break;
        snprintf(txt, sizeof txt, "%s: max %d MHz%s", pname[p], osc_mhz(fm[p], 1000000),
                 fm[p] > OSC_TOP_F ? " (test limit)" : "");
        OscPassLine(p, txt);
        start = (fm[p] * 9) / 10;
        osc_pause(2000);
    }
    if (!osc_cancel)
    {
        fmax = fm[0];
        for (int p = 1; p < 3; p++)
            if (fm[p] < fmax)
                fmax = fm[p];
        fmax -= 2000000;
        if (fmax > 290000000)
            fmax = 290000000;
        // 5th (or 7th) harmonic for the band limit: (h - 0.5) .. h x fmax. The harmonic is chosen
        // against fmax here, not against OSC_TOP_F (else e.g. 1300 MHz with fmax 200 would use the 5th)
        CFG_SetParam(CFG_PARAM_SI5351_MAX_FREQ, fmax);
        for (int p = 0; p < 3 && !osc_cancel; p++)
        {
            f5m[p] = TestLoopOsci((fmax / 2) * (2 * h - 1), h * fmax);
            osc_pause(2000);
        }
    }
    GEN_SetMeasurementFreq(0); // oscillator off
    if (osc_cancel)
    {
        hit_ex1();
        return;
    }
    snprintf(txt, sizeof txt, "%luth harmonic: max %d / %d / %d MHz%s", (unsigned long)h, osc_mhz(f5m[0], 5000000), osc_mhz(f5m[1], 5000000),
             osc_mhz(f5m[2], 5000000), f5m[0] > h * fmax ? " (test limit)" : "");
    OscPassLine(3, txt);
    f5 = f5m[0];
    for (int p = 1; p < 3; p++)
        if (f5m[p] < f5)
            f5 = f5m[p]; // the minimum
    if (h * fmax > f5)
        fmax = f5 / h;
    for (k = 1; k < 6; k++)
    { // search for highest value in list, take the lower neighbor
        if (fmax < SI5351_MAX_FREQ[k])
        {
            fmax = SI5351_MAX_FREQ[k - 1];
            break;
        }
    }
    f5 = (h * fmax > MAX_BAND_FREQ) ? MAX_BAND_FREQ : h * fmax;

    LCD_BeginFrame();
    UI_Box(UI_M, UI_TOP + 152, UI_W - 2 * UI_M, 48, UI_TILE, UI_EDGE, 1);
    UI_Text(FONT_FRAN, UI_M + 12, UI_TOP + 156, "Result", UI_SUB);
    sprintf(txt, "Fmax %d MHz   Max %d MHz", (int)(fmax / 1000000), (int)(f5 / 1000000));
    UI_Text(FONT_FRANBIG, UI_M + 12, UI_TOP + 170, txt, UI_TXT);
    LCD_FillRect(LCD_MakePoint(0, UI_TOP + 204), LCD_MakePoint(UI_W - 1, UI_TOP + 219), UI_BG);
    if (osc_changes())
        UI_TextC(FONT_FRAN, 0, UI_TOP + 204, UI_W, 16, "Save changes the limits: restart, then HW and OSL calibration again", UI_WARN);
    else
        UI_TextC(FONT_FRAN, 0, UI_TOP + 204, UI_W, 16, "Same limits as now: Save changes nothing", UI_SUB);
    s_oscBtn[1].flags &= ~UI_F_OFF;
    UI_DrawButton(&s_oscBtn[1], 0);
    LCD_EndFrame();

    for (;;)
    {
        Sleep(0);
        int i = UI_HitTest(s_oscBtn, 2);
        if (i == 0)
        {
            hit_ex1();
            return;
        }
        if (i == 1)
        {
            hit_save1();
            return;
        }
    }
}

//------------------------------------------------------------------------------
// Calibration menu
//------------------------------------------------------------------------------
static const char *const cal_lbl[5] = {"1. Oscillator test", "2. HW calibration", "3. OSL calibration",  "s21 gain calibration", "Sampling signal level"};
static const char *const cal_sub[5] = {"Find the Si5351 maximum frequency", "Device variation calibration", "Use the calibration kit: Open, Short, Load",
                                       "For VNA transmission", "Codec input level vs frequency"};

static void MenuCalibration(void)
{
    UI_Button_t b[6];
    b[0] = UI_BarButton(0, "BACK", UI_NORMAL);
    for (int i = 0; i < 5; i++)
        b[1 + i] = (UI_Button_t){.x = UI_M, .y = UI_TOP + i * 44, .w = UI_W - 2 * UI_M, .h = 40,
                                 .label = cal_lbl[i], .sub = cal_sub[i], .flags = UI_F_CHEVRON};

    WaitRelease();
    for (;;)
    {
        UI_Begin("Calibration");
        UI_DrawButtons(b, 6);
        BarBattery();
        UI_End();

        int i;
        do
        {
            VoltageBar();
            Sleep(0); //for autosleep to work
            i = UI_HitTest(b, 6);
        } while (i < 0);

        switch (i)
        {
        case 0:
            return;
        case 1:
        	OsciTest();
            break;
        case 2:
            OSL_CalErrCorr();
            break;
        case 3:
        	OSL_CalWnd();
            break;
        case 4:
        	OSL_CalTXCorr();
            break;
        default:
            SigLevel_Proc();
            break;
        }
        rqExitR = 0;
        WaitRelease();
    }
}
