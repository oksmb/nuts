#include "phy.h"
#include "../nuts/proto/nuts_options.h"
#include "fmt.h"
#include "inst.h"
#include "nuts_hal.h"

#include <stdio.h>
#include <string.h>

/* ---- IEEE clause 22 registers ------------------------------------------ */
#define MII_BMCR    0
#define MII_BMSR    1
#define MII_PHYID1  2
#define MII_PHYID2  3
#define MII_ADV     4
#define MII_LPA     5
#define MII_CTRL1000 9
#define MII_STAT1000 10

#define BMCR_RESET   0x8000
#define BMCR_ANEN    0x1000
#define BMCR_PDOWN   0x0800
#define BMCR_ANRST   0x0200
#define BMSR_ANDONE  0x0020

#define ADV_10H   0x0020
#define ADV_10F   0x0040
#define ADV_100H  0x0080
#define ADV_100F  0x0100
#define ADV_PAUSE 0x0400
#define ADV_CSMA  0x0001

#define CTRL1000_1000H 0x0100
#define CTRL1000_1000F 0x0200
#define STAT1000_LP_1000H 0x0400
#define STAT1000_LP_1000F 0x0800
#define STAT1000_MS_RES   0x4000

/* ---- Marvell 88E1111 ---------------------------------------------------- */
#define M1111_PHY_SSR     17 /* PHY specific status */
#define M1111_EXT_CR      20 /* extended PHY specific control */
#define M1111_RX_ERR      21 /* receive error counter */
#define M1111_EXT_ADDR    22 /* page for register 28 */
#define M1111_EXT_SR      27 /* extended PHY specific status (HWCFG_MODE) */
#define M1111_VCT         28 /* cable test, pages 0..3 = pairs A..D */

#define M1111_SSR_SPEED_SH   14
#define M1111_SSR_DUPLEX     0x2000
#define M1111_SSR_RESOLVED   0x0800
#define M1111_SSR_LINK       0x0400
#define M1111_SSR_LEN_SH     7
#define M1111_SSR_MDIX       0x0040
#define M1111_SSR_DOWNSHIFT  0x0020

#define M1111_HWCFG_MODE_MASK      0x000F
#define M1111_HWCFG_SGMII_NO_CLK   0x0004
#define M1111_HWCFG_FIBER_COPPER_RES  0x2000
#define M1111_HWCFG_FIBER_COPPER_AUTO 0x8000

#define M1111_VCT_RUN       0x8000
#define M1111_VCT_STATUS_SH 13
#define M1111_VCT_AMP_SH    8
#define M1111_VCT_AMP_MASK  0x1F
#define M1111_VCT_DIST_MASK 0xFF

/* ---- IEEE clause 45 registers ------------------------------------------ */
#define MMD_PMA 1
#define MMD_PCS 3
#define MMD_AN  7

#define C45_PMA_CTRL1      0
#define C45_PMA_STAT1      1
#define C45_PMA_SPEED      4
#define C45_PMA_NG_EXTABLE 21 /* 2.5G/5G ability */
#define C45_PMA_SWAP       0x0082 /* 1.0082: pair swap (1:0) & polarity (11:8) */
#define C45_PMA_BACKOFF    0x0083 /* 1.0083: local (12:10) & partner (15:13) TX backoff */
#define C45_PMA_SNR_A      0x0085 /* operating SNR margin A..D: 1.0085..1.0088 */
#define C45_PMA_SNR_MIN_A  0x0089 /* minimum SNR margin A..D: 1.0089..1.008C */
#define C45_PMA_SKEW1      0x0091 /* 1.0091: pair B skew in bits 14:8 (signed 7-bit) */
#define C45_PMA_SKEW2      0x0092 /* 1.0092: pair C (6:0), pair D (14:8) */
#define MV3310_ABS_SNR_A   0xC013 /* 88X3310: absolute 4-pair SNR (0.1 dB) 1.C013..1.C016 */
#define AQR_TEMP_REG       0xC820 /* 1E.C820: signed int16 / 256 C */
#define AQR_CABLE_LEN_REG  0xC884 /* 1E.C884[7:0]: active cable length (m), 10G-ONLY */

/* Broadcom BCM84891L (16 nm 5-speed copper PHY, Broadcom GPL phy_drv_ext3.c) */
#define BCM_AN_APD       0x901A /* MMD 7: Auto Power-Down (bit 5 = APD en, bit 8 = single pulse) */
#define BCM_APD_MASK     0x0120
#define BCM_AN_AUX_STAT  0xFFF9 /* MMD 7: Aux Status Summary (bits 10:8: 5=100M,7=1G,0=2.5G,1=5G,2=10G) */
#define BCM_CMD_REG      0x4005 /* MMD 1E: MDIO Command Handler opcode */
#define BCM_CMD_STAT     0x4037 /* MMD 1E: Command status (0x0004 = PASS) */
#define BCM_CMD_DATA1    0x4038 /* MMD 1E: DATA1..DATA6 (0x4038..0x403D) */
#define BCM_CMD_PASS     0x0004
#define BCM_OP_GET_SNR   0x8030 /* DATA2..DATA5 (1E.4039..403C) = 4-pair SNR in 0.1 dB */
#define BCM_OP_GET_TEMP  0x8031 /* DATA1 (1E.4038) = die temperature in degrees C */
#define BCM_ECD_CTRL     0x4006 /* MMD 1E: EXT3_ECD_CTRL_STATUS (0x8000 = run immediate, 0x0800 = busy) */
#define BCM_ECD_RESULTS  0xA896 /* MMD 1: 4 nibbles A..D (bits 3:0=A .. 15:12=D; 1=OK,2=Open,3=Short,4=Cross) */
#define BCM_ECD_LEN_A    0xA897 /* MMD 1: pair A..D cable length in centimetres (A897..A89A) */
#define C45_PCS_STAT2_BT   33 /* BASE-R / 10GBASE-T PCS status 2 */
#define C45_AN_CTRL        0
#define C45_AN_STAT        1
#define C45_AN_ADV         16
#define C45_AN_LPA         19
#define C45_AN_10GBT_CTRL  32
#define C45_AN_10GBT_STAT  33

#define C45_AN_10GBT_ADV10G  0x1000
#define C45_AN_10GBT_ADV5G   0x0100
#define C45_AN_10GBT_ADV2_5G 0x0080
#define C45_AN_10GBT_LP10G   0x0800
#define C45_AN_10GBT_LP5G    0x0040
#define C45_AN_10GBT_LP2_5G  0x0020

/* Aquantia / Marvell AQrate vendor registers (names as in Linux aquantia.h) */
#define MMD_PHYXS 4
#define MMD_VEND1 0x1E
#define AQR_AN_VEND_PROV       0xC400 /* MMD 7: 1G/2.5G/5G advertisement */
#define AQR_AN_VEND_PROV_1000F 0x8000
#define AQR_AN_VEND_PROV_1000H 0x4000
#define AQR_AN_VEND_PROV_5000  0x0800
#define AQR_AN_VEND_PROV_2500  0x0400
#define AQR_AN_TX_VEND_STATUS1 0xC800 /* MMD 7: rate in bits 3:1, duplex bit 0 */
#define AQR_AN_RX_LP_STAT1     0xE820 /* MMD 7: partner 1000BASE-T abilities */
#define AQR_GLOBAL_SC          0x0000 /* MMD 1E: bit 11 low power (U-Boot GLOBAL_SC_LP) */
#define AQR_GLOBAL_SC_LP       0x0800
#define AQR_GLOBAL_CFG_10M     0x0310 /* MMD 1E: host interface used at 10M */
#define AQR_GLOBAL_CFG_100M    0x031B /* MMD 1E: host interface used at 100M */
#define AQR_GLOBAL_CFG_1G      0x031C /* MMD 1E: host interface used at 1G */
#define AQR_GLOBAL_CFG_SERDES  0x0007 /* 0 XFI, 3 SGMII, 4 2500BASE-X, 6 5G XFI */
#define AQR_GLOBAL_CFG_AN      0x0008 /* in-band auto-negotiation on the host side */
#define AQR_GLOBAL_CFG_ADAPT   0x0180 /* 0 none, 1 USXGMII, 2 pause frames */
#define AQR_GLOBAL_CFG_LOW     0x01FF /* the bits U-Boot sets */
#define AQR_GLOBAL_CFG_SGMII   0x004B /* U-Boot's SGMII setting: SGMII, in-band AN, bit 6 */
#define AQR_SERDES_SGMII       3
#define AQR_PHYXS_IF_STATUS    0xE812 /* MMD 4: host interface in use, bits 7:3 */
#define AQR_IF_TYPE_SGMII      6
#define C45_PMA_TXDIS          9 /* MMD 1: bit 0 disables every transmitter */
/* host-side frame counters, MMD 29 (Linux: MDIO_C22EXT_STAT_SGMII_*): 26 bits in two
 * registers, cleared when read. Linux names them from the PHY's side: rx = from the
 * MAC (our board), tx = to it. */
#define MMD_C22EXT          0x1D
#define AQR_SGMII_RX_GOOD   0xD292
#define AQR_SGMII_RX_BAD    0xD294
#define AQR_SGMII_TX_GOOD   0xD313
#define AQR_SGMII_TX_BAD    0xD315
#define MV3310_PCS_CSSR1       0x8008 /* MMD 3 */
#define MMD_VEND2              0x1F
#define MV_V2_PORT_CTRL        0xF001 /* 88X3310 / CUX3510C: 0x8004 = SWRST + auto-SGMII */
#define MV_V2_PORT_SGMII       0x8004
#define MV_V2_TEMP_CTRL        0xF08A /* 88X3310: clear bits 15:14 for continuous die temp */
#define MV_V2_TEMP             0xF08C /* 88X3310: low byte - 75 C */
#define MV_PCS_TEMP            0x8042 /* CUX3510C / 88E2110: low byte - 75 C */

