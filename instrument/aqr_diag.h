/**
 * Aquantia / Marvell AQR113C advanced L1 cable-lab diagnostics & control.
 *
 * Implements the bench-verified register & DRAM mailbox procedures from sfplab:
 *  - Global uP DRAM mailbox burst reader (1E.0200..0205) + FW version info
 *  - Clear-on-read LDPC Iteration 1..8 histogram, CRC-8, and PCS frame counters
 *  - Mode-2 200 MSPS Extended Raw-Waveform TDR (4x4 matrix, diagonal A..D,
 *    parabolic sub-sample peak extraction + 64-pt trace for NpTdr)
 *  - 0.78..400 MHz RF Tone Generator (1E.0311) & Power Detector (1E.0312..13)
 *  - 4-pair ADC Noise PSD (TX-off / TX-on, integer min/max/mean/rms)
 *  - FW-managed Loopback control (04.C444 / 1E.C888, zero-drop net-deep)
 *  - Wire-speed Ethernet CRPAT Packet Generator & PHYXS hardware FCS checker
 *
 * Pure integer C11, zero static BSS buffers (all waveform chunks live on stack).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "phy.h"
#include "../nuts/proto/nuts_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t fw_id;      /* 1E.0020 (major = hi byte, minor = lo byte) */
    uint16_t fw_build;   /* 1E.C885 */
    int16_t die_temp_x10;/* 0.1 C from 1E.C820 */
    bool die_temp_valid;
    char ver_str[64];    /* DRAM 0x3FFE0200 ASCII build string (empty if mailbox unavailable) */
} AqrFwInfo;

typedef struct {
    uint32_t iter[8];        /* LDPC decoder iterations 1..8 */
    uint32_t good_frames;    /* sum(iter[0..7]); 1 codeword = 1723 uncoded bits */
    uint32_t uncorr;         /* 3.E820..21 uncorrected LDPC frames */
    uint32_t crc8;           /* 3.E810..11 CRC-8 errors */
    uint32_t tx_good;        /* 3.C820..21 10G MAC TX good frames */
    uint32_t tx_err;         /* 3.C822..23 10G MAC TX error frames */
    uint32_t rx_good;        /* 3.E812..13 10G MAC RX good frames */
    uint32_t rx_err;         /* 3.E814..15 10G MAC RX error frames */
    uint16_t avg_iter_x1000; /* e.g. 1004 = 1.004 average iterations */
    uint16_t iter2_pct_x10;  /* % of codewords needing >=2 iters (0.1% units) */
    uint16_t window_ms;      /* sampling duration in ms (0 for single snapshot) */
} AqrLdpcStats;

#define AQR_TONE_SWEEP_MAX 16

typedef struct {
    uint16_t fbin;  /* 1..511 (800/1024 = 0.78125 MHz per bin) */
    uint16_t mhz;   /* rounded frequency in MHz */
    int16_t dbm_x2; /* power in 0.5 dBm units (e.g. -76 = -38.0 dBm, -120 = -60.0 dBm floor) */
} AqrTonePoint;

typedef struct {
    uint8_t tx_pair; /* 0..3 (A..D), or 0xFF for passive RX sweep */
    uint8_t rx_pair; /* 0..3 (A..D) */
    uint8_t count;
    AqrTonePoint pts[AQR_TONE_SWEEP_MAX];
} AqrToneSweep;

typedef struct {
    bool tx_on;
    int16_t min_val[4];
    int16_t max_val[4];
    int16_t mean_x10[4]; /* mean * 10 */
    uint16_t rms_x10[4]; /* RMS * 10 */
    uint16_t samples[4]; /* samples read per pair */
} AqrNoisePsd;

typedef enum {
    AqrLbOff        = 0x00,
    AqrLbSysLocal   = 0x01, /* host TX -> host RX */
    AqrLbNetDeep    = 0x03, /* copper RX -> through PHY -> copper TX (zero link drop) */
    AqrLbSysNet     = 0x09, /* digital system loopback */
    AqrLbNetShallow = 0x0B, /* shallow copper RX -> copper TX */
} AqrLoopback;

