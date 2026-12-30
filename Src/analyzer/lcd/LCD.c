/*
 *   (c) Yury Kuchura
 *   kuchura@gmail.com
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 *
 *   Refactored version: one coordinate transformation (orientation 0/180 deg)
 *   used by every primitive, consistent clipping, no per-pixel config reads.
 *
 *   Double buffering (page flipping):
 *    - two ARGB8888 frame buffers in SDRAM; LTDC layer 0 shows the "front"
 *      one, every drawing primitive writes to the hidden "back" one, so a
 *      half-drawn screen (cleared background, missing text...) is never seen
 *    - the buffers are swapped by changing the layer 0 address with a
 *      vertical-blanking reload: no tearing
 *    - what was drawn is tracked as dirty bands (16 lines each, with x range);
 *      after a flip only those regions are copied (DMA2D) to the new back
 *      buffer, so code that updates the screen incrementally keeps working
 *    - presenting:
 *        LCD_Present()            explicit, shown at the next vertical blank
 *        LCD_BeginFrame/EndFrame  atomic frame, never shown half-drawn
 *        automatic                from the LTDC line interrupt, when nothing
 *                                 was drawn for LCD_AUTO_QUIET_MS, or at the
 *                                 latest LCD_AUTO_MAX_LATENCY_MS after the
 *                                 first change; existing windows need no edits
 */

#include "LCD.h"
#include "stm32f7xx_hal.h"
#include "stm32f7xx.h"
#include "stm32746g_discovery.h"
#include "stm32746g_discovery_lcd.h"
#include "libnsbmp.h"
#include "crash.h"
#include <math.h>
#include <stdint.h>
#include "font.h"
#include "config.h"
#include "touch.h"

//==============================================================================
//                              Configuration
//==============================================================================
#define LCD_W 480
#define LCD_H 272
#define LCD_FB_SIZE (LCD_W * LCD_H * 4)

// 1: LCD_SetPixel / LCD_ReadPixel / LCD_InvertRect respect the orientation
//    (consistent with all other primitives).
// 0: old behaviour, these three work in physical coordinates (use this if
//    font.c or another module already rotates coordinates by itself).
#ifndef LCD_ROTATE_PIXEL_OPS
#define LCD_ROTATE_PIXEL_OPS 1
#endif

// 1: LCD_FillRect leaves out the last row (the old behaviour: height = y2 - y1)
// 0: both dimensions inclusive (width = x2 - x1 + 1, height = y2 - y1 + 1)
#ifndef LCD_FILLRECT_LEGACY_HEIGHT
#define LCD_FILLRECT_LEGACY_HEIGHT 0
#endif

// Automatic presentation: a frame is shown when nothing has been drawn for
// LCD_AUTO_QUIET_MS (the drawing burst is over), but not later than
// LCD_AUTO_MAX_LATENCY_MS after the first undisplayed change.
#ifndef LCD_AUTO_QUIET_MS
#define LCD_AUTO_QUIET_MS 4
#endif
#ifndef LCD_AUTO_MAX_LATENCY_MS
#define LCD_AUTO_MAX_LATENCY_MS 100
#endif

// The LTDC line interrupt fires this many lines before the end of the active
// area, so a flip requested there completes at the vertical blank right after.
#define LCD_LINE_IRQ_LEAD 8

// Fills up to this many pixels are written by the CPU (a DMA2D transfer has a
// larger set-up cost than a few stores).
#define LCD_CPU_FILL_MAX 48

// Dirty tracking granularity
#define BAND_SHIFT 4
#define BAND_H (1 << BAND_SHIFT)
#define NBANDS ((LCD_H + BAND_H - 1) / BAND_H)

#define LCD_PI_F 3.14159265358979f

// LTDC handle is a global in the ST BSP (stm32746g_discovery_lcd.c)
extern LTDC_HandleTypeDef hLtdcHandler;


#define barrier() __asm volatile("" ::: "memory")

//==============================================================================
//                         Frame buffers / presentation state
//==============================================================================
typedef struct
{
    int16_t x1[NBANDS]; // x1 > x2: band is clean
    int16_t x2[NBANDS];
} DIRTY_t;

static DIRTY_t s_bands[2];
static DIRTY_t *volatile s_dirtyBands = &s_bands[0]; // drawn since the last flip
static DIRTY_t *volatile s_copyBands = &s_bands[1];  // to copy after the last flip

