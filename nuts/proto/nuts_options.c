#include "nuts_options.h"

#include <stdio.h>
#include <string.h>

const NpTestItem np_tests[NP_TEST_ITEMS] = {
    {NpTaskLink, NP_TEST_LINK, true, "Speed, partner, SNR and skew, live"},
    {NpTaskTdr, NP_TEST_TDR, true, "Opens, shorts, splices and where they are"},
    {NpTaskBer, NP_TEST_BER, true, "Bit errors on the live link"},
    {NpTaskLoss, NP_TEST_LOSS, true, "Frames to a remote nuts and back"},
    {NpTaskBert10g, NP_TEST_BERT_10G, true, "Full wire speed, both ways, with a remote nuts"},
    {NpTaskRfSweep, NP_TEST_RF_SWEEP, true, "Signal leaking from pair to pair"},
    {NpTaskNoisePsd, NP_TEST_NOISE_PSD, true, "Interference the cable picks up"},
    {NpTaskNeighbor, NP_TEST_NEIGHBOR, true, "Which switch, port and VLAN"},
    {NpTaskIp, NP_TEST_IP, true, "Address by DHCP, or the static one"},
    {NpTaskPing, NP_TEST_PING, true, "Round trip time and loss"},
    {NpTaskDns, NP_TEST_DNS, true, "Looks a name up at each DNS server"},
    {NpTaskExtIp, NP_TEST_EXTIP, true, "The public address"},
    {NpTaskSniffer, NP_TEST_SNIFFER, true, "Who is talking on this port"},
    {NpTaskWatch, NP_TEST_LINK, false, "Drops, errors and margin, for hours"},
    {NpTaskBlink, NP_TEST_BLINK, false, "Blinks the switch port's light"},
    {NpTaskSfp, 0, false, "The module in the cage"},
    {NpTaskRemote, 0, false, "Be the far end for another nuts"},
};

/* ---- choices ------------------------------------------------------------ */

typedef struct {
    const char* name;
    uint32_t v;
} Choice;

static const Choice ip_mode[] = {{"DHCP", 0}, {"Static", 1}};
static const Choice unit[] = {{"Metres", 0}, {"Feet", 1}};
static const Choice speed[] = {
    {"Auto", NP_SPD_ALL},   {"10M", NP_SPD_10F},   {"100M", NP_SPD_100F}, {"1G", NP_SPD_1000F},
    {"2.5G", NP_SPD_2500}, {"5G", NP_SPD_5000}, {"10G", NP_SPD_10000}};
static const Choice ber_time[] = {{"2 s", 2}, {"5 s", 5}, {"10 s", 10}, {"30 s", 30}, {"1 min", 60}, {"5 min", 300}};
static const Choice blink[] = {{"Slow", 5000}, {"Medium", 3500}, {"Fast", 2500}};
static const Choice hold[] = {{"15 s", 0}, {"1 min", 1}, {"5 min", 5}, {"15 min", 15}, {"1 h", 60}};
static const Choice tdr_mode[] = {{"On fault", 0}, {"Always", 1}};
static const Choice bright[] = {{"Off", 0}, {"Dim", 8}, {"Low", 16}, {"Medium", 40}, {"High", 96}, {"Max", 255}};

#define N(a) (uint8_t)(sizeof(a) / sizeof((a)[0]))
#define NVP_MIN 50u
#define NVP_MAX 90u

