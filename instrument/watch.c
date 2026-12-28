#include "watch.h"
#include "aqr_diag.h"
#include "inst.h"
#include "../nuts/proto/nuts_fmt.h"
#include "../nuts/proto/nuts_results.h"

#include <string.h>

#define BURST_S  5u /* errors within this time of the last ones are the same event */
#define SETTLE_MS 1000u /* a receiver that just trained: its counters say nothing yet */

static uint32_t fill_s; /* seconds in the newest step of the log */

static uint8_t log_sum(uint8_t a, uint8_t b) {
    uint32_t e = (a & 0x7Fu) + (uint32_t)(b & 0x7Fu);
    return (uint8_t)(((a | b) & NP_WATCH_DOWN) | (e > 127u ? 127u : e));
}

static int8_t snr_low(int8_t a, int8_t b) {
    return a == NP_WATCH_NO_SNR ? b : b == NP_WATCH_NO_SNR || a < b ? a : b;
}

void watch_log(NpWatch* w, uint32_t errors, bool down, int8_t snr) {
    uint8_t e = (uint8_t)((errors > 127u ? 127u : errors) | (down ? NP_WATCH_DOWN : 0u));
    if(!w->log_n) {
        w->step_s = 1;
        fill_s = 1; /* so that the first second opens the first step */
    }
    if(fill_s >= w->step_s) {
        if(w->log_n == NP_LOG_N) {
            for(int i = 0; i < NP_LOG_N / 2; i++) {
                w->log[i] = log_sum(w->log[2 * i], w->log[2 * i + 1]);
                w->snr_log[i] = snr_low(w->snr_log[2 * i], w->snr_log[2 * i + 1]);
            }
            w->log_n = NP_LOG_N / 2;
            w->step_s *= 2u;
        }
        w->log[w->log_n] = e;
        w->snr_log[w->log_n++] = snr;
        fill_s = 1;
        return;
    }
    fill_s++;
    w->log[w->log_n - 1u] = log_sum(w->log[w->log_n - 1u], e);
    w->snr_log[w->log_n - 1u] = snr_low(w->snr_log[w->log_n - 1u], snr);
}

void watch_event(NpWatch* w, uint8_t kind, uint32_t n) {
    if(w->ev_n == NP_WATCH_EVENTS) memmove(w->ev, w->ev + 1, sizeof(w->ev) - sizeof(w->ev[0]));
    else w->ev_n++;
    w->ev[w->ev_n - 1u].kind = kind;
    w->ev[w->ev_n - 1u].at_s = w->elapsed_s;
    w->ev[w->ev_n - 1u].n = n;
    if(w->ev_total < UINT16_MAX) w->ev_total++;
}

static void say(const NpWatch* w) {
    char b[40];
    rep_reset();
    np_duration(b, sizeof(b), w->elapsed_s);
    rep_add("Watch  %s\n", b);
    rep_add("Link: %s\n", w->up ? np_speed_name(w->mbps) : "down");
    rep_add("Drops: %lu\n", (unsigned long)w->drops);
    if(w->counts) rep_add("Errors: %lu\n", (unsigned long)w->errors);
    for(uint8_t i = 0; i < w->ev_n; i++) {
        char t[16];
        np_duration(t, sizeof(t), w->ev[i].at_s);
        np_watch_text(b, sizeof(b), w, i);
        rep_add("%s  %s\n", t, b);
    }
    rep_send_text();
}

/* false: the module does not say (its controller is busy, or it is restarting) */
static bool look(bool phy, bool* up, uint16_t* mbps) {
    *up = false;
    *mbps = 0;
    if(phy) return nuts_phy_link_quick(&inst.phy, up, mbps);
    *up = bridge_link(mbps, NULL) && *mbps;
    return true;
}

static bool open_link(uint32_t* adv, bool* phy) {
    if(!inst_module_open("Watch", false)) return false;
    *phy = inst.phy_ok;
    if(!*phy) return inst_service_link("Watch");
    *adv = inst.cfg.ber_speeds & inst.phy.supported;
    if(!*adv) *adv = inst.phy.supported;
    return inst_phy_advertise(*adv);
}