static bool rd(NutsPhy* p, uint8_t devad, uint16_t reg, uint16_t* v) {
    return sfp_mdio_read(p->mdio, devad, reg, v);
}
static bool wr(NutsPhy* p, uint8_t devad, uint16_t reg, uint16_t v) {
    return sfp_mdio_write(p->mdio, devad, reg, v);
}

/* Bitwise-OR de-glitching for marginal 1.8 V -> 3.3 V internal MDIO bridges (e.g. V12/V13
 * 10Gtek ASF-10G-T80 BCM84891L modules, where light-load Vcc can cause sporadic 1->0 bit
 * drops on RollBall reads, never 0->1). Never use on clear-on-read error counters. */
static bool rd_or(NutsPhy* p, uint8_t devad, uint16_t reg, uint16_t* v, int reads) {
    uint16_t acc = 0, raw = 0;
    bool got = false, all_ffff = true;
    for(int i = 0; i < reads; i++) {
        if(!rd(p, devad, reg, &raw)) continue;
        got = true;
        if(raw != 0xFFFFu) {
            acc |= raw;
            all_ffff = false;
        }
    }
    if(!got) return false;
    *v = all_ffff ? 0xFFFFu : acc;
    return true;
}

/* Behind a slow RollBall bridge (0.4 s a read) a full status takes many seconds: a stop or a
 * new test must not wait for it. Only then; other sequences run to their end. */
static bool status_running;

static bool bcm_rd_n(NutsPhy* p, uint8_t devad, uint16_t reg, uint16_t* v, int tries) {
    if(status_running && !inst_yield()) return false;
    if(p->kind == NutsPhyBcm84891 && p->mdio == SfpMdioRollball)
        return rd_or(p, devad, reg, v, tries);
    return rd(p, devad, reg, v);
}

static bool bcm_rd(NutsPhy* p, uint8_t devad, uint16_t reg, uint16_t* v) {
    return bcm_rd_n(p, devad, reg, v, 3);
}

const char* nuts_phy_speed_name(uint16_t mbps) {
    return np_speed_name(mbps);
}

void nuts_phy_speeds_str(uint32_t mask, char* buf, uint32_t size) {
    np_speeds_text(buf, size, mask);
}

/* ======================= 88E1111 ======================================== */

static bool m1111_start(NutsPhy* p, uint32_t adv) {
    uint16_t v;
    /* Put the module's host side into SGMII mode. In the default 1000BASE-X
     * ("GBIC") mode the PHY only offers 1000M on the copper side; in SGMII
     * mode the copper side negotiates 10/100/1000 on its own, which is what
     * a tester wants. Register 27: HWCFG_MODE 0100 = SGMII without clock,
     * bit 15 = disable fiber/copper auto-selection (copper only).
     *
     * The mode only changes on a software reset, and the downshift bits
     * below are forced to zero while the old mode is active, so switch and
     * reset first. */
    if(!rd(p, 0, M1111_EXT_SR, &v)) return false;
    if((v & (M1111_HWCFG_MODE_MASK | M1111_HWCFG_FIBER_COPPER_AUTO)) !=
       (M1111_HWCFG_SGMII_NO_CLK | M1111_HWCFG_FIBER_COPPER_AUTO)) {
        /* bit 13 is read only, bit 14 must be written back unchanged */
        v &= (uint16_t) ~(M1111_HWCFG_MODE_MASK | M1111_HWCFG_FIBER_COPPER_RES);
        v |= M1111_HWCFG_SGMII_NO_CLK | M1111_HWCFG_FIBER_COPPER_AUTO;
        if(!wr(p, 0, M1111_EXT_SR, v)) return false;
        if(!wr(p, 0, MII_BMCR, BMCR_RESET | BMCR_ANEN)) return false;
        for(int i = 0; i < 50; i++) {
            hal_delay_ms(10);
            if(rd(p, 0, MII_BMCR, &v) && !(v & BMCR_RESET)) break;
        }
    }

    /* Downshift after 4 failed gigabit attempts: lets a link come up at 100M
     * on a cable with only two good pairs, and we report that it happened. */
    if(rd(p, 0, M1111_EXT_CR, &v)) {
        v = (uint16_t)((v & ~0x0E00) | (3u << 9) | 0x0100);
        wr(p, 0, M1111_EXT_CR, v);
    }

    uint16_t a = ADV_CSMA | ADV_PAUSE;
    if(adv & NUTS_SPD_10H) a |= ADV_10H;
    if(adv & NUTS_SPD_10F) a |= ADV_10F;
    if(adv & NUTS_SPD_100H) a |= ADV_100H;
    if(adv & NUTS_SPD_100F) a |= ADV_100F;
    uint16_t g = 0;
    if(adv & NUTS_SPD_1000H) g |= CTRL1000_1000H;
    if(adv & NUTS_SPD_1000F) g |= CTRL1000_1000F;
    if(!wr(p, 0, MII_ADV, a) || !wr(p, 0, MII_CTRL1000, g)) return false;

    /* Marvell PHYs latch most settings on a soft reset. */
    if(!wr(p, 0, MII_BMCR, BMCR_RESET | BMCR_ANEN | BMCR_ANRST)) return false;
    for(int i = 0; i < 50; i++) {
        hal_delay_ms(10);
        if(rd(p, 0, MII_BMCR, &v) && !(v & BMCR_RESET)) break;
    }
    p->advertised = adv & p->supported;
    return true;
}

static bool m1111_status(NutsPhy* p, NutsPhyStatus* st) {
    uint16_t ssr, bmsr, lpa, s1000;
    if(!rd(p, 0, M1111_PHY_SSR, &ssr) || !rd(p, 0, MII_BMSR, &bmsr)) return false;
    st->link = (ssr & M1111_SSR_LINK) != 0;
    st->an_done = (bmsr & BMSR_ANDONE) != 0;
    st->mdix = (ssr & M1111_SSR_MDIX) ? 1 : 0;
    st->downshift = (ssr & M1111_SSR_DOWNSHIFT) != 0;
    st->master = -1;
    st->length_class = -1;
    if(ssr & M1111_SSR_RESOLVED) {
        static const uint16_t speeds[4] = {10, 100, 1000, 0};
        st->speed = speeds[(ssr >> M1111_SSR_SPEED_SH) & 3];
        st->full_duplex = (ssr & M1111_SSR_DUPLEX) != 0;
        if(st->link && st->speed == 1000) {
            /* The gigabit receiver knows more about the cable: a rough length
             * estimate, and how each pair arrives (register 28 pages 4, 5). */
            st->length_class = (int8_t)((ssr >> M1111_SSR_LEN_SH) & 7);
            uint16_t swap, skew;
            if(wr(p, 0, M1111_EXT_ADDR, 5) && rd(p, 0, M1111_VCT, &swap) && (swap & 0x0040) &&
               wr(p, 0, M1111_EXT_ADDR, 4) && rd(p, 0, M1111_VCT, &skew)) {
                st->pairs_valid = true;
                st->polarity_rev = swap & 0x0F;
                /* Bits 4 (A, B) and 5 (C, D) are the port's own MDI/MDI-X choice, not the
                 * cable's wiring: 10 in MDI and 01 in MDI-X, on a straight and on a crossover
                 * cable alike (measured on both). So the wiring stays unknown here. */
                for(int i = 0; i < 4; i++) st->skew_ns[i] = (uint8_t)(((skew >> (4 * i)) & 0xF) * 8);
            }
            wr(p, 0, M1111_EXT_ADDR, 0);
        }
    }
    if(st->an_done && rd(p, 0, MII_LPA, &lpa) && rd(p, 0, MII_STAT1000, &s1000)) {
        st->lp_valid = true;
        if(lpa & ADV_10H) st->lp_adv |= NUTS_SPD_10H;
        if(lpa & ADV_10F) st->lp_adv |= NUTS_SPD_10F;
        if(lpa & ADV_100H) st->lp_adv |= NUTS_SPD_100H;
        if(lpa & ADV_100F) st->lp_adv |= NUTS_SPD_100F;
        if(s1000 & STAT1000_LP_1000H) st->lp_adv |= NUTS_SPD_1000H;
        if(s1000 & STAT1000_LP_1000F) st->lp_adv |= NUTS_SPD_1000F;
        if(st->link && st->speed == 1000) st->master = (s1000 & STAT1000_MS_RES) ? 1 : 0;
    }
    return true;
}

