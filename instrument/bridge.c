#include "bridge.h"
#include "nuts_hal.h"

/* Motorcomm YT8531SH (datasheet "YT8531SH / YT8531SC", chapter 6). Two sets of MII
 * registers, the copper side's (UTP) and the serial side's (SDS), chosen by EXT 0xA000
 * bit 1; extended registers through MII 0x1E (address) and 0x1F (data). Register use
 * checked against Linux's drivers/net/phy/motorcomm.c where it covers the same thing. */
#define MII_BMCR    0x00
#define MII_BMSR    0x01
#define MII_PHYID1  0x02
#define MII_PHYID2  0x03
#define MII_ADV     0x04
#define MII_LPA     0x05
#define SDS_STATUS  0x11 /* 15:14 speed, 13 duplex, 10 link (real time), 5:4 mode, 0 sync */
#define SDS_RXERR   0x15
#define MII_EXT_ADDR 0x1E
#define MII_EXT_DATA 0x1F

#define BMCR_RESET    0x8000
#define BMCR_LOOPBACK 0x4000
#define BMCR_ANEN     0x1000
#define BMCR_PDOWN    0x0800
#define BMCR_ANRST    0x0200
#define BMCR_1000_FD  0x0140 /* 1000 Mb/s, full duplex */
#define BMCR_100_FD   0x2100
#define BMSR_LINK     0x0004

#define EXT_SMI_SDS   0xA000 /* bit 1: the MII registers are the serial side's */
#define EXT_CHIP_CFG  0xA001
#define  CHIP_SW_RST_N   0x8000 /* low: whole-chip reset (also on a mode change) */
#define  CHIP_RXC_DLY_EN 0x0100 /* the 2 ns receive clock delay */
#define  CHIP_MODE_MASK  0x0007
#define  MODE_UTP_RGMII  0x0 /* copper to RGMII: the loopback */
#define  MODE_FIBER_RGMII 0x1 /* 1000BASE-X to RGMII */
#define  MODE_SGMAC_RGPHY 0x5 /* the serial side is the SGMII MAC, RGMII the PHY side */
#define EXT_RGMII_CFG1 0xA003
#define  RX_DELAY_SH     10 /* 13:10, about 150 ps a step */
#define  TX_DELAY_MASK   0x000F /* 3:0 at 1 Gb/s; 7:4 (100/10) left at its default */

/* UTP-side frame checker (EXT 0xA0, Pkg Cfg0): bit 15 enables it, bit 13 is the normal
 * (non-generator) data path; its counters clear when read */
#define EXT_PKG_CFG0     0x00A0
#define  PKG_CHK_EN      0x8000
#define  PKG_BP_GEN      0x2000
#define EXT_PKG_TX_VALID_HI 0x00AD /* frames from the MAC, good CRC, 64..1518 bytes */
#define EXT_PKG_TX_VALID_LO 0x00AE
#define EXT_PKG_TX_ERR      0x00B3 /* bad CRC */
#define EXT_PKG_TX_OS_BAD   0x00B4 /* too long, bad CRC */
#define EXT_PKG_TX_FRAG     0x00B5 /* too short, bad CRC */
#define EXT_PKG_TX_NOSFD    0x00B6 /* no start-of-frame delimiter */

static BridgeMode bridge_mode = BridgeModeNone;
static uint8_t tx_delay = BRIDGE_TX_DEFAULT, rx_delay = BRIDGE_RX_DEFAULT;
static uint32_t bridge_phy_id;
static int8_t space = -1; /* which MII registers are selected: BRIDGE_UTP, BRIDGE_SDS, -1 unknown */

static bool ext_read(uint16_t a, uint16_t* v) {
    return hal_mdio_write(MII_EXT_ADDR, a) && hal_mdio_read(MII_EXT_DATA, v);
}

static bool ext_write(uint16_t a, uint16_t v) {
    if(a == EXT_SMI_SDS || a == EXT_CHIP_CFG) space = -1; /* a mode change resets the chip */
    return hal_mdio_write(MII_EXT_ADDR, a) && hal_mdio_write(MII_EXT_DATA, v);
}

static bool select_space(int8_t s) {
    if(s == space) return true;
    if(!ext_write(EXT_SMI_SDS, s == BRIDGE_SDS ? 0x0002 : 0x0000)) return false;
    space = s;
    return true;
}

static bool mii_read(int8_t s, uint8_t reg, uint16_t* v) {
    return select_space(s) && hal_mdio_read(reg, v);
}

static bool mii_write(int8_t s, uint8_t reg, uint16_t v) {
    return select_space(s) && hal_mdio_write(reg, v);
}

uint32_t bridge_id(void) {
    return bridge_phy_id;
}

uint16_t bridge_tx_delay_ps(uint8_t step) {
    return (uint16_t)(150u * (step < BRIDGE_TX_STEPS ? step : BRIDGE_TX_STEPS - 1));
}

uint16_t bridge_rx_delay_ps(uint8_t step) {
    if(step >= BRIDGE_RX_STEPS) step = BRIDGE_RX_STEPS - 1;
    return step < 13 ? (uint16_t)(150u * step) : (uint16_t)(1900u + 150u * (step - 13u));
}

