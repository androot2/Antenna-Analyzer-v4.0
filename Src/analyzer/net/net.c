// Ethernet for the STM32F746G-Discovery: LAN8742A PHY over RMII, legacy HAL ETH
// driver (polling, no interrupts) and lwIP in NO_SYS mode.
//
// DMA descriptors and buffers live in SDRAM, which the MPU maps non-cacheable,
// so no D-cache maintenance is needed.

#include <string.h>
#include <stdio.h>
#include "stm32f7xx_hal.h"
#include "config.h"
#include "net.h"

#include "lwip/init.h"
#include "lwip/netif.h"
#include "lwip/timeouts.h"
#include "lwip/dhcp.h"
#include "lwip/autoip.h"
#include "lwip/etharp.h"
#include "netif/ethernet.h"

#define LAN8742_ADDR 0      // PHY address on the Discovery board
#define LAN8742_SCSR 0x1F   // special control/status: bits 4..2 = speed/duplex

#define LINK_CHECK_MS 250
#define RX_PER_POLL 16

static ETH_HandleTypeDef heth;
static ETH_DMADescTypeDef s_rxDesc[ETH_RXBUFNB] __attribute__((section(".user_sdram"), aligned(4)));
static ETH_DMADescTypeDef s_txDesc[ETH_TXBUFNB] __attribute__((section(".user_sdram"), aligned(4)));
static uint8_t s_rxBuf[ETH_RXBUFNB][ETH_RX_BUF_SIZE] __attribute__((section(".user_sdram"), aligned(4)));
static uint8_t s_txBuf[ETH_TXBUFNB][ETH_TX_BUF_SIZE] __attribute__((section(".user_sdram"), aligned(4)));

static struct netif s_netif;
static uint8_t s_mac[6];

enum
{
    NET_OFF = 0,  // never started
    NET_RUN,      // running
    NET_STOPPED,  // started once, now stopped by the setting
    NET_FAILED    // ETH init failed (no PHY clock ...), not retried
};
static int s_state = NET_OFF;
static uint8_t s_inPoll;
static uint8_t s_linkUp;
static uint32_t s_linkTick;

static char s_status[40];
static uint32_t s_statusSeq;

#define UID_W(i) (((const volatile uint32_t *)UID_BASE)[i])

// ---------------------------------------------------------------------------
// lwIP platform hooks

u32_t sys_now(void)
{
    return HAL_GetTick();
}

uint32_t NET_Rand(void)
{
    static uint32_t x;
    if (x == 0)
        x = UID_W(0) ^ UID_W(1) ^ UID_W(2) ^ HAL_GetTick() ^ 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return x;
}

// ---------------------------------------------------------------------------
// HAL ETH low level

void HAL_ETH_MspInit(ETH_HandleTypeDef *h)
{
    GPIO_InitTypeDef g = {0};
    (void)h;
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOG_CLK_ENABLE();

    // RMII: PA1 REF_CLK, PA2 MDIO, PA7 CRS_DV, PC1 MDC, PC4 RXD0, PC5 RXD1,
    //       PG11 TX_EN, PG13 TXD0, PG14 TXD1
    g.Mode = GPIO_MODE_AF_PP;
    g.Pull = GPIO_NOPULL;
    g.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    g.Alternate = GPIO_AF11_ETH;
    g.Pin = GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_7;
    HAL_GPIO_Init(GPIOA, &g);
    g.Pin = GPIO_PIN_1 | GPIO_PIN_4 | GPIO_PIN_5;
    HAL_GPIO_Init(GPIOC, &g);
    g.Pin = GPIO_PIN_11 | GPIO_PIN_13 | GPIO_PIN_14;
    HAL_GPIO_Init(GPIOG, &g);

    __HAL_RCC_ETH_CLK_ENABLE();
}

static struct pbuf *low_level_input(void)
{
    if (HAL_ETH_GetReceivedFrame(&heth) != HAL_OK)
        return NULL;

    uint32_t len = heth.RxFrameInfos.length;
    __IO ETH_DMADescTypeDef *d = heth.RxFrameInfos.FSRxDesc;
    struct pbuf *p = NULL;

    if (len > 0 && len <= 1536)
        p = pbuf_alloc(PBUF_RAW, (u16_t)len, PBUF_POOL);
    if (p)
    {
        // A frame may span several DMA buffers, a pbuf chain several pool buffers
        uint8_t *buf = (uint8_t *)d->Buffer1Addr;
        uint32_t boff = 0;
        for (struct pbuf *q = p; q; q = q->next)
        {
            uint32_t left = q->len, poff = 0;
            while (left + boff > ETH_RX_BUF_SIZE)
            {
                uint32_t n = ETH_RX_BUF_SIZE - boff;
                memcpy((uint8_t *)q->payload + poff, buf + boff, n);
                d = (ETH_DMADescTypeDef *)d->Buffer2NextDescAddr;
                buf = (uint8_t *)d->Buffer1Addr;
                left -= n;
                poff += n;
                boff = 0;
            }
            memcpy((uint8_t *)q->payload + poff, buf + boff, left);
            boff += left;
        }
    }

