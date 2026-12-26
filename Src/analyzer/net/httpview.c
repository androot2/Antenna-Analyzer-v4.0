// Screen view web server on port 80 (lwIP raw TCP API, no OS).
//   GET /          page with a canvas (httpview_page.html)
//   GET /fb?s=N    the displayed frame, RLE-compressed RGB565;
//                  204 if the screen has not changed since frame N,
//                  503 while another client's frame is still being sent.
//   GET /t?d=D&x=X&y=Y  touch from the browser: D 1 = finger down or moving,
//                  0 = released; X, Y in screen pixels as the browser shows
//                  them. Answer 204.
//   GET /k?c=C&d=D key from the browser: C one of L R U D S P (arrows, space,
//                  P), D 1 = down (repeated while held), 0 = up. Answer 204.
// Responses carry "X-View: N" (HTTPV_SetView): the page turns the picture.
//
// Frame format (little endian): "EUFB", u16 width, u16 height, u32 frame
// number, u32 data length, then per line: header byte h, count = (h & 127) + 1;
// h & 128: count literal colours follow (u16 each), else one u16 colour
// repeated count times. Lines never share a run.

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "stm32f7xx_hal.h"
#include "lwip/tcp.h"
#include "../lcd/LCD.h"
#include "net.h"
#include "httpview_page.h"
#include "../lcd/touch.h"

#define SCR_W 480
#define SCR_H 272
#define ENC_LINE_MAX (2 * SCR_W + SCR_W / 128 + 2) // worst-case encoded line
#define ENC_MAX (16 + SCR_H * ENC_LINE_MAX)
#define NCONN 4
#define REQ_MAX 320
#define IDLE_POLLS 10 // x 1 s without progress -> drop the connection

static uint8_t s_enc[ENC_MAX] __attribute__((section(".user_sdram"), aligned(4)));
// written by DMA2D: whole cache lines (32 bytes), invalidated after each transfer
static uint16_t s_line[SCR_W] __attribute__((aligned(32)));
static uint8_t s_encBusy; // s_enc is referenced by queued TCP data
static uint8_t s_view;    // HTTPV_SetView

// Keys from the page; a held key is dropped after KEY_TIMEOUT_MS without news
#define KEY_TIMEOUT_MS 2500
static volatile uint8_t s_keyHeld, s_keyLatch;
static volatile uint32_t s_keyT;

uint8_t HTTPV_Keys(void)
{
    if (s_keyHeld && HAL_GetTick() - s_keyT > KEY_TIMEOUT_MS)
        s_keyHeld = 0;
    uint8_t k = s_keyHeld | s_keyLatch;
    s_keyLatch = 0;
    return k;
}

void HTTPV_SetView(int view)
{
    s_view = (uint8_t)(view != 0);
}

static void set_key(char c, int down)
{
    static const char codes[] = "LRUDSP";
    const char *p = c ? strchr(codes, c) : NULL;
    if (!p)
        return;
    uint8_t bit = (uint8_t)(1u << (p - codes));
    if (down)
    {
        s_keyHeld |= bit;
        s_keyLatch |= bit; // a quick press is seen even if released at once
        s_keyT = HAL_GetTick();
    }
    else
        s_keyHeld &= (uint8_t)~bit;
}

typedef struct
{
    struct tcp_pcb *pcb;
    const uint8_t *data; // not yet queued response body
    uint32_t left;
    char req[REQ_MAX];
    uint16_t reqlen;
    uint8_t used, answered, ownsEnc, idle;
} conn_t;
static conn_t s_conn[NCONN];

// ---------------------------------------------------------------------------
// Frame encoder

static uint8_t *rle_line(uint8_t *o, const uint16_t *p, int n)
{
    int i = 0;
    while (i < n)
    {
        uint16_t c = p[i];
        int r = 1;
        while (i + r < n && r < 128 && p[i + r] == c)
            r++;
        if (r >= 3)
        {
            *o++ = (uint8_t)(r - 1);
            *o++ = (uint8_t)c;
            *o++ = (uint8_t)(c >> 8);
            i += r;
            continue;
        }
        int s = i, k = 0;
        while (i < n && k < 128)
        {
            if (i + 2 < n && p[i] == p[i + 1] && p[i] == p[i + 2])
                break; // a run starts here
            i++;
            k++;
        }
        *o++ = (uint8_t)(0x80 | (k - 1));
        for (int j = 0; j < k; j++)
        {
            *o++ = (uint8_t)p[s + j];
            *o++ = (uint8_t)(p[s + j] >> 8);
        }
    }
    return o;
}

static void put32(uint8_t *o, uint32_t v)
{
    o[0] = (uint8_t)v;
    o[1] = (uint8_t)(v >> 8);
    o[2] = (uint8_t)(v >> 16);
    o[3] = (uint8_t)(v >> 24);
}

