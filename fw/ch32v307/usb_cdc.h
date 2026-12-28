/* USB serial port (CDC-ACM) on the CH32V307's high-speed USB controller (PB6/PB7 to the
 * USB-C port). Polled, like the rest of the firmware: usb_cdc_poll() is called from the
 * host read path and from every delay, often enough for USB's timing (the controller
 * NAKs the host until each event has been handled). */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Starts the controller. Needs the 25 MHz crystal (the USB PHY's PLL takes its 5 MHz
 * reference from it); returns false, leaving USB off, when the chip runs on its
 * internal oscillator. */
bool usb_cdc_init(void);

/* Leave the bus (the host sees an unplug) and stop the controller. */
void usb_cdc_stop(void);

void usb_cdc_poll(void);

/* Bytes received from the host (non-blocking). */
size_t usb_cdc_read(uint8_t* buf, size_t max);

/* Sends to the host; false (data dropped) when no terminal has the port open or the host
 * stops reading for 50 ms. */
bool usb_cdc_write(const uint8_t* data, size_t len);

/* Enumerated, configured, and a program on the host has the port open (DTR set). */
bool usb_cdc_open(void);

/* 0 until the host has configured the device, then 12 (full speed) or 480 (high speed). */
uint16_t usb_cdc_link(void);
