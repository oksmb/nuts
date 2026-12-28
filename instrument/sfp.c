#include "sfp.h"
#include "nuts_hal.h"

#include <stdio.h>
#include <string.h>

/* RollBall MDIO bridge (protocol as implemented by Linux mdio-i2c.c) */
#define RB_PAGE_REG  0x7F
#define RB_PAGE_MDIO 3
#define RB_PASSWORD  0x7B
#define RB_CMD       0x80
#define RB_DATA      0x81
#define RB_CMD_WRITE 0x01
#define RB_CMD_READ  0x02
#define RB_CMD_DONE  0x04

/* cage I2C addresses (7 bit) */
#define NUTS_I2C_SFP_A0  0x50
#define NUTS_I2C_SFP_A2  0x51
#define NUTS_I2C_SFP_PHY 0x56

static bool sfp_read_block(uint8_t addr7, uint8_t offset, uint8_t* buf, size_t len) {
    return hal_i2c_read(addr7, &offset, 1, buf, len);
}

static void sfp_copy_str(char* dst, const uint8_t* src, size_t len) {
    /* EEPROM strings are space padded, not terminated */
    while(len && (src[len - 1] == ' ' || src[len - 1] == 0)) len--;
    for(size_t i = 0; i < len; i++) dst[i] = (src[i] >= 0x20 && src[i] < 0x7F) ? (char)src[i] : '?';
    dst[len] = 0;
}

bool sfp_present(void) {
    return hal_i2c_probe(NUTS_I2C_SFP_A0);
}

/* Copper modules that say so nowhere in their EEPROM (they show up as optical): the ones
 * Linux lists for that reason in its SFP quirk table (drivers/net/phy/sfp.c). */
static bool known_copper(const char* part) {
    static const char* const parts[] = {
        "SFP-10G-T", "SFP-10GM-T", "SFP-2.5G-T", "SFP-10GT-CS-30M", "HC-10GE-113C", "RTSFP-10",
        "RTSFP-10G", "RTSFP-2.5G", "HXSX-ATRC-1", "HXSX-ATRI-1",
        "ASF-10G-T80", "UF-RJ45-10G-100", "10G-SFP+-T", "QT-SFP-10G-T",
        "SFP-GE-T", "SM331T", "SM331T(UN)", "BDTR-GB-P1RC", "XZS-SFP1G-T",
    };
    for(size_t i = 0; i < sizeof(parts) / sizeof(parts[0]); i++)
        if(strcmp(part, parts[i]) == 0) return true;
    return false;
}

/* Read-only probe for optical modules whose A0h[92] spoofs non-DOM (e.g. CXtec GLC-SX-MM-CX
 * 2015 variant) yet 0x51 serves live calibrated SFF-8472 DOM. Guards against 4-bank raw
 * AT24C08 EEPROMs (e.g. AMC GLC-SX-MM-AMC responding across 0x50..0x53) without writing. */
static bool probe_hidden_dom(void) {
    if(hal_i2c_probe(0x52)) return false; /* 4-bank raw AT24C08 EEPROM, not a DDM controller */
    uint8_t d[10];
    if(!sfp_read_block(NUTS_I2C_SFP_A2, 96, d, sizeof(d))) return false;
    uint16_t raw_t = (uint16_t)((d[0] << 8) | d[1]);
    uint16_t raw_v = (uint16_t)((d[2] << 8) | d[3]);
    if(raw_t == 0x0000u || raw_t == 0xFFFFu) return false;
    int16_t st = (int16_t)raw_t;
    /* Sanity bounds: -40 C..+115 C (-10240..29440) and Vcc 2.50 V..4.00 V (25000..40000) */
    return st >= -10240 && st <= 29440 && raw_v >= 25000u && raw_v <= 40000u;
}

static int16_t uw_to_dbm_x10(uint16_t tenth_uw) {
    if(tenth_uw <= 1) return INT16_MIN; /* dark: many modules never report less than 0.1 uW */
    /* 0.1 uW units -> 10 * dBm, without libm: peel off decades, then walk
     * the mantissa down in 0.1 dB steps (factor 10^0.01). */
    float mw = (float)tenth_uw / 10000.0f * 1.011579f; /* half a step more: rounds to the nearest */
    int16_t d = 0;
    while(mw >= 10.0f) {
        mw /= 10.0f;
        d += 100;
    }
    while(mw < 1.0f) {
        mw *= 10.0f;
        d -= 100;
    }
    while(mw >= 1.023293f) {
        mw /= 1.023293f;
        d += 1;
    }
    return d;
}