    // Give the descriptors back to the DMA (also when the frame was dropped)
    d = heth.RxFrameInfos.FSRxDesc;
    for (uint32_t i = 0; i < heth.RxFrameInfos.SegCount; i++)
    {
        d->Status |= ETH_DMARXDESC_OWN;
        d = (ETH_DMADescTypeDef *)d->Buffer2NextDescAddr;
    }
    heth.RxFrameInfos.SegCount = 0;
    __DSB();
    if (heth.Instance->DMASR & ETH_DMASR_RBUS)
    {
        heth.Instance->DMASR = ETH_DMASR_RBUS;
        heth.Instance->DMARPDR = 0;
    }
    return p;
}

// Wait (shortly) until the DMA has released a TX descriptor
static int tx_desc_free(__IO ETH_DMADescTypeDef *d)
{
    uint32_t t0 = HAL_GetTick();
    while (d->Status & ETH_DMATXDESC_OWN)
    {
        if (HAL_GetTick() - t0 > 3)
            return 0;
    }
    return 1;
}

static err_t low_level_output(struct netif *n, struct pbuf *p)
{
    (void)n;
    __IO ETH_DMADescTypeDef *d = heth.TxDesc;
    err_t err = ERR_OK;
    uint32_t flen = 0, boff = 0;

    if (!tx_desc_free(d))
    {
        err = ERR_USE;
        goto out;
    }
    uint8_t *buf = (uint8_t *)d->Buffer1Addr;
    for (struct pbuf *q = p; q; q = q->next)
    {
        uint32_t left = q->len, poff = 0;
        while (left + boff > ETH_TX_BUF_SIZE)
        {
            uint32_t k = ETH_TX_BUF_SIZE - boff;
            memcpy(buf + boff, (uint8_t *)q->payload + poff, k);
            d = (ETH_DMADescTypeDef *)d->Buffer2NextDescAddr;
            if (!tx_desc_free(d))
            {
                err = ERR_USE;
                goto out;
            }
            buf = (uint8_t *)d->Buffer1Addr;
            left -= k;
            poff += k;
            flen += k;
            boff = 0;
        }
        memcpy(buf + boff, (uint8_t *)q->payload + poff, left);
        boff += left;
        flen += left;
    }
    __DSB(); // frame data written before the descriptor is handed over
    HAL_ETH_TransmitFrame(&heth, flen);
    __DSB();
    heth.Instance->DMATPDR = 0; // poll demand again, after OWN is surely visible

out:
    if (heth.Instance->DMASR & ETH_DMASR_TUS)
    {
        heth.Instance->DMASR = ETH_DMASR_TUS;
        heth.Instance->DMATPDR = 0;
    }
    return err;
}

static err_t eth_netif_init(struct netif *n)
{
    n->hostname = "eu1ky";
    n->name[0] = 'e';
    n->name[1] = '0';
    n->output = etharp_output;
    n->linkoutput = low_level_output;
    n->hwaddr_len = ETH_HWADDR_LEN;
    memcpy(n->hwaddr, s_mac, 6);
    n->mtu = 1500;
    n->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP;
    return ERR_OK;
}

// Locally administered MAC address derived from the chip's unique ID
static void make_mac(void)
{
    uint32_t a = UID_W(0), b = UID_W(1), c = UID_W(2);
    uint32_t h = a ^ ((b << 7) | (b >> 25)) ^ ((c << 13) | (c >> 19));
    s_mac[0] = 0x02;
    s_mac[1] = (uint8_t)((a >> 24) ^ (b >> 16) ^ c);
    s_mac[2] = (uint8_t)(h >> 24);
    s_mac[3] = (uint8_t)(h >> 16);
    s_mac[4] = (uint8_t)(h >> 8);
    s_mac[5] = (uint8_t)h;
}

static void phy_write(uint16_t reg, uint32_t val)
{
    HAL_ETH_WritePHYRegister(&heth, reg, val);
}

static uint32_t phy_read(uint16_t reg)
{
    uint32_t v = 0;
    if (HAL_ETH_ReadPHYRegister(&heth, reg, &v) != HAL_OK)
        return 0;
    return v;
}

// ---------------------------------------------------------------------------

static void set_status(const char *s)
{
    if (strcmp(s, s_status) != 0)
    {
        strncpy(s_status, s, sizeof(s_status) - 1);
        s_status[sizeof(s_status) - 1] = 0;
        s_statusSeq++;
    }
}

static void update_status(void)
{
    switch (s_state)
    {
    case NET_RUN:
        if (!s_linkUp)
            set_status("LAN: no cable");
        else if (ip4_addr_isany_val(*netif_ip4_addr(&s_netif)))
            set_status("LAN: waiting for address");
        else
        {
            char t[40];
            snprintf(t, sizeof(t), "http://%s", ip4addr_ntoa(netif_ip4_addr(&s_netif)));
            set_status(t);
        }
        break;
    case NET_FAILED:
        set_status("LAN: Ethernet init failed");
        break;
    default:
        set_status("");
        break;
    }
}