static const struct {
    const char* name;
    const char* hint;
    const Choice* c; /* NULL: an address, or numbers worked out below */
    uint8_t n;
} items[NpSetCount] = {
    [NpSetIpMode] = {"IP Mode", "How the network tests get an address", ip_mode, N(ip_mode)},
    [NpSetIp] = {"IP Address", "For static mode", NULL, 0},
    [NpSetMask] = {"Netmask", "For static mode", NULL, 0},
    [NpSetGateway] = {"Gateway", "For static mode", NULL, 0},
    [NpSetDns] = {"DNS", "For static mode", NULL, 0},
    [NpSetVlan] = {"VLAN", "Tag of the network tests; 0 is none", NULL, 0},
    [NpSetNvp] = {"Cable NVP", "Signal speed in the cable; on its jacket, or 66%", NULL, NVP_MAX - NVP_MIN + 1u},
    [NpSetUnit] = {"Length Unit", "For distances", unit, N(unit)},
    [NpSetSpeed] = {"Speed Limit", "Link speed for BER, Packet Loss and Run All", speed, N(speed)},
    [NpSetBerTime] = {"BER Time", "For BER, Packet Loss and 10G BERT", ber_time, N(ber_time)},
    [NpSetBlink] = {"Blink Rate", "For Port Blinker", blink, N(blink)},
    [NpSetHold] = {"Link Hold", "How long an idle 1G link stays up", hold, N(hold)},
    [NpSetTdrMode] = {"TDR in Run All", "On fault, or also over a good link", tdr_mode, N(tdr_mode)},
    [NpSetBootAnim] = {"Boot Animation", "The board's lights at power-up", NULL, NpBootCount},
    [NpSetBright] = {"LED Brightness", "The board's lights", bright, N(bright)},
};

const char* np_boot_anim_name(uint8_t a) {
    static const char* const n[NpBootCount] = {"Blocks", "Scanner", "Aurora", "Collide", "Sparkle", "Warp", "Random"};
    return a < NpBootCount ? n[a] : "?";
}

const char* np_set_name(uint8_t item) {
    return item < NpSetCount ? items[item].name : "";
}

const char* np_set_hint(uint8_t item) {
    return item < NpSetCount ? items[item].hint : "";
}

uint8_t* np_set_addr(NpSettings* s, uint8_t item) {
    switch(item) {
    case NpSetIp: return s->cfg.ip;
    case NpSetMask: return s->cfg.mask;
    case NpSetGateway: return s->cfg.gw;
    case NpSetDns: return s->cfg.dns;
    default: return NULL;
    }
}

bool np_set_is_number(uint8_t item, uint16_t* max) {
    if(item != NpSetVlan) return false;
    if(max) *max = NP_VLAN_MAX;
    return true;
}

uint16_t np_set_number_get(const NpSettings* s, uint8_t item) {
    return item == NpSetVlan ? s->cfg.vlan : 0;
}

void np_set_number_put(NpSettings* s, uint8_t item, uint16_t v) {
    if(item == NpSetVlan && v <= NP_VLAN_MAX) s->cfg.vlan = v;
}

const char* np_dns_text(uint8_t state) {
    static const char* const n[] = {"Asking", "OK", "Unknown name", "Server error", "No answer"};
    return state < sizeof(n) / sizeof(n[0]) ? n[state] : "?";
}

uint8_t np_set_choices(uint8_t item) {
    return item < NpSetCount ? items[item].n : 0;
}

static uint32_t value(const NpSettings* s, uint8_t item) {
    const NpConfig* c = &s->cfg;
    switch(item) {
    case NpSetIpMode: return c->static_ip ? 1 : 0;
    case NpSetNvp: return c->nvp_pct ? c->nvp_pct : 66u;
    case NpSetUnit: return c->tdr_always & NP_CFG_FEET ? 1 : 0;
    case NpSetSpeed: return c->ber_speeds;
    case NpSetBerTime: return c->ber_seconds;
    case NpSetBlink: return c->blink_ms;
    case NpSetHold: return s->hold_min;
    case NpSetTdrMode: return c->tdr_always & NP_CFG_TDR_ALWAYS ? 1 : 0;
    case NpSetBootAnim: return s->boot_anim;
    case NpSetBright: return s->led_bright;
    default: return 0;
    }
}

