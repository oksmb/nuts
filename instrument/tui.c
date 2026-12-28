/* The terminal menus: see tui.h.
 *
 * Every screen is drawn whole into term.c's buffer from the state below, and only what
 * changed goes out, so there is one drawing function a screen and nothing to keep in step.
 * A test's result arrives as numbers (NP_EVT_*); each kind has one view, used by the single
 * test and by its page of Run All alike. */
#include "tui.h"
#include "console.h"
#include "fmt.h"
#include "inst.h"
#include "leds.h"
#include "phy.h"
#include "settings.h"
#include "suite.h"
#include "term.h"
#include "../nuts/proto/nuts_options.h"
#include "../nuts/proto/nuts_ranges.h"
#include "../nuts/proto/nuts_results.h"

#include "../nuts/proto/nuts_report.h"

#include <stdio.h>
#include <string.h>

typedef enum {
    ScrHome = 0,
    ScrRun1,
    ScrSettings,
    ScrTests, /* what Run All runs */
    ScrResult,
    ScrPrompt, /* the LLM prompt, printed plainly */
} Screen;

/* keys that are not characters */
enum {
    KUp = 0x80,
    KDown,
    KLeft,
    KRight,
    KEsc = 0x1B,
};

#define ESC_MS     50u /* an Esc not followed by a sequence within this is the key */
#define REFRESH_MS 250u /* the header's live parts */

#define SETTINGS_TOOLS 3 /* after the settings proper */
#define SETTINGS_ROWS  (1 + NpSetCount + SETTINGS_TOOLS)

static struct {
    bool active, dirty;
    uint8_t screen;
    uint8_t home_sel, run1_sel, set_sel, tests_sel;
    uint32_t drawn_ms;

    /* the result screen */
    uint8_t task;
    uint8_t back; /* the screen it was started from */
    bool running;
    uint8_t result; /* NpResult */
    uint32_t started_ms;
    uint8_t view; /* what the single test sent last */
    uint8_t page, pages; /* of Run All */
    uint8_t page_kind[SUITE_MAX_PAGES];
    uint8_t zoom; /* TDR: 0 all pairs, 1..4 one */

    /* address editor */
    bool editing, ping_edit, bad;
    char edit[16];
    uint8_t edit_len;

    /* key decoding */
    uint8_t esc;
    uint32_t esc_ms;
    uint16_t csi[2];
    uint8_t csi_n;
} tui;

static NpResults res; /* the latest */
static char text[NP_REPORT_MAX + 1];

static const char* const pair_name[4] = {"A 1,2", "B 3,6", "C 4,5", "D 7,8"};
static const uint8_t pair_color[4] = {CCyan, CYellow, CMagenta, CGreen};
static const uint8_t zone_color[3] = {CGreen, CYellow, CRed};

/* ---- small parts -------------------------------------------------------- */

static int body_end(void) { /* first row below the body */
    return term_rows() - 2;
}

static bool feet(void) {
    return (settings()->cfg.tdr_always & NP_CFG_FEET) != 0;
}

static void label(int row, int col, const char* name) {
    term_at(row, col);
    term_text(CDim, name);
}

/* "name      value", the value 12 columns in */
static void field(int row, int col, const char* name, uint8_t color, const char* value) {
    label(row, col, name);
    term_at(row, col + 12);
    term_text(color, value);
}

static void fixed1(char* b, size_t cap, int32_t v_x10) {
    int32_t a = v_x10 < 0 ? -v_x10 : v_x10;
    snprintf(b, cap, "%s%ld.%ld", v_x10 < 0 ? "-" : "", (long)(a / 10), (long)(a % 10));
}

static uint8_t speed_color(uint16_t mbps) {
    return mbps >= 10000 ? CMagenta : mbps >= 5000 ? CBlue : mbps >= 2500 ? CGreen : mbps >= 1000 ? CCyan :
           mbps ? CYellow : CDim;
}

/* The scale of a reading: its good, fair and poor stretches in colour, a mark at the value. */
static void scale(int row, int col, int width, const NpRange* r, int32_t v) {
    int mark = (int)np_scale(r, v, width - 1);
    term_at(row, col);
    for(int i = 0; i < width; i++) {
        int32_t at = r->min + (int32_t)(r->max - r->min) * i / (width - 1);
        if(i == mark)
            term_text(CWhite, "◆");
        else
            term_text(zone_color[np_zone(r, at)], "━");
    }
}

static void bar(int row, int col, int width, uint32_t v, uint32_t max, uint8_t color) {
    static const char* const part[8] = {"", "▏", "▎", "▍", "▌", "▋", "▊", "▉"};
    uint32_t e = max ? (uint32_t)((uint64_t)v * (uint32_t)width * 8u / max) : 0;
    if(e > (uint32_t)width * 8u) e = (uint32_t)width * 8u;
    if(v && !e) e = 1;
    term_at(row, col);
    term_repeat(color, "█", (int)(e / 8u));
    if(e & 7u) term_text(color, part[e & 7u]);
}

static void progress(int row, int col, int width, uint32_t at, uint32_t of) {
    term_at(row, col);
    int n = of ? (int)((uint64_t)(at > of ? of : at) * (uint32_t)width / of) : 0;
    term_repeat(CCyan, "━", n);
    term_repeat(CFrame, "━", width - n);
}

/* 3 x 5 dot letters, a row of dots per 3 bits from the top; drawn two dots to a cell */
static void big(int row, int col, uint8_t color, const char* s) {
    static const char set[] = "0123456789.GMTmsu%<";
    static const uint16_t dots[] = {
        075557, 026227, 071747, 071717, 055711, 074717, 074757, 071111, 075757, 075717,
        000002, 074557, 057755, 072222, 000775, 003636, 000557, 051245, 012421};
    for(; *s; s++, col += 4) {
        const char* p = strchr(set, *s);
        if(!p) continue;
        uint16_t d = dots[p - set];
        for(int y = 0; y < 3; y++) {
            for(int x = 0; x < 3; x++) {
                bool up = d >> (14 - 6 * y - x) & 1u;
                bool dn = y < 2 && (d >> (11 - 6 * y - x) & 1u);
                term_at(row + y, col + x);
                if(up || dn) term_text(color, up && dn ? "█" : up ? "▀" : "▄");
            }
        }
        if(*s == '.') col -= 1;
    }
}

/* Axes for a plot of `h` rows and `w` columns whose top left cell is (row, col). */
static void frame_plot(int row, int col, int h, int w) {
    for(int r = 0; r < h; r++) {
        term_at(row + r, col - 1);
        term_text(CFrame, "│");
    }
    term_at(row + h, col - 1);
    term_text(CFrame, "└");
    term_repeat(CFrame, "─", w);
}

/* ---- views of a result ---------------------------------------------------- */
/* Each draws from `row` down to body_end(). */

static void pairs_scale(int row, const char* title, const void* four, const NpRange* rg, const char* unit) {
    int w = term_cols() - 26;
    int16_t v[4];
    memcpy(v, four, sizeof(v)); /* the results are packed */
    label(row, 2, title);
    for(int i = 0; i < 4 && row + 1 + i < body_end(); i++) {
        char b[12];
        fixed1(b, sizeof(b), v[i]);
        term_at(row + 1 + i, 2);
        term_text(pair_color[i], pair_name[i]);
        term_at(row + 1 + i, 9);
        term_fmt(CWhite, "%5s ", b);
        term_text(CDim, unit);
        scale(row + 1 + i, 22, w > 72 ? 72 : w, rg, v[i]);
    }
}

static void view_link(int row) {
    const NpMetrics* m = &res.link;
    char b[48];
    bool up = (m->flags & NP_METRIC_LINK_UP) != 0;
    int col = 2;
    if(up) {
        snprintf(b, sizeof(b), "%s", nuts_phy_speed_name(m->link_mbps));
        big(row, 2, speed_color(m->link_mbps), b);
        col = 22;
    } else {
        term_at(row + 1, 2);
        term_text(CYellow, np_link_down(m));
        col = 22;
    }
    int col2 = col + 34;
    if(up)
        field(row, col, "Duplex", m->full_duplex ? CText : CYellow, m->full_duplex ? "Full" : "Half");
    if(up && m->master >= 0) field(row, col2, "Clock", CText, m->master ? "Master" : "Slave");
    if(up && m->mdix >= 0) field(row + 2, col2, "Crossover", CText, m->mdix ? "MDI-X" : "MDI");
    nuts_phy_speeds_str(m->supported, b, sizeof(b));
    field(row + 1, col, "This end", CText, b);
    if(m->lp_adv) {
        nuts_phy_speeds_str(m->lp_adv, b, sizeof(b));
        field(row + 2, col, "Far end", CText, b);
    }
    if(m->flags & NP_METRIC_ACTIVE_LEN) {
        np_fmt_cable_length(b, sizeof(b), m->active_len_m, feet());
        field(row + 3, col, "Length", CWhite, b);
    }
    if(m->far_end) field(row + 3, col2, "Partner", CText, np_far_end_name(m->far_end));
    if(up && m->pair_map != 0xFFu) {
        static const char* const map[4] = {"BADC, crossed", "ABDC, C and D swapped", "BACD, crossed", "ABCD, straight"};
        field(row + 4, col + (np_link_note(m) ? 4 : 0), "Wiring", CText, map[m->pair_map & 3u]);
    }
    if(up && m->polarity_rev) {
        term_at(row + 4, col2);
        term_text(CYellow, "Reversed:");
        for(int i = 0; i < 4; i++)
            if(m->polarity_rev >> i & 1u) term_fmt(CYellow, " %c", 'A' + i);
    }
    if((up || (m->flags & NP_METRIC_SLOWER)) && np_link_note(m)) {
        term_at(row + 4, 2);
        term_text(!up || (m->flags & NP_METRIC_BOARD_100M) ? CYellow : CRed, np_link_note(m));
    }
    row += 6;
    if(m->flags & NP_METRIC_SNR) {
        pairs_scale(row, "SNR margin", m->snr_db_x10, &np_range_snr, "dB");
        row += 6;
    } else if(m->flags & NP_METRIC_ABS_SNR) {
        pairs_scale(row, "SNR", m->abs_snr_db_x10, &np_range_abs_snr, "dB");
        row += 6;
    }
    if((m->flags & NP_METRIC_SKEW) && row + 4 < body_end()) {
        int16_t sk[4];
        for(int i = 0; i < 4; i++) sk[i] = (int16_t)(m->skew_x10[i]);
        pairs_scale(row, "Skew", sk, &np_range_skew, "ns");
        row += 6;
    }
    if((m->flags & NP_METRIC_DIE_TEMP) && row < body_end()) {
        fixed1(b, sizeof(b), m->die_temp_c_x10);
        label(row, 2, "Module");
        term_at(row, 9);
        term_fmt(CWhite, "%5s ", b);
        term_text(CDim, "°C");
        int w = term_cols() - 26;
        scale(row, 22, w > 72 ? 72 : w, &np_range_die, m->die_temp_c_x10);
    }
    if((m->flags & NP_METRIC_DOM) && row < body_end()) {
        bool in = m->dom_rx_dbm_x10 != INT16_MIN;
        fixed1(b, sizeof(b), m->dom_rx_dbm_x10);
        label(row, 2, "Light in");
        term_at(row, 11);
        term_fmt(CWhite, "%5s%s", in ? b : "none", in ? " dBm" : "    ");
        NpRange lr = np_range_light(m);
        scale(row, 24, 48, &lr, in ? m->dom_rx_dbm_x10 : lr.min);
        if(m->dom_tx_dbm_x10 != INT16_MIN) {
            fixed1(b, sizeof(b), m->dom_tx_dbm_x10);
            label(row + 1, 2, "Light out");
            term_at(row + 1, 11);
            term_fmt(CWhite, "%5s dBm", b);
        }
    }
}

