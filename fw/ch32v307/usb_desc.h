/* USB descriptors of the Nuts board's serial port (CDC-ACM). Portable: the host tests
 * build this file too and check every length and field. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

/* pid.codes test VID/PID: fine for development, not for boards handed out. Before that,
 * request a project PID from pid.codes (free for open-source hardware). */
#define USB_VID 0x1209
#define USB_PID 0x0001
#define USB_BCD_DEVICE 0x0100

#define USB_EP0_SIZE 64
#define USB_EP_NOTIFY 0x81 /* CDC notifications, interrupt IN (never used, but required) */
#define USB_EP_OUT 0x02 /* data from the host, bulk OUT */
#define USB_EP_IN 0x82 /* data to the host, bulk IN */
#define USB_BULK_HS 512
#define USB_BULK_FS 64
#define USB_CONFIG_LEN 67

#define USB_MANUFACTURER "Nuts"
#define USB_PRODUCT "Nuts SFP Ethernet tester"

extern const uint8_t usb_dev_desc[18];
extern const uint8_t usb_qual_desc[10];

/* Configuration descriptor for full or high speed. type 2 = configuration, 7 = other
 * speed configuration (the descriptor of the speed not in use). Static buffer. */
const uint8_t* usb_config_desc(bool high_speed, uint8_t type, uint16_t* len);

/* String descriptor: 0 languages, 1 manufacturer, 2 product, 3 serial number (the
 * given ASCII text). NULL for an index that does not exist. Static buffer. */
const uint8_t* usb_string_desc(uint8_t index, const char* serial, uint16_t* len);