static volatile uint32_t s_front = LCD_FB_START_ADDRESS;               // displayed
static volatile uint32_t s_back = LCD_FB_START_ADDRESS + LCD_FB_SIZE;  // drawn into
static volatile uint32_t s_busy;        // >0: a primitive is writing, do not flip
static volatile uint32_t s_frameLock;   // >0: inside BeginFrame/EndFrame
static volatile uint8_t s_dirty;        // something drawn since the last flip
static volatile uint8_t s_copyPending;  // flip issued, copy-back not done yet
static volatile uint32_t s_dirtySince;  // tick of the first undisplayed change
static volatile uint32_t s_lastDraw;    // tick of the last drawing primitive
static uint8_t s_initialized;
static volatile uint32_t s_flips;      // number of buffer swaps (web screen view)

static void bands_clear(DIRTY_t *d)
{
    for (int i = 0; i < NBANDS; i++)
    {
        d->x1[i] = LCD_W;
        d->x2[i] = -1;
    }
}

//==============================================================================
//                                  DMA2D
//==============================================================================
#define DMA2D_MODE_M2M 0x00000000ul
#define DMA2D_MODE_R2M 0x00030000ul

// Wait for the running transfer (aborted after 50 ms: DMA2D never hangs us)
void LCD_DMA2D_Wait(void)
{
    uint32_t t0 = HAL_GetTick();
    while (DMA2D->CR & DMA2D_CR_START)
    {
        if (HAL_GetTick() - t0 > 50)
        {
            DMA2D->CR |= DMA2D_CR_ABORT;
            break;
        }
    }
    DMA2D->IFCR = 0x3F; // clear all flags
}

static void dma2d_start(void)
{
    __DSB(); // CPU writes must land before DMA2D reads them
    DMA2D->CR |= DMA2D_CR_START;
}

static void dma2d_run(void)
{
    dma2d_start();
    LCD_DMA2D_Wait();
}

// Fill w x h pixels at addr (ARGB8888, line pitch LCD_W)
static void dma2d_fill(uint32_t addr, int w, int h, uint32_t color)
{
    DMA2D->CR = DMA2D_MODE_R2M;
    DMA2D->OPFCCR = 0; // ARGB8888
    DMA2D->OCOLR = color;
    DMA2D->OMAR = addr;
    DMA2D->OOR = LCD_W - w;
    DMA2D->NLR = ((uint32_t)w << 16) | (uint32_t)h;
    dma2d_run();
}

// Set up a memory to memory transfer of w x h pixels (pitches in pixels)
static void dma2d_setup(uint32_t mode, uint32_t outFormat, uint32_t src, uint32_t dst, int w, int h, int srcPitch, int dstPitch)
{
    DMA2D->CR = mode;
    DMA2D->FGPFCCR = 0; // ARGB8888
    DMA2D->OPFCCR = outFormat;
    DMA2D->FGMAR = src;
    DMA2D->FGOR = srcPitch - w;
    DMA2D->OMAR = dst;
    DMA2D->OOR = dstPitch - w;
    DMA2D->NLR = ((uint32_t)w << 16) | (uint32_t)h;
}

// Copy w x h pixels, both buffers with the given pitches
static void dma2d_copy(uint32_t src, uint32_t dst, int w, int h, int srcPitch, int dstPitch)
{
    dma2d_setup(DMA2D_MODE_M2M, 0, src, dst, w, h, srcPitch, dstPitch);
    dma2d_run();
}

void LCD_DMA2D_CopyStart(const uint32_t *src, uint32_t *dst, int w, int h, int srcPitch, int dstPitch)
{
    LCD_DMA2D_Wait(); // the previous transfer
    dma2d_setup(DMA2D_MODE_M2M, 0, (uint32_t)src, (uint32_t)dst, w, h, srcPitch, dstPitch);
    dma2d_start();
}

void LCD_DMA2D_ToRGB565(const uint32_t *src, uint16_t *dst, int n)
{
    LCD_DMA2D_Wait();
    dma2d_setup(DMA2D_CR_MODE_0 /* M2M with PFC */, 2 /* RGB565 */, (uint32_t)src, (uint32_t)dst, n, 1, n, n);
    dma2d_run();
    // the CPU must not read stale cached data of dst (whole 32-byte lines)
    uint32_t a = (uint32_t)dst & ~31u, e = ((uint32_t)(dst + n) + 31u) & ~31u;
    SCB_InvalidateDCache_by_Addr((uint32_t *)a, (int32_t)(e - a));
}

//==============================================================================
//                         Flip / synchronisation
//==============================================================================
static inline int ltdc_enabled(void)
{
    return (LTDC->GCR & LTDC_GCR_LTDCEN) != 0;
}