static void view_ber(int row) {
    const NpBer* r = &res.ber;
    char b[24];
    if(!r->total_s) {
        term_at(row, 2);
        term_fmt(CWhite, "The module counts no bit errors at %s", nuts_phy_speed_name(r->mbps));
        term_at(row + 1, 2);
        term_text(CDim, "Packet Loss checks such a link, with a second nuts at the far end");
        return;
    }
    bool bad = r->errors || r->drops;
    snprintf(b, sizeof(b), "%lu", (unsigned long)r->errors);
    big(row, 2, bad ? CRed : CGreen, b);
    label(row + 3, 2, r->errors == 1 ? "bit error" : "bit errors");
    field(row, 26, "Speed", speed_color(r->mbps), nuts_phy_speed_name(r->mbps));
    nuts_fmt_ber(b, sizeof(b), r->errors, (uint64_t)r->mbps * 1000000ull * (r->elapsed_s ? r->elapsed_s : 1u));
    field(row + 1, 26, "Error rate", CText, b);
    snprintf(b, sizeof(b), "%u of %u s", r->elapsed_s, r->total_s);
    field(row + 2, 26, "Time", CText, b);
    if(r->drops) {
        snprintf(b, sizeof(b), "%lu", (unsigned long)r->drops);
        field(row + 3, 26, "Link drops", CRed, b);
    }
    progress(row + 5, 2, term_cols() - 4, r->elapsed_s, r->total_s);
    row += 7;
    if(r->log_n > 1) {
        /* errors over the test, a column a step */
        static const char* const lvl[9] = {"·", "▁", "▂", "▃", "▄", "▅", "▆", "▇", "█"};
        uint8_t top = 1;
        for(int i = 0; i < r->log_n; i++)
            if(r->log[i] > top) top = r->log[i];
        label(row, 2, "Over time");
        term_at(row, 14);
        for(int i = 0; i < r->log_n; i++)
            term_text(r->log[i] ? CRed : CGreen, lvl[r->log[i] ? 1 + (r->log[i] * 7) / top : 0]);
        row += 2;
    }
    if(r->ldpc_avg_x1000) {
        static const char* const n[4] = {"2 passes", "3 passes", "4 passes", "5 or more"};
        snprintf(b, sizeof(b), "%u.%02u", r->ldpc_avg_x1000 / 1000u, r->ldpc_avg_x1000 % 1000u / 10u);
        label(row, 2, "Decoder effort");
        term_at(row, 18);
        term_fmt(CWhite, "%s", b);
        term_text(CDim, " passes a frame");
        scale(row, 40, term_cols() > 100 ? 48 : 34, &np_range_ldpc, (int32_t)r->ldpc_avg_x1000);
        for(int i = 0; i < 4 && row + 1 + i < body_end(); i++) {
            uint32_t ppm = r->ldpc_ppm[i], lg = 0;
            for(uint32_t x = ppm; x; x /= 2u) lg++; /* the shares span six decades */
            label(row + 1 + i, 4, n[i]);
            term_at(row + 1 + i, 18);
            if(ppm >= 10000u)
                term_fmt(CText, "%lu.%lu %%", (unsigned long)(ppm / 10000u), (unsigned long)(ppm / 1000u % 10u));
            else
                term_fmt(CText, "%lu ppm", (unsigned long)ppm);
            bar(row + 1 + i, 40, 34, lg, 20, i == 0 ? CGreen : i == 1 ? CYellow : CRed);
        }
        row += 6;
    }
    if(r->snr_valid && row + 4 < body_end()) pairs_scale(row, "SNR margin", r->snr_db_x10, &np_range_snr, "dB");
}

static const uint8_t tone_color[4] = {CText, CGreen, CYellow, CRed};

static uint8_t tdr_color(uint8_t st) {
    return tone_color[np_tdr_tone(st)];
}

static void view_tdr(int row) {
    const NpTdr* t = &res.tdr;
    char b[24];
    if(!t->valid) {
        term_at(row, 2);
        term_text(t->busy ? CCyan : CYellow, t->msg[0] ? t->msg : "No result");
        return;
    }
    /* what the cable test found always comes first */
    for(int i = 0; i < 4; i++) {
        const NpTdrPair* q = &t->pair[i];
        int c = 2 + (i & 1) * (term_cols() / 2), r = row + i / 2;
        term_at(r, c);
        term_text(pair_color[i], pair_name[i]);
        term_at(r, c + 8);
        term_fmt(tdr_color(q->status), "%-13s", np_tdr_name(q->status));
        if(q->distance_dm) {
            np_fmt_dist(b, sizeof(b), q->distance_dm, feet());
            term_at(r, c + 22);
            term_text(CWhite, b);
        }
    }
    if(t->busy && t->msg[0]) { /* what still runs: a verdict can change with it */
        term_at(row + 2, 2);
        term_text(CCyan, t->msg);
    }
    row += 3;
    uint8_t n = np_tdr_points(t), first = np_tdr_first(t);
    int rows = body_end() - row - 2, w = term_cols() - 10;
    if(!n) {
        if(t->busy) {
            term_at(row, 2);
            term_text(CCyan, "TDR Waveform");
        }
        return;
    }
    int lanes = tui.zoom ? 1 : 4;
    int h = rows / lanes;
    if(h < 2) return;
    if(h > 12) h = 12;
    for(int l = 0; l < lanes; l++) {
        int p = tui.zoom ? tui.zoom - 1 : l;
        int r0 = row + l * h, mid = r0 * 4 + h * 2;
        int peak = 12; /* each pair by itself: relative to its own launch, which differs tenfold */
        for(int k = first; k < n; k++) {
            int a = t->trace[p][k] < 0 ? -t->trace[p][k] : t->trace[p][k];
            if(a > peak) peak = a;
        }
        term_at(r0 + h / 2, 2);
        term_fmt(pair_color[p], "%c", 'A' + p);
        for(int x = 0; x < w * 2; x += 4) term_dot((8 * 2) + x, mid, CFrame);
        /* where the cable test put this pair's end */
        uint32_t end = t->pair[p].distance_dm;
        if(end) {
            int x = (int)(end * (uint32_t)(w * 2 - 1) / ((uint32_t)(n - 1) * t->trace_step_dm));
            for(int y = r0 * 4; y < (r0 + h) * 4 - 1; y += 2) term_dot(16 + x, y, tdr_color(t->pair[p].status));
        }
        int px = 0, py = 0;
        for(int k = 0; k < n; k++) {
            int v = t->trace[p][k];
            if(v > peak) v = peak;
            if(v < -peak) v = -peak;
            int x = 16 + k * (w * 2 - 1) / (n - 1), y = mid - v * (h * 2 - 1) / peak;
            if(k) term_line(px, py, x, y, k <= first ? CFrame : pair_color[p]);
            px = x;
            py = y;
        }
    }
    int axis = row + lanes * h;
    term_at(axis, 8);
    for(int i = 0; i <= 4; i++) {
        np_fmt_dist(b, sizeof(b), (uint32_t)(n - 1) * t->trace_step_dm * (uint32_t)i / 4u, feet());
        int c = 8 + (w - 1) * i / 4 - (i == 4 ? (int)strlen(b) - 1 : 0);
        label(axis, c, b);
    }
    term_at(axis + 1, 8);
    term_text(CDim, "up: more ohms (open, loose contact)   down: fewer (short, pinch, port)");
}

static void loss_leg(int row, const char* name, uint32_t in, uint32_t lost) {
    int w = term_cols() - 44;
    label(row, 2, name);
    bar(row, 14, w, in - (lost < in ? lost : in), in, lost ? CYellow : CGreen);
    term_at(row, 14 + w + 2);
    term_fmt(lost ? CRed : CGreen, "%lu lost", (unsigned long)lost);
}

