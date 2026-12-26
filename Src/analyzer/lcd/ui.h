/*
 *   Common look of the menu screens: palette, geometry, buttons with a
 *   pressed state, title bar, cards and two-way switches.
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

#ifndef UI_H_
#define UI_H_

#include <stdint.h>
#include "LCD.h"
#include "font.h"

// ---- Palette (menus are always dark) ---------------------------------------
#define UI_BG LCD_RGB(14, 17, 22)
#define UI_BAR LCD_RGB(24, 30, 40)
#define UI_TILE LCD_RGB(34, 42, 56)
#define UI_EDGE LCD_RGB(60, 72, 92)
#define UI_TXT LCD_RGB(235, 238, 242)
#define UI_TXT_DAY LCD_RGB(20, 20, 20)
#define UI_SUB LCD_RGB(140, 150, 165)
#define UI_ACC LCD_RGB(255, 176, 0)
#define UI_ACC_DAY LCD_RGB(180, 120, 0)
#define UI_ACC_TXT LCD_RGB(24, 18, 4)
#define UI_WARN LCD_RGB(235, 80, 64)
#define UI_GOOD LCD_RGB(80, 200, 110)

// ---- Geometry ----------------------------------------------------------------
#define UI_W 480
#define UI_H 272
#define UI_BAR_H 44 // title bar, then a 2 px accent line
#define UI_M 10     // outer margin
#define UI_G 8      // gap
#define UI_TOP 52   // first content line

// 3 x 3 tile grid
#define UI_TILE_W 148
#define UI_TILE_H 66
#define UI_TILE_X(col) (UI_M + (col) * (UI_TILE_W + UI_G))
#define UI_TILE_Y(row) (UI_TOP + (row) * (UI_TILE_H + 7))

// ---- Buttons -------------------------------------------------------------------
enum
{
    UI_NORMAL = 0, // tile face, thin border
    UI_PRIMARY,    // accent face (Save, OK)
    UI_SELECTED,   // tile face, accent border
    UI_DANGER,     // tile face, warning border (DELETE)
};

#define UI_F_CENTER 0x01  // centre the label (default: left aligned)
#define UI_F_SMALL 0x02   // label in FONT_FRAN instead of FONT_FRANBIG
#define UI_F_CHEVRON 0x04 // draw ">" at the right edge
#define UI_F_SUBWARN 0x08 // subtitle in the warning colour
#define UI_F_HIDDEN 0x10  // not drawn, only hit-tested
#define UI_F_OFF 0x20     // not drawn and not hit-tested
#define UI_F_SUBNEXT 0x40 // subtitle on the label line, right after the label

typedef struct
{
    int16_t x, y, w, h;
    const char *label;
    const char *sub; // second line in FONT_FRAN, may be 0
    uint8_t style;   // UI_NORMAL / UI_PRIMARY / UI_SELECTED
    uint8_t flags;   // UI_F_*
    uint16_t repeat; // 0: act on release; else auto-repeat, fast period in ms
} UI_Button_t;

/// Start a screen: clear, title bar with the title. Drawing is held back
/// (LCD_BeginFrame) until UI_End(), so the screen appears at once.
void UI_Begin(const char *title);
void UI_End(void);

/// Button in the title bar: left (right = 0) or right (right = 1)
UI_Button_t UI_BarButton(int right, const char *label, uint8_t style);

void UI_DrawButton(const UI_Button_t *b, int pressed);
void UI_DrawButtons(const UI_Button_t *b, int n);
/// The button click (codec and GPIO beeper), if the beeper is on
void UI_Click(void);
/// One click per touch: duration 1 also re-arms it (window/trackspectr.c)
void TRACK_Beep(int duration);

/// Poll the touch screen. Returns the index of the tapped button, or -1.
/// A normal button shows its pressed state until released, then the index
/// is returned. A button with .repeat returns at once and again while held
/// (slowly at first, then every .repeat ms).
int UI_HitTest(const UI_Button_t *b, int n);

/// Index of the button under pt, or -1 (no feedback)
int UI_FindButton(const UI_Button_t *b, int n, LCDPoint pt);

/// For screens that poll the touch themselves and act while a button is
/// held (frequency steps): the index of the button under pt, or -1. Does not
/// wait for the release. The first touch of a button flashes it and clicks;
/// the same button touched again within 800 ms (held) does not.
int UI_HitHeld(const UI_Button_t *b, int n, LCDPoint pt);

/// For screens that call their actions on a tap: the pressed look flashes,
/// the click sounds, act[i] runs (if act and act[i] are set), then the release
/// of the screen is awaited. Polls the touch itself. Returns i, or -1.
int UI_HitTap(const UI_Button_t *b, void (*const *act)(void), int n);

/// Change the label of a drawn button and draw it again
void UI_SetLabel(UI_Button_t *b, const char *label);

/// A button over a touch area x, y, w x h, drawn 1 px inside it (centred label)
#define UI_AREA_BTN(x0, y0, width, height, txt) \
    {.x = (x0) + 1, .y = (y0) + 1, .w = (width) - 2, .h = (height) - 2, .label = (txt), .flags = UI_F_CENTER}
/// A button at x, y whose right and bottom edges are x + width, y + height
#define UI_EDGE_BTN(x0, y0, width, height, txt) \
    {.x = (x0), .y = (y0), .w = (width) + 1, .h = (height) + 1, .label = (txt), .flags = UI_F_CENTER}

/// Rounded rectangle; with edge != face a border of width ew (1 or 2)
void UI_Box(int x, int y, int w, int h, LCDColor face, LCDColor edge, int ew);

/// Card: dark panel, accent border when selected
void UI_Card(int x, int y, int w, int h, int selected);

/// Transparent text, and text centred in a rectangle
void UI_Text(FONTS f, int x, int y, const char *txt, LCDColor c);
void UI_TextC(FONTS f, int x, int y, int w, int h, const char *txt, LCDColor c);

/// Two-way switch with a label on the left, sel = 0 or 1. Its two halves
/// can be hit-tested with UI_SegButton().
void UI_Segmented(int y, const char *label, const char *a, const char *b, int sel);
UI_Button_t UI_SegButton(int y, int half);

/// Outline only, for marking a button as active on top of what is drawn
void UI_Frame(int x, int y, int w, int h, LCDColor c);
/// Semi-transparent rectangle over what is drawn: colour c, alpha 0..256
void UI_Shade(int x, int y, int w, int h, LCDColor c, int alpha);

/// Press feedback of a drawn button: swaps the normal and the accent colours
/// inside the rectangle. A second call restores the picture exactly.
void UI_PressRect(int x, int y, int w, int h);

/// Button of a {left, top, right, bottom} touch area (see GetTouchIndex)
#define UI_SMALL 0x80 // may be added to the style: small font
void UI_AreaButton(const int a[4], const char *label, uint8_t style);

/// GetTouchIndex() with a short press feedback on the area that was hit
int UI_AreaTouch(LCDPoint pt, const int areas[][4], int n);

/// Message box in the middle of the screen ("Scanning...")
void UI_Toast(const char *txt, LCDColor c);

/// Battery indicator at the right of the title bar (nothing if volts <= 0)
void UI_Battery(float volts, float percent);
/// Battery icon at x, y (24 x 12) with the voltage to its left, on background bg
void UI_BatteryAt(int x, int y, float volts, float percent, LCDColor bg, LCDColor tc);

#endif
