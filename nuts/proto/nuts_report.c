#include "nuts_report.h"
#include "nuts_fmt.h"
#include "nuts_options.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static void put(const NpReport* o, const char* s) {
    o->emit(s, strlen(s), o->ctx);
}

void np_report_line(const NpReport* o, const char* name, const char* value) {
    char b[20];
    if(!value[0]) return;
    snprintf(b, sizeof(b), "  %-15.15s ", name);
    put(o, b);
    put(o, value);
    put(o, "\n");
}

static void line(const NpReport* o, const char* name, const char* fmt, ...) __attribute__((format(printf, 3, 4)));
static void line(const NpReport* o, const char* name, const char* fmt, ...) {
    char b[80];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    np_report_line(o, name, b);
}

static void ip_line(const NpReport* o, const char* name, const uint8_t ip[4]) {
    char b[16];
    if(!ip[0]) return;
    nuts_fmt_ip(b, sizeof(b), ip);
    np_report_line(o, name, b);
}

static void rtt_line(const NpReport* o, const char* name, uint32_t us) {
    char b[16];
    nuts_fmt_rtt(b, sizeof(b), us);
    np_report_line(o, name, b);
}

static void count_line(const NpReport* o, const char* name, uint32_t n) {
    char b[16];
    np_report_line(o, name, nuts_fmt_count(b, sizeof(b), n));
}

static const char* tenths(char* b, size_t cap, int32_t v) {
    int32_t a = v < 0 ? -v : v;
    snprintf(b, cap, "%s%ld.%ld", v < 0 ? "-" : "", (long)(a / 10), (long)(a % 10));
    return b;
}

/* "A 3.1  B 4.0  C 3.8  D 3.5 dB" */
static void pairs_line(const NpReport* o, const char* name, const void* four, const char* unit) {
    char b[64], t[12];
    int16_t v[4]; /* the messages are packed */
    size_t n = 0;
    memcpy(v, four, sizeof(v));
    for(int i = 0; i < 4; i++) n += (size_t)snprintf(b + n, sizeof(b) - n, "%c %s  ", 'A' + i, tenths(t, sizeof(t), v[i]));
    snprintf(b + n - 1, sizeof(b) - n + 1, "%s", unit);
    np_report_line(o, name, b);
}

static void rep_link(const NpReport* o, const NpMetrics* m) {
    char b[48];
    if(!(m->flags & NP_METRIC_LINK_UP)) {
        np_report_line(o, "Speed", np_link_down(m));
        if(np_link_note(m)) np_report_line(o, "Note", np_link_note(m));
    } else {
        line(o, "Speed", "%s %s duplex%s", np_speed_name(m->link_mbps), m->full_duplex ? "full" : "HALF",
             m->master < 0 ? "" : m->master ? ", master" : ", slave");
        const char* note = np_link_note(m);
        if(note) np_report_line(o, "Note", note);
    }
    np_report_line(o, "Far end", np_far_end_name(m->far_end));
    np_speeds_text(b, sizeof(b), m->supported);
    np_report_line(o, "This end can", b);
    np_speeds_text(b, sizeof(b), m->lp_adv);
    if(m->lp_adv) np_report_line(o, "Far end offers", b);
    if(m->flags & NP_METRIC_ACTIVE_LEN) {
        np_fmt_cable_length(b, sizeof(b), m->active_len_m, o->feet);
        np_report_line(o, "Length", b);
    }
    if((m->pair_map != 0xFF || m->polarity_rev) && (m->flags & NP_METRIC_LINK_UP)) {
        static const char* const map[4] = {"BADC", "ABDC", "BACD", "ABCD"};
        bool known = m->pair_map != 0xFF; /* a 1G PHY does not see which pair is which */
        size_t n = (size_t)snprintf(b, sizeof(b), "%s%s", known ? map[m->pair_map & 3] : "",
                                    !m->polarity_rev ? "" : known ? ", swapped " : "swapped ");
        for(int i = 0; i < 4; i++)
            if(m->polarity_rev >> i & 1u) b[n++] = (char)('A' + i);
        b[n] = 0;
        np_report_line(o, "Wiring", b);
    }
    if(m->flags & NP_METRIC_SNR) pairs_line(o, "SNR margin", m->snr_db_x10, "dB");
    if(m->flags & NP_METRIC_ABS_SNR) pairs_line(o, "SNR", m->abs_snr_db_x10, "dB");
    if(m->flags & NP_METRIC_SKEW) pairs_line(o, "Skew", m->skew_x10, "ns");
    if(m->flags & NP_METRIC_DIE_TEMP) line(o, "PHY temperature", "%s C", tenths(b, 12, m->die_temp_c_x10));
    if(m->flags & NP_METRIC_DOM) {
        line(o, "Light sent", "%s%s", m->dom_tx_dbm_x10 == INT16_MIN ? "none" : tenths(b, 12, m->dom_tx_dbm_x10),
             m->dom_tx_dbm_x10 == INT16_MIN ? "" : " dBm");
        line(o, "Light received", "%s%s", m->dom_rx_dbm_x10 == INT16_MIN ? "none" : tenths(b, 12, m->dom_rx_dbm_x10),
             m->dom_rx_dbm_x10 == INT16_MIN ? "" : " dBm");
        if(m->dom_rx_fair_x10) line(o, "Light needed", "%s dBm", tenths(b, 12, m->dom_rx_fair_x10));
    }
}