static void view_loss(int row) {
    const NpLoss* r = &res.loss;
    char b[32];
    uint32_t lost = r->lost_out + r->lost_back + r->corrupted;
    snprintf(b, sizeof(b), "%lu", (unsigned long)lost);
    big(row, 2, lost ? CRed : CGreen, b);
    label(row + 3, 2, "frames lost");
    field(row, 26, "Speed", speed_color(r->mbps), nuts_phy_speed_name(r->mbps));
    snprintf(b, sizeof(b), "%lu", (unsigned long)r->sent);
    field(row + 1, 26, "Sent", CText, b);
    snprintf(b, sizeof(b), "%lu", (unsigned long)r->back);
    field(row + 2, 26, "Came back", CText, b);
    if(r->rate_mbit) {
        snprintf(b, sizeof(b), "%lu Mbit/s", (unsigned long)r->rate_mbit);
        field(row, 54, "Rate", CText, b);
    }
    if(r->rtt_avg_us) {
        nuts_fmt_rtt(b, sizeof(b), r->rtt_avg_us);
        field(row + 1, 54, "Round trip", CText, b);
        nuts_fmt_rtt(b, sizeof(b), r->rtt_max_us);
        field(row + 2, 54, "Longest", CText, b);
    }
    if(r->total_s) progress(row + 5, 2, term_cols() - 4, r->elapsed_s, r->total_s);
    row += 7;
    if(!r->done) return; /* which way they went only the far end's count tells */
    loss_leg(row, "Out", r->sent, r->lost_out);
    loss_leg(row + 1, "Back", r->sent - (r->lost_out < r->sent ? r->lost_out : r->sent), r->lost_back);
    row += 3;
    if(r->corrupted) {
        snprintf(b, sizeof(b), "%lu", (unsigned long)r->corrupted);
        field(row++, 2, "Corrupted", CRed, b);
    }
    for(int i = 0; i < 2; i++) {
        int32_t e = i ? r->err_far : r->err_here;
        if(e < 0) continue;
        snprintf(b, sizeof(b), "%ld", (long)e);
        field(row++, 2, i ? "Errors far" : "Errors here", e ? CRed : CText, b);
    }
    if(r->drops) {
        snprintf(b, sizeof(b), "%lu", (unsigned long)r->drops);
        field(row, 2, "Link drops", CRed, b);
    }
}

static void view_bert(int row) {
    const NpBert* r = &res.bert;
    char b[24];
    uint32_t bad = np_bert_bad(r);
    snprintf(b, sizeof(b), "%lu", (unsigned long)bad);
    big(row, 2, bad ? CRed : CGreen, b);
    label(row + 3, 2, "bad frames");
    field(row, 26, "Speed", speed_color(r->mbps), nuts_phy_speed_name(r->mbps));
    snprintf(b, sizeof(b), "%lu.%lu s", (unsigned long)(r->ms / 1000u), (unsigned long)(r->ms / 100u % 10u));
    field(row + 1, 26, "Time", CText, b);
    if(!r->done) progress(row + 2, 26, 30, r->ms / 100u, r->total_s * 10u);
    row += 5;
    label(row, 14, "frames");
    label(row, 28, "bad");
    for(int i = 0; i < 2; i++) {
        uint32_t bad = i ? r->bad_back : r->bad_out;
        label(row + 1 + i, 2, i ? "Way back" : "Way out");
        term_at(row + 1 + i, 14);
        term_text(CText, nuts_fmt_count(b, sizeof(b), i ? r->sent_back : r->sent));
        term_at(row + 1 + i, 28);
        if(i || r->far_ok) term_fmt(bad ? CRed : CText, "%lu", (unsigned long)bad);
        else term_text(CDim, r->done ? "unknown" : "-");
    }
    if(r->ldpc_avg_x1000) {
        row += 4;
        label(row, 2, "Decoder effort");
        term_at(row, 18);
        term_fmt(CWhite, "%u.%02u", r->ldpc_avg_x1000 / 1000u, r->ldpc_avg_x1000 % 1000u / 10u);
        term_text(CDim, " passes a frame");
        scale(row, 40, 34, &np_range_ldpc, (int32_t)r->ldpc_avg_x1000);
    }
}

static const uint8_t combo_color[6] = {CCyan, CYellow, CMagenta, CRed, CBlue, CGreen};

static void view_xtalk(int row) {
    const NpXtalk* x = &res.xtalk;
    if(!x->freqs) return;
    /* the table is also a heat map */
    label(row, 2, "dBm");
    for(int f = 0; f < x->freqs; f++) {
        term_at(row, 9 + f * 8);
        term_fmt(CDim, "%4u MHz", x->mhz[f]);
    }
    for(int i = 0; i < 6; i++) {
        term_at(row + 1 + i, 2);
        term_text(combo_color[i], np_xtalk_pair((uint8_t)i));
        for(int f = 0; f < x->freqs; f++) {
            NpRange r = np_range_next(x->mhz[f]);
            term_at(row + 1 + i, 9 + f * 8);
            term_fmt((uint8_t)(zone_color[np_zone(&r, x->dbm[i][f])] | CReverse), " %4d  ", x->dbm[i][f]);
        }
    }
    row += 8;
    int h = body_end() - row - 2, w = term_cols() - 12;
    if(h < 5 || x->freqs < 2) return;
    if(h > 16) h = 16;
    const int lo = NP_NEXT_MIN_DBM, hi = 0;
    uint16_t top = x->mhz[x->freqs - 1];
    frame_plot(row, 8, h, w);
    for(int i = 0; i <= 2; i++) {
        term_at(row + (h - 1) * i / 2, 2);
        term_fmt(CDim, "%4d", hi + (lo - hi) * i / 2);
    }
    /* where healthy ends, and where faulty cables start */
    for(int px = 0; px < w * 2; px++) {
        uint16_t mhz = (uint16_t)(x->mhz[0] + (uint32_t)(top - x->mhz[0]) * (uint32_t)px / (uint32_t)(w * 2));
        NpRange r = np_range_next(mhz);
        if(px % 4 == 0) term_dot(16 + px, row * 4 + (hi - r.fair) * (h * 4 - 1) / (hi - lo), CYellow);
        if(px % 4 == 2) term_dot(16 + px, row * 4 + (hi - r.poor) * (h * 4 - 1) / (hi - lo), CRed);
    }
    for(int i = 0; i < 6; i++) {
        int lx = 0, ly = 0;
        for(int f = 0; f < x->freqs; f++) {
            int v = x->dbm[i][f] < lo ? lo : x->dbm[i][f] > hi ? hi : x->dbm[i][f];
            int px = 16 + (x->mhz[f] - x->mhz[0]) * (w * 2 - 1) / (top - x->mhz[0]);
            int py = row * 4 + (hi - v) * (h * 4 - 1) / (hi - lo);
            if(f) term_line(lx, ly, px, py, combo_color[i]);
            lx = px;
            ly = py;
        }
    }
    char b[16];
    snprintf(b, sizeof(b), "%u MHz", x->mhz[0]);
    label(row + h + 1, 8, b);
    snprintf(b, sizeof(b), "%u MHz", top);
    label(row + h + 1, 8 + w - (int)strlen(b), b);
    term_at(row + h + 1, 8 + w / 2 - 16);
    term_text(CDim, "dotted: where ");
    term_text(CYellow, "fair");
    term_text(CDim, " and ");
    term_text(CRed, "poor");
    term_text(CDim, " begin");
}

static void view_noise(int row) {
    const NpNoise* n = &res.noise;
    int w = term_cols() - 26;
    label(row, 2, "RMS, transmitter off");
    for(int i = 0; i < 4; i++) {
        char b[12];
        fixed1(b, sizeof(b), n->rms_x10[i]);
        term_at(row + 1 + i, 2);
        term_text(pair_color[i], pair_name[i]);
        term_at(row + 1 + i, 9);
        term_fmt(CWhite, "%6s", b);
        scale(row + 1 + i, 22, w > 72 ? 72 : w, &np_range_noise, n->rms_x10[i]);
    }
    row += 6;
    int h = (body_end() - row) / 4;
    if(h < 2) return;
    if(h > 5) h = 5;
    w = term_cols() - 10;
    /* the same scale for all four, and never blown up beyond a few counts */
    int peak = 10;
    for(int p = 0; p < 4; p++)
        for(int i = 0; i < NP_NOISE_POINTS; i++) {
            int a = (n->wave[p][i] < 0 ? -n->wave[p][i] : n->wave[p][i]) * n->wave_div;
            if(a > peak) peak = a;
        }
    for(int p = 0; p < 4; p++) {
        int mid = (row + p * h) * 4 + h * 2, ly = mid;
        term_at(row + p * h + h / 2, 2);
        term_fmt(pair_color[p], "%c", 'A' + p);
        for(int i = 0; i < NP_NOISE_POINTS; i++) {
            int x = 16 + i * (w * 2 - 1) / (NP_NOISE_POINTS - 1);
            int y = mid - n->wave[p][i] * n->wave_div * (h * 2 - 1) / peak;
            if(i) term_line(16 + (i - 1) * (w * 2 - 1) / (NP_NOISE_POINTS - 1), ly, x, y, pair_color[p]);
            ly = y;
        }
    }
}

static void card(int row, int h, int w) {
    term_at(row, 2);
    term_text(CFrame, "╭");
    term_repeat(CFrame, "─", w - 2);
    term_text(CFrame, "╮");
    for(int i = 1; i < h - 1; i++) {
        term_at(row + i, 2);
        term_text(CFrame, "│");
        term_at(row + i, w + 1);
        term_text(CFrame, "│");
    }
    term_at(row + h - 1, 2);
    term_text(CFrame, "╰");
    term_repeat(CFrame, "─", w - 2);
    term_text(CFrame, "╯");
}

