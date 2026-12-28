#include "usb_desc.h"

#include <string.h>

const uint8_t usb_dev_desc[18] = {
    18, 1, 0x00, 0x02, /* USB 2.0 */
    0x02, 0x00, 0x00, /* communications device; the interfaces say the rest */
    USB_EP0_SIZE,
    USB_VID & 0xFF, USB_VID >> 8, USB_PID & 0xFF, USB_PID >> 8,
    USB_BCD_DEVICE & 0xFF, USB_BCD_DEVICE >> 8,
    1, 2, 3, /* manufacturer, product, serial number strings */
    1, /* one configuration */
};

/* required of a device that can run at high speed: what it would be at the other speed */
const uint8_t usb_qual_desc[10] = {10, 6, 0x00, 0x02, 0x02, 0x00, 0x00, USB_EP0_SIZE, 1, 0};

static uint8_t cfg[USB_CONFIG_LEN];

const uint8_t* usb_config_desc(bool high_speed, uint8_t type, uint16_t* len) {
    uint16_t bulk = high_speed ? USB_BULK_HS : USB_BULK_FS;
    uint8_t ival = high_speed ? 8 : 16; /* 16 ms either way (high speed: 2^(8-1) x 125 us) */
    const uint8_t d[USB_CONFIG_LEN] = {
        9, type, USB_CONFIG_LEN, 0, 2, 1, 0, 0x80, 250, /* 2 interfaces, bus powered, 500 mA */
        /* interface 0: communications, abstract control model. Protocol 0, not 1 (AT
         * commands): modem managers then leave the port alone instead of probing it. */
        9, 4, 0, 0, 1, 0x02, 0x02, 0x00, 0,
        5, 0x24, 0x00, 0x10, 0x01, /* header, CDC 1.10 */
        5, 0x24, 0x01, 0x00, 1, /* call management: data on interface 1 */
        4, 0x24, 0x02, 0x02, /* ACM: line coding and control line state */
        5, 0x24, 0x06, 0, 1, /* union: interface 0 controls interface 1 */
        7, 5, USB_EP_NOTIFY, 3, 8, 0, ival,
        /* interface 1: data */
        9, 4, 1, 0, 2, 0x0A, 0, 0, 0,
        7, 5, USB_EP_OUT, 2, (uint8_t)(bulk & 0xFF), (uint8_t)(bulk >> 8), 0,
        7, 5, USB_EP_IN, 2, (uint8_t)(bulk & 0xFF), (uint8_t)(bulk >> 8), 0,
    };
    memcpy(cfg, d, sizeof(cfg));
    *len = USB_CONFIG_LEN;
    return cfg;
}

static uint8_t str[2 + 2 * 40];

const uint8_t* usb_string_desc(uint8_t index, const char* serial, uint16_t* len) {
    const char* s;
    switch(index) {
    case 0:
        str[0] = 4;
        str[1] = 3;
        str[2] = 0x09; /* US English */
        str[3] = 0x04;
        *len = 4;
        return str;
    case 1:
        s = USB_MANUFACTURER;
        break;
    case 2:
        s = USB_PRODUCT;
        break;
    case 3:
        s = serial;
        break;
    default:
        return NULL;
    }
    size_t n = strlen(s);
    if(n > 40) n = 40;
    str[0] = (uint8_t)(2 + 2 * n);
    str[1] = 3;
    for(size_t i = 0; i < n; i++) {
        str[2 + 2 * i] = (uint8_t)s[i];
        str[3 + 2 * i] = 0;
    }
    *len = str[0];
    return str;
}