typedef enum {
    AqrRateAuto = 0,
    AqrRate100M = 1,
    AqrRate1G   = 2,
    AqrRate10G  = 3,
    AqrRate2G5  = 4,
    AqrRate5G   = 5,
} AqrDiagRate;

typedef struct {
    uint32_t tx_good;     /* 3.C820 10G PCS TX good */
    uint32_t tx_err;      /* 3.C822 10G PCS TX err */
    uint32_t rx_good;     /* 3.E812 10G PCS RX good */
    uint32_t rx_err;      /* 3.E814 10G PCS RX err */
    uint32_t gbe_good;    /* 1D.D292 1G GbE RX good */
    uint32_t gbe_err;     /* 1D.D294 1G GbE RX err */
    uint32_t fcs_good;    /* 4.D817 PHYXS hardware FCS good */
    uint32_t fcs_err;     /* 4.D815 PHYXS hardware FCS err */
    uint32_t duration_ms;
    uint16_t active_echo; /* 1E.C888 active status echo while running */
} AqrBertStats;

/** Read `count` 32-bit little-endian words from AQR113C uP DRAM via 1E.0200..0205. */
bool aqr_mb_read_words(NutsPhy* phy, uint32_t addr32, uint32_t* words, size_t count);

/** Read AQR113C firmware ID, build, die temp, and DRAM ASCII version string (0x3FFE0200). */
bool aqr_fw_info(NutsPhy* phy, AqrFwInfo* out);

/** Read & clear AQR113C LDPC iteration 1..8 histogram + CRC-8 + 10G PCS counters once. */
bool aqr_ldpc_read(NutsPhy* phy, AqrLdpcStats* out);

/** Flush clear-on-read LDPC counters, wait `secs` seconds, and capture a clean window. */
bool aqr_ldpc_sample(NutsPhy* phy, uint16_t secs, AqrLdpcStats* out);

/** Compute derived `good_frames`, `avg_iter_x1000`, and `iter2_pct_x10` fields on `st`. */
void aqr_ldpc_finalize(AqrLdpcStats* st);

typedef struct {
    uint32_t worst_peak;     /* max |sample| across sampled off-diagonal TD-NEXT pairs */
    uint32_t bc_peak;        /* B->C TD-NEXT peak */
    uint16_t worst_near_rms; /* near-end RJ45 segment RMS (t0-16..t0+5) */
    uint16_t worst_body_rms; /* cable-body segment RMS (t0+6..end) */
    uint16_t bc_near_rms;    /* B->C near-end RMS */
    uint16_t bc_body_rms;    /* B->C cable-body RMS */
    uint8_t worst_tx;        /* 0..3 */
    uint8_t worst_rx;        /* 0..3 */
} AqrTdrXtalk;

/** Capture Mode-2 (200 MSPS) Extended Raw-Waveform TDR for diagonal pairs A..D into `out`.
 *  Populates sub-decimetre distance, polarity (Open/Short/OK), and 64-pt downsampled trace. */
bool aqr_tdr_wave(NutsPhy* phy, uint8_t nvp_pct, NpTdr* out);

/** Same as aqr_tdr_wave(), plus extracts 4x4 off-diagonal TD-NEXT crosstalk metrics
 *  (near-end RJ45 vs cable-body RMS & peak on B<->C, A->B, D->B) into `xtalk` when non-NULL. */
bool aqr_tdr_wave_xtalk(NutsPhy* phy, uint8_t nvp_pct, NpTdr* out, AqrTdrXtalk* xtalk);

/** Adaptive-range variant: `hint_dm` (known cable/fault length in decimetres, or 0 for auto)
 *  picks 0.5 m/bin (<=28 m), 1.0 m/bin (28-60 m), or 2.0 m/bin (60-125 m) for fast capture
 *  and crisp resolution across both short patch cords and 100 m building runs. */
bool aqr_tdr_wave_ex(NutsPhy* phy, uint8_t nvp_pct, uint16_t hint_dm, const NpTdr* basic, NpTdr* out, AqrTdrXtalk* xtalk,
                     void (*step)(const NpTdr*)); /* step: after each pair */