/* What this module should receive: its own low warning and alarm (A2h 38, 34), but nothing
 * laxer than the least average power IEEE 802.3 lets its kind of link have. Some modules
 * carry limits of no use (a 10GBASE-SR one: -20 dBm). */
static void rx_limits(SfpInfo* info, const uint8_t* e) {
    int16_t std = e[3] & 0x10 ? -99 : e[3] & 0x20 ? -144 : e[3] & 0x80 ? -158 : /* 10GBASE-SR, LR, ER */
                  e[6] & 0x01 ? -170 : e[6] & 0x02 ? -190 : /* 1000BASE-SX, LX */
                  info->bitrate_mbps > 2000u ? -99 : -140;
    info->rx_fair_x10 = std;
    info->rx_poor_x10 = (int16_t)(std - 40);
    uint8_t d[8]; /* the high alarm, low alarm, high warning, low warning; 0.1 uW */
    if(!info->has_dom || (e[92] & 0x10) || !sfp_read_block(NUTS_I2C_SFP_A2, 32, d, sizeof(d))) return;
    int16_t alarm = uw_to_dbm_x10((uint16_t)((d[2] << 8) | d[3]));
    int16_t warn = uw_to_dbm_x10((uint16_t)((d[6] << 8) | d[7]));
    if(warn == INT16_MIN || warn > -30) return; /* not filled in, or no limit */
    if(warn > std) info->rx_fair_x10 = warn;
    if(alarm > info->rx_poor_x10) info->rx_poor_x10 = alarm;
    if(info->rx_poor_x10 > info->rx_fair_x10) info->rx_poor_x10 = info->rx_fair_x10;
}

static uint8_t id_bytes[37]; /* EEPROM 0..36 from the last sfp_read_info */
static bool id_valid;

bool sfp_read_info(SfpInfo* info) {
    uint8_t e[96];
    id_valid = false;
    memset(info, 0, sizeof(*info));
    /* read in two chunks: some module EEPROMs dislike long sequential reads */
    if(!sfp_read_block(NUTS_I2C_SFP_A0, 0, e, 48)) return false;
    if(!sfp_read_block(NUTS_I2C_SFP_A0, 48, e + 48, 48)) return false;
    memcpy(id_bytes, e, sizeof(id_bytes));
    id_valid = true;
    info->identifier = e[0];
    info->connector = e[2];
    memcpy(info->compliance, e + 3, 8);
    info->bitrate_mbps = (uint16_t)(e[12] * 100u);
    sfp_copy_str(info->vendor, e + 20, 16);
    sfp_copy_str(info->part, e + 40, 16);
    sfp_copy_str(info->rev, e + 56, 4);
    sfp_copy_str(info->serial, e + 68, 16);
    /* byte 6 bit 3: 1000BASE-T; connector 0x22: RJ45; extended compliance (byte 36,
     * SFF-8024): 0x16 10GBASE-T SFI, 0x1C 10GBASE-T short reach, 0x1D 5GBASE-T,
     * 0x1E 2.5GBASE-T */
    info->copper = (e[6] & 0x08) || e[2] == 0x22 || e[36] == 0x16 || (e[36] >= 0x1C && e[36] <= 0x1E) ||
                   known_copper(info->part);
    /* Raw 4-bank AT24C08 EEPROMs (0x50..0x53, e.g. AMC, Baudcom, Omada, XZSNET) never carry
     * live SFF-8472 DOM — even when A0h[92] spoofs 0x68 with static fake DOM bytes in 0x51! */
    bool raw_at24c08 = hal_i2c_probe(0x52) && hal_i2c_probe(0x53);
    info->has_dom = (e[92] & 0x40) != 0 && !info->copper && !raw_at24c08;
    if(!raw_at24c08 && !info->has_dom && probe_hidden_dom()) {
        info->has_dom = true;
        info->hidden_dom = true;
    }
    if(!info->copper) rx_limits(info, e);
    return true;
}

