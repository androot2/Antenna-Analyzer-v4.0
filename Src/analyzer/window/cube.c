/*
 *   3D CUBE: graphics demo. A textured cube rendered in software straight
 *   into the LCD back buffer: perspective-correct texture mapping, bilinear
 *   filtering, per-face lighting, back-face culling. Drag to spin it.
 *
 *   The texture is generated at start: a cream starburst on Claude's coral
 *   (three colour variants on the faces). It is stored as 8-bit coverage, so
 *   one 128 x 128 map serves every face through a per-face palette that also
 *   carries the shading.
 *
 *   This code can be used on terms of WTFPL Version 2 (http://www.wtfpl.net/).
 */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "stm32f7xx_hal.h"
#include "LCD.h"
#include "touch.h"
#include "ui.h"
#include "font.h"
#include "config.h"
#include "cube.h"
#include "net.h"
#include "sound.h"


#define W 480
#define H 272
#define TEX 128 // texture size, power of 2
#define CX 240.0f
#define CY 138.0f
#define FOCAL 215.0f
#define CAM_Z 4.3f
#define BG LCD_RGB(14, 17, 22)

// colours (R, G, B)
static const uint8_t C_CORAL[3] = {217, 119, 87};
static const uint8_t C_CREAM[3] = {244, 240, 232};
static const uint8_t C_DARK[3] = {38, 36, 34};

static uint8_t s_tex[TEX * TEX];   // coverage of the starburst, 0 = background
static uint32_t s_pals[3][256];    // palettes of the visible faces (shaded)
static const uint32_t *s_pal;      // palette of the face being drawn
static int s_orient;               // 1: display rotated by 180 degrees

//==============================================================================
//                                 Texture
//==============================================================================

// Distance from p to a capsule from a (width wa) to b (width wb), negative inside
static float capsule(float px, float py, float ax, float ay, float bx, float by, float wa, float wb)
{
    float dx = bx - ax, dy = by - ay;
    float t = ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy);
    if (t < 0.f)
        t = 0.f;
    if (t > 1.f)
        t = 1.f;
    float qx = px - (ax + t * dx), qy = py - (ay + t * dy);
    return sqrtf(qx * qx + qy * qy) - 0.5f * (wa + (wb - wa) * t);
}

static void make_texture(void)
{
    // rays of the starburst: angle (deg), length (fraction of the radius)
    static const float ang[12] = {2, 33, 61, 92, 118, 149, 181, 209, 241, 268, 299, 331};
    static const float len[12] = {1.00f, 0.80f, 0.95f, 0.74f, 0.98f, 0.83f, 0.93f, 0.77f, 1.00f, 0.86f, 0.90f, 0.79f};
    const float c = (TEX - 1) * 0.5f, R = TEX * 0.40f;
    float ex[12], ey[12];
    for (int i = 0; i < 12; i++)
    {
        float a = ang[i] * (3.14159265f / 180.f);
        ex[i] = c + cosf(a) * R * len[i];
        ey[i] = c - sinf(a) * R * len[i];
    }
    for (int y = 0; y < TEX; y++)
        for (int x = 0; x < TEX; x++)
        {
            float d = 1e9f;
            for (int i = 0; i < 12; i++)
            {
                float k = capsule((float)x, (float)y, c, c, ex[i], ey[i], TEX * 0.13f, TEX * 0.065f);
                if (k < d)
                    d = k;
            }
            float cov = 0.5f - d; // anti-aliased edge, one pixel wide
            // thin frame along the face edges
            int e = x < y ? x : y;
            int e2 = (TEX - 1 - x) < (TEX - 1 - y) ? (TEX - 1 - x) : (TEX - 1 - y);
            if (e2 < e)
                e = e2;
            float fr = (e >= 4 && e <= 5) ? 0.45f : (e == 3 || e == 6 ? 0.2f : 0.f);
            if (fr > cov)
                cov = fr;
            if (cov < 0.f)
                cov = 0.f;
            if (cov > 1.f)
                cov = 1.f;
            s_tex[y * TEX + x] = (uint8_t)(cov * 255.f + 0.5f);
        }
}

