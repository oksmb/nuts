/* RGMII timing calibration: see rgmii.h. */
#include "rgmii.h"
#include "inst.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define FRAME_LEN 512
#define GEN_BURST 4 /* the MAC's receive ring holds six */

const uint16_t rgmii_loop_lens[RGMII_LOOP_LENS] = {64, 128, 256, 512, 1024, 1514};

/* a frame to the board itself: every payload byte `pattern`, or (RGMII_PATTERN_MIX) runs
 * that toggle every data line both ways */
static void tx_frame_len(uint8_t* f, uint16_t pattern, uint16_t len) {
    memcpy(f, inst.mac, 6);
    memcpy(f + 6, inst.mac, 6);
    f[12] = 0x88;
    f[13] = 0xB6; /* IEEE 802 local experimental EtherType 2 */
    for(int i = 14; i < len; i++) {
        if(pattern != RGMII_PATTERN_MIX) {
            f[i] = (uint8_t)pattern;
            continue;
        }
        switch((i / 64) % 4) {
        case 0: f[i] = i & 1 ? 0xAA : 0x55; break;
        case 1: f[i] = i & 1 ? 0xFF : 0x00; break;
        case 2: f[i] = (uint8_t)(1u << (i % 8)); break;
        default: f[i] = (uint8_t)(i * 37u + 11u); break;
        }
    }
}

static void tx_frame(uint8_t* f, uint16_t pattern) {
    tx_frame_len(f, pattern, FRAME_LEN);
}

/* one frame out through the looping bridge and back: 0 intact, 1 damaged, 2 lost */
static int loop_one(const uint8_t* f, uint16_t len, RgmiiLoop* r) {
    HalMacStats s0, s1;
    while(hal_mac_rx(inst.us.rx, US_FRAME_MAX)) {
    }
    hal_mac_stats(&s0);
    if(!hal_mac_tx(f, len)) return 2;
    size_t n = 0;
    uint32_t t0 = hal_ms();
    while(!(n = hal_mac_rx(inst.us.rx, US_FRAME_MAX)) && hal_ms() - t0 < 20) hal_delay_ms(1);
    if(!n) return 2;
    hal_mac_stats(&s1);
    bool flagged = s1.rx_err != s0.rx_err;
    if(!flagged && n == len && memcmp(inst.us.rx, f, len) == 0) return 0;
    if(r) {
        if(n < len) {
            size_t d = len - n;
            r->shorter++;
            r->short_by[d < 4 ? 0 : d < 16 ? 1 : d < 256 ? 2 : 3]++;
        }
        for(size_t i = 0; i < n && i < len; i++) {
            uint8_t x = inst.us.rx[i] ^ f[i];
            if(!x) continue;
            if(r->first_lo == 0xFFFF || i < r->first_lo) r->first_lo = (uint16_t)i;
            for(int b = 0; b < 8; b++)
                if(x & (1u << b)) r->flips[b]++;
        }
        /* the first wrong byte of this frame, for the range */
        for(size_t i = 0; i < n && i < len; i++)
            if(inst.us.rx[i] != f[i]) {
                if(r->first_hi == 0xFFFF || i > r->first_hi) r->first_hi = (uint16_t)i;
                break;
            }
    }
    return 1;
}

void rgmii_loop_sweep(RgmiiLoop* r, uint16_t pattern) {
    uint8_t* f = inst.us.tx;
    memset(r, 0, sizeof(*r));
    r->first_lo = r->first_hi = 0xFFFF;
    tx_frame_len(f, pattern, US_FRAME_MAX);
    hal_mac_stats(&r->before);
    for(int l = 0; l < RGMII_LOOP_LENS; l++)
        for(int i = 0; i < RGMII_LOOP_FRAMES; i++) {
            int o = loop_one(f, rgmii_loop_lens[l], r);
            if(o == 0) r->ok[l]++;
            else if(o == 1) r->damaged[l]++;
            else r->lost[l]++;
        }
    hal_mac_stats(&r->after);
}

