/* USB serial port (CDC-ACM) on the USBHS controller, polled. Register use follows WCH's
 * SimulateCDC example (EVT/EXAM/USB/USBHS/DEVICE), reduced to one data channel.
 *
 * Endpoints: 0 control (64 bytes); 1 IN interrupt, CDC notifications (declared, never
 * sent: the host does not need them); 2 OUT and 2 IN bulk, 512 bytes at high speed, 64 at
 * full speed. */
#include "usb_cdc.h"

#include <string.h>

#include "../../instrument/nuts_hal.h"
#include "ch32v30x.h"
#include "ch32v30x_usb.h"
#include "usb_desc.h"

#define EP_SIZE_MAX USB_BULK_HS
#define RX_RING 1024u
#define TX_TIMEOUT_MS 50u

/* the controller's DMA reads and writes these directly */
static __attribute__((aligned(4))) uint8_t ep0_buf[USB_EP0_SIZE];
static __attribute__((aligned(4))) uint8_t ep1_tx[8];
static __attribute__((aligned(4))) uint8_t ep2_rx[EP_SIZE_MAX];
static __attribute__((aligned(4))) uint8_t ep2_tx[EP_SIZE_MAX];

static uint8_t rx_ring[RX_RING];
static uint16_t rx_head, rx_tail; /* written by poll / read only: no interrupts */

static struct {
    bool started, high_speed, configured, dtr, tx_busy, rx_held, zlp;
    uint8_t addr, config, req_type, req;
    uint16_t req_len, req_value, req_index;
    const uint8_t* desc;
    uint16_t desc_left;
    uint8_t line_coding[7]; /* bits per second (LE), stop bits, parity, data bits */
    uint8_t reply[2];
    char serial[25];
} u;

#define TX_ACK(reg) (reg) = (uint8_t)(((reg) & ~USBHS_UEP_T_RES_MASK) | USBHS_UEP_T_RES_ACK)
#define TX_NAK(reg) (reg) = (uint8_t)(((reg) & ~USBHS_UEP_T_RES_MASK) | USBHS_UEP_T_RES_NAK)
#define RX_ACK(reg) (reg) = (uint8_t)(((reg) & ~USBHS_UEP_R_RES_MASK) | USBHS_UEP_R_RES_ACK)
#define RX_NAK(reg) (reg) = (uint8_t)(((reg) & ~USBHS_UEP_R_RES_MASK) | USBHS_UEP_R_RES_NAK)

static uint16_t ring_free(void) {
    return (uint16_t)(RX_RING - 1u - ((rx_head - rx_tail) & (RX_RING - 1u)));
}

static void endpoints_reset(void) {
    USBHSD->ENDP_CONFIG = USBHS_UEP1_T_EN | USBHS_UEP2_T_EN | USBHS_UEP2_R_EN;
    USBHSD->UEP0_MAX_LEN = USB_EP0_SIZE;
    USBHSD->UEP2_MAX_LEN = EP_SIZE_MAX;
    USBHSD->UEP0_DMA = (uint32_t)ep0_buf;
    USBHSD->UEP1_TX_DMA = (uint32_t)ep1_tx;
    USBHSD->UEP2_RX_DMA = (uint32_t)ep2_rx;
    USBHSD->UEP2_TX_DMA = (uint32_t)ep2_tx;
    USBHSD->UEP0_TX_LEN = 0;
    USBHSD->UEP0_TX_CTRL = USBHS_UEP_T_RES_NAK;
    USBHSD->UEP0_RX_CTRL = USBHS_UEP_R_RES_ACK;
    USBHSD->UEP1_TX_LEN = 0;
    USBHSD->UEP1_TX_CTRL = USBHS_UEP_T_RES_NAK;
    USBHSD->UEP2_TX_LEN = 0;
    USBHSD->UEP2_TX_CTRL = USBHS_UEP_T_RES_NAK; /* data toggles back to DATA0 */
    USBHSD->UEP2_RX_CTRL = USBHS_UEP_R_RES_ACK;
    u.tx_busy = false;
    u.rx_held = false;
}