// Palette: background -> starburst colour, times the light (0..1)
static void make_palette(uint32_t *pal, const uint8_t *bg, const uint8_t *fg, float light)
{
    int l = (int)(light * 256.f);
    for (int i = 0; i < 256; i++)
    {
        int r = (bg[0] * (255 - i) + fg[0] * i) / 255 * l >> 8;
        int g = (bg[1] * (255 - i) + fg[1] * i) / 255 * l >> 8;
        int b = (bg[2] * (255 - i) + fg[2] * i) / 255 * l >> 8;
        pal[i] = 0xFF000000u | (uint32_t)(r << 16) | (uint32_t)(g << 8) | (uint32_t)b;
    }
}

//==============================================================================
//                                 Rasterizer
//==============================================================================

typedef struct
{
    float x, y;    // physical screen position
    float w;       // 1 / z
    float uw, vw;  // texture coordinates (0..1) divided by z
} VTX;

// The frame is composed in bands of BAND_ROWS physical rows in internal RAM
// (SDRAM is not cached, reading it pixel by pixel is slow) and every pixel is
// written to the frame buffer once, by DMA2D while the next band is drawn.
#define BAND_ROWS 8
static uint32_t s_band[2][BAND_ROWS * W];
static uint32_t *s_cur; // the band being drawn
static int s_y0, s_y1; // physical rows of the band: s_y0 <= y < s_y1

// Perspective-correct, bilinear textured triangle, clipped to the band
static void tri(const VTX *a, const VTX *b, const VTX *c)
{
    // attribute gradients across the plane of the triangle
    float area = (b->x - a->x) * (c->y - a->y) - (c->x - a->x) * (b->y - a->y);
    if (fabsf(area) < 1e-3f)
        return;
    float ia = 1.f / area;
#define GRAD(f, dx, dy)                                                                 \
    float dx = ((b->f - a->f) * (c->y - a->y) - (c->f - a->f) * (b->y - a->y)) * ia;    \
    float dy = ((c->f - a->f) * (b->x - a->x) - (b->f - a->f) * (c->x - a->x)) * ia;
    GRAD(w, dwdx, dwdy)
    GRAD(uw, dudx, dudy)
    GRAD(vw, dvdx, dvdy)
#undef GRAD

    // sort by y
    const VTX *v0 = a, *v1 = b, *v2 = c, *t;
    if (v1->y < v0->y) { t = v0; v0 = v1; v1 = t; }
    if (v2->y < v0->y) { t = v0; v0 = v2; v2 = t; }
    if (v2->y < v1->y) { t = v1; v1 = v2; v2 = t; }

    int y0 = (int)ceilf(v0->y), y2 = (int)ceilf(v2->y);
    if (y0 < s_y0)
        y0 = s_y0;
    if (y2 > s_y1)
        y2 = s_y1;
    for (int y = y0; y < y2; y++)
    {
        float fy = (float)y;
        // long edge v0-v2 and the short edge on this side of v1
        float xl = v0->x + (v2->x - v0->x) * (fy - v0->y) / (v2->y - v0->y);
        float xr;
        if (fy < v1->y)
            xr = v0->x + (v1->x - v0->x) * (fy - v0->y) / (v1->y - v0->y);
        else
            xr = v1->x + (v2->x - v1->x) * (fy - v1->y) / (v2->y - v1->y);
        if (xl > xr)
        {
            float s = xl;
            xl = xr;
            xr = s;
        }
        int x0 = (int)ceilf(xl), x1 = (int)ceilf(xr);
        if (x0 < 0)
            x0 = 0;
        if (x1 > W)
            x1 = W;
        if (x0 >= x1)
            continue;

        float ox = (float)x0 - a->x, oy = fy - a->y;
        float w = a->w + ox * dwdx + oy * dwdy;
        float uw = a->uw + ox * dudx + oy * dudy;
        float vw = a->vw + ox * dvdx + oy * dvdy;
        // exact perspective every SUB pixels, linear in between
        const float S = (TEX - 1) * 256.f; // 8.8 fixed point texels
        float iz = 1.f / w;
        float u0 = uw * iz * S, v0 = vw * iz * S;
        uint32_t *p = s_cur + (y - s_y0) * W + x0;
        for (int x = x0; x < x1;)
        {
#define SUB 16
            int n = x1 - x < SUB ? x1 - x : SUB;
            w += dwdx * n;
            uw += dudx * n;
            vw += dvdx * n;
            iz = 1.f / w;
            float u1 = uw * iz * S, v1 = vw * iz * S;
            float rn = 1.f / (float)n;
            int u = (int)u0, v = (int)v0;
            int du = (int)((u1 - u0) * rn), dv = (int)((v1 - v0) * rn);
            x += n;
            while (n--)
            {
                int uc = u, vc = v;
                // clamp inside the map
                if (uc < 0) uc = 0;
                if (vc < 0) vc = 0;
                if (uc > (TEX - 1) * 256 - 1) uc = (TEX - 1) * 256 - 1;
                if (vc > (TEX - 1) * 256 - 1) vc = (TEX - 1) * 256 - 1;
                const uint8_t *q = &s_tex[(vc >> 8) * TEX + (uc >> 8)];
                int fu = uc & 255, fv = vc & 255;
                int top = q[0] * (256 - fu) + q[1] * fu;
                int bot = q[TEX] * (256 - fu) + q[TEX + 1] * fu;
                *p++ = s_pal[(top * (256 - fv) + bot * fv) >> 16];
                u += du;
                v += dv;
            }
            u0 = u1;
            v0 = v1;
#undef SUB
        }
    }
}

