/**
 * RGMII timing between the MCU's MAC and the bridge, measured rather than assumed.
 *
 * Both directions run through the bridge's digital loopback. Transmit: every combination
 * of the MAC's TXC polarity and delay step (0..7) with the bridge's 16 transmit delay steps
 * (about 150 ps each) is tried; the bridge's own frame checker counts what arrives intact.
 * The middle of the widest clean window is used. Receive: with that transmit setting, the
 * bridge's 29 receive delay steps (0 to 4.15 ns) are tried with frames looped back to the
 * MAC; the middle of the widest clean window is used.
 *
 * Runs at boot (under a second), in the bring-up test, which shows the grid, and from the
 * console's rgmii command. Leaves the chosen settings in place and the bridge out of
 * loopback (bridge_set_mode sets the media mode up again).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "bridge.h"
#include "nuts_hal.h"

#define RGMII_TX_FRAMES 16 /* per transmit setting */
#define RGMII_RX_FRAMES 16 /* per receive setting */
#define RGMII_LONG_FRAMES 16 /* 1514-byte frames, the check of the 1G data path */
#define RGMII_PATTERN_MIX 0x100 /* rgmii_tx_pattern: the calibration's mixed frame */

typedef struct {
    /* [MAC TXC inverted][MAC delay step][bridge TX delay step]: frames of RGMII_TX_FRAMES
     * that did not reach the bridge intact (missing or damaged) */
    uint8_t bad[2][8][BRIDGE_TX_STEPS];
    bool tx_ok; /* a clean transmit setting exists and is in use */
    bool invert;
    uint8_t step, tx_delay; /* the MAC's step, the bridge's step */
    uint8_t tx_width; /* clean bridge steps in the window chosen */
    /* per bridge RX delay step: frames of RGMII_RX_FRAMES that did not come back intact */
    uint8_t rx_bad[BRIDGE_RX_STEPS];
    bool rx_ok;
    uint8_t rx_delay, rx_width;
    /* 1514-byte frames back intact at 1G with the settings chosen, of RGMII_LONG_FRAMES:
     * all of them, or the data path runs at 100M (inst_data_path) */
    uint8_t rx_long;
} RgmiiCal;

/** Needs the bridge and the MAC up (bridge_init, hal_mac_init). False if no clean
 * transmit or receive setting was found (the defaults are left in place for that side). */
bool rgmii_calibrate(RgmiiCal* c);

/** With the bridge in loopback: n (up to 255) 512-byte frames to the bridge at the setting
 * in use, every payload byte `pattern` (or RGMII_PATTERN_MIX): how many did not arrive
 * intact. A byte's low nibble goes out on TXD0..3 at the rising clock edge, the high
 * nibble at the falling one, so 0x01 toggles TXD0 alone at the full rate and 0x0F all
 * four together. */
uint8_t rgmii_tx_pattern(uint16_t pattern, uint8_t n);

/** The calibration as text (grids, settings used), \n line ends. */
void rgmii_text(const RgmiiCal* c, char* buf, size_t size);

/* ---- receive analysis through the bridge's loopback (bridge_loopback(true) first) ---- */

#define RGMII_LOOP_LENS   6
#define RGMII_LOOP_FRAMES 16 /* per length */
extern const uint16_t rgmii_loop_lens[RGMII_LOOP_LENS]; /* 64 .. 1514 bytes */

typedef struct {
    uint8_t ok[RGMII_LOOP_LENS], damaged[RGMII_LOOP_LENS], lost[RGMII_LOOP_LENS];
    uint16_t shorter; /* damaged frames that came back shorter than sent */
    uint16_t short_by[4]; /* ... by 1-3 bytes, 4-15, 16-255, 256 or more */
    uint32_t flips[8]; /* wrong bits in damaged frames, by bit position in the byte */
    uint16_t first_lo, first_hi; /* range of the first wrong byte's offset (0xFFFF: none) */
    HalMacStats before, after; /* the MAC's counters around the sweep */
} RgmiiLoop;

/** RGMII_LOOP_FRAMES frames of each length out and back, every payload byte `pattern`
 * (or RGMII_PATTERN_MIX); damaged frames are compared with what was sent. */
void rgmii_loop_sweep(RgmiiLoop* r, uint16_t pattern);

/** n frames of len bytes out and back: how many came back intact. */
uint8_t rgmii_loop_count(uint16_t pattern, uint16_t len, uint8_t n);
