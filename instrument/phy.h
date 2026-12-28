/**
 * Diagnostic PHY abstraction.
 *
 * The PHY sits inside the copper SFP module and is driven purely through its
 * management registers. Two backends:
 *
 *  - Marvell 88E1111 (classic 10/100/1000 copper SFP): link, partner
 *    abilities, downshift, VCT cable test, receive error counters.
 *  - Generic IEEE 802.3 clause 45 (multi-gig SFP+ modules, 1G/2.5G/5G/10G):
 *    link, partner abilities, SNR margin, PCS error counters. Uses standard
 *    registers only, plus two well known vendor status registers to read the
 *    resolved speed (Aquantia, Marvell 88X33x0).
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "sfp.h"
#include "../nuts/proto/nuts_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

/* speed / ability bits: shared with the front panel */
#define NUTS_SPD_10H   NP_SPD_10H
#define NUTS_SPD_10F   NP_SPD_10F
#define NUTS_SPD_100H  NP_SPD_100H
#define NUTS_SPD_100F  NP_SPD_100F
#define NUTS_SPD_1000H NP_SPD_1000H
#define NUTS_SPD_1000F NP_SPD_1000F
#define NUTS_SPD_2500  NP_SPD_2500
#define NUTS_SPD_5000  NP_SPD_5000
#define NUTS_SPD_10000 NP_SPD_10000
#define NUTS_SPD_ALL   NP_SPD_ALL

typedef enum {
    NutsPhyNone = 0,
    NutsPhyM88E1111, /* Marvell Alaska 1G (0x01410CCx, direct I2C C22) */
    NutsPhyC45, /* generic clause 45 multi-gig PHY */
    NutsPhyAqr, /* Aquantia / Marvell AQrate (AQR113C..., full L1 cable lab) */
    NutsPhyM88X3310, /* Marvell Alaska X 88X3310 (0x002B09Ax, direct I2C C45) */
    NutsPhyCux3510c, /* Marvell CUX3510C (0x002B0BCC, RollBall with *.xx64 guard) */
    NutsPhyOptical, /* optical SFP/SFP+ (1000BASE-X + SFF-8472 DOM, no copper PHY) */
    NutsPhyBcm84891, /* Broadcom BCM84891L (0x3590508x, RollBall V13 + MDIO Cmd Handler + ECD) */
} NutsPhyKind;

typedef struct {
    NutsPhyKind kind;
    SfpMdio mdio;
    uint32_t id;
    uint32_t supported; /* NUTS_SPD_* the PHY can do */
    uint32_t advertised; /* what was last programmed */
    uint32_t caps; /* NP_CAP_* verified capabilities for this chipset */
    const char* name;
} NutsPhy;

typedef struct {
    bool link;
    bool an_done;
    uint16_t speed; /* Mbit/s, 0 if unknown */
    bool full_duplex;
    int8_t mdix; /* 1 = crossed (MDI-X), 0 = straight, -1 unknown */
    int8_t master; /* 1 = master, 0 = slave, -1 unknown / n/a */
    bool downshift; /* gigabit advertised by both, but link fell back */
    int8_t length_class; /* 88E1111 DSP estimate: 0 <50m .. 4 >140m, -1 n/a */
    /* per-pair details from the PHY's gigabit receiver (88E1111, 1G link) */
    bool pairs_valid;
    uint8_t polarity_rev; /* bit n: pair n is connected with reversed polarity */
    bool swap_cd; /* pairs 4,5 and 7,8 are swapped */
    uint8_t skew_ns[4]; /* arrival time difference between pairs, 8 ns steps */
    uint32_t lp_adv; /* link partner abilities, NUTS_SPD_* */
    bool lp_valid;
    bool snr_valid;
    int16_t snr_db_x10[4]; /* per pair operating SNR margin (0.1 dB, multi-gig) */
    bool snr_min_valid;
    int16_t snr_min_db_x10[4]; /* per pair minimum SNR margin (1.0089..8C, 0.1 dB) */
    bool abs_snr_valid;
    int16_t abs_snr_db_x10[4]; /* Marvell 88X3310 absolute 4-pair SNR (1.C013..16, 0.1 dB) */
    bool skew_valid;
    int16_t skew_x10_ns[4]; /* relative skew vs A in 0.1 ns (baud-scaled, 1.0091..92) */
    bool swap_valid;
    uint8_t pair_swap; /* 1.0082 bits 1:0: 0=CDAB, 1=BADC, 2=DCBA, 3=ABCD */
    bool backoff_valid;
    uint8_t tx_backoff_db; /* local TX power backoff in dB (1.0083 bits 12:10 * 2) */
    uint8_t lp_backoff_db; /* partner TX power backoff in dB (1.0083 bits 15:13 * 2) */
    bool active_len_valid;
    uint16_t active_len_m; /* AQR113C 10G-only active cable length (1E.C884, metres) */
    bool die_temp_valid;
    int16_t die_temp_c_x10; /* live PHY die temperature in 0.1 C */
} NutsPhyStatus;

