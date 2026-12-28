/* Aquantia / Marvell AQR113C advanced L1 cable-lab diagnostics & control: see aqr_diag.h. */
#include "aqr_diag.h"
#include "inst.h"
#include "nuts_hal.h"

#include <stdio.h>
#include <string.h>

/* MMD definitions */
#define MMD_PMA   1u
#define MMD_PCS   3u
#define MMD_PHYXS 4u
#define MMD_GBE   0x1Du
#define MMD_VEND1 0x1Eu

/* AQR113C Global Mailbox (MMD 0x1E) */
#define AQR_MB_CTRL     0x0200u
#define AQR_MB_CRC      0x0201u
#define AQR_MB_ADDR_MSW 0x0202u
#define AQR_MB_ADDR_LSW 0x0203u
#define AQR_MB_DATA_MSW 0x0204u
#define AQR_MB_DATA_LSW 0x0205u

#define AQR_MB_EXEC     0x8000u
#define AQR_MB_WRITE    0x4000u
#define AQR_MB_CRC_RST  0x1000u
#define AQR_MB_BUSY     0x0100u

/* AQR113C FW / Diag / Tone / Loopback registers */
#define AQR_FW_ID       0x0020u /* 1E.0020 */
#define AQR_FW_BUILD    0xC885u /* 1E.C885 */
#define AQR_DRAM_VER    0x3FFE0200u
#define AQR_C441_CFG    0xC441u /* bit 13 = msw_first for 32-bit counters */
#define AQR_DIAG_CTRL   0xC470u /* 1E.C470 */
#define AQR_DIAG_BUSY   0xC831u /* 1E.C831 bit 15 = uP busy */
#define AQR_DIAG_PTR_HI 0xC802u /* 1E.C802 */
#define AQR_DIAG_PTR_LO 0xC804u /* 1E.C804 */
#define AQR_TONE_GEN    0x0311u /* 1E.0311 */
#define AQR_TONE_DET    0x0312u /* 1E.0312 */
#define AQR_TONE_PWR    0x0313u /* 1E.0313 (signed int8, 0.5 dBm/LSB) */
#define AQR_LB_CTRL     0xC444u /* 04.C444 */
#define AQR_LB_ECHO     0xC888u /* 1E.C888 */

#define AQR_TDR_MAX_SAMPLES 292u /* up to ~125 m past TX pulse at 200 MSPS (1168 B on stack) */
#define AQR_PSD_SAMPLES     128u /* 64 words = 128 int16 samples on stack */

static bool rd(const NutsPhy* phy, uint8_t mmd, uint16_t reg, uint16_t* v) {
    return phy && phy->kind == NutsPhyAqr && sfp_mdio_read(phy->mdio, mmd, reg, v);
}

static bool wr(const NutsPhy* phy, uint8_t mmd, uint16_t reg, uint16_t v) {
    return phy && phy->kind == NutsPhyAqr && sfp_mdio_write(phy->mdio, mmd, reg, v);
}

static bool aqr_msw_first(const NutsPhy* phy) {
    uint16_t c441 = 0;
    return rd(phy, MMD_VEND1, AQR_C441_CFG, &c441) && (c441 & (1u << 13)) != 0;
}

static bool aqr_rd32(const NutsPhy* phy, uint8_t mmd, uint16_t lsw_reg, bool msw_first, uint16_t msw_mask,
                     uint32_t* out) {
    uint16_t lsw = 0, msw = 0;
    if(msw_first) {
        if(!rd(phy, mmd, (uint16_t)(lsw_reg + 1u), &msw) || !rd(phy, mmd, lsw_reg, &lsw)) return false;
    } else {
        if(!rd(phy, mmd, lsw_reg, &lsw) || !rd(phy, mmd, (uint16_t)(lsw_reg + 1u), &msw)) return false;
    }
    *out = ((uint32_t)(msw & msw_mask) << 16) | lsw;
    return true;
}