bool sfp_read_dom(SfpDom* dom) {
    uint8_t d[10];
    if(!sfp_read_block(NUTS_I2C_SFP_A2, 96, d, 10)) return false;
    int16_t t = (int16_t)((d[0] << 8) | d[1]);
    dom->temp_c_x10 = (int16_t)((t * 10) / 256);
    dom->vcc_mv = (uint16_t)(((d[2] << 8) | d[3]) / 10);
    dom->tx_bias_ua = (uint16_t)(((d[4] << 8) | d[5]) * 2u);
    dom->tx_dbm_x10 = uw_to_dbm_x10((uint16_t)((d[6] << 8) | d[7]));
    dom->rx_dbm_x10 = uw_to_dbm_x10((uint16_t)((d[8] << 8) | d[9]));
    return true;
}

/* ---- RollBall ----------------------------------------------------------- */

static bool rb_select_page(void) {
    uint8_t page[2] = {RB_PAGE_REG, RB_PAGE_MDIO};
    return hal_i2c_write(NUTS_I2C_SFP_A2, page, 2);
}

static uint8_t rb_last_status; /* for the console's debug commands */
static char rb_fail; /* the step of the last failed RollBall command: P page, D data, C command,
                      * T never done (status in rb_last_status), R result read */
static bool rb_guard_xx64; /* blocks *.xx64 over RollBall (Wiitek V10 IAP landmine) */

uint8_t sfp_rollball_status(void) {
    return rb_last_status;
}

void sfp_rollball_guard_xx64(bool enable) {
    rb_guard_xx64 = enable;
}

bool sfp_rollball_guard_xx64_on(void) {
    return rb_guard_xx64;
}

static bool rb_command(uint8_t cmd, const uint8_t* data, size_t len) {
    uint8_t buf[8];
    if(len > 6) return false;
    rb_fail = 'P';
    if(!rb_select_page()) return false;
    buf[0] = RB_DATA;
    memcpy(buf + 1, data, len);
    rb_fail = 'D';
    if(!hal_i2c_write(NUTS_I2C_SFP_A2, buf, len + 1)) return false;
    buf[0] = RB_CMD;
    buf[1] = cmd;
    rb_fail = 'C';
    if(!hal_i2c_write(NUTS_I2C_SFP_A2, buf, 2)) return false;
    /* Adaptive polling: 1 ms polls for the first 20 ms capture AQR113C's 3-10 ms RollBall
     * latency; ramp to 5 ms (20-60 ms) then 20 ms (>60 ms) so slow V12/V13 ODM MCUs
     * (120-480 ms latency) aren't starved by constant I2C interrupts while bit-banging MDIO. */
    rb_fail = 'T';
    uint32_t t0 = hal_ms();
    for(int i = 0; i < 300; i++) {
        uint32_t elapsed = hal_ms() - t0;
        hal_delay_ms(elapsed < 20u ? 1u : elapsed < 60u ? 5u : 20u);
        uint8_t st = 0;
        if(sfp_read_block(NUTS_I2C_SFP_A2, RB_CMD, &st, 1)) rb_last_status = st;
        if(st == RB_CMD_DONE) {
            rb_fail = 0;
            return true;
        }
        if(elapsed >= 1600u) break; /* V12/V13 RollBall MCUs can take up to ~480 ms */
    }
    return false;
}

static bool rb_read(uint8_t devad, uint16_t reg, uint16_t* value) {
    if(rb_guard_xx64 && (reg & 0xFFu) == 0x64u) return false;
    uint8_t rq[3] = {devad, (uint8_t)(reg >> 8), (uint8_t)reg};
    uint8_t res[6];
    if(!rb_command(RB_CMD_READ, rq, 3)) return false;
    /* as Linux reads it (mdio-i2c.c): six bytes from the command byte on, the value at
     * 0x84..0x85 (0x80 command, 0x81 device, 0x82..0x83 register) */
    if(!sfp_read_block(NUTS_I2C_SFP_A2, RB_CMD, res, 6)) {
        rb_fail = 'R';
        return false;
    }
    *value = (uint16_t)((res[4] << 8) | res[5]);
    return true;
}

static bool rb_write(uint8_t devad, uint16_t reg, uint16_t value) {
    if(rb_guard_xx64 && (reg & 0xFFu) == 0x64u) return false;
    uint8_t rq[5] = {devad, (uint8_t)(reg >> 8), (uint8_t)reg, (uint8_t)(value >> 8), (uint8_t)value};
    return rb_command(RB_CMD_WRITE, rq, 5);
}

