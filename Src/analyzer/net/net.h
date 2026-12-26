// Ethernet (LAN8742A over RMII) + lwIP, polled without an OS.
// Switched on/off by CFG_PARAM_HTTP_ENABLE; serves the screen view (httpview.c).
#ifndef NET_H_
#define NET_H_

#include <stdint.h>

// Call often (Sleep() does). Starts or stops Ethernet when the setting changes,
// receives frames, runs lwIP timers and the web server.
void NET_Poll(void);

// 1 while Ethernet is running (Sleep() then polls every millisecond)
int NET_IsActive(void);

// Short status for the main menu: "" when disabled, else "LAN: no cable",
// "LAN: waiting for address", "http://192.168.1.20" ...
const char *NET_StatusText(void);

// Changes whenever NET_StatusText() changes
uint32_t NET_StatusSeq(void);

// Web server (httpview.c)
void HTTPV_Init(void);

// Keys from the web page (GET /k), bit mask of HTTPV_KEY_*
#define HTTPV_KEY_LEFT 0x01
#define HTTPV_KEY_RIGHT 0x02
#define HTTPV_KEY_UP 0x04
#define HTTPV_KEY_DOWN 0x08
#define HTTPV_KEY_SPACE 0x10
#define HTTPV_KEY_P 0x20
// Keys held now, plus keys pressed and released since the last call
uint8_t HTTPV_Keys(void);

// How the page shows the screen: 0 landscape, 1 portrait (turned clockwise,
// the left edge of the screen on top)
void HTTPV_SetView(int view);

#endif
