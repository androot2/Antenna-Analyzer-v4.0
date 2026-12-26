/*
 *   (c) Yury Kuchura
 *   kuchura@gmail.com
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

//Alphanumeric keyboard window implementation

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "LCD.h"
#include "touch.h"
#include "font.h"
#include "keyboard.h"
#include "ui.h"
#include "main.h"


static char txtbuf[33];
static uint32_t maxlen;
static uint32_t curPos; // 0 ... strlen(txtbuf), the latter appends

// 4 rows of 10 keys
#define KEYW 42
#define KEYH 40
#define KGAP 4
#define KX(col) (12 + (col) * (KEYW + KGAP))
#define KY(row) (96 + (row) * (KEYH + KGAP))

#define TXT_Y 50 // text field
#define TXT_H 40

static const char keychars[] = "1234567890QWERTYUIOPASDFGHJKL_ZXCVBNM";
#define NCHARS (sizeof(keychars) - 1)

enum
{
    K_CANCEL = NCHARS,
    K_OK,
    K_LEFT,
    K_RIGHT,
    K_BACK,
    K_COUNT
};

static void ShowText(void)
{
    char str[40], d[2] = {0, 0};
    const uint32_t len = strlen(txtbuf);
    FONTS f = FONT_GetStrPixelWidth(FONT_FRANBIG, txtbuf) + 2 * len > 376 ? FONT_FRAN : FONT_FRANBIG;
    int x = KX(0) + 12;
    const int y = TXT_Y + (TXT_H - (int)FONT_GetHeight(f)) / 2 - 1;

    LCD_BeginFrame();
    UI_Card(KX(0), TXT_Y, KX(9) + KEYW - KX(0), TXT_H, 0);
    for (uint32_t i = 0; i <= len; i++)
    {
        d[0] = (i < len) ? txtbuf[i] : ' ';
        int w = FONT_GetStrPixelWidth(f, d);
        if (w < 8)
            w = 8;
        if (i < len)
            UI_Text(f, x, y, d, i == curPos ? UI_ACC : UI_TXT);
        if (i == curPos)
            LCD_FillRect(LCD_MakePoint(x, TXT_Y + TXT_H - 6), LCD_MakePoint(x + w - 1, TXT_Y + TXT_H - 4), UI_ACC);
        x += w + 2;
    }
    snprintf(str, sizeof str, "%u / %u", (unsigned)len, (unsigned)maxlen);
    UI_Text(FONT_FRAN, KX(9) + KEYW - 10 - FONT_GetStrPixelWidth(FONT_FRAN, str), TXT_Y + 12, str, UI_SUB);
    LCD_EndFrame();
}

static void TypeChar(char ch)
{
    if (curPos >= maxlen)
        return;
    txtbuf[curPos++] = ch; //overwrite, or append at the end (the buffer is zero filled)
}

static void Backspace(void)
{
    if (curPos == 0)
        return;
    curPos--;
    memmove(&txtbuf[curPos], &txtbuf[curPos + 1], sizeof txtbuf - curPos - 1);
}

uint32_t KeyboardWindow(char *buffer, uint32_t max_len, const char *header_text)
{
    UI_Button_t k[K_COUNT];
    char labels[NCHARS][2];
    uint32_t changed = 0;

    // e.g. Save_Snap calls us inside a frame: without this every key showed one step late
    const uint32_t frame = LCD_FrameSuspend();
    LCD_Push(); //Store current LCD bitmap

    maxlen = (max_len > sizeof txtbuf - 1) ? sizeof txtbuf - 1 : max_len;
    memset(txtbuf, 0, sizeof txtbuf);
    strncpy(txtbuf, buffer, maxlen);
    for (int i = (int)strlen(txtbuf) - 1; i >= 0 && txtbuf[i] == ' '; i--)
        txtbuf[i] = 0; // some callers pad the buffer with blanks
    curPos = 0;

    for (int i = 0; i < (int)NCHARS; i++)
    {
        labels[i][0] = keychars[i];
        labels[i][1] = 0;
        k[i] = (UI_Button_t){.x = KX(i % 10), .y = KY(i / 10), .w = KEYW, .h = KEYH, .label = labels[i], .flags = UI_F_CENTER};
    }
    k[K_CANCEL] = UI_BarButton(0, "CANCEL", UI_NORMAL);
    k[K_OK] = UI_BarButton(1, "OK", UI_PRIMARY);
    k[K_LEFT] = (UI_Button_t){.x = KX(7), .y = KY(3), .w = KEYW, .h = KEYH, .label = "<", .flags = UI_F_CENTER, .repeat = 60};
    k[K_RIGHT] = (UI_Button_t){.x = KX(8), .y = KY(3), .w = KEYW, .h = KEYH, .label = ">", .flags = UI_F_CENTER, .repeat = 60};
    k[K_BACK] = (UI_Button_t){.x = KX(9), .y = KY(3), .w = KEYW, .h = KEYH, .label = "DEL", .flags = UI_F_CENTER | UI_F_SMALL, .repeat = 60};

    TOUCH_WaitRelease();
    UI_Begin(header_text);
    UI_DrawButtons(k, K_COUNT);
    ShowText();
    UI_End();

    for (;;)
    {
        int i = UI_HitTest(k, K_COUNT);
        if (i == K_CANCEL)
            break;
        if (i == K_OK)
        {
            if (txtbuf[0] != 0)
            {
                strcpy(buffer, txtbuf);
                changed = strlen(txtbuf);
                break;
            }
        }
        else if (i >= 0)
        {
            if (i == K_LEFT)
            {
                if (curPos > 0)
                    curPos--;
            }
            else if (i == K_RIGHT)
            {
                if (curPos < strlen(txtbuf))
                    curPos++;
            }
            else if (i == K_BACK)
                Backspace();
            else
                TypeChar(keychars[i]);
            ShowText();
        }
        Sleep(10);
    }

    while (TOUCH_IsPressed())
        Sleep(0);
    LCD_FrameResume(frame); // before the restore: the caller's hidden drawing stays hidden
    LCD_Pop(); //Restore last saved LCD bitmap
    return changed;
}
