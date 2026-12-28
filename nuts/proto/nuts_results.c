#include "nuts_results.h"
#include "nuts_fmt.h"
#include "nuts_options.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

uint8_t np_results_take(NpResults* r, uint8_t type, const void* payload, size_t len) {
#define KIND(evt, view, field) {evt, view, offsetof(NpResults, field), sizeof(((NpResults*)0)->field)}
    static const struct {
        uint8_t type, view;
        uint16_t at, size;
    } kinds[] = {
        KIND(NP_EVT_METRICS, NpViewLink, link),   KIND(NP_EVT_BER, NpViewBer, ber),
        KIND(NP_EVT_TDR, NpViewTdr, tdr),         KIND(NP_EVT_LOSS, NpViewLoss, loss),
        KIND(NP_EVT_BERT, NpViewBert, bert),      KIND(NP_EVT_XTALK, NpViewXtalk, xtalk),
        KIND(NP_EVT_NOISE, NpViewNoise, noise),   KIND(NP_EVT_SWITCH, NpViewSwitch, sw),
        KIND(NP_EVT_NET, NpViewNet, net),         KIND(NP_EVT_PING, NpViewPing, ping),
        KIND(NP_EVT_TALKERS, NpViewTalkers, talk), KIND(NP_EVT_DNS, NpViewDns, dns),
        KIND(NP_EVT_WATCH, NpViewWatch, watch),
    };
    for(size_t i = 0; i < sizeof(kinds) / sizeof(kinds[0]); i++) {
        if(kinds[i].type != type || kinds[i].size != len) continue;
        memcpy((uint8_t*)r + kinds[i].at, payload, len);
        r->have |= (uint16_t)(1u << kinds[i].view);
        return kinds[i].view;
    }
    return NpViewCount;
}

uint8_t np_page_view(const NpResults* r, uint8_t kind) {
    uint8_t v;
    switch(kind) {
    case NpPageTdr: v = NpViewTdr; break;
    case NpPageLink: v = NpViewLink; break;
    case NpPageSnrBer: v = r->have >> NpViewBer & 1u ? NpViewBer : NpViewLink; break;
    case NpPageBert: v = r->have >> NpViewBert & 1u ? NpViewBert : NpViewLoss; break;
    case NpPageCrosstalk: v = NpViewXtalk; break;
    case NpPageNoise: v = NpViewNoise; break;
    case NpPageSwitch: v = NpViewSwitch; break;
    case NpPageNetwork: v = NpViewNet; break;
    case NpPageSniffer: v = NpViewTalkers; break;
    default: return NpViewText;
    }
    return r->have >> v & 1u ? v : NpViewText;
}

bool np_xtalk_worst(const NpXtalk* x, uint8_t* pair, uint8_t* freq) {
    int worst = -1000;
    for(uint8_t f = 0; f < x->freqs && f < NP_XTALK_FREQS; f++) {
        NpRange r = np_range_next(x->mhz[f]);
        for(uint8_t i = 0; i < 6; i++) {
            if(x->dbm[i][f] == NP_XTALK_NONE || x->dbm[i][f] - r.fair <= worst) continue;
            worst = x->dbm[i][f] - r.fair;
            *pair = i;
            *freq = f;
        }
    }
    return worst > -1000;
}

uint8_t np_tdr_tone(uint8_t st) {
    return st == NpTdrOk ? NpToneGood : st == NpTdrOpen || st == NpTdrHighZ || st == NpTdrLowZ ? NpToneFair :
           st == NpTdrUnknown ? NpTonePlain : NpToneBad;
}

uint8_t np_dns_tone(uint8_t state) {
    return state == NpDnsOk ? NpToneGood : state == NpDnsNoName ? NpToneFair : state == NpDnsNone ? NpTonePlain : NpToneBad;
}

void np_duration(char* b, size_t cap, uint32_t s) {
    unsigned long m = s / 60u, h = m / 60u;
    if(s < 60u) snprintf(b, cap, "%lu s", (unsigned long)s);
    else if(h < 1u) snprintf(b, cap, "%lu min %02lu s", m, (unsigned long)(s % 60u));
    else if(h < 48u) snprintf(b, cap, "%lu h %02lu min", h, m % 60u);
    else snprintf(b, cap, "%lu d %lu h", h / 24u, h % 24u);
}