// Encode the displayed buffer into s_enc, return its length
static uint32_t encode_frame(void)
{
    int rot = LCD_Get_Orientation() != 0; // 180 degrees: undo it for the browser
    uint32_t seq;
    uint8_t *o;
    int tries = 0;
    do
    {
        seq = LCD_GetFlipCount();
        const uint32_t *fb = (const uint32_t *)LCD_GetFrontBuffer();
        o = s_enc + 16;
        for (int y = 0; y < SCR_H; y++)
        {
            const uint32_t *src = fb + (rot ? (SCR_H - 1 - y) : y) * SCR_W;
            // DMA2D converts the line to RGB565 (the frame buffer is not
            // cached: reading it pixel by pixel would be slow)
            LCD_DMA2D_ToRGB565(src, s_line, SCR_W);
            if (rot)
                for (int i = 0, j = SCR_W - 1; i < j; i++, j--)
                {
                    uint16_t t = s_line[i];
                    s_line[i] = s_line[j];
                    s_line[j] = t;
                }
            o = rle_line(o, s_line, SCR_W);
        }
    } while (seq != LCD_GetFlipCount() && ++tries < 2); // swapped meanwhile: once more

    uint32_t len = (uint32_t)(o - s_enc);
    memcpy(s_enc, "EUFB", 4);
    s_enc[4] = (uint8_t)SCR_W;
    s_enc[5] = (uint8_t)(SCR_W >> 8);
    s_enc[6] = (uint8_t)SCR_H;
    s_enc[7] = (uint8_t)(SCR_H >> 8);
    put32(s_enc + 8, seq);
    put32(s_enc + 12, len - 16);
    return len;
}

// ---------------------------------------------------------------------------
// Connections

static void conn_free(conn_t *c)
{
    if (c->ownsEnc)
        s_encBusy = 0;
    memset(c, 0, sizeof(*c));
}

static void conn_detach(struct tcp_pcb *pcb)
{
    tcp_arg(pcb, NULL);
    tcp_recv(pcb, NULL);
    tcp_sent(pcb, NULL);
    tcp_err(pcb, NULL);
    tcp_poll(pcb, NULL, 0);
}

static err_t conn_abort(conn_t *c)
{
    struct tcp_pcb *pcb = c->pcb;
    conn_detach(pcb);
    conn_free(c); // tcp_abort drops the queued data that points into s_enc
    tcp_abort(pcb);
    return ERR_ABRT;
}

static err_t conn_close(conn_t *c)
{
    struct tcp_pcb *pcb = c->pcb;
    conn_detach(pcb);
    conn_free(c);
    if (tcp_close(pcb) != ERR_OK)
    {
        tcp_abort(pcb);
        return ERR_ABRT;
    }
    return ERR_OK;
}

// Queue as much of the body as lwIP accepts
static void pump(conn_t *c)
{
    struct tcp_pcb *pcb = c->pcb;
    while (c->left)
    {
        uint32_t room = tcp_sndbuf(pcb);
        if (room == 0 || tcp_sndqueuelen(pcb) >= TCP_SND_QUEUELEN - 4)
            break;
        uint32_t n = c->left < room ? c->left : room;
        if (tcp_write(pcb, c->data, (u16_t)n, c->left > n ? TCP_WRITE_FLAG_MORE : 0) != ERR_OK)
            break; // out of segments: retried from the sent callback
        c->data += n;
        c->left -= n;
    }
    tcp_output(pcb);
}

// Close once everything has been sent and acknowledged (the body is sent
// without copying, so its memory must stay untouched until then)
static err_t check_done(conn_t *c)
{
    if (c->answered && c->left == 0 && c->pcb->unsent == NULL && c->pcb->unacked == NULL)
        return conn_close(c);
    return ERR_OK;
}

static void respond(conn_t *c, const char *status, const char *type, const void *body, uint32_t len)
{
    char h[200];
    int n;
    if (type)
        n = snprintf(h, sizeof(h), "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %lu\r\n"
                                   "Cache-Control: no-store\r\nX-View: %u\r\nConnection: close\r\n\r\n",
                     status, type, (unsigned long)len, (unsigned)s_view);
    else
        n = snprintf(h, sizeof(h), "HTTP/1.1 %s\r\nContent-Length: 0\r\nCache-Control: no-store\r\n"
                                   "Connection: close\r\n\r\n",
                     status);
    tcp_write(c->pcb, h, (u16_t)n, TCP_WRITE_FLAG_COPY | (len ? TCP_WRITE_FLAG_MORE : 0));
    c->data = (const uint8_t *)body;
    c->left = body ? len : 0;
}