static void view_switch(int row) {
    const NpSwitch* s = &res.sw;
    char b[48];
    if(!s->proto) {
        term_at(row, 2);
        if(tui.running) {
            term_fmt(CCyan, "Listening, %u s", s->waited_s);
            progress(row + 2, 2, 40, s->waited_s, 60);
            term_at(row + 3, 2);
            term_text(CDim, "LLDP comes every 30 s, CDP every 60 s");
        } else {
            term_text(CDim, "No LLDP or CDP heard");
        }
        if(s->login) {
            term_at(row + 5, 2);
            term_text(CYellow, "The port asks for an 802.1X login");
        }
        return;
    }
    int w = term_cols() - 4 > 76 ? 76 : term_cols() - 4;
    card(row, 14, w);
    term_at(row, 5);
    term_text(CDim, s->proto == 3 ? " LLDP + CDP " : s->proto == 1 ? " LLDP " : " CDP ");
    term_at(row + 2, 5);
    term_text(CWhite, s->name[0] ? s->name : "(no name)");
    if(s->platform[0]) {
        term_at(row + 3, 5);
        term_text(CDim, s->platform);
    }
    field(row + 5, 5, "Port", CCyan, s->port);
    if(s->descr[0]) field(row + 6, 5, "Label", CText, s->descr);
    if(s->vlan) {
        np_vlan_text(b, sizeof(b), s->vlan, s->vlan_name);
        field(row + 7, 5, "VLAN", CYellow, b);
    }
    if(s->voice_vlan) {
        snprintf(b, sizeof(b), "%u", s->voice_vlan);
        field(row + 8, 5, "Voice VLAN", CText, b);
    }
    if(s->speed[0]) field(row + 9, 5, "Speed", CText, s->speed);
    if(s->has_poe) {
        if(!s->poe_on)
            snprintf(b, sizeof(b), "Off");
        else if(s->poe_dw)
            snprintf(b, sizeof(b), "%u.%u W", s->poe_dw / 10u, s->poe_dw % 10u);
        else
            snprintf(b, sizeof(b), "On");
        field(row + 10, 5, "PoE", s->poe_on ? CGreen : CDim, b);
    }
    if(s->mgmt_ip[0]) {
        nuts_fmt_ip(b, sizeof(b), s->mgmt_ip);
        field(row + 11, 5, "Address", CText, b);
    }
    snprintf(b, sizeof(b), "%02x:%02x:%02x:%02x:%02x:%02x", s->mac[0], s->mac[1], s->mac[2], s->mac[3], s->mac[4], s->mac[5]);
    field(row + 12, 5, "MAC", CDim, b);
    if(s->login) field(row + 10, 40, "Login", CYellow, "802.1X");
}

static void view_net(int row) {
    const NpNet* n = &res.net;
    char b[40];
    if(!n->ok) {
        term_at(row, 2);
        term_text(CRed, n->error[0] ? n->error : "No address");
        if(n->vlan) term_fmt(CYellow, "   in VLAN %u", n->vlan);
        if(n->login && !strstr(n->error, "802.1X")) term_text(CYellow, "   Port asks for an 802.1X login");
        return;
    }
    if(n->ext_state) {
        label(row, 2, "Public address");
        if(n->ext_state == 2) {
            nuts_fmt_ip(b, sizeof(b), n->ext_ip);
            big(row + 1, 2, CGreen, b);
        } else {
            term_at(row + 1, 2);
            term_text(n->ext_state == 1 ? CCyan : CRed, n->ext_state == 1 ? "Asking" : "No answer from the Internet");
        }
        row += 6;
    }
    nuts_fmt_ip(b, sizeof(b), n->ip);
    term_at(row, 2);
    term_fmt(CWhite, "%s", b);
    term_fmt(CDim, "/%u  %s", nuts_mask_to_prefix(n->mask), n->is_static ? "static" : "by DHCP");
    if(n->dhcp_ms) term_fmt(CDim, " in %u ms", n->dhcp_ms);
    if(n->vlan) term_fmt(CYellow, "   VLAN %u, tagged", n->vlan);
    if(n->login) term_text(CYellow, "   Port asks for an 802.1X login");
    row += 2;
    nuts_fmt_ip(b, sizeof(b), n->gw);
    field(row, 2, "Gateway", CText, b);
    if(n->gw_rtt_us) {
        term_at(row, 32);
        if(n->gw_rtt_us == UINT32_MAX) {
            term_text(CRed, np_gw_outside(n) ? "not in this network: check the settings" : "no answer");
        } else {
            nuts_fmt_rtt(b, sizeof(b), n->gw_rtt_us);
            term_text(CGreen, b);
        }
    }
    nuts_fmt_ip(b, sizeof(b), n->dns[0]);
    field(row + 1, 2, "DNS", CText, b);
    if(n->dns[1][0]) {
        nuts_fmt_ip(b, sizeof(b), n->dns[1]);
        term_at(row + 1, 32);
        term_text(CText, b);
    }
    row += 2;
    if(n->dns_state) {
        term_at(row, 2);
        term_text(CDim, "Lookup");
        term_at(row, 14);
        term_text(tone_color[np_dns_tone(n->dns_state)], np_dns_text(n->dns_state));
        if(n->dns_state != NpDnsNoAnswer) {
            nuts_fmt_rtt(b, sizeof(b), n->dns_rtt_us);
            term_fmt(CDim, ", %s", b);
        }
        row++;
    }
    if(!n->is_static) {
        if(n->server[0]) {
            nuts_fmt_ip(b, sizeof(b), n->server);
            field(row++, 2, "Server", CText, b);
        }
        if(n->lease_s >= 3600u)
            snprintf(b, sizeof(b), "%lu h", (unsigned long)(n->lease_s / 3600u));
        else
            snprintf(b, sizeof(b), "%lu min", (unsigned long)(n->lease_s / 60u));
        if(n->lease_s) field(row++, 2, "Lease", CText, b);
        if(n->domain[0]) field(row++, 2, "Domain", CText, n->domain);
    }
    if(n->conflict) {
        term_at(row + 1, 2);
        term_fmt(CRed, "Address already used by %02x:%02x:%02x:%02x:%02x:%02x", n->conflict_mac[0], n->conflict_mac[1],
                 n->conflict_mac[2], n->conflict_mac[3], n->conflict_mac[4], n->conflict_mac[5]);
    }
}

static uint8_t rtt_color(uint32_t us) {
    return us < 5000u ? CGreen : us < 30000u ? CCyan : us < 100000u ? CYellow : CRed;
}

static void view_ping(int row) {
    const NpPing* r = &res.ping;
    char b[32];
    if(r->last_us == UINT32_MAX) {
        term_at(row + 1, 2);
        term_text(CRed, "No answer");
    } else {
        /* 0.42 ms, 12.3 ms, 230 ms */
        uint32_t us = r->last_us;
        if(us < 10000u) snprintf(b, sizeof(b), "%lu.%02lu", (unsigned long)(us / 1000u), (unsigned long)(us % 1000u / 10u));
        else if(us < 100000u) snprintf(b, sizeof(b), "%lu.%lu", (unsigned long)(us / 1000u), (unsigned long)(us % 1000u / 100u));
        else snprintf(b, sizeof(b), "%lu", (unsigned long)(us / 1000u));
        big(row, 2, rtt_color(us), b);
        label(row + 3, 2, "ms");
    }
    nuts_fmt_ip(b, sizeof(b), r->dst);
    field(row, 26, "Target", CWhite, b);
    uint32_t lost = r->sent - r->received;
    snprintf(b, sizeof(b), "%lu of %lu", (unsigned long)lost, (unsigned long)r->sent);
    field(row + 1, 26, "Lost", lost ? CRed : CGreen, b);
    if(r->received) {
        nuts_fmt_rtt(b, sizeof(b), r->jitter_us);
        field(row + 2, 26, "Jitter", CText, b);
        const uint32_t v[3] = {r->min_us, r->avg_us, r->max_us};
        static const char* const n[3] = {"Shortest", "Average", "Longest"};
        for(int i = 0; i < 3; i++) {
            nuts_fmt_rtt(b, sizeof(b), v[i]);
            field(row + i, 54, n[i], CText, b);
        }
    }
    row += 5;
    int h = body_end() - row - 2, w = term_cols() - 14;
    if(h < 3) return;
    if(h > 18) h = 18;
    uint32_t top = 10; /* in 10 us */
    for(int i = 0; i < r->log_n; i++)
        if(r->log[i] != NP_PING_LOST && r->log[i] > top) top = r->log[i];
    top += top / 8u;
    frame_plot(row, 10, h, w);
    for(int i = 0; i < 2; i++) {
        nuts_fmt_rtt(b, sizeof(b), i ? top * 5u : top * 10u);
        term_at(row + i * h / 2, 9 - (int)strlen(b));
        term_text(CDim, b);
    }
    int px = -1, py = 0;
    for(int i = 0; i < r->log_n; i++) {
        int x = 20 + (NP_LOG_N - r->log_n + i) * (w * 2 - 1) / (NP_LOG_N - 1);
        if(r->log[i] == NP_PING_LOST) {
            for(int y = row * 4; y < (row + h) * 4; y += 2) term_dot(x, y, CRed);
            px = -1;
            continue;
        }
        int y = (row + h) * 4 - 1 - (int)((uint32_t)r->log[i] * (uint32_t)(h * 4 - 1) / top);
        uint8_t c = rtt_color(r->log[i] * 10u);
        term_line(px < 0 ? x : px, px < 0 ? y : py, x, y, c);
        px = x;
        py = y;
    }
    label(row + h + 1, 10, "60 s ago");
    label(row + h + 1, 10 + w - 3, "now");
}

