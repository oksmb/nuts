/**
 * Hardware abstraction for the Nuts instrument core.
 *
 * Everything above this header is portable C with no interrupts and no OS:
 * the core polls. Implementations: fw/ch32v307 (the real board) and
 * tests/sim_hal.c (simulated board and LAN for the host tests).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ---- time --------------------------------------------------------------- */
uint32_t hal_ms(void); /* milliseconds since boot, wraps */
uint32_t hal_cycles(void); /* free running counter for sub-ms timing */
uint32_t hal_cycles_per_us(void);
void hal_delay_ms(uint32_t ms);
uint32_t hal_random(void);
void hal_uid(uint8_t out[3]); /* stable per board, for the MAC address */

/* ---- hosts: the Flipper (UART) and a computer (USB), independent of each other */
typedef enum {
    HalHostNone = 0,
    HalHostFlipper,
    HalHostUsb,
} HalHost;
size_t hal_host_read(HalHost from, uint8_t* buf, size_t max); /* non blocking */
bool hal_host_write(HalHost to, const uint8_t* data, size_t len); /* false: some was dropped */
bool hal_host_attached(void); /* a program has the USB serial port open (a terminal, the laptop tool) */
HalHost hal_host_kind(void); /* who is there, for the LEDs: a Flipper before a computer */

/* ---- power -------------------------------------------------------------- */
bool hal_usb_power(void); /* 5 V present on the USB-C port */
uint16_t hal_usb_current_ma(void); /* what the USB-C source offers: 0 (none), 500, 1500 or 3000 */

/* ---- board health (bring-up test) ---------------------------------------- */
bool hal_crystal_ok(void); /* the core runs from the 25 MHz crystal, not its internal oscillator */
/* The MCU's flash/RAM split is an option-byte setting: how much of each this chip has now. */
void hal_mem_split(uint16_t* flash_kb, uint16_t* ram_kb);
/* Leave the firmware for the chip's ROM boot loader (USB or UART, for wchisp), as if BOOT0
 * had been high at reset. Only a reset or a power cycle comes back. */
void hal_enter_bootloader(void);
uint16_t hal_usb_data(void); /* USB data link: 0 not enumerated, 12 full speed, 480 high speed */

/* ---- LEDs --------------------------------------------------------------- */
void hal_led_status(bool on);
void hal_led_link(bool on);
/* the board's RGB LEDs (Rev C: five Wurth 1312020030000 along the top edge, 0 at the left),
 * 0..255 a channel, scaled down by the HAL's brightness cap */
#define HAL_RGB_N 5
#define HAL_RGB_DEFAULT_CAP 16
void hal_rgb(uint8_t i, uint8_t r, uint8_t g, uint8_t b);
void hal_rgb_frame(const uint8_t rgb[HAL_RGB_N][3]); /* batched single-frame update */
void hal_rgb_brightness(uint8_t cap); /* 0..255 master brightness scale */
uint8_t hal_rgb_get_brightness(void);

/* ---- non-volatile board preferences (persisted in MCU flash) ------------ */
/* False if nothing of exactly this length was saved, or it does not check. */
bool hal_nv_load(void* data, size_t len);
/* No flash write if it is what is there already. */
void hal_nv_save(const void* data, size_t len);

/* ---- SFP cage ----------------------------------------------------------- */
void hal_sfp_power(bool on); /* module supply load switch */
bool hal_sfp_powered(void); /* true when the module supply load switch is enabled */
bool hal_sfp_fault(void); /* true when U4 (TPS2553) asserts overcurrent FAULT */
bool hal_sfp_present(void); /* MOD_ABS low */
void hal_sfp_tx_disable(bool disable); /* high holds a copper module's PHY in reset */
/* SFF-8431 rate selects: RS0 the module's receive path, RS1 its transmit path; high asks
 * for the 10G rate, low for the reduced one. Low by default: the bridge's serial link
 * runs at 1.25 GBd. Applied while the module is powered (taken low while it is off). */
void hal_sfp_rate_select(bool rs0, bool rs1);
void hal_sfp_rate_get(bool* rs0, bool* rs1);
bool hal_sfp_los(void); /* RX_LOS */
/* cage I2C bus, 7 bit addresses */
bool hal_i2c_probe(uint8_t addr);
bool hal_i2c_write(uint8_t addr, const uint8_t* data, size_t len);
bool hal_i2c_read(uint8_t addr, const uint8_t* wr, size_t wr_len, uint8_t* rd, size_t rd_len);

/* ---- on-board bridge PHY (YT8531SH), clause 22 MDIO --------------------- */
void hal_bridge_reset(void); /* hardware reset pulse */
bool hal_mdio_read(uint8_t reg, uint16_t* value);
bool hal_mdio_write(uint8_t reg, uint16_t value);

/* ---- Ethernet MAC ------------------------------------------------------- */
bool hal_mac_init(const uint8_t mac[6]); /* promiscuous, receiving everything */
void hal_mac_set_speed(uint16_t mbps, bool full_duplex); /* follow the link */
bool hal_mac_tx(const uint8_t* frame, size_t len);
size_t hal_mac_rx(uint8_t* buf, size_t max); /* 0 if nothing waiting */
/* the MAC's own counters since power-up: frames sent, frames received intact, frames
 * received damaged (bad CRC or alignment; the MAC drops those) */
typedef struct {
    uint32_t tx_frames, rx_frames, rx_bad;
    /* frames the receive ring returned with an error, by kind (HAL_RXE_...; a frame can
     * count under several); frames the MAC missed for want of a buffer or FIFO room */
    uint32_t rx_err, rx_kind[5], rx_missed;
} HalMacStats;
#define HAL_RXE_CRC      0
#define HAL_RXE_RXER     1 /* the PHY signalled a receive error (RX_CTL) */
#define HAL_RXE_OVERFLOW 2
#define HAL_RXE_LENGTH   3 /* too long, late collision, watchdog, dribble, descriptor */
#define HAL_RXE_OTHER    4
void hal_mac_stats(HalMacStats* s);
/* RGMII transmit timing at the MAC: TXC inverted, and a delay of 0..7 steps */
void hal_mac_tx_timing(bool invert, uint8_t delay);
uint32_t hal_chip_id(void); /* the MCU's silicon revision, for the bring-up report */
/* the MAC's 125 MHz: the MCU's own PLL (true, the default) or PB1 (false; Rev A boards fed the
 * old bridge's CLK125 there through R23; Rev C leaves PB1 open); restarts the MAC. False if the clock or the MAC did not
 * come up. */
bool hal_mac_clock(bool internal);
bool hal_mac_clock_internal(void);
/* the MAC's DMA: burst length 1 (the reset default, as WCH's driver leaves it) or 32 beats
 * (fixed, address-aligned bursts, as ST's driver for the same MAC sets it); receive in
 * store-and-forward mode (whole frames into the FIFO first) or cut-through */
void hal_mac_dma(bool burst32, bool rx_store_forward);
/* hal_mac_rx returns damaged frames as well (for comparing them with what was sent);
 * returns the previous setting */
bool hal_mac_rx_keep_errors(bool keep);