bool sfp_rollball_unlock(void) {
    uint8_t pw[5] = {RB_PASSWORD, 0xFF, 0xFF, 0xFF, 0xFF};
    return hal_i2c_write(NUTS_I2C_SFP_A2, pw, 5);
}

static bool rb_unlock(void) {
    uint8_t pw[5] = {RB_PASSWORD, 0xFF, 0xFF, 0xFF, 0xFF};
    return hal_i2c_write(NUTS_I2C_SFP_A2, pw, 5);
}

/* ---- MDIO --------------------------------------------------------------- */

bool sfp_mdio_read(SfpMdio mode, uint8_t devad, uint16_t reg, uint16_t* value) {
    uint8_t rd[2];
    switch(mode) {
    case SfpMdioC22: {
        uint8_t a = (uint8_t)reg;
        if(!hal_i2c_read(NUTS_I2C_SFP_PHY, &a, 1, rd, 2)) return false;
        *value = (uint16_t)((rd[0] << 8) | rd[1]);
        return true;
    }
    case SfpMdioC45: {
        uint8_t a[3] = {(uint8_t)(0x20 | devad), (uint8_t)(reg >> 8), (uint8_t)reg};
        if(!hal_i2c_read(NUTS_I2C_SFP_PHY, a, 3, rd, 2)) return false;
        *value = (uint16_t)((rd[0] << 8) | rd[1]);
        return true;
    }
    case SfpMdioC45Bit5: {
        /* 88X3310 direct 0x56 bridge: executes MDIO read on STOP, then returns 2 bytes */
        uint8_t a[3] = {(uint8_t)(0x20 | (devad & 0x1F)), (uint8_t)(reg >> 8), (uint8_t)reg};
        if(!hal_i2c_write(NUTS_I2C_SFP_PHY, a, 3)) return false;
        hal_delay_ms(2);
        if(!hal_i2c_read(NUTS_I2C_SFP_PHY, NULL, 0, rd, 2)) return false;
        *value = (uint16_t)((rd[0] << 8) | rd[1]);
        return true;
    }
    case SfpMdioRollball:
        return rb_read(devad, reg, value);
    default:
        return false;
    }
}

bool sfp_mdio_write(SfpMdio mode, uint8_t devad, uint16_t reg, uint16_t value) {
    switch(mode) {
    case SfpMdioC22: {
        uint8_t b[3] = {(uint8_t)reg, (uint8_t)(value >> 8), (uint8_t)value};
        return hal_i2c_write(NUTS_I2C_SFP_PHY, b, 3);
    }
    case SfpMdioC45: {
        uint8_t b[5] = {
            (uint8_t)(0x20 | devad),
            (uint8_t)(reg >> 8),
            (uint8_t)reg,
            (uint8_t)(value >> 8),
            (uint8_t)value};
        return hal_i2c_write(NUTS_I2C_SFP_PHY, b, 5);
    }
    case SfpMdioC45Bit5: {
        uint8_t b[5] = {
            (uint8_t)(devad & 0x1F),
            (uint8_t)(reg >> 8),
            (uint8_t)reg,
            (uint8_t)(value >> 8),
            (uint8_t)value};
        return hal_i2c_write(NUTS_I2C_SFP_PHY, b, 5);
    }
    case SfpMdioRollball:
        return rb_write(devad, reg, value);
    default:
        return false;
    }
}

/* Nothing answering reads 0x0000 or 0xFFFF. Multi-gig modules often have some other
 * device at 0x56 whose register 2 reads small junk (0x0002, 0x0082 on the first two
 * tried), so on those RollBall goes first and an unrecognised clause 22 ID there last. */
static bool id_plausible(uint16_t id1) {
    return id1 != 0x0000 && id1 != 0xFFFF;
}

static bool c22_id(uint16_t* id1) {
    uint16_t id2 = 0;
    return sfp_mdio_read(SfpMdioC22, 0, 2, id1) && sfp_mdio_read(SfpMdioC22, 0, 3, &id2) && id_plausible(*id1);
}

/* what detection saw, for the SFP report when no PHY was found */
static char trace[48];
static size_t trace_len;

