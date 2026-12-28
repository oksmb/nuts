/* Phase 3: Remote-peer 0x88B5 control engine (Master + Headless Slave): see peer_ctrl.h. */
#include "peer_ctrl.h"
#include "inst.h"
#include "bridge.h"

#include <string.h>

static uint32_t clamp_u32(uint32_t v, uint32_t lo, uint32_t hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

AqrDiagRate peer_ctrl_rate_from_mbps(uint16_t mbps) {
    if(mbps >= 10000u) return AqrRate10G;
    if(mbps >= 5000u) return AqrRate5G;
    if(mbps >= 2500u) return AqrRate2G5;
    if(mbps >= 1000u) return AqrRate1G;
    if(mbps >= 100u) return AqrRate100M;
    return AqrRateAuto;
}

/* The last RflOpTraffic: its counts wait here until the tester, back at 1G, asks. */
static struct {
    bool valid;
    uint8_t tag;
    uint32_t count[RflCounts];
} far_count;

/* ---- Slave side --------------------------------------------------------- */

size_t peer_ctrl_slave_handle(
    const Reflector* r,
    const uint8_t* frame,
    size_t len,
    uint8_t* ack_out,
    size_t ack_max,
    PeerSlaveJob* job_out) {
    RflHdr h;
    RflCmdPayload cmd;
    if(!r || !frame || !ack_out || ack_max < RFL_MIN) return 0;
    if(!rfl_parse_cmd(frame, len, &h, &cmd)) return 0;
    if(memcmp(frame, inst.mac, 6) != 0) return 0;
    if(!r->active || h.session != r->session) return 0;

    RflAckPayload ack;
    memset(&ack, 0, sizeof(ack));
    ack.op = cmd.op;
    ack.caps = inst.phy_ok ? inst.phy.caps : r->caps;
    ack.speeds = inst.phy_ok ? (uint16_t)inst.phy.supported : (uint16_t)NP_SPD_1000F;
    ack.link_mbps = r->mbps;

    int16_t t_x10 = 0;
    if(inst.phy_ok && nuts_phy_die_temp(&inst.phy, &t_x10)) ack.aux16 = (uint16_t)t_x10;

    switch(cmd.op) {
    case RflOpCaps:
    case RflOpAbort:
        ack.status = RflAckOk;
        break;
    case RflOpTraffic:
        if(!inst.phy_ok || inst.phy.kind != NutsPhyAqr || !(inst.phy.caps & NP_CAP_PKTGEN)) {
            ack.status = RflAckUnsupported;
        } else if(!(cmd.param16 & NP_SPD_MULTIGIG) || cmd.dur_ms > PEER_BERT_MAX_MS) {
            ack.status = RflAckBadArg;
        } else {
            ack.status = RflAckOk;
            if(job_out) {
                job_out->pending = true;
                job_out->session = h.session;
                job_out->cmd = cmd;
            }
        }
        break;
    case RflOpCount:
        if(cmd.arg0 >= RflCounts) {
            ack.status = RflAckBadArg;
        } else if(!far_count.valid) {
            ack.status = RflAckFailed;
        } else {
            ack.status = RflAckOk;
            ack.aux16 = far_count.tag;
            ack.caps = far_count.count[cmd.arg0];
        }
        break;
    case RflOpToneSweep:
        if(!inst.phy_ok || inst.phy.kind != NutsPhyAqr || !(inst.phy.caps & NP_CAP_RF_TONE)) {
            ack.status = RflAckUnsupported;
        } else if(cmd.arg0 > 3u || cmd.arg1 == 0 || cmd.arg1 > PEER_SWEEP_MAX_PTS || cmd.arg2 == 0 ||
                  cmd.param16 == 0) {
            ack.status = RflAckBadArg;
        } else {
            ack.status = RflAckOk;
            if(job_out) {
                job_out->pending = true;
                job_out->session = h.session;
                job_out->cmd = cmd;
            }
        }
        break;
    default:
        ack.status = RflAckUnsupported;
        break;
    }

    return rfl_build_ack(ack_out, ack_max, frame + 6, inst.mac, h.session, h.seq, &ack);
}

/* Both ends of the BERT: link above 1G, then send and count at the same time. */
static bool bert_link(uint16_t speeds, uint16_t* mbps) {
    bridge_serdes_off();
    inst.serdes_bypass = true;
    inst.serdes_up = false;
    inst.adv_valid = false;
    if(!inst_phy_advertise(speeds)) return false;
    uint32_t t0 = hal_ms();
    NutsPhyStatus st;
    memset(&st, 0, sizeof(st));
    while(!(nuts_phy_status(&inst.phy, &st) && st.link)) {
        if(hal_ms() - t0 >= 10000u || !hal_sfp_present() || !inst_sleep(100)) return false;
    }
    *mbps = st.speed;
    inst.ext_mbps = st.speed;
    return true;
}

static bool bert_burst(uint16_t mbps, uint32_t ms, AqrBertStats* out, AqrLdpcStats* ldpc,
                       bool (*step)(const AqrBertStats*)) {
    /* the errors of the training are not the cable's */
    if(!inst_sleep(500) || !aqr_ldpc_read(&inst.phy, ldpc)) return false;
    uint32_t t0 = hal_ms();
    if(!aqr_pktgen_burst(&inst.phy, peer_ctrl_rate_from_mbps(mbps), PEER_BERT_QUIET_MS, ms, out, step) ||
       !aqr_ldpc_read(&inst.phy, ldpc))
        return false;
    ldpc->window_ms = (uint16_t)(hal_ms() - t0);
    /* the burst has read, and so cleared, the frame counters of this window */
    ldpc->tx_good = out->tx_good;
    ldpc->tx_err = out->tx_err;
    ldpc->rx_good = out->rx_good;
    ldpc->rx_err = out->rx_err;
    return true;
}

static uint32_t far_ms;

/* The tester stopped, or the cable is out: no use in going on. */
static bool far_step(const AqrBertStats* so_far) {
    NutsPhyStatus st;
    rep_say("Remote\n10G BERT\n%lu s left", (unsigned long)((far_ms - (so_far->duration_ms < far_ms ? so_far->duration_ms : far_ms) + 999u) / 1000u));
    return nuts_phy_status(&inst.phy, &st) && st.link;
}

void peer_ctrl_slave_exec(PeerSlaveJob* job) {
    if(!job || !job->pending) return;
    RflCmdPayload cmd = job->cmd;
    job->pending = false;

    if(!inst.phy_ok || inst.phy.kind != NutsPhyAqr) return;

    inst.peer_synced = true;
    uint32_t t0 = hal_ms();

    /* Let RflAck finish transmitting on the 1G wire before touching PHY registers */
    if(!inst_sleep(40)) goto cleanup;

    if(cmd.op == RflOpTraffic) {
        far_count.valid = false;
        far_ms = cmd.dur_ms;
        rep_say("Remote\n10G BERT\nLinking");
        uint16_t mbps = 0;
        AqrBertStats b;
        AqrLdpcStats l;
        if(bert_link(cmd.param16 & NP_SPD_MULTIGIG, &mbps) && bert_burst(mbps, cmd.dur_ms, &b, &l, far_step)) {
            far_count.count[RflCountSent] = b.tx_good;
            far_count.count[RflCountSentErr] = b.tx_err;
            far_count.count[RflCountGot] = b.rx_good;
            far_count.count[RflCountGotErr] = b.rx_err;
            far_count.count[RflCountUncorr] = l.uncorr + l.crc8;
            far_count.tag = cmd.arg0;
            far_count.valid = true;
        }
        inst.serdes_bypass = false;
        if(hal_sfp_present()) {
            inst.adv_valid = false;
            inst_phy_advertise(NP_SPD_ALL);
        }
    } else if(cmd.op == RflOpToneSweep) {
        uint8_t tx_pair = cmd.arg0;
        uint8_t count = cmd.arg1 > PEER_SWEEP_MAX_PTS ? (uint8_t)PEER_SWEEP_MAX_PTS : cmd.arg1;
        uint16_t start_mhz = cmd.arg2;
        uint16_t step_mhz = cmd.param16;
        uint32_t slot_ms = clamp_u32(cmd.dur_ms ? cmd.dur_ms : 400u, PEER_SWEEP_SLOT_MIN_MS,
                                     PEER_SWEEP_SLOT_MAX_MS);
        uint32_t total = PEER_SWEEP_LEAD_MS + (uint32_t)count * slot_ms + 500u;
        if(total > PEER_SWEEP_MAX_TOTAL_MS) total = PEER_SWEEP_MAX_TOTAL_MS;
        uint32_t deadline = t0 + total;

        bridge_serdes_off();
        inst.serdes_bypass = true;

        /* Wait for shared lead-in guard */
        while(hal_ms() < t0 + PEER_SWEEP_LEAD_MS && hal_ms() < deadline) {
            if(!inst_sleep(20)) goto revert_tone;
        }

        for(uint8_t k = 0; k < count && hal_ms() < deadline; k++) {
            if(!inst_yield() || !hal_sfp_present()) break;
            uint16_t f = (uint16_t)(start_mhz + (uint16_t)k * step_mhz);
            uint16_t fbin = aqr_mhz_to_fbin(f);
            rep_say("Remote\nRF TX Pair %c @ %u MHz\n(%u/%u)", 'A' + tx_pair, f,
                    (unsigned)(k + 1u), (unsigned)count);
            (void)aqr_tone_gen(&inst.phy, tx_pair, fbin);

            uint32_t slot_end = t0 + PEER_SWEEP_LEAD_MS + (uint32_t)(k + 1u) * slot_ms;
            if(slot_end > deadline) slot_end = deadline;
            while(hal_ms() < slot_end) {
                uint32_t rem = slot_end - hal_ms();
                if(!inst_sleep(rem < 25u ? rem : 25u)) goto revert_tone;
            }
        }

    revert_tone:
        (void)aqr_tone_off(&inst.phy);
        inst.serdes_bypass = false;
        if(hal_sfp_present()) {
            inst.adv_valid = false;
            inst_phy_advertise(NP_SPD_ALL);
        }
    }

cleanup:
    inst.peer_synced = false;
}

/* ---- Master side -------------------------------------------------------- */

bool peer_ctrl_send_cmd(
    const uint8_t peer_mac[6],
    uint32_t session,
    uint32_t seq,
    const RflCmdPayload* cmd,
    RflAckPayload* ack_out) {
    uint8_t tx[RFL_MIN];
    if(!rfl_build_cmd(tx, sizeof(tx), peer_mac, inst.mac, session, seq, cmd)) return false;

    for(int attempt = 0; attempt < 4; attempt++) {
        (void)hal_mac_tx(tx, RFL_MIN);
        uint32_t tw = hal_ms();
        while(hal_ms() - tw < 250u) {
            if(!inst_yield()) return false;
            for(int i = 0; i < 8; i++) {
                size_t n = hal_mac_rx(inst.us.rx, US_FRAME_MAX);
                if(!n) break;
                RflHdr h;
                RflAckPayload ack;
                if(rfl_parse_ack(inst.us.rx, n, &h, &ack) &&
                   memcmp(inst.us.rx, inst.mac, 6) == 0 &&
                   memcmp(inst.us.rx + 6, peer_mac, 6) == 0 &&
                   h.session == session && h.seq == seq) {
                    if(ack_out) *ack_out = ack;
                    return true;
                }
            }
            hal_delay_ms(5);
        }
    }
    return false;
}

/* This end's counts of the last BERT, for comparing with the far end's */
static AqrBertStats here_count;
static uint8_t here_tag;
static NpBert here_bert;
static void (*here_step)(const NpBert* so_far);

static void here_view(NpBert* r, const AqrBertStats* b) {
    r->ms = b->duration_ms;
    r->sent = b->tx_good;
    r->bad_out = b->tx_err;
    r->sent_back = b->rx_good + b->rx_err;
    r->bad_back = b->rx_err;
}

static bool here_told(const AqrBertStats* so_far) {
    here_view(&here_bert, so_far);
    if(here_step) here_step(&here_bert);
    return true;
}

bool peer_ctrl_run_bert(
    const uint8_t peer_mac[6],
    uint32_t session,
    uint32_t seq,
    uint16_t speed_mask,
    uint16_t secs,
    NpBert* out,
    AqrLdpcStats* ldpc,
    void (*step)(const NpBert* so_far)) {
    if(!inst.phy_ok || inst.phy.kind != NutsPhyAqr) return false;
    memset(out, 0, sizeof(*out));
    if(secs == 0) secs = 2u;
    if(secs > PEER_BERT_MAX_MS / 1000u) secs = PEER_BERT_MAX_MS / 1000u;
    speed_mask &= NP_SPD_MULTIGIG;
    if(!speed_mask) speed_mask = NP_SPD_MULTIGIG;

    RflCmdPayload cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.op = RflOpTraffic;
    cmd.arg0 = here_tag = (uint8_t)hal_random();
    cmd.dur_ms = secs * 1000u;
    cmd.param16 = speed_mask;
    RflAckPayload ack;
    if(!peer_ctrl_send_cmd(peer_mac, session, seq, &cmd, &ack) || ack.status != RflAckOk) return false;

    memset(&here_bert, 0, sizeof(here_bert));
    here_bert.total_s = secs;
    here_step = step;
    uint16_t mbps = 0;
    if(!bert_link(speed_mask, &mbps)) return false;
    here_bert.mbps = mbps;
    if(!bert_burst(mbps, secs * 1000u, &here_count, ldpc, here_told)) return false;
    here_view(&here_bert, &here_count);
    here_bert.ldpc_uncorr = ldpc->uncorr + ldpc->crc8;
    here_bert.ldpc_avg_x1000 = ldpc->good_frames ? ldpc->avg_iter_x1000 : 0;
    *out = here_bert;
    return true;
}

bool peer_ctrl_bert_far(const uint8_t peer_mac[6], uint32_t session, uint32_t seq, NpBert* r) {
    uint32_t far[RflCounts];
    for(uint8_t i = 0; i < RflCounts; i++) {
        RflCmdPayload cmd;
        RflAckPayload ack;
        memset(&cmd, 0, sizeof(cmd));
        cmd.op = RflOpCount;
        cmd.arg0 = i;
        if(!peer_ctrl_send_cmd(peer_mac, session, seq + i, &cmd, &ack) || ack.status != RflAckOk ||
           ack.aux16 != here_tag)
            return false;
        far[i] = ack.caps;
    }
    const AqrBertStats* b = &here_count;
    /* what did not arrive is bad, whether the receiver counted it as damaged or not at all */
    uint32_t out = b->tx_good > far[RflCountGot] ? b->tx_good - far[RflCountGot] : 0;
    uint32_t back = far[RflCountSent] > b->rx_good ? far[RflCountSent] - b->rx_good : 0;
    r->bad_out = b->tx_err + (out > far[RflCountGotErr] ? out : far[RflCountGotErr]);
    r->bad_back = far[RflCountSentErr] + (back > b->rx_err ? back : b->rx_err);
    r->sent_back = far[RflCountSent];
    r->ldpc_uncorr += far[RflCountUncorr];
    r->far_ok = 1;
    return true;
}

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
    PeerDualSweep* out) {
    if(!inst.phy_ok || inst.phy.kind != NutsPhyAqr || !out) return false;
    if(tx_pair > 3u || rx_pair > 3u || fext_pair > 3u || count == 0 || start_mhz == 0 || step_mhz == 0)
        return false;
    if(count > PEER_SWEEP_MAX_PTS) count = (uint8_t)PEER_SWEEP_MAX_PTS;
    if(slot_ms < PEER_SWEEP_SLOT_MIN_MS) slot_ms = (uint16_t)PEER_SWEEP_SLOT_MIN_MS;
    if(slot_ms > PEER_SWEEP_SLOT_MAX_MS) slot_ms = (uint16_t)PEER_SWEEP_SLOT_MAX_MS;

    memset(out, 0, sizeof(*out));
    out->tx_pair = tx_pair;
    out->rx_pair = rx_pair;
    out->fext_pair = fext_pair;

    RflCmdPayload cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.op = RflOpToneSweep;
    cmd.arg0 = tx_pair;
    cmd.arg1 = count;
    cmd.arg2 = (uint8_t)(start_mhz > 255u ? 255u : start_mhz);
    cmd.dur_ms = slot_ms;
    cmd.param16 = step_mhz;

    RflAckPayload ack;
    if(!peer_ctrl_send_cmd(peer_mac, session, seq, &cmd, &ack) || ack.status != RflAckOk)
        return false;

    uint32_t t0 = hal_ms();
    bridge_serdes_off();
    inst.serdes_bypass = true;

    for(uint8_t k = 0; k < count; k++) {
        uint32_t slot_start = t0 + PEER_SWEEP_LEAD_MS + (uint32_t)k * slot_ms;
        uint32_t sample_at = slot_start + slot_ms / 3u;
        while(hal_ms() < sample_at) {
            uint32_t rem = sample_at - hal_ms();
            if(!inst_sleep(rem < 20u ? rem : 20u)) return false;
        }
        uint16_t f = (uint16_t)(start_mhz + (uint16_t)k * step_mhz);
        uint16_t fbin = aqr_mhz_to_fbin(f);
        int16_t thru = -120, fext = -120;
        if(!aqr_tone_detect(&inst.phy, rx_pair, fbin, &thru) ||
           !aqr_tone_detect(&inst.phy, fext_pair, fbin, &fext))
            return false;

        PeerDualPoint* pt = &out->pts[out->count++];
        pt->fbin = fbin;
        pt->mhz = (uint16_t)(((uint32_t)fbin * 25u + 16u) / 32u);
        pt->thru_dbm_x2 = thru;
        pt->fext_dbm_x2 = fext;
        pt->elfext_db_x2 = (int16_t)(thru - fext);
    }

    inst.serdes_bypass = false;
    return out->count == count;
}