static bool m1111_tdr(NutsPhy* p, NpTdr* out, uint8_t nvp_pct) {
    uint16_t v, bmcr = 0;
    /* sfplab verified (Linux marvell.c m88e1111_vct_cable_test_*): VCT hangs at 0x8000
     * while an active copper link is up. Drop link first, run reg 29/30 VCT init, then
     * restore BMCR + restart AN once readings are collected. */
    bool have_bmcr = rd(p, 0, MII_BMCR, &bmcr);
    wr(p, 0, MII_BMCR, 0x0140); /* link down, AN off */
    wr(p, 0, 29, 0x0018);
    wr(p, 0, 30, 0x00C2);
    wr(p, 0, 30, 0x00CA);
    wr(p, 0, 30, 0x00C2);
    if(!wr(p, 0, M1111_EXT_ADDR, 0)) return false;
    if(!rd(p, 0, M1111_VCT, &v)) return false;
    if(!wr(p, 0, M1111_VCT, (uint16_t)(v | M1111_VCT_RUN))) return false;
    wr(p, 0, 29, 0x0018);
    wr(p, 0, 30, 0x0042);
    bool done = false;
    for(int i = 0; i < 60 && !done; i++) {
        hal_delay_ms(100);
        if(rd(p, 0, M1111_VCT, &v) && !(v & M1111_VCT_RUN)) done = true;
    }
    if(!done) {
        if(have_bmcr) wr(p, 0, MII_BMCR, (uint16_t)(bmcr | BMCR_ANRST));
        return false;
    }

    for(uint8_t pair = 0; pair < 4; pair++) {
        if(!wr(p, 0, M1111_EXT_ADDR, pair) || !rd(p, 0, M1111_VCT, &v)) return false;
        NpTdrPair* r = &out->pair[pair];
        uint8_t status = (v >> M1111_VCT_STATUS_SH) & 3;
        uint8_t amp = (v >> M1111_VCT_AMP_SH) & M1111_VCT_AMP_MASK;
        uint8_t dist = v & M1111_VCT_DIST_MASK;
        static const uint8_t map[4] = {NpTdrOk, NpTdrShort, NpTdrOpen, NpTdrFail};
        r->status = map[status];
        r->distance_dm = 0;
        r->amplitude = 0;
        if(r->status == NpTdrOpen || r->status == NpTdrShort) {
            /* The datasheet gives the register layout but refers to an
             * application note for the conversion to metres. This linear
             * formula (metres = 0.8018 * code - 28.751 at NVP 0.66) is the
             * commonly quoted one for this PHY generation and is not
             * confirmed: calibrate NVP in Settings against a known cable. */
            int32_t dm = ((int32_t)dist * 8018 - 287510) / 1000;
            dm = dm * nvp_pct / 66;
            r->distance_dm = dm > 0 ? (uint16_t)dm : 0;
            /* 5 bit amplitude, 16 = no reflection; open reflects positive,
             * short negative. */
            int32_t a = ((int32_t)amp - 16) * 100 / 15;
            if(a > 100) a = 100;
            if(a < -100) a = -100;
            if(a == 0) a = r->status == NpTdrOpen ? 50 : -50;
            r->amplitude = (int8_t)a;
        }
    }
    wr(p, 0, M1111_EXT_ADDR, 0);
    if(have_bmcr) wr(p, 0, MII_BMCR, (uint16_t)(bmcr | BMCR_ANRST));
    out->trace_len = 0;
    out->valid = true;
    return true;
}

/* ======================= clause 45 ====================================== */

static bool c45_start(NutsPhy* p, uint32_t adv) {
    uint16_t v = 0;
    /* Wake PMA/PMD if parked in IEEE 802.3 low-power standby (bit 11). On BCM84891L,
     * BMCR_PDOWN blanks MDIO to 0x0000 and requires a direct 0x2040 write + wake poll. */
    if(p->kind == NutsPhyBcm84891) {
        if(bcm_rd(p, MMD_PMA, C45_PMA_CTRL1, &v) &&
           ((v & 0x2040u) != 0x2040u || (v & BMCR_PDOWN)))
            (void)nuts_phy_power_down(p, false);
    } else if(rd(p, MMD_PMA, C45_PMA_CTRL1, &v) && (v & BMCR_PDOWN)) {
        wr(p, MMD_PMA, C45_PMA_CTRL1, (uint16_t)(v & ~(BMCR_PDOWN | BMCR_RESET)));
        hal_delay_ms(50);
    }
    /* the AQR113C can come up with its transmitters disabled (Linux clears this bit) */
    if(p->kind == NutsPhyAqr && rd(p, MMD_PMA, C45_PMA_TXDIS, &v) && (v & 1))
        wr(p, MMD_PMA, C45_PMA_TXDIS, (uint16_t)(v & ~1u));
    /* BCM84891L briefly returns 0x0000 on MDIO during early AN/ECD re-training; retry
     * with de-glitched reads before RMW so we never wipe IEEE 802.3 selector or 10GBT bits. */
    uint16_t an_adv = 0, ctrl10g = 0;
    bool have_adv = bcm_rd(p, MMD_AN, C45_AN_ADV, &an_adv);
    if(p->kind == NutsPhyBcm84891 && have_adv && an_adv == 0) {
        for(int r = 0; r < 4 && an_adv == 0; r++) {
            (void)inst_yield();
            hal_delay_ms(200);
            have_adv = bcm_rd(p, MMD_AN, C45_AN_ADV, &an_adv);
        }
    }
    if(have_adv) {
        an_adv &= (uint16_t) ~(ADV_10H | ADV_10F | ADV_100H | ADV_100F);
        an_adv |= ADV_CSMA; /* always keep IEEE 802.3 selector bit 0 set */
        if(adv & NUTS_SPD_10H) an_adv |= ADV_10H;
        if(adv & NUTS_SPD_10F) an_adv |= ADV_10F;
        if(adv & NUTS_SPD_100H) an_adv |= ADV_100H;
        if(adv & NUTS_SPD_100F) an_adv |= ADV_100F;
        wr(p, MMD_AN, C45_AN_ADV, an_adv);
    }
    if(!bcm_rd(p, MMD_AN, C45_AN_10GBT_CTRL, &ctrl10g)) return false;
    if(p->kind == NutsPhyBcm84891 && ctrl10g == 0) {
        for(int r = 0; r < 4 && ctrl10g == 0; r++) {
            (void)inst_yield();
            hal_delay_ms(200);
            if(!bcm_rd(p, MMD_AN, C45_AN_10GBT_CTRL, &ctrl10g)) return false;
        }
    }
    ctrl10g &= (uint16_t) ~(C45_AN_10GBT_ADV10G | C45_AN_10GBT_ADV5G | C45_AN_10GBT_ADV2_5G);
    if(adv & NUTS_SPD_10000) ctrl10g |= C45_AN_10GBT_ADV10G;
    if(adv & NUTS_SPD_5000) ctrl10g |= C45_AN_10GBT_ADV5G;
    if(adv & NUTS_SPD_2500) ctrl10g |= C45_AN_10GBT_ADV2_5G;
    if(!wr(p, MMD_AN, C45_AN_10GBT_CTRL, ctrl10g)) return false;
    /* 1000BASE-T advertisement lives in vendor registers on clause 45 PHYs.
     * Known for Aquantia; on other PHYs it stays at the module default. */
    bool gig_known = false;
    if(p->kind == NutsPhyAqr && rd(p, MMD_AN, AQR_AN_VEND_PROV, &v)) {
        v &= (uint16_t) ~(AQR_AN_VEND_PROV_1000F | AQR_AN_VEND_PROV_1000H |
                          AQR_AN_VEND_PROV_2500 | AQR_AN_VEND_PROV_5000);
        if(adv & NUTS_SPD_1000F) v |= AQR_AN_VEND_PROV_1000F;
        if(adv & NUTS_SPD_1000H) v |= AQR_AN_VEND_PROV_1000H;
        if(adv & NUTS_SPD_2500) v |= AQR_AN_VEND_PROV_2500;
        if(adv & NUTS_SPD_5000) v |= AQR_AN_VEND_PROV_5000;
        gig_known = wr(p, MMD_AN, AQR_AN_VEND_PROV, v);
    }
    if(!bcm_rd(p, MMD_AN, C45_AN_CTRL, &v)) return false;
    uint16_t an_ctrl = (uint16_t)(v | BMCR_ANEN | BMCR_ANRST);
    if(p->kind == NutsPhyBcm84891) an_ctrl |= 0x2000u; /* keep Extended Next Page for 10GBASE-T */
    if(!wr(p, MMD_AN, C45_AN_CTRL, an_ctrl)) return false;
    p->advertised = adv & p->supported;
    if(!gig_known) p->advertised |= p->supported & (NUTS_SPD_1000F | NUTS_SPD_1000H);
    return true;
}

static uint16_t c45_speed_from_pma(uint16_t ctrl1) {
    /* speed selection: bits 13 and 6, refined by bits 5:2 when both are set */
    bool msb = (ctrl1 & 0x0040) != 0, lsb = (ctrl1 & 0x2000) != 0;
    if(msb && lsb) {
        switch((ctrl1 >> 2) & 0x0F) {
        case 0:
            return 10000;
        case 6:
            return 2500;
        case 7:
            return 5000;
        default:
            return 0;
        }
    }
    if(msb) return 1000;
    if(lsb) return 100;
    return 10;
}

/* Broadcom BCM84891L MDIO Command Handler (1E.4005 -> poll 1E.4037==0x0004 -> read DATA).
 * Unused DATA slots retain values from prior commands, so read only what the opcode defines. */
static bool bcm_cmd(NutsPhy* p, uint16_t opcode, uint16_t* data, uint8_t first_slot, uint8_t count) {
    if(!wr(p, MMD_VEND1, BCM_CMD_REG, opcode)) return false;
    /* Brief settle before first status read so ARM firmware moves past any prior PASS (0x0004). */
    hal_delay_ms(40);
    uint16_t st = 0;
    bool pass = false;
    int zero_streak = 0;
    for(int i = 0; i < 12; i++) {
        (void)inst_yield();
        if(!bcm_rd(p, MMD_VEND1, BCM_CMD_STAT, &st)) return false;
        if(st == BCM_CMD_PASS) {
            pass = true;
            break;
        }
        if(st == 0x0000u) {
            /* Right after wake from standby, ARM firmware may not answer yet: fail fast (~250 ms). */
            if(++zero_streak >= 4) break;
        } else {
            zero_streak = 0;
            if(st != 0x0001u && st != 0x0002u) break; /* error status */
        }
        hal_delay_ms(25);
    }
    if(!pass) return false;
    for(uint8_t i = 0; i < count; i++) {
        if(!bcm_rd_n(p, MMD_VEND1, (uint16_t)(BCM_CMD_DATA1 + first_slot + i), &data[i], 5))
            return false;
    }
    return true;
}

static bool c45_is_marvell_mg(const NutsPhy* p) {
    return p->kind == NutsPhyM88X3310 || p->kind == NutsPhyCux3510c ||
           (p->id & 0xFFFFFC00u) == 0x002B0800u;
}

