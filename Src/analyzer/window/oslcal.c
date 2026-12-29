/*
 *   (c) Yury Kuchura
 *   kuchura@gmail.com
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

#include <stdio.h>
#include <string.h>
#include <math.h>
#include "config.h"
#include "LCD.h"
#include "font.h"
#include "touch.h"
#include "oslfile.h"
#include "oslcal.h"
#include "crash.h"
#include "ui.h"
#include "main.h"
#include "dsp.h"
#include "gen.h"


//==============================================================================
//        Calibration step: a wide button with its state at the right side
//==============================================================================
typedef enum
{
    STEP_TODO = 0,
    STEP_BUSY,
    STEP_DONE,
    STEP_FAILED
} STEP_STATE_t;

#define STEP_W (UI_W - 2 * UI_M)

static const UI_Button_t *s_step; // step being measured
static int s_percent;

//==============================================================================
//    Measurement quality during a scan: current point and worst of the scan
//==============================================================================
#define INFO_Y 240     // two lines, 240 and 256, under the steps of every window
#define INFO_CLIP 32000 // codec input this close to full scale (32767) is clipping

static struct
{
    float spr, ph; // NAN: no value (1 block per point)
    int16_t mn[2], mx[2];
} s_worst;
static uint32_t s_infoT;
static uint32_t s_infoF; // last measured frequency (the scan ends with the synthesizer off)

static void draw_step(UI_Button_t *b, STEP_STATE_t st, int percent);

static void info_reset(void)
{
    s_worst.spr = s_worst.ph = NAN;
    s_worst.mn[0] = s_worst.mn[1] = INT16_MAX;
    s_worst.mx[0] = s_worst.mx[1] = INT16_MIN;
    s_infoT = HAL_GetTick();
}

static void info_line(int y, const char *head, float spr, float ph, const int16_t *mn, const int16_t *mx)
{
    char str[110], s1[16], s2[16];
    if (isnan(spr))
        strcpy(s1, "-");
    else
        snprintf(s1, sizeof s1, "%.3f%%", spr * 100.0f);
    if (isnan(ph))
        strcpy(s2, "-");
    else
        snprintf(s2, sizeof s2, "%.3f deg", ph);
    snprintf(str, sizeof str, "%s spread %s  phase %s  I %d/%d  V %d/%d", head, s1, s2, mn[0], mx[0], mn[1], mx[1]); // frequency: above the progress bar
    const int clip = mn[0] <= -INFO_CLIP || mx[0] >= INFO_CLIP || mn[1] <= -INFO_CLIP || mx[1] >= INFO_CLIP;
    LCD_FillRect(LCD_MakePoint(0, y), LCD_MakePoint(UI_W - 1, y + 15), UI_BG);
    UI_Text(FONT_FRAN, 2, y, str, clip ? UI_WARN : UI_SUB);
}

static void info_draw(void)
{
    const int16_t mn[2] = {dbg_min[0], dbg_min[1]}, mx[2] = {dbg_max[0], dbg_max[1]};
    info_line(INFO_Y, "Now:", dbg_spread, dbg_phsd, mn, mx);
    info_line(INFO_Y + 16, "Worst:", s_worst.spr, s_worst.ph, s_worst.mn, s_worst.mx);
}

// After every measured point: worst values of the scan, the lines at most every 150 ms
static void info_update(void)
{
    if (GEN_GetLastFreq() != 0)
        s_infoF = GEN_GetLastFreq();
    if (!isnan(dbg_spread) && !(dbg_spread <= s_worst.spr))
        s_worst.spr = dbg_spread;
    if (!isnan(dbg_phsd) && !(dbg_phsd <= s_worst.ph))
        s_worst.ph = dbg_phsd;
    for (int c = 0; c < 2; c++)
    {
        if (dbg_min[c] < s_worst.mn[c])
            s_worst.mn[c] = dbg_min[c];
        if (dbg_max[c] > s_worst.mx[c])
            s_worst.mx[c] = dbg_max[c];
    }
    if (HAL_GetTick() - s_infoT >= 150)
    {
        s_infoT = HAL_GetTick();
        info_draw();
        if (s_step)
        { // the frequency above the bar as often as the lines
            UI_Button_t b = *s_step;
            draw_step(&b, STEP_BUSY, s_percent);
        }
    }
}

static UI_Button_t step_button(int y, int h, const char *label, const char *sub)
{
    UI_Button_t b = {.x = UI_M, .y = y, .w = STEP_W, .h = h, .label = label, .sub = sub};
    return b;
}

static void draw_step(UI_Button_t *b, STEP_STATE_t st, int percent)
{
    char str[16];
    const char *txt = "";
    LCDColor c = UI_SUB;

    if (st == STEP_BUSY)
    {
        sprintf(str, "%d %%", percent);
        txt = str;
        c = UI_ACC;
    }
    else if (st == STEP_DONE)
    {
        txt = "Done";
        c = UI_GOOD;
    }
    else if (st == STEP_FAILED)
    {
        txt = "Failed";
        c = UI_WARN;
    }
    b->style = (st == STEP_BUSY) ? UI_SELECTED : UI_NORMAL;
    b->flags = (b->flags & UI_F_SUBNEXT) | ((st == STEP_TODO) ? UI_F_CHEVRON : 0);

    LCD_BeginFrame();
    UI_DrawButton(b, 0);
    UI_TextC(FONT_FRANBIG, b->x + b->w - 100, b->y, 92, b->h, txt, c);
    if (st == STEP_BUSY)
    { // progress bar along the lower edge
        const int x0 = b->x + 80, x1 = b->x + b->w - 112, y = b->y + b->h - 8;
        LCD_FillRect(LCD_MakePoint(x0, y), LCD_MakePoint(x1, y + 3), UI_EDGE);
        if (percent > 0)
            LCD_FillRect(LCD_MakePoint(x0, y), LCD_MakePoint(x0 + (x1 - x0) * percent / 100, y + 3), UI_ACC);
        if (s_infoF)
        { // frequency of the point being measured, centred above the bar (points are 100 / 300 kHz apart)
            snprintf(str, sizeof str, "%.1f MHz", s_infoF / 1e6f);
            UI_TextC(FONT_FRAN, x0, y - 19, x1 - x0, 16, str, UI_TXT);
        }
    }
    LCD_EndFrame();
}

static void step_begin(UI_Button_t *b)
{
    s_step = b;
    s_percent = 0;
    s_infoF = 0; // until the first point
    info_reset();
    draw_step(b, STEP_BUSY, 0);
}

static void step_end(UI_Button_t *b, STEP_STATE_t st)
{
    if (s_worst.mx[0] != INT16_MIN)
        info_draw(); // the values of the last point stay readable
    s_step = 0;
    draw_step(b, st, 0);
    TOUCH_WaitRelease(); // ignore what was touched during the measurement
}

static const UI_Button_t *s_cancel; // Cancel / Back of the window: stops a running scan

// Called by the scan functions in oslfile.c
void progress_cb(uint32_t new_percent)
{
    autosleep_timer = 30000; //CFG_GetParam(CFG_PARAM_LOWPWR_TIME);
    if (s_step == 0)
        return;
    LCDPoint p;
    if (s_cancel && TOUCH_Poll(&p) && UI_FindButton(s_cancel, 1, p) == 0)
        OSL_Abort();
    info_update();
    if ((int)new_percent == s_percent || new_percent > 100)
        return;
    s_percent = (int)new_percent;
    UI_Button_t b = *s_step;
    draw_step(&b, STEP_BUSY, s_percent);
}

void S21progress_cb(uint32_t new_percent)
{
    progress_cb(new_percent);
}

// After a scan stopped by Cancel / Back
static void step_abort(void)
{
    s_step = 0;
    GEN_SetMeasurementFreq(0);
    TOUCH_WaitRelease(); // the Cancel tap must not reach the menu
}

static void hint(int y, const char *txt, LCDColor c)
{
    LCD_FillRect(LCD_MakePoint(0, y), LCD_MakePoint(UI_W - 1, y + 17), UI_BG);
    UI_Text(FONT_FRAN, UI_M + 4, y, txt, c);
}

//==============================================================================
//                        OSL calibration window
//==============================================================================
void OSL_CalWnd(void)
{
    if (-1 == OSL_GetSelected())
        return;

    if (!OSL_IsErrCorrLoaded())
        WARNING("No HW calibration", "Run the HW calibration first, then OSL.\n"
                                     "An OSL calibration made without it must\n"
                                     "be repeated after the HW calibration.");

    static void (*const scan[3])(void (*)(uint32_t)) = {OSL_ScanShort, OSL_ScanLoad, OSL_ScanOpen};
    static const char *const names[3] = {"Short", "Load", "Open"};
    STEP_STATE_t st[3] = {STEP_TODO, STEP_TODO, STEP_TODO};
    char sub[3][24], title[32];
    UI_Button_t b[5];

    sprintf(sub[0], "%d Ohm", (int)CFG_GetParam(CFG_PARAM_OSL_RSHORT));
    sprintf(sub[1], "%d Ohm", (int)CFG_GetParam(CFG_PARAM_OSL_RLOAD));
    if (CFG_GetParam(CFG_PARAM_OSL_ROPEN) < 10000)
        sprintf(sub[2], "%d Ohm", (int)CFG_GetParam(CFG_PARAM_OSL_ROPEN));
    else
        strcpy(sub[2], "infinite");
    sprintf(title, "OSL file %s", OSL_GetSelectedName());

    for (int i = 0; i < 3; i++)
    {
        b[i] = step_button(UI_TOP + i * 58, 52, names[i], sub[i]); // room for the quality lines
        b[i].flags = UI_F_SUBNEXT; // the resistance right after the name
    }
    b[3] = UI_BarButton(0, "CANCEL", UI_NORMAL);
    b[4] = UI_BarButton(1, "SAVE", UI_PRIMARY);
    b[4].flags |= UI_F_OFF; // until all three are measured

    s_cancel = &b[3];
    TOUCH_WaitRelease();
    UI_Begin(title);
    for (int i = 0; i < 3; i++)
        draw_step(&b[i], st[i], 0);
    UI_DrawButton(&b[3], 0);
    hint(222, "Connect a standard, then tap its button. Save is available after all three.", UI_SUB);
    UI_End();

    for (;;)
    {
        const int i = UI_HitTest(b, 5);
        if (i >= 0 && i < 3)
        {
            step_begin(&b[i]);
            scan[i](progress_cb);
            if (OSL_Aborted())
            { // Cancel during the scan: the stored calibration again, out
                step_abort();
                OSL_Select(OSL_GetSelected());
                break;
            }
            st[i] = STEP_DONE;
            step_end(&b[i], STEP_DONE);
            if (st[0] == STEP_DONE && st[1] == STEP_DONE && st[2] == STEP_DONE)
            {
                b[4].flags &= ~UI_F_OFF;
                UI_DrawButton(&b[4], 0);
                hint(222, "All standards measured. Tap Save to store the calibration.", UI_GOOD);
            }
        }
        else if (i == 3)
        {
            if (st[0] || st[1] || st[2])
                OSL_Select(OSL_GetSelected()); //Reload OSL file
            break;
        }
        else if (i == 4)
        {
            hint(222, "Saving...", UI_ACC);
            LCD_Present();
            OSL_Calculate();
            Sleep(500);
            break;
        }
        autosleep_timer = 30000; //CFG_GetParam(CFG_PARAM_LOWPWR_TIME);
        Sleep(0);
    }
    CFG_Init();
}

//==============================================================================
//                     Hardware error calibration window
//==============================================================================
void OSL_CalErrCorr(void)
{
    UI_Button_t b[2];

    b[0] = step_button(UI_TOP + 84, 66, "Start HW calibration", 0);
    b[1] = UI_BarButton(0, "BACK", UI_NORMAL);

    s_cancel = &b[1];
    TOUCH_WaitRelease();
    UI_Begin("HW calibration");
    UI_Card(UI_M, UI_TOP, STEP_W, 74, 0);
    UI_Text(FONT_FRAN, UI_M + 14, UI_TOP + 10, "Corrects the amplitude and phase errors of the hardware.", UI_SUB);
    UI_Text(FONT_FRAN, UI_M + 14, UI_TOP + 30, "1. Set the jumper to the HW calibration position", UI_TXT);
    UI_Text(FONT_FRAN, UI_M + 14, UI_TOP + 50, "2. Tap the button below", UI_TXT);
    draw_step(&b[0], STEP_TODO, 0);
    UI_DrawButton(&b[1], 0);
    UI_End();

    for (;;)
    {
        const int i = UI_HitTest(b, 2);
        if (i == 0)
        {
            hint(214, "", UI_SUB);
            b[0].label = 0; // the frequency above the bar needs the room
            step_begin(&b[0]);
            OSL_ScanErrCorr(progress_cb);
            b[0].label = "Start HW calibration";
            if (OSL_Aborted())
            { // Back during the scan: the stored calibration was loaded again
                step_abort();
                return;
            }
            step_end(&b[0], STEP_DONE);
            hint(214, "Ready. Jumper back to normal, then calibrate OSL and L/C again.", UI_GOOD);
        }
        else if (i == 1)
            return;
        Sleep(0);
    }
}

//==============================================================================
//                     TX calibration for |S21| window
//                                KD8CEC
//==============================================================================
void OSL_CalTXCorr(void)
{
    int progress = 0; // 1: measured without attenuator, 2: both, saved
    char sub2[40];
    UI_Button_t b[3];

    sprintf(sub2, "Insert the %d dB attenuator", (int)CFG_GetParam(CFG_PARAM_ATTENUATOR));
    b[0] = step_button(UI_TOP, 66, "1. Cable only", "Connect S1 and S2 with a coaxial cable");
    b[1] = step_button(UI_TOP + 76, 66, "2. With attenuator", sub2);
    b[2] = UI_BarButton(0, "BACK", UI_NORMAL);

    s_cancel = &b[2];
    TOUCH_WaitRelease();
    UI_Begin("S21 calibration");
    draw_step(&b[0], STEP_TODO, 0);
    draw_step(&b[1], STEP_TODO, 0);
    UI_DrawButton(&b[2], 0);
    hint(214, "Connect S1 and S2 with a coaxial cable and tap step 1.", UI_SUB);
    UI_End();

    for (;;)
    {
        const int i = UI_HitTest(b, 3);
        if (i == 0)
        {
            progress = 0;
            draw_step(&b[1], STEP_TODO, 0);
            hint(214, "", UI_SUB);
            step_begin(&b[0]);
            const int r = OSL_ScanTXCorr(S21progress_cb);
            if (r == -2)
            { // Back during the scan
                step_abort();
                return;
            }
            if (r != 0)
            { // no signal: calibration cancelled, nothing is saved
                step_end(&b[0], STEP_FAILED);
                hint(214, "No signal. Check the cable and try again.", UI_WARN);
            }
            else
            {
                progress = 1;
                step_end(&b[0], STEP_DONE);
                hint(214, "Now insert the attenuator and tap step 2.", UI_ACC);
            }
        }
        else if (i == 1)
        {
            if (progress != 1)
            {
                WARNING("Step 1 missing", "Run step 1 (cable only) first, then step 2.");
                continue;
            }
            hint(214, "", UI_SUB);
            step_begin(&b[1]);
            OSL_ScanTXAttenuator(S21progress_cb);
            if (OSL_Aborted())
            { // Back during the scan: nothing saved
                step_abort();
                return;
            }
            progress = 2;
            step_end(&b[1], STEP_DONE);
            hint(214, "Calibration successful, data saved to file.", UI_GOOD);
        }
        else if (i == 2)
        {
            if (progress == 1)
                SaveS21CorrToFile(); // save without attenuator values
            return;
        }
        Sleep(10);
    }
}