uint8_t np_set_index(const NpSettings* s, uint8_t item) {
    if(item >= NpSetCount) return 0;
    uint32_t v = value(s, item);
    if(item == NpSetNvp) return (uint8_t)(v < NVP_MIN ? 0 : v > NVP_MAX ? NVP_MAX - NVP_MIN : v - NVP_MIN);
    if(!items[item].c) return (uint8_t)(v < items[item].n ? v : 0);
    uint8_t best = 0;
    uint32_t off = UINT32_MAX;
    for(uint8_t i = 0; i < items[item].n; i++) {
        uint32_t o = items[item].c[i].v;
        uint32_t d = o > v ? o - v : v - o;
        if(d < off) {
            off = d;
            best = i;
        }
    }
    return best;
}

void np_set_pick(NpSettings* s, uint8_t item, uint8_t index) {
    if(item >= NpSetCount || index >= items[item].n) return;
    NpConfig* c = &s->cfg;
    uint32_t v = items[item].c ? items[item].c[index].v : index;
    switch(item) {
    case NpSetIpMode: c->static_ip = (uint8_t)v; break;
    case NpSetNvp: c->nvp_pct = (uint8_t)(NVP_MIN + index); break;
    case NpSetUnit: c->tdr_always = (uint8_t)((c->tdr_always & ~NP_CFG_FEET) | (v ? NP_CFG_FEET : 0u)); break;
    case NpSetSpeed: c->ber_speeds = c->speed_mask = (uint16_t)v; break;
    case NpSetBerTime: c->ber_seconds = (uint16_t)v; break;
    case NpSetBlink: c->blink_ms = (uint16_t)v; break;
    case NpSetHold: s->hold_min = (uint8_t)v; break;
    case NpSetTdrMode:
        c->tdr_always = (uint8_t)((c->tdr_always & ~NP_CFG_TDR_ALWAYS) | (v ? NP_CFG_TDR_ALWAYS : 0u));
        break;
    case NpSetBootAnim: s->boot_anim = (uint8_t)v; break;
    case NpSetBright: s->led_bright = (uint8_t)v; break;
    default: break;
    }
}

void np_set_text(const NpSettings* s, uint8_t item, char* buf, size_t cap) {
    NpSettings copy = *s;
    const uint8_t* a = np_set_addr(&copy, item);
    if(a)
        snprintf(buf, cap, "%u.%u.%u.%u", a[0], a[1], a[2], a[3]);
    else if(item == NpSetVlan && !s->cfg.vlan)
        snprintf(buf, cap, "None");
    else if(item == NpSetVlan)
        snprintf(buf, cap, "%u", s->cfg.vlan);
    else if(item == NpSetNvp)
        snprintf(buf, cap, "%u%%", (unsigned)value(s, item));
    else if(item == NpSetBootAnim)
        snprintf(buf, cap, "%s", np_boot_anim_name(s->boot_anim));
    else if(item < NpSetCount)
        snprintf(buf, cap, "%s", items[item].c[np_set_index(s, item)].name);
}

bool np_parse_ip(const char* s, uint8_t ip[4]) {
    uint8_t out[4];
    for(int i = 0; i < 4; i++) {
        unsigned v = 0, digits = 0;
        for(; *s >= '0' && *s <= '9' && digits < 3u; s++, digits++) v = v * 10u + (unsigned)(*s - '0');
        if(!digits || v > 255u) return false;
        out[i] = (uint8_t)v;
        if(i < 3 && *s++ != '.') return false;
    }
    if(*s) return false;
    memcpy(ip, out, 4);
    return true;
}

void np_fmt_dist(char* buf, size_t cap, uint32_t dm, bool feet) {
    if(dm == NP_TDR_NEAR)
        snprintf(buf, cap, feet ? "<3 ft" : "<1 m");
    else if(feet)
        snprintf(buf, cap, "%lu ft", (unsigned long)((dm * 328u + 500u) / 1000u));
    else
        snprintf(buf, cap, "%lu.%lu m", (unsigned long)(dm / 10u), (unsigned long)(dm % 10u));
}

uint16_t np_top_speed(uint32_t mask) {
    static const uint16_t mbps[9] = {10, 10, 100, 100, 1000, 1000, 2500, 5000, 10000};
    for(int i = 8; i >= 0; i--)
        if(mask >> i & 1u) return mbps[i];
    return 0;
}

