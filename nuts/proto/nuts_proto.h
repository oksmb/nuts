/**
 * Wire protocol between the Flipper app (front panel) and the Nuts board
 * (instrument). Shared by both firmwares and by the host tests.
 *
 * Transport: UART, 8N1, NP_BAUD. Every message is one SLIP frame:
 *
 *     END | type(1) | payload(0..NP_MAX_PAYLOAD) | crc16(2, little endian) | END
 *
 * with the usual SLIP escaping (END 0xC0, ESC 0xDB). The CRC is CRC-16/CCITT
 * over type + payload. Frames with a bad CRC are dropped silently; there are
 * no acknowledgements - the instrument reports continuously anyway.
 *
 * Both CPUs are little endian, so payload structs are sent as they are.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NP_VERSION 2
#define NP_BAUD        230400
#define NP_MAX_PAYLOAD 1024
#define NP_REPORT_MAX  1000 /* longest text report */
/* worst case encoded size of one frame */
#define NP_MAX_ENCODED (2 * (1 + NP_MAX_PAYLOAD + 2) + 2)

/* front panel -> instrument */
#define NP_CMD_HELLO 0x01 /* no payload; answered with NP_EVT_HELLO */
#define NP_CMD_START 0x02 /* NpStart: stop whatever runs, start this test */
#define NP_CMD_STOP  0x03 /* no payload */
#define NP_CMD_CAPS    0x04 /* no payload; answered with NP_EVT_CAPS */
#define NP_CMD_PAGE    0x05 /* uint8_t page_idx; answered with NP_EVT_PAGE from last Run All */
#define NP_CMD_LED_CFG 0x06 /* NpLedCfg: configure LED boot animation & brightness */
#define NP_CMD_GET_SETTINGS 0x07 /* no payload; answered with NP_EVT_SETTINGS */
#define NP_CMD_SET_SETTINGS 0x08 /* NpSettings: replace and store the board's settings */

/* instrument -> front panel */
#define NP_EVT_HELLO  0x81 /* NpHello; also sent once after reset */
#define NP_EVT_REPORT 0x82 /* text (not terminated): replaces the result screen */
#define NP_EVT_TDR    0x83 /* NpTdr */
#define NP_EVT_DONE   0x84 /* NpDone: the test has ended */
#define NP_EVT_CAPS    0x85 /* NpCaps: current module, chipset, and allowed test bitmasks */
#define NP_EVT_PAGE    0x86 /* NpPage: one paginated result page from Run All */
#define NP_EVT_METRICS 0x87 /* NpMetrics: the link, live during the Link test and at the end of Run All */
/* A test sends its result as numbers, for the screens to draw, and the same as text for
 * whoever only prints (the CLI, tools/nuts_cli.py): NP_EVT_TEXT, which the screens ignore. */
#define NP_EVT_TEXT     0x88
#define NP_EVT_SETTINGS 0x89 /* NpSettings: asked for, or changed by another host */
#define NP_EVT_BER      0x8A /* NpBer */
#define NP_EVT_LOSS     0x8B /* NpLoss */
#define NP_EVT_XTALK    0x8C /* NpXtalk */
#define NP_EVT_NOISE    0x8D /* NpNoise */
#define NP_EVT_SWITCH   0x8E /* NpSwitch */
#define NP_EVT_NET      0x8F /* NpNet */
#define NP_EVT_PING     0x90 /* NpPing */
#define NP_EVT_TALKERS  0x91 /* NpTalkers */
#define NP_EVT_BERT     0x92 /* NpBert */
#define NP_EVT_DNS      0x93 /* NpDns */
#define NP_EVT_WATCH    0x94 /* NpWatch */

typedef enum {
    NpTaskNone = 0,
    NpTaskSelfTest,
    NpTaskSfp,
    NpTaskLink,
    NpTaskTdr,
    NpTaskBer,
    NpTaskBlink,
    NpTaskNeighbor,
    NpTaskIp,
    NpTaskPing,
    NpTaskExtIp,
    NpTaskSniffer,
    NpTaskRemote, /* link partner for a tester at the other end of the cable */
    NpTaskBringup, /* new-board checklist: crystal, bridge, RGMII loopback, cage, LEDs, button */
    NpTaskLoss, /* frames out and back through a remote peer: loss in each direction */
    NpTaskRunAll, /* streamlined capability-aware test suite -> paginated ResultBook */
    NpTaskBert10g, /* AQR113C coordinated 2-board wire-speed loopback BERT */
    NpTaskRfSweep, /* AQR113C 6-pair RF NEXT crosstalk (+ 2-board IL/FEXT sweep if peer present) */
    NpTaskNoisePsd, /* AQR113C 4-pair wideband ADC noise floor PSD */
    NpTaskLlmDump, /* USB-only deep capture of every metric -> plaintext LLM prompt */
    NpTaskDns, /* a name looked up at each DNS server */
    NpTaskWatch, /* the link watched until stopped: drops, errors, margin */
    NpTaskCount,
} NpTask;