void watch_run(void) {
    static NpWatch w;
    memset(&w, 0, sizeof(w));
    inst.result = NpResultFail;
    uint32_t adv = 0;
    bool phy = false, up = false;
    uint16_t mbps = 0;
    if(!open_link(&adv, &phy)) return;

    for(uint32_t t0 = hal_ms(); !(look(phy, &up, &mbps) && up && mbps);) {
        uint32_t s = (hal_ms() - t0) / 1000u;
        if(s >= 25u) {
            inst_say_no_link("Watch");
            return;
        }
        rep_say("Watch\nWaiting for link... %lu s", (unsigned long)s);
        if(!inst_sleep(250)) return;
    }

    uint32_t t0 = hal_ms(), up_ms = t0, down_ms = 0, closed_ds = 0, last_err_s = 0, said_s = 0;
    uint16_t said_ev = 0;
    bool sec_down = false, margin = false, clean = false;
    w.up = 1;
    w.mbps = mbps;
    while(!w.done) {
        if(!inst_sleep(100)) w.done = 1;
        uint32_t now = hal_ms(), s = (now - t0) / 1000u;
        bool tick = s != w.elapsed_s;
        w.elapsed_s = s;

        if(!hal_sfp_present()) {
            watch_event(&w, NpWatchModule, 0);
            w.up = 0;
            w.done = 1;
        } else if(look(phy, &up, &mbps)) {
            up = up && mbps;
            if(!up && w.up) {
                w.up = 0;
                w.drops++;
                down_ms = now;
                watch_event(&w, NpWatchDown, UINT32_MAX);
                if(inst_supply_restart()) {
                    watch_event(&w, NpWatchSupply, 0);
                    if(!open_link(&adv, &phy) && inst.stop) w.done = 1;
                }
            } else if(up && !w.up) {
                uint32_t ds = (now - down_ms) / 100u;
                closed_ds += ds;
                for(int i = w.ev_n - 1; i >= 0; i--) {
                    if(w.ev[i].kind != NpWatchDown) continue;
                    if(w.ev[i].n == UINT32_MAX) w.ev[i].n = ds;
                    break;
                }
                w.up = 1;
                up_ms = now;
                clean = false;
            }
            if(up && mbps != w.mbps) {
                watch_event(&w, NpWatchSpeed, mbps);
                w.mbps = mbps;
                w.counts = 0;
            }
            inst.ext_mbps = up ? mbps : 0;
            inst.serdes_bypass = phy && up && mbps > 1000u;
        }
        if(!w.up) sec_down = true;
        w.down_ds = closed_ds + (w.up ? 0u : (now - down_ms) / 100u);
        if(!tick && !w.done) continue;

        uint32_t e = 0;
        int8_t snr = NP_WATCH_NO_SNR;
        w.snr_valid = 0;
        if(phy && w.up) {
            NutsPhyStatus st;
            if(nuts_phy_status(&inst.phy, &st) && st.link) {
                if(nuts_phy_read_errors(&inst.phy, &st, &e)) w.counts = 1;
                AqrLdpcStats l; /* the same events by another count; both clear when read */
                if((inst.phy.caps & NP_CAP_LDPC_HIST) && mbps >= 2500u && aqr_ldpc_read(&inst.phy, &l) &&
                   l.uncorr + l.crc8 > e)
                    e = l.uncorr + l.crc8;
                if(now - up_ms < SETTLE_MS || !clean) { /* what training left in the counters */
                    e = 0;
                    clean = now - up_ms >= SETTLE_MS;
                } else if(st.snr_valid) {
                    int16_t low = st.snr_db_x10[0];
                    for(int i = 1; i < 4; i++)
                        if(st.snr_db_x10[i] < low) low = st.snr_db_x10[i];
                    if(!margin || low < w.snr_min_x10) w.snr_min_x10 = low;
                    margin = true;
                    w.snr_x10 = low;
                    w.snr_valid = 1;
                    snr = (int8_t)(low > 127 ? 127 : low < -127 ? -127 : low);
                }
                if(st.die_temp_valid) {
                    if(!w.temp_valid || st.die_temp_c_x10 > w.temp_max_x10) w.temp_max_x10 = st.die_temp_c_x10;
                    w.temp_x10 = st.die_temp_c_x10;
                    w.temp_valid = 1;
                }
            }
        }
        if(e) {
            w.errors += e;
            w.error_s++;
            if(w.ev_n && w.ev[w.ev_n - 1u].kind == NpWatchErrors && s - last_err_s <= BURST_S) w.ev[w.ev_n - 1u].n += e;
            else watch_event(&w, NpWatchErrors, e);
            last_err_s = s;
        }
        if(tick) watch_log(&w, e, sec_down, snr);
        sec_down = false;
        inst_send(NP_EVT_WATCH, &w, sizeof(w));
        if(w.done || w.ev_total != said_ev || s - said_s >= 10u) {
            said_ev = w.ev_total;
            said_s = s;
            say(&w);
        }
    }
    if(w.drops) inst_link_state(false);
    inst_link_state(w.up != 0);
    if(!w.drops && !w.errors && hal_sfp_present()) inst.result = NpResultPass;
}