//==============================================================================
//                                   Cube
//==============================================================================

static const float s_vert[8][3] = {
    {-1, -1, -1}, {1, -1, -1}, {1, 1, -1}, {-1, 1, -1},
    {-1, -1, 1}, {1, -1, 1}, {1, 1, 1}, {-1, 1, 1}};
// faces: 4 corners counter-clockwise seen from outside, normal, colour scheme
static const uint8_t s_face[6][4] = {
    {4, 5, 6, 7}, {1, 0, 3, 2}, {5, 1, 2, 6}, {0, 4, 7, 3}, {7, 6, 2, 3}, {0, 1, 5, 4}};
static const float s_norm[6][3] = {{0, 0, 1}, {0, 0, -1}, {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}};
static const uint8_t s_scheme[6] = {0, 0, 1, 1, 2, 2};

static float s_m[3][3]; // orientation of the cube (rows: screen x, y, z)

// Turn the cube about the screen axes: by rx about x (vertical drag) and ry
// about y (horizontal drag), so a drag acts the same way in any position.
static void turn(float rx, float ry)
{
    float sa = sinf(rx), ca = cosf(rx), sb = sinf(ry), cb = cosf(ry);
    for (int c = 0; c < 3; c++)
    {
        float x = s_m[0][c], y = s_m[1][c], z = s_m[2][c];
        float x1 = x * cb + z * sb, z1 = -x * sb + z * cb; // about y
        s_m[0][c] = x1;
        s_m[1][c] = y * ca - z1 * sa; // about x
        s_m[2][c] = y * sa + z1 * ca;
    }
    // keep the matrix orthonormal (rounding errors add up over time)
    float *a = s_m[0], *b = s_m[1], *n = s_m[2];
    float k = 1.f / sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
    for (int i = 0; i < 3; i++)
        a[i] *= k;
    float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    for (int i = 0; i < 3; i++)
        b[i] -= d * a[i];
    k = 1.f / sqrtf(b[0] * b[0] + b[1] * b[1] + b[2] * b[2]);
    for (int i = 0; i < 3; i++)
        b[i] *= k;
    n[0] = a[1] * b[2] - a[2] * b[1];
    n[1] = a[2] * b[0] - a[0] * b[2];
    n[2] = a[0] * b[1] - a[1] * b[0];
}

static VTX s_quad[3][4]; // visible faces of this frame, physical coordinates
static int s_nquad;