static void trace_add(const char* fmt, unsigned v) {
    if(trace_len >= sizeof(trace) - 1) return;
    int n = snprintf(trace + trace_len, sizeof(trace) - trace_len, fmt, v);
    if(n > 0) trace_len = trace_len + (size_t)n < sizeof(trace) ? trace_len + (size_t)n : sizeof(trace) - 1;
}

const char* sfp_probe_trace(void) {
    return trace;
}

static bool rollball_id(void) {
    uint16_t id1 = 0, id2 = 0;
    trace_add(" RB", 0);
    if(!hal_i2c_probe(NUTS_I2C_SFP_A2)) {
        trace_add(" absent", 0);
        return false;
    }
    /* Never send RollBall unlock/page-select writes to a raw 4-bank AT24C08 EEPROM
     * (0x50..0x53, e.g. AMC GLC-SX-MM-AMC) — that would overwrite EEPROM bytes! */
    if(hal_i2c_probe(0x52) && hal_i2c_probe(0x53)) return false;
    /* two tries, a pause between: the module's controller may be busy */
    for(int i = 0; i < 2; i++) {
        if(i) hal_delay_ms(300);
        if(!rb_unlock())
            trace_add(" U", 0);
        else if(!rb_read(1, 2, &id1) || !rb_read(1, 3, &id2))
            trace_add(rb_fail == 'T' ? " T%02X" : " %c", rb_fail == 'T' ? rb_last_status : (unsigned)rb_fail);
        else if(!id_plausible(id1))
            trace_add(" I%04X", id1);
        else
            return true;
    }
    return false;
}

SfpMdio sfp_mdio_detect(void) {
    uint16_t id1 = 0, id2 = 0;
    uint8_t e[37];
    trace_len = 0;
    trace[0] = 0;
    rb_guard_xx64 = false;
    /* the EEPROM as SFP Info read it, if it did: another read just before RollBall is
     * one more thing a busy module controller has to answer */
    if(id_valid) memcpy(e, id_bytes, sizeof(e));
    /* Faster than 1G by its EEPROM: byte 12, nominal bit rate in 100 MBd (a 1G module says
     * 12 or 13); byte 3 bits 7:4, 10G Ethernet compliance; byte 36, 10G/5G/2.5GBASE-T.
     * RollBall writes land in the A2 page's user EEPROM on a module without the bridge, so
     * a plain 1G module is only tried for it after everything else. */
    bool multigig = (id_valid || sfp_read_block(NUTS_I2C_SFP_A0, 0, e, sizeof(e))) &&
                    (e[12] >= 25 || (e[3] & 0xF0) || e[36] == 0x16 || (e[36] >= 0x1C && e[36] <= 0x1E));
    /* On the first board a Wiitek SFP-10G-T's RollBall answered on its own, but not just
     * after the clause 45 probe below; RollBall first, before anything touches 0x56. */
    if(multigig && rollball_id()) return SfpMdioRollball;
    bool phy56 = hal_i2c_probe(NUTS_I2C_SFP_PHY);
    trace_add(phy56 ? " 56" : " 56 absent", 0);
    if(phy56) {
        /* Marvell 1G (88E1111): clause 22 PHY ID registers 2 and 3 */
        if(c22_id(&id1) && id1 == 0x0141) return SfpMdioC22;
        trace_add(" %04X", id1);
        /* clause 45 PMA/PMD device identifier 1.2 / 1.3 (STOP-terminated 88X3310 bridge first,
         * then repeated-start C45) */
        id1 = 0;
        if(sfp_mdio_read(SfpMdioC45Bit5, 1, 2, &id1) && sfp_mdio_read(SfpMdioC45Bit5, 1, 3, &id2) &&
           id_plausible(id1) && id1 != 0x0002)
            return SfpMdioC45Bit5;
        id1 = 0;
        if(sfp_mdio_read(SfpMdioC45, 1, 2, &id1) && sfp_mdio_read(SfpMdioC45, 1, 3, &id2) && id_plausible(id1))
            return SfpMdioC45;
        trace_add(" %04X", id1);
    }
    if(phy56 && c22_id(&id1)) return SfpMdioC22;
    if(!multigig && rollball_id()) return SfpMdioRollball;
    return SfpMdioNone;
}