uint8_t rgmii_loop_count(uint16_t pattern, uint16_t len, uint8_t n) {
    uint8_t* f = inst.us.tx;
    uint8_t ok = 0;
    tx_frame_len(f, pattern, len);
    for(int i = 0; i < n; i++) ok += loop_one(f, len, NULL) == 0;
    return ok;
}

/* the setting in use: how many of n frames did not reach the bridge intact (the frames
 * looped back are drained) */
static uint8_t tx_bad(const uint8_t* f, uint8_t n) {
    uint16_t good = 0;
    if(!bridge_rgmii_checker_read(&good, NULL)) return n; /* reading clears the count */
    for(int i = 0; i < n; i++) hal_mac_tx(f, FRAME_LEN);
    hal_delay_ms(1);
    while(hal_mac_rx(inst.us.rx, US_FRAME_MAX)) {
    }
    if(!bridge_rgmii_checker_read(&good, NULL)) return n;
    return good >= n ? 0 : (uint8_t)(n - good);
}

uint8_t rgmii_tx_pattern(uint16_t pattern, uint8_t n) {
    uint8_t* f = inst.us.tx; /* the IP stack's frame buffer: nothing else runs */
    tx_frame(f, pattern);
    if(!bridge_rgmii_checker_start()) return n;
    return tx_bad(f, n);
}

/* n frames of len bytes out and back, a few at a time (the MAC's receive ring holds six):
 * how many came back intact */
static uint8_t loop_bursts(const uint8_t* f, uint16_t len, uint8_t n) {
    uint8_t ok = 0;
    while(hal_mac_rx(inst.us.rx, US_FRAME_MAX)) {
    }
    for(uint8_t sent = 0; sent < n;) {
        uint8_t k = n - sent < GEN_BURST ? (uint8_t)(n - sent) : GEN_BURST, got = 0;
        for(uint8_t i = 0; i < k; i++) hal_mac_tx(f, len);
        sent += k;
        uint32_t t0 = hal_ms();
        while(got < k && hal_ms() - t0 < 3) {
            size_t m = hal_mac_rx(inst.us.rx, US_FRAME_MAX);
            if(!m) {
                hal_delay_ms(1);
                continue;
            }
            got++;
            ok += m == len && memcmp(inst.us.rx, f, len) == 0;
        }
    }
    return ok;
}

/* the widest run of clean entries (bad[i] == 0) in n: its length, *mid its middle */
static uint8_t widest(const uint8_t* bad, uint8_t n, uint8_t* mid) {
    uint8_t best = 0, run = 0;
    for(uint8_t i = 0; i <= n; i++) {
        if(i < n && !bad[i]) {
            run++;
            continue;
        }
        if(run > best) {
            best = run;
            *mid = (uint8_t)(i - run + (run - 1) / 2);
        }
        run = 0;
    }
    return best;
}