static void view_talkers(int row) {
    const NpTalkers* r = &res.talk;
    char b[24];
    int w = term_cols() - 4;
    nuts_fmt_bytes(b, sizeof(b), r->bytes);
    term_at(row, 2);
    term_fmt(CWhite, "%lu frames", (unsigned long)r->frames);
    term_fmt(CDim, "  %s in %lu s", b, (unsigned long)r->elapsed_s);
    if(r->log_n > 1) { /* the last half minute */
        static const char* const lvl[8] = {"▁", "▂", "▃", "▄", "▅", "▆", "▇", "█"};
        uint32_t top = 1;
        for(int i = 0; i < r->log_n; i++)
            if(r->log[i] > top) top = r->log[i];
        term_at(row, term_cols() - 2 - r->log_n - 12);
        nuts_fmt_bytes(b, sizeof(b), r->log[r->log_n - 1]);
        term_fmt(CDim, "%9s/s ", b);
        for(int i = 0; i < r->log_n; i++) term_text(CCyan, lvl[(uint64_t)r->log[i] * 7u / top]);
    }
    row += 2;
    label(row, 2, "Address");
    label(row, 20, "Data");
    label(row, 32, "Frames");
    label(row, 42, "Share");
    int bw = term_cols() - 52;
    if(!r->rows) {
        term_at(row + 1, 2);
        term_text(CDim, "No IPv4 traffic yet");
    }
    int shown = 0;
    for(int i = 0; i < r->rows && row + 1 + i < body_end() - 6; i++, shown++) {
        uint32_t pct = r->bytes ? (uint32_t)((uint64_t)r->row[i].bytes * 100u / r->bytes) : 0;
        nuts_fmt_ip(b, sizeof(b), r->row[i].ip);
        term_at(row + 1 + i, 2);
        term_text(CText, b);
        nuts_fmt_bytes(b, sizeof(b), r->row[i].bytes);
        term_at(row + 1 + i, 20);
        term_text(CWhite, b);
        term_at(row + 1 + i, 32);
        term_fmt(CText, "%lu", (unsigned long)r->row[i].packets);
        term_at(row + 1 + i, 42);
        term_fmt(CText, "%3lu%%", (unsigned long)pct);
        bar(row + 1 + i, 48, bw, r->row[i].bytes, r->row[0].bytes, CCyan);
    }
    row += 2 + (shown ? shown : 1);
    /* what the frames were */
    const uint32_t v[6] = {r->ipv4, r->ipv6, r->arp, r->stp, r->lldp_cdp, r->other};
    static const char* const n[6] = {"IPv4", "IPv6", "ARP", "STP", "LLDP/CDP", "Other"};
    static const uint8_t col[6] = {CCyan, CBlue, CYellow, CMagenta, CGreen, CDim};
    term_at(row, 2);
    int left = w;
    for(int i = 0; i < 6; i++) {
        int k = r->frames ? (int)((uint64_t)v[i] * (uint32_t)w / r->frames) : 0;
        if(v[i] && !k) k = 1;
        if(k > left) k = left;
        term_repeat(col[i], "█", k);
        left -= k;
    }
    term_at(row + 1, 2);
    for(int i = 0; i < 6; i++) {
        if(!v[i]) continue;
        term_fmt(col[i], "%s ", n[i]);
        term_fmt(CDim, "%lu   ", (unsigned long)v[i]);
    }
    term_at(row + 3, 2);
    term_fmt(CDim, "Broadcast %lu   Multicast %lu", (unsigned long)r->broadcast, (unsigned long)r->multicast);
    if(r->vlan_count) {
        term_text(CDim, "   VLAN tags");
        for(int i = 0; i < r->vlan_count && i < 6; i++) term_fmt(CYellow, " %u", r->vlan[i]);
    }
}

static void view_dns(int row) {
    const NpDns* r = &res.dns;
    char b[24];
    term_at(row, 2);
    term_text(CDim, "Address of ");
    term_text(CWhite, NP_DNS_NAME);
    if(r->vlan) term_fmt(CYellow, "   in VLAN %u", r->vlan);
    row += 2;
    label(row, 2, "Server");
    label(row, 22, "Result");
    label(row, 38, "Time");
    label(row, 50, "Answer");
    for(uint8_t i = 0; i < r->n && i < 2; i++) {
        row++;
        nuts_fmt_ip(b, sizeof(b), r->row[i].ip);
        term_at(row, 2);
        term_text(CText, b);
        term_at(row, 22);
        term_text(r->row[i].state ? tone_color[np_dns_tone(r->row[i].state)] : CCyan, np_dns_text(r->row[i].state));
        if(!r->row[i].state || r->row[i].state == NpDnsNoAnswer) continue;
        nuts_fmt_rtt(b, sizeof(b), r->row[i].rtt_us);
        term_at(row, 38);
        term_text(rtt_color(r->row[i].rtt_us), b);
        if(r->row[i].state != NpDnsOk) continue;
        nuts_fmt_ip(b, sizeof(b), r->row[i].answer);
        term_at(row, 50);
        term_text(CText, b);
    }
}

static void view_watch(int row) {
    const NpWatch* w = &res.watch;
    char b[40], t[24];
    snprintf(b, sizeof(b), "%lu", (unsigned long)w->drops);
    big(row, 2, w->drops ? CRed : CGreen, b);
    label(row + 3, 2, w->drops == 1u ? "link drop" : "link drops");
    if(w->up) field(row, 26, "Link", speed_color(w->mbps), nuts_phy_speed_name(w->mbps));
    else field(row, 26, "Link", CRed, "Down");
    if(w->counts || w->errors) {
        snprintf(b, sizeof(b), "%lu", (unsigned long)w->errors);
        field(row + 1, 26, "Bit errors", w->errors ? CRed : CGreen, b);
    } else {
        field(row + 1, 26, "Bit errors", CDim, "not counted at this speed");
    }
    np_duration(b, sizeof(b), w->elapsed_s);
    field(row + 2, 26, "Time", CText, b);
    if(w->down_ds) {
        snprintf(b, sizeof(b), "%lu.%lu s", (unsigned long)(w->down_ds / 10u), (unsigned long)(w->down_ds % 10u));
        field(row + 3, 26, "Without link", CRed, b);
    }
    if(w->snr_valid) {
        fixed1(b, sizeof(b), w->snr_x10);
        fixed1(t, sizeof(t), w->snr_min_x10);
        term_at(row, 58);
        term_fmt(CDim, "Margin  ");
        term_fmt(zone_color[np_zone(&np_range_snr, w->snr_min_x10)], "%s dB", b);
        term_fmt(CDim, ", lowest %s", t);
    }
    if(w->temp_valid) {
        fixed1(b, sizeof(b), w->temp_x10);
        fixed1(t, sizeof(t), w->temp_max_x10);
        term_at(row + 1, 58);
        term_fmt(CDim, "PHY     ");
        term_fmt(zone_color[np_zone(&np_range_die, w->temp_max_x10)], "%s C", b);
        term_fmt(CDim, ", hottest %s", t);
    }
    row += 5;
    /* the whole run, a column a step: margin as height, faults in red */
    static const char* const lvl[9] = {" ", "▁", "▂", "▃", "▄", "▅", "▆", "▇", "█"};
    bool snr = false;
    for(int i = 0; i < w->log_n; i++) snr |= w->snr_log[i] != NP_WATCH_NO_SNR;
    label(row, 2, "Link");
    if(snr) label(row + 1, 2, "Margin");
    for(int i = 0; i < w->log_n; i++) {
        term_at(row, 12 + i);
        bool down = w->log[i] & NP_WATCH_DOWN, err = w->log[i] & 0x7Fu;
        term_text(down ? CRed : err ? CYellow : CGreen, down ? "×" : err ? "!" : "━");
        if(w->snr_log[i] == NP_WATCH_NO_SNR) continue;
        term_at(row + 1, 12 + i);
        term_text(zone_color[np_zone(&np_range_snr, w->snr_log[i])], lvl[1 + np_scale(&np_range_snr, w->snr_log[i], 7)]);
    }
    row += snr ? 2 : 1;
    np_duration(b, sizeof(b), w->elapsed_s);
    np_duration(t, sizeof(t), w->step_s);
    term_at(row, 12);
    term_fmt(CDim, "%s, %s a column", b, t);
    row += 2;
    if(!w->ev_n) {
        term_at(row, 2);
        term_text(CDim, "Nothing happened so far");
        return;
    }
    int room = body_end() - row, first = w->ev_n > room ? w->ev_n - room : 0;
    for(int i = first; i < w->ev_n; i++) {
        np_duration(t, sizeof(t), w->ev[i].at_s);
        np_watch_text(b, sizeof(b), w, (uint8_t)i);
        term_at(row, 2);
        term_fmt(CDim, "%14s  ", t);
        term_text(w->ev[i].kind == NpWatchSpeed ? CYellow : CRed, b);
        row++;
    }
}

static void view_text(int row, const char* t) {
    while(*t && row < body_end()) {
        const char* nl = strchr(t, '\n');
        size_t n = nl ? (size_t)(nl - t) : strlen(t);
        term_at(row++, 2);
        term_textn(CText, t, n);
        t += n + (nl ? 1u : 0u);
    }
}

static void draw_view(uint8_t v, int row) {
    static void (*const f[NpViewCount])(int) = {
        [NpViewLink] = view_link,     [NpViewBer] = view_ber,       [NpViewTdr] = view_tdr, [NpViewLoss] = view_loss,
        [NpViewBert] = view_bert,     [NpViewXtalk] = view_xtalk,   [NpViewNoise] = view_noise,
        [NpViewSwitch] = view_switch, [NpViewNet] = view_net,       [NpViewPing] = view_ping, [NpViewTalkers] = view_talkers,
        [NpViewDns] = view_dns,       [NpViewWatch] = view_watch,
    };
    if(v != NpViewText && v < NpViewCount && f[v] && (res.have >> v & 1u))
        f[v](row);
    else
        view_text(row, text);
}

/* ---- Run All ------------------------------------------------------------ */

/* one line of the summary: what the page found, and where it lies on its scale */
static void summary_line(int row, uint8_t kind) {
    NpSummary o;
    np_summary(&res, kind, feet(), &o);
    term_at(row, 22);
    term_text(tone_color[o.tone], o.text);
    if(o.scaled) scale(row, 50, term_cols() - 54 > 40 ? 40 : term_cols() - 54, &o.range, o.value);
}

static const char* page_name(uint8_t kind) {
    static NpPage pg; /* the renderer owns the names */
    for(uint8_t i = 0; i < tui.pages; i++)
        if(tui.page_kind[i] == kind && suite_render_page(i, &pg)) return pg.title;
    return "";
}

