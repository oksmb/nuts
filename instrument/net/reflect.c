#include "reflect.h"

#include <string.h>

static const uint8_t magic[4] = {'N', 'U', 'T', 'S'};

static void wr16(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}
static void wr32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}
static uint16_t rd16(const uint8_t* p) {
    return (uint16_t)((p[0] << 8) | p[1]);
}
static uint32_t rd32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

bool rfl_parse(const uint8_t* f, size_t len, RflHdr* h) {
    if(len < RFL_HDR || rd16(f + 12) != RFL_ETHERTYPE || memcmp(f + 14, magic, 4) != 0) return false;
    if(f[18] != RFL_VERSION || f[19] < RflHello || f[19] > RflAck) return false;
    memset(h, 0, sizeof(*h));
    h->kind = f[19];
    h->session = rd32(f + 20);
    h->seq = rd32(f + 24);
    h->far_rx = rd32(f + 28);
    h->far_err = rd32(f + 32);
    h->far_txfail = rd32(f + 36);
    h->far_mbps = rd16(f + 40);
    h->flags = f[42];
    if(h->kind == RflHere && len >= RFL_HDR + 8u) {
        h->peer_caps = rd32(f + 44);
        h->peer_speeds = rd16(f + 48);
        h->peer_phy_kind = f[50];
        h->peer_ctrl_ver = f[51];
    }
    return true;
}

size_t rfl_answer(Reflector* r, const uint8_t mac[6], uint8_t* f, size_t len) {
    static const uint8_t bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    RflHdr h;
    if(!rfl_parse(f, len, &h)) return 0;
    bool to_us = memcmp(f, mac, 6) == 0;
    bool ours = to_us && r->active && h.session == r->session;
    uint8_t kind;
    size_t out = len;
    switch(h.kind) {
    case RflHello:
        if(!to_us && memcmp(f, bcast, 6) != 0) return 0;
        r->active = true;
        r->fresh = true;
        r->session = h.session;
        r->rx = r->tx_fail = r->phy_err = 0;
        kind = RflHere;
        out = RFL_MIN;
        break;
    case RflTest:
        if(!ours) return 0;
        r->rx++;
        kind = RflEcho;
        break;
    case RflStatusReq:
        if(!ours) return 0;
        kind = RflStatus;
        out = RFL_MIN;
        break;
    default:
        return 0;
    }
    memcpy(f, f + 6, 6); /* back to the sender */
    memcpy(f + 6, mac, 6);
    f[19] = kind;
    wr32(f + 28, r->rx);
    wr32(f + 32, r->phy_err);
    wr32(f + 36, r->tx_fail);
    wr16(f + 40, r->mbps);
    f[42] = r->phy_err_valid ? RFL_FLAG_ERR_VALID : 0;
    f[43] = 0;
    if(out == RFL_MIN && len < RFL_MIN) memset(f + len, 0, RFL_MIN - len);
    if(kind == RflHere) {
        memset(f + RFL_HDR, 0, RFL_MIN - RFL_HDR);
        wr32(f + 44, r->caps);
        wr16(f + 48, r->speeds);
        f[50] = r->phy_kind;
        f[51] = r->ctrl_ver;
    }
    return out;
}

size_t rfl_build(
    uint8_t* f,
    size_t len,
    const uint8_t dst[6],
    const uint8_t src[6],
    uint8_t kind,
    uint32_t session,
    uint32_t seq) {
    if(len < RFL_MIN) len = RFL_MIN;
    memset(f, 0, RFL_HDR);
    memcpy(f, dst, 6);
    memcpy(f + 6, src, 6);
    wr16(f + 12, RFL_ETHERTYPE);
    memcpy(f + 14, magic, 4);
    f[18] = RFL_VERSION;
    f[19] = kind;
    wr32(f + 20, session);
    wr32(f + 24, seq);
    if(kind == RflTest) {
        /* toggles every data line both ways along the path: 0x55/0xAA, 0x00/0xFF, a
         * walking one, then pseudo-random bytes */
        uint32_t x = 0x2545F491u;
        size_t q = (len - RFL_HDR) / 4;
        for(size_t i = RFL_HDR; i < len; i++) {
            size_t k = i - RFL_HDR;
            if(k < q)
                f[i] = k & 1 ? 0xAA : 0x55;
            else if(k < 2 * q)
                f[i] = k & 1 ? 0xFF : 0x00;
            else if(k < 3 * q)
                f[i] = (uint8_t)(1u << (k % 8));
            else {
                x ^= x << 13;
                x ^= x >> 17;
                x ^= x << 5;
                f[i] = (uint8_t)x;
            }
        }
    } else {
        memset(f + RFL_HDR, 0, len - RFL_HDR);
    }
    return len;
}

void rfl_set_seq(uint8_t* f, uint32_t seq) {
    wr32(f + 24, seq);
}

bool rfl_payload_ok(const uint8_t* got, const uint8_t* sent, size_t len) {
    return len <= RFL_HDR || memcmp(got + RFL_HDR, sent + RFL_HDR, len - RFL_HDR) == 0;
}

size_t rfl_build_cmd(
    uint8_t* f,
    size_t max_len,
    const uint8_t dst[6],
    const uint8_t src[6],
    uint32_t session,
    uint32_t seq,
    const RflCmdPayload* cmd) {
    if(!f || !cmd || max_len < RFL_MIN) return 0;
    rfl_build(f, RFL_MIN, dst, src, RflCmd, session, seq);
    f[44] = cmd->op;
    f[45] = cmd->arg0;
    f[46] = cmd->arg1;
    f[47] = cmd->arg2;
    wr32(f + 48, cmd->dur_ms);
    wr16(f + 52, cmd->param16);
    return RFL_MIN;
}

bool rfl_parse_cmd(const uint8_t* f, size_t len, RflHdr* h, RflCmdPayload* out) {
    RflHdr tmp;
    if(!out || len < RFL_MIN || !rfl_parse(f, len, &tmp) || tmp.kind != RflCmd) return false;
    if(h) *h = tmp;
    out->op = f[44];
    out->arg0 = f[45];
    out->arg1 = f[46];
    out->arg2 = f[47];
    out->dur_ms = rd32(f + 48);
    out->param16 = rd16(f + 52);
    return true;
}

size_t rfl_build_ack(
    uint8_t* f,
    size_t max_len,
    const uint8_t dst[6],
    const uint8_t src[6],
    uint32_t session,
    uint32_t seq,
    const RflAckPayload* ack) {
    if(!f || !ack || max_len < RFL_MIN) return 0;
    rfl_build(f, RFL_MIN, dst, src, RflAck, session, seq);
    f[44] = ack->op;
    f[45] = ack->status;
    wr16(f + 46, ack->aux16);
    wr32(f + 48, ack->caps);
    wr16(f + 52, ack->speeds);
    wr16(f + 54, ack->link_mbps);
    return RFL_MIN;
}

bool rfl_parse_ack(const uint8_t* f, size_t len, RflHdr* h, RflAckPayload* out) {
    RflHdr tmp;
    if(!out || len < RFL_MIN || !rfl_parse(f, len, &tmp) || tmp.kind != RflAck) return false;
    if(h) *h = tmp;
    out->op = f[44];
    out->status = f[45];
    out->aux16 = rd16(f + 46);
    out->caps = rd32(f + 48);
    out->speeds = rd16(f + 52);
    out->link_mbps = rd16(f + 54);
    return true;
}