typedef enum {
    NpResultInfo = 0, /* nothing to judge */
    NpResultPass,
    NpResultFail,
    NpResultStopped,
} NpResult;

/* speed bits, used for abilities and for the BER speed selection */
#define NP_SPD_10H   (1u << 0)
#define NP_SPD_10F   (1u << 1)
#define NP_SPD_100H  (1u << 2)
#define NP_SPD_100F  (1u << 3)
#define NP_SPD_1000H (1u << 4)
#define NP_SPD_1000F (1u << 5)
#define NP_SPD_2500  (1u << 6)
#define NP_SPD_5000  (1u << 7)
#define NP_SPD_10000 (1u << 8)
#define NP_SPD_ALL   0x1FFu
#define NP_SPD_UPTO_1G 0x3Fu
#define NP_SPD_UPTO_100 0x0Fu
#define NP_SPD_MULTIGIG 0x1C0u

/* Module / PHY capability bits (aligned with sfplab chipset catalog) */
#define NP_CAP_LINK_COPPER   (1u << 0)  /* copper AN & link status */
#define NP_CAP_LINK_OPTICAL  (1u << 1)  /* optical 1000BASE-X link / RX_LOS */
#define NP_CAP_HOST_SGMII    (1u << 2)  /* host SerDes can switch to SGMII for <=1G bridge */
#define NP_CAP_DIE_TEMP      (1u << 3)  /* internal PHY die temperature sensor */
#define NP_CAP_DOM           (1u << 4)  /* SFF-8472 A2h DOM (optical TX/RX, Vcc, temp) */
#define NP_CAP_SNR_SKEW      (1u << 5)  /* IEEE 802.3an Op/Min SNR, skew, swap, backoff */
#define NP_CAP_ABS_SNR       (1u << 6)  /* Marvell 88X3310 absolute 4-pair SNR (1.C013..1A) */
#define NP_CAP_ACTIVE_LEN    (1u << 7)  /* active-link cable length estimate */
#define NP_CAP_LDPC_HIST     (1u << 8)  /* AQR113C clear-on-read LDPC iter 1..8 histogram + CRC8 */
#define NP_CAP_TDR_BASIC     (1u << 9)  /* basic TDR / VCT fault + distance */
#define NP_CAP_TDR_WAVE      (1u << 10) /* AQR113C 200 MSPS 4x4 raw-waveform TDR */
#define NP_CAP_RF_TONE       (1u << 11) /* AQR113C 0.78-400 MHz RF tone gen & power detector */
#define NP_CAP_NOISE_PSD     (1u << 12) /* AQR113C 4-pair ADC noise PSD */
#define NP_CAP_PKTGEN        (1u << 13) /* AQR113C wire-speed copper CRPAT gen & FCS checker */
#define NP_CAP_DEEP_LOOPBACK (1u << 14) /* AQR113C zero-drop net-deep copper loopback */
#define NP_CAP_POWER_DOWN    (1u << 15) /* line-side power-down control (port blinker) */

/* Selectable test bits (used for Run 1 filtering and Settings Run-All mask) */
#define NP_TEST_LINK      (1u << 0)
#define NP_TEST_TDR       (1u << 1)
#define NP_TEST_BER       (1u << 2)
#define NP_TEST_LOSS      (1u << 3)
#define NP_TEST_NEIGHBOR  (1u << 4)
#define NP_TEST_IP        (1u << 5)
#define NP_TEST_PING      (1u << 6)
#define NP_TEST_EXTIP     (1u << 7)
#define NP_TEST_SNIFFER   (1u << 8)  /* opt-in for Run All (excluded by default) */
#define NP_TEST_BLINK     (1u << 9)  /* Run 1 only */
#define NP_TEST_SFP       (1u << 10)
#define NP_TEST_RF_SWEEP  (1u << 11) /* AQR113C NEXT / IL / FEXT tone sweep */
#define NP_TEST_NOISE_PSD (1u << 12) /* AQR113C 4-pair noise PSD */
#define NP_TEST_BERT_10G  (1u << 13) /* AQR113C wire-speed 10G/1G loopback BERT */
#define NP_TEST_DNS       (1u << 14)