static void view_summary(int row) {
    term_at(row, 2);
    term_fmt(CDim, "Far end  ");
    term_text(CText, np_far_end_name(res.link.far_end));
    if(res.link.flags & NP_METRIC_ACTIVE_LEN) {
        char d[16];
        np_fmt_cable_length(d, sizeof(d), res.link.active_len_m, feet());
        term_fmt(CDim, "     Length  ");
        term_text(CText, d);
    }
    row += 2;
    for(uint8_t i = 1; i < tui.pages; i++) {
        term_at(row + i - 1, 2);
        term_fmt(CDim, "%u ", i + 1u);
        term_text(CWhite, page_name(tui.page_kind[i]));
        summary_line(row + i - 1, tui.page_kind[i]);
    }
}

/* ---- the frame around every screen ---------------------------------------- */

static void header(const char* a, const char* b) {
    int w = term_cols();
    term_at(0, 1);
    term_text(CCyan, "nuts");
    if(a) {
        term_text(CFrame, "  ›  ");
        term_text(b ? CDim : CWhite, a);
    }
    if(b) {
        term_text(CFrame, "  ›  ");
        term_text(CWhite, b);
    }
    uint8_t rgb[HAL_RGB_N][3];
    leds_render(hal_ms(), rgb);
    NpCaps c;
    nuts_phy_fill_caps(&inst.sfp, &inst.phy, hal_sfp_present(), hal_sfp_powered(), suite_module_ready(), inst.phy_ok, &c);
    const char* chip = !(c.flags & NP_CAPS_FLAG_PRESENT) ? "No module" : c.chipset[0] ? c.chipset :
                       inst.module_fault ? "Module" : "Starting";
    const char* spd = inst.ext_mbps ? nuts_phy_speed_name(inst.ext_mbps) : inst_link_hidden() ? "Link ?" : "No link";
    int col = w - 13 - (int)strlen(chip) - (int)strlen(spd);
    term_at(0, col);
    term_text(CDim, chip);
    term_at(0, col + (int)strlen(chip) + 1);
    term_text(speed_color(inst.ext_mbps), spd);
    for(int i = 0; i < HAL_RGB_N; i++) {
        uint8_t r = rgb[i][0], g = rgb[i][1], bl = rgb[i][2];
        uint8_t m = r > g ? r : g, half;
        if(bl > m) m = bl;
        half = m / 2u;
        bool R = r > half, G = g > half, B = bl > half;
        uint8_t color = m < 6u ? CFrame : R && G && B ? CWhite : R && G ? CYellow : R && B ? CMagenta : G && B ? CCyan :
                        R ? (g > m / 5u ? COrange : CRed) : G ? CGreen : CBlue;
        term_at(0, w - 11 + i * 2);
        term_text(color, m < 6u ? "·" : "●");
    }
    term_at(1, 0);
    term_repeat(CFrame, "─", w);
}

/* "key what   key what": keys bright; a \t between key and word, two spaces between pairs */
static void footer(const char* s) {
    term_at(term_rows() - 1, 1);
    while(*s) {
        const char* tab = strchr(s, '\t');
        const char* end = strstr(s, "  ");
        if(!end) end = s + strlen(s);
        if(tab && tab < end) {
            term_textn(CWhite, s, (size_t)(tab - s));
            term_text(CDim, " ");
            s = tab + 1;
        }
        term_textn(CDim, s, (size_t)(end - s));
        term_text(CDim, "   ");
        s = *end ? end + 2 : end;
    }
}

static void list_row(int row, int w, bool sel, const char* name) {
    term_at(row, 2);
    term_fmt(sel ? (CCyan | CReverse) : CText, " %-*.*s", w - 1, w - 1, name);
}

/* ---- screens -------------------------------------------------------------- */

/* the tests this module can run, plus the LLM dump */
static uint8_t run1_list(uint8_t task[NP_TEST_ITEMS + 1], const char* hint[NP_TEST_ITEMS + 1]) {
    NpCaps c;
    nuts_phy_fill_caps(&inst.sfp, &inst.phy, hal_sfp_present(), hal_sfp_powered(), suite_module_ready(), inst.phy_ok, &c);
    uint32_t allow = c.flags & NP_CAPS_FLAG_READY ? c.allowed_tests : UINT32_MAX;
    uint8_t n = 0;
    for(int i = 0; i < NP_TEST_ITEMS; i++) {
        if(np_tests[i].bit && !(allow & np_tests[i].bit)) continue;
        task[n] = np_tests[i].task;
        hint[n++] = np_tests[i].hint;
    }
    task[n] = NpTaskLlmDump;
    hint[n++] = "Measure everything, as text to paste into an AI chat";
    return n;
}

static void draw_home(void) {
    static const char* const item[3] = {"Run All", "Run 1", "Settings"};
    static const char* const hint[3] = {"The whole suite", "One test", ""};
    char b[48];
    header(NULL, NULL);
    for(int i = 0; i < 3; i++) {
        list_row(3 + i * 2, 24, tui.home_sel == i, item[i]);
        term_at(3 + i * 2, 13);
        if(tui.home_sel != i) term_text(CDim, hint[i]);
    }
    int c = 36, r = 3;
    NpCaps k;
    nuts_phy_fill_caps(&inst.sfp, &inst.phy, hal_sfp_present(), hal_sfp_powered(), inst.module, inst.phy_ok, &k);
    if(!(k.flags & NP_CAPS_FLAG_PRESENT)) {
        field(r++, c, "Module", CYellow, "None");
    } else {
        field(r++, c, "Module", CWhite, k.part[0] ? k.part : "Starting");
        field(r++, c, "Chip", CText, k.chipset);
        nuts_phy_speeds_str(k.supported_speeds, b, sizeof(b));
        field(r++, c, "Speeds", CText, b);
    }
    field(r++, c, "Link", speed_color(inst.ext_mbps), inst.ext_mbps ? nuts_phy_speed_name(inst.ext_mbps) : "None");
    if(inst.us.cfg.valid) {
        nuts_fmt_ip(b, sizeof(b), inst.us.cfg.ip);
        field(r++, c, "Address", CText, b);
    }
    if(settings()->cfg.vlan) {
        snprintf(b, sizeof(b), "%u, tagged", settings()->cfg.vlan);
        field(r++, c, "VLAN", CYellow, b);
    }
    if(hal_sfp_fault()) field(r++, c, "Power", CRed, "Module draws too much current");
    field(r + 1, c, "Firmware", CDim, NUTS_FW_VERSION);
    footer("↑↓\tMove  Enter\tOpen  q\tCommand line");
}

static void draw_run1(void) {
    uint8_t task[NP_TEST_ITEMS + 1];
    const char* hint[NP_TEST_ITEMS + 1];
    uint8_t n = run1_list(task, hint);
    if(tui.run1_sel >= n) tui.run1_sel = (uint8_t)(n - 1u);
    header("Run 1", NULL);
    for(int i = 0; i < n; i++) {
        list_row(3 + i, 18, tui.run1_sel == i, np_task_name(task[i]));
        term_at(3 + i, 24);
        term_text(tui.run1_sel == i ? CText : CDim, hint[i]);
    }
    footer("↑↓\tMove  Enter\tRun  q\tBack");
}

static const char* const tool_name[SETTINGS_TOOLS] = {"Self Test", "Bring-up Test", "Replay Boot Animation"};

static void draw_settings(void) {
    header("Settings", NULL);
    int top = 3, rows = body_end() - top, first = 0;
    if(rows < SETTINGS_ROWS && tui.set_sel >= rows) first = tui.set_sel - rows + 1;
    for(int i = first; i < SETTINGS_ROWS && i - first < rows; i++) {
        char v[24] = "";
        const char* name;
        bool sel = tui.set_sel == i;
        int item = i - 1;
        int r = top + i - first;
        if(i == 0) {
            name = "Run All Tests";
            snprintf(v, sizeof(v), "›");
        } else if(item < NpSetCount) {
            name = np_set_name((uint8_t)item);
            np_set_text(settings(), (uint8_t)item, v, sizeof(v));
        } else {
            name = tool_name[item - NpSetCount];
        }
        list_row(r, 24, sel, name);
        term_at(r, 28);
        if(sel && tui.editing) {
            term_fmt(CWhite | CReverse, "%-16s", tui.edit);
            uint16_t max = 0;
            if(tui.bad && np_set_is_number((uint8_t)item, &max)) term_fmt(CRed, "  0 to %u", max);
            else if(tui.bad) term_text(CRed, "  not an address");
        } else {
            bool unused = item >= NpSetIp && item <= NpSetDns && !settings()->cfg.static_ip;
            term_fmt(unused ? CDim : sel ? CWhite : CText, "%s", v);
        }
        if(sel && !tui.editing && item >= 0 && item < NpSetCount) {
            term_at(r, 46);
            term_fmt(CDim, "%.*s", term_cols() - 48, np_set_hint((uint8_t)item));
        }
    }
    footer(tui.editing ? "0-9 .\tType  Enter\tSave  Esc\tCancel" : "↑↓\tMove  ←→\tChange  Enter\tOpen  q\tBack");
}

static uint8_t runall_items(uint8_t idx[NP_TEST_ITEMS]) {
    uint8_t n = 0;
    for(uint8_t i = 0; i < NP_TEST_ITEMS; i++)
        if(np_tests[i].run_all) idx[n++] = i;
    return n;
}