// Project the cube and prepare the visible faces (once per frame)
static void setup_cube(void)
{
#define ROT(in, out)                                                       \
    do                                                                     \
    {                                                                      \
        for (int r_ = 0; r_ < 3; r_++)                                     \
            out[r_] = s_m[r_][0] * in[0] + s_m[r_][1] * in[1] + s_m[r_][2] * in[2]; \
    } while (0)

    float pv[8][3];
    VTX sv[8];
    for (int i = 0; i < 8; i++)
    {
        ROT(s_vert[i], pv[i]);
        float z = pv[i][2] + CAM_Z;
        float iz = 1.f / z;
        float sx = CX + pv[i][0] * FOCAL * iz;
        float sy = CY - pv[i][1] * FOCAL * iz;
        if (s_orient)
        {
            sx = (W - 1) - sx;
            sy = (H - 1) - sy;
        }
        sv[i] = (VTX){sx, sy, iz, 0, 0};
    }

    // light from the upper left, towards the screen
    const float L[3] = {-0.45f, 0.55f, -0.70f};
    static const float uvs[4][2] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};
    s_nquad = 0;
    for (int f = 0; f < 6 && s_nquad < 3; f++)
    {
        float n[3];
        ROT(s_norm[f], n);
        // visible when the camera (origin) is in front of the face plane:
        // dot(n, face centre) < 0, face centre = n + (0, 0, CAM_Z)
        if (1.f + n[2] * CAM_Z >= 0.f)
            continue;
        float d = n[0] * L[0] + n[1] * L[1] + n[2] * L[2]; // L points to the light
        float light = 0.38f + 0.62f * (d > 0.f ? d : 0.f);
        const uint8_t *bg = s_scheme[f] == 0 ? C_CORAL : (s_scheme[f] == 1 ? C_CREAM : C_DARK);
        const uint8_t *fg = s_scheme[f] == 1 ? C_CORAL : (s_scheme[f] == 2 ? C_CORAL : C_CREAM);
        make_palette(s_pals[s_nquad], bg, fg, light);
        VTX *q = s_quad[s_nquad++];
        for (int k = 0; k < 4; k++)
        {
            q[k] = sv[s_face[f][k]];
            q[k].uw = uvs[k][0] * q[k].w;
            q[k].vw = uvs[k][1] * q[k].w;
        }
    }
#undef ROT
}

// Draw the visible faces into the band
static void raster_band(void)
{
    for (int i = 0; i < s_nquad; i++)
    {
        const VTX *q = s_quad[i];
        float ymin = q[0].y, ymax = q[0].y;
        for (int k = 1; k < 4; k++)
        {
            if (q[k].y < ymin) ymin = q[k].y;
            if (q[k].y > ymax) ymax = q[k].y;
        }
        if (ymax < (float)s_y0 - 1.f || ymin > (float)s_y1)
            continue;
        s_pal = s_pals[i];
        tri(&q[0], &q[1], &q[2]);
        tri(&q[0], &q[2], &q[3]);
    }
}

//==============================================================================
//                       Opening crawl (perspective text)
//==============================================================================

static const char *const s_crawl[] = {
    "A long time ago in a galaxy",
	"far, far away...",
    "ANTENNA ANALYZER was developed",
    ":)",
    "This project is based on",
    "the original code by EU1KY,",
    "rewritten by Piotr Andryszczak",
    "and Claude Code.",
    "",
    "What has changed:",
    "",
	"IQ RF signal processing",
	"with a Hann window",
	"double-buffered display,",
    "no flicker, no screen jumps",
	"highly responsive interface",
    "new main menu icons",
	"nice interface sounds from",
	"headphones output",
    "live frequency sweep",
    "with markers and a comet trace",
    "redesigned L/C meter",
    "RF generator with better modulation",
    "audio spectrum and waterfall",
    "Morse code decoder",
    "SSTV picture receiver",
    "sounds through the audio codec",
    "battery indicator",
    "screen view in a web browser",
    "over Ethernet",
    "Tetris and this 3D cube",
    "errors show a warning",
    "instead of halting",
    "",
    "",
    "May the SWR be with you.",
};


#define CRAWL_N (int)(sizeof(s_crawl) / sizeof(s_crawl[0]))
#define CRAWL_LH 34                    // texture rows per text line (font is 32 high)
#define CRAWL_MAXL (CRAWL_N * 2)       // lines after wrapping the long ones, at most
#define CRAWL_TH (CRAWL_MAXL * CRAWL_LH) // texture height, at most
#define CRAWL_HZ 30                    // vanishing line (screen y)
#define CRAWL_TOP 118                  // the text fades out above this row
#define CRAWL_S0 0.92f                 // screen px per texture px at the bottom row
#define CRAWL_SPEED 0.032f             // texture rows per ms