#define NP_TEST_DEFAULT_RUN_ALL                                                             \
    (NP_TEST_LINK | NP_TEST_TDR | NP_TEST_BER | NP_TEST_LOSS | NP_TEST_NEIGHBOR |           \
     NP_TEST_IP | NP_TEST_PING | NP_TEST_DNS | NP_TEST_EXTIP | NP_TEST_BERT_10G)

typedef struct __attribute__((packed)) {
    uint8_t static_ip; /* 0: DHCP */
    uint8_t ip[4];
    uint8_t mask[4];
    uint8_t gw[4];
    uint8_t dns[4];
    uint8_t ping_dst[4]; /* 0.0.0.0: gateway, 255.255.255.255: DNS server */
    uint8_t nvp_pct; /* cable velocity factor for TDR */
    uint16_t ber_speeds; /* NP_SPD_* to advertise during the BER test */
    uint16_t ber_seconds;
    uint16_t blink_ms; /* how long the link is held up per blink */
    /* Phase 1 Run-All & capability settings (0 = default) */
    uint32_t run_all_mask; /* NP_TEST_* subset to run in Run All (0 = default) */
    uint16_t speed_mask; /* NP_SPD_* allowed to negotiate (0 = NP_SPD_ALL) */
    uint8_t tdr_always; /* bit 0 (NP_CFG_TDR_ALWAYS): always run TDR; bit 1 (NP_CFG_FEET): feet */
    uint16_t vlan; /* 802.1Q tag of the network tests, 1..4094; 0: untagged */
} NpConfig;

#define NP_VLAN_MAX 4094u

#define NP_CFG_TDR_ALWAYS (1u << 0)
#define NP_CFG_FEET       (1u << 1)

/* Bootup LED animations (shared by board firmware, USB TUI, and Flipper app). */
typedef enum {
    NpBootBlocks = 0,  /* Falling Blocks (Tetris rainbow cascade) */
    NpBootScanner = 1, /* Cylon / Knight Rider smooth comet sweep */
    NpBootAurora = 2,  /* Flowing Northern Lights spectral wave */
    NpBootCollide = 3, /* Dual-pulse center collision & shockwave */
    NpBootSparkle = 4, /* Staggered starfield shimmer */
    NpBootWarp = 5,    /* Center-out hyperdrive ignition */
    NpBootRandom = 6,  /* Pick randomly from 0..5 on each boot */
    NpBootCount = 7,
} NpBootAnim;

#define NP_LED_FLAG_BRIGHT  (1u << 0) /* apply brightness field */
#define NP_LED_FLAG_PREVIEW (1u << 1) /* immediately replay selected boot animation */

typedef struct __attribute__((packed)) {
    uint8_t boot_anim;  /* NpBootAnim (0..NpBootCount-1), or 0xFF to leave unchanged */
    uint8_t brightness; /* 0..255 master cap (applied when NP_LED_FLAG_BRIGHT set) */
    uint8_t flags;      /* NP_LED_FLAG_* */
} NpLedCfg;

typedef struct __attribute__((packed)) {
    uint8_t task; /* NpTask */
    NpConfig cfg;
} NpStart;

/* What the board remembers, whoever set it: one copy, in its flash. */
typedef struct __attribute__((packed)) {
    uint8_t stored; /* 0: this board has never been set up; the rest are the defaults */
    NpConfig cfg; /* what the tests run with */
    uint8_t hold_min; /* minutes an idle link of 1G or less stays up for the next test */
    uint8_t boot_anim; /* NpBootAnim */
    uint8_t led_bright; /* 0..255 */
} NpSettings;

void np_settings_default(NpSettings* s);

typedef struct __attribute__((packed)) {
    uint8_t proto; /* NP_VERSION */
    char fw[12]; /* firmware version, zero padded */
} NpHello;

typedef struct __attribute__((packed)) {
    uint8_t task;
    uint8_t result; /* NpResult */
} NpDone;