static void handle_request(conn_t *c)
{
    char *path = c->req + 4;
    if (strncmp(c->req, "GET ", 4) != 0)
    {
        respond(c, "405 Method Not Allowed", NULL, NULL, 0);
        return;
    }
    char *e = strchr(path, ' ');
    if (e)
        *e = 0;

    if (strcmp(path, "/") == 0 || strcmp(path, "/index.html") == 0)
        respond(c, "200 OK", "text/html; charset=utf-8", s_page, sizeof(s_page) - 1);
    else if (strncmp(path, "/fb", 3) == 0)
    {
        const char *q = strstr(path, "s=");
        long have = q ? strtol(q + 2, NULL, 10) : -1;
        if (have >= 0 && (uint32_t)have == LCD_GetFlipCount())
            respond(c, "204 No Content", NULL, NULL, 0);
        else if (s_encBusy)
            respond(c, "503 Busy", NULL, NULL, 0);
        else
        {
            uint32_t len = encode_frame();
            s_encBusy = 1;
            c->ownsEnc = 1;
            respond(c, "200 OK", "application/octet-stream", s_enc, len);
        }
    }
    else if (strncmp(path, "/t?", 3) == 0)
    {
        const char *d = strstr(path, "d="), *x = strstr(path, "x="), *y = strstr(path, "y=");
        if (d && x && y)
        {
            long xi = strtol(x + 2, NULL, 10), yi = strtol(y + 2, NULL, 10);
            if (xi >= 0 && xi < SCR_W && yi >= 0 && yi < SCR_H)
                TOUCH_SetVirtual(d[2] != '0', (int)xi, (int)yi);
            else
                TOUCH_SetVirtual(0, 0, 0);
        }
        respond(c, "204 No Content", NULL, NULL, 0);
    }
    else if (strncmp(path, "/k?", 3) == 0)
    {
        const char *k = strstr(path, "c="), *d = strstr(path, "d=");
        if (k && d)
            set_key(k[2], d[2] != '0');
        respond(c, "204 No Content", NULL, NULL, 0);
    }
    else
        respond(c, "404 Not Found", NULL, NULL, 0);
}

static err_t on_recv(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err)
{
    conn_t *c = (conn_t *)arg;
    if (!c)
    {
        if (p)
        {
            tcp_recved(pcb, p->tot_len);
            pbuf_free(p);
        }
        return ERR_OK;
    }
    if (!p) // the browser closed its side
    {
        if (!c->answered)
            return conn_close(c);
        return check_done(c); // else finish sending first
    }
    if (err != ERR_OK)
    {
        pbuf_free(p);
        return err;
    }
    tcp_recved(pcb, p->tot_len);
    c->idle = 0;
    if (!c->answered)
    {
        uint16_t n = p->tot_len;
        if (n > REQ_MAX - 1 - c->reqlen)
            n = REQ_MAX - 1 - c->reqlen;
        pbuf_copy_partial(p, c->req + c->reqlen, n, 0);
        c->reqlen += n;
        c->req[c->reqlen] = 0;
        if (strstr(c->req, "\r\n\r\n") || c->reqlen >= REQ_MAX - 1)
        {
            c->answered = 1;
            handle_request(c);
            pump(c);
        }
    }
    pbuf_free(p);
    return check_done(c);
}

static err_t on_sent(void *arg, struct tcp_pcb *pcb, u16_t len)
{
    conn_t *c = (conn_t *)arg;
    (void)pcb;
    (void)len;
    if (!c)
        return ERR_OK;
    c->idle = 0;
    pump(c);
    return check_done(c);
}

static err_t on_poll(void *arg, struct tcp_pcb *pcb)
{
    conn_t *c = (conn_t *)arg;
    if (!c)
    {
        tcp_abort(pcb);
        return ERR_ABRT;
    }
    if (++c->idle > IDLE_POLLS)
        return conn_abort(c);
    pump(c);
    return check_done(c);
}

static void on_err(void *arg, err_t err)
{
    (void)err;
    if (arg) // the pcb is already gone
        conn_free((conn_t *)arg);
}

static err_t on_accept(void *arg, struct tcp_pcb *pcb, err_t err)
{
    (void)arg;
    if (err != ERR_OK || !pcb)
        return ERR_VAL;
    conn_t *c = NULL;
    for (int i = 0; i < NCONN; i++)
        if (!s_conn[i].used)
        {
            c = &s_conn[i];
            break;
        }
    if (!c)
    {
        tcp_abort(pcb);
        return ERR_ABRT;
    }
    memset(c, 0, sizeof(*c));
    c->used = 1;
    c->pcb = pcb;
    tcp_arg(pcb, c);
    tcp_recv(pcb, on_recv);
    tcp_sent(pcb, on_sent);
    tcp_err(pcb, on_err);
    tcp_poll(pcb, on_poll, 2); // every 2 x 0.5 s
    tcp_nagle_disable(pcb);
    return ERR_OK;
}

void HTTPV_Init(void)
{
    static uint8_t done;
    if (done)
        return;
    struct tcp_pcb *pcb = tcp_new();
    if (!pcb)
        return;
    if (tcp_bind(pcb, IP_ANY_TYPE, 80) != ERR_OK)
    {
        tcp_close(pcb);
        return;
    }
    struct tcp_pcb *l = tcp_listen_with_backlog(pcb, NCONN);
    if (!l)
    {
        tcp_close(pcb);
        return;
    }
    tcp_accept(l, on_accept);
    done = 1;
}
