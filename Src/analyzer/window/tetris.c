/*
 *   Tetris, played with the analyzer held upright (portrait, 272 x 480).
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 *
 *   The display is landscape (480 x 272): every portrait rectangle is turned
 *   into a landscape one (see PORTRAIT_CW) and so are the touch points.
 *   The fonts of the firmware draw only horizontally, so the few texts are
 *   drawn with a 5 x 7 font made of rectangles.
 *
 *   Rules: 10 x 20 board, 7-bag randomizer, simple wall kicks, a new level
 *   every 10 lines, score 40/100/300/1200 x level, +1 per soft drop row and
 *   +2 per hard drop row. The best score is kept in /aa/tetris.dat.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "stm32f7xx_hal.h"
#include "LCD.h"
#include "touch.h"
#include "ui.h"
#include "config.h"
#include "ff.h"
#include "tetris.h"
#include "net.h"


//==============================================================================
//                                 Portrait drawing
//==============================================================================
// 1: hold the analyzer turned clockwise (the left edge of the screen on top),
// 0: turned counter-clockwise (the right edge on top)
#define PORTRAIT_CW 1

#define PW 272 // portrait width
#define PH 480 // portrait height

// Fill a portrait rectangle
static void pfill(int x, int y, int w, int h, LCDColor c)
{
    if (w <= 0 || h <= 0)
        return;
#if PORTRAIT_CW
    LCD_FillRect(LCD_MakePoint(y, PW - x - w), LCD_MakePoint(y + h - 1, PW - 1 - x), c);
#else
    LCD_FillRect(LCD_MakePoint(PH - y - h, x), LCD_MakePoint(PH - 1 - y, x + w - 1), c);
#endif
}

// Touch point (landscape) -> portrait
static void ptouch(LCDPoint pt, int *x, int *y)
{
#if PORTRAIT_CW
    *x = PW - 1 - pt.y;
    *y = pt.x;
#else
    *x = pt.y;
    *y = PH - 1 - pt.x;
#endif
}

static void pframe(int x, int y, int w, int h, int t, LCDColor c)
{
    pfill(x, y, w, t, c);
    pfill(x, y + h - t, w, t, c);
    pfill(x, y, t, h, c);
    pfill(x + w - t, y, t, h, c);
}

//==============================================================================
//                                 5 x 7 font
//==============================================================================
// Columns, bit 0 at the top
static const char s_chars[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ<>-:!";
static const uint8_t s_font[][5] = {
    {0x3E, 0x51, 0x49, 0x45, 0x3E}, {0x00, 0x42, 0x7F, 0x40, 0x00}, {0x42, 0x61, 0x51, 0x49, 0x46}, {0x21, 0x41, 0x45, 0x4B, 0x31}, {0x18, 0x14, 0x12, 0x7F, 0x10}, {0x27, 0x45, 0x45, 0x45, 0x39}, {0x3C, 0x4A, 0x49, 0x49, 0x30}, {0x01, 0x71, 0x09, 0x05, 0x03}, {0x36, 0x49, 0x49, 0x49, 0x36}, {0x06, 0x49, 0x49, 0x29, 0x1E},
    {0x7E, 0x11, 0x11, 0x11, 0x7E}, {0x7F, 0x49, 0x49, 0x49, 0x36}, {0x3E, 0x41, 0x41, 0x41, 0x22}, {0x7F, 0x41, 0x41, 0x22, 0x1C}, {0x7F, 0x49, 0x49, 0x49, 0x41}, {0x7F, 0x09, 0x09, 0x09, 0x01}, {0x3E, 0x41, 0x49, 0x49, 0x7A}, {0x7F, 0x08, 0x08, 0x08, 0x7F}, {0x00, 0x41, 0x7F, 0x41, 0x00}, {0x20, 0x40, 0x41, 0x3F, 0x01}, {0x7F, 0x08, 0x14, 0x22, 0x41}, {0x7F, 0x40, 0x40, 0x40, 0x40}, {0x7F, 0x02, 0x0C, 0x02, 0x7F}, {0x7F, 0x04, 0x08, 0x10, 0x7F}, {0x3E, 0x41, 0x41, 0x41, 0x3E}, {0x7F, 0x09, 0x09, 0x09, 0x06}, {0x3E, 0x41, 0x51, 0x21, 0x5E}, {0x7F, 0x09, 0x19, 0x29, 0x46}, {0x46, 0x49, 0x49, 0x49, 0x31}, {0x01, 0x01, 0x7F, 0x01, 0x01}, {0x3F, 0x40, 0x40, 0x40, 0x3F}, {0x1F, 0x20, 0x40, 0x20, 0x1F}, {0x3F, 0x40, 0x38, 0x40, 0x3F}, {0x63, 0x14, 0x08, 0x14, 0x63}, {0x07, 0x08, 0x70, 0x08, 0x07}, {0x61, 0x51, 0x49, 0x45, 0x43},
    {0x08, 0x14, 0x22, 0x41, 0x00}, {0x00, 0x41, 0x22, 0x14, 0x08}, {0x08, 0x08, 0x08, 0x08, 0x08}, {0x00, 0x36, 0x36, 0x00, 0x00}, {0x00, 0x00, 0x5F, 0x00, 0x00},
};

static int ptext_w(const char *s, int sc)
{
    int n = strlen(s);
    return n ? n * 6 * sc - sc : 0;
}

static void ptext(int x, int y, const char *s, int sc, LCDColor c)
{
    for (; *s; s++, x += 6 * sc)
    {
        const char *p = strchr(s_chars, *s);
        if (*s == ' ' || !p)
            continue;
        const uint8_t *g = s_font[p - s_chars];
        for (int col = 0; col < 5; col++)
            for (int row = 0; row < 7; row++)
                if (g[col] & (1 << row))
                    pfill(x + col * sc, y + row * sc, sc, sc, c);
    }
}

// Centred in a box
static void ptextc(int x, int y, int w, int h, const char *s, int sc, LCDColor c)
{
    ptext(x + (w - ptext_w(s, sc)) / 2, y + (h - 7 * sc) / 2, s, sc, c);
}

//==============================================================================
//                                 Layout
//==============================================================================
#define COLS 10
#define ROWS 20
#define CELL 18
#define BX 8 // board, portrait
#define BY 8
#define PX 194 // side panel
#define PNW 72

enum
{
    K_LEFT,
    K_ROT,
    K_RIGHT,
    K_DOWN,
    K_DROP,
    K_PAUSE,
    K_EXIT,
    K_COUNT
};

static const struct
{
    int16_t x, y, w, h;
    const char *label;
    uint8_t sc;
} s_keys[K_COUNT] = {
    [K_LEFT] = {8, 378, 82, 46, "<", 4},
    [K_ROT] = {95, 378, 82, 46, "ROT", 3},
    [K_RIGHT] = {182, 378, 82, 46, ">", 4},
    [K_DOWN] = {8, 430, 124, 44, "DOWN", 3},
    [K_DROP] = {140, 430, 124, 44, "DROP", 3},
    [K_PAUSE] = {PX, 294, PNW, 34, "PAUSE", 2},
    [K_EXIT] = {PX, 334, PNW, 34, "EXIT", 2},
};

//==============================================================================
//                                 Game state
//==============================================================================
// 4 x 4 shapes, bit 15 = top left, row by row; 4 rotations, clockwise
static const uint16_t s_shape[7][4] = {
    {0x0F00, 0x2222, 0x00F0, 0x4444}, // I
    {0x44C0, 0x8E00, 0x6440, 0x0E20}, // J
    {0x4460, 0x0E80, 0xC440, 0x2E00}, // L
    {0xCC00, 0xCC00, 0xCC00, 0xCC00}, // O
    {0x06C0, 0x8C40, 0x6C00, 0x4620}, // S
    {0x0E40, 0x4C40, 0x4E00, 0x4640}, // T
    {0x0C60, 0x4C80, 0xC600, 0x2640}, // Z
};

// Rotation a piece appears in: lying flat, like in the usual game
static const uint8_t s_spawn_rot[7] = {0, 1, 3, 0, 0, 2, 0};

// Bounding box of a shape, cells
static void shape_box(uint16_t m, int *x0, int *y0, int *w, int *h)
{
    int minx = 4, maxx = -1, miny = 4, maxy = -1;
    for (int i = 0; i < 16; i++)
        if (m & (0x8000 >> i))
        {
            int x = i & 3, y = i >> 2;
            minx = x < minx ? x : minx;
            maxx = x > maxx ? x : maxx;
            miny = y < miny ? y : miny;
            maxy = y > maxy ? y : maxy;
        }
    *x0 = minx;
    *y0 = miny;
    *w = maxx - minx + 1;
    *h = maxy - miny + 1;
}

static const uint8_t s_rgb[7][3] = {
    {0, 200, 220}, {50, 100, 235}, {240, 140, 20}, {240, 210, 30}, {60, 200, 70}, {170, 70, 210}, {225, 50, 50}};

static uint8_t s_board[ROWS][COLS]; // 0 empty, else piece + 1
static int s_piece, s_rot, s_x, s_y, s_next;
static uint8_t s_bag[7];
static int s_bag_n;
static uint32_t s_rnd;
static uint32_t s_score, s_lines, s_level, s_best;
static int s_over, s_paused;

static LCDColor shade(int p, int k) // k: 0 face, 1 light, 2 dark
{
    int r = s_rgb[p][0], g = s_rgb[p][1], b = s_rgb[p][2];
    if (k == 1)
        r = r + 70 > 255 ? 255 : r + 70, g = g + 70 > 255 ? 255 : g + 70, b = b + 70 > 255 ? 255 : b + 70;
    else if (k == 2)
        r = r * 55 / 100, g = g * 55 / 100, b = b * 55 / 100;
    return LCD_RGB(r, g, b);
}

static uint32_t rnd(void)
{ // xorshift32
    s_rnd ^= s_rnd << 13;
    s_rnd ^= s_rnd >> 17;
    s_rnd ^= s_rnd << 5;
    return s_rnd;
}

static int next_from_bag(void)
{
    if (s_bag_n == 0)
    {
        for (int i = 0; i < 7; i++)
            s_bag[i] = i;
        for (int i = 6; i > 0; i--)
        {
            int j = rnd() % (i + 1);
            uint8_t t = s_bag[i];
            s_bag[i] = s_bag[j];
            s_bag[j] = t;
        }
        s_bag_n = 7;
    }
    return s_bag[--s_bag_n];
}

static int collides(int p, int r, int x, int y)
{
    uint16_t m = s_shape[p][r];
    for (int i = 0; i < 16; i++)
    {
        if (!(m & (0x8000 >> i)))
            continue;
        int bx = x + (i & 3), by = y + (i >> 2);
        if (bx < 0 || bx >= COLS || by >= ROWS)
            return 1;
        if (by >= 0 && s_board[by][bx])
            return 1;
    }
    return 0;
}

static int spawn(void)
{
    s_piece = s_next;
    s_next = next_from_bag();
    int x0, y0, w, h;
    s_rot = s_spawn_rot[s_piece];
    shape_box(s_shape[s_piece][s_rot], &x0, &y0, &w, &h);
    s_x = (COLS - w) / 2 - x0;
    s_y = -y0; // the top row of the piece on the top row of the board
    return !collides(s_piece, s_rot, s_x, s_y);
}

static uint32_t fall_ms(void)
{
    static const uint16_t t[] = {800, 717, 633, 550, 467, 383, 300, 217, 133, 100, 83, 83, 83, 67, 67, 67, 50};
    uint32_t i = s_level - 1;
    return t[i < sizeof(t) / sizeof(t[0]) ? i : sizeof(t) / sizeof(t[0]) - 1];
}

//==============================================================================
//                                 High score
//==============================================================================
static void best_load(void)
{
    char path[48];
    FIL f = {0};
    UINT br = 0;
    s_best = 0;
    sprintf(path, "%s/tetris.dat", g_aa_dir);
    if (f_open(&f, path, FA_READ) == FR_OK)
    {
        if (f_read(&f, &s_best, sizeof(s_best), &br) != FR_OK || br != sizeof(s_best))
            s_best = 0;
        f_close(&f);
    }
}

static void best_save(void)
{
    char path[48];
    FIL f = {0};
    UINT bw = 0;
    sprintf(path, "%s/tetris.dat", g_aa_dir);
    f_mkdir(g_aa_dir);
    if (f_open(&f, path, FA_CREATE_ALWAYS | FA_WRITE) == FR_OK)
    {
        f_write(&f, &s_best, sizeof(s_best), &bw);
        f_close(&f);
    } // a missing SD card only means the best score is not kept
}

//==============================================================================
//                                 Drawing
//==============================================================================
static void draw_cell(int x, int y, int size, int p)
{
    pfill(x, y, size, size, shade(p, 0));
    pfill(x, y, size, 2, shade(p, 1));
    pfill(x, y, 2, size, shade(p, 1));
    pfill(x, y + size - 2, size, 2, shade(p, 2));
    pfill(x + size - 2, y, 2, size, shade(p, 2));
}

static void draw_shape(int p, int r, int x0, int y0, int size, int ghost)
{
    uint16_t m = s_shape[p][r];
    for (int i = 0; i < 16; i++)
    {
        if (!(m & (0x8000 >> i)))
            continue;
        int x = x0 + (i & 3) * size, y = y0 + (i >> 2) * size;
        if (y < BY && size == CELL)
            continue; // above the board
        if (ghost)
            pframe(x + 1, y + 1, size - 2, size - 2, 1, shade(p, 2));
        else
            draw_cell(x, y, size, p);
    }
}

static void draw_board(void)
{
    pfill(BX, BY, COLS * CELL, ROWS * CELL, UI_BAR);
    for (int c = 1; c < COLS; c++) // faint grid
        pfill(BX + c * CELL, BY, 1, ROWS * CELL, LCD_RGB(32, 36, 44));
    for (int r = 1; r < ROWS; r++)
        pfill(BX, BY + r * CELL, COLS * CELL, 1, LCD_RGB(32, 36, 44));
    for (int r = 0; r < ROWS; r++)
        for (int c = 0; c < COLS; c++)
            if (s_board[r][c])
                draw_cell(BX + c * CELL, BY + r * CELL, CELL, s_board[r][c] - 1);

    if (!s_over)
    {
        int gy = s_y;
        while (!collides(s_piece, s_rot, s_x, gy + 1))
            gy++;
        if (gy != s_y)
            draw_shape(s_piece, s_rot, BX + s_x * CELL, BY + gy * CELL, CELL, 1);
        draw_shape(s_piece, s_rot, BX + s_x * CELL, BY + s_y * CELL, CELL, 0);
    }

    const char *msg = s_over ? "GAME OVER" : (s_paused ? "PAUSED" : 0);
    if (msg)
    {
        pfill(BX + 10, BY + 130, COLS * CELL - 20, 100, UI_BG);
        pframe(BX + 10, BY + 130, COLS * CELL - 20, 100, 2, UI_ACC);
        ptextc(BX, BY + 140, COLS * CELL, 40, msg, s_over ? 2 : 3, s_over ? UI_WARN : UI_ACC);
        ptextc(BX, BY + 182, COLS * CELL, 30, s_over ? "DROP: NEW GAME" : "PAUSE: GO ON", 1, UI_SUB);
    }
}

static void draw_value(int y, const char *label, uint32_t v, LCDColor c)
{
    char s[12];
    sprintf(s, "%lu", (unsigned long)v);
    pfill(PX, y, PNW, 36, UI_BG);
    ptext(PX + 2, y, label, 2, UI_SUB);
    int sc = ptext_w(s, 2) <= PNW ? 2 : 1;
    ptext(PX + PNW - ptext_w(s, sc), y + 20, s, sc, c);
}

static void draw_panel(void)
{
    pfill(PX, 8, PNW, 20, UI_BG);
    ptext(PX + 2, 8, "NEXT", 2, UI_SUB);
    pfill(PX, 28, PNW, 60, UI_BAR);
    pframe(PX, 28, PNW, 60, 1, UI_EDGE);
    int x0, y0, w, h; // centre the next piece in its box
    const int r = s_spawn_rot[s_next];
    shape_box(s_shape[s_next][r], &x0, &y0, &w, &h);
    draw_shape(s_next, r, PX + (PNW - w * 14) / 2 - x0 * 14, 28 + (60 - h * 14) / 2 - y0 * 14, 14, 0);

    draw_value(98, "SCORE", s_score, UI_TXT);
    draw_value(146, "LINES", s_lines, UI_TXT);
    draw_value(194, "LEVEL", s_level, UI_TXT);
    draw_value(242, "BEST", s_best, UI_ACC);
}

static void draw_key(int k, int pressed)
{
    const LCDColor face = pressed ? UI_ACC : UI_TILE;
    const LCDColor txt = pressed ? UI_ACC_TXT : UI_TXT;
    pfill(s_keys[k].x, s_keys[k].y, s_keys[k].w, s_keys[k].h, face);
    pframe(s_keys[k].x, s_keys[k].y, s_keys[k].w, s_keys[k].h, 1, pressed ? UI_ACC : UI_EDGE);
    const char *label = (k == K_PAUSE && (s_paused || s_over)) ? (s_over ? "NEW" : "GO") : s_keys[k].label;
    ptextc(s_keys[k].x, s_keys[k].y, s_keys[k].w, s_keys[k].h, label, s_keys[k].sc, txt);
}

static void draw_all(void)
{
    LCD_BeginFrame();
    LCD_FillAll(UI_BG);
    pframe(BX - 3, BY - 3, COLS * CELL + 6, ROWS * CELL + 6, 2, UI_EDGE);
    draw_board();
    draw_panel();
    for (int k = 0; k < K_COUNT; k++)
        draw_key(k, 0);
    LCD_EndFrame();
}

//==============================================================================
//                                 Game
//==============================================================================
static void new_game(void)
{
    memset(s_board, 0, sizeof(s_board));
    s_score = s_lines = 0;
    s_level = 1;
    s_over = s_paused = 0;
    s_bag_n = 0;
    s_next = next_from_bag();
    spawn();
}

static void game_over(void)
{
    s_over = 1;
    if (s_score > s_best)
    {
        s_best = s_score;
        best_save();
    }
    TRACK_Beep(1);
}

// Fix the piece, clear full rows, take the next piece
static void lock_piece(void)
{
    uint16_t m = s_shape[s_piece][s_rot];
    for (int i = 0; i < 16; i++)
    {
        if (!(m & (0x8000 >> i)))
            continue;
        int bx = s_x + (i & 3), by = s_y + (i >> 2);
        if (by < 0)
        { // locked above the board
            game_over();
            return;
        }
        s_board[by][bx] = s_piece + 1;
    }

    int full[4], n = 0;
    for (int r = 0; r < ROWS; r++)
    {
        int c = 0;
        while (c < COLS && s_board[r][c])
            c++;
        if (c == COLS && n < 4)
            full[n++] = r;
    }
    if (n)
    { // flash the rows, then remove them
        LCD_BeginFrame();
        draw_board();
        for (int i = 0; i < n; i++)
            pfill(BX, BY + full[i] * CELL, COLS * CELL, CELL, LCD_RGB(240, 240, 240));
        LCD_EndFrame();
        TRACK_Beep(1);
        HAL_Delay(120);
        for (int i = 0; i < n; i++)
        {
            memmove(s_board[1], s_board[0], sizeof(s_board[0]) * full[i]);
            memset(s_board[0], 0, sizeof(s_board[0]));
        }
        static const uint16_t pts[5] = {0, 40, 100, 300, 1200};
        s_score += pts[n] * s_level;
        s_lines += n;
        s_level = s_lines / 10 + 1;
    }
    if (!spawn())
        game_over();
}

static int try_move(int dx, int dy)
{
    if (collides(s_piece, s_rot, s_x + dx, s_y + dy))
        return 0;
    s_x += dx;
    s_y += dy;
    return 1;
}

static void rotate(void)
{
    static const int8_t kick[][2] = {{0, 0}, {-1, 0}, {1, 0}, {-2, 0}, {2, 0}, {0, -1}};
    int r = (s_rot + 1) & 3;
    for (unsigned i = 0; i < sizeof(kick) / sizeof(kick[0]); i++)
        if (!collides(s_piece, r, s_x + kick[i][0], s_y + kick[i][1]))
        {
            s_rot = r;
            s_x += kick[i][0];
            s_y += kick[i][1];
            return;
        }
}

static int key_at(int x, int y)
{
    for (int k = 0; k < K_COUNT; k++)
        if (x >= s_keys[k].x && x < s_keys[k].x + s_keys[k].w && y >= s_keys[k].y && y < s_keys[k].y + s_keys[k].h)
            return k;
    return -1;
}

void TETRIS_Proc(void)
{
    TOUCH_WaitRelease();
    s_rnd = HAL_GetTick() * 2654435761u + 1u;
    best_load();
    new_game();
    HTTPV_SetView(1); // the web page shows the game upright
    draw_all();

    int held = -1;
    uint32_t t_rep = 0, t_fall = HAL_GetTick();
    uint32_t score_shown = s_score, lines_shown = s_lines, next_shown = s_next;

    for (;;)
    {
        const uint32_t now = HAL_GetTick();
        int board_dirty = 0;

        // touch: LEFT, RIGHT and DOWN repeat while held
        LCDPoint pt;
        int k = -1;
        if (TOUCH_Poll(&pt))
        {
            int x, y;
            ptouch(pt, &x, &y);
            k = key_at(x, y);
            TOUCH_KeepAwake();
        }
        else
        { // keyboard in the web screen view: works like the touch keys
            uint8_t wk = HTTPV_Keys();
            if (wk)
            {
                k = (wk & HTTPV_KEY_SPACE) ? K_ROT : (wk & HTTPV_KEY_UP) ? K_DROP : (wk & HTTPV_KEY_P) ? K_PAUSE
                    : (wk & HTTPV_KEY_LEFT) ? K_LEFT : (wk & HTTPV_KEY_RIGHT) ? K_RIGHT : K_DOWN;
                TOUCH_KeepAwake();
            }
        }
        int act = -1;
        if (k != held)
        {
            if (held >= 0)
                draw_key(held, 0);
            held = k;
            if (k >= 0)
            {
                draw_key(k, 1);
                act = k;
                t_rep = now + 170;
            }
        }
        else if (k >= 0 && (k == K_LEFT || k == K_RIGHT || k == K_DOWN) && (int32_t)(now - t_rep) >= 0)
        {
            act = k;
            t_rep = now + (k == K_DOWN ? 35 : 60);
        }

        if (act == K_EXIT)
            break;
        if (act == K_PAUSE)
        {
            if (s_over)
                new_game();
            else
                s_paused = !s_paused;
            t_fall = now;
            board_dirty = 1;
            draw_key(K_PAUSE, 1);
        }
        else if (act >= 0 && s_over && act == K_DROP)
        {
            new_game();
            t_fall = now;
            board_dirty = 1;
            draw_key(K_PAUSE, 0);
        }
        else if (act >= 0 && !s_over && !s_paused)
        {
            switch (act)
            {
            case K_LEFT:
                board_dirty = try_move(-1, 0);
                break;
            case K_RIGHT:
                board_dirty = try_move(1, 0);
                break;
            case K_ROT:
                rotate();
                board_dirty = 1;
                break;
            case K_DOWN:
                if (try_move(0, 1))
                    s_score += 1;
                else
                    lock_piece();
                t_fall = now;
                board_dirty = 1;
                break;
            case K_DROP:
            {
                int n = 0;
                while (try_move(0, 1))
                    n++;
                s_score += 2 * n;
                lock_piece();
                t_fall = now;
                board_dirty = 1;
                break;
            }
            }
            if (s_over)
                draw_key(K_PAUSE, 0);
        }

        // gravity
        if (!s_over && !s_paused && now - t_fall >= fall_ms())
        {
            t_fall = now;
            if (!try_move(0, 1))
            {
                lock_piece();
                if (s_over)
                    draw_key(K_PAUSE, 0);
            }
            board_dirty = 1;
        }

        if (board_dirty)
        {
            LCD_BeginFrame();
            draw_board();
            if (s_score != score_shown || s_lines != lines_shown || (uint32_t)s_next != next_shown)
            {
                draw_panel();
                score_shown = s_score;
                lines_shown = s_lines;
                next_shown = s_next;
            }
            LCD_EndFrame();
        }
        NET_Poll(); // web screen view (HAL_Delay does not poll)
        HAL_Delay(5);
    }
    HTTPV_SetView(0);

    if (s_score > s_best)
    {
        s_best = s_score;
        best_save();
    }
    TOUCH_WaitRelease();
    TOUCH_KeepAwake();
}