/* Current module, chipset, and capability summary (sent on NP_EVT_CAPS). */
#define NP_CAPS_FLAG_PRESENT (1u << 0)
#define NP_CAPS_FLAG_POWERED (1u << 1)
#define NP_CAPS_FLAG_COPPER  (1u << 2)
#define NP_CAPS_FLAG_OPTICAL (1u << 3)
#define NP_CAPS_FLAG_READY   (1u << 4) /* module identified (and copper PHY probed) */

typedef struct __attribute__((packed)) {
    uint8_t flags; /* NP_CAPS_FLAG_* */
    uint8_t phy_kind; /* NutsPhyKind */
    uint16_t supported_speeds; /* NP_SPD_* */
    uint32_t phy_id;
    uint32_t caps; /* NP_CAP_* */
    uint32_t allowed_tests; /* NP_TEST_* available in Run 1 */
    uint32_t default_run_all; /* NP_TEST_* included by default in Run All */
    char chipset[20]; /* e.g. "AQR113C", "88X3310", "88E1111", "Optical" */
    char part[17]; /* SFP EEPROM part number */
} NpCaps;

/* Paginated result page (sent on NP_EVT_PAGE during/after Run All). */
typedef enum {
    NpPageSummary = 0,
    NpPageTdr,
    NpPageLink,
    NpPageSnrBer,
    NpPageBert,
    NpPageRfSweep,
    NpPageSwitch,
    NpPageNetwork,
    NpPageSfp,
    NpPageCrosstalk, /* Single-ended RF NEXT & TD-NEXT pair crosstalk (AQR113C) */
    NpPageNoise, /* Wideband ADC noise floor / EMI PSD (AQR113C) */
    NpPageSniffer,
} NpPageKind;

#define NP_PAGE_BODY_MAX 512

typedef struct __attribute__((packed)) {
    uint8_t page_idx; /* 0..page_total-1 */
    uint8_t page_total;
    uint8_t kind; /* NpPageKind */
    uint8_t result; /* NpResult */
    char title[24];
    uint16_t body_len;
    char body[NP_PAGE_BODY_MAX];
} NpPage;

typedef enum {
    NpTdrOk = 0, /* terminated, no reflection */
    NpTdrOpen,
    NpTdrShort,
    NpTdrFail, /* test could not complete */
    NpTdrUnknown,
    NpTdrLowZ, /* impedance below the cable's (< 85 ohm): damaged or wrong cable */
    NpTdrHighZ, /* impedance above it (> 115 ohm) */
    NpTdrCrossA, /* coupled to another pair, shorted or split: A (1,2), B (3,6), C (4,5), D (7,8) */
    NpTdrCrossB,
    NpTdrCrossC,
    NpTdrCrossD,
    NpTdrSplitA, /* the same, both ways, on a cable that links at 1G or above: np_tdr_split() */
    NpTdrSplitB,
    NpTdrSplitC,
    NpTdrSplitD,
    NpTdrEitherA, /* the same, both ways, without such a link: split or shorted, no telling */
    NpTdrEitherB,
    NpTdrEitherC,
    NpTdrEitherD,
} NpTdrStatus;
/* NpTdrPair.distance_dm: where the fault is; for NpTdrOk the cable length, if the PHY
 * estimates one (0: not known, NP_TDR_NEAR: at this end, under 1 m). NpTdr.msg, when valid: a note for the table header. */

#define NP_TDR_NEAR 1u
#define NP_TDR_TRACE_MAX 64

typedef struct __attribute__((packed)) {
    uint8_t status; /* NpTdrStatus */
    uint16_t distance_dm; /* 0.1 m */
    int8_t amplitude; /* -100..100 */
    uint8_t unused[3]; /* up to 1.0.3 a joint on the way; keeps the layout. Sent as 0 */
} NpTdrPair;

typedef struct __attribute__((packed)) {
    uint8_t valid; /* pair[] holds a result */
    uint8_t busy; /* test still running */
    char msg[28]; /* shown when !valid */
    NpTdrPair pair[4]; /* A: 1,2  B: 3,6  C: 4,5  D: 7,8 */
    /* optional sampled trace; trace_len == 0: only the reflections above */
    uint8_t trace_len;
    uint16_t trace_step_dm;
    int8_t trace[4][NP_TDR_TRACE_MAX];
} NpTdr;

/* Structured numeric telemetry emitted at end of Run All (NP_EVT_METRICS) so
 * the Flipper Zero can render native OLED charts alongside scrollable text. */
