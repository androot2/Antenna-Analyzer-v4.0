/*
 *   Common look of the menu screens, see ui.h
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "ui.h"
#include "touch.h"
#include "config.h"
#include "BeepTimer.h"
#include "sound.h"
#include "main.h"

static UI_Icon_t IconFor(const char *label);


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

//==============================================================================
//            Button face: rounded border, inner glow line, gradient
//==============================================================================
// Corner insets of concentric circles with radius 6 (border), 5 (glow line), 4 (face)
static const uint8_t r6[4] = {4, 2, 1, 1}, r5[4] = {3, 1, 1, 0}, r4[4] = {2, 1, 0, 0};

static LCDColor mix(LCDColor a, LCDColor b, int t, int n)
{
    if (n <= 0)
        return a;
    LCDColor c = 0xFF000000ul;
    for (int s = 0; s < 24; s += 8)
    {
        const int ca = (a >> s) & 0xFF, cb = (b >> s) & 0xFF;
        c |= (LCDColor)(ca + (cb - ca) * t / n) << s;
    }
    return c;
}

// Row j of a face n rows high, pressed: the gradient upside down. UI_PressRect recognises the face by these exact colours
static LCDColor grad(int j, int n, int pressed)
{
    return mix(UI_BTN_TOP, UI_BTN_BOT, pressed ? n - 1 - j : j, n - 1);
}

// Rounded rectangle with a solid colour (pressed < 0) or the face gradient
static void grect(int x, int y, int w, int h, const uint8_t *r, LCDColor c, int pressed)
{
    if (w <= 0 || h <= 0)
        return;
    for (int j = 0; j < h; j++)
    {
        const int e = j < h - 1 - j ? j : h - 1 - j;
        const int in = e < 4 ? r[e] : 0;
        fill(x + in, y + j, x + w - 1 - in, y + j, pressed < 0 ? c : grad(j, h, pressed));
    }
}

static void btn_face(int x, int y, int w, int h, LCDColor edge, LCDColor glow, int pressed)
{
    grect(x, y, w, h, r6, edge, -1);
    grect(x + 1, y + 1, w - 2, h - 2, r5, glow, -1);
    grect(x + 2, y + 2, w - 4, h - 4, r4, 0, pressed);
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
    const int y0 = y; // top of the button, before clipping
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
    { // gradient face (btn_face, rows y0+2 .. y0+h-3): swap every row with its pressed colour
        const int fy = y0 + 2, fn = h - 4, mid = (x + x2) / 2;
        const int py = LCD_Get_Orientation() ? UI_H - 1 - fy : fy, px = mid; // x, x2: already physical
        const uint32_t c0 = fb[py * UI_W + px];
        if (fn > 0 && (c0 == grad(0, fn, 0) || c0 == grad(0, fn, 1)))
        {
            for (int j = y; j <= y2; j++)
            {
                const int fj = (LCD_Get_Orientation() ? UI_H - 1 - j : j) - fy;
                if (fj < 0 || fj >= fn)
                    continue;
                const uint32_t a = grad(fj, fn, 0), b = grad(fj, fn, 1);
                uint32_t *p = fb + j * UI_W + x;
                for (int i = x; i <= x2; i++, p++)
                    if (*p == a)
                        *p = b;
                    else if (*p == b)
                        *p = a;
            }
            LCD_EndRaw(x, y, x2, y2);
            return;
        }
    }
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
    // with an icon only a narrow margin, so the title keeps its room
    int w = FONT_GetStrPixelWidth(FONT_FRANBIG, label) + (IconFor(label) ? UI_ICON + 5 + 12 : (right ? 28 : 24));
    UI_Button_t b = {.x = right ? UI_W - 6 - w : 6, .y = 4, .w = w, .h = 36, .label = label, .style = style, .flags = UI_F_CENTER | UI_F_BIG};
    return b;
}

// Battery icon (24 x 12) with its left edge at x, top at y
void UI_BatteryIcon(int x, int y, float percent, LCDColor bg)
{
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
}

// The icon with the voltage on its left, text in colour tc
void UI_BatteryAt(int x, int y, float volts, float percent, LCDColor bg, LCDColor tc)
{
    char txt[12];
    UI_BatteryIcon(x, y, percent, bg);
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
//                     Button icons (UI_ICON x UI_ICON at x, y)
//==============================================================================
static void ln2(int x, int y, int x0, int y0, int x1, int y1, LCDColor c)
{ // line 2 px thick
    LCD_Line(LCD_MakePoint(x + x0, y + y0), LCD_MakePoint(x + x1, y + y1), c);
    LCD_Line(LCD_MakePoint(x + x0, y + y0 + 1), LCD_MakePoint(x + x1, y + y1 + 1), c);
}
static void ring(int x, int y, int r, LCDColor c)
{ // circle 2 px thick around the icon centre
    LCD_Circle(LCD_MakePoint(x + 7, y + 7), r, c);
    LCD_Circle(LCD_MakePoint(x + 7, y + 7), r - 1, c);
}
void UI_IcoBack(int x, int y, LCDColor c)
{
    ln2(x, y, 1, 6, 13, 6, c);
    ln2(x, y, 1, 6, 6, 1, c);
    ln2(x, y, 1, 6, 6, 11, c);
}
void UI_IcoCancel(int x, int y, LCDColor c)
{
    ln2(x, y, 2, 1, 12, 11, c);
    ln2(x, y, 12, 1, 2, 11, c);
}
void UI_IcoOk(int x, int y, LCDColor c)
{
    ln2(x, y, 1, 6, 5, 10, c);
    ln2(x, y, 5, 10, 13, 1, c);
}
void UI_IcoSave(int x, int y, LCDColor c)
{ // floppy disk
    LCD_Rectangle(LCD_MakePoint(x + 1, y + 1), LCD_MakePoint(x + 13, y + 13), c);
    LCD_FillRect(LCD_MakePoint(x + 4, y + 1), LCD_MakePoint(x + 10, y + 4), c);
    LCD_Rectangle(LCD_MakePoint(x + 3, y + 8), LCD_MakePoint(x + 11, y + 13), c);
}
void UI_IcoMenu(int x, int y, LCDColor c)
{
    for (int k = 2; k <= 10; k += 4)
        LCD_FillRect(LCD_MakePoint(x + 1, y + k), LCD_MakePoint(x + 13, y + k + 1), c);
}
void UI_IcoGraph(int x, int y, LCDColor c)
{
    LCD_VLine(LCD_MakePoint(x + 1, y + 1), 13, c);
    LCD_HLine(LCD_MakePoint(x + 1, y + 13), 13, c);
    ln2(x, y, 3, 10, 7, 5, c);
    ln2(x, y, 7, 5, 9, 7, c);
    ln2(x, y, 9, 7, 13, 1, c);
}
void UI_IcoCard(int x, int y, LCDColor c)
{ // memory card
    LCD_Rectangle(LCD_MakePoint(x + 2, y + 1), LCD_MakePoint(x + 12, y + 13), c);
    LCD_FillRect(LCD_MakePoint(x + 4, y + 3), LCD_MakePoint(x + 10, y + 6), c);
    LCD_HLine(LCD_MakePoint(x + 4, y + 10), 7, c);
}
void UI_IcoWave(int x, int y, LCDColor c)
{
    static const int8_t s[8] = {7, 3, 2, 5, 9, 12, 11, 7}; // one period of a sine
    for (int k = 0; k < 7; k++)
        ln2(x, y, 2 * k, s[k] - 1, 2 * k + 2, s[k + 1] - 1, c);
}
void UI_IcoFreq(int x, int y, LCDColor c)
{
    ln2(x, y, 1, 6, 13, 6, c);
    ln2(x, y, 1, 6, 5, 2, c);
    ln2(x, y, 1, 6, 5, 10, c);
    ln2(x, y, 13, 6, 9, 2, c);
    ln2(x, y, 13, 6, 9, 10, c);
}
void UI_IcoSnap(int x, int y, LCDColor c)
{ // camera
    LCD_Rectangle(LCD_MakePoint(x + 1, y + 4), LCD_MakePoint(x + 13, y + 12), c);
    LCD_FillRect(LCD_MakePoint(x + 4, y + 2), LCD_MakePoint(x + 8, y + 3), c);
    LCD_Circle(LCD_MakePoint(x + 7, y + 8), 2, c);
}
void UI_IcoSliders(int x, int y, LCDColor c)
{
    static const int8_t knob[3] = {9, 4, 10};
    for (int k = 0; k < 3; k++)
    {
        LCD_HLine(LCD_MakePoint(x + 1, y + 2 + 5 * k), 13, c);
        LCD_FillRect(LCD_MakePoint(x + knob[k] - 1, y + 1 + 5 * k), LCD_MakePoint(x + knob[k] + 1, y + 3 + 5 * k), c);
    }
}
void UI_IcoPlay(int x, int y, LCDColor c)
{
    for (int i = 0; i <= 10; i++)
    {
        const int h = 6 - (i * 6) / 10;
        LCD_VLine(LCD_MakePoint(x + 3 + i, y + 7 - h), 2 * h + 1, c);
    }
}
void UI_IcoStop(int x, int y, LCDColor c)
{
    LCD_FillRect(LCD_MakePoint(x + 2, y + 2), LCD_MakePoint(x + 12, y + 12), c);
}
void UI_IcoAuto(int x, int y, LCDColor c)
{ // circular arrow
    LCD_DrawArc(x + 7, y + 7, 6, 60.f, 360.f, c);
    LCD_DrawArc(x + 7, y + 7, 5, 60.f, 360.f, c);
    ln2(x, y, 13, 7, 10, 3, c);
    ln2(x, y, 13, 7, 14, 2, c);
}
void UI_IcoTrash(int x, int y, LCDColor c)
{
    LCD_FillRect(LCD_MakePoint(x + 1, y + 2), LCD_MakePoint(x + 13, y + 3), c);
    LCD_FillRect(LCD_MakePoint(x + 5, y + 0), LCD_MakePoint(x + 9, y + 1), c);
    LCD_Rectangle(LCD_MakePoint(x + 3, y + 5), LCD_MakePoint(x + 11, y + 13), c);
    LCD_VLine(LCD_MakePoint(x + 6, y + 7), 5, c);
    LCD_VLine(LCD_MakePoint(x + 8, y + 7), 5, c);
}
void UI_IcoMute(int x, int y, LCDColor c)
{ // speaker, crossed out
    LCD_FillRect(LCD_MakePoint(x + 1, y + 5), LCD_MakePoint(x + 3, y + 9), c);
    for (int i = 0; i <= 4; i++)
        LCD_VLine(LCD_MakePoint(x + 4 + i, y + 5 - i), 5 + 2 * i, c);
    LCD_Line(LCD_MakePoint(x + 10, y + 5), LCD_MakePoint(x + 14, y + 9), c);
    LCD_Line(LCD_MakePoint(x + 14, y + 5), LCD_MakePoint(x + 10, y + 9), c);
}
static void lens(int x, int y, LCDColor c)
{
    LCD_Circle(LCD_MakePoint(x + 6, y + 6), 5, c);
    LCD_Circle(LCD_MakePoint(x + 6, y + 6), 4, c);
    ln2(x, y, 9, 9, 13, 13, c);
}
void UI_IcoZoomIn(int x, int y, LCDColor c)
{
    lens(x, y, c);
    LCD_HLine(LCD_MakePoint(x + 4, y + 6), 5, c);
    LCD_VLine(LCD_MakePoint(x + 6, y + 4), 5, c);
}
void UI_IcoZoomOut(int x, int y, LCDColor c)
{
    lens(x, y, c);
    LCD_HLine(LCD_MakePoint(x + 4, y + 6), 5, c);
}
void UI_IcoUp(int x, int y, LCDColor c)
{
    for (int i = 0; i <= 6; i++)
        LCD_HLine(LCD_MakePoint(x + 7 - i, y + 3 + i), 2 * i + 1, c);
}
void UI_IcoDown(int x, int y, LCDColor c)
{
    for (int i = 0; i <= 6; i++)
        LCD_HLine(LCD_MakePoint(x + 7 - i, y + 10 - i), 2 * i + 1, c);
}
void UI_IcoPrev(int x, int y, LCDColor c)
{
    ln2(x, y, 9, 1, 4, 6, c);
    ln2(x, y, 4, 6, 9, 11, c);
}
void UI_IcoNext(int x, int y, LCDColor c)
{
    ln2(x, y, 5, 1, 10, 6, c);
    ln2(x, y, 10, 6, 5, 11, c);
}
void UI_IcoTarget(int x, int y, LCDColor c)
{
    ring(x, y, 6, c);
    LCD_Circle(LCD_MakePoint(x + 7, y + 7), 3, c);
    LCD_FillRect(LCD_MakePoint(x + 6, y + 6), LCD_MakePoint(x + 8, y + 8), c);
}
void UI_IcoGear(int x, int y, LCDColor c)
{
    static const int8_t t[8][2] = {{7, 0}, {12, 2}, {14, 7}, {12, 12}, {7, 14}, {2, 12}, {0, 7}, {2, 2}};
    ring(x, y, 5, c);
    for (int k = 0; k < 8; k++) // teeth
        LCD_FillRect(LCD_MakePoint(x + t[k][0] - (t[k][0] > 7 ? 1 : 0), y + t[k][1] - (t[k][1] > 7 ? 1 : 0)),
                     LCD_MakePoint(x + t[k][0] + (t[k][0] < 7 ? 1 : 0), y + t[k][1] + (t[k][1] < 7 ? 1 : 0)), c);
}
void UI_IcoPower(int x, int y, LCDColor c)
{
    LCD_DrawArc(x + 7, y + 8, 6, 120.f, 60.f, c); // angles counter-clockwise from the right (90 = up): gap at the top
    LCD_DrawArc(x + 7, y + 8, 5, 120.f, 60.f, c);
    LCD_FillRect(LCD_MakePoint(x + 6, y + 0), LCD_MakePoint(x + 7, y + 7), c);
}
void UI_IcoEye(int x, int y, LCDColor c)
{
    LCD_Line(LCD_MakePoint(x + 0, y + 7), LCD_MakePoint(x + 7, y + 2), c);
    LCD_Line(LCD_MakePoint(x + 7, y + 2), LCD_MakePoint(x + 14, y + 7), c);
    LCD_Line(LCD_MakePoint(x + 14, y + 7), LCD_MakePoint(x + 7, y + 12), c);
    LCD_Line(LCD_MakePoint(x + 7, y + 12), LCD_MakePoint(x + 0, y + 7), c);
    LCD_FillCircle(LCD_MakePoint(x + 7, y + 7), 2, c);
}
void UI_IcoSwap(int x, int y, LCDColor c)
{
    ln2(x, y, 1, 3, 13, 3, c);
    ln2(x, y, 13, 3, 10, 0, c);
    ln2(x, y, 1, 10, 13, 10, c);
    ln2(x, y, 1, 10, 4, 13, c);
}

// Icon of a button by its label (any case); 0: text only
static UI_Icon_t IconFor(const char *label)
{
    static const struct
    {
        const char *label;
        UI_Icon_t icon;
    } map[] = {
        {"EXIT", UI_IcoBack}, {"BACK", UI_IcoBack}, {"CANCEL", UI_IcoCancel}, {"OK", UI_IcoOk},
        {"SAVE", UI_IcoSave}, {"SAVE BMP", UI_IcoSave}, {"SNAP", UI_IcoSnap}, {"FREQ", UI_IcoFreq}, {"SCAN", UI_IcoPlay},
        {"STOP", UI_IcoStop}, {"STOP TX", UI_IcoStop}, {"AUTO", UI_IcoAuto}, {"MENU", UI_IcoMenu},
        {"DELETE", UI_IcoTrash}, {"CLEAR", UI_IcoTrash}, {"DEL", UI_IcoTrash}, {"MUTE", UI_IcoMute},
        {"ZOOM +", UI_IcoZoomIn}, {"ZOOM -", UI_IcoZoomOut}, {"UP", UI_IcoUp}, {"DOWN", UI_IcoDown},
        {"PREV", UI_IcoPrev}, {"NEXT", UI_IcoNext}, {"CAL", UI_IcoTarget}, {"CONFIG", UI_IcoGear},
        {"GROUPS", UI_IcoGear}, {"POWER", UI_IcoPower}, {"GRAPH", UI_IcoGraph}, {"SCALE", UI_IcoGraph},
        {"SHOW", UI_IcoEye}, {"MODE", UI_IcoSwap}, {"TYPE", UI_IcoWave},
    };
    if (!label)
        return 0;
    for (unsigned i = 0; i < sizeof map / sizeof *map; i++)
        if (strcasecmp(label, map[i].label) == 0)
            return map[i].icon;
    if (strncasecmp(label, "Calibrate", 9) == 0 || strncasecmp(label, "Start HW cal", 12) == 0)
        return UI_IcoTarget;
    return 0;
}

//==============================================================================
//                                 Buttons
//==============================================================================
void UI_DrawButton(const UI_Button_t *b, int pressed)
{
    if (b->flags & (UI_F_HIDDEN | UI_F_OFF))
        return;

    LCDColor tc = UI_TXT, ic = UI_BTN_ICO, sc = (b->flags & UI_F_SUBWARN) ? UI_WARN : UI_SUB;
    if (b->style == UI_PRIMARY)
    {
        tc = ic = sc = UI_ACC_TXT;
        grect(b->x, b->y, b->w, b->h, r6, UI_ACC, -1); // solid: UI_PressRect swaps UI_ACC <-> UI_TILE
    }
    else
    { // gradient look; the pressed face keeps the border, text and icon colours
        LCDColor e = UI_BTN_EDGE, g = UI_BTN_GLOW;
        if (b->style == UI_SELECTED)
        {
            e = tc = ic = UI_ACC;
            g = UI_SEL_GLOW;
        }
        else if (b->style == UI_DANGER)
            e = UI_WARN;
        btn_face(b->x, b->y, b->w, b->h, e, g, pressed != 0);
    }

    FONTS f = (b->flags & UI_F_SMALL) ? FONT_FRAN : FONT_FRANBIG;
    if ((b->flags & UI_F_CENTER) && !(b->flags & UI_F_BIG) && !b->sub && b->label && b->label[0] && b->label[1])
        f = FONT_FRAN; // one look for all buttons: small labels
    if (b->label && FONT_GetStrPixelWidth(f, b->label) > b->w - 2)
        f = FONT_FRAN; // does not fit
    int fh = FONT_GetHeight(f);
    int center = b->flags & UI_F_CENTER;
    UI_Icon_t icon = b->icon ? b->icon : IconFor(b->label);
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
                const int fw = FONT_GetStrPixelWidth(f, b->label);
                UI_Text(f, b->x + (fw > b->w - 24 ? (b->w - fw) / 2 : 12), top, b->label, tc); // long label: centred, off the border
                UI_Text(FONT_FRAN, b->x + 12, top + fh + 2, b->sub, sc);
            }
        }
        else if (center && icon && UI_ICON + 5 + FONT_GetStrPixelWidth(f, b->label) <= b->w - 8)
        { // icon left of the label, if both fit
            const int x = UI_IconLabelX(b, f);
            icon(x - UI_ICON - 5, b->y + (b->h - UI_ICON) / 2, ic);
            UI_Text(f, x, b->y + (b->h - fh) / 2, b->label, tc);
        }
        else if (center)
            UI_TextC(f, b->x, b->y, b->w, b->h, b->label, tc);
        else
            UI_Text(f, b->x + 12, b->y + (b->h - fh) / 2, b->label, tc);
    }
    if (b->flags & UI_F_CHEVRON)
        chevron(b->x + b->w - 22, b->y + (b->h - 10) / 2, b->style == UI_PRIMARY ? UI_ACC_TXT : UI_SUB);
}

int UI_IconLabelX(const UI_Button_t *b, FONTS f)
{
    return b->x + (b->w + UI_ICON + 5 - FONT_GetStrPixelWidth(f, b->label)) / 2;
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
void UI_Flash(const UI_Button_t *p)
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
        UI_Flash(p);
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
    UI_Flash(&b[i]); // restored before the action, which may open another screen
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
    UI_DrawButton(p, 1);
    LCD_Present();
    const uint32_t t0 = HAL_GetTick();
    UI_Click();
    TOUCH_WaitRelease();
    const uint32_t held = HAL_GetTick() - t0;
    if (held < 80)
        Sleep(80 - held); // a short tap: the pressed look stays visible (as UI_Flash)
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
        UI_PressLook(b.x, b.y, b.w, b.h);
    }
    return i;
}

void UI_PressLook(int x, int y, int w, int h)
{
    UI_PressRect(x, y, w, h);
    LCD_Present();
    Sleep(80); // as UI_Flash: 60 ms + the 20 ms click
    UI_PressRect(x, y, w, h);
    LCD_Present();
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