// Swap the buffers. Called with s_busy != 0 (main) or from the LTDC ISR when
// s_busy == 0, so the dirty bands are never modified concurrently.
static void flip(void)
{
    __DSB(); // all frame buffer writes completed

    uint32_t t = s_front;
    s_front = s_back;
    s_back = t;

    LTDC_Layer1->CFBAR = s_front; // LTDC_Layer1 is layer index 0
    hLtdcHandler.LayerCfg[0].FBStartAdress = s_front; // HAL reconfiguration keeps it
    LTDC->SRCR = ltdc_enabled() ? LTDC_SRCR_VBR : LTDC_SRCR_IMR;

    DIRTY_t *d = s_dirtyBands;
    s_dirtyBands = s_copyBands;
    s_copyBands = d;
    bands_clear(s_dirtyBands);

    s_dirty = 0;
    s_copyPending = 1;
    s_flips++;
}

// Wait until the issued flip is really on screen
static void wait_reload(void)
{
    uint32_t t0 = HAL_GetTick();
    while (LTDC->SRCR & (LTDC_SRCR_VBR | LTDC_SRCR_IMR))
    {
        // LTDC stopped (display off) or no vsync: apply immediately
        if (!ltdc_enabled() || (HAL_GetTick() - t0 > 50))
        {
            LTDC->SRCR = LTDC_SRCR_IMR;
            t0 = HAL_GetTick();
            while ((LTDC->SRCR & LTDC_SRCR_IMR) && (HAL_GetTick() - t0 < 5))
                ;
            break;
        }
    }
}

// Complete the last flip: wait for it, then bring the new back buffer up to
// date by copying the regions changed in the presented frame.
// overwrite != 0: the caller replaces the whole back buffer, no copy needed.
static void finish_flip(int overwrite)
{
    wait_reload();
    DIRTY_t *c = s_copyBands;
    if (!overwrite)
    {
        for (int b = 0; b < NBANDS; b++)
        {
            if (c->x1[b] > c->x2[b])
                continue;
            int y = b << BAND_SHIFT;
            int h = (y + BAND_H <= LCD_H) ? BAND_H : (LCD_H - y);
            int w = c->x2[b] - c->x1[b] + 1;
            uint32_t off = ((uint32_t)y * LCD_W + (uint32_t)c->x1[b]) * 4;
            dma2d_copy(s_front + off, s_back + off, w, h, LCD_W, LCD_W);
        }
    }
    bands_clear(c);
    s_copyPending = 0;
}

static inline void lcd_begin_ex(int overwrite)
{
    s_busy++;
    barrier();
    if (s_copyPending)
        finish_flip(overwrite);
}

static inline void lcd_begin(void)
{
    lcd_begin_ex(0);
}

// End of a drawing primitive
static inline void lcd_end(void)
{
    barrier();
    s_lastDraw = HAL_GetTick();
    s_busy--;
}

// End of a read-only access
static inline void lcd_end_ro(void)
{
    barrier();
    s_busy--;
}

// Mark a physical (rotated, clipped, inclusive) rectangle as changed
static void mark_phys(int x1, int y1, int x2, int y2)
{
    DIRTY_t *d = s_dirtyBands;
    for (int b = y1 >> BAND_SHIFT; b <= (y2 >> BAND_SHIFT); b++)
    {
        if (x1 < d->x1[b])
            d->x1[b] = x1;
        if (x2 > d->x2[b])
            d->x2[b] = x2;
    }
    if (!s_dirty)
    {
        s_dirtySince = HAL_GetTick();
        s_dirty = 1;
    }
}

// LTDC line interrupt: automatic presentation
void LTDC_IRQHandler(void)
{
    uint32_t isr = LTDC->ISR;
    LTDC->ICR = isr & (LTDC_ICR_CLIF | LTDC_ICR_CFUIF | LTDC_ICR_CTERRIF | LTDC_ICR_CRRIF);

    if (!(isr & LTDC_ISR_LIF))
        return;
    if (s_busy || s_frameLock || !s_dirty || s_copyPending)
        return;
    uint32_t now = HAL_GetTick();
    if ((now - s_lastDraw) < LCD_AUTO_QUIET_MS && (now - s_dirtySince) < LCD_AUTO_MAX_LATENCY_MS)
        return;
    flip();
}

void LCD_Present(void)
{
    if (!s_initialized)
        return;
    lcd_begin(); // finishes a pending flip first
    if (s_dirty)
        flip();
    lcd_end_ro();
}

void LCD_BeginFrame(void)
{
    s_frameLock++;
}

void LCD_EndFrame(void)
{
    if (s_frameLock)
        s_frameLock--;
    if (!s_frameLock)
        LCD_Present();
}