static void draw_tests(void) {
    uint8_t idx[NP_TEST_ITEMS], n = runall_items(idx);
    NpCaps c;
    nuts_phy_fill_caps(&inst.sfp, &inst.phy, hal_sfp_present(), hal_sfp_powered(), suite_module_ready(), inst.phy_ok, &c);
    uint32_t allow = c.flags & NP_CAPS_FLAG_READY ? c.allowed_tests : UINT32_MAX;
    header("Settings", "Run All Tests");
    for(int i = 0; i < n; i++) {
        const NpTestItem* t = &np_tests[idx[i]];
        bool on = (settings()->cfg.run_all_mask & t->bit) != 0;
        term_at(3 + i, 2);
        term_text(on ? CGreen : CFrame, on ? "✓" : "·");
        term_at(3 + i, 4);
        term_fmt(tui.tests_sel == i ? (CCyan | CReverse) : on ? CText : CDim, " %-16s", np_task_name(t->task));
        term_at(3 + i, 24);
        term_text(CDim, allow & t->bit ? t->hint : "Not with this module");
    }
    footer("↑↓\tMove  Enter\tOn/off  d\tDefaults  q\tBack");
}

static void draw_result(void) {
    static const char* const spin[8] = {"⠋", "⠙", "⠹", "⠸", "⠼", "⠴", "⠦", "⠧"};
    bool all = tui.task == NpTaskRunAll || tui.task == NpTaskLlmDump;
    bool paged = all && !tui.running && tui.pages;
    const char* name = np_task_name(tui.task);
    if(tui.back == ScrRun1 || tui.back == ScrSettings)
        header(tui.back == ScrRun1 ? "Run 1" : "Settings", name);
    else
        header(name, paged ? page_name(tui.page_kind[tui.page]) : NULL);

    int row = 3;
    if(tui.running) {
        term_at(row, 2);
        term_text(CCyan, spin[(hal_ms() / REFRESH_MS) % 8u]);
        term_fmt(CDim, " %lu s", (unsigned long)((hal_ms() - tui.started_ms) / 1000u));
        if(tui.view == NpViewText && all) { /* only the name of the test now running */
            term_at(row, 12);
            term_text(CWhite, text);
        }
        row += 2;
        if(!all) draw_view(tui.view, row);
        footer("q\tStop");
        return;
    }
    if(tui.result == NpResultPass || tui.result == NpResultFail) {
        term_at(row, 2);
        if(tui.result == NpResultPass)
            term_text(CGreen | CReverse, " PASS ");
        else
            term_text(CRed | CReverse, " FAIL ");
    } else if(tui.result == NpResultStopped) {
        term_at(row, 2);
        term_text(CDim, "Stopped");
    }
    if(paged) {
        term_at(row, 10);
        for(uint8_t i = 0; i < tui.pages; i++) term_text(i == tui.page ? CWhite : CFrame, i == tui.page ? "● " : "· ");
        if(inst.supply_dip) term_text(CYellow, "  The supply dipped: the module restarted");
        if(tui.page_kind[tui.page] == NpPageSummary)
            view_summary(row + 2);
        else if(np_page_view(&res, tui.page_kind[tui.page]) != NpViewText) {
            draw_view(np_page_view(&res, tui.page_kind[tui.page]), row + 2);
        } else {
            static NpPage pg;
            if(suite_render_page(tui.page, &pg)) {
                pg.body[sizeof(pg.body) - 1u] = 0;
                view_text(row + 2, pg.body);
            }
        }
        if(tui.page_kind[tui.page] == NpPageTdr)
            footer("←→\tPage  ↑↓\tPair  r\tRun again  s\tAs text  e\tText for AI  q\tBack");
        else
            footer("←→\tPage  r\tRun again  s\tAs text  e\tText for AI  q\tBack");
        return;
    }
    draw_view(tui.view, row + 2);
    if(tui.editing) {
        term_at(term_rows() - 2, 1);
        term_text(CText, "Target ");
        term_fmt(CWhite | CReverse, "%-16s", tui.edit);
        term_text(tui.bad ? CRed : CDim, tui.bad ? "  not an address" : "  empty: the gateway");
        footer("0-9 .\tType  Enter\tPing it  Esc\tCancel");
    } else if(tui.task == NpTaskPing) {
        footer("r\tRun again  t\tTarget  s\tAs text  q\tBack");
    } else if(tui.task == NpTaskTdr) {
        footer("↑↓\tPair  r\tRun again  s\tAs text  q\tBack");
    } else {
        footer("r\tRun again  s\tAs text  q\tBack");
    }
}

static void prompt_emit(const char* s, size_t n, void* ctx) {
    (void)ctx;
    console_write(s, n);
}

/* plain text for copying: past the screen buffer, and as long as it likes */
static const char clr[] = "\x1b[?25h\x1b[0m\x1b[2J\x1b[H";

static void report_emit(const char* s, size_t n, void* ctx) {
    (void)ctx;
    bool nl = n && s[n - 1u] == '\n';
    console_write(s, nl ? n - 1u : n);
    if(nl) console_write("\r\n", 2);
}

static void show_report(void) {
    static const char end[] = "\r\n\x1b[7m Copy the text above. Any key goes back. \x1b[0m\r\n";
    static NpPage pg;
    NpReport o = {.emit = report_emit, .feet = feet(), .clock = UINT32_MAX};
    NpCaps c;
    nuts_phy_fill_caps(&inst.sfp, &inst.phy, hal_sfp_present(), hal_sfp_powered(), inst.module, inst.phy_ok, &c);
    tui.screen = ScrPrompt;
    console_write(clr, sizeof(clr) - 1u);
    np_report_head(&o, NULL, NULL, tui.task, tui.result, &c, NUTS_FW_VERSION);
    for(uint8_t i = 0; i < tui.pages; i++)
        if(tui.page_kind[i] != NpPageSummary && suite_render_page(i, &pg)) np_report_page(&o, &res, &pg);
    if(!tui.pages) np_report_view(&o, &res, tui.view, np_task_name(tui.task), text);
    console_write(end, sizeof(end) - 1u);
}

static void show_prompt(void) {
    static const char end[] = "\r\n\x1b[7m Copy the text above. Any key goes back. \x1b[0m\r\n";
    tui.screen = ScrPrompt;
    console_write(clr, sizeof(clr) - 1u);
    if(!suite_emit_llm_prompt(prompt_emit, NULL)) console_write("No results yet.\r\n", 17);
    console_write(end, sizeof(end) - 1u);
}

static void render(void) {
    tui.dirty = false;
    tui.drawn_ms = hal_ms();
    if(tui.screen == ScrPrompt) return;
    term_clear();
    switch(tui.screen) {
    case ScrHome: draw_home(); break;
    case ScrRun1: draw_run1(); break;
    case ScrSettings: draw_settings(); break;
    case ScrTests: draw_tests(); break;
    default: draw_result(); break;
    }
    term_flush();
}

/* ---- keys ----------------------------------------------------------------- */

static void launch(uint8_t task, uint8_t from) {
    NpStart st;
    st.task = task;
    st.cfg = settings()->cfg;
    tui.screen = ScrResult;
    tui.back = from;
    tui.task = task;
    tui.running = true;
    tui.result = NpResultInfo;
    tui.started_ms = hal_ms();
    tui.view = NpViewText;
    tui.page = tui.pages = 0;
    res.have = 0;
    text[0] = 0;
    settings_touch();
    inst_start(&st);
}

static void repaint(void) { /* after something else wrote to the terminal */
    static const char s[] = "\x1b[0m\x1b[2J\x1b[?25l";
    console_write(s, sizeof(s) - 1u);
    term_reset(term_cols(), term_rows());
}

static void step(uint8_t* sel, int n, uint8_t k) {
    if(k == KUp || k == 'k') *sel = (uint8_t)(*sel ? *sel - 1 : n - 1);
    if(k == KDown || k == 'j') *sel = (uint8_t)((*sel + 1) % n);
}

/* address and number editor; true on Enter, with tui.edit to be looked at */
static bool edit_key(uint8_t k) {
    if(k == KEsc) {
        tui.editing = false;
    } else if(k == 0x08 || k == 0x7F) {
        if(tui.edit_len) tui.edit[--tui.edit_len] = 0;
        tui.bad = false;
    } else if(k == 0x15) { /* Ctrl-U */
        tui.edit[tui.edit_len = 0] = 0;
    } else if((k >= '0' && k <= '9') || k == '.') {
        if(tui.edit_len < sizeof(tui.edit) - 1u) {
            tui.edit[tui.edit_len++] = (char)k;
            tui.edit[tui.edit_len] = 0;
        }
        tui.bad = false;
    } else if(k == '\r') {
        return true;
    }
    return false;
}

static void edit_done(bool ok) {
    tui.bad = !ok;
    tui.editing = !ok;
}

/* "0" to `max`; empty is 0, too */
static bool edit_number(uint16_t max, uint16_t* v) {
    uint32_t x = 0;
    for(const char* p = tui.edit; *p; p++) {
        if(*p == '.' || x > max) return false;
        x = x * 10u + (uint32_t)(*p - '0');
    }
    if(x > max) return false;
    *v = (uint16_t)x;
    return true;
}

static void edit_start(const uint8_t ip[4]) {
    tui.editing = true;
    tui.bad = false;
    tui.edit[0] = 0;
    if(ip) nuts_fmt_ip(tui.edit, sizeof(tui.edit), ip);
    tui.edit_len = (uint8_t)strlen(tui.edit);
}