static uint32_t isqrt64(uint64_t x) {
    uint64_t r = 0;
    uint64_t bit = 1ull << 62;
    while(bit > x) bit >>= 2;
    while(bit != 0) {
        if(x >= r + bit) {
            x -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return (uint32_t)r;
}

/* ---- DRAM Mailbox & Firmware Info --------------------------------------- */

static bool aqr_mb_wait_ready(const NutsPhy* phy) {
    for(int i = 0; i < 20; i++) {
        uint16_t st = 0;
        if(!rd(phy, MMD_VEND1, AQR_MB_CTRL, &st)) return false;
        if(!(st & AQR_MB_BUSY)) return true;
        hal_delay_ms(1);
    }
    return false;
}

/* words from number `full` on are read as signed 16-bit values, which takes a third less time */
static bool mb_read(NutsPhy* phy, uint32_t addr32, uint32_t* words, size_t count, size_t full) {
    if(!phy || phy->kind != NutsPhyAqr || !words || (addr32 & 3u)) return false;
    if(!wr(phy, MMD_VEND1, AQR_MB_CTRL, AQR_MB_CRC_RST)) return false;
    if(!wr(phy, MMD_VEND1, AQR_MB_ADDR_MSW, (uint16_t)(addr32 >> 16))) return false;
    if(!wr(phy, MMD_VEND1, AQR_MB_ADDR_LSW, (uint16_t)(addr32 & 0xFFFCu))) return false;

    for(size_t i = 0; i < count; i++) {
        if((i & 7u) == 0u && !inst_yield()) return false;
        if(!wr(phy, MMD_VEND1, AQR_MB_CTRL, AQR_MB_EXEC)) return false;
        /* RollBall I2C round-trip (~10-15 ms) is >200x slower than AQR's uP DRAM fetch
         * (<50 us), so polling BUSY on every word wastes 25% of total TDR capture time. */
        if((phy->mdio != SfpMdioRollball || i == 0) && !aqr_mb_wait_ready(phy)) return false;
        uint16_t msw = 0, lsw = 0;
        if(i < full && !rd(phy, MMD_VEND1, AQR_MB_DATA_MSW, &msw)) return false;
        if(!rd(phy, MMD_VEND1, AQR_MB_DATA_LSW, &lsw)) return false;
        words[i] = i < full ? ((uint32_t)msw << 16) | lsw : (uint32_t)(int32_t)(int16_t)lsw;
    }
    return true;
}

bool aqr_mb_read_words(NutsPhy* phy, uint32_t addr32, uint32_t* words, size_t count) {
    return mb_read(phy, addr32, words, count, count);
}

bool aqr_fw_info(NutsPhy* phy, AqrFwInfo* out) {
    if(!phy || phy->kind != NutsPhyAqr || !out) return false;
    memset(out, 0, sizeof(*out));
    if(!rd(phy, MMD_VEND1, AQR_FW_ID, &out->fw_id)) return false;
    (void)rd(phy, MMD_VEND1, AQR_FW_BUILD, &out->fw_build);
    out->die_temp_valid = nuts_phy_die_temp(phy, &out->die_temp_x10);

    uint32_t w[16];
    if(aqr_mb_read_words(phy, AQR_DRAM_VER, w, 16)) {
        size_t pos = 0;
        for(size_t i = 0; i < 16 && pos < sizeof(out->ver_str) - 1u; i++) {
            for(int b = 0; b < 4 && pos < sizeof(out->ver_str) - 1u; b++) {
                uint8_t c = (uint8_t)((w[i] >> (8 * b)) & 0xFFu);
                if(c == 0) {
                    out->ver_str[pos] = '\0';
                    return true;
                }
                if(c >= 0x20u && c <= 0x7Eu) out->ver_str[pos++] = (char)c;
            }
        }
        out->ver_str[pos] = '\0';
    }
    return true;
}

/* ---- LDPC Iteration 1..8 Histogram & PCS Counters ----------------------- */

void aqr_ldpc_finalize(AqrLdpcStats* st) {
    if(!st) return;
    uint64_t good = 0;
    uint64_t weighted = 0;
    uint64_t ge2 = 0;
    for(int i = 0; i < 8; i++) {
        good += st->iter[i];
        weighted += (uint64_t)(i + 1) * st->iter[i];
        if(i >= 1) ge2 += st->iter[i];
    }
    st->good_frames = good > UINT32_MAX ? UINT32_MAX : (uint32_t)good;
    if(good > 0) {
        uint64_t avg = (weighted * 1000ull + good / 2ull) / good;
        st->avg_iter_x1000 = avg > 65535ull ? 65535u : (uint16_t)avg;
        uint64_t pct = (ge2 * 1000ull + good / 2ull) / good;
        st->iter2_pct_x10 = pct > 1000ull ? 1000u : (uint16_t)pct;
    } else {
        st->avg_iter_x1000 = 0;
        st->iter2_pct_x10 = 0;
    }
}

bool aqr_ldpc_read(NutsPhy* phy, AqrLdpcStats* out) {
    if(!phy || phy->kind != NutsPhyAqr || !out) return false;
    memset(out, 0, sizeof(*out));
    bool mf = aqr_msw_first(phy);

    if(!aqr_rd32(phy, MMD_PCS, 0xE820u, mf, 0xFFFFu, &out->uncorr)) return false;
    if(!aqr_rd32(phy, MMD_PCS, 0xE810u, mf, 0x003Fu, &out->crc8)) return false;

    for(int i = 0; i < 5; i++) {
        if(!aqr_rd32(phy, MMD_PCS, (uint16_t)(0xE840u + 2u * (uint16_t)i), mf, 0xFFFFu, &out->iter[i]))
            return false;
    }
    /* 6 to 8 passes: here on the AQR113C (read live), at E850 on the older X557 */
    for(int i = 0; i < 3; i++) {
        uint16_t v = 0;
        if(!rd(phy, MMD_PCS, (uint16_t)(0xE84Au + (uint16_t)i), &v)) return false;
        out->iter[5 + i] = v;
    }

    (void)aqr_rd32(phy, MMD_PCS, 0xC820u, mf, 0x03FFu, &out->tx_good);
    (void)aqr_rd32(phy, MMD_PCS, 0xC822u, mf, 0x03FFu, &out->tx_err);
    (void)aqr_rd32(phy, MMD_PCS, 0xE812u, mf, 0x03FFu, &out->rx_good);
    (void)aqr_rd32(phy, MMD_PCS, 0xE814u, mf, 0x03FFu, &out->rx_err);
    aqr_ldpc_finalize(out);
    return true;
}

bool aqr_ldpc_sample(NutsPhy* phy, uint16_t secs, AqrLdpcStats* out) {
    if(!phy || phy->kind != NutsPhyAqr || !out) return false;
    AqrLdpcStats flush;
    if(!aqr_ldpc_read(phy, &flush)) return false;
    if(secs == 0) secs = 1;
    uint32_t t0 = hal_ms();
    hal_delay_ms((uint32_t)secs * 1000u);
    if(!aqr_ldpc_read(phy, out)) return false;
    uint32_t dt = hal_ms() - t0;
    out->window_ms = dt > 65535u ? 65535u : (uint16_t)dt;
    return true;
}

/* ---- Mode-2 (200 MSPS) Extended Raw-Waveform TDR ------------------------ */

static bool aqr_wait_c470_ready(const NutsPhy* phy, uint16_t* c470_out) {
    for(int i = 0; i < 60; i++) {
        if(!inst_yield()) return false;
        hal_delay_ms(80);
        uint16_t v = 0;
        if(!rd(phy, MMD_VEND1, AQR_DIAG_CTRL, &v)) return false;
        if(!(v & 0x8000u)) {
            if(c470_out) *c470_out = v;
            return true;
        }
    }
    return false;
}

static void aqr_soft_reset_if_busy(const NutsPhy* phy) {
    uint16_t v831 = 0;
    if(!rd(phy, MMD_VEND1, AQR_DIAG_BUSY, &v831) || !(v831 & 0x8000u)) return;
    /* AQR113C FW v5.5.6 locks 1E.C831 bit 15 if Extended TDR / PSD is aborted mid-sequence.
     * Global Soft Reset (1E.0000 bit 15) cleanly resets the uP diagnostic state machine in ~1 s.
     * Until its firmware runs again (0.97 s measured) all of these read 0, 1E.C470 0x0E04 from
     * then on. A cable test started sooner finds nothing, which reads as four good pairs. */
    (void)wr(phy, MMD_VEND1, 0x0000u, 0x8000u);
    for(int i = 0; i < 60; i++) {
        (void)inst_yield();
        hal_delay_ms(50);
        uint16_t b = 0, c = 0;
        if(rd(phy, MMD_VEND1, AQR_DIAG_CTRL, &c) && c && rd(phy, MMD_VEND1, AQR_DIAG_BUSY, &b) && !(b & 0x8000u)) break;
    }
}

static void aqr_tdr_exit(const NutsPhy* phy, uint16_t orig, bool aborted) {
    uint16_t c470 = 0;
    if(!aborted && rd(phy, MMD_VEND1, AQR_DIAG_CTRL, &c470) && (c470 & 0x0010u)) {
        (void)wr(phy, MMD_VEND1, AQR_DIAG_CTRL, (uint16_t)(c470 | 0x8000u));
        for(int i = 0; i < 60; i++) {
            (void)inst_yield();
            hal_delay_ms(50);
            uint16_t v470 = 0, v831 = 0;
            if(!rd(phy, MMD_VEND1, AQR_DIAG_CTRL, &v470) || !rd(phy, MMD_VEND1, AQR_DIAG_BUSY, &v831)) break;
            if(!(v470 & 0x0010u) && !(v831 & 0x8000u)) break;
        }
    }
    /* Never leave bit 15 (trigger) or bit 4 (extended diag run) latched in 1E.C470. */
    (void)wr(phy, MMD_VEND1, AQR_DIAG_CTRL, (uint16_t)(orig & ~0x8010u));
    hal_delay_ms(80);
    aqr_soft_reset_if_busy(phy);
}

static int64_t i64_abs(int64_t x) {
    return x < 0 ? -x : x;
}

static uint16_t seg_rms_u16(const int32_t* vals, uint32_t lo, uint32_t hi) {
    if(hi <= lo) return 0;
    uint64_t sq = 0;
    for(uint32_t i = lo; i < hi; i++) {
        int64_t v = vals[i];
        sq += (uint64_t)(v * v);
    }
    uint32_t r = isqrt64(sq / (hi - lo));
    return r > 65535u ? 65535u : (uint16_t)r;
}

/* Where the echoes seem to start is some way inside: the modules' magnetics and filters at
 * both ends, 0.01 samples. A 10 ft patch cable's end reads 8.0 samples after the launch. */
#define AQR_TDR_ZERO_X100 190
/* An open end's echo can overflow in the module: two samples in a row, its peak, come this
 * much too high (measured at 50 ft on three pairs, in every other capture or so). */
#define AQR_TDR_WRAP 32768
/* An end nearer than this many samples after the launch runs into it. What comes from there swings
 * back for two samples, by up to a half (measured on a 3 ft cable), and rings on for some more, by
 * up to a seventh. An end that near (7 m) comes back at least as strong as all before it. */
#define AQR_TDR_NEAR 5u
#define AQR_TDR_BACK 7u
#define AQR_TDR_RING 16u

/* the peak at k, to a fraction of a sample (parabola through it and its neighbours), x100 */
static int32_t peak_x100(const int32_t* v, uint32_t k, int32_t dc) {
    int64_t y0 = v[k - 1u] - dc, y1 = v[k] - dc, y2 = v[k + 1u] - dc, d = y0 - 2 * y1 + y2;
    int64_t f = d ? 50 * (y0 - y2) / d : 0;
    return (int32_t)(k * 100u) + (int32_t)(f < -50 ? -50 : f > 50 ? 50 : f);
}

/* The module sends a negative pulse. An open end returns it as it is, fewer ohms (a short, the
 * far port) return it turned over: measured on all four pairs. Not judged against the launch
 * as read: the hybrid leaves little of that, and its ringing can be larger. */
static bool more_ohms(int32_t v, int32_t dc) {
    return v < dc;
}

/* the largest of v[lo..hi), hi at most n - 1; 0: none */
static uint32_t peak_in(const int32_t* v, uint32_t lo, uint32_t hi, int32_t dc, int64_t* size) {
    uint32_t at = 0;
    *size = 0;
    for(uint32_t i = lo; i < hi; i++) {
        int64_t a = i64_abs((int64_t)v[i] - dc);
        if(a > *size) {
            *size = a;
            at = i;
        }
    }
    return at;
}

bool aqr_tdr_analyze(const int32_t* v, uint32_t n, uint8_t nvp_pct, uint32_t spb, uint32_t bins, NpTdrPair* pair,
                     int8_t* trace, uint32_t* t0_out) {
    memset(pair, 0, sizeof(*pair));
    memset(trace, 0, bins);
    if(n < 32u) return false;
    /* the zero line, from the quiet tail */
    int64_t sum = 0, max = 0, sq = 0;
    for(uint32_t i = n - 12u; i < n; i++) sum += v[i];
    int32_t dc = (int32_t)(sum / 12);
    (void)peak_in(v, 0, n, dc, &max);
    if(max == 0) return false;
    int32_t lead = 0; /* before the launch: its zero line (the tail may not be back there yet) and ripple */
    for(uint32_t i = 0; i < 5u; i++) lead += v[i] / 5;
    for(uint32_t i = 0; i < 5u; i++) sq += ((int64_t)v[i] - lead) * ((int64_t)v[i] - lead);
    int64_t noise = (int64_t)isqrt64((uint64_t)sq / 5u) * 5;

    /* The launch is the first edge, seldom the largest: the hybrid cancels most of it (pair A
     * keeps a tenth of what others do), while an open end sends back all it gets: 35 times the
     * launch was measured. Ringing comes before it, but the launch is at least 2.5 times all
     * that. Ringing which grows by more than 1.3 leads up to the launch: climb from there. */
    int64_t edge = max / 64 > noise ? max / 64 : noise;
    int64_t before = 0;
    uint32_t t0 = 0;
    for(; t0 < n; t0++) {
        int64_t d = (int64_t)lead - v[t0];
        if(d >= edge && d * 5 >= before * 9) break;
        if(i64_abs(d) > before) before = i64_abs(d);
    }
    if(t0 + 12u >= n) return false;
    for(uint32_t i = t0 + 1u; i <= t0 + 4u && i < n; i++) /* or past two dips as deep: the launch stands out from both */
        if(v[i] < v[t0] && (i <= t0 + 3u || ((int64_t)lead - v[i]) * 5 >= ((int64_t)lead - v[t0]) * 9)) t0 = i;
    if(t0 + 12u >= n) return false;
    int64_t launch = dc - (int64_t)v[t0];
    *t0_out = t0;
    int64_t w = 0, iw = 0; /* its centre of gravity: it can lie between two samples */
    for(uint32_t i = t0 ? t0 - 1u : 0; i <= t0 + 1u; i++) {
        int64_t a = v[i] - dc;
        if(a >= 0 || -a * 4 < launch) continue;
        w += i64_abs(a);
        iw += i64_abs(a) * i * 100;
    }
    int32_t zero = (int32_t)(iw / w) + AQR_TDR_ZERO_X100;

    /* The end: the largest echo, or a farther one a third as large (what comes from farther
     * is weaker). Smaller ones on the way are for the eye, in the picture. */
    int64_t end_size, far_size, near_size;
    (void)peak_in(v, t0 + 1u, t0 + AQR_TDR_NEAR, dc, &near_size);
    uint32_t end = peak_in(v, t0 + AQR_TDR_NEAR, n - 1u, dc, &end_size);
    if(end < t0 + AQR_TDR_RING && end_size * 6 < near_size * (end < t0 + AQR_TDR_BACK ? 4 : 1))
        /* of what came before: only a farther one counts */
        end = peak_in(v, t0 + AQR_TDR_RING, n - 1u, dc, &end_size);
    if(end) {
        uint32_t far = peak_in(v, end + 5u, n - 1u, dc, &far_size);
        if(far && far_size * 3 >= end_size) {
            end = far;
            end_size = far_size;
        }
    }
    int64_t ref = launch > end_size ? launch : end_size;
    if(end && end_size > noise && end_size * 25 >= ref) {
        /* 200 MSPS: one sample is 0.7495 m there and back at the speed of light */
        int32_t d = peak_x100(v, end, dc) - zero;
        pair->distance_dm = d <= 0 ? 1u : (uint16_t)(((uint64_t)d * 7495u * nvp_pct + 5000000u) / 10000000u);
        if(!pair->distance_dm) pair->distance_dm = 1;
        bool open = more_ohms(v[end], dc);
        pair->status = open ? NpTdrOpen : NpTdrShort;
        pair->amplitude = (int8_t)(end_size * (open ? 100 : -100) / ref);
    }

    /* the picture, from the corrected zero on; up: more ohms. The launch's own ringing is left out. */
    for(uint32_t k = 0; k < bins; k++) {
        int64_t pick = 0;
        for(uint32_t j = 0; j < spb; j++) {
            uint32_t i = t0 + 2u + k * spb + j;
            if(i < t0 + 4u || i >= n) continue;
            if(i64_abs((int64_t)v[i] - dc) > i64_abs(pick)) pick = (int64_t)v[i] - dc;
        }
        trace[k] = (int8_t)(-pick * 127 / (ref > i64_abs(pick) ? ref : i64_abs(pick) ? i64_abs(pick) : 1));
    }
    return true;
}

bool aqr_tdr_unwrap(int32_t* v, uint32_t n, uint32_t t0) {
    int64_t size;
    uint32_t end = peak_in(v, t0 + 5u, n - 1u, 0, &size);
    if(end < t0 + 7u || v[end] <= 0 || v[end] >= AQR_TDR_WRAP) return false;
    for(uint32_t a = end - 1u; a >= end - 2u; a--) {
        if(v[a] >= AQR_TDR_WRAP || v[a + 1u] >= AQR_TDR_WRAP || v[a + 2u] <= 0) continue;
        v[a] -= AQR_TDR_WRAP;
        v[a + 1u] -= AQR_TDR_WRAP;
        return true;
    }
    return false;
}

bool aqr_tdr_wave_ex(NutsPhy* phy, uint8_t nvp_pct, uint16_t hint_dm, const NpTdr* basic, NpTdr* out, AqrTdrXtalk* xtalk,
                     void (*step_cb)(const NpTdr*)) {
    if(!phy || phy->kind != NutsPhyAqr || !out) return false;
    memset(out, 0, sizeof(*out));
    if(xtalk) memset(xtalk, 0, sizeof(*xtalk));
    if(nvp_pct < 40u || nvp_pct > 95u) nvp_pct = 66u;

    /* Choose adaptive samples-per-bin so short cables get 0.5 m/bin + 3x faster capture,
     * medium cables get 1.0 m/bin (64 m), and long building runs get 2.0 m/bin (125 m). */
    uint32_t spb = (hint_dm > 600u) ? 4u : (hint_dm == 0u || hint_dm > 280u) ? 2u : 1u;
    uint32_t step_x100 = (7495u * spb * (uint32_t)nvp_pct + 50u) / 100u; /* 0.001 dm a bin */
    out->trace_step_dm = (uint16_t)((step_x100 + 500u) / 1000u);
    if(out->trace_step_dm == 0) out->trace_step_dm = 5u;
    /* Reading takes some 40 ms a sample over RollBall: only half as far again as the cable
     * is long, and 6 m, which leaves a quiet tail to find the zero line on. */
    uint32_t bins = hint_dm ? (hint_dm + hint_dm / 2u + 60u) / out->trace_step_dm + 4u : NP_TDR_TRACE_MAX;
    if(bins < 24u) bins = 24u;
    if(bins > NP_TDR_TRACE_MAX) bins = NP_TDR_TRACE_MAX;
    out->trace_len = (uint8_t)bins;
    uint32_t diag_want = 36u + bins * spb; /* the launch is within the first 32 */
    if(diag_want > AQR_TDR_MAX_SAMPLES) diag_want = AQR_TDR_MAX_SAMPLES;

    aqr_soft_reset_if_busy(phy);

    uint16_t orig = 0;
    if(!rd(phy, MMD_VEND1, AQR_DIAG_CTRL, &orig)) return false;

    /* Mode 2 (200 MSPS), ext_sel = 0 (Extended 4x4 TDR), bit 15 = trigger, bit 4 = run */
    uint16_t cmd = (uint16_t)((orig & ~0xE013u) | 0x8012u);
    if(!wr(phy, MMD_VEND1, AQR_DIAG_CTRL, cmd)) return false;

    int32_t vals[AQR_TDR_MAX_SAMPLES]; /* 1168 B on stack */
    uint32_t t0_by_tx[4] = {63u, 63u, 63u, 63u};
    bool ok = true;

    for(unsigned step = 0; step < 16u; step++) {
        if(!inst_yield()) {
            ok = false;
            break;
        }
        unsigned tx_i = step / 4u;
        unsigned rx_i = step % 4u;
        if(step > 0) {
            uint16_t c470 = 0;
            if(!rd(phy, MMD_VEND1, AQR_DIAG_CTRL, &c470) ||
               !wr(phy, MMD_VEND1, AQR_DIAG_CTRL, (uint16_t)(c470 | 0x8000u))) {
                ok = false;
                break;
            }
        }
        if(!aqr_wait_c470_ready(phy, NULL)) {
            ok = false;
            break;
        }
        /* Pair-agnostic 4x4 TD-NEXT: sample ALL 6 unique pair combos (tx < rx:
         * A->B, A->C, A->D, B->C, B->D, C->D) so split pairs, miswires, and cross-shorts on
         * ANY pair combination are caught identically. Not C->B as well: its scale jumps
         * tenfold from one capture to the next, on the same cable. */
        bool want_xtalk = xtalk != NULL && tx_i < rx_i;
        if(tx_i != rx_i && !want_xtalk) continue;

        uint16_t hi = 0, lo = 0;
        if(!rd(phy, MMD_VEND1, AQR_DIAG_PTR_HI, &hi) || !rd(phy, MMD_VEND1, AQR_DIAG_PTR_LO, &lo)) {
            ok = false;
            break;
        }
        uint32_t dram_addr = ((uint32_t)hi << 16) | lo;
        uint32_t hdr = 0;
        if(!aqr_mb_read_words(phy, dram_addr, &hdr, 1)) {
            ok = false;
            break;
        }
        uint32_t num_samples = (hdr >> 16) & 0xFFFFu;
        /* Skip dead samples before the launch to save RollBall read time. It came at 48 to 62: an
         * echo's capture needs some quiet before it, to tell the ripple from a small launch. */
        uint32_t pre_skip = num_samples < 120u ? 0u : tx_i == rx_i ? 32u : 44u;
        uint32_t avail = num_samples > pre_skip ? num_samples - pre_skip : 0u;
        uint32_t max_n = (tx_i == rx_i) ? diag_want : 84u;
        uint32_t n = avail < max_n ? avail : max_n;
        if(n < 16u) {
            if(tx_i == rx_i) out->pair[tx_i].status = NpTdrFail;
            continue;
        }
        if(!mb_read(phy, dram_addr + 4u + pre_skip * 4u, (uint32_t*)vals, n, 48u)) {
            ok = false;
            break;
        }

        if(tx_i != rx_i) {
            /* Off-diagonal TD-NEXT impulse response (matches sfplab cable_fingerprint.py):
             * near_seg = [t0 - 16 .. t0 + 6), body_seg = [t0 + 6 .. n) */
            uint32_t t0_abs_idx = t0_by_tx[tx_i];
            uint32_t t0 = t0_abs_idx > pre_skip ? (t0_abs_idx - pre_skip) : (n / 2u);
            if(t0 >= n) t0 = n / 2u;
            uint32_t near_lo = t0 > 16u ? t0 - 16u : 0u;
            uint32_t near_hi = (t0 + 6u < n) ? t0 + 6u : n;
            uint16_t n_rms = seg_rms_u16(vals, near_lo, near_hi);
            uint16_t b_rms = seg_rms_u16(vals, near_hi, n);
            uint32_t pk = 0;
            for(uint32_t i = 0; i < n; i++) {
                uint32_t a = (uint32_t)i64_abs(vals[i]);
                if(a > pk) pk = a;
            }
            if(pk > xtalk->worst_peak) {
                xtalk->worst_peak = pk;
                xtalk->worst_tx = (uint8_t)tx_i;
                xtalk->worst_rx = (uint8_t)rx_i;
            }
            if(n_rms > xtalk->worst_near_rms) xtalk->worst_near_rms = n_rms;
            if(b_rms > xtalk->worst_body_rms) xtalk->worst_body_rms = b_rms;
            if(tx_i == 1u && rx_i == 2u) {
                if(pk > xtalk->bc_peak) xtalk->bc_peak = pk;
                if(n_rms > xtalk->bc_near_rms) xtalk->bc_near_rms = n_rms;
                if(b_rms > xtalk->bc_body_rms) xtalk->bc_body_rms = b_rms;
            }
            continue;
        }

        uint32_t t0 = 0;
        if(!aqr_tdr_analyze(vals, n, nvp_pct, spb, bins, &out->pair[tx_i], out->trace[tx_i], &t0))
            out->pair[tx_i].status = NpTdrFail;
        else
            t0_by_tx[tx_i] = pre_skip + t0;
        /* open by the built-in test, but the echo says the opposite */
        if(basic && basic->pair[tx_i].status == NpTdrOpen && out->pair[tx_i].status == NpTdrShort &&
           aqr_tdr_unwrap(vals, n, t0))
            (void)aqr_tdr_analyze(vals, n, nvp_pct, spb, bins, &out->pair[tx_i], out->trace[tx_i], &t0);
        if(step_cb) step_cb(out);
    }

    aqr_tdr_exit(phy, orig, !ok);

    if(!ok) {
        snprintf(out->msg, sizeof(out->msg), "Ext TDR timed out");
        return false;
    }

    out->valid = 1;
    snprintf(out->msg, sizeof(out->msg), "200MSPS NVP %u%%", nvp_pct);
    return true;
}

void aqr_tdr_merge(NpTdr* basic, const NpTdr* wave) {
    memcpy(basic->trace, wave->trace, sizeof(basic->trace));
    basic->trace_len = wave->trace_len;
    basic->trace_step_dm = wave->trace_step_dm;
    for(int i = 0; i < 4; i++) {
        NpTdrPair* p = &basic->pair[i];
        const NpTdrPair* w = &wave->pair[i];
        /* the built-in test tells whole metres: the waveform's figure, if it is the same echo.
         * It sees nothing before 2.4 m, so a fault at 1 m must not take its first echo there. */
        int32_t off = (int32_t)w->distance_dm - p->distance_dm;
        if(off < 0) off = -off;
        /* an open end that both see: the built-in test's metres vary more (3 and 5 for 2.9) */
        bool open = p->status == NpTdrOpen && w->status == NpTdrOpen && p->distance_dm >= 24u;
        if(!p->distance_dm || (w->distance_dm && off <= (open ? 25 : 10) + p->distance_dm / 10)) p->distance_dm = w->distance_dm;
    }
    /* The pairs of a cable are about equally long. A good one much shorter than two that agree
     * shows a coupler, stronger there than its end: no length, not a wrong one. */
    uint16_t most = 0;
    for(int i = 0; i < 4; i++)
        if(basic->pair[i].status == NpTdrOk && basic->pair[i].distance_dm > most) most = basic->pair[i].distance_dm;
    int agree = 0;
    for(int i = 0; i < 4; i++)
        if(basic->pair[i].status == NpTdrOk && basic->pair[i].distance_dm * 10u >= most * 9u) agree++;
    for(int i = 0; i < 4 && agree >= 2; i++)
        if(basic->pair[i].status == NpTdrOk && basic->pair[i].distance_dm * 4u < most * 3u) basic->pair[i].distance_dm = 0;
}

uint16_t aqr_tdr_hint(const NpTdr* basic, uint16_t len_dm) {
    uint16_t far = 0;
    bool unknown = false; /* a pair whose length the cable test does not tell */
    for(int i = 0; i < 4; i++) {
        if(basic->pair[i].distance_dm > far) far = basic->pair[i].distance_dm;
        if(!basic->pair[i].distance_dm) unknown = true;
    }
    if(!unknown) return far;
    return !len_dm ? 0 : len_dm > far ? len_dm : far;
}

bool aqr_tdr_wave_xtalk(NutsPhy* phy, uint8_t nvp_pct, NpTdr* out, AqrTdrXtalk* xtalk) {
    return aqr_tdr_wave_ex(phy, nvp_pct, 0u, NULL, out, xtalk, NULL);
}

bool aqr_tdr_wave(NutsPhy* phy, uint8_t nvp_pct, NpTdr* out) {
    return aqr_tdr_wave_ex(phy, nvp_pct, 0u, NULL, out, NULL, NULL);
}

static bool aqr_wait_up(const NutsPhy* phy);

/* ---- RF Tone Generator & Power Detector --------------------------------- */

static bool aqr_wait_up(const NutsPhy* phy) {
    for(int i = 0; i < 80; i++) {
        if(!inst_yield()) return false;
        hal_delay_ms(25);
        uint16_t v = 0;
        if(!rd(phy, MMD_VEND1, AQR_DIAG_BUSY, &v)) return false;
        if(!(v & 0x8000u)) return true;
    }
    return false;
}

uint16_t aqr_mhz_to_fbin(uint16_t mhz) {
    /* fbin = round(mhz * 1024 / 800) = round(mhz * 32 / 25) */
    uint32_t b = ((uint32_t)mhz * 32u + 12u) / 25u;
    if(b < 1u) b = 1u;
    if(b > 511u) b = 511u;
    return (uint16_t)b;
}

bool aqr_tone_off(NutsPhy* phy) {
    if(!wr(phy, MMD_VEND1, AQR_TONE_GEN, 0x0000u)) return false;
    return aqr_wait_up(phy);
}

bool aqr_tone_gen(NutsPhy* phy, uint8_t pair, uint16_t fbin) {
    if(pair > 3u || fbin < 1u || fbin > 511u) return false;
    /* Must toggle 1E.0311 off then on so AQR uP latches new channel/frequency */
    if(!aqr_tone_off(phy)) return false;
    uint16_t val = (uint16_t)(((fbin & 0x1FFu) << 4) | ((pair & 3u) << 1) | 1u);
    if(!wr(phy, MMD_VEND1, AQR_TONE_GEN, val)) return false;
    return aqr_wait_up(phy);
}

bool aqr_tone_detect(NutsPhy* phy, uint8_t pair, uint16_t fbin, int16_t* dbm_x2) {
    if(!dbm_x2 || pair > 3u || fbin < 1u || fbin > 511u) return false;
    uint16_t val = (uint16_t)(((fbin & 0x1FFu) << 4) | ((pair & 3u) << 1) | 1u);
    if(!wr(phy, MMD_VEND1, AQR_TONE_DET, val)) return false;
    for(int i = 0; i < 60; i++) {
        if(!inst_yield()) return false;
        hal_delay_ms(25);
        uint16_t r12 = 0, c831 = 0;
        if(!rd(phy, MMD_VEND1, AQR_TONE_DET, &r12) || !rd(phy, MMD_VEND1, AQR_DIAG_BUSY, &c831))
            return false;
        if(!(r12 & 1u) && !(c831 & 0x8000u)) {
            uint16_t raw = 0;
            if(!rd(phy, MMD_VEND1, AQR_TONE_PWR, &raw)) return false;
            *dbm_x2 = (int8_t)(raw & 0xFFu); /* 0.5 dBm/LSB directly */
            return true;
        }
    }
    return false;
}

bool aqr_tone_next_sweep(
    NutsPhy* phy,
    uint8_t tx_pair,
    uint8_t rx_pair,
    uint16_t start_mhz,
    uint16_t stop_mhz,
    uint16_t step_mhz,
    AqrToneSweep* out) {
    if(!phy || phy->kind != NutsPhyAqr || !out || rx_pair > 3u) return false;
    if(tx_pair != 0xFFu && tx_pair > 3u) return false;
    if(step_mhz == 0) step_mhz = 25u;
    if(start_mhz == 0) start_mhz = 10u;
    if(stop_mhz < start_mhz) stop_mhz = start_mhz;

    memset(out, 0, sizeof(*out));
    out->tx_pair = tx_pair;
    out->rx_pair = rx_pair;

    bool ok = true;
    for(uint32_t f = start_mhz; f <= stop_mhz && out->count < AQR_TONE_SWEEP_MAX; f += step_mhz) {
        uint16_t fbin = aqr_mhz_to_fbin((uint16_t)f);
        if(tx_pair != 0xFFu && !aqr_tone_gen(phy, tx_pair, fbin)) {
            ok = false;
            break;
        }
        int16_t pwr = 0;
        if(!aqr_tone_detect(phy, rx_pair, fbin, &pwr)) {
            ok = false;
            break;
        }
        AqrTonePoint* pt = &out->pts[out->count++];
        pt->fbin = fbin;
        pt->mhz = (uint16_t)(((uint32_t)fbin * 25u + 16u) / 32u);
        pt->dbm_x2 = pwr;
    }

    if(tx_pair != 0xFFu) (void)aqr_tone_off(phy);
    return ok && out->count > 0;
}

/* generator on, and one more try after a pause: right after an extended TDR the PHY's
 * controller can need a longer settling time */
static bool tone_on(NutsPhy* phy, uint8_t pair, uint16_t fbin, bool first) {
    if(aqr_tone_gen(phy, pair, fbin)) return true;
    if(!first || !inst_yield()) return false;
    hal_delay_ms(400);
    (void)aqr_wait_up(phy);
    return aqr_tone_gen(phy, pair, fbin);
}

bool aqr_next_scan(NutsPhy* phy, const uint16_t* mhz, uint8_t n, NpXtalk* out,
                   void (*step)(const NpXtalk*)) {
    if(!phy || phy->kind != NutsPhyAqr || !out || n > NP_XTALK_FREQS) return false;
    memset(out, 0, sizeof(*out));
    memset(out->dbm, NP_XTALK_NONE, sizeof(out->dbm));
    (void)aqr_wait_up(phy);
    aqr_soft_reset_if_busy(phy);
    bool ok = true;
    /* The first row now and then reads far too high (-17 dBm where it is -60), so it is taken
     * again at the end and the lower reading kept: real crosstalk does not come and go. */
    uint8_t rows = n > 1u ? (uint8_t)(n + 1u) : n;
    for(uint8_t i = 0; i < rows && ok; i++) {
        uint8_t f = i < n ? i : 0;
        uint16_t fbin = aqr_mhz_to_fbin(mhz[f]);
        out->mhz[f] = mhz[f];
        uint8_t k = 0;
        for(uint8_t tx = 0; tx < 3u && ok; tx++) {
            ok = inst_yield() && tone_on(phy, tx, fbin, i == 0 && tx == 0);
            for(uint8_t rx = (uint8_t)(tx + 1u); rx < 4u && ok; rx++, k++) {
                int16_t v = 0;
                ok = aqr_tone_detect(phy, rx, fbin, &v);
                if(!ok && k == 0 && i == 0 && inst_yield()) {
                    hal_delay_ms(300);
                    (void)aqr_wait_up(phy);
                    ok = aqr_tone_gen(phy, tx, fbin) && aqr_tone_detect(phy, rx, fbin, &v);
                }
                int8_t d = (int8_t)(v < 0 ? -((1 - v) / 2) : v / 2);
                if(ok && (i < n || d < out->dbm[k][f])) out->dbm[k][f] = d;
            }
        }
        if(!ok) break;
        if(i < n) out->freqs = (uint8_t)(i + 1u);
        out->done = i + 1u == rows;
        if(step) step(out);
    }
    (void)aqr_tone_off(phy);
    return ok;
}

/* ---- 4-Pair Extended Noise PSD ------------------------------------------ */

/* the samples in 8 bits, all four pairs on one scale */
static void noise_view(NpNoise* view, const AqrNoisePsd* n, int16_t wave[4][NP_NOISE_POINTS], uint8_t done) {
    memset(view, 0, sizeof(*view));
    view->done = done;
    int32_t peak = 1;
    for(int p = 0; p < 4; p++) {
        view->rms_x10[p] = n->rms_x10[p];
        view->min[p] = n->min_val[p];
        view->max[p] = n->max_val[p];
        for(int i = 0; i < NP_NOISE_POINTS; i++) {
            int32_t a = wave[p][i] < 0 ? -(int32_t)wave[p][i] : wave[p][i];
            if(a > peak) peak = a;
        }
    }
    view->wave_div = (uint16_t)((peak + 126) / 127);
    for(int p = 0; p < 4; p++)
        for(int i = 0; i < NP_NOISE_POINTS; i++) view->wave[p][i] = (int8_t)(wave[p][i] / (int32_t)view->wave_div);
}

bool aqr_noise_psd(NutsPhy* phy, bool tx_on, AqrNoisePsd* out, NpNoise* view, void (*step_cb)(const NpNoise*)) {
    if(!phy || phy->kind != NutsPhyAqr || !out) return false;
    memset(out, 0, sizeof(*out));
    out->tx_on = tx_on;

    aqr_soft_reset_if_busy(phy);

    uint16_t orig = 0;
    if(!rd(phy, MMD_VEND1, AQR_DIAG_CTRL, &orig)) return false;

    uint16_t ext_sel = tx_on ? 3u : 2u;
    uint16_t cmd = (uint16_t)((orig & ~0xE013u) | 0x8012u | (ext_sel << 13));
    if(!wr(phy, MMD_VEND1, AQR_DIAG_CTRL, cmd)) return false;

    uint32_t words[AQR_PSD_SAMPLES / 2u]; /* 256 B on stack */
    int16_t wave[4][NP_NOISE_POINTS];
    memset(wave, 0, sizeof(wave));
    bool ok = true;

    for(unsigned step = 0; step < 4u; step++) {
        if(!inst_yield()) {
            ok = false;
            break;
        }
        if(step > 0) {
            uint16_t c470 = 0;
            if(!rd(phy, MMD_VEND1, AQR_DIAG_CTRL, &c470) ||
               !wr(phy, MMD_VEND1, AQR_DIAG_CTRL, (uint16_t)(c470 | 0x8000u | (ext_sel << 13)))) {
                ok = false;
                break;
            }
        }
        if(!aqr_wait_c470_ready(phy, NULL)) {
            ok = false;
            break;
        }
        uint16_t hi = 0, lo = 0;
        if(!rd(phy, MMD_VEND1, AQR_DIAG_PTR_HI, &hi) || !rd(phy, MMD_VEND1, AQR_DIAG_PTR_LO, &lo)) {
            ok = false;
            break;
        }
        uint32_t dram_addr = ((uint32_t)hi << 16) | lo;
        uint32_t hdr = 0;
        if(!aqr_mb_read_words(phy, dram_addr, &hdr, 1)) {
            ok = false;
            break;
        }
        unsigned pair = hdr & 0xFu;
        if(pair >= 4u) pair = step;
        uint32_t total = (hdr >> 16) & 0xFFFFu;
        uint32_t n = total < AQR_PSD_SAMPLES ? total : AQR_PSD_SAMPLES;
        uint32_t nw = (n + 1u) / 2u;
        if(n == 0 || !aqr_mb_read_words(phy, dram_addr + 4u, words, nw)) {
            ok = false;
            break;
        }

        int16_t mn = 32767, mx = -32768;
        int64_t sum = 0;
        for(uint32_t i = 0; i < n; i++) {
            uint32_t w = words[i / 2u];
            int16_t s = (int16_t)((i & 1u) ? (w >> 16) : (w & 0xFFFFu));
            if(s < mn) mn = s;
            if(s > mx) mx = s;
            sum += s;
            if(i < NP_NOISE_POINTS) wave[pair][i] = s;
        }
        /* mean_x10 = round(sum * 10 / n) */
        int64_t mean_x10 = (sum >= 0) ? (sum * 10 + (int64_t)(n / 2u)) / (int64_t)n
                                      : (sum * 10 - (int64_t)(n / 2u)) / (int64_t)n;
        /* rms_x10 = sqrt(sum((s*10 - mean_x10)^2) / n) */
        uint64_t sq_sum = 0;
        for(uint32_t i = 0; i < n; i++) {
            uint32_t w = words[i / 2u];
            int16_t s = (int16_t)((i & 1u) ? (w >> 16) : (w & 0xFFFFu));
            int64_t d = (int64_t)s * 10 - mean_x10;
            sq_sum += (uint64_t)(d * d);
        }
        uint32_t rms = isqrt64(sq_sum / n);

        out->min_val[pair] = mn;
        out->max_val[pair] = mx;
        out->mean_x10[pair] = (int16_t)mean_x10;
        out->rms_x10[pair] = rms > 65535u ? 65535u : (uint16_t)rms;
        out->samples[pair] = (uint16_t)n;
        if(view) noise_view(view, out, wave, step == 3u);
        if(view && step_cb) step_cb(view);
    }

    /* Cleanly exit extended PSD state machine */
    if(ok) {
        for(int tries = 0; tries < 5; tries++) {
            uint16_t c = 0;
            if(!rd(phy, MMD_VEND1, AQR_DIAG_CTRL, &c) || !(c & 0x0010u)) break;
            (void)wr(phy, MMD_VEND1, AQR_DIAG_CTRL, (uint16_t)(c | 0x8000u | (ext_sel << 13)));
            (void)aqr_wait_c470_ready(phy, NULL);
        }
    }
    (void)wr(phy, MMD_VEND1, AQR_DIAG_CTRL, (uint16_t)(orig & ~0x8010u));
    hal_delay_ms(50);
    aqr_soft_reset_if_busy(phy);
    return ok;
}

/* ---- FW-Managed Loopback & Wire-Speed CRPAT Packet Generator ------------ */

bool aqr_loopback_set(NutsPhy* phy, AqrLoopback mode, AqrDiagRate rate, uint16_t* active_echo) {
    if(!phy || phy->kind != NutsPhyAqr) return false;
    uint16_t cur = 0;
    if(!rd(phy, MMD_PHYXS, AQR_LB_CTRL, &cur)) return false;

    uint16_t val;
    if(mode == AqrLbOff) {
        val = (uint16_t)(cur & ~0xF807u);
    } else {
        val = (uint16_t)((cur & ~0xF807u) | (((uint16_t)mode & 0x1Fu) << 11) | ((uint16_t)rate & 7u));
    }
    if(!wr(phy, MMD_PHYXS, AQR_LB_CTRL, val)) return false;
    hal_delay_ms(200);
    uint16_t echo = 0;
    if(!rd(phy, MMD_VEND1, AQR_LB_ECHO, &echo)) return false;
    if(active_echo) *active_echo = echo;
    return true;
}

static void aqr_pktgen_read_counters(const NutsPhy* phy, bool mf, AqrBertStats* out) {
    (void)aqr_rd32(phy, MMD_PCS, 0xC820u, mf, 0x03FFu, &out->tx_good);
    (void)aqr_rd32(phy, MMD_PCS, 0xC822u, mf, 0x03FFu, &out->tx_err);
    (void)aqr_rd32(phy, MMD_PCS, 0xE812u, mf, 0x03FFu, &out->rx_good);
    (void)aqr_rd32(phy, MMD_PCS, 0xE814u, mf, 0x03FFu, &out->rx_err);
    (void)aqr_rd32(phy, MMD_GBE, 0xD292u, mf, 0x03FFu, &out->gbe_good);
    (void)aqr_rd32(phy, MMD_GBE, 0xD294u, mf, 0x03FFu, &out->gbe_err);
    (void)aqr_rd32(phy, MMD_PHYXS, 0xD815u, mf, 0xFFFFu, &out->fcs_err);
    (void)aqr_rd32(phy, MMD_PHYXS, 0xD817u, mf, 0xFFFFu, &out->fcs_good);
}

static void bert_add(AqrBertStats* sum, const AqrBertStats* v) {
    sum->tx_good += v->tx_good;
    sum->tx_err += v->tx_err;
    sum->rx_good += v->rx_good;
    sum->rx_err += v->rx_err;
    sum->gbe_good += v->gbe_good;
    sum->gbe_err += v->gbe_err;
    sum->fcs_err += v->fcs_err;
    sum->fcs_good += v->fcs_good;
}

bool aqr_pktgen_burst(NutsPhy* phy, AqrDiagRate rate, uint32_t quiet_ms, uint32_t duration_ms,
                      AqrBertStats* out, bool (*step)(const AqrBertStats*)) {
    if(!phy || phy->kind != NutsPhyAqr || !out) return false;
    memset(out, 0, sizeof(*out));
    if(duration_ms == 0) duration_ms = 1000u;

    bool mf = aqr_msw_first(phy);
    uint16_t cur = 0;
    if(!rd(phy, MMD_PHYXS, AQR_LB_CTRL, &cur)) return false;

    /* The counters clear when read. Reading them all takes some 0.2 s, thousands of frames,
     * so the first and the last reading are made with the generator off: only then does
     * "received" compare with "sent". */
    AqrBertStats part;
    memset(&part, 0, sizeof(part));
    aqr_pktgen_read_counters(phy, mf, &part);
    if(!inst_sleep(quiet_ms)) return false;

    /* Start MDI CRPAT packet generator (bit 5 = 0x0020) at `rate` */
    uint16_t start_val = (uint16_t)((cur & ~0x003Fu) | 0x0020u | ((uint16_t)rate & 7u));
    if(!wr(phy, MMD_PHYXS, AQR_LB_CTRL, start_val)) return false;
    uint32_t t0 = hal_ms(), told = t0;
    bool ok = true, more = true;
    while(ok && more && hal_ms() - t0 < duration_ms) {
        ok = inst_yield();
        hal_delay_ms(10);
        if(!step || hal_ms() - told < 1000u) continue;
        told = hal_ms();
        memset(&part, 0, sizeof(part));
        aqr_pktgen_read_counters(phy, mf, &part);
        bert_add(out, &part);
        out->duration_ms = hal_ms() - t0;
        more = step(out);
    }
    (void)rd(phy, MMD_VEND1, AQR_LB_ECHO, &out->active_echo);

    /* Always stop the packet generator, also when the test is stopped */
    (void)wr(phy, MMD_PHYXS, AQR_LB_CTRL, (uint16_t)(cur & ~0x003Fu));
    out->duration_ms = hal_ms() - t0;
    if(!ok || !inst_sleep(quiet_ms)) return false;
    memset(&part, 0, sizeof(part));
    aqr_pktgen_read_counters(phy, mf, &part);
    bert_add(out, &part);
    return true;
}

const char* aqr_loopback_name(AqrLoopback mode) {
    switch(mode) {
    case AqrLbOff:        return "off";
    case AqrLbSysLocal:   return "sys-local";
    case AqrLbNetDeep:    return "net-deep";
    case AqrLbSysNet:     return "sys-net";
    case AqrLbNetShallow: return "net-shallow";
    default:              return "?";
    }
}

const char* aqr_diag_rate_name(AqrDiagRate rate) {
    switch(rate) {
    case AqrRateAuto: return "auto";
    case AqrRate100M: return "100m";
    case AqrRate1G:   return "1g";
    case AqrRate10G:  return "10g";
    case AqrRate2G5:  return "2.5g";
    case AqrRate5G:   return "5g";
    default:          return "?";
    }
}