// A modal window (keyboard) opened while the caller holds a frame (e.g. Save_Snap hides the
// date stamp drawn for the file) must still be shown: suspend the caller's frame, resume it after
uint32_t LCD_FrameSuspend(void)
{
    const uint32_t n = s_frameLock;
    s_frameLock = 0;
    return n;
}

void LCD_FrameResume(uint32_t n)
{
    s_frameLock = n;
}

uint32_t LCD_GetDrawBuffer(void)
{
    return s_back;
}

uint32_t *LCD_BeginRaw(void)
{
    lcd_begin();
    return (uint32_t *)s_back;
}

void LCD_EndRaw(int x1, int y1, int x2, int y2)
{
    if (x1 <= x2 && y1 <= y2)
    {
        if (x1 < 0)
            x1 = 0;
        if (y1 < 0)
            y1 = 0;
        if (x2 > LCD_W - 1)
            x2 = LCD_W - 1;
        if (y2 > LCD_H - 1)
            y2 = LCD_H - 1;
        if (x1 <= x2 && y1 <= y2)
            mark_phys(x1, y1, x2, y2);
        lcd_end();
    }
    else
        lcd_end_ro();
}

// Like LCD_EndRaw, for a region the caller redraws completely in every frame:
// the frame is presented, but the region is not copied into the other buffer
// after the flip (saves SDRAM bandwidth). The other buffer then still holds
// the frame before the last one there, so the caller must redraw everything it
// drew two frames ago too.
void LCD_EndRawNoCopy(int x1, int y1, int x2, int y2)
{
    (void)x1;
    (void)y1;
    (void)x2;
    (void)y2;
    if (!s_dirty)
    {
        s_dirtySince = HAL_GetTick();
        s_dirty = 1;
    }
    lcd_end();
}

//==============================================================================
//                         Orientation / transformation
//==============================================================================
static int8_t s_orient = -1; // -1 = not read yet

static inline int orient(void)
{
    if (s_orient < 0)
        s_orient = LCD_Get_Orientation() ? 1 : 0;
    return s_orient;
}

static inline int imin(int a, int b)
{
    return a < b ? a : b;
}

static inline int imax(int a, int b)
{
    return a > b ? a : b;
}

static inline int iabs(int a)
{
    return a < 0 ? -a : a;
}

// Normalise and clip a rectangle (inclusive coordinates) to the screen.
// Returns 0 when nothing is left.
static int clip_rect(int *x1, int *y1, int *x2, int *y2)
{
    int ax = imin(*x1, *x2), bx = imax(*x1, *x2);
    int ay = imin(*y1, *y2), by = imax(*y1, *y2);

    if (bx < 0 || by < 0 || ax >= LCD_W || ay >= LCD_H)
        return 0;
    *x1 = imax(ax, 0);
    *y1 = imax(ay, 0);
    *x2 = imin(bx, LCD_W - 1);
    *y2 = imin(by, LCD_H - 1);
    return 1;
}

// Logical (clipped) rectangle -> physical rectangle
static void rotate_rect(int *x1, int *y1, int *x2, int *y2)
{
    if (orient())
    {
        int t = *x1;
        *x1 = LCD_W - 1 - *x2;
        *x2 = LCD_W - 1 - t;
        t = *y1;
        *y1 = LCD_H - 1 - *y2;
        *y2 = LCD_H - 1 - t;
    }
}

// Mark a logical rectangle (any order, may exceed the screen) as changed
static void mark_logical(int x1, int y1, int x2, int y2)
{
    if (!clip_rect(&x1, &y1, &x2, &y2))
        return;
    rotate_rect(&x1, &y1, &x2, &y2);
    mark_phys(x1, y1, x2, y2);
}

//==============================================================================
//            Internal drawing primitives (int based, inside begin/end)
//==============================================================================
static inline uint32_t *fb(void)
{
    return (uint32_t *)s_back;
}

// Pixel, logical coordinates, clipped. Does NOT mark (caller marks a bbox).
static inline void raw_px(int x, int y, uint32_t c)
{
    if ((unsigned)x >= LCD_W || (unsigned)y >= LCD_H)
        return;
    if (orient())
    {
        x = LCD_W - 1 - x;
        y = LCD_H - 1 - y;
    }
    fb()[(uint32_t)y * LCD_W + x] = c;
}