// the text, 8-bit coverage, 480 x CRAWL_TH (in SDRAM, it is big)
static uint8_t s_crawlTex[CRAWL_TH * W] __attribute__((section(".user_sdram"), aligned(4)));
static uint8_t s_line[W];
static int16_t s_cx1[CRAWL_TH], s_cx2[CRAWL_TH]; // columns with text in each row, x1 > x2: empty
static int s_th; // texture rows in use

// Draw one text line with the firmware font into the (not presented) back
// buffer and read it back as texture line i.
static void crawl_line(int i, const char *txt)
{
    LCD_FillRect(LCD_MakePoint(0, 0), LCD_MakePoint(W - 1, CRAWL_LH - 1), LCD_BLACK);
    if (*txt)
    {
        int w = FONT_GetStrPixelWidth(FONT_FRANBIG, txt);
        FONT_Write(FONT_FRANBIG, LCD_WHITE, LCD_BLACK, (uint16_t)(w < W ? (W - w) / 2 : 0), 1, txt);
    }
    const uint32_t *fb = LCD_BeginRaw();
    for (int y = 0; y < CRAWL_LH; y++)
    {
        uint8_t *t = &s_crawlTex[(i * CRAWL_LH + y) * W];
        for (int x = 0; x < W; x++)
        {
            uint32_t c = s_orient ? fb[(H - 1 - y) * W + (W - 1 - x)] : fb[y * W + x];
            t[x] = (uint8_t)(c >> 8); // green channel of white-on-black text
        }
        int r = i * CRAWL_LH + y, x1 = 0, x2 = W - 1;
        while (x1 < W && t[x1] < 10)
            x1++;
        while (x2 >= 0 && t[x2] < 10)
            x2--;
        s_cx1[r] = (int16_t)x1;
        s_cx2[r] = (int16_t)x2;
    }
    LCD_EndRaw(1, 1, 0, 0); // read only
}

// Build the crawl texture from s_crawl[]: lines too wide for the screen are
// split at spaces, the UTF-8 ellipsis (not in the font) becomes "...".
// Call inside LCD_BeginFrame / LCD_EndFrame.
static void make_crawl(void)
{
    const int maxw = W - 24;
    int n = 0;
    for (int i = 0; i < CRAWL_N && n < CRAWL_MAXL; i++)
    {
        char buf[160];
        int k = 0;
        for (const char *p = s_crawl[i]; *p && k < (int)sizeof(buf) - 4; p++)
        {
            if ((uint8_t)p[0] == 0xE2 && (uint8_t)p[1] == 0x80 && (uint8_t)p[2] == 0xA6)
            {
                buf[k++] = '.';
                buf[k++] = '.';
                buf[k++] = '.';
                p += 2;
            }
            else
                buf[k++] = *p;
        }
        buf[k] = 0;
        char *t = buf;
        while (n < CRAWL_MAXL)
        {
            if (FONT_GetStrPixelWidth(FONT_FRANBIG, t) <= maxw)
            {
                crawl_line(n++, t);
                break;
            }
            // the longest start that fits, ending before a space
            char *cut = NULL;
            for (char *q = t; *q; q++)
                if (*q == ' ')
                {
                    *q = 0;
                    int fits = FONT_GetStrPixelWidth(FONT_FRANBIG, t) <= maxw;
                    *q = ' ';
                    if (!fits)
                        break;
                    cut = q;
                }
            if (!cut)
            { // one word too long: draw it as it is
                crawl_line(n++, t);
                break;
            }
            *cut = 0;
            crawl_line(n++, t);
            t = cut + 1;
        }
    }
    s_th = n * CRAWL_LH;
}