NpRange np_range_light(const NpMetrics* m) {
    NpRange r = np_range_rx_dbm;
    if(m->dom_rx_fair_x10 < 0) {
        r.fair = m->dom_rx_fair_x10;
        r.poor = m->dom_rx_poor_x10;
    }
    return r;
}

const char* np_link_down(const NpMetrics* m) {
    if(m->negotiating) return "Negotiating";
    if((m->flags & NP_METRIC_SLOWER) && !(m->flags & NP_METRIC_OPTICAL)) return "Unknown";
    const uint16_t lit = NP_METRIC_OPTICAL | NP_METRIC_SLOWER | NP_METRIC_DOM;
    return (m->flags & lit) == lit && m->dom_rx_dbm_x10 != INT16_MIN ? "Light only" : "No link";
}

const char* np_link_note(const NpMetrics* m) {
    if((m->flags & NP_METRIC_OPTICAL) && !(m->flags & NP_METRIC_LINK_UP))
        return m->flags & NP_METRIC_SLOWER ? "1G links only" : NULL; /* a 10G module: its light is all we see */
    if((m->flags & NP_METRIC_SLOWER) && !(m->flags & NP_METRIC_LINK_UP)) return "Module hides its link";
    if(m->flags & NP_METRIC_DOWNSHIFT) return m->link_mbps > 1000 ? "1G fails" : "Downshifted";
    if(m->flags & NP_METRIC_BOARD_100M) return "Limited by this board";
    if(m->flags & NP_METRIC_SLOWER) return "Both ends can do more";
    return NULL;
}

void np_port_short(char* buf, size_t cap, const char* port) {
    static const char* const t[][2] = {
        {"Ten-GigabitEthernet", "Te"}, {"TenGigabitEthernet", "Te"}, {"TwoGigabitEthernet", "Tw"},
        {"FiveGigabitEthernet", "Fi"}, {"GigabitEthernet", "Gi"},     {"FastEthernet", "Fa"},
        {"Ethernet", "Eth"}};
    for(size_t i = 0; i < sizeof(t) / sizeof(t[0]); i++) {
        size_t n = strlen(t[i][0]);
        if(strncmp(port, t[i][0], n) == 0 && port[n]) {
            snprintf(buf, cap, "%s%s", t[i][1], port + n);
            return;
        }
    }
    snprintf(buf, cap, "%s", port);
}

void np_vlan_text(char* buf, size_t cap, uint16_t vlan, const char* name) {
    /* "VLAN 0030", "VLAN0030", "vlan30": letters, then the number again */
    const char* p = name;
    if((p[0] | 32) == 'v' && (p[1] | 32) == 'l' && (p[2] | 32) == 'a' && (p[3] | 32) == 'n') {
        p += 4;
        while(*p == ' ' || *p == '_' || *p == '-') p++;
        uint32_t v = 0;
        const char* digits = p;
        while(*p >= '0' && *p <= '9' && p - digits < 5) v = v * 10u + (uint32_t)(*p++ - '0');
        if(p > digits && !*p && v == vlan) name = "";
    }
    snprintf(buf, cap, "%u%s%s", vlan, name[0] ? " " : "", name);
}

void np_fmt_length(char* buf, size_t cap, uint32_t metres, bool feet) {
    snprintf(buf, cap, "~%lu %s", (unsigned long)(feet ? (metres * 328u + 50u) / 100u : metres), feet ? "ft" : "m");
}

void np_fmt_cable_length(char* buf, size_t cap, uint8_t len, bool feet) {
    static const char* const range[2][5] = {
        {"<50 m", "50-80 m", "80-110 m", "110-140 m", ">140 m"},
        {"<165 ft", "165-260 ft", "260-360 ft", "360-460 ft", ">460 ft"}};
    if(len < NP_LEN_CLASS)
        np_fmt_length(buf, cap, len, feet);
    else
        snprintf(buf, cap, "%s", len < NP_LEN_CLASS + 5u ? range[feet][len - NP_LEN_CLASS] : "?");
}