static bool c45_link_speed(
    NutsPhy* p,
    bool* link_out,
    uint16_t* speed_out,
    bool* fdx_out,
    int8_t* mdix_out,
    uint16_t* an_out) {
    uint16_t v = 0, an = 0, cssr = 0;
    bool have_cssr = false;
    /* link status is latching low: read twice (de-glitched on BCM84891L) */
    if(!rd(p, MMD_AN, C45_AN_STAT, &an) || !bcm_rd(p, MMD_AN, C45_AN_STAT, &an)) return false;
    bool link = (an & 0x0004) != 0;
    uint16_t bcm_aux = 0;
    bool have_bcm_aux = false;
    if(p->kind == NutsPhyBcm84891 && bcm_rd(p, MMD_AN, BCM_AN_AUX_STAT, &bcm_aux)) {
        have_bcm_aux = true;
        if(bcm_aux & 0x0004u) link = true;
    }
    if(c45_is_marvell_mg(p)) {
        /* Marvell CUX3510C leaves 7.0001 bit 2 = 0 at 10G; real-time copper link is in 3.8008 bit 10. */
        if(rd(p, MMD_PCS, MV3310_PCS_CSSR1, &cssr)) {
            have_cssr = true;
            if(cssr & 0x0400u) link = true;
        }
    }
    uint16_t speed = 0;
    bool fdx = true;
    int8_t mdix = -1;
    if(link) {
        if(p->kind == NutsPhyAqr) {
            /* Aquantia / Marvell AQR: rate field */
            if(rd(p, MMD_AN, AQR_AN_TX_VEND_STATUS1, &v)) {
                static const uint16_t rate[8] = {10, 100, 1000, 10000, 2500, 5000, 0, 0};
                speed = rate[(v >> 1) & 7];
                fdx = (v & 1) != 0;
            }
        } else if(c45_is_marvell_mg(p)) {
            /* Marvell 88X33x0 / CUX3510C / 88E21x0 copper specific status */
            if(have_cssr && (cssr & 0x0800)) {
                switch(cssr >> 14) {
                case 0:
                    speed = 10;
                    break;
                case 1:
                    speed = 100;
                    break;
                case 2:
                    speed = 1000;
                    break;
                default:
                    speed = (cssr & 0x0008) ? 5000 : (cssr & 0x0004) ? 2500 : 10000;
                    break;
                }
                fdx = (cssr & 0x2000) != 0;
                mdix = (cssr & 0x0040) ? 1 : 0;
            }
        } else if(p->kind == NutsPhyBcm84891) {
            /* Broadcom BCM84891L Aux Status Summary (7.FFF9):
             * FD1C=100M (5), FF1C=1G (7), F81C=2.5G (0), F91C=5G (1), FA1C=10G (2) */
            if((have_bcm_aux || bcm_rd(p, MMD_AN, BCM_AN_AUX_STAT, &bcm_aux)) && (bcm_aux & 0x0004u)) {
                static const uint16_t bcm_sp[8] = {2500, 5000, 10000, 0, 0, 100, 0, 1000};
                speed = bcm_sp[(bcm_aux >> 8) & 7u];
                fdx = true;
            }
        }
        if(speed == 0 && bcm_rd(p, MMD_PMA, C45_PMA_CTRL1, &v)) speed = c45_speed_from_pma(v);
    }
    if(link_out) *link_out = link;
    if(speed_out) *speed_out = speed;
    if(fdx_out) *fdx_out = fdx;
    if(mdix_out) *mdix_out = mdix;
    if(an_out) *an_out = an;
    return true;
}

static bool c45_status(NutsPhy* p, NutsPhyStatus* st) {
    uint16_t v = 0, an = 0;
    st->mdix = -1;
    st->master = -1;
    st->length_class = -1;
    st->full_duplex = true;
    if(!c45_link_speed(p, &st->link, &st->speed, &st->full_duplex, &st->mdix, &an)) return false;
    st->an_done = (an & BMSR_ANDONE) != 0;

    if(st->an_done) {
        if(bcm_rd(p, MMD_AN, C45_AN_LPA, &v)) {
            st->lp_valid = true;
            if(v & ADV_10H) st->lp_adv |= NUTS_SPD_10H;
            if(v & ADV_10F) st->lp_adv |= NUTS_SPD_10F;
            if(v & ADV_100H) st->lp_adv |= NUTS_SPD_100H;
            if(v & ADV_100F) st->lp_adv |= NUTS_SPD_100F;
        }
        if(bcm_rd(p, MMD_AN, C45_AN_10GBT_STAT, &v)) {
            if(v & C45_AN_10GBT_LP10G) st->lp_adv |= NUTS_SPD_10000;
            if(v & C45_AN_10GBT_LP5G) st->lp_adv |= NUTS_SPD_5000;
            if(v & C45_AN_10GBT_LP2_5G) st->lp_adv |= NUTS_SPD_2500;
            if(st->link && st->speed >= 2500) st->master = (v & 0x4000) ? 1 : 0;
        }
        /* The partner's 1000BASE-T ability is not in a standard clause 45
         * register. Aquantia has a vendor one; otherwise a link at 1G or
         * above implies it. */
        if(p->kind == NutsPhyAqr && rd(p, MMD_AN, AQR_AN_RX_LP_STAT1, &v)) {
            if(v & 0x8000) st->lp_adv |= NUTS_SPD_1000F;
            if(v & 0x4000) st->lp_adv |= NUTS_SPD_1000H;
        } else if(st->link && st->speed >= 1000) {
            st->lp_adv |= NUTS_SPD_1000F;
        }
    }

    if(nuts_phy_die_temp(p, &st->die_temp_c_x10)) st->die_temp_valid = true;

    if(st->link && st->speed >= 2500) {
        if(p->kind == NutsPhyBcm84891) {
            /* BCM84891L pins IEEE 1.0085..008C near +12.8 dB; use CMD_GET_SNR (0x8030)
             * which returns real 4-pair absolute SNR (0.1 dB/LSB) in DATA2..DATA5 (1E.4039..403C).
             * Right at t=0 of link-up, DSP can briefly report placeholder 17.2 dB on all 4 pairs;
             * retry once after a short settle if all 4 pairs are identical <= 18.0 dB. */
            uint16_t snr_raw[4];
            if(bcm_cmd(p, BCM_OP_GET_SNR, snr_raw, 1u, 4u)) {
                if(snr_raw[0] <= 180u && snr_raw[0] == snr_raw[1] && snr_raw[1] == snr_raw[2] &&
                   snr_raw[2] == snr_raw[3]) {
                    hal_delay_ms(200);
                    (void)bcm_cmd(p, BCM_OP_GET_SNR, snr_raw, 1u, 4u);
                }
                st->abs_snr_valid = true;
                for(int i = 0; i < 4; i++) st->abs_snr_db_x10[i] = (int16_t)snr_raw[i];
            }
        } else if(p->kind == NutsPhyM88X3310) {
            /* Marvell 88X3310 leaves IEEE 1.0085..0088 = 0x0000 (-3276.8 dB) and 1.0089..008C =
             * 0xFFFF; use its real absolute 4-pair SNR (0.1 dB) at 1.C013..1.C016 instead. */
            st->abs_snr_valid = true;
            for(uint8_t i = 0; i < 4; i++) {
                if(!rd(p, MMD_PMA, (uint16_t)(MV3310_ABS_SNR_A + i), &v)) {
                    st->abs_snr_valid = false;
                    break;
                }
                st->abs_snr_db_x10[i] = (int16_t)v;
            }
        } else {
            bool all_zero = true, all_ffff = true;
            st->snr_valid = true;
            for(uint8_t i = 0; i < 4; i++) {
                if(!rd(p, MMD_PMA, (uint16_t)(C45_PMA_SNR_A + i), &v)) {
                    st->snr_valid = false;
                    break;
                }
                if(v != 0x0000u) all_zero = false;
                if(v != 0xFFFFu) all_ffff = false;
                /* offset binary, 0.1 dB per LSB, 0x8000 = 0 dB */
                st->snr_db_x10[i] = (int16_t)((int32_t)v - 0x8000);
            }
            if(all_zero || all_ffff) st->snr_valid = false;

            all_zero = true;
            all_ffff = true;
            st->snr_min_valid = st->snr_valid;
            for(uint8_t i = 0; i < 4 && st->snr_min_valid; i++) {
                if(!rd(p, MMD_PMA, (uint16_t)(C45_PMA_SNR_MIN_A + i), &v)) {
                    st->snr_min_valid = false;
                    break;
                }
                if(v != 0x0000u) all_zero = false;
                if(v != 0xFFFFu) all_ffff = false;
                st->snr_min_db_x10[i] = (int16_t)((int32_t)v - 0x8000);
                /* until the chip has noted a minimum it reads 12.7 dB, its highest value */
                if(st->snr_min_db_x10[i] > st->snr_db_x10[i]) st->snr_min_db_x10[i] = st->snr_db_x10[i];
            }
            if(all_zero || all_ffff) st->snr_min_valid = false;
        }
        if(bcm_rd(p, MMD_PMA, C45_PMA_SWAP, &v)) {
            /* IEEE 802.3an 1.130 (SWAPPOL): bit 0 = ABNX (1=straight), bit 1 = CDNX (1=straight) */
            st->swap_valid = true;
            st->pair_swap = (uint8_t)(v & 3u);
            st->polarity_rev = (uint8_t)((v >> 8) & 0x0Fu);
            st->swap_cd = (st->pair_swap & 2u) == 0; /* bit 1 == 0 -> C<->D crossed */
        }
        if(bcm_rd(p, MMD_PMA, C45_PMA_BACKOFF, &v)) {
            st->backoff_valid = true;
            st->tx_backoff_db = (uint8_t)(((v >> 10) & 7u) * 2u);
            st->lp_backoff_db = (uint8_t)(((v >> 13) & 7u) * 2u);
        }
        uint16_t r91 = 0, r92 = 0;
        if(bcm_rd(p, MMD_PMA, C45_PMA_SKEW1, &r91) && bcm_rd(p, MMD_PMA, C45_PMA_SKEW2, &r92)) {
            /* Signed 7-bit relative skew vs pair A; LSB scales with baud rate:
             * 10G (800 Mbaud): 1.25 ns, 5G (400 Mbaud): 2.50 ns, 2.5G (200 Mbaud): 5.00 ns.
             * Stored in 0.1 ns units (multiply raw by 125/10, 25, or 50). */
            int16_t raw[4];
            raw[0] = 0;
            raw[1] = (int16_t)((int8_t)((((r91 >> 8) & 0x7Fu) << 1)) >> 1);
            raw[2] = (int16_t)((int8_t)(((r92 & 0x7Fu) << 1)) >> 1);
            raw[3] = (int16_t)((int8_t)((((r92 >> 8) & 0x7Fu) << 1)) >> 1);
            int32_t num = st->speed >= 10000 ? 125 : (st->speed >= 5000 ? 250 : 500);
            for(int i = 0; i < 4; i++) {
                int32_t s = raw[i] * num;
                st->skew_x10_ns[i] = (int16_t)(s >= 0 ? (s + 5) / 10 : (s - 5) / 10);
            }
            st->skew_valid = true;
        }
        /* AQR113C active cable length (1E.C884) is ONLY valid at 10GBASE-T (sfplab §3.4)! */
        if(p->kind == NutsPhyAqr && st->speed == 10000 && rd(p, MMD_VEND1, AQR_CABLE_LEN_REG, &v)) {
            st->active_len_valid = true;
            st->active_len_m = (uint16_t)(v & 0xFFu);
        }
    }
    return true;
}

