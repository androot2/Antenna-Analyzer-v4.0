#include "touch.h"
#include "stm32746g_discovery_ts.h"
#include "stm32746g_discovery_lcd.h"
#include "lcd.h"
#include "config.h"
#include "net.h"

void TOUCH_Init(void)
{
    BSP_TS_Init(FT5336_MAX_WIDTH, FT5336_MAX_HEIGHT);
}

void TOUCH_KeepAwake(void)
{
    extern volatile uint32_t autosleep_timer;
    autosleep_timer = CFG_GetParam(CFG_PARAM_LOWPWR_TIME);
}

static uint32_t wakeup_touch(void)
{
    TOUCH_KeepAwake();
    if (LCD_IsOff())
    {
        BSP_LCD_DisplayOn();
        TS_StateTypeDef ts = {0};
        do
        {
            BSP_TS_GetState(&ts);
        } while (ts.touchDetected);
        return 1;
    }
    return 0;
}

//------------------------------------------------------------------------------
// Virtual finger from the web screen view (httpview.c). A press is held for at
// least V_MIN_MS and V_MIN_POLLS reads, so a quick click is still seen by
// windows that poll slowly or debounce,
// and is dropped after V_TIMEOUT_MS without news (connection lost); the page
// repeats a held press every second.
#define V_MIN_MS 150
#define V_MIN_POLLS 3
#define V_TIMEOUT_MS 2500
static volatile uint8_t s_vDown, s_vRelease, s_vIgnore, s_vSeen;
static volatile int16_t s_vx, s_vy;
static volatile uint32_t s_vDownT, s_vT;

void TOUCH_SetVirtual(int down, int x, int y)
{
    uint32_t now = HAL_GetTick();
    if (down)
    {
        if (!s_vDown && !s_vIgnore)
        {
            TOUCH_KeepAwake();
            if (LCD_IsOff())
            { // this press only wakes the display up
                BSP_LCD_DisplayOn();
                s_vIgnore = 1;
                return;
            }
            s_vDownT = now;
            s_vSeen = 0;
        }
        if (s_vIgnore)
            return;
        s_vx = (int16_t)x;
        s_vy = (int16_t)y;
        s_vT = now;
        s_vRelease = 0;
        s_vDown = 1;
    }
    else
    {
        s_vIgnore = 0;
        if (s_vDown)
            s_vRelease = 1;
    }
}

// The virtual finger, if it is down. Serves the network meanwhile, so the
// release can arrive while a window waits for it.
static int virtual_touch(LCDPoint *p)
{
    if (!s_vDown)
        return 0;
    NET_Poll();
    uint32_t now = HAL_GetTick();
    if ((s_vRelease && now - s_vDownT >= V_MIN_MS && s_vSeen >= V_MIN_POLLS) || (!s_vRelease && now - s_vT > V_TIMEOUT_MS))
    {
        s_vDown = 0;
        s_vRelease = 0;
        return 0;
    }
    if (s_vSeen < 255)
        s_vSeen++;
    if (p)
    {
        p->x = s_vx;
        p->y = s_vy;
    }
    return 1;
}

uint8_t TOUCH_Poll(LCDPoint *pCoord)
{
    TS_StateTypeDef ts = {0};
    BSP_TS_GetState(&ts);
    if (ts.touchDetected)
    {
        if (wakeup_touch())
            return 0;

        if (LCD_Get_Orientation() == 1)
        {
            pCoord->x = 479 - ts.touchX[0];
            pCoord->y = 271 - ts.touchY[0];
        }
        else
        {
            pCoord->x = ts.touchX[0];
            pCoord->y = ts.touchY[0];
        }
        return 1;
    }
    return (uint8_t)virtual_touch(pCoord);
}

uint8_t TOUCH_IsPressed(void)
{
    TS_StateTypeDef ts = {0};
    BSP_TS_GetState(&ts);
    if (ts.touchDetected)
    {
        if (wakeup_touch())
            return 0;
        return 1;
    }
    return (uint8_t)virtual_touch(NULL);
}

// Wait until the screen (and the virtual finger of the web view) is released
void TOUCH_WaitRelease(void)
{
    while (TOUCH_IsPressed())
        ;
}

//KD8CEC
int GetTouchIndex(LCDPoint pt1, const int checkButtons[][4], int checkCount)
{
    // #define TOUCH_TOP_MARGIN 5
#define TOUCH_TOP_MARGIN 0

    for (int i = 0; i < checkCount; i++)
    {
        if (pt1.x >= checkButtons[i][BUTTON_LEFT] && pt1.x <= checkButtons[i][BUTTON_RIGHT] &&
            pt1.y + TOUCH_TOP_MARGIN >= checkButtons[i][BUTTON_TOP] && pt1.y <= checkButtons[i][BUTTON_BOTTOM])
        {

            return i;
        }
    }
    return -1;
}