void np_watch_text(char* b, size_t cap, const NpWatch* w, uint8_t i) {
    uint32_t n = w->ev[i].n;
    switch(w->ev[i].kind) {
    case NpWatchDown:
        if(n == UINT32_MAX) snprintf(b, cap, w->done ? "Link down at the end" : "Link down");
        else if(n < 600u) snprintf(b, cap, "Link down %lu.%lu s", (unsigned long)(n / 10u), (unsigned long)(n % 10u));
        else {
            char d[20];
            np_duration(d, sizeof(d), n / 10u);
            snprintf(b, cap, "Link down %s", d);
        }
        break;
    case NpWatchSpeed: snprintf(b, cap, "Speed now %s", np_speed_name((uint16_t)n)); break;
    case NpWatchErrors: snprintf(b, cap, "%lu error%s", (unsigned long)n, n == 1u ? "" : "s"); break;
    case NpWatchSupply: snprintf(b, cap, "Supply dipped"); break;
    case NpWatchModule: snprintf(b, cap, "Module removed"); break;
    default: snprintf(b, cap, "?"); break;
    }
}

const char* np_far_end_name(uint8_t k) {
    static const char* const n[] = {"", "Nothing", "Remote nuts", "Network"};
    return k < 4u ? n[k] : "";
}

static uint8_t errors_tone(uint32_t n) {
    return n ? NpToneBad : NpToneGood;
}

bool np_gw_outside(const NpNet* n) {
    bool set = false, outside = false;
    for(int i = 0; i < 4; i++) {
        if(n->gw[i]) set = true;
        if((n->ip[i] ^ n->gw[i]) & n->mask[i]) outside = true;
    }
    return set && outside;
}

/* 9999, 12k, 8.1M: a line of the summary is short, and the test's own page has all the digits */
static const char* short_count(char* b, size_t cap, uint32_t n) {
    if(n < 10000u) snprintf(b, cap, "%lu", (unsigned long)n);
    else if(n < 1000000u) snprintf(b, cap, "%luk", (unsigned long)(n / 1000u));
    else if(n < 100000000u) snprintf(b, cap, "%lu.%luM", (unsigned long)(n / 1000000u), (unsigned long)(n / 100000u % 10u));
    else snprintf(b, cap, "%luM", (unsigned long)(n / 1000000u));
    return b;
}

