/**
 * Phase 3: Remote-peer 0x88B5 control engine (Master + Headless Slave).
 *
 * Lets the primary Nuts board command a headless remote Nuts peer over the
 * active <=1G SGMII link to perform coordinated L1 tests:
 *  - Wire-speed 10G / 5G / 2.5G BERT: both boards send CRPAT frames and count what
 *    comes in; back at 1G the master asks for the slave's counts
 *  - 2-board time-slotted Insertion Loss (S21) & FEXT/ELFEXT RF tone sweep
 *    (ACK-synchronized schedule, no extra control cable required)
 *
 * Every remote action carries a mandatory hard watchdog timeout on the slave
 * that unconditionally stops traffic and tones and restores auto-neg.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "aqr_diag.h"
#include "net/reflect.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PEER_SWEEP_MAX_PTS      12u
#define PEER_BERT_MAX_MS        30000u
#define PEER_BERT_QUIET_MS      1000u /* how far apart the two ends may see the link come up */
#define PEER_SWEEP_LEAD_MS      300u
#define PEER_SWEEP_SLOT_MIN_MS  200u
#define PEER_SWEEP_SLOT_MAX_MS  2000u
#define PEER_SWEEP_MAX_TOTAL_MS 30000u

typedef struct {
    bool pending;
    uint32_t session;
    RflCmdPayload cmd;
} PeerSlaveJob;

typedef struct {
    uint16_t fbin;
    uint16_t mhz;
    int16_t thru_dbm_x2;  /* 0.5 dBm units (Insertion Loss / S21) */
    int16_t fext_dbm_x2;  /* 0.5 dBm units (Far-End Crosstalk) */
    int16_t elfext_db_x2; /* 0.5 dB units (thru - fext) */
} PeerDualPoint;

typedef struct {
    uint8_t tx_pair;   /* 0..3 (slave TX pair A..D) */
    uint8_t rx_pair;   /* 0..3 (master RX thru pair A..D) */
    uint8_t fext_pair; /* 0..3 (master RX FEXT pair A..D) */
    uint8_t count;
    PeerDualPoint pts[PEER_SWEEP_MAX_PTS];
} PeerDualSweep;

/** Convert copper speed in Mbit/s to AQR113C diagnostic rate code. */
AqrDiagRate peer_ctrl_rate_from_mbps(uint16_t mbps);

/** Slave: inspect a received frame; if it is a valid RflCmd for this peer/session,
 *  populate `ack_out` (returns RFL_MIN) and optionally schedule `job_out->pending`. */
size_t peer_ctrl_slave_handle(
    const Reflector* r,
    const uint8_t* frame,
    size_t len,
    uint8_t* ack_out,
    size_t ack_max,
    PeerSlaveJob* job_out);

/** Slave: execute a scheduled job after its RflAck has been sent, enforcing a strict
 *  watchdog timeout that always stops traffic and tones and restores AN. */
void peer_ctrl_slave_exec(PeerSlaveJob* job);

/** Master: send a unicast RflCmd with retries and wait for the matching RflAck. */
bool peer_ctrl_send_cmd(
    const uint8_t peer_mac[6],
    uint32_t session,
    uint32_t seq,
    const RflCmdPayload* cmd,
    RflAckPayload* ack_out);

/** Master: both boards link above 1G, send wire-speed CRPAT frames for `secs` and count what
 *  comes in. `out` then holds this end's view. */
bool peer_ctrl_run_bert(
    const uint8_t peer_mac[6],
    uint32_t session,
    uint32_t seq,
    uint16_t speed_mask,
    uint16_t secs,
    NpBert* out,
    AqrLdpcStats* ldpc,
    void (*step)(const NpBert* so_far)); /* each second; may be NULL */

/** Master: the far end's counts of that BERT into `r`. Needs a link of 1G or slower again, and a
 *  new session; uses RflCounts sequence numbers from `seq`. */
bool peer_ctrl_bert_far(const uint8_t peer_mac[6], uint32_t session, uint32_t seq, NpBert* r);

/** Master: run an ACK-synchronized 2-board IL (S21) & FEXT/ELFEXT RF tone sweep. */
bool peer_ctrl_run_il_fext(
    const uint8_t peer_mac[6],
    uint32_t session,
    uint32_t seq,
    uint8_t tx_pair,
    uint8_t rx_pair,
    uint8_t fext_pair,
    uint16_t start_mhz,
    uint16_t step_mhz,
    uint8_t count,
    uint16_t slot_ms,
    PeerDualSweep* out);

#ifdef __cplusplus
}
#endif