bool usb_cdc_init(void) {
    if(!(RCC->CTLR & RCC_HSERDY)) return false; /* running on the internal oscillator */
    /* USB PHY PLL: 25 MHz crystal / 5 = 5 MHz reference (WCH's boards: 8 MHz / 2 = 4 MHz) */
    RCC_USBCLK48MConfig(RCC_USBCLK48MCLKSource_USBPHY);
    RCC_USBHSPLLCLKConfig(RCC_HSBHSPLLCLKSource_HSE);
    RCC_USBHSConfig(RCC_USBPLL_Div5);
    RCC_USBHSPLLCKREFCLKConfig(RCC_USBHSPLLCKREFCLK_5M);
    RCC_USBHSPHYPLLALIVEcmd(ENABLE);
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_USBHS, ENABLE);

    /* serial number: the chip's 96-bit unique ID (electronic signature, 0x1FFFF7E8) */
    const volatile uint32_t* uid = (const volatile uint32_t*)0x1FFFF7E8u;
    static const char hex[] = "0123456789ABCDEF";
    for(int w = 0; w < 3; w++) {
        uint32_t v = uid[w];
        for(int i = 0; i < 8; i++) u.serial[w * 8 + i] = hex[(v >> (28 - 4 * i)) & 0xF];
    }
    u.serial[24] = 0;
    static const uint8_t lc[7] = {0x00, 0x84, 0x03, 0x00, 0, 0, 8}; /* 230400 8N1 (unused) */
    memcpy(u.line_coding, lc, sizeof(lc));

    USBHSD->CONTROL = USBHS_UC_CLR_ALL | USBHS_UC_RESET_SIE;
    hal_delay_ms(1);
    USBHSD->CONTROL &= ~USBHS_UC_RESET_SIE;
    USBHSD->HOST_CTRL = USBHS_UH_PHY_SUSPENDM;
    /* INT_BUSY: the controller NAKs the host while an event is pending, so a polled
     * device is never overrun, only slower */
    USBHSD->CONTROL = USBHS_UC_DMA_EN | USBHS_UC_INT_BUSY | USBHS_UC_SPEED_HIGH;
    /* the event sources WCH's driver uses; the CPU interrupt itself stays disabled (the
     * flags are polled) */
    USBHSD->INT_EN = USBHS_UIE_SETUP_ACT | USBHS_UIE_TRANSFER | USBHS_UIE_DETECT | USBHS_UIE_SUSPEND;
    endpoints_reset();
    USBHSD->CONTROL |= USBHS_UC_DEV_PU_EN; /* D+ pull-up: the host sees the device */
    u.started = true;
    return true;
}

void usb_cdc_stop(void) {
    if(!u.started) return;
    USBHSD->CONTROL &= ~USBHS_UC_DEV_PU_EN; /* the host sees an unplug */
    hal_delay_ms(20);
    USBHSD->CONTROL = USBHS_UC_CLR_ALL | USBHS_UC_RESET_SIE;
    RCC_USBHSPHYPLLALIVEcmd(DISABLE);
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_USBHS, DISABLE);
    u.started = false;
}

uint16_t usb_cdc_link(void) {
    return u.started && u.configured ? (u.high_speed ? 480 : 12) : 0;
}

bool usb_cdc_open(void) {
    return u.started && u.configured && u.dtr;
}

/* ---- control endpoint ---------------------------------------------------- */

static void ep0_load(void) {
    uint16_t n = u.desc_left > USB_EP0_SIZE ? USB_EP0_SIZE : u.desc_left;
    memcpy(ep0_buf, u.desc, n);
    u.desc += n;
    u.desc_left = (uint16_t)(u.desc_left - n);
    USBHSD->UEP0_TX_LEN = n;
}

static void ep0_stall(void) {
    USBHSD->UEP0_TX_CTRL = USBHS_UEP_T_TOG_DATA1 | USBHS_UEP_T_RES_STALL;
    USBHSD->UEP0_RX_CTRL = USBHS_UEP_R_TOG_DATA1 | USBHS_UEP_R_RES_STALL;
}