static void rep_ber(const NpReport* o, const NpBer* r) {
    char b[16];
    np_report_line(o, "Speed", np_speed_name(r->mbps));
    if(!r->total_s) {
        np_report_line(o, "Bit errors", "not counted at this speed");
        return;
    }
    line(o, "Time", "%u s", r->elapsed_s);
    count_line(o, "Bit errors", r->errors);
    nuts_fmt_ber(b, sizeof(b), r->errors, (uint64_t)r->mbps * 1000000u * (r->elapsed_s ? r->elapsed_s : 1u));
    np_report_line(o, "Error rate", b);
    if(r->drops) count_line(o, "Link drops", r->drops);
    if(r->ldpc_avg_x1000)
        line(o, "Decoder passes", "%u.%03u a frame", r->ldpc_avg_x1000 / 1000u, r->ldpc_avg_x1000 % 1000u);
    if(r->snr_valid) pairs_line(o, "SNR margin", r->snr_db_x10, "dB");
}

static void rep_tdr(const NpReport* o, const NpTdr* t) {
    static const char* const pins[4] = {"Pair A (1,2)", "Pair B (3,6)", "Pair C (4,5)", "Pair D (7,8)"};
    if(!t->valid) {
        np_report_line(o, "Result", t->msg[0] ? t->msg : "none");
        return;
    }
    for(int i = 0; i < 4; i++) {
        char d[16] = "";
        if(t->pair[i].distance_dm) np_fmt_dist(d, sizeof(d), t->pair[i].distance_dm, o->feet);
        line(o, pins[i], "%s%s%s", np_tdr_name(t->pair[i].status), d[0] ? ", " : "", d);
    }
}

static void rep_loss(const NpReport* o, const NpLoss* r) {
    np_report_line(o, "Speed", np_speed_name(r->mbps));
    count_line(o, "Sent", r->sent);
    count_line(o, "Came back", r->back);
    count_line(o, "Lost way out", r->lost_out);
    count_line(o, "Lost way back", r->lost_back);
    count_line(o, "Corrupted", r->corrupted);
    if(r->rate_mbit) line(o, "Rate", "%lu Mbit/s", (unsigned long)r->rate_mbit);
    if(r->rtt_avg_us) rtt_line(o, "Round trip", r->rtt_avg_us);
    if(r->err_here >= 0) count_line(o, "Errors here", (uint32_t)r->err_here);
    if(r->err_far >= 0) count_line(o, "Errors far", (uint32_t)r->err_far);
    if(r->drops) count_line(o, "Link drops", r->drops);
}

static void rep_bert(const NpReport* o, const NpBert* r) {
    np_report_line(o, "Speed", np_speed_name(r->mbps));
    line(o, "Time", "%lu.%lu s", (unsigned long)(r->ms / 1000u), (unsigned long)(r->ms / 100u % 10u));
    if(r->far_ok) {
        count_line(o, "Way out", r->sent);
        count_line(o, "Bad way out", r->bad_out);
    } else {
        np_report_line(o, "Way out", "unknown");
    }
    count_line(o, "Way back", r->sent_back);
    count_line(o, "Bad way back", r->bad_back);
    if(r->ldpc_uncorr) count_line(o, "Broken LDPC", r->ldpc_uncorr);
    if(r->ldpc_avg_x1000)
        line(o, "Decoder passes", "%u.%03u a frame", r->ldpc_avg_x1000 / 1000u, r->ldpc_avg_x1000 % 1000u);
}