bool np_tdr_fault(const NpTdr* t) {
    int open = 0, ok = 0;
    for(int i = 0; i < 4; i++) {
        open += t->pair[i].status == NpTdrOpen;
        ok += t->pair[i].status == NpTdrOk;
    }
    return open < 4 && ok < 4;
}

/* the pair that i is coupled to, if that one says the same of i: 0..3, else -1 */
static int tdr_mutual(const NpTdr* t, int i) {
    int o = t->pair[i].status - NpTdrCrossA;
    return o >= 0 && o < 4 && o != i && t->pair[o].status == NpTdrCrossA + i ? o : -1;
}

/* A crushed cable that shorts now and then can link in between, and so look split: there one
 * pair named another that did not name it, next to a pair with a dead short. */
bool np_tdr_may_split(const NpTdr* t) {
    bool any = false;
    for(int i = 0; i < 4; i++) {
        if(t->pair[i].status == NpTdrShort || t->pair[i].status == NpTdrOpen) return false;
        if(tdr_mutual(t, i) >= 0) any = true;
    }
    return any;
}

void np_tdr_split(NpTdr* t, bool linked) {
    uint8_t to = linked && np_tdr_may_split(t) ? NpTdrSplitA : NpTdrEitherA;
    for(int i = 0; i < 4; i++) {
        int o = tdr_mutual(t, i);
        if(o < 0) continue;
        NpTdrPair *a = &t->pair[i], *b = &t->pair[o];
        a->status = (uint8_t)(to + o);
        b->status = (uint8_t)(to + i);
        /* one fault, at one place: where the first of the two sees it */
        if(!a->distance_dm || (b->distance_dm && b->distance_dm < a->distance_dm)) a->distance_dm = b->distance_dm;
        b->distance_dm = a->distance_dm;
    }
}

const char* np_tdr_name(uint8_t st) {
    static const char* const n[] = {"OK",         "Open",       "Short",      "Failed",     "Unknown",   "Low ohms",
                                    "High ohms", "Touches A", "Touches B", "Touches C", "Touches D",
                                    "Split with A", "Split with B", "Split with C", "Split with D",
                                    "Split/touch A", "Split/touch B", "Split/touch C", "Split/touch D"};
    return st < sizeof(n) / sizeof(n[0]) ? n[st] : "?";
}

uint16_t np_tdr_end_dm(const NpTdr* t) {
    uint16_t end = 0;
    for(int i = 0; i < 4; i++)
        if(t->pair[i].distance_dm > end) end = t->pair[i].distance_dm;
    return end;
}

uint8_t np_tdr_first(const NpTdr* t) {
    if(!t->trace_step_dm) return 0;
    uint32_t k = (15u + t->trace_step_dm - 1u) / t->trace_step_dm; /* 1.5 m */
    return (uint8_t)(k < 1u ? 1u : k > 8u ? 8u : k);
}

uint8_t np_tdr_points(const NpTdr* t) {
    if(!t->trace_len || !t->trace_step_dm) return 0;
    uint32_t end = np_tdr_end_dm(t), n = 0;
    if(end) {
        n = (end + end / 8u + 10u) / t->trace_step_dm + 2u; /* an eighth and a metre more */
    } else { /* no length from the basic test: to the last clear reflection */
        int peak = 0;
        for(int p = 0; p < 4; p++)
            for(uint8_t k = np_tdr_first(t); k < t->trace_len; k++) {
                int a = t->trace[p][k] < 0 ? -t->trace[p][k] : t->trace[p][k];
                if(a > peak) peak = a;
            }
        for(int p = 0; p < 4; p++)
            for(uint8_t k = np_tdr_first(t); k < t->trace_len; k++) {
                int a = t->trace[p][k] < 0 ? -t->trace[p][k] : t->trace[p][k];
                if(a >= 8 && a * 4 >= peak && k + 4u > n) n = k + 4u;
            }
    }
    if(n < 8u) n = 8u;
    return (uint8_t)(n > t->trace_len ? t->trace_len : n);
}