bool rgmii_calibrate(RgmiiCal* c) {
    uint8_t* f = inst.us.tx;
    memset(c, 0, sizeof(*c));
    c->tx_delay = BRIDGE_TX_DEFAULT;
    c->rx_delay = BRIDGE_RX_DEFAULT;
    hal_mac_set_speed(1000, true);
    if(!bridge_loopback(true, 1000) || !bridge_rgmii_checker_start()) {
        bridge_set_rgmii_delays(c->tx_delay, c->rx_delay);
        hal_mac_tx_timing(false, 0);
        return false;
    }

    /* transmit: the bridge's delay steps against the MAC's polarity and delay step */
    tx_frame(f, RGMII_PATTERN_MIX);
    for(uint8_t d = 0; d < BRIDGE_TX_STEPS; d++) {
        bridge_set_rgmii_delays(d, c->rx_delay);
        for(int inv = 0; inv < 2; inv++)
            for(uint8_t step = 0; step < 8; step++) {
                hal_mac_tx_timing(inv, step);
                c->bad[inv][step][d] = tx_bad(f, RGMII_TX_FRAMES);
            }
    }
    /* the widest clean window of bridge steps; on a tie, TXC normal, the earlier step */
    for(int inv = 0; inv < 2; inv++)
        for(uint8_t step = 0; step < 8; step++) {
            uint8_t mid = 0, w = widest(c->bad[inv][step], BRIDGE_TX_STEPS, &mid);
            if(w > c->tx_width) {
                c->tx_width = w;
                c->invert = inv;
                c->step = step;
                c->tx_delay = mid;
            }
        }
    c->tx_ok = c->tx_width > 0;
    hal_mac_tx_timing(c->invert, c->step);

    /* receive: the bridge's receive delay steps, frames looped back to the MAC */
    for(uint8_t d = 0; d < BRIDGE_RX_STEPS; d++) {
        bridge_set_rgmii_delays(c->tx_delay, d);
        c->rx_bad[d] = (uint8_t)(RGMII_RX_FRAMES - loop_bursts(f, FRAME_LEN, RGMII_RX_FRAMES));
    }
    uint8_t mid = BRIDGE_RX_DEFAULT;
    c->rx_width = widest(c->rx_bad, BRIDGE_RX_STEPS, &mid);
    c->rx_ok = c->rx_width > 0;
    if(c->rx_ok) c->rx_delay = mid;
    bridge_set_rgmii_delays(c->tx_delay, c->rx_delay);

    /* the 1G data path's check: long frames out and back */
    tx_frame_len(f, RGMII_PATTERN_MIX, 1514);
    c->rx_long = loop_bursts(f, 1514, RGMII_LONG_FRAMES);
    bridge_loopback(false, 1000);
    return c->tx_ok && c->rx_ok;
}

static void add(char* buf, size_t size, size_t* len, const char* fmt, ...) __attribute__((format(printf, 4, 5)));
static void add(char* buf, size_t size, size_t* len, const char* fmt, ...) {
    va_list ap;
    if(*len >= size) return;
    va_start(ap, fmt);
    int n = vsnprintf(buf + *len, size - *len, fmt, ap);
    va_end(ap);
    if(n > 0) *len = *len + (size_t)n < size ? *len + (size_t)n : size - 1;
}

static char cell(uint8_t bad, uint8_t of) {
    return !bad ? 'o' : bad >= of ? 'X' : "0123456789ABCDEF"[bad & 15];
}

void rgmii_text(const RgmiiCal* c, char* buf, size_t size) {
    size_t len = 0;
    char row[BRIDGE_RX_STEPS + 1];
    buf[0] = 0;
    add(buf, size, &len, "RGMII TX, bad of %u,\n bridge 0..2.25 ns:\n", RGMII_TX_FRAMES);
    for(int inv = 0; inv < 2; inv++)
        for(int step = 0; step < 8; step++) {
            for(int d = 0; d < BRIDGE_TX_STEPS; d++) row[d] = cell(c->bad[inv][step][d], RGMII_TX_FRAMES);
            row[BRIDGE_TX_STEPS] = 0;
            add(buf, size, &len, " %c%d %s\n", inv ? '/' : 'c', step, row);
        }
    if(c->tx_ok)
        add(buf, size, &len, " using %c%u +%u.%02u ns\n", c->invert ? '/' : 'c', c->step,
            bridge_tx_delay_ps(c->tx_delay) / 1000, bridge_tx_delay_ps(c->tx_delay) % 1000 / 10);
    else
        add(buf, size, &len, " no clean setting:\n a TXD line? TXC PA2?\n");
    add(buf, size, &len, "RGMII RX, bad of %u:\n", RGMII_RX_FRAMES);
    for(int d = 0; d < BRIDGE_RX_STEPS; d++) row[d] = cell(c->rx_bad[d], RGMII_RX_FRAMES);
    add(buf, size, &len, " 0-1.8 %.13s\n 1.9-4.2 %.16s\n", row, row + 13);
    if(c->rx_ok)
        add(buf, size, &len, " using +%u.%02u ns\n", bridge_rx_delay_ps(c->rx_delay) / 1000,
            bridge_rx_delay_ps(c->rx_delay) % 1000 / 10);
    else
        add(buf, size, &len, " no clean setting:\n an RXD line? RXC PC0?\n");
    add(buf, size, &len, "RGMII RX 1514 B %u/%u\n", c->rx_long, RGMII_LONG_FRAMES);
}