/* the delays into the chip: RX steps 0..12 are the delay train alone, 13..28 the 2 ns delay
 * plus the train (Linux's yt8531 rx delay table) */
static bool apply_delays(void) {
    uint16_t cfg, chip;
    uint8_t rx_en = rx_delay >= 13, rx_sel = (uint8_t)(rx_en ? rx_delay - 13 : rx_delay);
    if(!ext_read(EXT_RGMII_CFG1, &cfg) || !ext_read(EXT_CHIP_CFG, &chip)) return false;
    cfg = (uint16_t)((cfg & ~((0xFu << RX_DELAY_SH) | TX_DELAY_MASK)) | ((uint16_t)rx_sel << RX_DELAY_SH) | tx_delay);
    chip = (uint16_t)((chip & ~CHIP_RXC_DLY_EN) | (rx_en ? CHIP_RXC_DLY_EN : 0) | CHIP_SW_RST_N);
    return ext_write(EXT_RGMII_CFG1, cfg) && ext_write(EXT_CHIP_CFG, chip);
}

/* A module that starts can pull the 3.3 V supply low enough to reset the bridge (measured:
 * 1.9 V for about 1 ms, once a second for several seconds) but not the MCU. The delay
 * register is then back at its default: everything has to be set up again. */
static bool was_reset(void) {
    uint16_t cfg, want = (uint16_t)((((rx_delay >= 13 ? rx_delay - 13u : rx_delay) & 0xFu) << RX_DELAY_SH) | tx_delay);
    if(!ext_read(EXT_RGMII_CFG1, &cfg)) return true;
    return (cfg & ((0xFu << RX_DELAY_SH) | TX_DELAY_MASK)) != want;
}

/* the chip mode (EXT 0xA001 2:0); a change resets the chip, which keeps its EXT settings */
static bool chip_mode(uint16_t mode) {
    uint16_t chip;
    if(!ext_read(EXT_CHIP_CFG, &chip)) return false;
    if((chip & CHIP_MODE_MASK) != mode) {
        if(!ext_write(EXT_CHIP_CFG, (uint16_t)((chip & ~CHIP_MODE_MASK) | mode | CHIP_SW_RST_N))) return false;
        hal_delay_ms(20);
    }
    return apply_delays();
}

bool bridge_init(void) {
    uint16_t id1 = 0, id2 = 0;
    bridge_mode = BridgeModeNone;
    hal_bridge_reset();
    hal_delay_ms(20);
    space = -1;
    /* both register sets carry the same ID */
    if(!hal_mdio_read(MII_PHYID1, &id1) || !hal_mdio_read(MII_PHYID2, &id2)) return false;
    bridge_phy_id = ((uint32_t)id1 << 16) | id2;
    if(bridge_phy_id != BRIDGE_ID) return false;
    /* The RGMII clock delays the bridge adds: about 2 ns each way by default, so the board
     * needs no length-matched delay traces; the boot calibration measures them instead
     * (bridge_set_rgmii_delays). */
    return apply_delays();
}

bool bridge_recover(void) {
    if(!was_reset()) return false;
    space = -1;
    bridge_mode = BridgeModeNone;
    apply_delays();
    return true;
}

bool bridge_set_rgmii_delays(uint8_t tx, uint8_t rx) {
    tx_delay = tx < BRIDGE_TX_STEPS ? tx : BRIDGE_TX_STEPS - 1;
    rx_delay = rx < BRIDGE_RX_STEPS ? rx : BRIDGE_RX_STEPS - 1;
    return apply_delays(); /* in effect at once (Linux sets them with no reset after) */
}

bool bridge_set_mode(BridgeMode mode) {
    if(mode == BridgeModeNone) return false;
    bridge_recover();
    if(mode == bridge_mode) return true;
    if(!chip_mode(mode == BridgeModeSgmii ? MODE_SGMAC_RGPHY : MODE_FIBER_RGMII)) return false;
    /* Serial side: auto-negotiation on, powered up. In SGMII mode the bridge plays the
     * MAC role and takes speed and duplex from the module's PHY; in 1000BASE-X mode it
     * advertises full duplex. */
    if(mode == BridgeMode1000X && !mii_write(BRIDGE_SDS, MII_ADV, 0x0020)) return false;
    if(!mii_write(BRIDGE_SDS, MII_BMCR, BMCR_ANEN | BMCR_ANRST | BMCR_1000_FD)) return false;
    bridge_mode = mode;
    return true;
}