static void net_start(void)
{
    if (s_state == NET_STOPPED)
    {
        HAL_ETH_Start(&heth);
        netif_set_up(&s_netif);
        dhcp_start(&s_netif);
        s_state = NET_RUN;
        return;
    }

    make_mac();
    memset(&heth, 0, sizeof(heth));
    heth.Instance = ETH;
    heth.Init.MACAddr = s_mac;
    // Auto-negotiation is restarted below and followed in NET_Poll, because
    // the HAL would otherwise block here for seconds waiting for a cable.
    heth.Init.AutoNegotiation = ETH_AUTONEGOTIATION_DISABLE;
    heth.Init.Speed = ETH_SPEED_100M;
    heth.Init.DuplexMode = ETH_MODE_FULLDUPLEX;
    heth.Init.PhyAddress = LAN8742_ADDR;
    heth.Init.RxMode = ETH_RXPOLLING_MODE;
    heth.Init.ChecksumMode = ETH_CHECKSUM_BY_HARDWARE;
    heth.Init.MediaInterface = ETH_MEDIA_INTERFACE_RMII;
    if (HAL_ETH_Init(&heth) != HAL_OK)
    {
        s_state = NET_FAILED;
        return;
    }
    HAL_ETH_DMATxDescListInit(&heth, s_txDesc, &s_txBuf[0][0], ETH_TXBUFNB);
    HAL_ETH_DMARxDescListInit(&heth, s_rxDesc, &s_rxBuf[0][0], ETH_RXBUFNB);

    phy_write(PHY_BCR, PHY_AUTONEGOTIATION | PHY_RESTART_AUTONEGOTIATION);

    static uint8_t lwip_ready;
    if (!lwip_ready)
    {
        lwip_init();
        lwip_ready = 1;
    }
    netif_add_noaddr(&s_netif, NULL, eth_netif_init, ethernet_input);
    netif_set_default(&s_netif);
    netif_set_up(&s_netif);
    dhcp_start(&s_netif);
    HTTPV_Init();

    HAL_ETH_Start(&heth);
    s_linkUp = 0;
    s_linkTick = HAL_GetTick();
    s_state = NET_RUN;
}

static void net_stop(void)
{
    dhcp_release_and_stop(&s_netif);
    autoip_stop(&s_netif);
    netif_set_link_down(&s_netif);
    netif_set_down(&s_netif);
    HAL_ETH_Stop(&heth);
    s_linkUp = 0;
    s_state = NET_STOPPED;
}

// Follow the PHY link state and set the MAC speed/duplex to the negotiated one
static void check_link(void)
{
    uint32_t bsr = phy_read(PHY_BSR);
    int up = (bsr & PHY_LINKED_STATUS) && (bsr & PHY_AUTONEGO_COMPLETE);
    if (up && !s_linkUp)
    {
        uint32_t sp = (phy_read(LAN8742_SCSR) >> 2) & 7;
        heth.Init.Speed = (sp & 2) ? ETH_SPEED_100M : ETH_SPEED_10M;
        heth.Init.DuplexMode = (sp & 4) ? ETH_MODE_FULLDUPLEX : ETH_MODE_HALFDUPLEX;
        HAL_ETH_Stop(&heth);
        HAL_ETH_ConfigMAC(&heth, NULL);
        HAL_ETH_Start(&heth);
        s_linkUp = 1;
        netif_set_link_up(&s_netif);
    }
    else if (!up && s_linkUp)
    {
        s_linkUp = 0;
        netif_set_link_down(&s_netif);
    }
}

void NET_Poll(void)
{
    if (s_inPoll)
        return;
    s_inPoll = 1;

    int en = CFG_GetParam(CFG_PARAM_HTTP_ENABLE) == 1;
    if (en && (s_state == NET_OFF || s_state == NET_STOPPED))
        net_start();
    else if (!en && s_state == NET_RUN)
        net_stop();

    if (s_state == NET_RUN)
    {
        for (int i = 0; i < RX_PER_POLL; i++)
        {
            struct pbuf *p = low_level_input();
            if (!p)
                break;
            if (s_netif.input(p, &s_netif) != ERR_OK)
                pbuf_free(p);
        }
        if (HAL_GetTick() - s_linkTick >= LINK_CHECK_MS)
        {
            s_linkTick = HAL_GetTick();
            check_link();
        }
        sys_check_timeouts();
    }
    update_status();
    s_inPoll = 0;
}

int NET_IsActive(void)
{
    return s_state == NET_RUN;
}

const char *NET_StatusText(void)
{
    return s_status;
}

uint32_t NET_StatusSeq(void)
{
    return s_statusSeq;
}