/* halt or release a data endpoint (SET_FEATURE / CLEAR_FEATURE ENDPOINT_HALT) */
static bool ep_halt(uint8_t ep, bool halt) {
    switch(ep) {
    case USB_EP_IN:
        USBHSD->UEP2_TX_CTRL = halt ? USBHS_UEP_T_RES_STALL : USBHS_UEP_T_RES_NAK;
        if(!halt) u.tx_busy = false;
        return true;
    case USB_EP_OUT:
        USBHSD->UEP2_RX_CTRL = halt ? USBHS_UEP_R_RES_STALL : USBHS_UEP_R_RES_ACK;
        return true;
    case USB_EP_NOTIFY:
        USBHSD->UEP1_TX_CTRL = halt ? USBHS_UEP_T_RES_STALL : USBHS_UEP_T_RES_NAK;
        return true;
    default:
        return false;
    }
}

static void setup(void) {
    const uint8_t* s = ep0_buf;
    u.req_type = s[0];
    u.req = s[1];
    u.req_value = (uint16_t)(s[2] | s[3] << 8);
    u.req_index = (uint16_t)(s[4] | s[5] << 8);
    u.req_len = (uint16_t)(s[6] | s[7] << 8);
    USBHSD->UEP0_TX_CTRL = USBHS_UEP_T_TOG_DATA1 | USBHS_UEP_T_RES_NAK;
    USBHSD->UEP0_RX_CTRL = USBHS_UEP_R_TOG_DATA1 | USBHS_UEP_R_RES_NAK;

    const uint8_t* d = NULL;
    uint16_t dlen = 0;
    bool ok = true;
    uint8_t kind = u.req_type & 0x60, recipient = u.req_type & 0x1F;
    if(kind == 0x20) { /* CDC class requests */
        switch(u.req) {
        case 0x21: /* GET_LINE_CODING */
            d = u.line_coding;
            dlen = 7;
            break;
        case 0x20: /* SET_LINE_CODING: 7 bytes follow; the link ignores the rate */
        case 0x23: /* SEND_BREAK */
            break;
        case 0x22: /* SET_CONTROL_LINE_STATE: bit 0 = DTR, a program has the port open */
            u.dtr = (u.req_value & 1u) != 0;
            break;
        default:
            ok = false;
        }
    } else if(kind == 0x00) {
        switch(u.req) {
        case 6: { /* GET_DESCRIPTOR */
            uint8_t type = (uint8_t)(u.req_value >> 8), index = (uint8_t)u.req_value;
            u.high_speed = (USBHSD->SPEED_TYPE & USBHS_USB_SPEED_TYPE) == 1;
            switch(type) {
            case 1:
                d = usb_dev_desc;
                dlen = sizeof(usb_dev_desc);
                break;
            case 2:
                d = usb_config_desc(u.high_speed, 2, &dlen);
                break;
            case 3:
                d = usb_string_desc(index, u.serial, &dlen);
                ok = d != NULL;
                break;
            case 6:
                d = usb_qual_desc;
                dlen = sizeof(usb_qual_desc);
                break;
            case 7: /* other speed configuration */
                d = usb_config_desc(!u.high_speed, 7, &dlen);
                break;
            default:
                ok = false; /* BOS and the rest: not a USB 2.1 device */
            }
            break;
        }
        case 5: /* SET_ADDRESS: takes effect after the status stage */
            u.addr = (uint8_t)(u.req_value & 0x7F);
            break;
        case 8: /* GET_CONFIGURATION */
            u.reply[0] = u.config;
            d = u.reply;
            dlen = 1;
            break;
        case 9: /* SET_CONFIGURATION */
            u.config = (uint8_t)u.req_value;
            u.configured = u.config != 0;
            endpoints_reset();
            break;
        case 0: /* GET_STATUS */
            u.reply[0] = 0;
            u.reply[1] = 0;
            if(recipient == 2) {
                uint8_t ep = (uint8_t)u.req_index;
                if(ep == USB_EP_IN)
                    u.reply[0] = (USBHSD->UEP2_TX_CTRL & USBHS_UEP_T_RES_MASK) == USBHS_UEP_T_RES_STALL;
                else if(ep == USB_EP_OUT)
                    u.reply[0] = (USBHSD->UEP2_RX_CTRL & USBHS_UEP_R_RES_MASK) == USBHS_UEP_R_RES_STALL;
            }
            d = u.reply;
            dlen = 2;
            break;
        case 1: /* CLEAR_FEATURE */
        case 3: /* SET_FEATURE */
            if(recipient == 2 && u.req_value == 0)
                ok = ep_halt((uint8_t)u.req_index, u.req == 3);
            else
                ok = recipient == 0; /* remote wakeup, test mode: accepted, not used */
            break;
        case 10: /* GET_INTERFACE */
            u.reply[0] = 0;
            d = u.reply;
            dlen = 1;
            break;
        case 11: /* SET_INTERFACE: only alternate setting 0 exists */
            ok = u.req_value == 0;
            break;
        default:
            ok = false;
        }
    } else {
        ok = false;
    }

    if(!ok) {
        ep0_stall();
    } else if(u.req_type & 0x80) { /* data to the host, then a zero-length OUT status */
        if(dlen > u.req_len) dlen = u.req_len;
        u.zlp = dlen < u.req_len && dlen % USB_EP0_SIZE == 0;
        u.desc = d;
        u.desc_left = dlen;
        ep0_load();
        USBHSD->UEP0_TX_CTRL = USBHS_UEP_T_TOG_DATA1 | USBHS_UEP_T_RES_ACK;
    } else if(u.req_len) { /* data from the host (SET_LINE_CODING), then a zero-length IN */
        USBHSD->UEP0_RX_CTRL = USBHS_UEP_R_TOG_DATA1 | USBHS_UEP_R_RES_ACK;
    } else { /* no data stage: zero-length IN status */
        USBHSD->UEP0_TX_LEN = 0;
        USBHSD->UEP0_TX_CTRL = USBHS_UEP_T_TOG_DATA1 | USBHS_UEP_T_RES_ACK;
    }
}