bool bridge_loopback(bool on, uint16_t mbps) {
    uint16_t v;
    if(!on) {
        if(!mii_read(BRIDGE_UTP, MII_BMCR, &v)) return false;
        return mii_write(BRIDGE_UTP, MII_BMCR, (uint16_t)(v & ~BMCR_LOOPBACK));
    }
    /* copper to RGMII, the copper side forced to the speed, full duplex, then its loopback
     * bit; Linux (genphy_loopback) then waits up to 0.5 s for the link bit. The copper
     * pins are unconnected on this board and take no part. */
    bridge_recover();
    bridge_mode = BridgeModeNone; /* not one of ours: bridge_set_mode sets up again */
    if(!chip_mode(MODE_UTP_RGMII)) return false;
    uint16_t bmcr = mbps == 100 ? BMCR_100_FD : BMCR_1000_FD;
    if(!mii_write(BRIDGE_UTP, MII_BMCR, (uint16_t)(bmcr | BMCR_LOOPBACK))) return false;
    for(int i = 0; i < 100; i++) {
        if(mii_read(BRIDGE_UTP, MII_BMSR, &v) && mii_read(BRIDGE_UTP, MII_BMSR, &v) && (v & BMSR_LINK)) break;
        hal_delay_ms(5);
    }
    return true; /* whether frames come back is for the caller to measure */
}

bool bridge_reg_read(uint8_t s, uint16_t reg, uint16_t* v) {
    if(s == BRIDGE_UTP || s == BRIDGE_SDS) return reg < 32 && mii_read((int8_t)s, (uint8_t)reg, v);
    if(s == BRIDGE_EXT || s == BRIDGE_SDS_EXT)
        return select_space(s == BRIDGE_SDS_EXT ? BRIDGE_SDS : BRIDGE_UTP) && ext_read(reg, v);
    return false;
}

bool bridge_reg_write(uint8_t s, uint16_t reg, uint16_t v) {
    if(s == BRIDGE_UTP || s == BRIDGE_SDS) return reg < 32 && mii_write((int8_t)s, (uint8_t)reg, v);
    if(s == BRIDGE_EXT || s == BRIDGE_SDS_EXT)
        return select_space(s == BRIDGE_SDS_EXT ? BRIDGE_SDS : BRIDGE_UTP) && ext_write(reg, v);
    return false;
}

/* ---- diagnostics: the bridge's frame checker (datasheet 6.4.5, 6.4.18..27) ---- */

bool bridge_rgmii_checker_start(void) {
    uint16_t v, d;
    if(!select_space(BRIDGE_UTP) || !ext_read(EXT_PKG_CFG0, &v)) return false;
    if(!ext_write(EXT_PKG_CFG0, (uint16_t)(v | PKG_CHK_EN | PKG_BP_GEN))) return false;
    /* reading clears them */
    return ext_read(EXT_PKG_TX_VALID_HI, &d) && ext_read(EXT_PKG_TX_VALID_LO, &d) && ext_read(EXT_PKG_TX_ERR, &d) &&
           ext_read(EXT_PKG_TX_OS_BAD, &d) && ext_read(EXT_PKG_TX_FRAG, &d) && ext_read(EXT_PKG_TX_NOSFD, &d);
}

bool bridge_rgmii_checker_read(uint16_t* good, uint16_t* bad) {
    uint16_t hi, lo, e[4];
    if(!select_space(BRIDGE_UTP) || !ext_read(EXT_PKG_TX_VALID_HI, &hi) || !ext_read(EXT_PKG_TX_VALID_LO, &lo))
        return false;
    *good = hi ? 0xFFFF : lo;
    if(!bad) return true;
    for(int i = 0; i < 4; i++)
        if(!ext_read((uint16_t)(EXT_PKG_TX_ERR + i), &e[i])) return false;
    uint32_t b = (uint32_t)e[0] + e[1] + e[2] + e[3];
    *bad = b > 0xFFFF ? 0xFFFF : (uint16_t)b;
    return true;
}

bool bridge_serdes_off(void) {
    uint16_t v;
    if(bridge_mode == BridgeModeNone) return true; /* never powered up by us */
    bool ok = mii_read(BRIDGE_SDS, MII_BMCR, &v) && mii_write(BRIDGE_SDS, MII_BMCR, (uint16_t)(v | BMCR_PDOWN));
    bridge_mode = BridgeModeNone; /* the next bridge_set_mode reconfigures and powers it up */
    return ok;
}

bool bridge_link(uint16_t* speed, bool* full_duplex) {
    uint16_t v = 0;
    static const uint16_t speeds[4] = {10, 100, 1000, 0};
    if(!mii_read(BRIDGE_SDS, SDS_STATUS, &v) || !(v & 0x0400)) return false;
    if(speed) *speed = speeds[(v >> 14) & 3];
    /* 1000BASE-X is always full duplex here (nothing else is offered), but the bit follows the
     * link by up to 0.5 s: taken at its word, the MAC holds its frames back for incoming ones */
    if(full_duplex) *full_duplex = bridge_mode == BridgeMode1000X || (v & 0x2000) != 0;
    return true;
}

bool bridge_serdes_state(BridgeSerdes* s) {
    return mii_read(BRIDGE_SDS, SDS_STATUS, &s->status) && mii_read(BRIDGE_SDS, MII_LPA, &s->partner) &&
           mii_read(BRIDGE_SDS, MII_BMCR, &s->control) && mii_read(BRIDGE_SDS, SDS_RXERR, &s->rx_errors);
}
