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
// Buttons (UI_DrawButton): blue of the logo, a vertical gradient face, orange when active
#define UI_BTN_EDGE LCD_RGB(36, 128, 214)
#define UI_BTN_GLOW LCD_RGB(20, 58, 98)   // inner line of the border
#define UI_BTN_ICO LCD_RGB(84, 196, 255)
#define UI_BTN_TOP LCD_RGB(50, 84, 124)   // face gradient, top... (strong: the panel has narrow viewing angles)
#define UI_BTN_BOT LCD_RGB(6, 12, 22)     // ...bottom
#define UI_SEL_GLOW LCD_RGB(96, 62, 8)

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
#define UI_F_BIG 0x80     // centred label in FONT_FRANBIG (title bar); other centred labels of more than
                          // one character are in FONT_FRAN, single keys (digits, letters, < > + -) stay big

typedef void (*UI_Icon_t)(int x, int y, LCDColor c);

typedef struct
{
    int16_t x, y, w, h;
    const char *label;
    const char *sub; // second line in FONT_FRAN, may be 0
    uint8_t style;   // UI_NORMAL / UI_PRIMARY / UI_SELECTED
    uint8_t flags;   // UI_F_*
    uint16_t repeat; // 0: act on release; else auto-repeat, fast period in ms
    UI_Icon_t icon; // UI_ICON x UI_ICON icon left of a centred label, may be 0
} UI_Button_t;

#define UI_ICON 14
/// x of the label of a centred button with an icon (for marks drawn after the label)
int UI_IconLabelX(const UI_Button_t *b, FONTS f);
/// Icons. Centred buttons get one by their label (EXIT, SAVE, SNAP ... see IconFor in ui.c)
/// when icon and label fit; .icon overrides it.
void UI_IcoBack(int x, int y, LCDColor c);
void UI_IcoCancel(int x, int y, LCDColor c);
void UI_IcoOk(int x, int y, LCDColor c);
void UI_IcoSave(int x, int y, LCDColor c);
void UI_IcoMenu(int x, int y, LCDColor c);
void UI_IcoGraph(int x, int y, LCDColor c);
void UI_IcoCard(int x, int y, LCDColor c);
void UI_IcoWave(int x, int y, LCDColor c);
void UI_IcoFreq(int x, int y, LCDColor c);
void UI_IcoSnap(int x, int y, LCDColor c);
void UI_IcoSliders(int x, int y, LCDColor c);
void UI_IcoPlay(int x, int y, LCDColor c);
void UI_IcoStop(int x, int y, LCDColor c);
void UI_IcoAuto(int x, int y, LCDColor c);
void UI_IcoTrash(int x, int y, LCDColor c);
void UI_IcoMute(int x, int y, LCDColor c);
void UI_IcoZoomIn(int x, int y, LCDColor c);
void UI_IcoZoomOut(int x, int y, LCDColor c);
void UI_IcoUp(int x, int y, LCDColor c);
void UI_IcoDown(int x, int y, LCDColor c);
void UI_IcoPrev(int x, int y, LCDColor c);
void UI_IcoNext(int x, int y, LCDColor c);
void UI_IcoTarget(int x, int y, LCDColor c);
void UI_IcoGear(int x, int y, LCDColor c);
void UI_IcoPower(int x, int y, LCDColor c);
void UI_IcoEye(int x, int y, LCDColor c);
void UI_IcoSwap(int x, int y, LCDColor c);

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
void UI_PressLook(int x, int y, int w, int h); // pressed look for 80 ms, no click
void UI_Flash(const UI_Button_t *b); // pressed look, click, released look (a tap handled outside UI_HitTap)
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
/// Only the battery icon (24 x 12) at x, y
void UI_BatteryIcon(int x, int y, float percent, LCDColor bg);

#endif