#define NP_METRIC_LINK_UP    (1u << 0)
#define NP_METRIC_SNR        (1u << 1)
#define NP_METRIC_MIN_SNR    (1u << 2)
#define NP_METRIC_ABS_SNR    (1u << 3)
#define NP_METRIC_SKEW       (1u << 4)
#define NP_METRIC_LDPC       (1u << 5)
#define NP_METRIC_DOM        (1u << 6)
#define NP_METRIC_SLOWER     (1u << 7) /* both ends offered more than the link runs at */
#define NP_METRIC_BERT       (1u << 8)
#define NP_METRIC_LOSS       (1u << 9)
#define NP_METRIC_ACTIVE_LEN (1u << 10)
#define NP_METRIC_DIE_TEMP   (1u << 11)
#define NP_METRIC_DOWNSHIFT  (1u << 12)
#define NP_METRIC_OPTICAL    (1u << 13)
#define NP_METRIC_BER        (1u << 14)
/* active_len_m of a PHY that only knows a range: NP_LEN_CLASS + 0 (<50 m) .. 4 (>140 m) */
#define NP_LEN_CLASS 250u
#define NP_METRIC_BOARD_100M (1u << 15) /* this board's data path held the link at 100M */

typedef struct __attribute__((packed)) {
    uint16_t flags;             /* NP_METRIC_* */
    uint16_t link_mbps;         /* 0, 10, 100, 1000, 2500, 5000, 10000 */
    uint8_t far_end;            /* 0=unk, 1=open/none, 2=Nuts peer, 3=switch */
    uint8_t active_len_m;       /* cable length estimate (m); from NP_LEN_CLASS up a range */
    int16_t die_temp_c_x10;     /* PHY die temperature (0.1 C) */
    int16_t snr_db_x10[4];      /* Op SNR margin (0.1 dB) */
    int16_t min_snr_db_x10[4];  /* Min SNR margin (0.1 dB) */
    int16_t abs_snr_db_x10[4];  /* Absolute SNR (0.1 dB, e.g. 88X3310) */
    int16_t skew_x10[4];        /* 0.1 ns behind the first pair to arrive */
    uint8_t ldpc_pct[8];        /* LDPC iter 1..8 share (0..100%) */
    uint16_t ldpc_avg_x1000;    /* Avg LDPC iterations * 1000 */
    uint32_t ldpc_uncorr;       /* Uncorrectable + CRC-8 errors */
    uint32_t ber_errors;        /* Active PHY BER error count */
    uint16_t lp_adv;            /* NP_SPD_* the partner offers, 0 unknown */
    uint16_t supported;         /* NP_SPD_* the module can do */
    int8_t master;              /* 1 master, 0 slave, -1 unknown */
    int8_t mdix;                /* 1 MDI-X, 0 MDI, -1 unknown */
    uint8_t full_duplex;
    uint8_t negotiating;
    uint8_t polarity_rev;       /* bit per pair A..D */
    uint8_t pair_map;           /* 3 straight ABCD, 2 BACD, 1 ABDC, 0 BADC, 0xFF unknown */
    int16_t dom_tx_dbm_x10;     /* Optical TX power (0.1 dBm) */
    int16_t dom_rx_dbm_x10;     /* Optical RX power (0.1 dBm) */
    int16_t dom_rx_fair_x10;    /* below it the light is low for this module, */
    int16_t dom_rx_poor_x10;    /* and too low (0.1 dBm) */
    int16_t dom_temp_c_x10;     /* SFP module temp (0.1 C) */
    uint16_t dom_vcc_mv;        /* SFP module Vcc (mV) */
    uint32_t loss_tx;           /* Peer loss TX frames */
    uint32_t loss_rx;           /* Peer loss RX frames */
    uint32_t bert_err;          /* bad frames, both ways */
    uint16_t bert_mbps;         /* Wire BERT link speed */
} NpMetrics;

/* ---- results of single tests -------------------------------------------- */
/* `done`: 0 while it runs. Pairs are A 1,2  B 3,6  C 4,5  D 7,8 throughout. */

#define NP_LOG_N 60 /* points of history a live test keeps */

