/**
 * On-board bridge PHY (Motorcomm YT8531SH, board Rev C) between the MAC's RGMII port
 * and the SFP cage's serial data pins.
 *
 * Two media modes, chosen by what is in the cage:
 *   SGMII       copper module in SGMII mode: 10/100/1000, the module tells
 *               the bridge which speed the cable side negotiated
 *   1000BASE-X  optical 1G module, or a copper module left at its default
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    BridgeModeNone,
    BridgeModeSgmii,
    BridgeMode1000X,
} BridgeMode;

/** Reset the bridge, check its ID and set the RGMII clock delays in use. */
bool bridge_init(void);
/** True if a supply dip has reset the bridge since it was last set up; sets its delays again. */
bool bridge_recover(void);
uint32_t bridge_id(void);
#define BRIDGE_ID 0x4F51E91Au /* YT8531S */

/* The RGMII clock delays inside the bridge, in its own steps (datasheet EXT 0xA003 and
 * 0xA001 bit 8). Transmit, on the MAC's TXC at 1 Gb/s: BRIDGE_TX_STEPS steps of about
 * 150 ps from 0. Receive, on the RXC it sends the MAC: BRIDGE_RX_STEPS steps, 0 to 1.8 ns
 * in 150 ps steps, then its 2 ns delay (1.9 ns) plus 0 to 15 steps, up to 4.15 ns. The
 * defaults are the usual RGMII-ID values (about 2 ns each way); the boot calibration
 * measures and replaces them. Kept for later bridge_init() and bridge_set_mode() calls. */
#define BRIDGE_TX_STEPS 16
#define BRIDGE_RX_STEPS 29
#define BRIDGE_TX_DEFAULT 13 /* 1.95 ns */
#define BRIDGE_RX_DEFAULT 13 /* 1.9 ns */
bool bridge_set_rgmii_delays(uint8_t tx_step, uint8_t rx_step);
uint16_t bridge_tx_delay_ps(uint8_t step);
uint16_t bridge_rx_delay_ps(uint8_t step);

/** Select the media mode (no-op if already active). */
bool bridge_set_mode(BridgeMode mode);

/** Loop the MAC's frames back to it inside the bridge (its digital loopback, the copper
 *  side forced to 1000 or 100 full duplex, as Linux's genphy_loopback does it): for the
 *  bring-up test and the RGMII calibration. bridge_loopback(false, ..) ends it; the
 *  next bridge_set_mode() sets the media mode up again. */
bool bridge_loopback(bool on, uint16_t mbps); /* 1000 or 100 */

/* Diagnostics (bring-up, console). Registers by space: BRIDGE_UTP / BRIDGE_SDS (the
 * copper and serial sides' MII registers, 0..31) and BRIDGE_EXT / BRIDGE_SDS_EXT (the
 * extended registers, 16-bit addresses, the common ones at 0xA000 in either). */
#define BRIDGE_UTP     0
#define BRIDGE_SDS     1
#define BRIDGE_EXT     2
#define BRIDGE_SDS_EXT 3
bool bridge_reg_read(uint8_t space, uint16_t reg, uint16_t* value);
bool bridge_reg_write(uint8_t space, uint16_t reg, uint16_t value);

/* The bridge's frame checker on what the MAC sends it over RGMII (in loopback): frames
 * that arrived intact (good CRC, 64..1518 bytes) and damaged ones (bad CRC, cut short,
 * no start-of-frame delimiter), since the start. */
bool bridge_rgmii_checker_start(void);
bool bridge_rgmii_checker_read(uint16_t* good, uint16_t* bad);

/** Power down the serial side (until the next bridge_set_mode). */
bool bridge_serdes_off(void);

/** Link state of the serial side. speed is 10/100/1000. */
bool bridge_link(uint16_t* speed, bool* full_duplex);

/** The serial side's state for a report: SDS status (MII 0x11: 10 link, 5:4 mode, 3:1
 *  transmit state, 0 sync), the module's code word (0x05), control (0x00) and the receive
 *  error count (0x15). False if the bridge did not answer. */
typedef struct {
    uint16_t status, partner, control, rx_errors;
} BridgeSerdes;
bool bridge_serdes_state(BridgeSerdes* s);