void np_summary(const NpResults* r, uint8_t kind, bool feet, NpSummary* o) {
    char* b = o->text;
    char num[12];
    const size_t cap = sizeof(o->text);
    memset(o, 0, sizeof(*o));
    switch(kind) {
    case NpPageTdr: {
        int bad = -1, worst = 0; /* the worst pair, the first of equals; an open end comes last */
        for(int i = 0; i < 4; i++) {
            uint8_t st = r->tdr.pair[i].status;
            int w = st == NpTdrOk ? 0 : st == NpTdrOpen ? 1 : 1 + np_tdr_tone(st);
            if(w > worst) {
                worst = w;
                bad = i;
            }
        }
        if(!r->tdr.valid) {
            snprintf(b, cap, "No result");
            break;
        }
        char d[16] = "";
        uint16_t end = bad >= 0 ? r->tdr.pair[bad].distance_dm : np_tdr_end_dm(&r->tdr);
        if(end) np_fmt_dist(d, sizeof(d), end, feet);
        if(bad < 0)
            snprintf(b, cap, "OK %s", d);
        else
            snprintf(b, cap, "%c %s %s", 'A' + bad, np_tdr_name(r->tdr.pair[bad].status), d);
        o->tone = bad < 0 ? (uint8_t)NpToneGood : np_tdr_tone(r->tdr.pair[bad].status);
        if(bad >= 0 && r->tdr.pair[bad].status == NpTdrOpen && np_tdr_fault(&r->tdr)) o->tone = NpToneBad; /* some, not all */
        break;
    }
    case NpPageLink:
        if(!(r->link.flags & NP_METRIC_LINK_UP)) {
            snprintf(b, cap, "%s", np_link_down(&r->link));
            o->tone = strcmp(b, "Light only") && strcmp(b, "Unknown") ? NpToneBad : NpTonePlain;
            break;
        }
        snprintf(b, cap, "%s", np_speed_name(r->link.link_mbps));
        o->tone = NpToneGood;
        if(np_link_note(&r->link)) {
            snprintf(b, cap, "%s  %s", np_speed_name(r->link.link_mbps), np_link_note(&r->link));
            o->tone = r->link.flags & NP_METRIC_BOARD_100M ? NpToneFair : NpToneBad;
            break;
        }
        if(r->link.flags & NP_METRIC_SNR) {
            o->value = r->link.snr_db_x10[0];
            for(int i = 1; i < 4; i++)
                if(r->link.snr_db_x10[i] < o->value) o->value = r->link.snr_db_x10[i];
            o->range = np_range_snr;
            o->scaled = true;
            snprintf(b, cap, "%s  SNR %s%ld.%ld", np_speed_name(r->link.link_mbps), o->value < 0 ? "-" : "",
                     (long)((o->value < 0 ? -o->value : o->value) / 10), (long)((o->value < 0 ? -o->value : o->value) % 10));
        }
        break;
    case NpPageSnrBer:
        if(!(r->have >> NpViewBer & 1u)) break;
        if(!r->ber.total_s) {
            snprintf(b, cap, "No counter at %s", np_speed_name(r->ber.mbps));
            break;
        }
        snprintf(b, cap, "%s error%s", short_count(num, sizeof(num), r->ber.errors), r->ber.errors == 1u ? "" : "s");
        o->tone = errors_tone(r->ber.errors);
        if(r->ber.ldpc_avg_x1000) {
            o->value = r->ber.ldpc_avg_x1000;
            o->range = np_range_ldpc;
            size_t n = strlen(b);
            if(r->ber.errors < 10u) /* no room, and no matter, with many errors */
                snprintf(b + n, cap - n, ", %u.%02u passes", r->ber.ldpc_avg_x1000 / 1000u, r->ber.ldpc_avg_x1000 % 1000u / 10u);
            o->scaled = true;
        }
        break;
    case NpPageBert:
        if(r->have >> NpViewBert & 1u) {
            uint32_t e = np_bert_bad(&r->bert);
            snprintf(b, cap, "%s bad at %s", short_count(num, sizeof(num), e), np_speed_name(r->bert.mbps));
            o->tone = errors_tone(e);
        } else if(r->have >> NpViewLoss & 1u) {
            uint32_t e = r->loss.sent - r->loss.back;
            snprintf(b, cap, "%s lost at %s", short_count(num, sizeof(num), e), np_speed_name(r->loss.mbps));
            o->tone = errors_tone(e);
        }
        break;
    case NpPageCrosstalk: {
        uint8_t p, f;
        if(!np_xtalk_worst(&r->xtalk, &p, &f)) break;
        o->value = r->xtalk.dbm[p][f];
        o->range = np_range_next(r->xtalk.mhz[f]);
        o->scaled = true;
        snprintf(b, cap, "%s %ld dBm", np_xtalk_pair(p), (long)o->value);
        break;
    }
    case NpPageNoise:
        if(!(r->have >> NpViewNoise & 1u)) break;
        for(int i = 0; i < 4; i++)
            if(r->noise.rms_x10[i] > o->value) o->value = r->noise.rms_x10[i];
        o->range = np_range_noise;
        o->scaled = true;
        snprintf(b, cap, "%ld.%ld RMS", (long)(o->value / 10), (long)(o->value % 10));
        break;
    case NpPageSwitch:
        if(r->sw.proto)
        {
            char port[32];
            np_port_short(port, sizeof(port), r->sw.port);
            snprintf(b, cap, "%.18s  %.30s", port, r->sw.name);
        }
        else
            snprintf(b, cap, r->sw.login ? "802.1X login" : "Not announced");
        break;
    case NpPageNetwork:
        if(r->net.ok)
            nuts_fmt_ip(b, cap, r->net.ip);
        else
            snprintf(b, cap, "%s", r->net.error[0] ? r->net.error : "No address");
        o->tone = r->net.ok ? NpToneGood : NpToneBad;
        if(r->net.ok && np_dns_tone(r->net.dns_state) == NpToneBad) {
            size_t n = strlen(b);
            snprintf(b + n, cap - n, "  no DNS");
            o->tone = NpToneFair;
        }
        break;
    case NpPageSniffer:
        snprintf(b, cap, "%s frames", short_count(num, sizeof(num), r->talk.frames));
        break;
    default:
        break;
    }
    if(o->scaled) {
        NpZone z = np_zone(&o->range, o->value);
        if(o->tone != NpToneBad) o->tone = (uint8_t)(NpToneGood + z);
    }
}