static void ep0_in(void) {
    if((u.req_type & 0x80) && (u.desc_left || u.zlp)) { /* more of the data stage */
        if(!u.desc_left) u.zlp = false;
        ep0_load();
        USBHSD->UEP0_TX_CTRL ^= USBHS_UEP_T_TOG_DATA1;
        return;
    }
    if(u.req_type & 0x80) { /* data stage done: accept the host's zero-length status */
        USBHSD->UEP0_RX_CTRL = USBHS_UEP_R_TOG_DATA1 | USBHS_UEP_R_RES_ACK;
        TX_NAK(USBHSD->UEP0_TX_CTRL);
        return;
    }
    /* our status stage went out */
    if(u.req_type == 0x00 && u.req == 5) USBHSD->DEV_AD = u.addr;
    TX_NAK(USBHSD->UEP0_TX_CTRL);
    USBHSD->UEP0_RX_CTRL = USBHS_UEP_R_RES_ACK;
}

static void ep0_out(uint8_t st) {
    if(!(st & USBHS_UIS_TOG_OK)) return;
    if(!(u.req_type & 0x80) && u.req_len) { /* data stage of a host-to-device request */
        if((u.req_type & 0x60) == 0x20 && u.req == 0x20 && USBHSD->RX_LEN >= 7)
            memcpy(u.line_coding, ep0_buf, 7);
        RX_NAK(USBHSD->UEP0_RX_CTRL);
        USBHSD->UEP0_TX_LEN = 0;
        USBHSD->UEP0_TX_CTRL = USBHS_UEP_T_TOG_DATA1 | USBHS_UEP_T_RES_ACK;
    }
    /* else the host's status stage after an IN data stage: nothing to do */
}

/* ---- data endpoints ------------------------------------------------------ */