typedef struct __attribute__((packed)) {
    uint8_t done;
    uint16_t mbps;
    uint16_t elapsed_s, total_s; /* total_s 0: not measured, the PHY counts no errors at this speed */
    uint32_t errors, drops;
    uint8_t snr_valid; /* snr_db_x10 is the margin */
    int16_t snr_db_x10[4];
    uint16_t ldpc_avg_x1000; /* 0: no LDPC statistics from this PHY or speed */
    uint32_t ldpc_ppm[4]; /* frames per million that took 2, 3, 4, more iterations */
    uint8_t log_n; /* points in log, the newest last */
    uint8_t log[NP_LOG_N]; /* errors in each step of the test, 255: that or more */
} NpBer;

typedef struct __attribute__((packed)) {
    uint8_t done;
    uint16_t mbps;
    uint16_t elapsed_s, total_s;
    uint32_t sent, back, lost_out, lost_back, corrupted;
    uint32_t rate_mbit;
    uint32_t rtt_avg_us, rtt_max_us;
    int32_t err_here, err_far; /* -1: that PHY does not count at this speed */
    uint32_t drops;
} NpLoss;

typedef struct __attribute__((packed)) {
    uint8_t done; /* 0: so far, and only what arrives here is counted */
    uint8_t far_ok; /* the far end's counts are in: until then nothing is known of the way out */
    uint16_t total_s;
    uint16_t mbps;
    uint32_t ms;
    uint32_t sent, bad_out; /* here to the far end */
    uint32_t sent_back, bad_back; /* the far end to here; bad: lost or damaged */
    uint32_t ldpc_uncorr; /* broken LDPC frames, both ends */
    uint16_t ldpc_avg_x1000;
} NpBert;

/** Bad frames of both ways. A broken LDPC frame counts even if no Ethernet frame was in it. */
static inline uint32_t np_bert_bad(const NpBert* r) {
    uint32_t bad = r->bad_out + r->bad_back;
    return bad > r->ldpc_uncorr ? bad : r->ldpc_uncorr;
}


#define NP_XTALK_FREQS 8
#define NP_XTALK_NONE (-128)
typedef struct __attribute__((packed)) {
    uint8_t done;
    uint8_t freqs; /* columns measured so far */
    uint16_t mhz[NP_XTALK_FREQS];
    int8_t dbm[6][NP_XTALK_FREQS]; /* pairs AB AC AD BC BD CD; NP_XTALK_NONE: not measured */
} NpXtalk;
const char* np_xtalk_pair(uint8_t i); /* "A-B" .. "C-D" */

#define NP_NOISE_POINTS 64
typedef struct __attribute__((packed)) {
    uint8_t done;
    uint16_t rms_x10[4]; /* 0.1 ADC counts */
    int16_t min[4], max[4];
    int8_t wave[4][NP_NOISE_POINTS]; /* the samples, scaled by wave_div */
    uint16_t wave_div; /* ADC counts per step of wave */
} NpNoise;

typedef struct __attribute__((packed)) {
    uint8_t proto; /* 0: nothing heard yet, 1 LLDP, 2 CDP, 3 both */
    uint16_t waited_s; /* listening time while nothing was heard */
    uint16_t vlan, voice_vlan; /* 0: not announced */
    uint16_t poe_dw; /* power given to this port, or available, 0.1 W */
    uint8_t has_poe, poe_on, poe_class; /* class 0xFF: unknown */
    uint8_t login; /* the port asks for an 802.1X login */
    uint8_t mac[6];
    uint8_t mgmt_ip[4]; /* 0.0.0.0: not announced */
    char name[32], port[32], descr[32], platform[40], vlan_name[16], speed[18];
} NpSwitch;

typedef struct __attribute__((packed)) {
    uint8_t done;
    uint8_t is_static;
    uint8_t ok; /* there is an address */
    uint8_t ip[4], mask[4], gw[4], dns[2][4], server[4];
    uint32_t lease_s;
    uint16_t dhcp_ms;
    uint32_t gw_rtt_us; /* 0: not measured, 0xFFFFFFFF: no answer */
    uint8_t conflict; /* a static address somebody else uses, at conflict_mac */
    uint8_t conflict_mac[6];
    uint8_t ext_state; /* 0 not asked, 1 asking, 2 ext_ip, 3 no answer */
    uint8_t ext_ip[4];
    uint16_t vlan; /* the tag in use, 0: none */
    uint8_t login; /* the port asks for an 802.1X login */
    uint8_t dns_state; /* of Run All: NpDnsState of the first server */
    uint32_t dns_rtt_us;
    char domain[24];
    char error[24]; /* why there is no address */
} NpNet;