// Text plane tilted away: screen row y shows depth z = (H-1-HZ) / (y-HZ),
// 1 at the bottom. Blends the rows of the band that belong to the text.
static void crawl_band(float scroll)
{
    const int Y0 = 255, Y1 = 220, Y2 = 60; // yellow
    const float zk = (float)(H - 1 - CRAWL_HZ), ztop = zk / (float)(CRAWL_TOP - CRAWL_HZ);
    const float vk = zk / CRAWL_S0; // texture rows per unit of depth
    for (int py = s_y0; py < s_y1; py++)
    {
        int y = s_orient ? H - 1 - py : py; // logical row
        if (y < CRAWL_TOP)
            continue;
        float z = zk / (float)(y - CRAWL_HZ);
        int tr = (int)(scroll - (z - 1.f) * vk);
        if (tr < 0 || tr >= s_th || s_cx1[tr] > s_cx2[tr])
            continue;
        float a = (ztop - z) / (ztop - 1.f) * 1.5f; // fade towards the distance
        if (a > 1.f)
            a = 1.f;
        int ai = (int)(a * 256.f);
        if (ai <= 0)
            continue;
        const int c1 = s_cx1[tr], c2 = s_cx2[tr];
        memcpy(s_line + c1, &s_crawlTex[tr * W + c1], (size_t)(c2 - c1 + 1));
        // texture x = tx0 + x * dt (16.16 fixed point), only where 0 <= tx < W
        float dt = z / CRAWL_S0, tx0 = (W / 2) - (W / 2) * dt;
        int xa = (int)ceilf(((float)c1 - tx0) / dt), xb = (int)ceilf(((float)(c2 + 1) - tx0) / dt);
        if (xa < 0)
            xa = 0;
        if (xb > W)
            xb = W;
        int32_t t = (int32_t)((tx0 + (float)xa * dt) * 65536.f), dti = (int32_t)(dt * 65536.f);
        uint32_t *row = s_cur + (py - s_y0) * W;
        for (int x = xa; x < xb; x++, t += dti)
        {
            int ti = t >> 16;
            if (ti > c2)
                break;
            int cv = s_line[ti < c1 ? c1 : ti];
            if (cv < 10)
                continue;
            cv = cv * ai >> 8;
            uint32_t *p = s_orient ? row + (W - 1 - x) : row + x;
            uint32_t d = *p;
            int r = (int)((d >> 16) & 255), g = (int)((d >> 8) & 255), b = (int)(d & 255);
            r += (Y0 - r) * cv >> 8;
            g += (Y1 - g) * cv >> 8;
            b += (Y2 - b) * cv >> 8;
            *p = 0xFF000000u | (uint32_t)(r << 16) | (uint32_t)(g << 8) | (uint32_t)b;
        }
    }
}

// Region redrawn in every frame, physical coordinates: the cube (it stays
// within about 95 px of the centre in any position) and the text band.
#define CUB_X1 140
#define CUB_X2 339
#define CUB_Y1 34
#define CUB_Y2 237

// Physical row py: the columns redrawn there, rx1 > rx2 when none
static void row_span(int py, int *rx1, int *rx2)
{
    int y = s_orient ? H - 1 - py : py;
    if (y >= CRAWL_TOP)
    {
        *rx1 = 0;
        *rx2 = W - 1;
    }
    else if (py >= CUB_Y1 && py <= CUB_Y2)
    {
        *rx1 = CUB_X1;
        *rx2 = CUB_X2;
    }
    else
    {
        *rx1 = 1;
        *rx2 = 0;
    }
}

// Compose one frame band by band and write it to the frame buffer. All rows
// of a band are written over the union of their spans (the same every frame).
static void draw_frame(uint32_t *fb, float scroll)
{
    const uint32_t bg = BG | 0xFF000000u;
    int nb = 0;
    for (int yb = 0; yb < H; yb += BAND_ROWS)
    {
        s_y0 = yb;
        s_y1 = yb + BAND_ROWS < H ? yb + BAND_ROWS : H;
        int x1 = W, x2 = -1;
        for (int py = s_y0; py < s_y1; py++)
        {
            int a, b;
            row_span(py, &a, &b);
            if (a <= b)
            {
                if (a < x1) x1 = a;
                if (b > x2) x2 = b;
            }
        }
        if (x1 > x2)
            continue;
        s_cur = s_band[nb];
        nb ^= 1;
        const int w = x2 - x1 + 1, h = s_y1 - s_y0;
        for (int r = 0; r < h; r++)
        {
            uint32_t *p = s_cur + r * W + x1;
            for (int x = 0; x < w; x++)
                p[x] = bg;
        }
        raster_band();
        crawl_band(scroll);
        // waits for the other band buffer, if it is still in transfer
        LCD_DMA2D_CopyStart(s_cur + x1, fb + s_y0 * W + x1, w, h, W, W);
    }
    LCD_DMA2D_Wait();
}

