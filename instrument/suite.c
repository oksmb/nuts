/* Streamlined capability-aware Run All suite and ResultBook: see suite.h. */
#include "suite.h"
#include "inst.h"
#include "fmt.h"
#include "../nuts/proto/nuts_options.h"
#include "bridge.h"
#include "leds.h"
#include "net/reflect.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static ResultBook book;

/* ---- ResultBook page builders ------------------------------------------- */

static void page_init(NpPage* p, uint8_t idx, NpPageKind kind, NpResult res, const char* title) {
    memset(p, 0, sizeof(*p));
    p->page_idx = idx;
    p->page_total = book.page_count;
    p->kind = (uint8_t)kind;
    p->result = (uint8_t)res;
    strncpy(p->title, title, sizeof(p->title) - 1);
}

static void book_register(NpPageKind kind) {
    if(book.page_count < SUITE_MAX_PAGES) book.page_kinds[book.page_count++] = (uint8_t)kind;
}

static void page_add(NpPage* p, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
static void page_add(NpPage* p, const char* fmt, ...) {
    if(!p || p->body_len >= NP_PAGE_BODY_MAX) return;
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(p->body + p->body_len, NP_PAGE_BODY_MAX - p->body_len, fmt, ap);
    va_end(ap);
    if(n > 0) {
        size_t rem = NP_PAGE_BODY_MAX - p->body_len - 1u;
        p->body_len = (uint16_t)(p->body_len + ((size_t)n < rem ? (size_t)n : rem));
    }
}

static const char* tdr_dist_str(uint16_t dm, bool feet) {
    static char b[12];
    if(dm == NP_TDR_NEAR) return feet ? "<3ft" : "<1m";
    if(feet) snprintf(b, sizeof(b), "%luft", (unsigned long)(((uint32_t)dm * 328u + 500u) / 1000u));
    else snprintf(b, sizeof(b), "%u.%um", (unsigned)(dm / 10u), (unsigned)(dm % 10u));
    return b;
}

static const char* tdr_status_str(uint8_t st) {
    switch(st) {
    case NpTdrOk:      return "OK";
    case NpTdrOpen:    return "Open";
    case NpTdrShort:   return "Short";
    case NpTdrLowZ:    return "LowZ";
    case NpTdrHighZ:   return "HighZ";
    case NpTdrCrossA:  return "Cross A";
    case NpTdrCrossB:  return "Cross B";
    case NpTdrCrossC:  return "Cross C";
    case NpTdrCrossD:  return "Cross D";
    case NpTdrSplitA:  return "Split with A";
    case NpTdrSplitB:  return "Split with B";
    case NpTdrSplitC:  return "Split with C";
    case NpTdrSplitD:  return "Split with D";
    case NpTdrEitherA: return "Split/touch A";
    case NpTdrEitherB: return "Split/touch B";
    case NpTdrEitherC: return "Split/touch C";
    case NpTdrEitherD: return "Split/touch D";
    case NpTdrFail:    return "Fail";
    default:           return "?";
    }
}

static const char* far_end_str(FarEndKind k) {
    switch(k) {
    case FarEndNone:     return "No link / open";
    case FarEndNutsPeer: return "Remote nuts";
    case FarEndSwitch:   return "Switch / network";
    default:             return "Unknown";
    }
}

/* What is running now: just the test's name, the screens add the "Run All" around it. */
static void suite_step(const char* name) {
    rep_say("%s", name);
}

/* ---- helpers: fast link bring-up & far-end peer probe ------------------- */

/* the link came up slower than both ends can go: a bad pair shows like that */
static bool link_slow(void) {
    return book.phy_st.downshift || book.no_1g || (inst.phy_ok && nuts_phy_slower(&inst.phy, &book.phy_st));
}

static bool suite_bringup_link(uint32_t speeds, bool need_bridge, uint32_t timeout_ms) {
    if(need_bridge && (!inst.bridge_ok || !inst.mac_ok)) return false;
    if(need_bridge) inst_data_recheck();

    BridgeMode mode = BridgeMode1000X;
    if(inst.phy_ok) {
        if(need_bridge) {
            mode = BridgeModeSgmii;
            if(nuts_phy_is_c45(&inst.phy)) {
                if(!nuts_phy_host_sgmii(&inst.phy)) return false;
                inst.adv_valid = false;
            }
            speeds &= inst.data_mbps >= 1000 ? NP_SPD_UPTO_1G : NP_SPD_UPTO_100;
            if(!speeds) return false;
        }
        if(!inst_phy_advertise(speeds)) return false;
        book.link_flaps++;
    } else if(need_bridge && inst.data_mbps < 1000) {
        return false;
    }

    if(need_bridge) {
        if(!bridge_set_mode(mode)) return false;
        inst.serdes_bypass = false;
    }

    uint32_t t0 = hal_ms();
    uint16_t sds_speed = 0;
    bool sds_fdx = true;
    for(;;) {
        bool line = true;
        uint16_t qspeed = 0;
        if(inst.phy_ok) {
            line = nuts_phy_link_quick(&inst.phy, &line, &qspeed) && line;
        }
        bool sds = !need_bridge || (bridge_link(&sds_speed, &sds_fdx) && sds_speed != 0);
        if(need_bridge) inst.serdes_up = sds;
        if(line && sds) {
            NutsPhyStatus st;
            memset(&st, 0, sizeof(st));
            if(inst.phy_ok && nuts_phy_status(&inst.phy, &st) && st.link) book.phy_st = st;
            else if(!inst.phy_ok) book.phy_st.full_duplex = sds_fdx;
            uint16_t mbps = (inst.phy_ok && st.speed) ? st.speed :
                            (inst.phy_ok && qspeed)   ? qspeed :
                                                        (sds_speed ? sds_speed : 1000u);
            book.link_up = true;
            book.link_mbps = mbps;
            if(inst.no_1g) book.no_1g = true;
            if(!inst.link_seen) inst_link_new();
            inst.link_seen = true;
            inst.link_mbps = need_bridge ? mbps : inst.link_mbps;
            inst.ext_mbps = mbps;
            inst.serdes_bypass = !need_bridge && mbps > 1000u;
            inst.serdes_up = need_bridge && sds;
            leds_poll();
            if(need_bridge) hal_mac_set_speed(mbps, sds_fdx);
            return true;
        }
        if(!line) (void)inst_hears_far();
        if(hal_ms() - t0 >= timeout_ms) {
            if(need_bridge && !line && inst_fall_to_100(speeds)) {
                t0 = hal_ms();
                continue;
            }
            inst.ext_mbps = 0;
            inst.serdes_up = false;
            leds_poll();
            return false;
        }
        if(!inst_sleep(150)) return false;
    }
}

/* Broadcast a brief 0x88B5 RflHello probe on the active <=1G link to detect a
 * headless Nuts remote peer, while passively draining LLDP/CDP frames too. */
static bool suite_probe_peer(uint32_t wait_ms) {
    static const uint8_t bcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    uint8_t tx[RFL_MIN];
    uint32_t session = hal_random();
    if(!session) session = 1;
    uint32_t t0 = hal_ms();
    uint32_t last_tx = t0 - 150u;

    while(hal_ms() - t0 < wait_ms) {
        if(!inst_yield()) return false;
        uint32_t now = hal_ms();
        if(now - last_tx >= 120u) {
            last_tx = now;
            size_t n = rfl_build(tx, sizeof(tx), bcast, inst.mac, RflHello, session, 0);
            if(n) hal_mac_tx(tx, n);
        }
        for(int i = 0; i < 8; i++) {
            size_t n = hal_mac_rx(inst.us.rx, US_FRAME_MAX);
            if(!n) break;
            RflHdr h;
            if(rfl_parse(inst.us.rx, n, &h) && h.kind == RflHere && h.session == session) {
                memcpy(book.peer_mac, inst.us.rx + 6, 6);
                book.peer_mbps = h.far_mbps;
                book.peer_session = session;
                book.peer_caps = h.peer_caps;
                book.peer_speeds = h.peer_speeds;
                book.peer_ctrl_ver = h.peer_ctrl_ver;
                return true;
            }
            inst_frame(inst.us.rx, n); /* not a Nuts peer frame: LLDP and CDP count */
        }
        hal_delay_ms(5);
    }
    return false;
}

/* Quick 1G L2 frame-loss burst to an already-discovered Nuts remote peer. */
static void suite_run_loss_burst(uint32_t frames) {
    uint8_t tx[256];
    uint32_t session = book.peer_session ? book.peer_session : hal_random();
    if(!session) session = 2;
    book.peer_session = session;

    /* Reuse active session (refresh counters on peer with RflHello) */
    size_t hn = rfl_build(tx, RFL_MIN, book.peer_mac, inst.mac, RflHello, session, 0);
    if(hn) hal_mac_tx(tx, hn);
    hal_delay_ms(20);

    size_t flen = rfl_build(tx, sizeof(tx), book.peer_mac, inst.mac, RflTest, session, 0);
    uint32_t sent = 0, got = 0, far_rx = 0, far_err = 0;
    for(uint32_t seq = 0; seq < frames; seq++) {
        if(!inst_yield()) break;
        rfl_set_seq(tx, seq);
        if(!hal_mac_tx(tx, flen)) continue;
        sent++;
        /* Stop-and-wait per frame (~0.8 ms RTT -> ~55 ms for 64 frames): never overruns
         * the far-end CH32V307's 6-descriptor RX ring on either 1G copper or 1000BASE-X. */
        uint32_t tw = hal_ms();
        bool echoed = false;
        while(!echoed && hal_ms() - tw < 40u) {
            size_t n = hal_mac_rx(inst.us.rx, US_FRAME_MAX);
            if(!n) {
                hal_delay_ms(1);
                continue;
            }
            RflHdr h;
            if(rfl_parse(inst.us.rx, n, &h) && h.kind == RflEcho && h.session == session) {
                if(rfl_payload_ok(inst.us.rx, tx, n)) got++;
                if(h.far_rx > far_rx) far_rx = h.far_rx;
                far_err = h.far_err;
                if(h.seq == seq) echoed = true;
            }
        }
    }
    /* Brief drain for in-flight echoes */
    uint32_t td = hal_ms();
    while(got < sent && hal_ms() - td < 100u) {
        size_t n = hal_mac_rx(inst.us.rx, US_FRAME_MAX);
        if(!n) {
            hal_delay_ms(2);
            continue;
        }
        RflHdr h;
        if(rfl_parse(inst.us.rx, n, &h) && h.kind == RflEcho && h.session == session) {
            got++;
            if(h.far_rx > far_rx) far_rx = h.far_rx;
            far_err = h.far_err;
        }
    }
    book.loss_ran = true;
    book.loss_tx = sent;
    book.loss_mbps = inst.link_mbps;
    book.loss_rx = got;
    book.loss_far_rx = far_rx;
    book.loss_far_err = far_err;
}

static const uint16_t suite_mhz[3] = {10, 100, 250};

static void suite_run_tdr(bool deep) {
    if(!(book.caps.caps & (NP_CAP_TDR_BASIC | NP_CAP_TDR_WAVE)) || !inst.phy_ok) return;
    suite_step("TDR");
    uint8_t nvp = inst.cfg.nvp_pct ? inst.cfg.nvp_pct : 66u;
    book.tdr_ran = true;
    uint16_t len_dm = book.phy_st.active_len_valid ? (uint16_t)(book.phy_st.active_len_m * 10u) : 0;
    inst_link_gone();
    leds_poll();
    /* For open/unlinked AQR113C cables (or Deep Dump captures):
     *   1. Run authoritative built-in aqr_tdr() first so cross-pair splits (Crossed B<->C)
     *      and clean terminated pairs (OK) are never misclassified as Short by far-end magnetics.
     *   2. Capture 200 MSPS 4x4 waveform + TD-NEXT crosstalk for the visual TDR graph and
     *      0.1 m distance refinement on faulted pairs.
     *   3. Run single-ended 6-pair RF NEXT and wideband ADC Noise PSD (TX off) to catch
     *      split pairs, untwisted plugs, and heavy external EMI. */
    if((book.caps.caps & NP_CAP_TDR_WAVE) && (deep || book.far_end == FarEndNone)) {
        book.tdr_ok = nuts_phy_tdr(&inst.phy, &book.tdr, nvp);
        uint16_t hint_dm = aqr_tdr_hint(&book.tdr, len_dm);
        NpTdr wave;
        suite_step("TDR Waveform");
        if(aqr_tdr_wave_ex(&inst.phy, nvp, hint_dm, book.tdr_ok ? &book.tdr : NULL, &wave, &book.tdr_xtalk, NULL)) {
            book.tdr_xtalk_ok = true;
            if(!book.tdr_ok) {
                book.tdr = wave;
                book.tdr_ok = true;
            } else {
                aqr_tdr_merge(&book.tdr, &wave);
            }
        }
        if(book.caps.caps & NP_CAP_RF_TONE) {
            hal_delay_ms(150);
            suite_step("Crosstalk");
            book.xtalk_ok = aqr_next_scan(&inst.phy, suite_mhz, 3, &book.xtalk, NULL);
        }
        if(book.caps.caps & NP_CAP_NOISE_PSD) {
            hal_delay_ms(100);
            suite_step("Noise");
            book.noise_psd_ok = aqr_noise_psd(&inst.phy, false, &book.noise_psd, &book.noise, NULL);
        }
    } else {
        book.tdr_ok = nuts_phy_tdr(&inst.phy, &book.tdr, nvp);
        /* Even on linked/active AQR113C TDR, capture the 200 MSPS visual waveform if possible */
        if((book.caps.caps & NP_CAP_TDR_WAVE) && book.tdr_ok) {
            uint16_t hint_dm = aqr_tdr_hint(&book.tdr, len_dm);
            NpTdr wave;
            if(aqr_tdr_wave_ex(&inst.phy, nvp, hint_dm, &book.tdr, &wave, NULL, NULL)) {
                aqr_tdr_merge(&book.tdr, &wave);
            }
        }
    }
    if(book.tdr_ok) np_tdr_split(&book.tdr, book.link_up && book.link_mbps >= 1000u);
    if(book.tdr_ok) inst_send(NP_EVT_TDR, &book.tdr, sizeof(book.tdr));
}

static void suite_run_ber(uint16_t secs) {
    if(!inst.phy_ok || !book.link_up) return;
    if(secs == 0) secs = 2;

    /* AQR113C multi-gig: use clear-on-read LDPC Iteration 1..8 histogram + CRC-8 */
    if((book.caps.caps & NP_CAP_LDPC_HIST) && book.link_mbps >= 2500u) {
        AqrLdpcStats flush;
        if(aqr_ldpc_read(&inst.phy, &flush)) {
            suite_step("BER");
            memset(&book.ldpc, 0, sizeof(book.ldpc));
            uint32_t t0 = hal_ms();
            for(uint16_t s = 0; s < secs; s++) {
                if(!inst_sleep(1000)) break;
                AqrLdpcStats w;
                if(aqr_ldpc_read(&inst.phy, &w)) {
                    for(int i = 0; i < 8; i++) book.ldpc.iter[i] += w.iter[i];
                    book.ldpc.uncorr += w.uncorr;
                    book.ldpc.crc8 += w.crc8;
                    book.ldpc.tx_good += w.tx_good;
                    book.ldpc.tx_err += w.tx_err;
                    book.ldpc.rx_good += w.rx_good;
                    book.ldpc.rx_err += w.rx_err;
                }
            }
            uint32_t dt = hal_ms() - t0;
            book.ldpc.window_ms = dt > 65535u ? 65535u : (uint16_t)dt;
            aqr_ldpc_finalize(&book.ldpc);
            book.ldpc_ran = true;
            book.ber_ran = true;
            book.ber_errors = book.ldpc.uncorr + book.ldpc.crc8;
            book.ber_secs = secs;
            return;
        }
    }

    uint32_t dummy = 0;
    if(!nuts_phy_read_errors(&inst.phy, &book.phy_st, &dummy)) {
        book.ber_none = true;
        return;
    }
    suite_step("BER");
    uint32_t total = 0;
    for(uint16_t s = 0; s < secs; s++) {
        if(!inst_sleep(1000)) break;
        uint32_t e = 0;
        if(nuts_phy_read_errors(&inst.phy, &book.phy_st, &e)) total += e;
    }
    book.ber_ran = true;
    book.ber_errors = total;
    book.ber_secs = secs;
}

/* ---- build page directory & on-demand page renderer --------------------- */

static void build_page_index(uint32_t plan_mask) {
    book.page_count = 0;
    book.plan_mask = plan_mask;
    bool has_fault = false; /* measured facts only: opens, shorts, no link, errors, loss */

    book_register(NpPageSummary);
    if(book.tdr_ran) {
        book_register(NpPageTdr);
        bool any_bad = !book.tdr_ok;
        for(int i = 0; book.tdr_ok && i < 4; i++)
            if(book.tdr.pair[i].status != NpTdrOk) any_bad = true;
        if(any_bad) has_fault = true;
    }
    if(plan_mask & NP_TEST_LINK) {
        book_register(NpPageLink);
        if(book.link_up ? link_slow() : !inst_link_hidden()) has_fault = true;
    }
    if(book.phy_st.snr_valid || book.phy_st.abs_snr_valid || book.ber_ran || book.ber_none ||
       book.ldpc_ran) {
        book_register(NpPageSnrBer);
        if(book.ber_ran && book.ber_errors > 0) has_fault = true;
    }
    if(book.loss_ran || book.bert_ran) {
        book_register(NpPageBert);
        if(book.loss_ran && (book.loss_tx == 0 || book.loss_rx < book.loss_tx || book.loss_far_err > 0))
            has_fault = true;
        if(book.bert_ran && np_bert_bad(&book.bert) > 0)
            has_fault = true;
    }
    if(book.dual_sweep_ran) book_register(NpPageRfSweep);
    if(book.xtalk_ok || book.tdr_xtalk_ok) book_register(NpPageCrosstalk);
    if(book.noise_psd_ok) book_register(NpPageNoise);
    if(book.far_end == FarEndSwitch && (plan_mask & NP_TEST_NEIGHBOR)) book_register(NpPageSwitch);
    if(book.far_end == FarEndSwitch && (plan_mask & NP_TEST_IP)) {
        book_register(NpPageNetwork);
        if(!book.ip_ok || ((plan_mask & NP_TEST_PING) && !book.ping_ok) || book.dns_state > NpDnsNoName)
            has_fault = true;
    }

    book.overall = has_fault                               ? NpResultFail :
                   !book.link_up && inst_link_hidden() ? NpResultInfo : /* nothing seen, good or bad */
                                                             NpResultPass;
}

bool suite_render_page(uint8_t idx, NpPage* p) {
    if(idx >= book.page_count || !p) return false;
    NpPageKind kind = (NpPageKind)book.page_kinds[idx];
    uint32_t plan_mask = book.plan_mask;

    switch(kind) {
    case NpPageTdr: {
        bool any_bad = !book.tdr_ok;
        for(int i = 0; book.tdr_ok && i < 4; i++)
            if(book.tdr.pair[i].status != NpTdrOk) any_bad = true;
        page_init(p, idx, kind, any_bad ? NpResultFail : NpResultPass, "TDR");
        if(book.tdr_ok) {
            static const char* const pn[4] = {"1,2", "3,6", "4,5", "7,8"};
            bool feet = (inst.cfg.tdr_always & NP_CFG_FEET) != 0;
            for(int i = 0; i < 4; i++) {
                const NpTdrPair* q = &book.tdr.pair[i];
                if(q->distance_dm) {
                    page_add(p, "Pair %s: %-7s %s\n", pn[i], tdr_status_str(q->status),
                             tdr_dist_str(q->distance_dm, feet));
                } else {
                    page_add(p, "Pair %s: %s\n", pn[i], tdr_status_str(q->status));
                }
            }
        } else {
            page_add(p, "TDR failed: %s\n", book.tdr.msg[0] ? book.tdr.msg : "no result");
        }
        return true;
    }
    case NpPageLink: {
        NpResult lr = !book.link_up ? NpResultFail : (link_slow() ? NpResultFail : NpResultPass);
        page_init(p, idx, kind, lr, "Link");
        page_add(p, "Far end: %s\n", far_end_str(book.far_end));
        if(book.link_up) {
            page_add(p, "Link: %s %s\n", nuts_phy_speed_name(book.link_mbps),
                     book.phy_st.full_duplex || !inst.phy_ok ? "Full" : "Half");
            if(book.phy_st.lp_valid) {
                char sp[40];
                nuts_phy_speeds_str(book.phy_st.lp_adv, sp, sizeof(sp));
                page_add(p, "Partner: %s\n", sp);
            }
            if(book.phy_st.downshift) page_add(p, "DOWNSHIFT detected\n");
            if(book.no_1g) page_add(p, "1G fails\n");
            else if(link_slow()) page_add(p, "Both ends can do more\n");
            if(book.phy_st.mdix >= 0) page_add(p, "%s", book.phy_st.mdix ? "MDI-X" : "MDI");
            if(book.phy_st.master >= 0)
                page_add(p, "%s%s", book.phy_st.mdix >= 0 ? " " : "",
                         book.phy_st.master ? "Master" : "Slave");
            if(book.phy_st.mdix >= 0 || book.phy_st.master >= 0) page_add(p, "\n");
            if(book.phy_st.pairs_valid) {
                page_add(p, "Skew ns: %u %u %u %u\n", book.phy_st.skew_ns[0], book.phy_st.skew_ns[1],
                         book.phy_st.skew_ns[2], book.phy_st.skew_ns[3]);
            }
            if(book.phy_st.active_len_valid) {
                if(inst.cfg.tdr_always & NP_CFG_FEET)
                    page_add(p, "Cable est: %u ft (10G)\n",
                             (unsigned)((book.phy_st.active_len_m * 328u + 50u) / 100u));
                else
                    page_add(p, "Cable est: %u m (10G)\n", book.phy_st.active_len_m);
            }
            if(book.phy_st.length_class >= 0) {
                char len[16];
                np_fmt_cable_length(len, sizeof(len), (uint8_t)(NP_LEN_CLASS + (uint8_t)book.phy_st.length_class),
                                    (inst.cfg.tdr_always & NP_CFG_FEET) != 0);
                page_add(p, "Cable: %s\n", len);
            }
            if(book.phy_st.swap_valid) {
                /* IEEE 802.3an 1.130: 0=BADC (4-pair xover), 1=ABDC, 2=BACD (A<->B xover), 3=ABCD */
                static const char* const sn[4] = {"BADC", "ABDC", "BACD", "ABCD"};
                page_add(p, "Pair map: %s\n", sn[book.phy_st.pair_swap & 3u]);
            }
            if(book.phy_st.backoff_valid)
                page_add(p, "TX backoff: -%u / -%u dB\n", book.phy_st.tx_backoff_db,
                         book.phy_st.lp_backoff_db);
            if(book.phy_st.skew_valid) {
                page_add(p, "Skew ns:");
                for(int i = 1; i < 4; i++) {
                    int v = book.phy_st.skew_x10_ns[i];
                    page_add(p, " %c:%s%d.%d", 'A' + i, v < 0 ? "-" : "+",
                             (v < 0 ? -v : v) / 10, (v < 0 ? -v : v) % 10);
                }
                page_add(p, "\n");
            }
        } else {
            page_add(p, inst_link_hidden() ? "Link: unknown\nModule does not show it\n" : "Link: DOWN\n");
            if(book.caps.flags & NP_CAPS_FLAG_OPTICAL)
                page_add(p, "Optical LOS: %s\n", book.optical_los ? "LOST" : "present");
        }
        if((book.caps.flags & NP_CAPS_FLAG_OPTICAL) && book.dom_ok) {
            if(book.dom.tx_dbm_x10 != INT16_MIN && book.dom.rx_dbm_x10 != INT16_MIN) {
                int tv = book.dom.tx_dbm_x10, rv = book.dom.rx_dbm_x10;
                page_add(p, "TX: %s%d.%d  RX: %s%d.%d dBm\n", tv < 0 ? "-" : "",
                         (tv < 0 ? -tv : tv) / 10, (tv < 0 ? -tv : tv) % 10,
                         rv < 0 ? "-" : "", (rv < 0 ? -rv : rv) / 10, (rv < 0 ? -rv : rv) % 10);
            } else if(book.dom.rx_dbm_x10 != INT16_MIN) {
                int v = book.dom.rx_dbm_x10;
                page_add(p, "RX: %s%d.%d dBm\n", v < 0 ? "-" : "", (v < 0 ? -v : v) / 10,
                         (v < 0 ? -v : v) % 10);
            }
            page_add(p, "Temp: %d.%d C  Vcc: %u.%02u V\n", book.dom.temp_c_x10 / 10,
                     (book.dom.temp_c_x10 < 0 ? -book.dom.temp_c_x10 : book.dom.temp_c_x10) % 10,
                     book.dom.vcc_mv / 1000u, (book.dom.vcc_mv % 1000u) / 10u);
        }
        if(book.phy_st.die_temp_valid) {
            int t = book.phy_st.die_temp_c_x10;
            page_add(p, "PHY die: %s%d.%d C\n", t < 0 ? "-" : "", (t < 0 ? -t : t) / 10,
                     (t < 0 ? -t : t) % 10);
        }
        return true;
    }
    case NpPageSnrBer: {
        NpResult br = (book.ber_ran && book.ber_errors > 0) ? NpResultFail : NpResultPass;
        page_init(p, idx, kind, br, "BER");
        if(book.phy_st.snr_valid) {
            page_add(p, "SNR op (dB):\n");
            for(int i = 0; i < 4; i++) {
                int v = book.phy_st.snr_db_x10[i];
                page_add(p, " %c:%s%d.%d", 'A' + i, v < 0 ? "-" : "", (v < 0 ? -v : v) / 10,
                         (v < 0 ? -v : v) % 10);
            }
            page_add(p, "\n");
        }
        if(book.phy_st.snr_min_valid) {
            page_add(p, "SNR min (dB):\n");
            for(int i = 0; i < 4; i++) {
                int v = book.phy_st.snr_min_db_x10[i];
                page_add(p, " %c:%s%d.%d", 'A' + i, v < 0 ? "-" : "", (v < 0 ? -v : v) / 10,
                         (v < 0 ? -v : v) % 10);
            }
            page_add(p, "\n");
        }
        if(book.phy_st.abs_snr_valid) {
            page_add(p, "Abs SNR (dB):\n");
            for(int i = 0; i < 4; i++) {
                int v = book.phy_st.abs_snr_db_x10[i];
                page_add(p, " %c:%s%d.%d", 'A' + i, v < 0 ? "-" : "", (v < 0 ? -v : v) / 10,
                         (v < 0 ? -v : v) % 10);
            }
            page_add(p, "\n");
        }
        if(book.ldpc_ran) {
            page_add(p, "LDPC (%s, %us): good %lu\n", nuts_phy_speed_name(book.link_mbps),
                     book.ber_secs, (unsigned long)book.ldpc.good_frames);
            page_add(p, "Uncorr: %lu  CRC8: %lu\n", (unsigned long)book.ldpc.uncorr,
                     (unsigned long)book.ldpc.crc8);
            page_add(p, "Avg iter: %u.%03u  >=2: %u.%u%%\n", book.ldpc.avg_iter_x1000 / 1000u,
                     book.ldpc.avg_iter_x1000 % 1000u, book.ldpc.iter2_pct_x10 / 10u,
                     book.ldpc.iter2_pct_x10 % 10u);
        } else if(book.ber_ran) {
            page_add(p, "BER (%s, %us): %lu err\n", nuts_phy_speed_name(book.link_mbps),
                     book.ber_secs, (unsigned long)book.ber_errors);
        } else if(book.ber_none) {
            page_add(p, "No error counter at %s\n", nuts_phy_speed_name(book.link_mbps));
        }
        return true;
    }
    case NpPageBert: {
        bool bad_loss = book.loss_ran &&
                        (book.loss_tx == 0 || book.loss_rx < book.loss_tx || book.loss_far_err > 0);
        bool bad_bert = book.bert_ran &&
                        np_bert_bad(&book.bert) > 0;
        page_init(p, idx, kind, (bad_loss || bad_bert) ? NpResultFail : NpResultPass,
                  book.bert_ran ? "10G BERT" : "Packet Loss");
        if(book.loss_ran) {
            page_add(p, "%s Loss TX:%lu RX:%lu\n", nuts_phy_speed_name(book.loss_mbps), (unsigned long)book.loss_tx,
                     (unsigned long)book.loss_rx);
            page_add(p, "Far RX:%lu PHY err:%lu\n", (unsigned long)book.loss_far_rx,
                     (unsigned long)book.loss_far_err);
        }
        if(book.bert_ran) {
            page_add(p, "Wire BERT (%s, %lums):\n", nuts_phy_speed_name(book.bert.mbps),
                     (unsigned long)book.bert.ms);
            page_add(p, "Out:%lu bad:%lu\n", (unsigned long)book.bert.sent, (unsigned long)book.bert.bad_out);
            page_add(p, "Back:%lu bad:%lu\n", (unsigned long)book.bert.sent_back,
                     (unsigned long)book.bert.bad_back);
            if(!book.bert.far_ok) page_add(p, "No counts from the far end\n");
        }
        return true;
    }
    case NpPageRfSweep: {
        page_init(p, idx, kind, NpResultInfo, "Insertion Loss");
        page_add(p, "TX %c -> RX %c (FEXT %c)\n", 'A' + book.dual_sweep.tx_pair,
                 'A' + book.dual_sweep.rx_pair, 'A' + book.dual_sweep.fext_pair);
        for(uint8_t i = 0; i < book.dual_sweep.count; i++) {
            const PeerDualPoint* q = &book.dual_sweep.pts[i];
            int t = q->thru_dbm_x2, e = q->elfext_db_x2;
            page_add(p, "%3uM: %s%d.%d IL  %s%d.%d ELFX\n", q->mhz, t < 0 ? "-" : "+",
                     (t < 0 ? -t : t) / 2, ((t < 0 ? -t : t) & 1) * 5, e < 0 ? "-" : "+",
                     (e < 0 ? -e : e) / 2, ((e < 0 ? -e : e) & 1) * 5);
        }
        return true;
    }
    case NpPageCrosstalk: {
        page_init(p, idx, kind, NpResultInfo, "Crosstalk");
        if(book.xtalk_ok)
            p->body_len = (uint16_t)suite_xtalk_text(&book.xtalk, p->body, sizeof(p->body));
        if(book.tdr_xtalk_ok) {
            const AqrTdrXtalk* xt = &book.tdr_xtalk;
            page_add(p, "TD-NEXT pk: %lu (%c->%c)\n", (unsigned long)xt->worst_peak,
                     'A' + (xt->worst_tx & 3u), 'A' + (xt->worst_rx & 3u));
            page_add(p, "Near/Body: %u / %u\n", (unsigned)xt->worst_near_rms,
                     (unsigned)xt->worst_body_rms);
        }
        return true;
    }
    case NpPageNoise: {
        page_init(p, idx, kind, NpResultInfo, "Noise");
        for(int i = 0; i < 4; i++) {
            page_add(p, "%c: %u.%u [%d..%d]\n", 'A' + i,
                     (unsigned)(book.noise_psd.rms_x10[i] / 10u),
                     (unsigned)(book.noise_psd.rms_x10[i] % 10u),
                     (int)book.noise_psd.min_val[i], (int)book.noise_psd.max_val[i]);
        }
        return true;
    }
    case NpPageSwitch: {
        page_init(p, idx, kind, book.neighbor_ok ? NpResultPass : NpResultInfo, "Switch Info");
        if(book.neighbor_ok) {
            page_add(p, "%s\n", neighbor_proto_name(&book.neighbor));
            if(book.neighbor.sys_name[0]) page_add(p, "Switch: %s\n", book.neighbor.sys_name);
            if(book.neighbor.port_id[0]) page_add(p, "Port: %s\n", book.neighbor.port_id);
            if(book.neighbor.vlan) page_add(p, "VLAN: %u\n", book.neighbor.vlan);
        } else {
            page_add(p, "No LLDP/CDP heard.\n");
        }
        if(book.login) page_add(p, "Login: 802.1X\n");
        return true;
    }
    case NpPageNetwork: {
        NpResult nr = book.ip_ok && (!(plan_mask & NP_TEST_PING) || book.ping_ok) && book.dns_state <= NpDnsNoName ?
                          NpResultPass : NpResultFail;
        page_init(p, idx, kind, nr, "Network");
        if(book.vlan) page_add(p, "VLAN: %u, tagged\n", book.vlan);
        if(book.ip_ok) {
            char a[20], g[20], r[16];
            nuts_fmt_ip(a, sizeof(a), book.ip);
            nuts_fmt_ip(g, sizeof(g), book.gw);
            page_add(p, "IP: %s\nGW: %s\n", a, g);
            if(plan_mask & NP_TEST_PING) {
                if(book.ping_ok) {
                    nuts_fmt_rtt(r, sizeof(r), book.ping_rtt_us);
                    page_add(p, "GW ping: %s\n", r);
                } else {
                    page_add(p, "GW ping: no reply\n");
                }
            }
            if(book.dns_state) {
                page_add(p, "DNS: %s", np_dns_text(book.dns_state));
                if(book.dns_state != NpDnsNoAnswer) {
                    nuts_fmt_rtt(r, sizeof(r), book.dns_rtt_us);
                    page_add(p, ", %s", r);
                }
                page_add(p, "\n");
            }
        } else {
            page_add(p, "%s\n", book.ip_error);
        }
        return true;
    }
    case NpPageSfp: {
        page_init(p, idx, kind, NpResultInfo, "SFP Module");
        page_add(p, "%s %s\n", inst.sfp.vendor, inst.sfp.part);
        page_add(p, "Chip: %s\n", book.caps.chipset);
        char sp[40];
        nuts_phy_speeds_str(book.caps.supported_speeds, sp, sizeof(sp));
        page_add(p, "Speeds: %s\n", sp);
        if(book.dom_ok) {
            page_add(p, "Temp: %d.%d C  Vcc: %u.%02u V%s\n", book.dom.temp_c_x10 / 10,
                     (book.dom.temp_c_x10 < 0 ? -book.dom.temp_c_x10 : book.dom.temp_c_x10) % 10,
                     book.dom.vcc_mv / 1000u, (book.dom.vcc_mv % 1000u) / 10u,
                     inst.sfp.hidden_dom ? " (hidden)" : "");
            if(!inst.sfp.copper) {
                if(book.dom.tx_dbm_x10 != INT16_MIN && book.dom.rx_dbm_x10 != INT16_MIN) {
                    int tv = book.dom.tx_dbm_x10, rv = book.dom.rx_dbm_x10;
                    page_add(p, "TX: %s%d.%d  RX: %s%d.%d dBm\n", tv < 0 ? "-" : "",
                             (tv < 0 ? -tv : tv) / 10, (tv < 0 ? -tv : tv) % 10,
                             rv < 0 ? "-" : "", (rv < 0 ? -rv : rv) / 10,
                             (rv < 0 ? -rv : rv) % 10);
                } else if(book.dom.rx_dbm_x10 != INT16_MIN) {
                    int v = book.dom.rx_dbm_x10;
                    page_add(p, "RX: %s%d.%d dBm\n", v < 0 ? "-" : "", (v < 0 ? -v : v) / 10,
                             (v < 0 ? -v : v) % 10);
                } else if(book.dom.tx_dbm_x10 != INT16_MIN) {
                    int v = book.dom.tx_dbm_x10;
                    page_add(p, "TX: %s%d.%d dBm\n", v < 0 ? "-" : "", (v < 0 ? -v : v) / 10,
                             (v < 0 ? -v : v) % 10);
                }
            }
        }
        if(book.phy_st.die_temp_valid) {
            int t = book.phy_st.die_temp_c_x10;
            page_add(p, "PHY die: %s%d.%d C\n", t < 0 ? "-" : "", (t < 0 ? -t : t) / 10,
                     (t < 0 ? -t : t) % 10);
        }
        return true;
    }
    case NpPageSummary:
    default: {
        page_init(p, idx, NpPageSummary, book.overall, "Summary");
        if(book.link_up)
            page_add(p, "Link: %s\n", nuts_phy_speed_name(book.link_mbps));
        else
            page_add(p, inst_link_hidden() ? "Link: unknown\n" : "Link: none\n");
        page_add(p, "Far end: %s\n", far_end_str(book.far_end));
        for(int i = 0; book.tdr_ok && i < 4; i++) {
            const NpTdrPair* q = &book.tdr.pair[i];
            if(q->status != NpTdrOk && q->status != NpTdrUnknown)
                page_add(p, "Pair %c: %s %s\n", 'A' + i, tdr_status_str(q->status),
                         tdr_dist_str(q->distance_dm, false));
        }
        if(book.phy_st.downshift) page_add(p, "Downshifted\n");
        if(book.no_1g) page_add(p, "1G fails\n");
        if(book.ber_ran) page_add(p, "Bit errors: %lu\n", (unsigned long)book.ber_errors);
        if(book.loss_ran)
            page_add(p, "Packet loss: %lu of %lu\n", (unsigned long)(book.loss_tx - book.loss_rx),
                     (unsigned long)book.loss_tx);
        if(book.phy_st.swap_valid && book.phy_st.pair_swap != 3u) page_add(p, "Pairs crossed\n");
        if(book.phy_st.polarity_rev) page_add(p, "Polarity reversed\n");
        return true;
    }
    }
}

/* ---- public API --------------------------------------------------------- */

bool suite_module_ready(void) {
    return inst.module && (!inst.sfp.copper || (inst.sfp_probed && !inst.module_booting));
}

void suite_send_caps(void) {
    NpCaps c;
    nuts_phy_fill_caps(&inst.sfp, &inst.phy, hal_sfp_present(), hal_sfp_powered(), suite_module_ready(),
                       inst.phy_ok, &c);
    inst_send_all(NP_EVT_CAPS, &c, sizeof(c));
}

bool suite_send_page(uint8_t idx) {
    NpPage pg;
    if(!suite_render_page(idx, &pg)) return false;
    inst_send(NP_EVT_PAGE, &pg, sizeof(pg));
    return true;
}

const ResultBook* suite_book(void) {
    return &book;
}

void suite_optics_metrics(const SfpDom* dom, NpMetrics* m) {
    m->flags |= NP_METRIC_OPTICAL;
    m->negotiating = false; /* nothing here can tell */
    if(inst.sfp.bitrate_mbps > 2000u && !(m->flags & NP_METRIC_LINK_UP)) m->flags |= NP_METRIC_SLOWER;
    if(!dom) return;
    m->flags |= NP_METRIC_DOM;
    m->dom_tx_dbm_x10 = dom->tx_dbm_x10;
    m->dom_rx_dbm_x10 = dom->rx_dbm_x10;
    m->dom_rx_fair_x10 = inst.sfp.rx_fair_x10;
    m->dom_rx_poor_x10 = inst.sfp.rx_poor_x10;
    m->dom_temp_c_x10 = dom->temp_c_x10;
    m->dom_vcc_mv = dom->vcc_mv;
}

void suite_link_metrics(const NutsPhyStatus* st, NpMetrics* m) {
    memset(m, 0, sizeof(*m));
    if(st->link) m->flags |= NP_METRIC_LINK_UP;
    m->link_mbps = st->link ? st->speed : 0;
    m->full_duplex = st->full_duplex;
    m->negotiating = !st->link && !st->an_done;
    m->lp_adv = st->lp_valid ? (uint16_t)st->lp_adv : 0;
    m->supported = inst.phy_ok ? (uint16_t)inst.phy.supported : (uint16_t)NP_SPD_1000F;
    m->master = st->master;
    m->mdix = st->mdix;
    m->polarity_rev = st->polarity_rev;
    m->pair_map = st->swap_valid ? st->pair_swap & 3u : 0xFFu;
    if(st->active_len_valid) {
        m->flags |= NP_METRIC_ACTIVE_LEN;
        m->active_len_m = st->active_len_m < NP_LEN_CLASS ? (uint8_t)st->active_len_m : NP_LEN_CLASS - 1u;
    } else if(st->length_class >= 0) {
        m->flags |= NP_METRIC_ACTIVE_LEN;
        m->active_len_m = (uint8_t)(NP_LEN_CLASS + (uint8_t)st->length_class);
    }
    if(st->die_temp_valid) {
        m->flags |= NP_METRIC_DIE_TEMP;
        m->die_temp_c_x10 = st->die_temp_c_x10;
    }
    if(st->downshift || book.no_1g) m->flags |= NP_METRIC_DOWNSHIFT;
    if(inst.phy_ok && nuts_phy_slower(&inst.phy, st)) m->flags |= NP_METRIC_SLOWER;
    if(!st->link && inst_link_hidden()) {
        m->flags |= NP_METRIC_SLOWER; /* without a link: np_link_down() */
        m->negotiating = false;
    }
    if(inst.phy_ok && st->link && inst.data_mbps < 1000 && !(inst.phy.advertised & NP_SPD_1000F))
        m->flags |= NP_METRIC_BOARD_100M;
    if(st->snr_valid) m->flags |= NP_METRIC_SNR;
    if(st->snr_min_valid) m->flags |= NP_METRIC_MIN_SNR;
    if(st->abs_snr_valid) m->flags |= NP_METRIC_ABS_SNR;
    if(st->skew_valid || st->pairs_valid) m->flags |= NP_METRIC_SKEW;
    for(int i = 0; i < 4; i++) {
        m->snr_db_x10[i] = st->snr_db_x10[i];
        m->min_snr_db_x10[i] = st->snr_min_db_x10[i];
        m->abs_snr_db_x10[i] = st->abs_snr_db_x10[i];
        m->skew_x10[i] = st->skew_valid ? st->skew_x10_ns[i] : (int16_t)(st->skew_ns[i] * 10);
    }
    /* multi-gig PHYs count from pair A, with a sign: count from the earliest pair, so that
     * the largest value is the skew between the extremes, as the standards limit it */
    int16_t first = m->skew_x10[0];
    for(int i = 1; i < 4; i++)
        if(m->skew_x10[i] < first) first = m->skew_x10[i];
    for(int i = 0; i < 4; i++) m->skew_x10[i] = (int16_t)(m->skew_x10[i] - first);
}

size_t suite_xtalk_text(const NpXtalk* x, char* dst, size_t cap) {
    int n = snprintf(dst, cap, "dBm  A-B A-C A-D B-C B-D C-D\n");
    for(int f = 0; f < x->freqs && n > 0 && (size_t)n < cap; f++) {
        n += snprintf(dst + n, cap - (size_t)n, "%3uM", x->mhz[f]);
        for(int i = 0; i < 6 && (size_t)n < cap; i++)
            n += snprintf(dst + n, cap - (size_t)n, " %3d", x->dbm[i][f]);
        if((size_t)n < cap) n += snprintf(dst + n, cap - (size_t)n, "\n");
    }
    return n < 0 ? 0 : (size_t)n < cap ? (size_t)n : cap - 1u;
}

UsStatus suite_dns(const uint8_t server[4], uint8_t answer[4], uint8_t* state, uint32_t* rtt_us) {
    uint8_t rcode = 0;
    *rtt_us = 0;
    UsStatus st = us_dns_check(&inst.us, server, NP_DNS_NAME, answer, &rcode, rtt_us, 2000u);
    *state = st == UsStopped    ? NpDnsNone :
             st == UsBadReply   ? NpDnsError :
             st != UsOk         ? NpDnsNoAnswer :
             rcode == 0         ? NpDnsOk :
             rcode == 3         ? NpDnsNoName :
                                  NpDnsError;
    return st;
}

void suite_switch_info(const Neighbor* n, uint16_t waited_s, NpSwitch* s) {
    memset(s, 0, sizeof(*s));
    s->waited_s = waited_s;
    s->login = inst.port_login;
    if(!n) return;
    s->proto = n->both ? 3 : n->proto == NeighborProtoLldp ? 1 : 2;
    s->vlan = n->vlan;
    s->voice_vlan = n->voice_vlan;
    s->has_poe = n->has_poe;
    s->poe_on = n->poe_enabled || n->poe_available_mw; /* power may be set aside for a port that is off */
    s->poe_class = n->poe_class;
    s->poe_dw = n->poe_allocated_dw ? n->poe_allocated_dw : (uint16_t)(n->poe_available_mw / 100u);
    memcpy(s->mac, n->src_mac, 6);
    if(n->has_mgmt_ip) memcpy(s->mgmt_ip, n->mgmt_ip, 4);
    snprintf(s->name, sizeof(s->name), "%.31s", n->sys_name[0] ? n->sys_name : n->chassis);
    snprintf(s->port, sizeof(s->port), "%.31s", n->port_id);
    char a[40], b[40]; /* "GigabitEthernet1/0/24" is no label for Gi1/0/24 */
    np_port_short(a, sizeof(a), n->port_desc);
    np_port_short(b, sizeof(b), n->port_id);
    if(strcmp(a, b) != 0) snprintf(s->descr, sizeof(s->descr), "%.31s", n->port_desc);
    snprintf(s->platform, sizeof(s->platform), "%.39s", n->platform);
    snprintf(s->vlan_name, sizeof(s->vlan_name), "%.15s", n->vlan_name);
    const char* mau = n->has_macphy ? neighbor_mau_str(n->mau_type) : NULL;
    if(mau) snprintf(s->speed, sizeof(s->speed), "%.17s", mau);
}

/* Everything measured, as the single tests send it: the screens draw both the same way. */
static void send_results(void) {
    if(book.ber_none && !book.ber_ran) {
        NpBer b;
        memset(&b, 0, sizeof(b));
        b.done = 1;
        b.mbps = book.link_mbps;
        inst_send(NP_EVT_BER, &b, sizeof(b));
    }
    if(book.ber_ran) {
        NpBer b;
        memset(&b, 0, sizeof(b));
        b.done = 1;
        b.mbps = book.link_mbps;
        b.elapsed_s = b.total_s = book.ber_secs;
        b.errors = book.ber_errors;
        b.snr_valid = book.phy_st.snr_valid;
        memcpy(b.snr_db_x10, book.phy_st.snr_db_x10, sizeof(b.snr_db_x10));
        if(book.ldpc_ran && book.ldpc.good_frames) {
            b.ldpc_avg_x1000 = book.ldpc.avg_iter_x1000;
            for(int i = 1; i < 8; i++)
                b.ldpc_ppm[i < 4 ? i - 1 : 3] +=
                    (uint32_t)((uint64_t)book.ldpc.iter[i] * 1000000u / book.ldpc.good_frames);
        }
        inst_send(NP_EVT_BER, &b, sizeof(b));
    }
    if(book.loss_ran) {
        NpLoss l;
        memset(&l, 0, sizeof(l));
        l.done = 1;
        l.mbps = book.loss_mbps;
        l.sent = book.loss_tx;
        l.back = book.loss_rx;
        l.lost_out = book.loss_tx > book.loss_far_rx ? book.loss_tx - book.loss_far_rx : 0;
        l.lost_back = book.loss_tx - book.loss_rx - (l.lost_out < book.loss_tx - book.loss_rx ? l.lost_out : book.loss_tx - book.loss_rx);
        l.err_here = -1;
        l.err_far = (int32_t)book.loss_far_err;
        inst_send(NP_EVT_LOSS, &l, sizeof(l));
    }
    if(book.bert_ran) inst_send(NP_EVT_BERT, &book.bert, sizeof(book.bert));
    if(book.xtalk_ok) inst_send(NP_EVT_XTALK, &book.xtalk, sizeof(book.xtalk));
    if(book.noise_psd_ok) inst_send(NP_EVT_NOISE, &book.noise, sizeof(book.noise));
    if(book.far_end == FarEndSwitch) {
        NpSwitch sw;
        suite_switch_info(book.neighbor_ok ? &book.neighbor : NULL, 2, &sw);
        sw.login = book.login;
        inst_send(NP_EVT_SWITCH, &sw, sizeof(sw));
        NpNet n;
        memset(&n, 0, sizeof(n));
        n.done = 1;
        n.ok = book.ip_ok;
        n.is_static = inst.cfg.static_ip;
        memcpy(n.ip, book.ip, 4);
        memcpy(n.mask, book.mask, 4);
        memcpy(n.gw, book.gw, 4);
        memcpy(n.dns[0], book.dns, 4);
        n.lease_s = inst.us.cfg.lease_s;
        if(book.plan_mask & NP_TEST_PING) n.gw_rtt_us = book.ping_ok ? book.ping_rtt_us : UINT32_MAX;
        n.vlan = book.vlan;
        n.login = book.login;
        n.dns_state = book.dns_state;
        n.dns_rtt_us = book.dns_rtt_us;
        if(!n.ok) memcpy(n.error, book.ip_error, sizeof(n.error));
        inst_send(NP_EVT_NET, &n, sizeof(n));
    }
}

static void suite_run_internal(bool deep) {
    const char* hdr = deep ? "LLM Dump" : "Run All";
    memset(&book, 0, sizeof(book));
    book.deep_run = deep;
    book.phy_st.mdix = -1;
    book.phy_st.master = -1;
    book.phy_st.length_class = -1;

    /* 1. Identify module & chipset */
    suite_step("SFP Module");
    if(!inst_module_open(hdr, false)) {
        suite_send_caps();
        inst.result = NpResultFail;
        return;
    }
    nuts_phy_fill_caps(&inst.sfp, &inst.phy, true, hal_sfp_powered(), inst.module, inst.phy_ok,
                       &book.caps);
    inst_send_all(NP_EVT_CAPS, &book.caps, sizeof(book.caps));

    if(inst.sfp.has_dom) book.dom_ok = sfp_read_dom(&book.dom);
    if(inst.phy_ok && (book.caps.caps & NP_CAP_DIE_TEMP)) {
        int16_t t = 0;
        if(nuts_phy_die_temp(&inst.phy, &t)) {
            book.phy_st.die_temp_valid = true;
            book.phy_st.die_temp_c_x10 = t;
        }
    }
    if(deep && inst.phy_ok && inst.phy.kind == NutsPhyAqr) {
        AqrFwInfo fw;
        if(aqr_fw_info(&inst.phy, &fw)) {
            book.aqr_fw_ok = true;
            book.aqr_fw_id = fw.fw_id;
            book.aqr_fw_build = fw.fw_build;
            snprintf(book.aqr_fw_str, sizeof(book.aqr_fw_str), "%.47s", fw.ver_str);
            if(fw.die_temp_valid && !book.phy_st.die_temp_valid) {
                book.phy_st.die_temp_valid = true;
                book.phy_st.die_temp_c_x10 = fw.die_temp_x10;
            }
        }
    }

    uint32_t plan = deep ? book.caps.allowed_tests
                         : ((inst.cfg.run_all_mask ? inst.cfg.run_all_mask : book.caps.default_run_all) &
                            book.caps.allowed_tests);
    uint32_t speeds = (inst.cfg.speed_mask ? inst.cfg.speed_mask : NP_SPD_ALL) &
                      book.caps.supported_speeds;
    if(!speeds) speeds = book.caps.supported_speeds;
    uint16_t ber_secs = inst.cfg.ber_seconds ? inst.cfg.ber_seconds : 2u;

    /* 2. Phase A: Bring up <=1G bridge-compatible link once (for peer discovery + L2/L3) */
    bool can_bridge = (book.caps.caps & (NP_CAP_HOST_SGMII | NP_CAP_LINK_OPTICAL)) != 0 &&
                      inst.bridge_ok && inst.mac_ok;
    bool got_1g = false;
    if(can_bridge) {
        suite_step("Link");
        got_1g = suite_bringup_link(speeds & NP_SPD_UPTO_1G, true, inst_fast_optics() ? 5000u : 10000u);
    }

    if(!got_1g && can_bridge && inst.stop) {
        /* stopped before the link had its time: that says nothing about the cable */
    } else if(!got_1g && can_bridge) {
        /* No link came up: open/broken cable -> skip all L2/L3 and run TDR immediately! */
        book.far_end = FarEndNone;
        if(plan & NP_TEST_TDR) suite_run_tdr(deep);
    } else if(got_1g) {
        /* Link is up at <=1G: detect Nuts remote peer vs switch on this single link-up.
         * 2500 ms accommodates a far-end multi-gig peer stepping down from 10G to 1G SGMII,
         * while returning immediately (<50 ms) once RflHere arrives; LLDP/CDP frames seen
         * during this probe are already captured so switch runs pay no extra wait. */
        suite_step("Far End");
        if(suite_probe_peer(2500u)) {
            book.far_end = FarEndNutsPeer;
            inst.peer_synced = true;
            if(plan & NP_TEST_LOSS) {
                suite_step("Packet Loss");
                suite_run_loss_burst(64u);
            }
            /* Phase 3: Coordinated wire-speed 10G/multi-gig BERT if both boards have AQR113C */
            bool can_dual_bert = (plan & NP_TEST_BERT_10G) != 0 &&
                                 (book.caps.caps & NP_CAP_PKTGEN) != 0 &&
                                 book.peer_ctrl_ver >= 2u &&
                                 (book.peer_caps & NP_CAP_PKTGEN) != 0;
            uint16_t saved_mbps = 0;
            NutsPhyStatus saved_st;
            bool relink_ok = true;
            if(can_dual_bert && inst_yield()) {
                suite_step("10G BERT");
                AqrLdpcStats bldpc;
                memset(&bldpc, 0, sizeof(bldpc));
                if(peer_ctrl_run_bert(book.peer_mac, book.peer_session, 1u, (uint16_t)speeds,
                                      ber_secs, &book.bert, &bldpc, NULL)) {
                    book.bert_ran = true;
                    book.bert.done = 1;
                    book.link_flaps++;
                    book.link_mbps = book.bert.mbps;
                    (void)nuts_phy_status(&inst.phy, &book.phy_st);
                    if(bldpc.good_frames > 0) {
                        book.ldpc = bldpc;
                        book.ldpc_ran = true;
                        book.ber_ran = true;
                        book.ber_secs = ber_secs;
                        book.ber_errors = bldpc.uncorr + bldpc.crc8;
                    }
                }
                /* back to 1G, for the far end's counts; what the book says of the link stays */
                saved_mbps = book.link_mbps;
                saved_st = book.phy_st;
                relink_ok = suite_bringup_link(speeds & (book.no_1g ? NP_SPD_UPTO_100 : NP_SPD_UPTO_1G), true, 10000u) && suite_probe_peer(5000u);
                if(relink_ok && book.bert_ran)
                    (void)peer_ctrl_bert_far(book.peer_mac, book.peer_session, 1u, &book.bert);
            }
            /* Deep Dump bonus: 2-board Insertion Loss (S21) & FEXT/ELFEXT RF tone sweep! */
            bool can_dual_rf = deep && (book.caps.caps & NP_CAP_RF_TONE) != 0 &&
                               book.peer_ctrl_ver >= 1u && (book.peer_caps & NP_CAP_RF_TONE) != 0;
            if(can_dual_rf && relink_ok && inst_yield()) {
                suite_step("Insertion Loss");
                /* slots shorter than this are over before the far end's tone is up */
                book.dual_sweep_ran = peer_ctrl_run_il_fext(book.peer_mac, book.peer_session, 10u, 1u, 1u, 2u,
                                                            10u, 40u, 7u, 1000u, &book.dual_sweep);
            }
            if(saved_mbps) {
                book.link_mbps = saved_mbps;
                book.phy_st = saved_st;
            }
        } else {
            book.far_end = FarEndSwitch;
            if(plan & NP_TEST_NEIGHBOR) {
                suite_step("Switch Info");
                uint32_t t0 = hal_ms();
                uint32_t wait = deep ? 2000u : 1000u;
                while(!inst.neighbor_valid && hal_ms() - t0 < wait) {
                    inst_net_drain(8);
                    if(!inst_sleep(50)) break;
                }
                if(inst.neighbor_valid) {
                    book.neighbor_ok = true;
                    book.neighbor = inst.neighbor;
                }
            }
            if((plan & NP_TEST_IP) && inst_yield()) {
                UStack* us = &inst.us;
                bool want_static = inst.cfg.static_ip != 0;
                UsStatus dhcp = UsOk;
                book.vlan = us->vlan;
                if(want_static) {
                    us_set_static(us, inst.cfg.ip, inst.cfg.mask, inst.cfg.gw, inst.cfg.dns);
                    suite_step("IP Config");
                    /* an address of our own needs the port only for the ping */
                    book.ip_ok = !(plan & (NP_TEST_PING | NP_TEST_DNS)) || inst_port_wait("IP Config");
                } else {
                    suite_step("IP Config");
                    dhcp = inst_dhcp("IP Config", 4000u, NULL);
                    book.ip_ok = dhcp == UsOk;
                }
                if(!book.ip_ok && dhcp != UsStopped) {
                    (void)inst_port_login();
                    snprintf(book.ip_error, sizeof(book.ip_error), "%s", inst_net_error(dhcp));
                }
                if(inst.neighbor_valid) { /* more may have come meanwhile */
                    book.neighbor_ok = true;
                    book.neighbor = inst.neighbor;
                }
                if(book.ip_ok) {
                    memcpy(book.ip, us->cfg.ip, 4);
                    memcpy(book.mask, us->cfg.mask, 4);
                    memcpy(book.gw, us->cfg.gw, 4);
                    memcpy(book.dns, us->cfg.dns, 4);
                    if((plan & NP_TEST_PING) && inst_yield()) {
                        suite_step("Ping");
                        uint32_t rtt_us = 0;
                        uint8_t ttl = 0;
                        if(us_ping(us, book.gw, 1, 32, 1500u, &rtt_us, &ttl) == UsOk) {
                            book.ping_ok = true;
                            book.ping_rtt_us = rtt_us;
                        } else if(!inst.stop) {
                            (void)inst_port_login();
                        }
                    }
                    if((plan & NP_TEST_DNS) && book.dns[0] && inst_yield()) {
                        suite_step("DNS");
                        uint8_t answer[4];
                        (void)suite_dns(book.dns, answer, &book.dns_state, &book.dns_rtt_us);
                    }
                }
            }
        }

        book.login = inst.port_login; /* the next link-up forgets it */

        /* 3. Phase B: Single step-up to multi-gig (>1G) if both ends support it
         * (skipped if 2-board wire BERT already stepped up and tested multi-gig!) */
        uint32_t mg_speeds = speeds & ~(uint32_t)NP_SPD_UPTO_1G;
        bool partner_mg = !book.phy_st.lp_valid || (book.phy_st.lp_adv & mg_speeds) != 0;
        if(!book.bert_ran && inst.phy_ok && mg_speeds && partner_mg && inst_yield()) {
            suite_step("Multi-gig Link");
            suite_bringup_link(speeds, false, 12000u);
        }

        /* Active-link BER check at the highest achieved speed */
        if(!book.ber_ran && (plan & NP_TEST_BER) && book.link_up && inst_yield())
            suite_run_ber(ber_secs);

        /* 4. Phase C: TDR + optional single-ended RF NEXT / Noise PSD (always run in Deep Dump!) */
        if((plan & NP_TEST_TDR) && !book.tdr_ran && inst_yield() &&
           (deep || (inst.cfg.tdr_always & NP_CFG_TDR_ALWAYS) || link_slow() ||
            book.ber_errors > 0)) {
            suite_run_tdr(deep);
        }
        if(!book.xtalk_ok && (plan & NP_TEST_RF_SWEEP) && (book.caps.caps & NP_CAP_RF_TONE) &&
           inst_yield()) {
            suite_step("Crosstalk");
            inst_link_gone();
            book.xtalk_ok = aqr_next_scan(&inst.phy, suite_mhz, 3, &book.xtalk, NULL);
        }
        if(!book.noise_psd_ok && (plan & NP_TEST_NOISE_PSD) && (book.caps.caps & NP_CAP_NOISE_PSD) &&
           inst_yield()) {
            suite_step("Noise");
            inst_link_gone();
            book.noise_psd_ok = aqr_noise_psd(&inst.phy, false, &book.noise_psd, &book.noise, NULL);
        }
    } else if(inst.phy_ok) {
        /* Bridge unavailable or non-SGMII multi-gig module: PHY-only link + BER + TDR.
         * 14 s headroom lets BCM84891L down-negotiate to a 1G-only partner (~11 s) while
         * returning immediately as soon as fast 10G links train (~3-4 s). */
        suite_step("Link");
        if(suite_bringup_link(speeds, false, 14000u)) {
            book.far_end = FarEndSwitch;
            if(plan & NP_TEST_BER) suite_run_ber(ber_secs);
            /* Refresh PHY status after BER settles so BCM84891L reports converged DSP SNR. */
            if(inst_yield()) {
                NutsPhyStatus fresh;
                memset(&fresh, 0, sizeof(fresh));
                if(nuts_phy_status(&inst.phy, &fresh) && fresh.link) book.phy_st = fresh;
            }
            if((plan & NP_TEST_TDR) &&
               (deep || (inst.cfg.tdr_always & NP_CFG_TDR_ALWAYS) || link_slow() ||
                book.ber_errors > 0))
                suite_run_tdr(deep);
        } else {
            book.far_end = FarEndNone;
            if(plan & NP_TEST_TDR) suite_run_tdr(deep);
        }
    }

    inst.peer_synced = false;

    /* Re-read optical DOM & LOS pin after the laser has been active through link/tests
     * so TX power reflects live emission rather than standby TX_DISABLE. */
    if(book.caps.flags & NP_CAPS_FLAG_OPTICAL) {
        book.optical_los = hal_sfp_los();
    }
    if(inst.sfp.has_dom) {
        SfpDom fresh;
        if(sfp_read_dom(&fresh)) {
            book.dom = fresh;
            book.dom_ok = true;
        }
    }

    if(inst.stop && !book.link_up) {
        rep_say("%s\nStopped", hdr);
        return;
    }

    /* 5. Build & emit structured metrics + paginated ResultBook */
    build_page_index(plan);

    {
        NpMetrics m;
        suite_link_metrics(&book.phy_st, &m);
        m.flags &= (uint16_t)~NP_METRIC_LINK_UP;
        if(book.link_up) m.flags = (uint16_t)((m.flags | NP_METRIC_LINK_UP) & ~(inst_link_hidden() ? NP_METRIC_SLOWER : 0u));
        if(book.caps.flags & NP_CAPS_FLAG_OPTICAL) suite_optics_metrics(book.dom_ok ? &book.dom : NULL, &m);
        m.link_mbps = book.link_mbps;
        m.negotiating = false; /* the run is over */
        m.far_end = (uint8_t)book.far_end;
        if(book.ber_ran) {
            m.flags |= NP_METRIC_BER;
            m.ber_errors = book.ber_errors;
        }
        if(book.ldpc_ran && book.ldpc.good_frames > 0) {
            m.flags |= NP_METRIC_LDPC;
            m.ldpc_avg_x1000 = book.ldpc.avg_iter_x1000;
            m.ldpc_uncorr = book.ldpc.uncorr + book.ldpc.crc8;
            for(int i = 0; i < 8; i++) {
                uint32_t pct = (uint32_t)((book.ldpc.iter[i] * 100ull + book.ldpc.good_frames / 2ull) /
                                          book.ldpc.good_frames);
                m.ldpc_pct[i] = pct > 100u ? 100u : (uint8_t)pct;
            }
        }
        if(book.loss_ran) {
            m.flags |= NP_METRIC_LOSS;
            m.loss_tx = book.loss_tx;
            m.loss_rx = book.loss_rx;
        }
        if(book.bert_ran) {
            m.flags |= NP_METRIC_BERT;
            m.bert_mbps = book.bert.mbps;
            m.bert_err = np_bert_bad(&book.bert);
        }
        inst_send(NP_EVT_METRICS, &m, sizeof(m));
        send_results();
    }

    if(!deep) {
        rep_reset();
        for(uint8_t i = 0; i < book.page_count; i++) {
            NpPage pg;
            if(suite_render_page(i, &pg)) {
                inst_send(NP_EVT_PAGE, &pg, sizeof(pg));
                rep_add("[%u/%u %s]\n%s", i + 1u, book.page_count, pg.title, pg.body);
            }
        }
        rep_send();
    } else {
        for(uint8_t i = 0; i < book.page_count; i++) {
            NpPage pg;
            if(suite_render_page(i, &pg)) inst_send(NP_EVT_PAGE, &pg, sizeof(pg));
        }
        rep_say("LLM Dump\nDone");
    }
    inst.result = book.overall;
}

void suite_run_all(void) {
    suite_run_internal(false);
}

void suite_run_deep(void) {
    suite_run_internal(true);
}

/* ---- Plaintext LLM diagnostic prompt exporter (zero static RAM) --------- */

static void llm_emitf(SuiteEmitFn emit, void* ctx, const char* fmt, ...)
    __attribute__((format(printf, 3, 4)));
static void llm_emitf(SuiteEmitFn emit, void* ctx, const char* fmt, ...) {
    char b[224];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    if(n > 0) emit(b, (size_t)n < sizeof(b) ? (size_t)n : sizeof(b) - 1u, ctx);
}

static void llm_emits(SuiteEmitFn emit, void* ctx, const char* s) {
    emit(s, strlen(s), ctx);
}

static void fmt_x10(char* dst, size_t cap, int32_t v, bool plus) {
    int32_t a = v < 0 ? -v : v;
    snprintf(dst, cap, "%s%ld.%ld", v < 0 ? "-" : (plus ? "+" : ""), (long)(a / 10), (long)(a % 10));
}

static void fmt_x2(char* dst, size_t cap, int32_t v) {
    int32_t a = v < 0 ? -v : v;
    snprintf(dst, cap, "%s%ld.%d", v < 0 ? "-" : "+", (long)(a / 2), (int)((a & 1) * 5));
}

bool suite_emit_llm_prompt(SuiteEmitFn emit, void* ctx) {
    if(!emit || !book.page_count) return false;
    static const char* const pnames[4] = {"A(1,2)", "B(3,6)", "C(4,5)", "D(7,8)"};
    static const char* const len_cls[5] = {"<50m", "50-80m", "80-110m", "110-140m", ">140m"};
    char s0[16], s1[16], s2[16], s3[16];
    char sp[48];

    llm_emits(emit, ctx,
              "=== BEGIN NUTS LLM DIAGNOSTIC PROMPT ===\r\n");
    if(inst.supply_dip)
        llm_emits(emit, ctx,
                  "WARNING: the tester's supply dipped and its module restarted during this\r\n"
                  "run. \"NOT RUN\", failed or zero results below come from that, not the cable.\r\n\r\n");
    llm_emits(emit, ctx,
              "Please analyze a network cable (or link) tested with a Nuts Rev C SFP+ tester\r\n"
              "using the complete raw diagnostic data below. Identify the most likely physical\r\n"
              "or link-layer root cause(s) (e.g. healthy Cat6/6A, split pairs, transposed/miswired\r\n"
              "termination, inline coupler or splice, kink/crush, untwisted near-end plug,\r\n"
              "legacy Cat5/5e pushed to 10G, broken conductor, external EMI, or weak optics),\r\n"
              "cite the specific numbers supporting your conclusion, and give concrete next steps.\r\n"
              "\r\n"
              "[Tester & Measurement Context]\r\n"
              "- Nuts Rev C uses a 1G host bridge (YT8531SH) for L2/L3 & 0x88B5 peer control and\r\n"
              "  switches multi-gig copper PHYs (e.g. AQR113C) to direct line mode for >1G PHY,\r\n"
              "  LDPC, and wire-speed BERT tests; host SerDes bypass above 1G is normal.\r\n"
              "- AQR113C SNR Margin is dB ABOVE the 10GBASE-T receiver threshold (healthy Cat6/6A\r\n"
              "  >= +3.0 dB; marginal 0..+2.0 dB; < 0 dB failing). Min SNR is worst-case margin.\r\n"
              "  Abs SNR is raw receiver SNR (typically 22-30 dB on healthy 10G links).\r\n"
              "- LDPC Iter1..8 is the 10GBASE-T FEC iteration histogram: healthy links decode\r\n"
              "  >90% of codewords in Iter1 with 0 uncorr & 0 CRC-8; elevated Iter2+ signals\r\n"
              "  degrading margin, crosstalk, or Cat5e HF rolloff before packet loss occurs.\r\n"
              "- 200 MSPS TDR trace values are signed normalized reflections (-127..+127) at\r\n"
              "  step_m per bin (bins < ~2.5 m include near-end launch/magnetics; positive = open\r\n"
              "  or high-Z, negative = short or low-Z). When a far-end PHY/switch is still\r\n"
              "  attached, far-end transformer magnetics appear as a termination/low-Z signature.\r\n"
              "- 4x4 TD-NEXT measures time-domain crosstalk (raw ADC counts) from TX pair to RX\r\n"
              "  pair, each combination once (near_rms = near RJ45 plug zone; body_rms = cable body; elevated body/peak\r\n"
              "  indicates split pairs; elevated near_rms only indicates untwisted near plug).\r\n"
              "- 6-Pair RF NEXT measures single-ended CW tone coupling in dBm at 10/100/250 MHz\r\n"
              "  (less negative = stronger crosstalk; healthy 10 MHz NEXT is ~ -45..-60 dBm,\r\n"
              "  split/miswired pairs jump to >= -25 dBm).\r\n"
              "- Wideband Noise PSD is 4-pair RX ADC RMS (raw counts) with TX off (healthy open\r\n"
              "  cable is ~5-40; >=150 indicates external EMI, or partner link pulses if attached).\r\n"
              "- 2-Board IL/FEXT sweeps CW tones from a far-end Nuts peer (Thru dBm = insertion\r\n"
              "  loss; FEXT dBm = far-end crosstalk; ELFEXT = Thru - FEXT in dB).\r\n"
              "- Any section marked NOT RUN was unsupported or skipped, not a failure.\r\n"
              "\r\n");

    /* [Hardware & Test Setup] */
    llm_emitf(emit, ctx, "[Hardware & Test Setup]\r\n");
    llm_emitf(emit, ctx, "Firmware: Nuts Rev C fw %s | Capture mode: %s\r\n",
              NUTS_FW_VERSION, book.deep_run ? "LLM Deep Dump (all supported tests)" : "Run All");
    llm_emitf(emit, ctx, "SFP Module: vendor=\"%s\" part=\"%s\" rev=\"%s\" serial=\"%s\"\r\n",
              inst.sfp.vendor[0] ? inst.sfp.vendor : "-",
              inst.sfp.part[0] ? inst.sfp.part : "-",
              inst.sfp.rev[0] ? inst.sfp.rev : "-",
              inst.sfp.serial[0] ? inst.sfp.serial : "-");
    llm_emitf(emit, ctx, "SFP Type: %s | Nominal bitrate: %u Mbps | DOM: %s | PHY chipset: %s\r\n",
              inst.sfp.copper ? "Copper" : "Optical", (unsigned)inst.sfp.bitrate_mbps,
              inst.sfp.has_dom ? (inst.sfp.hidden_dom ? "yes (hidden A2h)" : "yes") : "no",
              book.caps.chipset[0] ? book.caps.chipset : "none");
    if(book.aqr_fw_ok) {
        llm_emitf(emit, ctx, "AQR113C FW: id=0x%04X build=0x%04X str=\"%s\"\r\n",
                  (unsigned)book.aqr_fw_id, (unsigned)book.aqr_fw_build,
                  book.aqr_fw_str[0] ? book.aqr_fw_str : "-");
    }
    nuts_phy_speeds_str(book.caps.supported_speeds, sp, sizeof(sp));
    llm_emitf(emit, ctx, "Supported speeds: %s | Caps: 0x%08lX | NVP: %u%% | Link flaps: %u\r\n",
              sp[0] ? sp : "-", (unsigned long)book.caps.caps,
              (unsigned)(inst.cfg.nvp_pct ? inst.cfg.nvp_pct : 66u), (unsigned)book.link_flaps);
    llm_emitf(emit, ctx, "Far end detected: %s", far_end_str(book.far_end));
    if(book.far_end == FarEndNutsPeer) {
        nuts_phy_speeds_str(book.peer_speeds, sp, sizeof(sp));
        llm_emitf(emit, ctx, " (peer MAC %02X:%02X:%02X:%02X:%02X:%02X, ctrl_v%u, speeds=%s, caps=0x%08lX)",
                  book.peer_mac[0], book.peer_mac[1], book.peer_mac[2],
                  book.peer_mac[3], book.peer_mac[4], book.peer_mac[5],
                  (unsigned)book.peer_ctrl_ver, sp[0] ? sp : "-", (unsigned long)book.peer_caps);
    }
    llm_emits(emit, ctx, "\r\n\r\n");

    /* [Link & PHY Diagnostics] */
    llm_emits(emit, ctx, "[Link & PHY Diagnostics]\r\n");
    if(book.link_up) {
        llm_emitf(emit, ctx, "Link: UP | Speed: %s (%u Mbps) | Duplex: %s | Downshift: %s\r\n",
                  nuts_phy_speed_name(book.link_mbps), (unsigned)book.link_mbps,
                  book.phy_st.full_duplex ? "Full" : "Half",
                  book.no_1g ? "YES (1G failed with the far end there; tests up to 1G ran at 100M)" :
                  book.phy_st.downshift ? "YES (failed higher speed)" : "no");
    } else {
        llm_emits(emit, ctx, inst_link_hidden() ?
                  "Link: UNKNOWN (this module does not expose its link state; not a fault)\r\n" :
                  "Link: DOWN (no link established)\r\n");
    }
    if(book.phy_st.lp_valid) {
        nuts_phy_speeds_str(book.phy_st.lp_adv, sp, sizeof(sp));
        llm_emitf(emit, ctx, "Link Partner Advertised: %s\r\n", sp[0] ? sp : "-");
    }
    if(book.phy_st.mdix >= 0 || book.phy_st.master >= 0) {
        llm_emitf(emit, ctx, "MDI/MDI-X: %s | Master/Slave: %s\r\n",
                  book.phy_st.mdix >= 0 ? (book.phy_st.mdix ? "MDI-X" : "MDI") : "n/a",
                  book.phy_st.master >= 0 ? (book.phy_st.master ? "Master" : "Slave") : "n/a");
    }
    if(book.phy_st.active_len_valid || book.phy_st.length_class >= 0 || book.phy_st.die_temp_valid) {
        llm_emits(emit, ctx, "PHY Est:");
        if(book.phy_st.active_len_valid)
            llm_emitf(emit, ctx, " active_len=%um", (unsigned)book.phy_st.active_len_m);
        if(book.phy_st.length_class >= 0 && book.phy_st.length_class < 5)
            llm_emitf(emit, ctx, " len_class=%s", len_cls[book.phy_st.length_class]);
        if(book.phy_st.die_temp_valid) {
            fmt_x10(s0, sizeof(s0), book.phy_st.die_temp_c_x10, false);
            llm_emitf(emit, ctx, " die_temp=%sC", s0);
        }
        llm_emits(emit, ctx, "\r\n");
    }
    if(book.phy_st.snr_valid) {
        fmt_x10(s0, sizeof(s0), book.phy_st.snr_db_x10[0], true);
        fmt_x10(s1, sizeof(s1), book.phy_st.snr_db_x10[1], true);
        fmt_x10(s2, sizeof(s2), book.phy_st.snr_db_x10[2], true);
        fmt_x10(s3, sizeof(s3), book.phy_st.snr_db_x10[3], true);
        llm_emitf(emit, ctx, "SNR Margin (dB): A=%s B=%s C=%s D=%s\r\n", s0, s1, s2, s3);
    }
    if(book.phy_st.snr_min_valid) {
        fmt_x10(s0, sizeof(s0), book.phy_st.snr_min_db_x10[0], true);
        fmt_x10(s1, sizeof(s1), book.phy_st.snr_min_db_x10[1], true);
        fmt_x10(s2, sizeof(s2), book.phy_st.snr_min_db_x10[2], true);
        fmt_x10(s3, sizeof(s3), book.phy_st.snr_min_db_x10[3], true);
        llm_emitf(emit, ctx, "Min SNR Margin (dB): A=%s B=%s C=%s D=%s\r\n", s0, s1, s2, s3);
    }
    if(book.phy_st.abs_snr_valid) {
        fmt_x10(s0, sizeof(s0), book.phy_st.abs_snr_db_x10[0], false);
        fmt_x10(s1, sizeof(s1), book.phy_st.abs_snr_db_x10[1], false);
        fmt_x10(s2, sizeof(s2), book.phy_st.abs_snr_db_x10[2], false);
        fmt_x10(s3, sizeof(s3), book.phy_st.abs_snr_db_x10[3], false);
        llm_emitf(emit, ctx, "Absolute SNR (dB): A=%s B=%s C=%s D=%s\r\n", s0, s1, s2, s3);
    }
    if(book.phy_st.skew_valid) {
        fmt_x10(s0, sizeof(s0), book.phy_st.skew_x10_ns[0], true);
        fmt_x10(s1, sizeof(s1), book.phy_st.skew_x10_ns[1], true);
        fmt_x10(s2, sizeof(s2), book.phy_st.skew_x10_ns[2], true);
        fmt_x10(s3, sizeof(s3), book.phy_st.skew_x10_ns[3], true);
        llm_emitf(emit, ctx, "Pair Skew (ns): A=%s B=%s C=%s D=%s\r\n", s0, s1, s2, s3);
    } else if(book.phy_st.pairs_valid) {
        llm_emitf(emit, ctx, "Pair Skew (ns): A=%u B=%u C=%u D=%u\r\n",
                  (unsigned)book.phy_st.skew_ns[0], (unsigned)book.phy_st.skew_ns[1],
                  (unsigned)book.phy_st.skew_ns[2], (unsigned)book.phy_st.skew_ns[3]);
    }
    if(book.phy_st.pairs_valid || book.phy_st.polarity_rev || book.phy_st.swap_cd) {
        llm_emitf(emit, ctx, "Polarity reversed mask: 0x%X (bit0=A..bit3=D) | Pairs C/D swapped: %s\r\n",
                  (unsigned)book.phy_st.polarity_rev,
                  !book.phy_st.swap_valid ? "unknown" : book.phy_st.swap_cd ? "YES" : "no");
    }
    llm_emits(emit, ctx, "\r\n");

    /* [BER, LDPC & Wire-Speed Traffic] */
    llm_emits(emit, ctx, "[BER, LDPC & Wire-Speed Traffic]\r\n");
    if(book.ldpc_ran && book.ldpc.good_frames > 0) {
        const AqrLdpcStats* l = &book.ldpc;
        llm_emitf(emit, ctx, "LDPC (%us, %ums): good_cw=%lu avg_iter=%u.%03u iter2+=%u.%u%% uncorr=%lu crc8=%lu\r\n",
                  (unsigned)book.ber_secs, (unsigned)l->window_ms, (unsigned long)l->good_frames,
                  (unsigned)(l->avg_iter_x1000 / 1000u), (unsigned)(l->avg_iter_x1000 % 1000u),
                  (unsigned)(l->iter2_pct_x10 / 10u), (unsigned)(l->iter2_pct_x10 % 10u),
                  (unsigned long)l->uncorr, (unsigned long)l->crc8);
        llm_emitf(emit, ctx, "LDPC Iter1..4: %lu, %lu, %lu, %lu\r\n",
                  (unsigned long)l->iter[0], (unsigned long)l->iter[1],
                  (unsigned long)l->iter[2], (unsigned long)l->iter[3]);
        llm_emitf(emit, ctx, "LDPC Iter5..8: %lu, %lu, %lu, %lu\r\n",
                  (unsigned long)l->iter[4], (unsigned long)l->iter[5],
                  (unsigned long)l->iter[6], (unsigned long)l->iter[7]);
        llm_emitf(emit, ctx, "10G PCS Frames: tx_good=%lu tx_err=%lu rx_good=%lu rx_err=%lu\r\n",
                  (unsigned long)l->tx_good, (unsigned long)l->tx_err,
                  (unsigned long)l->rx_good, (unsigned long)l->rx_err);
    } else if(book.ber_ran) {
        llm_emitf(emit, ctx, "PHY BER (%us @ %s): symbol_errors=%lu\r\n",
                  (unsigned)book.ber_secs, nuts_phy_speed_name(book.link_mbps),
                  (unsigned long)book.ber_errors);
    } else if(book.ber_none) {
        llm_emitf(emit, ctx, "BER/LDPC: NOT AVAILABLE (this PHY has no bit error counter at %s)\r\n",
                  nuts_phy_speed_name(book.link_mbps));
    } else {
        llm_emits(emit, ctx, "BER/LDPC: NOT RUN\r\n");
    }
    if(book.bert_ran) {
        const NpBert* b = &book.bert;
        llm_emitf(emit, ctx, "2-Board Wire BERT (%s, %lums, both boards sending at once): here_to_far: sent=%lu bad=%lu | far_to_here: sent=%lu bad=%lu | broken LDPC frames=%lu%s\r\n",
                  nuts_phy_speed_name(b->mbps), (unsigned long)b->ms,
                  (unsigned long)b->sent, (unsigned long)b->bad_out,
                  (unsigned long)b->sent_back, (unsigned long)b->bad_back,
                  (unsigned long)b->ldpc_uncorr, b->far_ok ? "" : " (far end's counts missing: here_to_far unknown)");
    } else {
        llm_emits(emit, ctx, "2-Board Wire BERT: NOT RUN\r\n");
    }
    if(book.loss_ran) {
        llm_emitf(emit, ctx, "Peer Loss Burst (%s): tx=%lu rx_echo=%lu far_rx=%lu far_err=%lu\r\n",
                  nuts_phy_speed_name(book.loss_mbps), (unsigned long)book.loss_tx, (unsigned long)book.loss_rx,
                  (unsigned long)book.loss_far_rx, (unsigned long)book.loss_far_err);
    } else {
        llm_emits(emit, ctx, "Peer Loss Burst: NOT RUN\r\n");
    }
    llm_emits(emit, ctx, "\r\n");

    /* [2-Board Insertion Loss & FEXT] */
    llm_emits(emit, ctx, "[2-Board Insertion Loss (S21) & FEXT/ELFEXT]\r\n");
    if(book.dual_sweep_ran && book.dual_sweep.count > 0) {
        const PeerDualSweep* sw = &book.dual_sweep;
        llm_emitf(emit, ctx, "Config: Peer TX Pair %c -> Local Thru Pair %c / FEXT Pair %c (%u freqs)\r\n",
                  'A' + (sw->tx_pair & 3u), 'A' + (sw->rx_pair & 3u),
                  'A' + (sw->fext_pair & 3u), (unsigned)sw->count);
        for(uint8_t i = 0; i < sw->count; i++) {
            const PeerDualPoint* q = &sw->pts[i];
            fmt_x2(s0, sizeof(s0), q->thru_dbm_x2);
            fmt_x2(s1, sizeof(s1), q->fext_dbm_x2);
            fmt_x2(s2, sizeof(s2), q->elfext_db_x2);
            llm_emitf(emit, ctx, "  %3u MHz: Thru=%s dBm  FEXT=%s dBm  ELFEXT=%s dB\r\n",
                      (unsigned)q->mhz, s0, s1, s2);
        }
    } else {
        llm_emits(emit, ctx, "2-Board IL/FEXT Sweep: NOT RUN\r\n");
    }
    llm_emits(emit, ctx, "\r\n");

    /* [TDR & 200 MSPS Waveforms] */
    llm_emits(emit, ctx, "[TDR & 200 MSPS Reflection Waveforms]\r\n");
    if(book.tdr_ran && book.tdr_ok) {
        llm_emitf(emit, ctx, "TDR Info: \"%s\" | Far end attached during TDR: %s\r\n",
                  book.tdr.msg[0] ? book.tdr.msg : "-",
                  book.far_end == FarEndNone ? "no (open/unlinked)" : "YES (magnetics present)");
        for(int i = 0; i < 4; i++) {
            const NpTdrPair* p = &book.tdr.pair[i];
            llm_emitf(emit, ctx, "  Pair %s: status=%s dist=%s raw_amp=%d\r\n",
                      pnames[i], tdr_status_str(p->status), tdr_dist_str(p->distance_dm, false),
                      (int)p->amplitude);
        }
        if(book.tdr.trace_len > 0 && book.tdr.trace_step_dm > 0) {
            llm_emitf(emit, ctx, "200 MSPS Waveform: %u bins, step=%u.%um/bin (span 0..%u.%um)\r\n",
                      (unsigned)book.tdr.trace_len,
                      (unsigned)(book.tdr.trace_step_dm / 10u), (unsigned)(book.tdr.trace_step_dm % 10u),
                      (unsigned)(((uint32_t)book.tdr.trace_len * book.tdr.trace_step_dm) / 10u),
                      (unsigned)(((uint32_t)book.tdr.trace_len * book.tdr.trace_step_dm) % 10u));
            for(int p = 0; p < 4; p++) {
                llm_emitf(emit, ctx, "  Trace %c:", 'A' + p);
                for(uint8_t k = 0; k < book.tdr.trace_len; k++) {
                    llm_emitf(emit, ctx, "%s%d", k ? "," : " ", (int)book.tdr.trace[p][k]);
                }
                llm_emits(emit, ctx, "\r\n");
            }
        }
    } else {
        llm_emits(emit, ctx, "TDR: NOT RUN\r\n");
    }
    llm_emits(emit, ctx, "\r\n");

    /* [4x4 TD-NEXT, 6-Pair RF NEXT & Noise PSD] */
    llm_emits(emit, ctx, "[4x4 Time-Domain Crosstalk (TD-NEXT)]\r\n");
    if(book.tdr_xtalk_ok) {
        const AqrTdrXtalk* x = &book.tdr_xtalk;
        llm_emitf(emit, ctx, "Worst off-diag pair %c->%c: peak=%lu near_rms=%u body_rms=%u\r\n",
                  'A' + (x->worst_tx & 3u), 'A' + (x->worst_rx & 3u),
                  (unsigned long)x->worst_peak, (unsigned)x->worst_near_rms, (unsigned)x->worst_body_rms);
        llm_emitf(emit, ctx, "Pair B->C (3,6 -> 4,5): peak=%lu near_rms=%u body_rms=%u\r\n",
                  (unsigned long)x->bc_peak, (unsigned)x->bc_near_rms, (unsigned)x->bc_body_rms);
    } else {
        llm_emits(emit, ctx, "TD-NEXT: NOT RUN\r\n");
    }

    llm_emits(emit, ctx, "\r\n[6-Pair RF Crosstalk Sweep (NEXT)]\r\n");
    if(book.xtalk_ok) {
        llm_emits(emit, ctx, "dBm by pair combination:\r\n");
        for(int i = 0; i < 6; i++) {
            llm_emitf(emit, ctx, "%s:", np_xtalk_pair((uint8_t)i));
            for(int f = 0; f < book.xtalk.freqs; f++)
                llm_emitf(emit, ctx, " %uM=%d", book.xtalk.mhz[f], book.xtalk.dbm[i][f]);
            llm_emits(emit, ctx, "\r\n");
        }
    } else {
        llm_emits(emit, ctx, "RF NEXT: NOT RUN\r\n");
    }

    llm_emits(emit, ctx, "\r\n[Wideband ADC Noise Floor / EMI (PSD)]\r\n");
    if(book.noise_psd_ok) {
        const AqrNoisePsd* n = &book.noise_psd;
        llm_emitf(emit, ctx, "Mode: TX %s | Far end attached: %s\r\n",
                  n->tx_on ? "ON" : "OFF",
                  book.far_end == FarEndNone ? "no" : "YES (partner link pulses may elevate RMS)");
        for(int i = 0; i < 4; i++) {
            fmt_x10(s0, sizeof(s0), n->mean_x10[i], true);
            fmt_x10(s1, sizeof(s1), n->rms_x10[i], false);
            llm_emitf(emit, ctx, "  Pair %s: rms=%s mean=%s min=%d max=%d (n=%u)\r\n",
                      pnames[i], s1, s0, (int)n->min_val[i], (int)n->max_val[i], (unsigned)n->samples[i]);
        }
    } else {
        llm_emits(emit, ctx, "Noise PSD: NOT RUN\r\n");
    }
    llm_emits(emit, ctx, "\r\n");

    /* [Optical DOM] */
    if(book.dom_ok) {
        bool optical = (book.caps.flags & NP_CAPS_FLAG_OPTICAL) != 0;
        llm_emits(emit, ctx, optical ? "[Optical / SFP DOM]\r\n" : "[SFP DOM]\r\n");
        fmt_x10(s0, sizeof(s0), book.dom.temp_c_x10, false);
        llm_emitf(emit, ctx, "Temp: %s C | Vcc: %u.%03u V", s0, (unsigned)(book.dom.vcc_mv / 1000u),
                  (unsigned)(book.dom.vcc_mv % 1000u));
        if(optical) { /* copper modules fill the rest with made-up values */
            llm_emitf(emit, ctx, " | TX Bias: %u.%02u mA\r\n", (unsigned)(book.dom.tx_bias_ua / 1000u),
                      (unsigned)((book.dom.tx_bias_ua % 1000u) / 10u));
            if(book.dom.tx_dbm_x10 > -30000) {
                fmt_x10(s0, sizeof(s0), book.dom.tx_dbm_x10, true);
                llm_emitf(emit, ctx, "TX Power: %s dBm", s0);
            } else {
                llm_emits(emit, ctx, "TX Power: no light");
            }
            if(book.dom.rx_dbm_x10 > -30000) {
                fmt_x10(s1, sizeof(s1), book.dom.rx_dbm_x10, true);
                llm_emitf(emit, ctx, " | RX Power: %s dBm\r\n", s1);
            } else {
                llm_emits(emit, ctx, " | RX Power: no light\r\n");
            }
            fmt_x10(s0, sizeof(s0), inst.sfp.rx_fair_x10, true);
            fmt_x10(s1, sizeof(s1), inst.sfp.rx_poor_x10, true);
            llm_emitf(emit, ctx, "RX limits (module, or IEEE 802.3 if stricter): low below %s dBm, too low below %s dBm\r\n", s0, s1);
        } else {
            llm_emits(emit, ctx, "\r\n");
        }
        llm_emits(emit, ctx, "\r\n");
    } else if(book.caps.flags & NP_CAPS_FLAG_OPTICAL) {
        llm_emits(emit, ctx, "[Optical / SFP DOM]\r\n");
        llm_emitf(emit, ctx, "DOM: not supported | Optical Signal (LOS pin): %s\r\n\r\n",
                  book.optical_los ? "LOST (dark fiber)" : "present");
    }

    /* [L2/L3 Switch & Network] */
    if(book.neighbor_ok || book.ip_ok || book.ip_error[0]) {
        llm_emits(emit, ctx, "[L2/L3 Switch & Network]\r\n");
        if(book.neighbor_ok) {
            const Neighbor* nb = &book.neighbor;
            llm_emitf(emit, ctx, "Neighbor (%s): sys=\"%s\" port=\"%s\" vlan=%u voice_vlan=%u\r\n",
                      neighbor_proto_name(nb),
                      nb->sys_name[0] ? nb->sys_name : "-",
                      nb->port_id[0] ? nb->port_id : "-",
                      (unsigned)nb->vlan, (unsigned)nb->voice_vlan);
            if(nb->platform[0]) llm_emitf(emit, ctx, "Platform: %s\r\n", nb->platform);
            if(nb->has_poe) {
                llm_emitf(emit, ctx, "PoE: pse=%d enabled=%d type=%u class=%u alloc=%u.%uW\r\n",
                          nb->poe_pse ? 1 : 0, nb->poe_enabled ? 1 : 0,
                          (unsigned)nb->poe_type, (unsigned)nb->poe_class,
                          (unsigned)(nb->poe_allocated_dw / 10u), (unsigned)(nb->poe_allocated_dw % 10u));
            }
        }
        if(book.ip_ok) {
            llm_emitf(emit, ctx, "IP: %u.%u.%u.%u mask %u.%u.%u.%u gw %u.%u.%u.%u dns %u.%u.%u.%u\r\n",
                      book.ip[0], book.ip[1], book.ip[2], book.ip[3],
                      book.mask[0], book.mask[1], book.mask[2], book.mask[3],
                      book.gw[0], book.gw[1], book.gw[2], book.gw[3],
                      book.dns[0], book.dns[1], book.dns[2], book.dns[3]);
            if(book.ping_ok) {
                llm_emitf(emit, ctx, "Gateway Ping: OK rtt=%lu.%03lums\r\n",
                          (unsigned long)(book.ping_rtt_us / 1000u),
                          (unsigned long)(book.ping_rtt_us % 1000u));
            }
            if(book.dns_state)
                llm_emitf(emit, ctx, "DNS lookup (%s): %s, %lu us\r\n", NP_DNS_NAME, np_dns_text(book.dns_state),
                          (unsigned long)book.dns_rtt_us);
        } else {
            llm_emitf(emit, ctx, "IP: none (%s)\r\n", book.ip_error);
        }
        if(book.vlan) llm_emitf(emit, ctx, "Tests ran in tagged VLAN %u\r\n", book.vlan);
        if(book.login) llm_emits(emit, ctx, "The switch port asks for an 802.1X login\r\n");
        llm_emits(emit, ctx, "\r\n");
    }

    llm_emits(emit, ctx, "=== END NUTS LLM DIAGNOSTIC PROMPT ===\r\n");
    return true;
}