// Filled rectangle, logical inclusive coordinates. Marks itself.
static void raw_fill(int x1, int y1, int x2, int y2, LCDColor color)
{
    if (!clip_rect(&x1, &y1, &x2, &y2))
        return;
    rotate_rect(&x1, &y1, &x2, &y2);

    int w = x2 - x1 + 1, h = y2 - y1 + 1;
    uint32_t c = color | 0xFF000000ul;
    uint32_t *p = fb() + (uint32_t)y1 * LCD_W + x1;

    if (w * h <= LCD_CPU_FILL_MAX)
    {
        for (int y = 0; y < h; y++, p += LCD_W)
            for (int x = 0; x < w; x++)
                p[x] = c;
    }
    else
        dma2d_fill((uint32_t)p, w, h, c);

    mark_phys(x1, y1, x2, y2);
}

// Bresenham, every pixel clipped, no marking
static void raw_line(int x0, int y0, int x1, int y1, uint32_t c)
{
    int dx = iabs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -iabs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;

    for (;;)
    {
        raw_px(x0, y0, c);
        if (x0 == x1 && y0 == y1)
            break;
        int e2 = 2 * err;
        if (e2 >= dy)
        {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx)
        {
            err += dx;
            y0 += sy;
        }
    }
}

//==============================================================================
//                              Public: general
//==============================================================================
uint16_t LCD_GetWidth(void)
{
    return LCD_W;
}

uint16_t LCD_GetHeight(void)
{
    return LCD_H;
}

void LCD_BacklightOn(void)
{
    BSP_LCD_DisplayOn();
}

// Kept for the existing windows: with double buffering it just presents the
// frame drawn so far (the layer selection is irrelevant now).
void LCD_ShowActiveLayerOnly(void)
{
    LCD_Present();
}

// DH1AKF 19.09.2020
void LCD_Set_Orientation(int ori)
{ // 0 .. 0 degrees  1 .. 180 degrees
    CFG_SetParam(CFG_PARAM_ORIENTATION, ori);
    CFG_Flush();
    s_orient = ori ? 1 : 0;
}

int LCD_Get_Orientation(void)
{
    return CFG_GetParam(CFG_PARAM_ORIENTATION);
}

void LCD_Init(void)
{
    s_orient = -1; // re-read orientation from config on first use
    s_initialized = 0;

    BSP_LCD_Init();

    // Layer 0 shows the front buffer. Layer 1 is configured identically (the
    // BSP reads the pixel format / size of the "active" layer) but disabled.
    BSP_LCD_LayerDefaultInit(0, LCD_FB_START_ADDRESS);
    BSP_LCD_LayerDefaultInit(1, LCD_FB_START_ADDRESS + LCD_FB_SIZE);
    BSP_LCD_SetTransparency(0, 255);
    BSP_LCD_SetTransparency(1, 255);
    BSP_LCD_SetLayerVisible_NoReload(1, DISABLE);
    BSP_LCD_SetLayerVisible_NoReload(0, ENABLE);
    BSP_LCD_SelectLayer(0);

    s_front = LCD_FB_START_ADDRESS;
    s_back = LCD_FB_START_ADDRESS + LCD_FB_SIZE;
    LTDC_Layer1->CFBAR = s_front;
    hLtdcHandler.LayerCfg[0].FBStartAdress = s_front;

    dma2d_fill(s_front, LCD_W, LCD_H, LCD_BLACK);
    dma2d_fill(s_back, LCD_W, LCD_H, LCD_BLACK);

    bands_clear(&s_bands[0]);
    bands_clear(&s_bands[1]);
    s_dirtyBands = &s_bands[0];
    s_copyBands = &s_bands[1];
    s_busy = 0;
    s_frameLock = 0;
    s_dirty = 0;
    s_copyPending = 0;

    LTDC->SRCR = LTDC_SRCR_IMR;

    BSP_LCD_DisplayOn();

    // Line interrupt shortly before the end of the active area
    LTDC->LIPCR = (LTDC->AWCR & LTDC_AWCR_AAH) - LCD_LINE_IRQ_LEAD;
    LTDC->ICR = LTDC_ICR_CLIF;
    LTDC->IER |= LTDC_IER_LIE;
    HAL_NVIC_SetPriority(LTDC_IRQn, 0x0F, 0);
    HAL_NVIC_EnableIRQ(LTDC_IRQn);

    s_initialized = 1;
}

// Displayed (front) buffer, ARGB8888, 480 x 272, physical orientation
uint32_t LCD_GetFrontBuffer(void)
{
    return s_front;
}

// Incremented on every buffer swap: unchanged value = unchanged screen
uint32_t LCD_GetFlipCount(void)
{
    return s_flips;
}

uint32_t LCD_IsOff(void)
{
    return (0 == (LCD_BL_CTRL_GPIO_PORT->ODR & LCD_BL_CTRL_PIN));
}