static void settings_key(uint8_t k, bool back, bool enter) {
    NpSettings* s = settings();
    int item = tui.set_sel - 1;
    if(tui.editing) {
        if(!edit_key(k)) return;
        uint8_t* a = np_set_addr(s, (uint8_t)item);
        uint16_t max = 0, v = 0;
        bool ok = a ? np_parse_ip(tui.edit, a) : np_set_is_number((uint8_t)item, &max) && edit_number(max, &v);
        if(ok && !a) np_set_number_put(s, (uint8_t)item, v);
        edit_done(ok);
        if(ok) settings_touch();
        return;
    }
    if(back) {
        tui.screen = ScrHome;
        return;
    }
    step(&tui.set_sel, SETTINGS_ROWS, k);
    int dir = k == KLeft || k == 'h' ? -1 : k == KRight || k == 'l' || enter ? 1 : 0;
    if(!dir) return;
    if(item < 0) {
        if(enter) tui.screen = ScrTests;
    } else if(item >= NpSetCount) {
        if(!enter) return;
        if(item - NpSetCount == 2) {
            leds_start_boot();
            leds_poll();
        } else {
            launch(item - NpSetCount == 0 ? NpTaskSelfTest : NpTaskBringup, ScrSettings);
        }
    } else if(np_set_addr(s, (uint8_t)item)) {
        if(enter) edit_start(np_set_addr(s, (uint8_t)item));
    } else if(np_set_is_number((uint8_t)item, NULL)) {
        if(!enter) return;
        edit_start(NULL);
        if(np_set_number_get(s, (uint8_t)item))
            tui.edit_len = (uint8_t)snprintf(tui.edit, sizeof(tui.edit), "%u", np_set_number_get(s, (uint8_t)item));
    } else {
        int n = np_set_choices((uint8_t)item);
        np_set_pick(s, (uint8_t)item, (uint8_t)((np_set_index(s, (uint8_t)item) + n + dir) % n));
        if(item == NpSetBootAnim) leds_set_boot_anim(s->boot_anim, true);
        settings_touch();
    }
}

static void result_key(uint8_t k, bool back, bool enter) {
    if(tui.running) {
        if(back || k == 0x03) inst_stop();
        return;
    }
    if(tui.editing) {
        if(!edit_key(k)) return;
        static const uint8_t gateway[4] = {0, 0, 0, 0};
        if(!tui.edit_len) memcpy(settings()->cfg.ping_dst, gateway, 4);
        edit_done(!tui.edit_len || np_parse_ip(tui.edit, settings()->cfg.ping_dst));
        if(!tui.editing) launch(NpTaskPing, tui.back);
        return;
    }
    bool paged = tui.pages != 0;
    bool on_tdr = tui.task == NpTaskTdr || (paged && tui.page_kind[tui.page] == NpPageTdr);
    if(back) {
        tui.screen = tui.back;
    } else if(k == 'r' || enter) {
        launch(tui.task, tui.back);
    } else if(on_tdr && (k == KUp || k == KDown || k == 'k' || k == 'j')) {
        step(&tui.zoom, 5, k);
    } else if(tui.task == NpTaskPing && k == 't') {
        edit_start(settings()->cfg.ping_dst[0] && settings()->cfg.ping_dst[0] != 255u ? settings()->cfg.ping_dst : NULL);
    } else if(paged && (k == KLeft || k == 'h')) {
        tui.page = (uint8_t)(tui.page ? tui.page - 1 : tui.pages - 1);
    } else if(paged && (k == KRight || k == 'l' || k == ' ')) {
        tui.page = (uint8_t)((tui.page + 1) % tui.pages);
    } else if(paged && k >= '1' && k < '1' + tui.pages) {
        tui.page = (uint8_t)(k - '1');
    } else if(paged && k == 'e') {
        show_prompt();
    } else if(k == 's') {
        show_report();
    }
}

/* false: leave for the command line */
static bool key(uint8_t k) {
    bool back = k == 'q' || k == 'b' || k == KEsc, enter = k == '\r' || k == '\n';
    tui.dirty = true;
    switch(tui.screen) {
    case ScrHome:
        if(k == 'q' || k == 0x03) return false;
        step(&tui.home_sel, 3, k);
        if(k >= '1' && k <= '3') {
            tui.home_sel = (uint8_t)(k - '1');
            enter = true;
        }
        if(enter && tui.home_sel == 0) launch(NpTaskRunAll, ScrHome);
        else if(enter) tui.screen = tui.home_sel == 1 ? ScrRun1 : ScrSettings;
        break;
    case ScrRun1: {
        uint8_t task[NP_TEST_ITEMS + 1];
        const char* hint[NP_TEST_ITEMS + 1];
        uint8_t n = run1_list(task, hint);
        if(tui.run1_sel >= n) tui.run1_sel = 0;
        step(&tui.run1_sel, n, k);
        if(back) tui.screen = ScrHome;
        else if(enter || k == ' ') launch(task[tui.run1_sel], ScrRun1);
        break;
    }
    case ScrSettings:
        settings_key(k, back, enter || k == ' ');
        break;
    case ScrTests: {
        uint8_t idx[NP_TEST_ITEMS], n = runall_items(idx);
        NpConfig* c = &settings()->cfg;
        step(&tui.tests_sel, n, k);
        if(back) tui.screen = ScrSettings;
        else if(enter || k == ' ') c->run_all_mask ^= np_tests[idx[tui.tests_sel]].bit;
        else if(k == 'd') c->run_all_mask = NP_TEST_DEFAULT_RUN_ALL;
        if(!c->run_all_mask) c->run_all_mask = NP_TEST_LINK; /* 0 would mean the defaults */
        settings_touch();
        break;
    }
    case ScrPrompt:
        tui.screen = tui.pages || tui.task != NpTaskLlmDump ? ScrResult : tui.back;
        repaint();
        break;
    default:
        result_key(k, back, enter);
        break;
    }
    return true;
}

/* ---- the console's side ---------------------------------------------------- */

void tui_reset(void) {
    memset(&tui, 0, sizeof(tui));
    term_reset(80, 24);
}

void tui_enter(void) {
    uint8_t c = term_cols(), r = term_rows();
    memset(&tui, 0, sizeof(tui));
    tui.active = true;
    /* the terminal answers with its size: the cursor's place after going too far */
    static const char ask[] = "\x1b[999;999H\x1b[6n";
    term_reset(c, r);
    console_write(ask, sizeof(ask) - 1u);
    repaint();
    render();
}

void tui_exit(void) {
    if(!tui.active) return;
    static const char bye[] = "\x1b[?25h\x1b[0m\x1b[2J\x1b[HCommand line. Type help, or tui for the menus.\r\n";
    if(tui.running) inst_stop();
    tui.active = false;
    console_write(bye, sizeof(bye) - 1u);
}

bool tui_active(void) {
    return tui.active;
}

static bool press(uint8_t k) {
    if(key(k)) return true;
    tui_exit();
    return false;
}

bool tui_poll(void) {
    if(!tui.active) return false;
    uint32_t now = hal_ms();
    if(tui.esc == 1 && now - tui.esc_ms >= ESC_MS) {
        tui.esc = 0;
        if(!press(KEsc)) return false;
    }
    /* a live test shares the processor: once a second is enough for the header then */
    uint32_t every = tui.running && tui.view != NpViewText ? 1000u : REFRESH_MS;
    if((tui.dirty && now - tui.drawn_ms >= 40u) || now - tui.drawn_ms >= every) render();
    return true;
}

bool tui_take(uint8_t b) {
    if(!tui.active) return false;
    if(b == 0x1D) { /* Ctrl-] */
        tui_exit();
        return false;
    }
    if(tui.esc == 1) {
        if(b == '[' || b == 'O') {
            tui.esc = 2;
            tui.csi[0] = tui.csi[1] = 0;
            tui.csi_n = 0;
            return true;
        }
        tui.esc = 0;
        if(!press(KEsc)) return false; /* then the byte for itself */
    }
    if(tui.esc == 2) {
        if(b >= '0' && b <= '9') {
            uint16_t* v = &tui.csi[tui.csi_n ? 1 : 0];
            if(*v < 1000u) *v = (uint16_t)(*v * 10u + (b - '0'));
            return true;
        }
        if(b == ';') {
            tui.csi_n = 1;
            return true;
        }
        if(b < 0x40 || b > 0x7E) return true;
        tui.esc = 0;
        if(b == 'R' && tui.csi[0] >= 10u && tui.csi[1] >= 40u) {
            uint8_t r = (uint8_t)(tui.csi[0] > TERM_ROWS ? TERM_ROWS : tui.csi[0]);
            uint8_t c = (uint8_t)(tui.csi[1] > TERM_COLS ? TERM_COLS : tui.csi[1]);
            if(r != term_rows() || c != term_cols()) {
                term_reset(c, r);
                repaint();
                tui.dirty = true;
            }
            return true;
        }
        return b == 'A' ? press(KUp) : b == 'B' ? press(KDown) : b == 'C' ? press(KRight) : b == 'D' ? press(KLeft) : true;
    }
    if(b == 0x1B) {
        tui.esc = 1;
        tui.esc_ms = hal_ms();
        return true;
    }
    if(b == 0x0C) { /* Ctrl-L: paint afresh, and ask for the size again */
        static const char ask[] = "\x1b[999;999H\x1b[6n";
        console_write(ask, sizeof(ask) - 1u);
        repaint();
        tui.dirty = true;
        return true;
    }
    return press(b);
}

void tui_event(uint8_t type, const void* payload, size_t len) {
    if(!tui.active) return;
    if(type == NP_EVT_CAPS || type == NP_EVT_SETTINGS) {
        tui.dirty = true;
        return;
    }
    if(type == NP_EVT_DONE && len == sizeof(NpDone)) {
        const NpDone* d = payload;
        if(d->task != tui.task) return; /* the one this one replaced */
        tui.running = false;
        tui.result = d->result;
        tui.dirty = true;
        const ResultBook* bk = suite_book();
        if((d->task == NpTaskRunAll || d->task == NpTaskLlmDump) && d->result != NpResultStopped) {
            tui.pages = bk->page_count;
            memcpy(tui.page_kind, bk->page_kinds, sizeof(tui.page_kind));
        }
        if(d->task == NpTaskLlmDump && tui.pages) show_prompt();
        return;
    }
    if(!tui.running) return;
    if(type == NP_EVT_REPORT) {
        size_t n = len < NP_REPORT_MAX ? len : NP_REPORT_MAX;
        memcpy(text, payload, n);
        text[n] = 0;
        tui.view = NpViewText;
        tui.dirty = true;
        return;
    }
    uint8_t v = np_results_take(&res, type, payload, len);
    if(v < NpViewCount) {
        tui.view = v;
        tui.dirty = true;
    }
}