/* ======================= dispatch ======================================= */

bool nuts_phy_is_c45(const NutsPhy* p) {
    return p->kind == NutsPhyC45 || p->kind == NutsPhyAqr || p->kind == NutsPhyM88X3310 ||
           p->kind == NutsPhyCux3510c || p->kind == NutsPhyBcm84891;
}

static bool aqr_wait_running(NutsPhy* p) {
    /* starting takes it up to 13 s, in which it restarts a few times and may not answer */
    uint32_t t0 = hal_ms();
    do {
        uint16_t sc = 0, cfg = 0;
        if(rd(p, MMD_VEND1, AQR_GLOBAL_SC, &sc) && !(sc & BMCR_RESET) &&
           rd(p, MMD_VEND1, AQR_GLOBAL_CFG_100M, &cfg) && cfg)
            return true;
        hal_delay_ms(100);
    } while(inst_yield() && hal_ms() - t0 < 15000u);
    return false;
}

/* The host interface per line speed, as U-Boot switches it on boards with these PHYs
 * (aquantia_set_proto): low power, the setting for each speed, wake up. U-Boot also writes
 * the start rate (1E.031A); on the ASF-10G2-T (AQR113C, firmware 5.5) that alone sends the
 * PHY into a loop of restarts at the next negotiation, and the link does not need it.
 * U-Boot writes 0x04B; Linux names the fields (aquantia.h: SGMII, in-band
 * auto-negotiation, which the bridge needs). Only 10M/100M/1G change: multi-gig links
 * keep the module's own setting (10G host side), so link tests are unaffected. The
 * registers are volatile: the module's firmware restores them at its next power-up. */
bool nuts_phy_host_sgmii(NutsPhy* p) {
    static const uint16_t regs[3] = {AQR_GLOBAL_CFG_10M, AQR_GLOBAL_CFG_100M, AQR_GLOBAL_CFG_1G};
    uint16_t v[3], sc;
    if(p->kind == NutsPhyM88E1111) return true; /* always SGMII, see m1111_start */
    if(p->kind == NutsPhyM88X3310 || p->kind == NutsPhyCux3510c) {
        /* sfplab verified: 1F.F001 = 0x8004 (SWRST + MACTYPE 4 = 10GBASE-R + auto-SGMII <=1G) */
        uint16_t cur = 0;
        if(rd(p, MMD_VEND2, MV_V2_PORT_CTRL, &cur) && (cur & 0x0007u) == 4u) return true;
        return wr(p, MMD_VEND2, MV_V2_PORT_CTRL, MV_V2_PORT_SGMII);
    }
    if(p->kind != NutsPhyAqr) return false;
    /* After power-up the PHY's firmware fills these in; until then they read 0 and a write
     * could be overwritten (Linux waits the same way on the AQR113C). */
    if(!aqr_wait_running(p)) return false;
    bool done = true;
    for(int i = 0; i < 3; i++) {
        if(!rd(p, MMD_VEND1, regs[i], &v[i])) return false;
        if((v[i] & AQR_GLOBAL_CFG_LOW) != AQR_GLOBAL_CFG_SGMII) done = false;
    }
    if(done) return true; /* set already since the module powered up */
    if(!rd(p, MMD_VEND1, AQR_GLOBAL_SC, &sc)) return false;
    sc &= (uint16_t)~BMCR_RESET;
    if(!wr(p, MMD_VEND1, AQR_GLOBAL_SC, (uint16_t)(sc | AQR_GLOBAL_SC_LP))) return false;
    hal_delay_ms(10);
    bool ok = true;
    for(int i = 0; i < 3; i++)
        ok = ok && wr(p, MMD_VEND1, regs[i], (uint16_t)((v[i] & ~AQR_GLOBAL_CFG_LOW) | AQR_GLOBAL_CFG_SGMII));
    wr(p, MMD_VEND1, AQR_GLOBAL_SC, (uint16_t)(sc & ~AQR_GLOBAL_SC_LP)); /* wake up in any case */
    hal_delay_ms(10);
    /* the module's own controller could undo it: read back */
    for(int i = 0; ok && i < 3; i++)
        ok = rd(p, MMD_VEND1, regs[i], &v[i]) && (v[i] & AQR_GLOBAL_CFG_LOW) == AQR_GLOBAL_CFG_SGMII;
    return ok;
}

static int aqr_if_type(NutsPhy* p) {
    uint16_t v;
    if(!rd(p, MMD_PHYXS, AQR_PHYXS_IF_STATUS, &v)) return -1;
    return (v >> 3) & 0x1F;
}

bool nuts_phy_host_regs(NutsPhy* p, uint16_t* if_status, uint16_t* cfg_100m, uint16_t* cfg_1g) {
    if(p->kind != NutsPhyAqr) return false;
    *if_status = *cfg_100m = *cfg_1g = 0;
    rd(p, MMD_PHYXS, AQR_PHYXS_IF_STATUS, if_status);
    rd(p, MMD_VEND1, AQR_GLOBAL_CFG_100M, cfg_100m);
    rd(p, MMD_VEND1, AQR_GLOBAL_CFG_1G, cfg_1g);
    return true;
}

bool nuts_phy_host_forgot(NutsPhy* p) {
    uint16_t v;
    return p->kind == NutsPhyAqr && rd(p, MMD_VEND1, AQR_GLOBAL_CFG_1G, &v) && v &&
           (v & AQR_GLOBAL_CFG_LOW) != AQR_GLOBAL_CFG_SGMII;
}

int nuts_phy_host_is_sgmii(NutsPhy* p) {
    if(p->kind == NutsPhyM88E1111) return 1;
    if(p->kind != NutsPhyAqr) return -1;
    int t = aqr_if_type(p);
    return t < 0 ? -1 : t == AQR_IF_TYPE_SGMII;
}

const char* nuts_phy_host_name(NutsPhy* p) {
    static const char* const names[11] = {
        "KR", "KX", "XFI", "USXGMII", "XAUI", "?", "SGMII", "RXAUI", "?", "off", "2500BASE-X"};
    if(p->kind == NutsPhyM88E1111) return "SGMII";
    if(p->kind != NutsPhyAqr) return NULL;
    int t = aqr_if_type(p);
    return t < 0 ? NULL : t < 11 ? names[t] : "?";
}

static bool aqr_count(NutsPhy* p, uint16_t reg, bool msw_first, uint32_t* n) {
    uint16_t lo, hi;
    if(msw_first) {
        if(!rd(p, MMD_C22EXT, (uint16_t)(reg + 1), &hi) || !rd(p, MMD_C22EXT, reg, &lo)) return false;
    } else {
        if(!rd(p, MMD_C22EXT, reg, &lo) || !rd(p, MMD_C22EXT, (uint16_t)(reg + 1), &hi)) return false;
    }
    *n = lo | ((uint32_t)(hi & 0x03FF) << 16);
    return true;
}

bool nuts_phy_host_frames(NutsPhy* p, NutsHostFrames* f) {
    if(p->kind != NutsPhyAqr) return false;
    uint16_t c441 = 0;
    bool mf = rd(p, MMD_VEND1, 0xC441u, &c441) && (c441 & (1u << 13)) != 0;
    return aqr_count(p, AQR_SGMII_RX_GOOD, mf, &f->in_good) &&
           aqr_count(p, AQR_SGMII_RX_BAD, mf, &f->in_bad) &&
           aqr_count(p, AQR_SGMII_TX_GOOD, mf, &f->out_good) &&
           aqr_count(p, AQR_SGMII_TX_BAD, mf, &f->out_bad);
}

