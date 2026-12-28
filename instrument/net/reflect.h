/**
 * Loss test and Phase 3 remote-peer control over IEEE 802 local EtherType 0x88B5.
 *
 * Frames start with "NUTS":
 *
 *    0  destination, source, EtherType 0x88B5
 *   14  "NUTS", version (1), kind (RflKind)
 *   20  session     the near end's random number for this run
 *   24  seq         test frames: 0, 1, 2 ...; commands: command sequence ID
 *   28  far_rx      far end: test frames of this session it has received
 *   32  far_err     far end: receive errors its PHY counted during the session
 *   36  far_txfail  far end: answers it could not send
 *   40  far_mbps    far end: link speed
 *   42  flags       bit 0: far_err is valid
 *   44  payload     test frames: fixed pattern
 *                   RflHere (bytes 44..51): peer_caps (u32), peer_speeds (u16),
 *                     peer_phy_kind (u8), peer_proto_ver (u8; 0 on legacy peers)
 *                   RflCmd (bytes 44..55): op (u8), arg0 (u8), arg1 (u8), arg2 (u8),
 *                     dur_ms (u32), param16 (u16), pad (u16)
 *                   RflAck (bytes 44..55): op (u8), status (u8), aux16 (u16),
 *                     caps (u32), speeds (u16), link_mbps (u16)
 *
 * Numbers are big endian on the wire. Backwards compatible with v1 loss-only peers.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define RFL_ETHERTYPE   0x88B5
#define RFL_VERSION     1
#define RFL_CTRL_VER    2  /* Phase 3 peer-control capability version in RflHere[51] */
#define RFL_HDR         44 /* header bytes, Ethernet header included */
#define RFL_MIN         60 /* shortest frame (the MAC adds the CRC) */

typedef enum {
    RflHello = 1, /* near -> broadcast: start a session */
    RflHere,      /* far -> near: answer to HELLO, from the far end's address */
    RflTest,      /* near -> far */
    RflEcho,      /* far -> near: the test frame, sent back */
    RflStatusReq, /* near -> far: the session's totals, please */
    RflStatus,    /* far -> near */
    RflCmd,       /* near -> far: Phase 3 remote-peer control command */
    RflAck,       /* far -> near: Phase 3 command acknowledgement */
} RflKind;

typedef enum {
    RflOpCaps      = 1, /* query peer capabilities & live status */
    /* 2 was a timed loopback: behind it the far AQR113C damages frames by itself */
    RflOpToneSweep = 3, /* time-slotted RF tone generator sweep for 2-board IL/FEXT */
    RflOpAbort     = 4, /* immediately cancel active remote operation & revert to idle */
    RflOpTraffic   = 5, /* link at the speeds in param16, send for dur_ms and count what comes in; arg0: a tag */
    RflOpCount     = 6, /* one count (arg0: RflCount) of the last RflOpTraffic: the value in the
                         * answer's caps, the tag in its aux16 */
} RflOp;

typedef enum {
    RflCountSent = 0,
    RflCountSentErr,
    RflCountGot,
    RflCountGotErr,
    RflCountUncorr, /* broken LDPC frames */
    RflCounts,
} RflCount;

typedef enum {
    RflAckOk          = 0,
    RflAckUnsupported = 1,
    RflAckBusy        = 2,
    RflAckBadArg      = 3,
    RflAckFailed      = 4,
} RflAckStatus;

#define RFL_FLAG_ERR_VALID 0x01

typedef struct {
    uint8_t kind;
    uint32_t session, seq;
    uint32_t far_rx, far_err, far_txfail;
    uint16_t far_mbps;
    uint8_t flags;
    /* Optional RflHere capability advertisement (zero on legacy peers) */
    uint32_t peer_caps;
    uint16_t peer_speeds;
    uint8_t peer_phy_kind;
    uint8_t peer_ctrl_ver;
} RflHdr;

typedef struct {
    uint8_t op;       /* RflOp */
    uint8_t arg0;     /* e.g. AqrLoopback mode or tx_pair */
    uint8_t arg1;     /* e.g. AqrDiagRate or sweep point count */
    uint8_t arg2;     /* e.g. sweep start_mhz */
    uint32_t dur_ms;  /* watchdog duration (loopback) or slot_ms (tone sweep) */
    uint16_t param16; /* e.g. speed_mask (loopback) or step_mhz (tone sweep) */
} RflCmdPayload;

typedef struct {
    uint8_t op;         /* RflOp echoed */
    uint8_t status;     /* RflAckStatus */
    uint16_t aux16;     /* op-specific 16-bit value (e.g. die_temp_x10) */
    uint32_t caps;      /* NP_CAP_* */
    uint16_t speeds;    /* NP_SPD_* */
    uint16_t link_mbps; /* live link speed */
} RflAckPayload;

/* far end */
typedef struct {
    bool active; /* a session has started */
    bool fresh; /* a HELLO just started one: the caller zeroes its PHY counter and clears this */
    uint32_t session;
    uint32_t rx; /* test frames received in this session */
    uint32_t tx_fail; /* answers that could not be sent (counted by the caller) */
    uint32_t phy_err; /* PHY receive errors during the session (added by the caller) */
    bool phy_err_valid;
    uint16_t mbps; /* link speed, reported in every answer */
    /* Phase 3 capability advertisement included in RflHere */
    uint32_t caps;
    uint16_t speeds;
    uint8_t phy_kind;
    uint8_t ctrl_ver; /* set to RFL_CTRL_VER when remote control is enabled */
} Reflector;

/** Far end: a frame from the wire. If it calls for an answer (Hello/Test/StatusReq),
 * rewrites it in place into that answer and returns its length; otherwise returns 0.
 * Note: RflCmd frames are handled separately via rfl_parse_cmd() + rfl_build_ack(). */
size_t rfl_answer(Reflector* r, const uint8_t mac[6], uint8_t* f, size_t len);

/** Near end: a frame of `kind` and `len` bytes (at least RFL_MIN). Test frames get the
 * payload pattern. */
size_t rfl_build(
    uint8_t* f,
    size_t len,
    const uint8_t dst[6],
    const uint8_t src[6],
    uint8_t kind,
    uint32_t session,
    uint32_t seq);

void rfl_set_seq(uint8_t* f, uint32_t seq);

/** Any reflector frame: header fields; false if it is not one. */
bool rfl_parse(const uint8_t* f, size_t len, RflHdr* h);

/** Did a test frame come back with the payload it left with? */
bool rfl_payload_ok(const uint8_t* got, const uint8_t* sent, size_t len);

/** Build a Phase 3 RflCmd frame (always RFL_MIN = 60 bytes). */
size_t rfl_build_cmd(
    uint8_t* f,
    size_t max_len,
    const uint8_t dst[6],
    const uint8_t src[6],
    uint32_t session,
    uint32_t seq,
    const RflCmdPayload* cmd);

/** Parse a Phase 3 RflCmd payload from an already-validated frame. */
bool rfl_parse_cmd(const uint8_t* f, size_t len, RflHdr* h, RflCmdPayload* out);

/** Build a Phase 3 RflAck frame (always RFL_MIN = 60 bytes). */
size_t rfl_build_ack(
    uint8_t* f,
    size_t max_len,
    const uint8_t dst[6],
    const uint8_t src[6],
    uint32_t session,
    uint32_t seq,
    const RflAckPayload* ack);

/** Parse a Phase 3 RflAck payload from a received frame. */
bool rfl_parse_ack(const uint8_t* f, size_t len, RflHdr* h, RflAckPayload* out);
