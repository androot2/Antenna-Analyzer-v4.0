/*
 *   (c) Yury Kuchura
 *   kuchura@gmail.com
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

//Numeric keypad window implementation
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "LCD.h"
#include "touch.h"
#include "font.h"
#include "num_keypad.h"
#include "ui.h"
#include "mainwnd.h"


static uint32_t kbdRqExit = 0;
static char txtbuf[12];
static int8_t CurPos;
static int8_t max_len;
static uint32_t digit;
static uint32_t value;
static uint32_t save;
static uint32_t rest;
static uint32_t minvalue;
static uint32_t maxvalue;
static uint32_t result;
static uint32_t edited = 0;

// Keys: 3 x 4 grid at the right, value card at the left
#define KEYW 62
#define KEYH 48
#define KGAP 6
#define KX0 (UI_W - UI_M - 3 * KEYW - 2 * KGAP)
#define KY(r) (UI_TOP + (r) * (KEYH + KGAP))
#define VCARD_W 250
#define VCARD_H 70

static uint8_t testValue(void);

static void Show_value(uint8_t col)
{
    if (max_len > 4)
        sprintf(txtbuf, "%08u", (unsigned int)value); // date
    else
        sprintf(txtbuf, "%04u", (unsigned int)value); // time
    LCDColor color = (col != 0 || value < minvalue || value > maxvalue) ? UI_WARN : UI_TXT;

    LCD_BeginFrame();
    UI_Card(UI_M, UI_TOP, VCARD_W, VCARD_H, 0);
    int n = (int)strlen(txtbuf);
    int cur = max_len - CurPos; // index of the cursor digit from the left
    int x = UI_M + 16;
    char d[2] = {0, 0};
    for (int i = 0; i < n; i++)
    {
        d[0] = txtbuf[i];
        int w = FONT_GetStrPixelWidth(FONT_FRANBIG, d);
        UI_Text(FONT_FRANBIG, x, UI_TOP + 14, d, i == cur ? UI_ACC : color);
        if (i == cur)
            LCD_FillRect(LCD_MakePoint(x + 1, UI_TOP + 52), LCD_MakePoint(x + w, UI_TOP + 54), UI_ACC);
        x += w + 4;
        if ((n == 8 && (i == 3 || i == 5)) || (n == 4 && i == 1))
            x += 8; // YYYY MM DD, HH MM
    }
    LCD_EndFrame();
}

static uint8_t testValue(void)
{
    int dd, mm, yyyy, hh, mi;
    char txt[5];

    if (value == 0)
        return 100; // no date
    if ((value < minvalue) || (value > maxvalue))
        return 7;
    if (max_len > 4)
    {                                                 //test , if guilty date
        sprintf(txtbuf, "%08u", (unsigned int)value); // date
        dd = atoi(&txtbuf[6]);
        if ((dd == 0) || (dd > 31))
            return 1;                // day false
        strncpy(txt, &txtbuf[4], 2); // test month 0..12
        txt[2] = 0;
        mm = atoi(txt);
        if ((mm == 0) || (mm > 12))
            return 2;                // month false
        strncpy(txt, &txtbuf[4], 4); // test month 0..12
        txt[4] = 0;
        yyyy = atoi(txt);
        if (mm == 2)
        {
            if ((yyyy % 4 == 0) && (yyyy % 100 != 0))
            {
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
    }
    else
    { // test of time
        sprintf(txtbuf, "%04u", (unsigned int)value);
        strncpy(txt, &txtbuf[0], 2); //hour
        txt[2] = 0;
        hh = atoi(txt);
        if (hh > 23)
            return 7; // hour
        mi = atoi(&txtbuf[2]);
        if (mi > 59)
            return 8; // minute
    }
    return 0;
}

static void KeybHitDigit(uint32_t dgt)
{
    uint32_t k;

    save = value;
    digit = dgt;
    k = (uint32_t)pow(10.0, CurPos);
    rest = value % (k);
    value = ((value / (10 * k)) * 10 + digit) * k + rest;
    if (CurPos > 0)
        CurPos--;
    if (testValue() != 0)
        Show_value(1); // red colour, if out of range
    else
        Show_value(0);
}

static void KeybHitLeftCb(void)
{
    if (CurPos < max_len)
        CurPos += 1;
    Show_value(0);
    edited = 1;
}

static void KeybHitRightCb(void)
{
    if (CurPos > 0)
        CurPos -= 1;
    Show_value(0);
    edited = 1;
}

static void KeybHitOKCb(void)
{
    long val;
    char *ptr;

    val = strtoul(&txtbuf[0], &ptr, 10);
    result = (uint32_t)val;
    value = result;
    if (testValue() == 0)
    {
        kbdRqExit = 1; // return
        Show_value(0);
    }
    else
        Show_value(1); //red, no return
}

static void KeybHitCancelCb(void)
{
    result = 0;
    kbdRqExit = 1;
    if (max_len > 4)
        NoDate = 1; // cancel suppresses date/ time
}

static const char *const keytxt[12] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "<", "0", ">"};

uint32_t NumKeypad(uint32_t initial, uint32_t min_value, uint32_t max_value, const char *header_text)
{
    UI_Button_t kb[14];
    char str[48];

    kbdRqExit = 0;
    minvalue = min_value;
    maxvalue = max_value;
    value = initial;
    edited = 0;

    CurPos = 0;
    if (initial > 2359)
        sprintf(txtbuf, "%08u", (unsigned int)value);
    else
        sprintf(txtbuf, "%04u", (unsigned int)value);
    max_len = strlen(txtbuf) - 1;

    kb[0] = UI_BarButton(0, "Cancel", UI_NORMAL);
    kb[1] = UI_BarButton(1, "OK", UI_PRIMARY);
    for (int i = 0; i < 12; i++)
        kb[2 + i] = (UI_Button_t){.x = KX0 + (i % 3) * (KEYW + KGAP), .y = KY(i / 3), .w = KEYW, .h = KEYH,
                                  .label = keytxt[i], .flags = UI_F_CENTER};

    TOUCH_WaitRelease();
    UI_Begin(header_text);
    UI_DrawButtons(kb, 14);
    if (max_len > 4)
    {
        UI_Text(FONT_FRAN, UI_M + 4, UI_TOP + 80, "Format  YYYY MM DD", UI_SUB);
        sprintf(str, "Range  %04u %02u %02u ... %04u %02u %02u",
                (unsigned)(min_value / 10000), (unsigned)(min_value / 100 % 100), (unsigned)(min_value % 100),
                (unsigned)(max_value / 10000), (unsigned)(max_value / 100 % 100), (unsigned)(max_value % 100));
    }
    else
    {
        UI_Text(FONT_FRAN, UI_M + 4, UI_TOP + 80, max_value == 2359 ? "Format  HH MM" : "Format  4 digits", UI_SUB);
        sprintf(str, "Range  %04u ... %04u", (unsigned)min_value, (unsigned)max_value);
    }
    UI_Text(FONT_FRAN, UI_M + 4, UI_TOP + 98, str, UI_SUB);
    UI_Text(FONT_FRAN, UI_M + 4, UI_TOP + 128, "Type the digits, < > move the cursor", UI_SUB);
    UI_End();
    Show_value(0);

    for (;;)
    {
        int i = UI_HitTest(kb, 14);
        if (i == 0)
            KeybHitCancelCb();
        else if (i == 1)
            KeybHitOKCb();
        else if (i == 2 + 9)
            KeybHitLeftCb();
        else if (i == 2 + 11)
            KeybHitRightCb();
        else if (i >= 2)
            KeybHitDigit((uint32_t)(keytxt[i - 2][0] - '0'));
        if (kbdRqExit)
            break;
        Sleep(10);
    }

    while (TOUCH_IsPressed())
    {
        Sleep(0);
    }

    return result;
}