static const char* aqr_name(uint32_t id) {
    static const struct {
        uint32_t id;
        const char* name;
    } names[] = {
        {0x31C31C10u, "AQR113C"},
        {0x31C31C20u, "AQR114C"},
        {0x31C31C30u, "AQR115C"},
        {0x31C31C40u, "AQR113"},
        {0x31C31C60u, "AQR115"},
        {0x31C31CB0u, "AQR813"},
        {0x31C31DD0u, "Marvell CUX3410"}, /* U-Boot: "similar to AQR113C", no MACsec */
    };
    for(size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if((id & 0xFFFFFFF0u) == names[i].id) return names[i].name;
    if((id & 0xFFFFFF00u) == 0x31C31D00u) return "Marvell CUX";
    return "Aquantia";
}

bool nuts_phy_probe(NutsPhy* p) {
    memset(p, 0, sizeof(*p));
    p->mdio = sfp_mdio_detect();
    if(p->mdio == SfpMdioNone) return false;
    uint16_t id1 = 0, id2 = 0, v;

    if(p->mdio == SfpMdioC22) {
        if(!rd(p, 0, MII_PHYID1, &id1) || !rd(p, 0, MII_PHYID2, &id2)) return false;
        p->id = ((uint32_t)id1 << 16) | id2;
        if((p->id & 0xFFFFFFF0u) == 0x01410CC0u) {
            p->kind = NutsPhyM88E1111;
            p->name = "88E1111";
            p->supported = NUTS_SPD_10H | NUTS_SPD_10F | NUTS_SPD_100H | NUTS_SPD_100F |
                           NUTS_SPD_1000H | NUTS_SPD_1000F;
            p->caps = NP_CAP_LINK_COPPER | NP_CAP_HOST_SGMII | NP_CAP_ACTIVE_LEN |
                      NP_CAP_TDR_BASIC | NP_CAP_POWER_DOWN;
            return true;
        }
        p->name = "unknown 1G PHY";
        return false;
    }

    /* Slow RollBall MCUs (e.g. V12/V13 BCM84891L on cold boot) can return a transient
     * 0x0000 or 0xFFFF on the very first C45 read while firmware finishes initializing.
     * Never accept 0x0000/0xFFFF as a valid PHY ID. */
    bool id_ok = false;
    for(int attempt = 0; attempt < 5; attempt++) {
        if(rd(p, MMD_PMA, MII_PHYID1, &id1) && rd(p, MMD_PMA, MII_PHYID2, &id2) &&
           id1 != 0x0000u && id1 != 0xFFFFu) {
            id_ok = true;
            break;
        }
        hal_delay_ms(100);
    }
    if(!id_ok) return false;
    /* Non-AQR/Marvell RollBall bridges (notably V12/V13 10Gtek ASF-10G-T80 BCM84891L)
     * can drop individual 1->0 bits at light-load Vcc. Bitwise-ORing 3 extra reads
     * recovers the true 0x35905081 ID with zero overhead on AQR113C / Marvell PHYs. */
    if(p->mdio == SfpMdioRollball && id1 != 0x31C3u && id1 != 0x03A1u && id1 != 0x002Bu) {
        uint16_t or1 = 0, or2 = 0;
        if(rd_or(p, MMD_PMA, MII_PHYID1, &or1, 3) && or1 != 0xFFFFu) id1 |= or1;
        if(rd_or(p, MMD_PMA, MII_PHYID2, &or2, 3) && or2 != 0xFFFFu) id2 |= or2;
    }
    p->id = ((uint32_t)id1 << 16) | id2;
    p->kind = NutsPhyC45;
    p->name = "Multi-gig PHY";
    p->caps = NP_CAP_LINK_COPPER | NP_CAP_SNR_SKEW | NP_CAP_POWER_DOWN;

    /* Universal RollBall *.xx64 safety guard (sfplab): auto-arm on ALL non-AQR RollBall PHYs
     * (Marvell CUX3510C 'V10', Broadcom BCM84891L 'V13'/'csww', and unknown ODM MCUs). */
    bool is_aqr = (p->id >> 10) == (0x03A1B4A0u >> 10) || (p->id & 0xFFFFFC00u) == 0x31C31C00u;
    if(p->mdio == SfpMdioRollball && !is_aqr) sfp_rollball_guard_xx64(true);

    if((p->id & 0xFFFFFC00u) == 0x002B0800u) p->name = "Marvell 10G";
    if((p->id & 0xFFFFFFF0u) == 0x002B09A0u) {
        p->kind = NutsPhyM88X3310;
        p->name = "88X3310";
        p->caps = NP_CAP_LINK_COPPER | NP_CAP_HOST_SGMII | NP_CAP_DIE_TEMP | NP_CAP_SNR_SKEW |
                  NP_CAP_ABS_SNR | NP_CAP_POWER_DOWN;
    } else if((p->id & 0xFFFFFFF0u) == 0x002B0BC0u) {
        p->kind = NutsPhyCux3510c;
        p->name = "CUX3510C";
        /* Live silicon (WINTOP 10G-SFP+-T): RollBall host SerDes is SFI-only (no 1G SGMII). */
        p->caps = NP_CAP_LINK_COPPER | NP_CAP_DIE_TEMP | NP_CAP_SNR_SKEW | NP_CAP_POWER_DOWN;
    } else if((p->id & 0xFFFFFFF0u) == 0x002B09B0u) {
        p->name = "88E2110";
        p->caps = NP_CAP_LINK_COPPER | NP_CAP_HOST_SGMII | NP_CAP_DIE_TEMP | NP_CAP_SNR_SKEW |
                  NP_CAP_POWER_DOWN;
    } else if(is_aqr) {
        p->kind = NutsPhyAqr; /* the Aquantia family, Marvell's CUX3410 included */
        p->name = aqr_name(p->id);
        p->caps = NP_CAP_LINK_COPPER | NP_CAP_HOST_SGMII | NP_CAP_DIE_TEMP | NP_CAP_SNR_SKEW |
                  NP_CAP_ACTIVE_LEN | NP_CAP_LDPC_HIST | NP_CAP_TDR_BASIC | NP_CAP_TDR_WAVE |
                  NP_CAP_RF_TONE | NP_CAP_NOISE_PSD | NP_CAP_PKTGEN | NP_CAP_DEEP_LOOPBACK |
                  NP_CAP_POWER_DOWN;
    } else if((p->id & 0xFFFFFC00u) == 0x35905000u) {
        /* Broadcom 16 nm 10GBASE-T / Multi-Gig (BCM84891L = 0x3590508x, 10Gtek T80 / Wiitek 100m) */
        p->kind = NutsPhyBcm84891;
        p->name = ((p->id & 0xFFFFFFF0u) == 0x35905080u) ? "BCM84891L" : "BCM848xx";
        p->caps = NP_CAP_LINK_COPPER | NP_CAP_DIE_TEMP | NP_CAP_SNR_SKEW | NP_CAP_ABS_SNR |
                  NP_CAP_TDR_BASIC | NP_CAP_POWER_DOWN;
    } else if((p->id & 0xFFFFFC00u) == 0x001CC800u) {
        p->name = "Realtek";
    }
    p->supported = NUTS_SPD_1000F;
    v = 0;
    for(int r = 0; r < 3; r++) {
        if(bcm_rd(p, MMD_PMA, C45_PMA_SPEED, &v) && v != 0) break;
        if(p->kind != NutsPhyBcm84891) break;
        hal_delay_ms(150);
    }
    if(v) {
        if(v & 0x0001) p->supported |= NUTS_SPD_10000;
        if(v & 0x0020) p->supported |= NUTS_SPD_100F | NUTS_SPD_100H;
        if(v & 0x0040) p->supported |= NUTS_SPD_10F | NUTS_SPD_10H;
    }
    v = 0;
    for(int r = 0; r < 3; r++) {
        if(bcm_rd(p, MMD_PMA, C45_PMA_NG_EXTABLE, &v) && (v & 0x0003) == 0x0003) break;
        if(p->kind != NutsPhyBcm84891) break;
        hal_delay_ms(150);
    }
    if(v) {
        if(v & 0x0001) p->supported |= NUTS_SPD_2500;
        if(v & 0x0002) p->supported |= NUTS_SPD_5000;
    }
    /* while it starts it restarts a few times, and everything but its ID reads 0 */
    if(p->kind == NutsPhyAqr && (!rd(p, MMD_VEND1, AQR_GLOBAL_SC, &v) || (v & BMCR_RESET))) return false;
    return true;
}

bool nuts_phy_start(NutsPhy* p, uint32_t adv) {
    switch(p->kind) {
    case NutsPhyM88E1111:
        return m1111_start(p, adv);
    case NutsPhyC45:
    case NutsPhyAqr:
    case NutsPhyM88X3310:
    case NutsPhyCux3510c:
    case NutsPhyBcm84891:
        return c45_start(p, adv);
    default:
        return false;
    }
}

bool nuts_phy_status(NutsPhy* p, NutsPhyStatus* st) {
    memset(st, 0, sizeof(*st));
    st->mdix = -1;
    st->master = -1;
    st->length_class = -1;
    switch(p->kind) {
    case NutsPhyM88E1111:
        return m1111_status(p, st);
    case NutsPhyC45:
    case NutsPhyAqr:
    case NutsPhyM88X3310:
    case NutsPhyCux3510c:
        return c45_status(p, st);
    case NutsPhyBcm84891: {
        status_running = true;
        bool ok = c45_status(p, st);
        status_running = false;
        return ok && inst_yield(); /* cut short: what is there is not the whole truth */
    }
    default:
        return false;
    }
}

bool nuts_phy_hears_partner(NutsPhy* p) {
    /* 7.1 bit 0, partner able to negotiate: measured set while 1G failed on a cable with
     * split pairs, clear with a silent far end */
    uint16_t an = 0;
    return p->kind == NutsPhyAqr && rd(p, MMD_AN, C45_AN_STAT, &an) && (an & 0x0001) != 0;
}

bool nuts_phy_link_quick(NutsPhy* p, bool* link, uint16_t* speed) {
    if(link) *link = false;
    if(speed) *speed = 0;
    if(p->kind == NutsPhyM88E1111) {
        uint16_t ssr = 0;
        if(!rd(p, 0, M1111_PHY_SSR, &ssr)) return false;
        static const uint16_t speeds[4] = {10, 100, 1000, 0};
        if(link) *link = (ssr & M1111_SSR_LINK) != 0;
        if(speed && (ssr & M1111_SSR_RESOLVED)) *speed = speeds[(ssr >> M1111_SSR_SPEED_SH) & 3];
        return true;
    }
    if(nuts_phy_is_c45(p)) return c45_link_speed(p, link, speed, NULL, NULL, NULL);
    return false;
}

/* ---- Aquantia cable diagnostics ---------------------------------------- */
/* Register layout from Aquantia's own PHY API (AQR_API 2.6.2, MIT licence, shipped in
 * Microchip's MESA, mepa/aqr), where it is the same for its 40 nm and both 28 nm
 * generations; Qualcomm's SSDK (aquantia_phy.c, ISC licence) runs the same sequence on
 * the AQR113C. The PHY's firmware does the measuring and reports metres itself. */
#define AQR_DIAG_CTRL   0xC470 /* MMD 1E: 15 extended, 14:13 extended kind, 4 start (clears when done) */
#define AQR_DIAG_START  0x0010
#define AQR_DIAG_MODE   0xE000 /* cleared: normal cable diagnostics */
#define AQR_DIAG_BUSY_REG 0xC831 /* MMD 1E: bit 15, the PHY's processor busy with such a request */
#define AQR_DIAG_BUSY   0x8000
#define AQR_DIAG_STATUS 0xC800 /* worst impairment per pair: A 14:12, B 10:8, C 6:4, D 2:0 */
#define AQR_DIAG_IMP    0xC880 /* per pair (C880..C883): impedance class of reflections 1..4 */

/* the PHY's metres are for 4.83 ns/m (X557 datasheet, 1.5), which is an NVP of 69% */
static uint16_t aqr_dm(uint8_t metres, uint8_t nvp_pct) {
    return (uint16_t)((metres * 10u * nvp_pct + 34u) / 69u);
}

static bool aqr_tdr(NutsPhy* p, NpTdr* out, uint8_t nvp_pct) {
    if(!nvp_pct) nvp_pct = 66;
    static const uint16_t refl_reg[4] = {0xC801, 0xC803, 0xC805, 0xC807}; /* #1 15:8, #2 7:0, metres */
    uint16_t v, busy, st;
    bool ran = false;
    /* As Aquantia's API does it (AQ_API_RunBasicCableDiags): normal diagnostics selected,
     * then the start bit, which the PHY holds while the test runs ("several seconds"; the
     * link drops meanwhile) and clears when it is done; its processor shows busy meanwhile.
     * Some modules' PHY firmware ignores the request: the start bit clears at once and the
     * processor is never busy (a 10Gtek ASF-10G2-T, AQR113C firmware 5.5). The results
     * registers then hold nothing, which would read as four good pairs. */
    /* sfplab verified: AQR113C B0/B1 FW v5.5.6 requires bits 1:0 = 2 (Mode 2 = 200 Mbaud)
     * in 1E.C470; Modes 0 and 1 are silently rejected by immediately clearing bit 4. */
    if(!rd(p, MMD_VEND1, AQR_DIAG_CTRL, &v)) return false;
    v = (uint16_t)((v & ~(uint16_t)(AQR_DIAG_MODE | AQR_DIAG_START | 0x0003u)) | 0x0002u);
    if(!wr(p, MMD_VEND1, AQR_DIAG_CTRL, v) || !wr(p, MMD_VEND1, AQR_DIAG_CTRL, (uint16_t)(v | AQR_DIAG_START)))
        return false;
    for(int t = 0;; t++) {
        if(!inst_yield()) return false;
        hal_delay_ms(100);
        bool ok = rd(p, MMD_VEND1, AQR_DIAG_CTRL, &v) && rd(p, MMD_VEND1, AQR_DIAG_BUSY_REG, &busy);
        if(ok && !(v & AQR_DIAG_START) && !(busy & AQR_DIAG_BUSY)) break;
        if(ok) ran = true;
        if(t >= 150) return false; /* 15 s */
    }
    if(!ran) {
        snprintf(out->msg, sizeof(out->msg), "Module ignores cable test");
        return false;
    }
    if(!rd(p, MMD_VEND1, AQR_DIAG_STATUS, &st)) return false;
    for(int i = 0; i < 4; i++) {
        /* 0 OK, 1..3 connected to the next pairs (A: B C D; B: C D A ...), 4 short < 30 ohm,
         * 5 low mismatch < 85 ohm, 6 high mismatch > 115 ohm, 7 open > 300 ohm */
        uint8_t code = (uint8_t)((st >> (12 - 4 * i)) & 7);
        uint16_t refl = 0, imp = 0;
        if(!rd(p, MMD_VEND1, refl_reg[i], &refl)) return false;
        rd(p, MMD_VEND1, (uint16_t)(AQR_DIAG_IMP + i), &imp);
        /* the fault's distance: the reflection of the same impedance class, else the first */
        uint8_t dist = (uint8_t)(refl >> 8);
        if(code >= 4 && ((imp >> 12) & 7) != code && ((imp >> 8) & 7) == code) dist = (uint8_t)refl;
        NpTdrPair* q = &out->pair[i];
        q->distance_dm = aqr_dm(dist, nvp_pct);
        switch(code) {
        case 0: /* the basic test gives no length for a good pair */
            q->status = NpTdrOk;
            q->distance_dm = 0;
            q->amplitude = 0;
            break;
        case 4:
            q->status = NpTdrShort;
            q->amplitude = -100;
            break;
        case 5:
            q->status = NpTdrLowZ;
            q->amplitude = -50;
            break;
        case 6:
            q->status = NpTdrHighZ;
            q->amplitude = 50;
            break;
        case 7:
            q->status = NpTdrOpen;
            q->amplitude = 100;
            break;
        default:
            q->status = (uint8_t)(NpTdrCrossA + ((i + code) & 3));
            q->amplitude = -80;
            break;
        }
        /* whole metres: a fault at this end reads 0 (measured, a short 1 ft away) */
        if(code && !q->distance_dm) q->distance_dm = NP_TDR_NEAR;
    }
    
    out->valid = true;
    return true;
}

/* Broadcom BCM84891L Enhanced Cable Diagnostics (ECD/TDR, phy_drv_ext3.c).
 * Live silicon findings:
 *  - Disable Auto Power-Down (7.901A bits 5 & 8) during ECD, then restore.
 *  - 1E.4006 clears 0x8800 before ARM firmware populates 1.A896 (~2-5 s).
 *  - 1.A896 packs pair A..D from LSB to MSB: (res >> (4 * i)) & 0xF.
 *  - 1.A897..1.A89A report cable length in centimetres (~3 m open-cable blind zone). */
static bool bcm_tdr(NutsPhy* p, NpTdr* out) {
    uint16_t apd = 0;
    bool restore_apd = bcm_rd(p, MMD_AN, BCM_AN_APD, &apd) && (apd & BCM_APD_MASK) != 0;
    if(restore_apd) (void)wr(p, MMD_AN, BCM_AN_APD, (uint16_t)(apd & ~BCM_APD_MASK));

    bool ok = false;
    if(!wr(p, MMD_VEND1, BCM_ECD_CTRL, 0x8000u)) {
        snprintf(out->msg, sizeof(out->msg), "ECD start failed");
        goto done;
    }
    bool ctrl_done = false;
    for(int i = 0; i < 40; i++) {
        if(!inst_yield()) goto done;
        hal_delay_ms(150);
        uint16_t st = 0;
        if(!bcm_rd(p, MMD_VEND1, BCM_ECD_CTRL, &st)) {
            snprintf(out->msg, sizeof(out->msg), "ECD read failed");
            goto done;
        }
        if(!(st & 0x8800u)) {
            ctrl_done = true;
            break;
        }
    }
    if(!ctrl_done) {
        snprintf(out->msg, sizeof(out->msg), "ECD timed out");
        goto done;
    }
    uint16_t res = 0;
    for(int i = 0; i < 20; i++) {
        if(!inst_yield()) goto done;
        if(!bcm_rd(p, MMD_PMA, BCM_ECD_RESULTS, &res)) goto done;
        /* Wait until all 4 pair nibbles are non-zero (firmware finished writing results) */
        if((res & 0xF000u) && (res & 0x0F00u) && (res & 0x00F0u) && (res & 0x000Fu)) break;
        hal_delay_ms(300);
    }
    uint8_t busy_pairs = 0, open_pairs = 0;
    uint16_t max_dm = 0;
    for(int i = 0; i < 4; i++) {
        uint8_t code = (uint8_t)((res >> (4 * i)) & 0x0Fu);
        if(code == 8u || code == 9u) busy_pairs++;
        uint16_t len_cm = 0;
        (void)bcm_rd(p, MMD_PMA, (uint16_t)(BCM_ECD_LEN_A + i), &len_cm);
        NpTdrPair* q = &out->pair[i];
        /* BCM84891L 1.A897..1.A89A are in centimetres (e.g. 0x0495 = 1173 cm = 11.7 m). */
        q->distance_dm =
            (len_cm == 0xFFFFu || len_cm == 0x0000u) ? 0u : (uint16_t)((len_cm + 5u) / 10u);
        if(q->distance_dm > max_dm) max_dm = q->distance_dm;
        switch(code) {
        case 1:
            /* No echo, no length: on a 3 m cable the chip's guess for good pairs was
             * 0.2 to 3 m, another one on every run. */
            q->status = NpTdrOk;
            q->amplitude = 0;
            q->distance_dm = 0;
            break;
        case 2:
            q->status = NpTdrOpen;
            q->amplitude = 80;
            open_pairs++;
            break;
        case 3:
            q->status = NpTdrShort;
            q->amplitude = -80;
            break;
        case 4:
            q->status = (uint8_t)(NpTdrCrossA + ((i + 1) & 3));
            q->amplitude = -80;
            break;
        default:
            q->status = NpTdrFail;
            break;
        }
    }
    if(busy_pairs == 4u) {
        /* Broadcom ECD codes 8/9: active link partner transmitting on the wire */
        snprintf(out->msg, sizeof(out->msg), "Partner active (unplug)");
        goto done;
    }
    snprintf(
        out->msg,
        sizeof(out->msg),
        (open_pairs == 4u && max_dm < 5u) ? "BCM ECD (<3m open blind)" : "BCM ECD");
    out->valid = true;
    ok = true;
done:
    if(restore_apd) (void)wr(p, MMD_AN, BCM_AN_APD, apd);
    return ok;
}

bool nuts_phy_tdr(NutsPhy* p, NpTdr* out, uint8_t nvp_pct) {
    memset(out, 0, sizeof(*out));
    for(int i = 0; i < 4; i++) out->pair[i].status = NpTdrUnknown;
    if(p->kind == NutsPhyM88E1111) return m1111_tdr(p, out, nvp_pct);
    /* the PHY measures distance itself: the NVP setting does not apply */
    if(p->kind == NutsPhyAqr) return aqr_tdr(p, out, nvp_pct);
    if(p->kind == NutsPhyBcm84891) return bcm_tdr(p, out);
    /* Clause 45 has no standard cable test; other vendors' are not implemented */
    return false;
}

bool nuts_phy_read_errors(NutsPhy* p, const NutsPhyStatus* st, uint32_t* errors) {
    uint16_t v;
    *errors = 0;
    if(p->kind == NutsPhyM88E1111) {
        if(st->speed == 1000) {
            /* 1000BASE-T idle error counter, clears on read, saturates at 255 */
            if(!rd(p, 0, MII_STAT1000, &v)) return false;
            *errors = v & 0xFF;
            return true;
        }
        if(st->speed == 100) {
            /* receive (symbol) error counter, clears on read */
            if(!rd(p, 0, M1111_RX_ERR, &v)) return false;
            *errors = v;
            return true;
        }
        return false; /* 10BASE-T has no idle signalling to check */
    }
    if(nuts_phy_is_c45(p)) {
        if(st->speed < 2500) return false;
        /* 3.33: bits 13:8 BER counter, bits 7:0 errored block counter, both
         * clear on read */
        if(!rd(p, MMD_PCS, C45_PCS_STAT2_BT, &v)) return false;
        *errors = ((v >> 8) & 0x3F) + (v & 0xFF);
        return true;
    }
    return false;
}

bool nuts_phy_power_down(NutsPhy* p, bool down) {
    uint16_t v;
    if(p->kind == NutsPhyM88E1111) {
        if(!rd(p, 0, MII_BMCR, &v)) return false;
        v = down ? (uint16_t)(v | BMCR_PDOWN) : (uint16_t)(v & ~BMCR_PDOWN);
        return wr(p, 0, MII_BMCR, v);
    }
    if(p->kind == NutsPhyBcm84891) {
        if(down) {
            v = 0x2040u;
            (void)bcm_rd(p, MMD_PMA, C45_PMA_CTRL1, &v);
            if(v == 0x0000u) v = 0x2040u;
            return wr(p, MMD_PMA, C45_PMA_CTRL1, (uint16_t)(v | BMCR_PDOWN));
        }
        /* BCM84891L blanks MDIO to 0x0000 while BMCR_PDOWN is set, so write normal
         * 10G PMA_CTRL1 (0x2040) directly and wait for MDIO to return (~0.7-0.9 s). */
        if(!wr(p, MMD_PMA, C45_PMA_CTRL1, 0x2040u)) return false;
        for(int i = 0; i < 12; i++) {
            (void)inst_yield();
            uint16_t id = 0;
            if(rd(p, MMD_PMA, MII_PHYID1, &id) && id != 0x0000u && id != 0xFFFFu) return true;
            hal_delay_ms(120);
        }
        return true;
    }
    if(nuts_phy_is_c45(p)) {
        /* PMA/PMD control 1 bit 11: low power */
        if(!rd(p, MMD_PMA, C45_PMA_CTRL1, &v)) return false;
        v &= (uint16_t)~BMCR_RESET; /* reads 1 while the PHY restarts: writing it back would start over */
        v = down ? (uint16_t)(v | BMCR_PDOWN) : (uint16_t)(v & ~BMCR_PDOWN);
        return wr(p, MMD_PMA, C45_PMA_CTRL1, v);
    }
    return false;
}

bool nuts_phy_die_temp(NutsPhy* p, int16_t* temp_c_x10) {
    uint16_t v = 0;
    if(!p || !temp_c_x10) return false;
    if(p->kind == NutsPhyAqr) {
        if(!rd(p, MMD_VEND1, AQR_TEMP_REG, &v) || !v) return false; /* 0 until measured */
        *temp_c_x10 = (int16_t)(((int32_t)(int16_t)v * 10) / 256);
        return true;
    }
    if(p->kind == NutsPhyM88X3310) {
        /* 88X3310 sensor defaults off (0x9600) until bits 15:14 of 1F.F08A are cleared */
        if(rd(p, MMD_VEND2, MV_V2_TEMP_CTRL, &v) && (v & 0xC000u))
            wr(p, MMD_VEND2, MV_V2_TEMP_CTRL, (uint16_t)(v & ~0xC000u));
        if(!rd(p, MMD_VEND2, MV_V2_TEMP, &v) || v == 0x9600u) return false;
        *temp_c_x10 = (int16_t)(((int32_t)(v & 0xFFu) - 75) * 10);
        return true;
    }
    if(p->kind == NutsPhyCux3510c) {
        if(!rd(p, MMD_PCS, MV_PCS_TEMP, &v)) return false;
        *temp_c_x10 = (int16_t)(((int32_t)(v & 0xFFu) - 75) * 10);
        return true;
    }
    if(p->kind == NutsPhyBcm84891) {
        uint16_t deg = 0;
        if(!bcm_cmd(p, BCM_OP_GET_TEMP, &deg, 0u, 1u)) return false;
        /* Reject bit-dropped light-load MDIO glitches (e.g. 0x0027 -> 0x0007 = 7 C). */
        if(deg < 15u || deg > 125u) return false;
        *temp_c_x10 = (int16_t)((int16_t)deg * 10);
        return true;
    }
    return false;
}

void nuts_phy_fill_caps(
    const SfpInfo* sfp,
    const NutsPhy* phy,
    bool present,
    bool powered,
    bool ready,
    bool phy_ok,
    NpCaps* out) {
    memset(out, 0, sizeof(*out));
    if(present) out->flags |= NP_CAPS_FLAG_PRESENT;
    if(powered) out->flags |= NP_CAPS_FLAG_POWERED;
    if(!present || !powered || !ready || !sfp) return;

    out->flags |= NP_CAPS_FLAG_READY;
    strncpy(out->part, sfp->part, sizeof(out->part) - 1);

    uint32_t caps = 0;
    uint32_t allowed = NP_TEST_SFP | NP_TEST_LINK;

    if(sfp->copper) {
        out->flags |= NP_CAPS_FLAG_COPPER;
        if(phy_ok && phy) {
            out->phy_kind = (uint8_t)phy->kind;
            out->phy_id = phy->id;
            out->supported_speeds = (uint16_t)phy->supported;
            caps = phy->caps;
            if(phy->name) strncpy(out->chipset, phy->name, sizeof(out->chipset) - 1);
        } else {
            /* Opaque copper SFP without an exposed I2C PHY (e.g. Baudcom, Omada, XZSNET, QSFPTEK) */
            out->phy_kind = (uint8_t)NutsPhyNone;
            if(sfp->bitrate_mbps >= 10000u) {
                /* Opaque 10GBASE-T SFI-only module (e.g. QSFPTEK QT-SFP-10G-T): host SerDes runs
                 * at 10.3125 GBd (unsupported by 1.25 GBd bridge) and PHY MDIO is not exposed. */
                out->supported_speeds = NP_SPD_10000;
                caps = 0;
                strncpy(out->chipset, "Opaque 10G", sizeof(out->chipset) - 1);
            } else {
                out->supported_speeds = NP_SPD_1000F;
                caps = NP_CAP_LINK_OPTICAL;
                strncpy(out->chipset, "Opaque Copper", sizeof(out->chipset) - 1);
            }
        }
    } else {
        /* Optical fiber module (barebones: DOM + 1000BASE-X link + L2/L3 network tests).
         * Rev C's YT8531SH bridge SerDes runs at 1.25 GBd, so 10G optics test 1G + DOM. */
        out->flags |= NP_CAPS_FLAG_OPTICAL;
        out->phy_kind = (uint8_t)NutsPhyOptical;
        out->supported_speeds = NP_SPD_1000F;
        caps = NP_CAP_LINK_OPTICAL;
        if(sfp->has_dom) caps |= NP_CAP_DOM;
        strncpy(
            out->chipset,
            sfp->bitrate_mbps >= 10000u ? "Optical 10G" : "Optical",
            sizeof(out->chipset) - 1);
    }

    if(sfp->has_dom) caps |= NP_CAP_DOM;

    /* Derive Run 1 allowed tests purely from verified capabilities */
    if(caps & (NP_CAP_TDR_BASIC | NP_CAP_TDR_WAVE)) allowed |= NP_TEST_TDR;
    if(caps & (NP_CAP_LINK_COPPER)) allowed |= NP_TEST_BER;
    if(caps & (NP_CAP_HOST_SGMII | NP_CAP_LINK_OPTICAL))
        allowed |= NP_TEST_LOSS | NP_TEST_NEIGHBOR | NP_TEST_IP | NP_TEST_PING | NP_TEST_DNS | NP_TEST_EXTIP |
                   NP_TEST_SNIFFER;
    if(caps & (NP_CAP_POWER_DOWN | NP_CAP_LINK_OPTICAL)) allowed |= NP_TEST_BLINK; /* optics: the laser */
    if(caps & NP_CAP_RF_TONE) allowed |= NP_TEST_RF_SWEEP;
    if(caps & NP_CAP_NOISE_PSD) allowed |= NP_TEST_NOISE_PSD;
    if(caps & (NP_CAP_PKTGEN | NP_CAP_DEEP_LOOPBACK)) allowed |= NP_TEST_BERT_10G;

    out->caps = caps;
    out->allowed_tests = allowed;
    out->default_run_all = allowed & NP_TEST_DEFAULT_RUN_ALL;
}

bool nuts_phy_slower(const NutsPhy* p, const NutsPhyStatus* st) {
    return st->link && st->lp_valid && st->speed && st->speed < np_top_speed(p->advertised & (uint32_t)st->lp_adv);
}