// Show everything drawn so far and wait until it is really on screen
void LCD_WaitForRedraw(void)
{
    if (!s_initialized)
        return;
    LCD_Present();
    if (LCD_IsOff())
        return;
    lcd_begin();
    lcd_end_ro();
}

//==============================================================================
//                              Public: drawing
//==============================================================================
void LCD_FillRect(LCDPoint p1, LCDPoint p2, LCDColor color)
{
    int x1 = imin(p1.x, p2.x), x2 = imax(p1.x, p2.x);
    int y1 = imin(p1.y, p2.y), y2 = imax(p1.y, p2.y);

#if LCD_FILLRECT_LEGACY_HEIGHT
    if (y2 > y1)
        y2--;
#endif
    lcd_begin_ex(x1 <= 0 && y1 <= 0 && x2 >= LCD_W - 1 && y2 >= LCD_H - 1);
    raw_fill(x1, y1, x2, y2, color);
    lcd_end();
}

void LCD_FillAll(LCDColor c)
{
    lcd_begin_ex(1);
    dma2d_fill(s_back, LCD_W, LCD_H, c | 0xFF000000ul);
    mark_phys(0, 0, LCD_W - 1, LCD_H - 1);
    lcd_end();
}

LCDColor LCD_MakeRGB(uint8_t r, uint8_t g, uint8_t b)
{
    return LCD_RGB(r, g, b);
}

LCDPoint LCD_MakePoint(int x, int y)
{
    if (x < 0)
        x = 0;
    if (y < 0)
        y = 0;
    LCDPoint pt = {x, y};
    return pt;
}

LCDColor LCD_ReadPixel(LCDPoint p)
{
    int x = p.x, y = p.y;

    if (x >= LCD_W || y >= LCD_H)
        return LCD_BLACK;
#if LCD_ROTATE_PIXEL_OPS
    if (orient())
    {
        x = LCD_W - 1 - x;
        y = LCD_H - 1 - y;
    }
#endif
    lcd_begin();
    LCDColor c = fb()[(uint32_t)y * LCD_W + x];
    lcd_end_ro();
    return c;
}

void LCD_InvertPixel(LCDPoint p)
{
    LCDColor c = LCD_ReadPixel(p);
    LCD_SetPixel(p, (c ^ 0x00FFFFFFul) | 0xFF000000ul);
}

void LCD_SetPixel(LCDPoint p, LCDColor color)
{
    int x = p.x, y = p.y;

    if (x >= LCD_W || y >= LCD_H)
        return;
#if LCD_ROTATE_PIXEL_OPS
    if (orient())
    {
        x = LCD_W - 1 - x;
        y = LCD_H - 1 - y;
    }
#endif
    lcd_begin();
    fb()[(uint32_t)y * LCD_W + x] = color | 0xFF000000ul;
    mark_phys(x, y, x, y);
    lcd_end();
}

void LCD_Rectangle(LCDPoint a, LCDPoint b, LCDColor c)
{
    int x1 = imin(a.x, b.x), x2 = imax(a.x, b.x);
    int y1 = imin(a.y, b.y), y2 = imax(a.y, b.y);

    lcd_begin();
    raw_fill(x1, y1, x2, y1, c);
    if (y2 != y1)
        raw_fill(x1, y2, x2, y2, c);
    if (y2 - y1 > 1)
    {
        raw_fill(x1, y1 + 1, x1, y2 - 1, c);
        if (x2 != x1)
            raw_fill(x2, y1 + 1, x2, y2 - 1, c);
    }
    lcd_end();
}

void LCD_Line(LCDPoint a, LCDPoint b, LCDColor color)
{
    int x0 = a.x, y0 = a.y, x1 = b.x, y1 = b.y;

    lcd_begin();
    if (y0 == y1 || x0 == x1)
        raw_fill(x0, y0, x1, y1, color);
    else
    {
        raw_line(x0, y0, x1, y1, color | 0xFF000000ul);
        mark_logical(x0, y0, x1, y1);
    }
    lcd_end();
}

void LCD_VLine(LCDPoint a, uint16_t length, LCDColor color)
{
    if (length == 0)
        return;
    lcd_begin();
    raw_fill(a.x, a.y, a.x, a.y + length - 1, color);
    lcd_end();
}

void LCD_HLine(LCDPoint a, uint16_t length, LCDColor color)
{
    if (length == 0)
        return;
    lcd_begin();
    raw_fill(a.x, a.y, a.x + length - 1, a.y, color);
    lcd_end();
}