//==============================================================================
//                       Music: an original fanfare in B flat
//==============================================================================
// Heroic march, 96 BPM, about 37 s, looped. 12 ticks = one beat.
enum
{
    R_ = 0,
    Eb2 = 39, F2 = 41, G2 = 43, A2 = 45, Bb2 = 46, C3 = 48,
    Bb3 = 58, C4 = 60, D4 = 62, Eb4 = 63, F4 = 65, G4 = 67, A4 = 69, Bb4 = 70,
    C5 = 72, D5 = 74, Eb5 = 75, F5 = 77, G5 = 79, A5 = 81, Bb5 = 82
};
static const SND_Note_t s_lead[] = {
    {F4, 4}, {G4, 4}, {A4, 4},                                  // pickup
    {Bb4, 12}, {F5, 24}, {Eb5, 6}, {D5, 6},                     // 1
    {C5, 9}, {D5, 3}, {Eb5, 12}, {D5, 12}, {Bb4, 12},           // 2
    {G5, 18}, {F5, 6}, {Eb5, 6}, {D5, 6}, {C5, 12},             // 3
    {D5, 36}, {F4, 4}, {G4, 4}, {A4, 4},                        // 4
    {Bb4, 12}, {F5, 24}, {G5, 6}, {A5, 6},                      // 5
    {Bb5, 18}, {A5, 6}, {G5, 12}, {F5, 12},                     // 6
    {Eb5, 9}, {F5, 3}, {G5, 12}, {F5, 12}, {A4, 12},            // 7
    {Bb4, 36}, {R_, 12},                                        // 8
    {D5, 12}, {Eb5, 12}, {F5, 24},                              // 9
    {Eb5, 12}, {D5, 12}, {C5, 24},                              // 10
    {Bb4, 12}, {C5, 12}, {D5, 12}, {Eb5, 12},                   // 11
    {F5, 36}, {F4, 4}, {G4, 4}, {A4, 4},                        // 12
    {Bb4, 12}, {F5, 12}, {Bb5, 24},                             // 13
    {Bb5, 48}, {R_, 24},                                        // 14
};
static const SND_Note_t s_harm[] = {
    {R_, 12},
    {D4, 48}, {Eb4, 24}, {D4, 24}, {Eb4, 48}, {F4, 36}, {R_, 12},
    {D4, 48}, {G4, 24}, {F4, 24}, {G4, 24}, {F4, 24}, {D4, 36}, {R_, 12},
    {Bb3, 24}, {C4, 24}, {Eb4, 48}, {D4, 24}, {Eb4, 24}, {C4, 36}, {R_, 12},
    {D4, 24}, {F4, 24}, {D4, 48}, {R_, 24},
};
static const SND_Note_t s_bass[] = {
    {F2, 12},
    {Bb2, 24}, {F2, 24}, {C3, 24}, {Bb2, 24}, {Eb2, 24}, {Eb2, 24}, {F2, 24}, {F2, 24},
    {Bb2, 24}, {F2, 24}, {G2, 24}, {F2, 24}, {Eb2, 24}, {F2, 24}, {Bb2, 24}, {Bb2, 12}, {R_, 12},
    {Bb2, 24}, {C3, 24}, {C3, 24}, {F2, 24}, {G2, 24}, {Eb2, 24}, {F2, 48},
    {Bb2, 24}, {Bb2, 24}, {Bb2, 48}, {R_, 24},
};
#define NN(a) (int)(sizeof(a) / sizeof(a[0]))
static const SND_Music_t s_fanfare = {{s_lead, s_harm, s_bass}, {NN(s_lead), NN(s_harm), NN(s_bass)}, 96};

//==============================================================================

#define EXIT_X 8
#define EXIT_Y 8
#define EXIT_W 96
#define EXIT_H 40

static void cube_start(void)
{
    s_orient = LCD_Get_Orientation() ? 1 : 0;
    make_texture();
    memset(s_m, 0, sizeof s_m);
    s_m[0][0] = s_m[1][1] = s_m[2][2] = 1.f;
    turn(0.45f, 0.6f); // start position: tilted to show three faces
}

