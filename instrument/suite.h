/**
 * Capability-aware "Run All" test suite and paginated ResultBook.
 *
 * Runs the fastest possible sequence of applicable tests for the inserted SFP
 * module and far-end device (nothing, headless Nuts peer, or switch/network),
 * minimizing link transitions and skipping downstream tests when prerequisites
 * fail. Results are stored in a fixed-size paginated ResultBook so both the
 * Flipper UI and USB VT100 TUI can paginate freely without re-running tests.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "../nuts/proto/nuts_proto.h"
#include "phy.h"
#include "aqr_diag.h"
#include "peer_ctrl.h"
#include "sfp.h"
#include "net/neighbor.h"
#include "net/ustack.h"

#define SUITE_MAX_PAGES 10

typedef enum {
    FarEndUnknown = 0,
    FarEndNone,     /* open/unplugged cable: no link came up */
    FarEndNutsPeer, /* another Nuts board answered our 0x88B5 discovery probe */
    FarEndSwitch,   /* switch / router / NIC at the far end */
} FarEndKind;

typedef struct {
    NpCaps caps;
    FarEndKind far_end;
    uint8_t peer_mac[6];
    uint16_t peer_mbps;
    uint32_t peer_session;
    uint32_t peer_caps;
    uint16_t peer_speeds;
    uint8_t peer_ctrl_ver;

    /* Structured raw findings (consumed by pagination and Phase 5 diag/grader) */
    bool tdr_ran;
    bool tdr_ok;
    NpTdr tdr;
    bool tdr_xtalk_ok;
    AqrTdrXtalk tdr_xtalk;
    bool xtalk_ok;
    NpXtalk xtalk;
    bool noise_psd_ok;
    AqrNoisePsd noise_psd;
    NpNoise noise;

    bool link_up;
    uint16_t link_mbps;
    NutsPhyStatus phy_st;

    bool ber_ran;
    bool ber_none; /* asked for, but the PHY counts no errors at this speed */
    uint32_t ber_errors;
    uint16_t ber_secs;
    bool ldpc_ran;
    AqrLdpcStats ldpc;

    bool loss_ran;
    uint16_t loss_mbps; /* the link it ran at */
    uint32_t loss_tx;
    uint32_t loss_rx;
    uint32_t loss_far_rx;
    uint32_t loss_far_err;

    bool bert_ran;
    NpBert bert;

    bool dual_sweep_ran;
    PeerDualSweep dual_sweep;

    bool neighbor_ok;
    Neighbor neighbor;

    bool ip_ok;
    uint8_t ip[4];
    uint8_t mask[4];
    uint8_t gw[4];
    uint8_t dns[4];

    uint16_t vlan; /* the tag in use, 0: none */
    bool login; /* the port asks for an 802.1X login */
    char ip_error[24];

    bool ping_ok;
    uint32_t ping_rtt_us;
    uint8_t dns_state; /* NpDnsState of the first server; NpDnsNone: not asked */
    uint32_t dns_rtt_us;

    bool dom_ok;
    SfpDom dom;
    bool optical_los; /* SFP LOS pin snapshot during optical run */

    bool aqr_fw_ok;
    uint16_t aqr_fw_id;
    uint16_t aqr_fw_build;
    char aqr_fw_str[48];
    bool deep_run; /* true if populated by suite_run_deep() (LLM Dump) */

    /* Page directory (pages are rendered on demand from the structured findings
     * above to save ~5 KB of CH32V307 RAM; call suite_render_page() / suite_send_page()). */
    uint8_t page_kinds[SUITE_MAX_PAGES]; /* NpPageKind */
    uint8_t page_count;
    uint32_t plan_mask; /* NP_TEST_* plan used for this run */
    bool no_1g; /* 1G failed with a far end there: the tests up to 1G ran at 100M */
    uint8_t link_flaps; /* diagnostic counter: how many link transitions occurred */
    NpResult overall;
} ResultBook;

typedef void (*SuiteEmitFn)(const char* text, size_t len, void* ctx);

/** Compute and emit current module/chipset capabilities (NP_EVT_CAPS). */
void suite_send_caps(void);
bool suite_module_ready(void); /* looked at, and its PHY has started */

/** Run the streamlined capability-aware suite and populate ResultBook. */
void suite_run_all(void);

/** Run a deep capture of EVERY diagnostic the inserted module & far-end support
 *  (always including TDR waveform, TD-NEXT, RF NEXT, Noise PSD, and 2-board IL/FEXT). */
void suite_run_deep(void);

/** Stream a self-contained, ANSI-free plaintext LLM diagnostic prompt for the latest
 *  ResultBook via `emit` (zero static RAM buffer). Returns false if no run is cached. */
bool suite_emit_llm_prompt(SuiteEmitFn emit, void* ctx);

/** Render cached page `idx` (0..page_count-1) into `out`. Returns false if out of range. */
bool suite_render_page(uint8_t idx, NpPage* out);

/** Send one cached page (0..page_count-1) via NP_EVT_PAGE. Returns false if out of range. */
bool suite_send_page(uint8_t idx);

/** What the PHY says about the link, in the form the screens draw. */
void suite_link_metrics(const NutsPhyStatus* st, NpMetrics* m);
/** Adds what an optical module says: its light, if it measures that (dom not NULL). */
void suite_optics_metrics(const SfpDom* dom, NpMetrics* m);
/** Crosstalk as a small table of dBm, lines ending in \n; returns its length. */
size_t suite_xtalk_text(const NpXtalk* x, char* dst, size_t cap);
/** Look NP_DNS_NAME up at one server. */
UsStatus suite_dns(const uint8_t server[4], uint8_t answer[4], uint8_t* state, uint32_t* rtt_us);
/** A switch's announcement; NULL: nothing heard for `waited_s`. */
void suite_switch_info(const Neighbor* n, uint16_t waited_s, NpSwitch* s);

/** Read-only access to the latest ResultBook (for TUI, console, diagnostics, and tests). */
const ResultBook* suite_book(void);