// Midpoint circle, clipped and orientation-aware
void LCD_Circle(LCDPoint center, uint16_t r, LCDColor color)
{
    int cx = center.x, cy = center.y;
    int x = 0, y = r, d = 3 - 2 * (int)r;
    uint32_t c = color | 0xFF000000ul;

    lcd_begin();
    while (x <= y)
    {
        raw_px(cx + x, cy + y, c);
        raw_px(cx - x, cy + y, c);
        raw_px(cx + x, cy - y, c);
        raw_px(cx - x, cy - y, c);
        raw_px(cx + y, cy + x, c);
        raw_px(cx - y, cy + x, c);
        raw_px(cx + y, cy - x, c);
        raw_px(cx - y, cy - x, c);
        if (d < 0)
            d += 4 * x + 6;
        else
        {
            d += 4 * (x - y) + 10;
            y--;
        }
        x++;
    }
    mark_logical(cx - r, cy - r, cx + r, cy + r);
    lcd_end();
}

void LCD_FillCircle(LCDPoint center, uint16_t r, LCDColor color)
{
    int cx = center.x, cy = center.y;
    int x = 0, y = r, d = 3 - 2 * (int)r;

    lcd_begin();
    while (x <= y)
    {
        raw_fill(cx - x, cy + y, cx + x, cy + y, color);
        raw_fill(cx - x, cy - y, cx + x, cy - y, color);
        raw_fill(cx - y, cy + x, cx + y, cy + x, color);
        raw_fill(cx - y, cy - x, cx + y, cy - x, color);
        if (d < 0)
            d += 4 * x + 6;
        else
        {
            d += 4 * (x - y) + 10;
            y--;
        }
        x++;
    }
    lcd_end();
}

// Arc: angles in degrees, counter-clockwise, 0 deg = right (3 o'clock),
// screen Y pointing down (same convention as the original implementation).
// start == end draws nothing; end < start wraps through 0 deg;
// a sweep of 360 deg or more draws the full circle.
void LCD_DrawArc(int32_t x, int32_t y, int32_t radius, float startDegrees, float endDegrees, LCDColor color)
{
    uint32_t c = color | 0xFF000000ul;

    if (radius <= 0)
    {
        lcd_begin();
        raw_px(x, y, c);
        mark_logical(x, y, x, y);
        lcd_end();
        return;
    }

    float sweep = endDegrees - startDegrees;
    if (sweep < 0.f)
        sweep += 360.f;
    if (sweep > 360.f)
        sweep = 360.f;
    if (sweep <= 0.f)
        return;

    float start = fmodf(startDegrees, 360.f);
    if (start < 0.f)
        start += 360.f;

    float start_rad = start * LCD_PI_F / 180.f;
    float sweep_rad = sweep * LCD_PI_F / 180.f;

    lcd_begin();
    // Step of <= 1 pixel along the arc: no gaps
    int steps = (int)(sweep_rad * (float)radius) + 1;
    for (int i = 0; i <= steps; i++)
    {
        float a = start_rad + sweep_rad * (float)i / (float)steps;
        int px = x + (int)lroundf(cosf(a) * (float)radius);
        int py = y - (int)lroundf(sinf(a) * (float)radius);
        raw_px(px, py, c);
    }
    mark_logical(x - radius, y - radius, x + radius, y + radius);
    lcd_end();
}

//===================================================================
// Drawing bitmap file based on libnsbmp
//===================================================================
#define BYTES_PER_PIXEL 4
#define TRANSPARENT_COLOR 0xFFFFFFFF

// libnsbmp needs a non-NULL "bitmap" handle, but this port draws pixels
// straight to the LCD in bitmap_putcolor(), so the buffer is never used.
// Make sure this address is reserved (or unused) in the linker script.
#ifndef LCD_BMP_DUMMY_BUFFER
#define LCD_BMP_DUMMY_BUFFER 0x2003F000
#endif

static void *bitmap_create(int width, int height, unsigned int state)
{
    (void)width;
    (void)height;
    (void)state;
    return (void *)LCD_BMP_DUMMY_BUFFER;
}

static unsigned char *bitmap_get_buffer(void *bitmap)
{
    return (unsigned char *)bitmap;
}

static size_t bitmap_get_bpp(void *bitmap)
{
    (void)bitmap;
    return BYTES_PER_PIXEL;
}

static void bitmap_destroy(void *bitmap)
{
    (void)bitmap;
}

static LCDPoint _bmpOrigin;