/** One pair's echoes, n samples from shortly before the launch: where the cable ends, and the
 * picture in `bins` steps of spb samples. */
bool aqr_tdr_analyze(const int32_t* v, uint32_t n, uint8_t nvp_pct, uint32_t spb, uint32_t bins, NpTdrPair* pair,
                     int8_t* trace, uint32_t* t0_out);
/** The waveform into a result of the built-in test, whose verdicts stay: it adds the
 * lengths that one does not know, and the picture. */
void aqr_tdr_merge(NpTdr* basic, const NpTdr* wave);
/** hint_dm from the built-in cable test, and the length the PHY gave while linked (0: none). */
uint16_t aqr_tdr_hint(const NpTdr* basic, uint16_t len_dm);
/* Undoes the overflow of an open end's echo in a capture whose launch is at t0; false: none to
 * be seen. Only for a pair that the built-in test calls open. */
bool aqr_tdr_unwrap(int32_t* v, uint32_t n, uint32_t t0);

/** Near-end crosstalk: a tone on one pair, its level on each other pair, for all six pair
 *  combinations at each of `n` frequencies (NP_XTALK_FREQS at most). `step`, if given, sees
 *  the table after each frequency. About 1 s a frequency. */
bool aqr_next_scan(NutsPhy* phy, const uint16_t* mhz, uint8_t n, NpXtalk* out,
                   void (*step)(const NpXtalk*));

/** Convert MHz (1..399) to AQR113C tone bin 1..511 (0.78125 MHz per bin). */
uint16_t aqr_mhz_to_fbin(uint16_t mhz);

/** Start RF tone generator on `pair` (0..3) at `fbin` (1..511). Always toggles 0x0000 first. */
bool aqr_tone_gen(NutsPhy* phy, uint8_t pair, uint16_t fbin);

/** Stop RF tone generator (1E.0311 = 0x0000). */
bool aqr_tone_off(NutsPhy* phy);

/** Detect RF tone power on `pair` (0..3) at `fbin` (1..511). Returns 0.5 dBm units in `dbm_x2`. */
bool aqr_tone_detect(NutsPhy* phy, uint8_t pair, uint16_t fbin, int16_t* dbm_x2);

/** Run a single-board NEXT (or passive RX if tx_pair == 0xFF) RF sweep from start..stop MHz.
 *  Always turns off the tone generator on exit. */
bool aqr_tone_next_sweep(
    NutsPhy* phy,
    uint8_t tx_pair,
    uint8_t rx_pair,
    uint16_t start_mhz,
    uint16_t stop_mhz,
    uint16_t step_mhz,
    AqrToneSweep* out);

/** Capture 4-pair Extended Noise PSD (`tx_on` false=TX-off/ext=2, true=TX-on/ext=3).
 *  `view`, if given, gets the statistics and the samples themselves, for drawing. */
bool aqr_noise_psd(NutsPhy* phy, bool tx_on, AqrNoisePsd* out, NpNoise* view, void (*step)(const NpNoise*));

/** Set or clear FW-managed loopback (04.C444) and read back active echo (1E.C888). */
bool aqr_loopback_set(NutsPhy* phy, AqrLoopback mode, AqrDiagRate rate, uint16_t* active_echo);

/** Run a timed wire-speed MDI CRPAT packet generator burst and read PCS/GbE/PHYXS FCS counters.
 *  Nothing is sent for `quiet_ms` before and after it, yet what comes in then counts too: with
 *  two boards that start and stop a little apart, all frames of each are counted by the other.
 *  `step` hears the counts each second and may end the burst (false). Always stops the generator. */
bool aqr_pktgen_burst(NutsPhy* phy, AqrDiagRate rate, uint32_t quiet_ms, uint32_t duration_ms,
                      AqrBertStats* out, bool (*step)(const AqrBertStats*));

/** Human-readable names for loopback modes and diagnostic rates. */
const char* aqr_loopback_name(AqrLoopback mode);
const char* aqr_diag_rate_name(AqrDiagRate rate);

#ifdef __cplusplus
}
#endif