static void rep_xtalk(const NpReport* o, const NpXtalk* x) {
    char b[80];
    size_t n = 0;
    for(uint8_t f = 0; f < x->freqs && f < NP_XTALK_FREQS; f++)
        n += (size_t)snprintf(b + n, sizeof(b) - n, "%5u", x->mhz[f]);
    if(!n) {
        np_report_line(o, "Result", "none");
        return;
    }
    np_report_line(o, "MHz", b);
    for(uint8_t i = 0; i < 6; i++) {
        n = 0;
        for(uint8_t f = 0; f < x->freqs && f < NP_XTALK_FREQS; f++)
            n += (size_t)snprintf(b + n, sizeof(b) - n, "%5d", x->dbm[i][f]);
        snprintf(b + n, sizeof(b) - n, " dBm");
        np_report_line(o, np_xtalk_pair(i), b);
    }
}

static void rep_switch(const NpReport* o, const NpSwitch* s) {
    char b[48];
    if(!s->proto) np_report_line(o, "Announcement", "none heard");
    else np_report_line(o, "Heard by", s->proto == 3 ? "LLDP + CDP" : s->proto == 1 ? "LLDP" : "CDP");
    np_report_line(o, "Switch", s->name);
    np_report_line(o, "Port", s->port);
    np_report_line(o, "Label", s->descr);
    if(s->vlan) {
        np_vlan_text(b, sizeof(b), s->vlan, s->vlan_name);
        np_report_line(o, "VLAN", b);
    }
    if(s->voice_vlan) line(o, "Voice VLAN", "%u", s->voice_vlan);
    if(s->has_poe) {
        if(s->poe_on && s->poe_dw) line(o, "PoE", "%u.%u W", s->poe_dw / 10u, s->poe_dw % 10u);
        else np_report_line(o, "PoE", s->poe_on ? "On" : "Off");
    }
    np_report_line(o, "Model", s->platform);
    np_report_line(o, "Speed", s->speed);
    ip_line(o, "Address", s->mgmt_ip);
    if(s->proto)
        line(o, "MAC", "%02x:%02x:%02x:%02x:%02x:%02x", s->mac[0], s->mac[1], s->mac[2], s->mac[3], s->mac[4], s->mac[5]);
    if(s->login) np_report_line(o, "Login", "802.1X");
}

static void rep_net(const NpReport* o, const NpNet* n) {
    char b[16];
    if(n->vlan) line(o, "VLAN", "%u, tagged", n->vlan);
    if(n->ok) {
        nuts_fmt_ip(b, sizeof(b), n->ip);
        line(o, "Address", "%s/%u, %s", b, nuts_mask_to_prefix(n->mask), n->is_static ? "static" : "DHCP");
        ip_line(o, "Gateway", n->gw);
        if(n->gw_rtt_us == UINT32_MAX) np_report_line(o, "Gateway ping", np_gw_outside(n) ? "not in this network" : "no answer");
        else if(n->gw_rtt_us) rtt_line(o, "Gateway ping", n->gw_rtt_us);
        ip_line(o, "DNS", n->dns[0]);
        ip_line(o, "DNS 2", n->dns[1]);
        if(n->dns_state) {
            char t[16] = "";
            if(n->dns_state != NpDnsNoAnswer) nuts_fmt_rtt(t, sizeof(t), n->dns_rtt_us);
            line(o, "DNS lookup", "%s%s%s", np_dns_text(n->dns_state), t[0] ? ", " : "", t);
        }
        if(!n->is_static) {
            ip_line(o, "DHCP server", n->server);
            if(n->lease_s) {
                char t[20];
                np_duration(t, sizeof(t), n->lease_s);
                np_report_line(o, "Lease", t);
            }
            np_report_line(o, "Domain", n->domain);
        }
        if(n->conflict)
            line(o, "Also used by", "%02x:%02x:%02x:%02x:%02x:%02x", n->conflict_mac[0], n->conflict_mac[1],
                 n->conflict_mac[2], n->conflict_mac[3], n->conflict_mac[4], n->conflict_mac[5]);
        if(n->ext_state == 2) ip_line(o, "Public address", n->ext_ip);
        else if(n->ext_state == 3) np_report_line(o, "Public address", "no answer");
    } else {
        line(o, "Address", "none: %s", n->error[0] ? n->error : "?");
    }
    if(n->login) np_report_line(o, "Login", "802.1X");
}