// Called between lcd_begin() / lcd_end() of LCD_DrawBitmap
static void bitmap_putcolor(unsigned int color32, unsigned int x, unsigned int y)
{
    uint32_t r = color32 & 0xFF;
    uint32_t g = (color32 & 0xFF00) >> 8;
    uint32_t b = (color32 & 0xFF0000) >> 16;

    raw_px(_bmpOrigin.x + x, _bmpOrigin.y + y, LCD_RGB(r, g, b));
}

static bmp_bitmap_callback_vt bitmap_callbacks =
    {
        bitmap_create,
        bitmap_destroy,
        bitmap_get_buffer,
        bitmap_get_bpp,
        bitmap_putcolor};

// Not reentrant (uses the static _bmpOrigin)
void LCD_DrawBitmap(LCDPoint origin, const uint8_t *bmpData, uint32_t bmpDataSize)
{
    bmp_image bmp;
    bmp_result code;
    _bmpOrigin = origin;

    bmp_create(&bmp, &bitmap_callbacks);
    code = bmp_analyse(&bmp, bmpDataSize, bmpData);
    if (code != BMP_OK)
    {
        bmp_finalise(&bmp);
        WARNINGF("Bad picture", "The bitmap cannot be read (error %d).", (int)code);
        return;
    }
    lcd_begin();
    code = bmp_decode(&bmp);
    mark_logical(origin.x, origin.y, (int)origin.x + (int)bmp.width - 1, (int)origin.y + (int)bmp.height - 1);
    lcd_end();
    bmp_finalise(&bmp);
    if (code != BMP_OK && code != BMP_INSUFFICIENT_DATA)
        WARNINGF("Bad picture", "The bitmap cannot be decoded (error %d).", (int)code);
}

void LCD_DrawPacked(LCDPoint origin, int w, int h, const uint8_t *data, const uint32_t *pal)
{
    lcd_begin();
    for (int i = 0; i < w * h;)
    {
        const int run = *data >= 128;
        int n = run ? *data - 125 : *data + 1;
        data++;
        for (; n > 0 && i < w * h; n--, i++)
        {
            raw_px(origin.x + i % w, origin.y + i / w, pal[*data] | 0xFF000000ul); // opaque
            data += !run;
        }
        data += run;
    }
    mark_logical(origin.x, origin.y, origin.x + w - 1, origin.y + h - 1);
    lcd_end();
}

//========================================================================================================
// Display backup (to avoid redraws after running child window)
// to be used in temporary windows and pop-ups
// Uses a stack organized in the unused SDRAM as a temporary storage
//========================================================================================================
#define LCD_BUF_STACK_DEPTH 2 // Changed 2 -> 4 Version 0.4 -> 2 Version 0.7
// KD8CEC
static uint8_t __attribute__((section(".user_sdram"), aligned(64))) scrBufferStack[LCD_BUF_STACK_DEPTH][LCD_FB_SIZE];
static uint32_t lcd_scr_stack_num = 0;

// Returns NULL when the stack is full (every successful Push needs a Pop)
uint8_t *LCD_Push(void)
{
    if (lcd_scr_stack_num >= LCD_BUF_STACK_DEPTH)
    {
#ifdef DBGPRINT
        DBGPRINT("LCD_Push: stack full\n");
#endif
        return 0;
    }
    lcd_begin();
    dma2d_copy(s_back, (uint32_t)&scrBufferStack[lcd_scr_stack_num][0], LCD_W, LCD_H, LCD_W, LCD_W);
    lcd_end_ro();
    return &scrBufferStack[lcd_scr_stack_num++][0];
}

void LCD_Pop(void)
{
    if (lcd_scr_stack_num == 0)
        return;
    --lcd_scr_stack_num;
    lcd_begin_ex(1);
    dma2d_copy((uint32_t)&scrBufferStack[lcd_scr_stack_num][0], s_back, LCD_W, LCD_H, LCD_W, LCD_W);
    mark_phys(0, 0, LCD_W - 1, LCD_H - 1);
    lcd_end();
}

// x0/y0 upper left corner, 24-bit RGB (3 bytes per pixel), picture is centred
void PixPict(unsigned int x0, unsigned int y0, const uint8_t *bmp)
{
    uint32_t l = 0;

    lcd_begin();
    for (unsigned int z = y0; z < LCD_H - y0; z++)
    {
        for (unsigned int sp = x0; sp < LCD_W - x0; sp++)
        {
            uint32_t col = 0xFF000000ul | ((uint32_t)bmp[l] << 16) | ((uint32_t)bmp[l + 1] << 8) | bmp[l + 2];
            l += 3;
            raw_px(sp, z, col);
        }
    }
    mark_logical(x0, y0, LCD_W - 1 - x0, LCD_H - 1 - y0);
    lcd_end();
}