float CUBE_Fps(uint32_t ms)
{
    cube_start();
    s_th = 0; // no crawl; CUBE_Proc makes it again
    LCD_FillAll(BG);
    LCD_Present();
    LCD_WaitForRedraw();
    const uint32_t t0 = HAL_GetTick();
    uint32_t n = 0, t;
    do
    {
        turn(0.004f, 0.012f);
        LCD_BeginFrame();
        setup_cube();
        draw_frame(LCD_BeginRaw(), 0); // waits until the previous frame is on the screen
        LCD_EndRawNoCopy(0, 0, W - 1, H - 1);
        LCD_EndFrame();
        n++;
        t = HAL_GetTick() - t0;
    } while (t < ms);
    return n * 1000.f / t;
}

void CUBE_Proc(void)
{
    TOUCH_WaitRelease();
    cube_start();

    UI_Button_t bexit = {.x = EXIT_X, .y = EXIT_Y, .w = EXIT_W, .h = EXIT_H, .label = "EXIT", .flags = UI_F_CENTER};
    LCD_BeginFrame();
    make_crawl();
    LCD_FillAll(BG);
    UI_DrawButton(&bexit, 0);
    LCD_EndFrame();
    const uint32_t t0 = HAL_GetTick();
    SND_MusicStart(&s_fanfare);

    float vx = 0.004f, vy = 0.012f; // spin about the screen x and y axes (rad per frame)
    int last_x = -1, last_y = -1;
    uint32_t t_fps = HAL_GetTick(), frames = 0;

    for (;;)
    {
        LCDPoint pt;
        if (TOUCH_Poll(&pt))
        {
            TOUCH_KeepAwake();
            if (last_x < 0 && pt.x >= EXIT_X - 4 && pt.x < EXIT_X + EXIT_W + 4 && pt.y < EXIT_Y + EXIT_H + 4)
            {
                UI_DrawButton(&bexit, 1);
                SND_MusicStop();
                TRACK_Beep(1);
                TOUCH_WaitRelease();
                break;
            }
            if (last_x >= 0)
            { // the finger drags the cube, release keeps the spin
                // the front of the cube follows the finger
                vy = 0.6f * vy - 0.4f * (pt.x - last_x) * 0.012f;
                vx = 0.6f * vx - 0.4f * (pt.y - last_y) * 0.012f;
            }
            last_x = pt.x;
            last_y = pt.y;
        }
        else
        {
            last_x = -1;
            // drift back to a calm spin
            vx += (0.004f - vx) * 0.02f;
            vy += (0.012f - vy) * 0.02f;
        }
        turn(vx, vy);

        LCD_BeginFrame();
        setup_cube();
        // the crawl, in front of the cube; starts again when it has gone
        float scroll = (float)(HAL_GetTick() - t0) * CRAWL_SPEED;
        const float zk = (float)(H - 1 - CRAWL_HZ), ztop = zk / (float)(CRAWL_TOP - CRAWL_HZ);
        const float span = (float)s_th + (ztop - 1.f) * zk / CRAWL_S0 + 40.f; // until the last line is gone
        scroll = fmodf(scroll, span) - 40.f;
        uint32_t *fb = LCD_BeginRaw();
        draw_frame(fb, scroll);
        // the region is redrawn whole in every frame: no copy between the buffers
        LCD_EndRawNoCopy(0, 0, W - 1, H - 1);

        frames++;
        uint32_t now = HAL_GetTick();
        if (now - t_fps >= 1000)
        {
            char s[16];
            snprintf(s, sizeof s, "%lu fps", (unsigned long)(frames * 1000 / (now - t_fps)));
            LCD_FillRect(LCD_MakePoint(400, 8), LCD_MakePoint(475, 24), BG);
            UI_Text(FONT_FRAN, 410, 10, s, UI_SUB);
            frames = 0;
            t_fps = now;
        }
        LCD_EndFrame(); // presented at the next vertical blank
        SND_MusicPoll();
        NET_Poll();     // web screen view
        SND_MusicPoll();
    }
    SND_MusicStop(); // (already stopped by EXIT)
    TOUCH_WaitRelease();
    TOUCH_KeepAwake();
}