static void rep_ping(const NpReport* o, const NpPing* r) {
    if(r->vlan) line(o, "VLAN", "%u, tagged", r->vlan);
    ip_line(o, "To", r->dst);
    count_line(o, "Sent", r->sent);
    count_line(o, "Lost", r->sent - r->received);
    if(!r->received) return;
    rtt_line(o, "Shortest", r->min_us);
    rtt_line(o, "Average", r->avg_us);
    rtt_line(o, "Longest", r->max_us);
    rtt_line(o, "Jitter", r->jitter_us);
    line(o, "TTL", "%u", r->ttl);
}

static void rep_dns(const NpReport* o, const NpDns* r) {
    if(r->vlan) line(o, "VLAN", "%u, tagged", r->vlan);
    np_report_line(o, "Name", NP_DNS_NAME);
    for(uint8_t i = 0; i < r->n && i < 2; i++) {
        char ip[16], t[16] = "", a[16] = "";
        nuts_fmt_ip(ip, sizeof(ip), r->row[i].ip);
        if(r->row[i].state != NpDnsNoAnswer) nuts_fmt_rtt(t, sizeof(t), r->row[i].rtt_us);
        if(r->row[i].state == NpDnsOk) nuts_fmt_ip(a, sizeof(a), r->row[i].answer);
        line(o, ip, "%s%s%s%s%s", np_dns_text(r->row[i].state), t[0] ? ", " : "", t, a[0] ? ", " : "", a);
    }
}

static void rep_talkers(const NpReport* o, const NpTalkers* r) {
    char b[16];
    np_duration(b, sizeof(b), r->elapsed_s);
    np_report_line(o, "Time", b);
    count_line(o, "Frames", r->frames);
    nuts_fmt_bytes(b, sizeof(b), r->bytes);
    np_report_line(o, "Bytes", b);
    line(o, "Kinds", "IPv4 %lu, IPv6 %lu, ARP %lu, STP %lu, LLDP/CDP %lu, other %lu", (unsigned long)r->ipv4,
         (unsigned long)r->ipv6, (unsigned long)r->arp, (unsigned long)r->stp, (unsigned long)r->lldp_cdp,
         (unsigned long)r->other);
    for(uint8_t i = 0; i < r->vlan_count && i < 6; i++) line(o, "VLAN tag", "%u", r->vlan[i]);
    for(uint8_t i = 0; i < r->rows && i < NP_TALKER_ROWS; i++) {
        char ip[16];
        nuts_fmt_ip(ip, sizeof(ip), r->row[i].ip);
        nuts_fmt_bytes(b, sizeof(b), r->row[i].bytes);
        np_report_line(o, ip, b);
    }
}

static void rep_watch(const NpReport* o, const NpWatch* w) {
    char b[40], t[24];
    np_duration(b, sizeof(b), w->elapsed_s);
    np_report_line(o, "Time", b);
    np_report_line(o, "Speed", np_speed_name(w->mbps));
    count_line(o, "Link drops", w->drops);
    if(w->drops) line(o, "Without link", "%lu.%lu s", (unsigned long)(w->down_ds / 10u), (unsigned long)(w->down_ds % 10u));
    if(w->counts || w->errors) line(o, "Bit errors", "%lu, in %lu s", (unsigned long)w->errors, (unsigned long)w->error_s);
    else np_report_line(o, "Bit errors", "not counted at this speed");
    bool snr = false;
    for(uint8_t i = 0; i < w->log_n && i < NP_LOG_N; i++) snr |= w->snr_log[i] != NP_WATCH_NO_SNR;
    if(snr) line(o, "Lowest margin", "%s dB", tenths(b, 12, w->snr_min_x10));
    if(w->temp_valid) line(o, "Hottest", "%s C", tenths(b, 12, w->temp_max_x10));
    if(w->ev_total > w->ev_n) line(o, "Events", "%u, the last %u:", w->ev_total, w->ev_n);
    for(uint8_t i = 0; i < w->ev_n && i < NP_WATCH_EVENTS; i++) {
        uint32_t at = w->ev[i].at_s;
        if(o->clock == UINT32_MAX) {
            np_duration(t, sizeof(t), at);
        } else { /* the time of day, and the day if it is a later one */
            uint32_t c = o->clock + at, day = c / 86400u;
            c %= 86400u;
            int n = snprintf(t, sizeof(t), "%02u:%02u:%02u", (unsigned)(c / 3600u), (unsigned)(c / 60u % 60u), (unsigned)(c % 60u));
            if(day) snprintf(t + n, sizeof(t) - (size_t)n, " +%u d", (unsigned)day);
        }
        np_watch_text(b, sizeof(b), w, i);
        np_report_line(o, t, b);
    }
}