typedef enum {
    NpDnsNone = 0, /* not asked (yet) */
    NpDnsOk,
    NpDnsNoName, /* the server answers, but does not know the name */
    NpDnsError, /* it refuses, or cannot find out */
    NpDnsNoAnswer,
} NpDnsState;

#define NP_DNS_NAME "example.com"
typedef struct __attribute__((packed)) {
    uint8_t done;
    uint16_t vlan;
    uint8_t n; /* servers */
    struct __attribute__((packed)) {
        uint8_t ip[4];
        uint8_t state; /* NpDnsState */
        uint32_t rtt_us;
        uint8_t answer[4];
    } row[2];
} NpDns;

/* what happened to a watched link */
typedef enum {
    NpWatchDown = 1, /* n: 0.1 s it was down, UINT32_MAX: still is */
    NpWatchSpeed, /* n: the new speed, Mbit/s */
    NpWatchErrors, /* n: bit errors */
    NpWatchSupply, /* the supply dipped and the module restarted */
    NpWatchModule, /* the module was removed */
} NpWatchKind;

#define NP_WATCH_EVENTS 12
#define NP_WATCH_DOWN   0x80u /* in log: the link was down during the step */
#define NP_WATCH_NO_SNR (-128)
typedef struct __attribute__((packed)) {
    uint8_t done;
    uint8_t up;
    uint16_t mbps; /* the last speed there was */
    uint32_t elapsed_s;
    uint32_t drops, down_ds; /* link drops, and 0.1 s without a link altogether */
    uint8_t counts; /* the PHY counts errors at this speed */
    uint32_t errors, error_s; /* and the seconds that had any */
    uint8_t snr_valid, temp_valid;
    int16_t snr_x10, snr_min_x10; /* margin of the worst pair, now and at its lowest */
    int16_t temp_x10, temp_max_x10;
    uint32_t step_s; /* of the log; doubles whenever it is full */
    uint8_t log_n; /* the newest last */
    uint8_t log[NP_LOG_N]; /* errors, up to 127, and NP_WATCH_DOWN */
    int8_t snr_log[NP_LOG_N]; /* lowest margin, 0.1 dB, up to 12.7; NP_WATCH_NO_SNR: none */
    uint16_t ev_total;
    uint8_t ev_n;
    struct __attribute__((packed)) {
        uint32_t at_s, n;
        uint8_t kind; /* NpWatchKind */
    } ev[NP_WATCH_EVENTS]; /* the newest last */
} NpWatch;

#define NP_PING_LOST 0xFFFFu
typedef struct __attribute__((packed)) {
    uint8_t dst[4];
    uint16_t vlan; /* the tag in use, 0: none */
    uint32_t sent, received;
    uint32_t last_us, min_us, avg_us, max_us, jitter_us; /* last 0xFFFFFFFF: lost */
    uint8_t ttl;
    uint8_t log_n;
    uint16_t log[NP_LOG_N]; /* 10 us, the newest last; NP_PING_LOST */
} NpPing;

#define NP_TALKER_ROWS 8
typedef struct __attribute__((packed)) {
    uint32_t elapsed_s;
    uint32_t frames, bytes;
    uint32_t ipv4, ipv6, arp, broadcast, multicast, stp, lldp_cdp, other;
    uint16_t vlan[6];
    uint8_t vlan_count;
    uint8_t rows;
    struct __attribute__((packed)) {
        uint8_t ip[4];
        uint32_t packets, bytes;
    } row[NP_TALKER_ROWS];
    uint8_t log_n;
    uint32_t log[30]; /* bytes in each second, the newest last */
} NpTalkers;

/** What a test is called, the same on every screen: "TDR", "Crosstalk", "Switch Info". */
const char* np_task_name(uint8_t task);

/** Encode one frame. Returns the number of bytes written, 0 if it does not fit. */
size_t np_encode(uint8_t* out, size_t out_max, uint8_t type, const void* payload, size_t len);

typedef struct {
    uint8_t buf[1 + NP_MAX_PAYLOAD + 2];
    size_t len;
    bool esc;
    bool overflow;
} NpDecoder;

void np_decoder_init(NpDecoder* d);

/** Feed one received byte. Returns true when a complete, valid frame is
 * available; type/payload/len then point into the decoder until the next call. */
bool np_decode(NpDecoder* d, uint8_t byte, uint8_t* type, const uint8_t** payload, size_t* len);

uint16_t np_crc16(const uint8_t* data, size_t len);

#ifdef __cplusplus
}
#endif
