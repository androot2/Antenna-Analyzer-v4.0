/*
 *   Common look of the menu screens, see ui.h
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

#include <stdio.h>
#include "ui.h"
#include "touch.h"
#include "config.h"
#include "BeepTimer.h"
#include "sound.h"
#include "main.h"


// Corner insets of the rounded rectangles, outer and (inside a border) inner
static const uint8_t r_out[4] = {3, 2, 1, 1};
static const uint8_t r_in1[4] = {2, 1, 0, 0}; // inside a 1 px border
static const uint8_t r_in2[4] = {1, 0, 0, 0}; // inside a 2 px border

#define SEG_X 190
#define SEG_W (UI_W - UI_M - SEG_X)
#define SEG_H 44

static void fill(int x1, int y1, int x2, int y2, LCDColor c)
{
    if (x1 < 0)
        x1 = 0;
    if (y1 < 0)
        y1 = 0;
    if (x2 > UI_W - 1)
        x2 = UI_W - 1;
    if (y2 > UI_H - 1)
        y2 = UI_H - 1;
    if (x1 > x2 || y1 > y2)
        return;
    LCD_FillRect(LCD_MakePoint(x1, y1), LCD_MakePoint(x2, y2), c);
}

static void rrect(int x, int y, int w, int h, LCDColor c, const uint8_t *r)
{
    if (w <= 0 || h <= 0)
        return;
    int k = 4;
    if (2 * k > h)
        k = h / 2;
    for (int j = 0; j < k; j++)
    {
        fill(x + r[j], y + j, x + w - 1 - r[j], y + j, c);
        fill(x + r[j], y + h - 1 - j, x + w - 1 - r[j], y + h - 1 - j, c);
    }
    fill(x, y + k, x + w - 1, y + h - 1 - k, c);
}

void UI_Box(int x, int y, int w, int h, LCDColor face, LCDColor edge, int ew)
{
    if (edge == face || ew <= 0)
    {
        rrect(x, y, w, h, face, r_out);
        return;
    }
    rrect(x, y, w, h, edge, r_out);
    rrect(x + ew, y + ew, w - 2 * ew, h - 2 * ew, face, ew == 1 ? r_in1 : r_in2);
}

void UI_Card(int x, int y, int w, int h, int selected)
{
    UI_Box(x, y, w, h, UI_BAR, selected ? UI_ACC : UI_EDGE, selected ? 2 : 1);
}

void UI_Text(FONTS f, int x, int y, const char *txt, LCDColor c)
{
    if (x < 0)
        x = 0;
    if (y < 0)
        y = 0;
    FONT_Write(f, c, 0, x, y, txt); // bg 0 = transparent
}

void UI_TextC(FONTS f, int x, int y, int w, int h, const char *txt, LCDColor c)
{
    UI_Text(f, x + (w - FONT_GetStrPixelWidth(f, txt)) / 2, y + (h - (int)FONT_GetHeight(f)) / 2, txt, c);
}

void UI_Frame(int x, int y, int w, int h, LCDColor c)
{
    fill(x + 3, y, x + w - 4, y + 1, c);
    fill(x + 3, y + h - 2, x + w - 4, y + h - 1, c);
    fill(x, y + 3, x + 1, y + h - 4, c);
    fill(x + w - 2, y + 3, x + w - 1, y + h - 4, c);
    fill(x + 1, y + 1, x + 2, y + 2, c);
    fill(x + w - 3, y + 1, x + w - 2, y + 2, c);
    fill(x + 1, y + h - 3, x + 2, y + h - 2, c);
    fill(x + w - 3, y + h - 3, x + w - 2, y + h - 2, c);
}

void UI_PressRect(int x, int y, int w, int h)
{
    int x2 = x + w - 1, y2 = y + h - 1;
    if (x < 0)
        x = 0;
    if (y < 0)
        y = 0;
    if (x2 > UI_W - 1)
        x2 = UI_W - 1;
    if (y2 > UI_H - 1)
        y2 = UI_H - 1;
    if (x > x2 || y > y2)
        return;
    if (LCD_Get_Orientation())
    { // raw access works in physical coordinates
        int t = x;
        x = UI_W - 1 - x2;
        x2 = UI_W - 1 - t;
        t = y;
        y = UI_H - 1 - y2;
        y2 = UI_H - 1 - t;
    }
    uint32_t *fb = LCD_BeginRaw();
    for (int j = y; j <= y2; j++)
    {
        uint32_t *p = fb + j * UI_W + x;
        for (int i = x; i <= x2; i++, p++)
        {
            uint32_t c = *p;
            if (c == UI_TILE)
                *p = UI_ACC;
            else if (c == UI_ACC)
                *p = UI_TILE;
            else if (c == UI_TXT)
                *p = UI_ACC_TXT;
            else if (c == UI_ACC_TXT)
                *p = UI_TXT;
        }
    }
    LCD_EndRaw(x, y, x2, y2);
}

void UI_Toast(const char *txt, LCDColor c)
{
    int w = FONT_GetStrPixelWidth(FONT_FRANBIG, txt) + 48;
    int x = (UI_W - w) / 2, y = 92, h = 56;
    UI_Box(x, y, w, h, UI_BAR, c, 2);
    UI_TextC(FONT_FRANBIG, x, y, w, h, txt, c);
    LCD_Present();
}

static void chevron(int x, int y, LCDColor c)
{
    for (int i = 0; i < 5; i++)
    {
        fill(x + i, y + i, x + i + 1, y + i, c);
        fill(x + i, y + 9 - i, x + i + 1, y + 9 - i, c);
    }
}

//==============================================================================
//                                  Screen
//==============================================================================
static const UI_Button_t *s_rep; // button being held with auto-repeat
static int s_rep_n;

void UI_Begin(const char *title)
{
    s_rep = 0;
    s_rep_n = 0;
    LCD_BeginFrame();
    LCD_FillAll(UI_BG);
    fill(0, 0, UI_W - 1, UI_BAR_H - 1, UI_BAR);
    fill(0, UI_BAR_H, UI_W - 1, UI_BAR_H + 1, UI_ACC);
    // long titles: small font, so that they do not reach the bar buttons
    UI_TextC(FONT_GetStrPixelWidth(FONT_FRANBIG, title) > 290 ? FONT_FRAN : FONT_FRANBIG, 0, 0, UI_W, UI_BAR_H, title, UI_TXT);
}

void UI_End(void)
{
    LCD_EndFrame();
}

UI_Button_t UI_BarButton(int right, const char *label, uint8_t style)
{
    int w = FONT_GetStrPixelWidth(FONT_FRANBIG, label) + (right ? 28 : 24);
    UI_Button_t b = {.x = right ? UI_W - 6 - w : 6, .y = 4, .w = w, .h = 36, .label = label, .style = style, .flags = UI_F_CENTER};
    return b;
}

// Battery icon (24 x 12) with its left edge at x, top at y, and the voltage
// on its left, text in colour tc
void UI_BatteryAt(int x, int y, float volts, float percent, LCDColor bg, LCDColor tc)
{
    char txt[12];
    fill(x, y, x + 24, y + 12, UI_SUB);
    fill(x + 1, y + 1, x + 23, y + 11, bg);
    fill(x + 25, y + 4, x + 26, y + 8, UI_SUB);
    float fr = percent / 100.0f;
    if (fr < 0.0f)
        fr = 0.0f;
    if (fr > 1.0f)
        fr = 1.0f;
    LCDColor c = fr > 0.5f ? UI_GOOD : (fr > 0.25f ? UI_ACC : UI_WARN);
    fill(x + 2, y + 2, x + 2 + (int)(20.0f * fr), y + 10, c);
    snprintf(txt, sizeof(txt), "%.2fV", volts);
    UI_Text(FONT_FRAN, x - 8 - FONT_GetStrPixelWidth(FONT_FRAN, txt), y - 2, txt, tc);
}

void UI_Battery(float volts, float percent)
{
    fill(UI_W - 130, 6, UI_W - 8, 38, UI_BAR);
    if (volts <= 0.0f)
        return;
    UI_BatteryAt(UI_W - 40, 16, volts, percent, UI_BAR, UI_SUB);
}

//==============================================================================
//                                 Buttons
//==============================================================================
void UI_DrawButton(const UI_Button_t *b, int pressed)
{
    if (b->flags & (UI_F_HIDDEN | UI_F_OFF))
        return;

    LCDColor face = UI_TILE, edge = UI_EDGE, tc = UI_TXT, sc = UI_SUB;
    int ew = 1;
    if (pressed || b->style == UI_PRIMARY)
    {
        face = edge = UI_ACC;
        tc = sc = UI_ACC_TXT;
    }
    else
    {
        if (b->style == UI_SELECTED)
        {
            edge = UI_ACC;
            ew = 2;
        }
        else if (b->style == UI_DANGER)
            edge = UI_WARN;
        if (b->flags & UI_F_SUBWARN)
            sc = UI_WARN;
    }
    UI_Box(b->x, b->y, b->w, b->h, face, edge, ew);

    FONTS f = (b->flags & UI_F_SMALL) ? FONT_FRAN : FONT_FRANBIG;
    if (b->label && FONT_GetStrPixelWidth(f, b->label) > b->w - 2)
        f = FONT_FRAN; // does not fit
    int fh = FONT_GetHeight(f);
    int center = b->flags & UI_F_CENTER;
    if (b->label)
    {
        if (b->sub && !center && ((b->flags & UI_F_SUBNEXT) || fh + 18 > b->h - 4))
        { // subtitle on the label line: right after the label, or right aligned when the tile is too low for two lines
            UI_Text(f, b->x + 12, b->y + (b->h - fh) / 2, b->label, tc);
            const int sx = (b->flags & UI_F_SUBNEXT) ? b->x + 24 + FONT_GetStrPixelWidth(f, b->label)
                                                      : b->x + b->w - 30 - FONT_GetStrPixelWidth(FONT_FRAN, b->sub);
            UI_Text(FONT_FRAN, sx, b->y + (b->h - 16) / 2 + 2, b->sub, sc);
        }
        else if (b->sub)
        {
            int top = b->y + (b->h - fh - 18) / 2;
            if (center)
            {
                UI_TextC(f, b->x, top, b->w, fh, b->label, tc);
                UI_TextC(FONT_FRAN, b->x, top + fh + 2, b->w, 16, b->sub, sc);
            }
            else
            {
                UI_Text(f, b->x + 12, top, b->label, tc);
                UI_Text(FONT_FRAN, b->x + 12, top + fh + 2, b->sub, sc);
            }
        }
        else if (center)
            UI_TextC(f, b->x, b->y, b->w, b->h, b->label, tc);
        else
            UI_Text(f, b->x + 12, b->y + (b->h - fh) / 2, b->label, tc);
    }
    if (b->flags & UI_F_CHEVRON)
        chevron(b->x + b->w - 22, b->y + (b->h - 10) / 2, (pressed || b->style == UI_PRIMARY) ? UI_ACC_TXT : UI_SUB);
}

void UI_DrawButtons(const UI_Button_t *b, int n)
{
    for (int i = 0; i < n; i++)
        UI_DrawButton(&b[i], 0);
}

extern uint8_t AUDIO1; // BeepTimer.c: TIM2 interrupt drives the beeper pin

// The button sound: a click from the codec and the GPIO beeper (880 Hz, 20 ms)
void UI_Click(void)
{
    if (BeepOn1 != 1)
        return;
    SND_Play(SND_CLICK);
    UB_TIMER2_Init_FRQ(880);
    UB_TIMER2_Start();
    Sleep(20);
    UB_TIMER2_Stop();
    AUDIO1 = 0;
}

static void rep_release(void)
{
    if (s_rep)
    {
        UI_DrawButton(s_rep, 0);
        LCD_Present();
        s_rep = 0;
    }
    s_rep_n = 0;
}

int UI_FindButton(const UI_Button_t *b, int n, LCDPoint pt)
{
    for (int i = 0; i < n; i++)
    {
        const UI_Button_t *p = &b[i];
        if (!(p->flags & UI_F_OFF) && pt.x >= p->x && pt.x < p->x + p->w && pt.y >= p->y && pt.y < p->y + p->h)
            return i;
    }
    return -1;
}

// Short press feedback: the pressed look of the button and the click
static void flash(const UI_Button_t *p)
{
    UI_PressRect(p->x, p->y, p->w, p->h);
    LCD_Present();
    UI_Click();
    Sleep(60);
    UI_PressRect(p->x, p->y, p->w, p->h);
    LCD_Present();
}

int UI_HitHeld(const UI_Button_t *b, int n, LCDPoint pt)
{
    static const UI_Button_t *last;
    static uint32_t lastHit;
    const int i = UI_FindButton(b, n, pt);
    if (i < 0)
        return -1;
    const UI_Button_t *p = &b[i];
    if (p != last || HAL_GetTick() - lastHit > 800)
    { // a new tap, not the same button held
        last = p;
        flash(p);
    }
    lastHit = HAL_GetTick();
    return i;
}

int UI_HitTap(const UI_Button_t *b, void (*const *act)(void), int n)
{
    LCDPoint pt;
    if (!TOUCH_Poll(&pt))
        return -1;
    const int i = UI_FindButton(b, n, pt);
    if (i < 0)
        return -1;
    flash(&b[i]); // restored before the action, which may open another screen
    if (act && act[i])
        act[i]();
    Sleep(100);
    TOUCH_WaitRelease();
    return i;
}

void UI_SetLabel(UI_Button_t *b, const char *label)
{
    b->label = label;
    UI_DrawButton(b, 0);
}

int UI_HitTest(const UI_Button_t *b, int n)
{
    LCDPoint pt;
    if (!TOUCH_Poll(&pt))
    {
        rep_release();
        return -1;
    }

    int i;
    for (i = 0; i < n; i++)
    {
        const UI_Button_t *p = &b[i];
        if (p->flags & UI_F_OFF)
            continue;
        if (pt.x >= p->x && pt.x < p->x + p->w && pt.y >= p->y && pt.y < p->y + p->h)
            break;
    }
    if (i == n)
    {
        rep_release();
        return -1;
    }

    const UI_Button_t *p = &b[i];
    if (p->repeat)
    {
        if (s_rep == p)
        { // still held: slow at first, then fast
            Sleep(s_rep_n == 1 ? 400 : (s_rep_n < 6 ? 120 : p->repeat));
            if (!TOUCH_IsPressed())
            {
                rep_release();
                return -1;
            }
            s_rep_n++;
            return i;
        }
        rep_release();
        UI_Click();
        s_rep = p;
        s_rep_n = 1;
        UI_DrawButton(p, 1);
        LCD_Present();
        return i;
    }

    rep_release();
    UI_Click();
    UI_DrawButton(p, 1);
    LCD_Present();
    TOUCH_WaitRelease();
    UI_DrawButton(p, 0);
    LCD_Present();
    return i;
}

//==============================================================================
//                              Two-way switch
//==============================================================================
void UI_Segmented(int y, const char *label, const char *a, const char *b, int sel)
{
    int hw = SEG_W / 2;

    fill(UI_M, y, UI_W - 1 - UI_M, y + SEG_H - 1, UI_BG);
    UI_Text(FONT_FRANBIG, UI_M + 6, y + (SEG_H - (int)FONT_GetHeight(FONT_FRANBIG)) / 2, label, UI_TXT);
    UI_Box(SEG_X, y, SEG_W, SEG_H, UI_TILE, UI_EDGE, 1);
    for (int i = 0; i < 2; i++)
    {
        int xs = SEG_X + i * hw;
        int ww = i ? SEG_W - hw : hw;
        const char *t = i ? b : a;
        if (i == sel)
        {
            UI_Box(xs + 3, y + 3, ww - 6, SEG_H - 6, UI_ACC, UI_ACC, 1);
            UI_TextC(FONT_FRANBIG, xs, y, ww, SEG_H, t, UI_ACC_TXT);
        }
        else
            UI_TextC(FONT_FRANBIG, xs, y, ww, SEG_H, t, UI_SUB);
    }
}

UI_Button_t UI_SegButton(int y, int half)
{
    int hw = SEG_W / 2;
    UI_Button_t b = {.x = SEG_X + (half ? hw : 0), .y = y, .w = half ? SEG_W - hw : hw, .h = SEG_H, .flags = UI_F_HIDDEN};
    return b;
}

//==============================================================================
//             Buttons of the {left, top, right, bottom} touch areas
//==============================================================================
static UI_Button_t area(const int a[4])
{
    int b = a[BUTTON_BOTTOM] > UI_H ? UI_H : a[BUTTON_BOTTOM];
    UI_Button_t r = {.x = a[BUTTON_LEFT] + 2, .y = a[BUTTON_TOP] + 1, .w = a[BUTTON_RIGHT] - a[BUTTON_LEFT] - 4, .h = b - a[BUTTON_TOP] - 2, .flags = UI_F_CENTER};
    return r;
}

void UI_AreaButton(const int a[4], const char *label, uint8_t style)
{
    UI_Button_t b = area(a);
    b.label = label;
    b.style = style & ~UI_SMALL;
    if (style & UI_SMALL)
        b.flags |= UI_F_SMALL;
    UI_DrawButton(&b, 0);
}

int UI_AreaTouch(LCDPoint pt, const int areas[][4], int n)
{
    int i = GetTouchIndex(pt, areas, n);
    if (i >= 0)
    {
        UI_Button_t b = area(areas[i]);
        UI_PressRect(b.x, b.y, b.w, b.h);
        LCD_Present();
        Sleep(60);
        UI_PressRect(b.x, b.y, b.w, b.h);
        LCD_Present();
    }
    return i;
}

// Semi-transparent rectangle: every pixel moves towards c by alpha / 256
void UI_Shade(int x, int y, int w, int h, LCDColor c, int alpha)
{
    int x1 = x, y1 = y, x2 = x + w - 1, y2 = y + h - 1;
    if (x1 < 0)
        x1 = 0;
    if (y1 < 0)
        y1 = 0;
    if (x2 > UI_W - 1)
        x2 = UI_W - 1;
    if (y2 > UI_H - 1)
        y2 = UI_H - 1;
    if (x1 > x2 || y1 > y2)
        return;
    if (LCD_Get_Orientation())
    { // 180 degrees: physical rectangle
        int t = UI_W - 1 - x2;
        x2 = UI_W - 1 - x1;
        x1 = t;
        t = UI_H - 1 - y2;
        y2 = UI_H - 1 - y1;
        y1 = t;
    }
    const uint32_t a = (uint32_t)alpha, na = 256u - a;
    const uint32_t cr = ((c >> 16) & 0xFF) * a, cg = ((c >> 8) & 0xFF) * a, cb = (c & 0xFF) * a;
    uint32_t *fb = LCD_BeginRaw();
    for (int py = y1; py <= y2; py++)
    {
        uint32_t *p = fb + py * UI_W + x1;
        for (int px = x1; px <= x2; px++, p++)
        {
            const uint32_t v = *p;
            const uint32_t r = (((v >> 16) & 0xFF) * na + cr) >> 8;
            const uint32_t g = (((v >> 8) & 0xFF) * na + cg) >> 8;
            const uint32_t b = ((v & 0xFF) * na + cb) >> 8;
            *p = 0xFF000000u | (r << 16) | (g << 8) | b;
        }
    }
    LCD_EndRaw(x1, y1, x2, y2);
}