bool np_next_name(char* s, size_t cap) {
    size_t n = strlen(s), i = n;
    while(i && s[i - 1u] >= '0' && s[i - 1u] <= '9') i--;
    if(i == n) {
        if(n + 3u > cap) return false;
        memcpy(s + n, " 2", 3);
        return true;
    }
    size_t k = n;
    while(k > i && s[k - 1u] == '9') s[--k] = '0';
    if(k > i) {
        s[k - 1u]++;
        return true;
    }
    if(n + 2u > cap) return false; /* all nines: a digit more */
    memmove(s + i + 1u, s + i, n - i + 1u);
    s[i] = '1';
    return true;
}

void np_report_head(
    const NpReport* o, const char* name, const char* when, uint8_t task, uint8_t result, const NpCaps* caps, const char* fw) {
    if(name) {
        put(o, name);
        put(o, "\n\n");
    }
    line(o, "Test", "%s%s", np_task_name(task),
         result == NpResultPass ? ", PASS" : result == NpResultFail ? ", FAIL" : result == NpResultStopped ? ", stopped" : "");
    if(when) np_report_line(o, "Date", when);
    if(caps && caps->part[0]) line(o, "Module", "%.16s (%.19s)", caps->part, caps->chipset);
    line(o, "Tester", "nuts %s", fw);
}

void np_report_view(const NpReport* o, const NpResults* r, uint8_t view, const char* title, const char* text) {
    put(o, "\n");
    put(o, title);
    put(o, "\n");
    if(view != NpViewText && !(r->have >> view & 1u)) view = NpViewText;
    switch(view) {
    case NpViewLink: rep_link(o, &r->link); break;
    case NpViewBer: rep_ber(o, &r->ber); break;
    case NpViewTdr: rep_tdr(o, &r->tdr); break;
    case NpViewLoss: rep_loss(o, &r->loss); break;
    case NpViewBert: rep_bert(o, &r->bert); break;
    case NpViewXtalk: rep_xtalk(o, &r->xtalk); break;
    case NpViewNoise: {
        int16_t v[4];
        memcpy(v, r->noise.rms_x10, sizeof(v));
        pairs_line(o, "RMS", v, "");
        break;
    }
    case NpViewSwitch: rep_switch(o, &r->sw); break;
    case NpViewNet: rep_net(o, &r->net); break;
    case NpViewPing: rep_ping(o, &r->ping); break;
    case NpViewTalkers: rep_talkers(o, &r->talk); break;
    case NpViewDns: rep_dns(o, &r->dns); break;
    case NpViewWatch: rep_watch(o, &r->watch); break;
    default:
        for(const char* p = text; p && *p;) {
            const char* e = strchr(p, '\n');
            size_t n = e ? (size_t)(e - p) : strlen(p);
            put(o, "  ");
            o->emit(p, n, o->ctx);
            put(o, "\n");
            p += n + (e ? 1u : 0u);
        }
        break;
    }
}

void np_report_page(const NpReport* o, const NpResults* r, const NpPage* pg) {
    char title[sizeof(pg->title)];
    memcpy(title, pg->title, sizeof(title));
    title[sizeof(title) - 1u] = 0;
    np_report_view(o, r, np_page_view(r, pg->kind), title, pg->body);
}