/** Find and identify the PHY. */
bool nuts_phy_probe(NutsPhy* phy);

/** Initialise and start auto-negotiation advertising `adv` (NUTS_SPD_*). */
bool nuts_phy_start(NutsPhy* phy, uint32_t adv);

bool nuts_phy_status(NutsPhy* phy, NutsPhyStatus* st);

/** Fast link + speed check only (skips SNR/skew/temp/LP — keeps BER polling fast on RollBall). */
/* without a link: a far end is there and negotiates (AQR113C; other PHYs: false) */
bool nuts_phy_hears_partner(NutsPhy* p);
bool nuts_phy_link_quick(NutsPhy* phy, bool* link, uint16_t* speed);

/** Run the cable test. Takes 1-3 s (multi-gig: several) and drops the link.
 * `nvp_pct` is the cable's velocity factor in percent (typ. 64-72). */
bool nuts_phy_tdr(NutsPhy* phy, NpTdr* out, uint8_t nvp_pct);

/** Is this PHY one we drive with clause 45 registers (multi-gig)? */
bool nuts_phy_is_c45(const NutsPhy* phy);

/** Multi-gig modules normally keep their serial (host) side at 10 Gbit/s
 * whatever the cable speed, which a gigabit MAC cannot use. Ask the PHY to
 * use SGMII (with in-band auto-negotiation) for links of 1G and below; the
 * multi-gig speeds keep the module's own setting. Returns false if this PHY
 * offers no way to do that, or the setting did not stick. Bounces the line
 * side the first time; a no-op after that until the module is power-cycled. */
bool nuts_phy_host_sgmii(NutsPhy* phy);
/** An AQR113C that restarted by itself is back at its own setting, not nuts_phy_host_sgmii's. */
bool nuts_phy_host_forgot(NutsPhy* phy);

/** After link-up: is the PHY's host side really running SGMII right now?
 * -1 if it cannot be told. */
int nuts_phy_host_is_sgmii(NutsPhy* phy);
/** Aquantia family: the raw host-interface status (PHYXS E812) and the host interface
 * provisioned for 100M and 1G (1E.031B, 1E.031C), for a report. False if not one. */
bool nuts_phy_host_regs(NutsPhy* phy, uint16_t* if_status, uint16_t* cfg_100m, uint16_t* cfg_1g);

/** The host interface in use right now ("SGMII", "XFI", "off", ...); NULL if unknown. */
const char* nuts_phy_host_name(NutsPhy* phy);

/** Frames across the module's host side since the last call (Aquantia family):
 * in = from the board, out = to the board. False if the PHY does not count them. */
typedef struct {
    uint32_t in_good, in_bad, out_good, out_bad;
} NutsHostFrames;
bool nuts_phy_host_frames(NutsPhy* phy, NutsHostFrames* f);

/** Read and clear the receive error counter that is meaningful at the
 * current speed. Returns false if the PHY has none for this speed. */
bool nuts_phy_read_errors(NutsPhy* phy, const NutsPhyStatus* st, uint32_t* errors);

/** Power the line side down / up (port blinker). */
bool nuts_phy_power_down(NutsPhy* phy, bool down);

/** "10 100 1G 2.5G" style list for an ability mask. */
void nuts_phy_speeds_str(uint32_t mask, char* buf, uint32_t size);

/** "1G", "2.5G", "100M" */
const char* nuts_phy_speed_name(uint16_t mbps);
/** The link runs slower than both ends offered: a pair is bad, or the far end misbehaves. */
bool nuts_phy_slower(const NutsPhy* p, const NutsPhyStatus* st);

/** Read the PHY's internal die temperature in 0.1 C (AQR113C, 88X3310, CUX3510C). */
bool nuts_phy_die_temp(NutsPhy* phy, int16_t* temp_c_x10);

/** Derive the full capability & allowed-test summary for the currently inserted module. */
void nuts_phy_fill_caps(
    const SfpInfo* sfp,
    const NutsPhy* phy,
    bool present,
    bool powered,
    bool ready,
    bool phy_ok,
    NpCaps* out);

#ifdef __cplusplus
}
#endif