static void ep2_out(uint8_t st) {
    if(!(st & USBHS_UIS_TOG_OK)) return; /* a repeated packet: already taken */
    uint16_t n = USBHSD->RX_LEN;
    for(uint16_t i = 0; i < n && ring_free(); i++) {
        rx_ring[rx_head] = ep2_rx[i];
        rx_head = (uint16_t)((rx_head + 1u) & (RX_RING - 1u));
    }
    USBHSD->UEP2_RX_CTRL ^= USBHS_UEP_R_TOG_DATA1;
    if(ring_free() < EP_SIZE_MAX) { /* no room for another full packet: hold the host off */
        RX_NAK(USBHSD->UEP2_RX_CTRL);
        u.rx_held = true;
    }
}

static void ep2_in(void) {
    TX_NAK(USBHSD->UEP2_TX_CTRL);
    USBHSD->UEP2_TX_CTRL ^= USBHS_UEP_T_TOG_DATA1;
    u.tx_busy = false;
}

void usb_cdc_poll(void) {
    if(!u.started) return;
    for(int guard = 0; guard < 8; guard++) {
        uint8_t fg = USBHSD->INT_FG;
        if(fg & USBHS_UIF_TRANSFER) {
            uint8_t st = USBHSD->INT_ST;
            uint8_t ep = st & USBHS_UIS_ENDP_MASK;
            switch(st & USBHS_UIS_TOKEN_MASK) {
            case USBHS_UIS_TOKEN_IN:
                if(ep == 0)
                    ep0_in();
                else if(ep == 2)
                    ep2_in();
                else if(ep == 1)
                    TX_NAK(USBHSD->UEP1_TX_CTRL);
                break;
            case USBHS_UIS_TOKEN_OUT:
                if(ep == 0)
                    ep0_out(st);
                else if(ep == 2)
                    ep2_out(st);
                break;
            default:
                break;
            }
            USBHSD->INT_FG = USBHS_UIF_TRANSFER;
        } else if(fg & USBHS_UIF_SETUP_ACT) {
            setup();
            USBHSD->INT_FG = USBHS_UIF_SETUP_ACT;
        } else if(fg & USBHS_UIF_BUS_RST) {
            u.addr = u.config = 0;
            u.configured = u.dtr = false;
            USBHSD->DEV_AD = 0;
            endpoints_reset();
            USBHSD->INT_FG = USBHS_UIF_BUS_RST;
        } else if(fg & USBHS_UIF_SUSPEND) {
            USBHSD->INT_FG = USBHS_UIF_SUSPEND; /* bus-powered or not, nothing to save */
        } else {
            if(fg) USBHSD->INT_FG = fg;
            return;
        }
    }
}

size_t usb_cdc_read(uint8_t* buf, size_t max) {
    usb_cdc_poll();
    size_t n = 0;
    while(n < max && rx_tail != rx_head) {
        buf[n++] = rx_ring[rx_tail];
        rx_tail = (uint16_t)((rx_tail + 1u) & (RX_RING - 1u));
    }
    if(u.rx_held && ring_free() >= EP_SIZE_MAX) {
        u.rx_held = false;
        RX_ACK(USBHSD->UEP2_RX_CTRL);
    }
    return n;
}

static bool tx_wait(void) {
    uint32_t t0 = hal_ms();
    while(u.tx_busy) {
        usb_cdc_poll();
        if(hal_ms() - t0 > TX_TIMEOUT_MS) { /* the host stopped reading: drop */
            TX_NAK(USBHSD->UEP2_TX_CTRL);
            u.tx_busy = false;
            return false;
        }
    }
    return true;
}

bool usb_cdc_write(const uint8_t* data, size_t len) {
    if(!usb_cdc_open()) return false;
    uint16_t mps = u.high_speed ? USB_BULK_HS : USB_BULK_FS;
    bool zlp = false;
    while(len || zlp) {
        if(!tx_wait() || !usb_cdc_open()) return false;
        uint16_t k = len > mps ? mps : (uint16_t)len;
        memcpy(ep2_tx, data, k);
        data += k;
        len -= k;
        zlp = k == mps && len == 0; /* a full last packet: end the transfer with an empty one */
        USBHSD->UEP2_TX_LEN = k;
        u.tx_busy = true;
        TX_ACK(USBHSD->UEP2_TX_CTRL);
    }
    return tx_wait();
}
