#include "result_view.h"
#include "tdr_draw.h"
#include "../proto/nuts_fmt.h"
#include "../proto/nuts_options.h"

#include <furi.h>
#include <gui/elements.h>
#include <stdio.h>
#include <string.h>

#define MAX_PAGES  10u
#define TEXT_LINES 5u

struct ResultView {
    View* view;
    ResultViewCallback callback, save;
    void* context;
};

typedef struct {
    uint8_t task;
    bool running, feet;
    uint8_t result;
    uint32_t started;
    uint8_t view; /* NpView of the single test */
    uint8_t sub, subs; /* screen of the result; for text, its first line */
    uint8_t page, pages;
    const NpPage* page_data;
    NpResults res;
    char text[NP_REPORT_MAX + 1];
    char toast[32];
    uint32_t toast_until;
} ResultModel;

static const char pair_letter[4] = {'A', 'B', 'C', 'D'};

/* ---- parts ---------------------------------------------------------------- */

static void text_at(Canvas* c, int32_t x, int32_t y, const char* s) {
    canvas_draw_str(c, x, y, s);
}

static void text_right(Canvas* c, int32_t x, int32_t y, const char* s) {
    canvas_draw_str_aligned(c, x, y, AlignRight, AlignBottom, s);
}

static void fixed1(char* b, size_t cap, int32_t v_x10) {
    int32_t a = v_x10 < 0 ? -v_x10 : v_x10;
    snprintf(b, cap, "%s%ld.%ld", v_x10 < 0 ? "-" : "", (long)(a / 10), (long)(a % 10));
}

/* good: thick; fair: dotted; poor: thin */
static void zone_dot(Canvas* c, int32_t x, int32_t y, NpZone z) {
    if(z == NpZoneGood) {
        canvas_draw_line(c, x, y - 1, x, y + 1);
    } else if(z == NpZoneFair) {
        if(x & 1) {
            canvas_draw_dot(c, x, y);
        } else {
            canvas_draw_dot(c, x, y - 1);
            canvas_draw_dot(c, x, y + 1);
        }
    } else {
        canvas_draw_dot(c, x, y);
    }
}

static void scale(Canvas* c, int32_t x, int32_t y, int32_t w, const NpRange* r, int32_t v) {
    for(int32_t i = 0; i < w; i++)
        zone_dot(c, x + i, y, np_zone(r, r->min + (int32_t)(r->max - r->min) * i / (w - 1)));
    int32_t m = x + np_scale(r, v, w - 1);
    for(int32_t i = m < 2 ? -m : -2; i <= 2; i++) { /* a line from left of the screen would wrap around */
        canvas_draw_dot(c, m + i, y - 5);
        if(i >= -1 && i <= 1) canvas_draw_dot(c, m + i, y - 4);
    }
    canvas_draw_line(c, m, y - 3, m, y + 2);
}

#define NOT_YET INT32_MIN

/* four pairs on their scales, and what the line styles mean */
static void pair_scales(Canvas* c, const int32_t v[4], const NpRange* r) {
    char b[12];
    for(int i = 0; i < 4; i++) {
        int32_t y = 21 + i * 10;
        char l[2] = {pair_letter[i], 0};
        text_at(c, 0, y, l);
        if(v[i] == NOT_YET) {
            text_right(c, 121, y, "-");
            continue;
        }
        scale(c, 9, y - 2, 84, r, v[i]);
        fixed1(b, sizeof(b), v[i]);
        text_right(c, 121, y, b);
    }
    static const char* const n[3] = {"good", "fair", "poor"};
    for(int z = 0; z < 3; z++) {
        for(int32_t x = 0; x < 9; x++) zone_dot(c, 4 + z * 40 + x, 60, (NpZone)z);
        text_at(c, 16 + z * 40, 63, n[z]);
    }
}

static void progress(Canvas* c, int32_t x, int32_t y, int32_t w, uint32_t at, uint32_t of) {
    canvas_draw_frame(c, x, y, w, 5);
    if(at > of) at = of;
    if(of) canvas_draw_box(c, x, y, (size_t)((uint64_t)at * (uint32_t)w / of), 5);
}

static void big(Canvas* c, int32_t x, int32_t y, const char* s, const char* unit) {
    canvas_set_font(c, FontBigNumbers);
    text_at(c, x, y, s);
    int32_t w = canvas_string_width(c, s);
    canvas_set_font(c, FontSecondary);
    if(unit) text_at(c, x + w + 2, y, unit);
}

/* "name   value" right aligned */
/* cut the end off until it fits */
static void fit(Canvas* c, char* b, int32_t w) {
    size_t n = strlen(b);
    while(n && canvas_string_width(c, b) > w) b[--n] = 0;
}

static void field(Canvas* c, int32_t x0, int32_t x1, int32_t y, const char* name, const char* value) {
    char b[44];
    strlcpy(b, value, sizeof(b));
    text_at(c, x0, y, name);
    fit(c, b, x1 - x0 - canvas_string_width(c, name) - 4);
    text_right(c, x1, y, b);
}

/* ---- results ------------------------------------------------------------- */
/* Each draws its screen `sub` below the header (y 13..63) and returns how many it has; a
 * title of its own goes to `title`. full: the whole display, no header. */

typedef struct {
    const char* title;
    bool full;
} Head;

static uint8_t draw_link(Canvas* c, const ResultModel* m, uint8_t sub, Head* h) {
    const NpMetrics* t = &m->res.link;
    bool up = (t->flags & NP_METRIC_LINK_UP) != 0;
    bool snr = (t->flags & (NP_METRIC_SNR | NP_METRIC_ABS_SNR)) != 0, skew = (t->flags & NP_METRIC_SKEW) != 0;
    bool light = (t->flags & NP_METRIC_OPTICAL) != 0, temp = (t->flags & NP_METRIC_DIE_TEMP) != 0;
    uint8_t n = (uint8_t)(1 + snr + skew + temp);
    if(!c) return n;
    char b[40], d[24];
    if(sub && !snr) sub++;
    if(sub > 1 && !skew) sub++;
    if(sub == 0) {
        canvas_set_font(c, FontPrimary);
        text_at(c, 0, 22, up ? np_speed_name(t->link_mbps) : np_link_down(t));
        canvas_set_font(c, FontSecondary);
        if(up) {
            snprintf(b, sizeof(b), "%s%s", t->full_duplex ? "Full" : "HALF duplex",
                     t->master < 0 ? "" : t->master ? "  Master" : "  Slave");
            text_right(c, 121, 22, b);
        }
        if(light) {
            if(!up && np_link_note(t)) text_right(c, 121, 22, np_link_note(t));
            if(!(t->flags & NP_METRIC_DOM)) {
                text_at(c, 0, 36, "The module does not measure");
                text_at(c, 0, 46, "its light");
                return n;
            }
            bool in = t->dom_rx_dbm_x10 != INT16_MIN, out = t->dom_tx_dbm_x10 != INT16_MIN;
            fixed1(b, sizeof(b), t->dom_rx_dbm_x10);
            field(c, 0, 121, 35, "Light in dBm", in ? b : "none");
            NpRange lr = np_range_light(t);
            scale(c, 0, 45, 121, &lr, in ? t->dom_rx_dbm_x10 : lr.min);
            fixed1(b, sizeof(b), t->dom_tx_dbm_x10);
            field(c, 0, 121, 60, "Light out dBm", out ? b : "none");
            return n;
        }
        np_speeds_text(b, sizeof(b), t->supported);
        field(c, 0, 121, 32, "Here", b);
        np_speeds_text(b, sizeof(b), t->lp_adv);
        if(t->lp_adv) field(c, 0, 121, 42, "Far", b);
        b[0] = 0;
        if(t->flags & NP_METRIC_ACTIVE_LEN) {
            np_fmt_cable_length(d, sizeof(d), t->active_len_m, m->feet);
            field(c, 0, 121, 52, "Length", d);
        }
        static const char* const map[4] = {"BADC", "ABDC", "BACD", "ABCD"};
        if((up || (t->flags & NP_METRIC_SLOWER)) && np_link_note(t)) {
            text_at(c, 0, 62, np_link_note(t));
        } else if(up && (t->pair_map != 0xFF || t->polarity_rev)) {
            snprintf(b, sizeof(b), "%s", t->pair_map != 0xFF ? map[t->pair_map & 3] : "");
            if(t->polarity_rev) {
                size_t k = strlen(b);
                k += (size_t)snprintf(b + k, sizeof(b) - k, "  swapped ");
                for(int i = 0; i < 4 && k + 1 < sizeof(b); i++)
                    if(t->polarity_rev >> i & 1u) b[k++] = pair_letter[i];
                b[k] = 0;
            }
            field(c, 0, 121, 62, "Wiring", b);
        }
    } else if(sub == 1) {
        bool margin = (t->flags & NP_METRIC_SNR) != 0;
        int32_t v[4];
        for(int i = 0; i < 4; i++) v[i] = margin ? t->snr_db_x10[i] : t->abs_snr_db_x10[i];
        h->title = margin ? "SNR margin dB" : "SNR dB";
        pair_scales(c, v, margin ? &np_range_snr : &np_range_abs_snr);
    } else if(sub == 2) {
        int32_t v[4];
        for(int i = 0; i < 4; i++) v[i] = t->skew_x10[i];
        h->title = "Skew ns";
        pair_scales(c, v, &np_range_skew);
    } else {
        h->title = "Module";
        int32_t y = 24;
        if(t->flags & NP_METRIC_DIE_TEMP) {
            fixed1(b, sizeof(b), t->die_temp_c_x10);
            field(c, 0, 121, y, "PHY temp C", b);
            scale(c, 0, y + 9, 121, &np_range_die, t->die_temp_c_x10);
        }
    }
    return n;
}

static uint8_t draw_ber(Canvas* c, const ResultModel* m, uint8_t sub, Head* h) {
    const NpBer* r = &m->res.ber;
    uint8_t n = (uint8_t)(1 + (r->ldpc_avg_x1000 != 0) + (r->snr_valid != 0));
    if(!c) return n;
    char b[24];
    if(!r->total_s) {
        text_at(c, 0, 24, "The module counts no bit");
        snprintf(b, sizeof(b), "errors at %s", np_speed_name(r->mbps));
        text_at(c, 0, 34, b);
        text_at(c, 0, 48, "Packet Loss checks such a");
        text_at(c, 0, 58, "link, with a second nuts");
        return n;
    }
    if(sub && !r->ldpc_avg_x1000) sub++;
    if(sub == 0) {
        snprintf(b, sizeof(b), "%lu", (unsigned long)r->errors);
        big(c, 0, 30, b, r->errors == 1 ? "error" : "errors");
        text_right(c, 121, 21, np_speed_name(r->mbps));
        nuts_fmt_ber(b, sizeof(b), r->errors, (uint64_t)r->mbps * 1000000u * (r->elapsed_s ? r->elapsed_s : 1u));
        text_right(c, 121, 31, b);
        snprintf(b, sizeof(b), "%u / %u s", r->elapsed_s, r->total_s);
        if(r->drops) {
            char d[24];
            snprintf(d, sizeof(d), "%lu link drops", (unsigned long)r->drops);
            text_at(c, 0, 41, d);
        }
        text_right(c, 121, 41, b);
        progress(c, 0, 44, 122, r->elapsed_s, r->total_s);
        uint8_t top = 1;
        for(int i = 0; i < r->log_n; i++)
            if(r->log[i] > top) top = r->log[i];
        for(int i = 0; i < r->log_n; i++) {
            int32_t e = r->log[i] ? 2 + r->log[i] * 10 / top : 0;
            if(e) canvas_draw_box(c, i * 2, 63 - e, 2, (size_t)e);
            canvas_draw_dot(c, i * 2, 63);
        }
    } else if(sub == 1) {
        static const char* const names[4] = {"2", "3", "4", "5+"};
        h->title = "Decoder passes";
        snprintf(b, sizeof(b), "%u.%02u", r->ldpc_avg_x1000 / 1000u, r->ldpc_avg_x1000 % 1000u / 10u);
        text_at(c, 0, 22, "Avg");
        scale(c, 20, 20, 78, &np_range_ldpc, r->ldpc_avg_x1000);
        text_right(c, 121, 22, b);
        for(int i = 0; i < 4; i++) {
            int32_t y = 33 + i * 10;
            uint32_t ppm = r->ldpc_ppm[i], lg = 0;
            for(uint32_t x = ppm; x; x /= 2u) lg++;
            text_at(c, 0, y, names[i]);
            canvas_draw_box(c, 14, y - 6, (size_t)(lg * 3), 5);
            if(ppm >= 10000u)
                snprintf(b, sizeof(b), "%lu.%lu%%", (unsigned long)(ppm / 10000u), (unsigned long)(ppm / 1000u % 10u));
            else
                snprintf(b, sizeof(b), "%lu ppm", (unsigned long)ppm);
            text_right(c, 121, y, b);
        }
    } else {
        int32_t v[4];
        for(int i = 0; i < 4; i++) v[i] = r->snr_db_x10[i];
        h->title = "SNR margin dB";
        pair_scales(c, v, &np_range_snr);
    }
    return n;
}

static uint8_t draw_tdr(Canvas* c, const ResultModel* m, uint8_t sub, Head* h) {
    const NpTdr* t = &m->res.tdr;
    if(!t->valid) {
        if(c) text_at(c, 0, 24, t->msg[0] ? t->msg : t->busy ? "Testing" : "No result");
        return 1;
    }
    uint8_t n = t->trace_len ? 6 : t->busy ? 1 : 2; /* the waveform comes after the table */
    if(!c) return n;
    char b[16];
    if(sub == 0) {
        if(t->busy) h->title = t->msg[0] ? t->msg : "TDR waveform";
        for(int i = 0; i < 4; i++) {
            const NpTdrPair* p = &t->pair[i];
            int32_t y = 23 + i * 12;
            static const char* const pins[4] = {"A 1,2", "B 3,6", "C 4,5", "D 7,8"};
            text_at(c, 0, y, pins[i]);
            bool bad = p->status != NpTdrOk;
            const char* s = np_tdr_name(p->status);
            if(bad) {
                canvas_draw_box(c, 34, y - 9, canvas_string_width(c, s) + 5, 11);
                canvas_set_color(c, ColorWhite);
            }
            text_at(c, 37, y, s);
            canvas_set_color(c, ColorBlack);
            if(p->distance_dm) {
                np_fmt_dist(b, sizeof(b), p->distance_dm, m->feet);
                text_right(c, 121, y, b);
            }
        }
    } else {
        h->full = true;
        uint8_t zoom = sub == 1 ? 4 : (uint8_t)(sub - 2);
        int32_t top = 0;
        if(zoom < 4) {
            const NpTdrPair* p = &t->pair[zoom];
            np_fmt_dist(b, sizeof(b), p->distance_dm, m->feet);
            char s[36];
            snprintf(s, sizeof(s), "%c  %s", pair_letter[zoom], np_tdr_name(p->status));
            text_at(c, 0, 8, s);
            if(p->distance_dm) text_right(c, 121, 8, b);
            top = 10;
        }
        tdr_draw_waveform(c, t, m->feet, zoom, top, 54);
    }
    return n;
}

static uint8_t draw_loss(Canvas* c, const ResultModel* m, uint8_t sub, Head* h) {
    const NpLoss* r = &m->res.loss;
    if(!c) return r->done ? 2 : 1;
    char b[32];
    if(sub == 0) {
        uint32_t lost = r->lost_out + r->lost_back + r->corrupted;
        snprintf(b, sizeof(b), "%lu", (unsigned long)lost);
        big(c, 0, 30, b, "lost");
        text_right(c, 121, 21, np_speed_name(r->mbps));
        memcpy(b, "of ", 4);
        nuts_fmt_count(b + 3, sizeof(b) - 3u, r->sent);
        text_right(c, 121, 31, b);
        if(r->rtt_avg_us) {
            nuts_fmt_rtt(b, sizeof(b), r->rtt_avg_us);
            field(c, 0, 121, 42, "Round trip", b);
        }
        if(r->rate_mbit) {
            snprintf(b, sizeof(b), "%lu Mbit/s", (unsigned long)r->rate_mbit);
            field(c, 0, 121, 52, "Rate", b);
        }
        if(r->total_s) progress(c, 0, 57, 122, r->elapsed_s, r->total_s);
    } else {
        h->title = "Where lost";
        const uint32_t v[3] = {r->lost_out, r->lost_back, r->corrupted};
        static const char* const n[3] = {"Way out", "Way back", "Corrupted"};
        for(int i = 0; i < 3; i++) {
            snprintf(b, sizeof(b), "%lu", (unsigned long)v[i]);
            field(c, 0, 121, 22 + i * 10, n[i], b);
        }
        if(r->err_here >= 0 || r->err_far >= 0) {
            char x[12] = "-", y[12] = "-";
            if(r->err_here >= 0) snprintf(x, sizeof(x), "%ld", (long)r->err_here);
            if(r->err_far >= 0) snprintf(y, sizeof(y), "%ld", (long)r->err_far);
            snprintf(b, sizeof(b), "%s / %s", x, y);
            field(c, 0, 121, 52, "Errors here/far", b);
        }
        snprintf(b, sizeof(b), "%lu", (unsigned long)r->drops);
        field(c, 0, 121, 62, "Link drops", b);
    }
    return r->done ? 2 : 1;
}

static uint8_t draw_bert(Canvas* c, const ResultModel* m, uint8_t sub, Head* h) {
    const NpBert* r = &m->res.bert;
    uint8_t n = r->ldpc_avg_x1000 ? 2 : 1;
    if(!c) return n;
    char b[24];
    if(sub == 0) {
        snprintf(b, sizeof(b), "%lu", (unsigned long)np_bert_bad(r));
        big(c, 0, 30, b, "bad frames");
        text_right(c, 121, 21, np_speed_name(r->mbps));
        if(!r->done) {
            field(c, 0, 121, 42, "Sent", nuts_fmt_count(b, sizeof(b), r->sent));
            snprintf(b, sizeof(b), "%lu / %u s", (unsigned long)(r->ms / 1000u), r->total_s);
            field(c, 0, 121, 52, "Time", b);
            progress(c, 0, 57, 122, r->ms / 100u, r->total_s * 10u);
            return n;
        }
        field(c, 0, 121, 42, "Way out", r->far_ok ? nuts_fmt_count(b, sizeof(b), r->sent) : "unknown");
        field(c, 0, 121, 52, "Way back", nuts_fmt_count(b, sizeof(b), r->sent_back));
        char x[12] = "-";
        if(r->far_ok) snprintf(x, sizeof(x), "%lu", (unsigned long)r->bad_out);
        snprintf(b, sizeof(b), "%s / %lu", x, (unsigned long)r->bad_back);
        field(c, 0, 121, 62, "Bad out/back", b);
    } else {
        h->title = "Decoder passes";
        snprintf(b, sizeof(b), "%u.%02u", r->ldpc_avg_x1000 / 1000u, r->ldpc_avg_x1000 % 1000u / 10u);
        big(c, 0, 34, b, "a frame");
        scale(c, 0, 48, 121, &np_range_ldpc, r->ldpc_avg_x1000);
    }
    return n;
}

static uint8_t draw_xtalk(Canvas* c, const ResultModel* m, uint8_t sub, Head* h) {
    const NpXtalk* x = &m->res.xtalk;
    if(!c) return 2;
    char b[24];
    if(sub == 0 && x->freqs) {
        uint8_t wp, wf;
        if(np_xtalk_worst(x, &wp, &wf)) {
            snprintf(b, sizeof(b), "%s %ddBm %uM", np_xtalk_pair(wp), x->dbm[wp][wf], x->mhz[wf]);
            canvas_set_font(c, FontSecondary);
            text_at(c, 0, 8, "Worst");
            text_right(c, 121, 8, b);
            canvas_draw_line(c, 0, 10, 121, 10);
            h->full = true;
        }
        /* every pair combination over frequency; dots: where fair and poor begin */
        const int32_t x0 = 15, x1 = 121, y0 = 13, y1 = 54;
        const int32_t f0 = x->mhz[0], f1 = 250;
#define XT_X(mhz) (x0 + ((int32_t)(mhz) - f0) * (x1 - x0) / (f1 - f0))
#define XT_Y(dbm) (y0 + ((int32_t)(dbm)) * (y1 - y0) / NP_NEXT_MIN_DBM)
        canvas_draw_line(c, x0, y0, x0, y1);
        canvas_draw_line(c, x0, y1, x1, y1);
        text_right(c, x0 - 1, y0 + 6, "0");
        text_right(c, x0 - 1, y1, "-70");
        for(int32_t px = x0 + 2; px <= x1; px++) {
            NpRange r = np_range_next((uint16_t)(f0 + (px - x0) * (f1 - f0) / (x1 - x0)));
            if(px % 4 == 0) canvas_draw_dot(c, px, XT_Y(r.fair));
            if(px % 4 != 0 && px % 2) canvas_draw_dot(c, px, XT_Y(r.poor));
        }
        for(int i = 0; i < 6; i++)
            for(int f = 1; f < x->freqs; f++)
                canvas_draw_line(c, XT_X(x->mhz[f - 1]), XT_Y(x->dbm[i][f - 1]), XT_X(x->mhz[f]), XT_Y(x->dbm[i][f]));
        snprintf(b, sizeof(b), "%u", x->mhz[0]);
        text_at(c, x0, 63, b);
        text_right(c, x1, 63, "250 MHz");
    } else {
        h->full = true;
        int32_t w = x->freqs > 4 ? 15 : 34;
        for(int f = 0; f < x->freqs; f++) {
            if(w == 15 && f % 2) continue; /* no room for all */
            snprintf(b, sizeof(b), "%u", x->mhz[f]);
            canvas_draw_str_aligned(c, 10 + f * (w == 15 ? 14 : w) + w / 2, 8, AlignCenter, AlignBottom, b);
        }
        for(int i = 0; i < 6; i++) {
            static const char* const n[6] = {"AB", "AC", "AD", "BC", "BD", "CD"};
            int32_t y = 17 + i * 9;
            canvas_set_font(c, FontSecondary);
            text_at(c, 0, y, n[i]);
            for(int f = 0; f < x->freqs; f++) {
                NpRange r = np_range_next(x->mhz[f]);
                NpZone z = np_zone(&r, x->dbm[i][f]);
                int32_t cx = 11 + f * (w - (w == 15 ? 1 : 0));
                snprintf(b, sizeof(b), "%d", -x->dbm[i][f]);
                if(z == NpZonePoor) {
                    canvas_draw_box(c, cx, y - 8, (size_t)(w - 2), 9);
                    canvas_set_color(c, ColorWhite);
                } else if(z == NpZoneFair) {
                    canvas_draw_frame(c, cx, y - 8, (size_t)(w - 2), 9);
                }
                canvas_draw_str_aligned(c, cx + w / 2, y, AlignCenter, AlignBottom, b);
                canvas_set_color(c, ColorBlack);
            }
        }
    }
    return 2;
}

static uint8_t draw_noise(Canvas* c, const ResultModel* m, uint8_t sub, Head* h) {
    const NpNoise* n = &m->res.noise;
    if(!c) return 2;
    if(sub == 0) {
        int32_t v[4];
        for(int i = 0; i < 4; i++) v[i] = n->done || n->min[i] || n->max[i] ? n->rms_x10[i] : NOT_YET;
        h->title = "Noise RMS";
        pair_scales(c, v, &np_range_noise);
        return 2;
    }
    h->full = true;
    int peak = 10;
    for(int p = 0; p < 4; p++)
        for(int i = 0; i < NP_NOISE_POINTS; i++) {
            int a = (n->wave[p][i] < 0 ? -n->wave[p][i] : n->wave[p][i]) * n->wave_div;
            if(a > peak) peak = a;
        }
    for(int p = 0; p < 4; p++) {
        char l[2] = {pair_letter[p], 0};
        int32_t mid = 8 + p * 16, ly = mid;
        text_at(c, 0, mid + 3, l);
        for(int i = 0; i < NP_NOISE_POINTS; i++) {
            int32_t px = 9 + i * 112 / (NP_NOISE_POINTS - 1);
            int32_t y = mid - n->wave[p][i] * n->wave_div * 7 / peak;
            if(i) canvas_draw_line(c, 9 + (i - 1) * 112 / (NP_NOISE_POINTS - 1), ly, px, y);
            ly = y;
        }
    }
    return 2;
}

static uint8_t draw_switch(Canvas* c, const ResultModel* m, uint8_t sub, Head* h) {
    const NpSwitch* s = &m->res.sw;
    if(!c) return s->proto ? 2 : 1;
    char b[44];
    if(!s->proto) {
        if(m->running) {
            snprintf(b, sizeof(b), "Listening %u s", s->waited_s);
            text_at(c, 0, 26, b);
            progress(c, 0, 31, 122, s->waited_s, 60);
            text_at(c, 0, 48, s->login ? "The port asks for an" : "LLDP comes every 30 s,");
            text_at(c, 0, 58, s->login ? "802.1X login" : "CDP every 60 s");
        } else {
            text_at(c, 0, 26, "No LLDP or CDP heard");
            if(s->login) text_at(c, 0, 38, "The port asks for an");
            if(s->login) text_at(c, 0, 48, "802.1X login");
        }
        return 1;
    }
    if(sub == 0) {
        h->title = s->proto == 3 ? "LLDP + CDP" : s->proto == 1 ? "Switch, LLDP" : "Switch, CDP";
        canvas_set_font(c, FontPrimary);
        snprintf(b, sizeof(b), "%.31s", s->name[0] ? s->name : "(no name)");
        if(canvas_string_width(c, b) > 121) canvas_set_font(c, FontSecondary);
        if(canvas_string_width(c, b) > 121 && strchr(b, '.')) *strchr(b, '.') = 0; /* the domain */
        fit(c, b, 121);
        text_at(c, 0, 22, b);
        canvas_set_font(c, FontSecondary);
        snprintf(b, sizeof(b), "%s", s->port);
        if(canvas_string_width(c, b) > 95) np_port_short(b, sizeof(b), s->port);
        field(c, 0, 121, 32, "Port", b);
        int32_t y = 42;
        if(s->vlan) {
            np_vlan_text(b, sizeof(b), s->vlan, s->vlan_name);
            field(c, 0, 121, y, "VLAN", b);
            y += 10;
        }
        if(s->voice_vlan) {
            snprintf(b, sizeof(b), "%u", s->voice_vlan);
            field(c, 0, 121, y, "Voice VLAN", b);
            y += 10;
        }
        if(s->has_poe) {
            if(!s->poe_on) snprintf(b, sizeof(b), "Off");
            else if(s->poe_dw) snprintf(b, sizeof(b), "%u.%u W", s->poe_dw / 10u, s->poe_dw % 10u);
            else snprintf(b, sizeof(b), "On");
            field(c, 0, 121, y, "PoE", b);
        }
    } else {
        h->title = "Switch, more";
        int32_t y = 22;
        if(s->platform[0]) {
            snprintf(b, sizeof(b), "%s", s->platform);
            fit(c, b, 121);
            text_at(c, 0, y, b);
            y += 10;
        }
        if(s->descr[0]) {
            field(c, 0, 121, y, "Label", s->descr);
            y += 10;
        }
        if(s->speed[0]) {
            field(c, 0, 121, y, "Speed", s->speed);
            y += 10;
        }
        if(s->mgmt_ip[0]) {
            nuts_fmt_ip(b, sizeof(b), s->mgmt_ip);
            field(c, 0, 121, y, "IP", b);
            y += 10;
        }
        snprintf(b, sizeof(b), "%02x:%02x:%02x:%02x:%02x:%02x", s->mac[0], s->mac[1], s->mac[2], s->mac[3], s->mac[4],
                 s->mac[5]);
        field(c, 0, 121, y, "MAC", b);
        if(s->login && y <= 52) field(c, 0, 121, y + 10, "Login", "802.1X");
    }
    return 2;
}

static uint8_t draw_net(Canvas* c, const ResultModel* m, uint8_t sub, Head* h) {
    const NpNet* n = &m->res.net;
    if(!c) return n->ok && (!n->is_static || n->vlan || n->login || n->dns[1][0] || n->conflict) ? 2 : 1;
    char b[32], ip[16];
    if(!n->ok) {
        text_at(c, 0, 26, n->error[0] ? n->error : "No address");
        if(n->vlan) {
            snprintf(b, sizeof(b), "Tried in VLAN %u", n->vlan);
            text_at(c, 0, 38, b);
        }
        if(n->login && !strstr(n->error, "802.1X")) text_at(c, 0, n->vlan ? 50 : 38, "Port asks for 802.1X login");
        return 1;
    }
    int32_t y = 22;
    if(sub == 0) {
        canvas_set_font(c, FontPrimary);
        if(n->ext_state) {
            nuts_fmt_ip(ip, sizeof(ip), n->ext_ip);
            text_at(c, 0, y, n->ext_state == 2 ? ip : n->ext_state == 1 ? "Asking" : "No answer");
            canvas_set_font(c, FontSecondary);
            nuts_fmt_ip(ip, sizeof(ip), n->ip);
            snprintf(b, sizeof(b), "%s/%u", ip, nuts_mask_to_prefix(n->mask));
            y += 12;
            field(c, 0, 121, y, "Local", b);
        } else {
            nuts_fmt_ip(ip, sizeof(ip), n->ip);
            snprintf(b, sizeof(b), "%s/%u", ip, nuts_mask_to_prefix(n->mask));
            text_at(c, 0, y, b);
            canvas_set_font(c, FontSecondary);
        }
        y += 10;
        nuts_fmt_ip(ip, sizeof(ip), n->gw);
        field(c, 0, 121, y, "Gateway", ip);
        y += 10;
        if(n->gw_rtt_us) {
            if(n->gw_rtt_us == UINT32_MAX) snprintf(b, sizeof(b), np_gw_outside(n) ? "not in this network" : "no answer");
            else nuts_fmt_rtt(b, sizeof(b), n->gw_rtt_us);
            field(c, 0, 121, y, "", b);
            y += 10;
        }
        nuts_fmt_ip(ip, sizeof(ip), n->dns[0]);
        field(c, 0, 121, y, "DNS", ip);
        y += 10;
        if(n->dns_state) {
            if(n->dns_state == NpDnsNoAnswer) snprintf(b, sizeof(b), "%s", np_dns_text(n->dns_state));
            else {
                nuts_fmt_rtt(ip, sizeof(ip), n->dns_rtt_us);
                snprintf(b, sizeof(b), "%s, %s", np_dns_text(n->dns_state), ip);
            }
            field(c, 0, 121, y, "", b);
            y += 10;
        }
        if(n->conflict && y <= 63) text_at(c, 0, y, "Address already in use!");
    } else {
        h->title = n->is_static ? "Static address" : "DHCP";
        if(n->vlan) {
            snprintf(b, sizeof(b), "%u, tagged", n->vlan);
            field(c, 0, 121, y, "VLAN", b);
            y += 10;
        }
        if(n->login) {
            field(c, 0, 121, y, "Login", "802.1X");
            y += 10;
        }
        if(n->dns[1][0]) {
            nuts_fmt_ip(ip, sizeof(ip), n->dns[1]);
            field(c, 0, 121, y, "DNS 2", ip);
            y += 10;
        }
        if(!n->is_static) {
            if(n->server[0]) {
                nuts_fmt_ip(ip, sizeof(ip), n->server);
                field(c, 0, 121, y, "Server", ip);
                y += 10;
            }
            snprintf(b, sizeof(b), "%lu %s", (unsigned long)(n->lease_s >= 3600u ? n->lease_s / 3600u : n->lease_s / 60u),
                     n->lease_s >= 3600u ? "h" : "min");
            field(c, 0, 121, y, "Lease", b);
            y += 10;
            if(n->domain[0]) field(c, 0, 121, y, "Domain", n->domain);
            y += 10;
        }
        if(n->conflict) {
            snprintf(b, sizeof(b), "%02x:%02x:%02x:%02x:%02x:%02x", n->conflict_mac[0], n->conflict_mac[1], n->conflict_mac[2],
                     n->conflict_mac[3], n->conflict_mac[4], n->conflict_mac[5]);
            field(c, 0, 121, y, "Used by", b);
        }
    }
    return 2;
}

static uint8_t draw_ping(Canvas* c, const ResultModel* m, uint8_t sub, Head* h) {
    const NpPing* r = &m->res.ping;
    if(!c) return r->received ? 2 : 1;
    char b[24];
    if(sub == 0) {
        if(r->last_us == UINT32_MAX) {
            canvas_set_font(c, FontPrimary);
            text_at(c, 0, 26, "No answer");
            canvas_set_font(c, FontSecondary);
        } else {
            uint32_t us = r->last_us;
            if(us < 10000u) snprintf(b, sizeof(b), "%lu.%02lu", (unsigned long)(us / 1000u), (unsigned long)(us % 1000u / 10u));
            else snprintf(b, sizeof(b), "%lu", (unsigned long)(us / 1000u));
            big(c, 0, 29, b, "ms");
        }
        nuts_fmt_ip(b, sizeof(b), r->dst);
        text_right(c, 121, 21, b);
        snprintf(b, sizeof(b), "%lu/%lu lost", (unsigned long)(r->sent - r->received), (unsigned long)r->sent);
        text_right(c, 121, 31, b);
        uint32_t top = 10;
        for(int i = 0; i < r->log_n; i++)
            if(r->log[i] != NP_PING_LOST && r->log[i] > top) top = r->log[i];
        /* the last minute, a bar each; a lost one is a dotted line all the way up */
        for(int i = 0; i < r->log_n; i++) {
            int32_t x = 122 - (r->log_n - i) * 2;
            if(r->log[i] == NP_PING_LOST) {
                for(int32_t y = 35; y < 64; y += 2) canvas_draw_dot(c, x, y);
                continue;
            }
            int32_t e = 1 + (int32_t)((uint32_t)r->log[i] * 27u / top);
            canvas_draw_line(c, x, 63, x, 64 - e);
        }
    } else {
        h->title = "Ping times";
        const uint32_t v[4] = {r->min_us, r->avg_us, r->max_us, r->jitter_us};
        static const char* const n[4] = {"Shortest", "Average", "Longest", "Jitter"};
        for(int i = 0; i < 4; i++) {
            nuts_fmt_rtt(b, sizeof(b), v[i]);
            field(c, 0, 121, 22 + i * 10, n[i], b);
        }
        snprintf(b, sizeof(b), "%u", r->ttl);
        field(c, 0, 121, 62, "TTL", b);
    }
    return 2;
}

static uint8_t draw_talkers(Canvas* c, const ResultModel* m, uint8_t sub, Head* h) {
    const NpTalkers* r = &m->res.talk;
    if(!c) return 3;
    char b[28];
    if(sub == 0) {
        h->title = "Top talkers";
        if(!r->rows) text_at(c, 0, 24, "No IPv4 traffic yet");
        for(int i = 0; i < r->rows && i < 5; i++) {
            int32_t y = 22 + i * 10;
            nuts_fmt_ip(b, sizeof(b), r->row[i].ip);
            text_at(c, 0, y, b);
            nuts_fmt_bytes(b, sizeof(b), r->row[i].bytes);
            text_right(c, 101, y, b);
            uint32_t w = r->row[0].bytes ? (uint32_t)((uint64_t)r->row[i].bytes * 18u / r->row[0].bytes) : 0;
            canvas_draw_box(c, 104, y - 6, w ? w : 1u, 5);
        }
    } else if(sub == 2) {
        h->title = "VLAN tags";
        if(!r->vlan_count) text_at(c, 0, 24, r->frames ? "None: all untagged" : "No frames yet");
        for(int i = 0; i < r->vlan_count && i < 6; i++) {
            snprintf(b, sizeof(b), "%u", r->vlan[i]);
            text_at(c, (i / 3) * 60, 24 + (i % 3) * 12, b);
        }
    } else {
        h->title = "Traffic mix";
        const uint32_t v[6] = {r->ipv4, r->ipv6, r->arp, r->stp, r->lldp_cdp, r->other};
        static const char* const n[6] = {"IPv4", "IPv6", "ARP", "STP", "LLDP", "Other"};
        for(int i = 0; i < 6; i++) {
            int32_t y = 20 + i * 8;
            text_at(c, 0, y, n[i]);
            canvas_draw_box(c, 28, y - 6, r->frames ? (size_t)((uint64_t)v[i] * 50u / r->frames + (v[i] ? 1 : 0)) : 0, 5);
            text_right(c, 121, y, nuts_fmt_count(b, sizeof(b), v[i]));
        }
    }
    return 3;
}

static uint8_t draw_dns(Canvas* c, const ResultModel* m, uint8_t sub, Head* h) {
    const NpDns* r = &m->res.dns;
    UNUSED(sub);
    UNUSED(h);
    if(!c) return 1;
    char b[24];
    text_at(c, 0, 20, NP_DNS_NAME);
    if(r->vlan) {
        snprintf(b, sizeof(b), "VLAN %u", r->vlan);
        text_right(c, 121, 20, b);
    }
    for(uint8_t i = 0; i < r->n && i < 2; i++) {
        int32_t y = 32 + i * 21;
        nuts_fmt_ip(b, sizeof(b), r->row[i].ip);
        text_at(c, 0, y, b);
        text_right(c, 121, y, np_dns_text(r->row[i].state));
        if(!r->row[i].state || r->row[i].state == NpDnsNoAnswer) continue;
        if(r->row[i].state == NpDnsOk) {
            nuts_fmt_ip(b, sizeof(b), r->row[i].answer);
            text_at(c, 6, y + 9, b);
        }
        nuts_fmt_rtt(b, sizeof(b), r->row[i].rtt_us);
        text_right(c, 121, y + 9, b);
    }
    return 1;
}

static uint8_t draw_watch(Canvas* c, const ResultModel* m, uint8_t sub, Head* h) {
    const NpWatch* w = &m->res.watch;
    const uint8_t rows = 5;
    uint8_t n = (uint8_t)(2 + (w->ev_n + rows - 1) / rows);
    if(!c) return n;
    char b[32], t[20];
    if(sub == 0) {
        snprintf(b, sizeof(b), "%lu", (unsigned long)w->drops);
        big(c, 0, 30, b, w->drops == 1 ? "drop" : "drops");
        text_right(c, 121, 21, w->up ? np_speed_name(w->mbps) : "Link down");
        if(w->counts || w->errors) snprintf(b, sizeof(b), "%lu error%s", (unsigned long)w->errors, w->errors == 1 ? "" : "s");
        else snprintf(b, sizeof(b), "no counter");
        text_right(c, 121, 31, b);
        /* the whole run: margin as height, a drop all the way up, errors as dots above */
        for(int i = 0; i < w->log_n; i++) {
            int32_t x = i * 2;
            if(w->log[i] & NP_WATCH_DOWN) {
                for(int32_t y = 36; y < 63; y += 2) canvas_draw_dot(c, x, y);
                continue;
            }
            int32_t e = w->snr_log[i] == NP_WATCH_NO_SNR ? 2 : 2 + np_scale(&np_range_snr, w->snr_log[i], 16);
            canvas_draw_line(c, x, 62, x, 63 - e);
            if(w->log[i]) canvas_draw_box(c, x - (x ? 1 : 0), 37, 3, 3);
        }
        canvas_draw_line(c, 0, 63, 121, 63);
    } else if(sub == 1) {
        h->title = "Watch, more";
        int32_t y = 22;
        np_duration(b, sizeof(b), w->elapsed_s);
        field(c, 0, 121, y, "Time", b);
        if(w->down_ds) {
            snprintf(b, sizeof(b), "%lu.%lu s", (unsigned long)(w->down_ds / 10u), (unsigned long)(w->down_ds % 10u));
            field(c, 0, 121, y += 10, "Without link", b);
        }
        bool snr = false;
        for(int i = 0; i < w->log_n; i++) snr |= w->snr_log[i] != NP_WATCH_NO_SNR;
        if(snr) {
            fixed1(b, sizeof(b), w->snr_min_x10);
            strlcat(b, " dB", sizeof(b));
            field(c, 0, 121, y += 10, "Lowest margin", b);
        }
        if(w->temp_valid) {
            fixed1(b, sizeof(b), w->temp_max_x10);
            strlcat(b, " C", sizeof(b));
            field(c, 0, 121, y += 10, "Hottest", b);
        }
        snprintf(b, sizeof(b), "%u", w->ev_total);
        field(c, 0, 121, y + 10, "Events", b);
    } else {
        h->title = "Events";
        for(uint8_t k = 0; k < rows; k++) { /* the newest first */
            int i = w->ev_n - 1 - (sub - 2) * rows - k;
            if(i < 0) break;
            np_duration(t, sizeof(t), w->ev[i].at_s);
            np_watch_text(b, sizeof(b), w, (uint8_t)i);
            text_at(c, 0, 21 + k * 10, t);
            fit(c, b, 121 - canvas_string_width(c, t) - 4);
            text_right(c, 121, 21 + k * 10, b);
        }
    }
    return n;
}

/* wrapped text from line `from`; returns the number of lines (c NULL: not measured) */
static uint8_t draw_text(Canvas* c, const char* p, uint8_t from) {
    uint8_t total = 0;
    while(*p && total < 64u) {
        char line[48];
        size_t best = 0, space = 0, k = 0;
        while(p[k] && p[k] != '\n' && k < sizeof(line) - 1u) {
            line[k] = p[k];
            line[k + 1] = 0;
            if(canvas_string_width(c, line) > 121) break;
            if(p[k] == ' ') space = k;
            best = ++k;
        }
        bool wrapped = p[best] && p[best] != '\n';
        if(wrapped && !best) best = 1;
        if(wrapped && space) best = space;
        memcpy(line, p, best);
        line[best] = 0;
        if(total >= from && total < from + TEXT_LINES) text_at(c, 0, 22 + (total - from) * 10, line);
        total++;
        p += best;
        if(*p == '\n') p++;
        else
            while(*p == ' ') p++;
    }
    return total;
}

static uint8_t draw_summary(Canvas* c, const ResultModel* m, uint8_t from) {
    uint8_t n = (uint8_t)(m->pages - 1u);
    for(uint8_t i = from; i < n && i < from + TEXT_LINES; i++) {
        const NpPage* pg = &m->page_data[i + 1u];
        int32_t y = 22 + (i - from) * 10;
        NpSummary o;
        np_summary(&m->res, pg->kind, m->feet, &o);
        if(o.tone == NpToneBad) canvas_draw_disc(c, 2, y - 3, 2);
        else if(o.tone == NpToneFair) canvas_draw_circle(c, 2, y - 3, 2);
        char t[24], v[24];
        strlcpy(t, pg->title, sizeof(t));
        text_at(c, 7, y, t);
        strlcpy(v, o.text, sizeof(v));
        while(v[0] && canvas_string_width(c, t) + canvas_string_width(c, v) > 110) v[strlen(v) - 1u] = 0;
        text_right(c, 121, y, v);
    }
    return n;
}

static uint8_t (*const draws[NpViewCount])(Canvas*, const ResultModel*, uint8_t, Head*) = {
    [NpViewLink] = draw_link,     [NpViewBer] = draw_ber,       [NpViewTdr] = draw_tdr, [NpViewLoss] = draw_loss,
    [NpViewBert] = draw_bert,     [NpViewXtalk] = draw_xtalk,   [NpViewNoise] = draw_noise,
    [NpViewSwitch] = draw_switch, [NpViewNet] = draw_net,       [NpViewPing] = draw_ping,
    [NpViewTalkers] = draw_talkers, [NpViewDns] = draw_dns, [NpViewWatch] = draw_watch,
};

/* ---- the screen ----------------------------------------------------------- */

static void draw_header(Canvas* c, const ResultModel* m, const char* title) {
    char b[16];
    canvas_set_font(c, FontPrimary);
    text_at(c, 0, 9, title);
    canvas_set_font(c, FontSecondary);
    if(m->running) {
        uint32_t s = (furi_get_tick() - m->started) / 1000u;
        snprintf(b, sizeof(b), "%lu s", (unsigned long)s);
        text_right(c, 121, 9, b);
        static const int8_t dx[8] = {0, 2, 3, 2, 0, -2, -3, -2}, dy[8] = {-3, -2, 0, 2, 3, 2, 0, -2};
        int k = (int)(furi_get_tick() / 125u % 8u);
        int32_t x = 121 - canvas_string_width(c, b) - 7;
        for(int i = 0; i < 8; i++) canvas_draw_dot(c, x + dx[i], 5 + dy[i]);
        canvas_draw_disc(c, x + dx[k], 5 + dy[k], 1);
    } else if(m->pages > 1u) {
        snprintf(b, sizeof(b), "%u/%u", m->page + 1u, m->pages);
        text_right(c, 121, 9, b);
    } else if(m->result == NpResultPass || m->result == NpResultFail) {
        const char* s = m->result == NpResultPass ? "PASS" : "FAIL";
        int32_t w = canvas_string_width(c, s) + 6;
        if(m->result == NpResultFail) {
            canvas_draw_rbox(c, 122 - w, 0, (size_t)w, 11, 2);
            canvas_set_color(c, ColorWhite);
        }
        text_right(c, 119, 9, s);
        canvas_set_color(c, ColorBlack);
    }
    canvas_draw_line(c, 0, 11, 121, 11);
}

static void result_view_draw(Canvas* c, void* model) {
    ResultModel* m = model;
    canvas_clear(c);
    canvas_set_font(c, FontSecondary);
    bool paged = !m->running && m->pages;
    const NpPage* pg = paged ? &m->page_data[m->page] : NULL;
    uint8_t v = paged ? np_page_view(&m->res, pg->kind) : m->view;
    char title[24];
    strlcpy(title, paged ? pg->title : np_task_name(m->task), sizeof(title));
    Head h = {.title = NULL, .full = false};
    uint8_t sub = m->sub;
    uint8_t last; /* the highest value of sub */
    if(v != NpViewText) {
        m->subs = draws[v](NULL, m, 0, &h);
        if(sub >= m->subs) sub = (uint8_t)(m->subs - 1u);
        draws[v](c, m, sub, &h);
        last = (uint8_t)(m->subs - 1u);
    } else if(paged && pg->kind == NpPageSummary) {
        m->subs = draw_summary(c, m, sub);
        last = m->subs > TEXT_LINES ? (uint8_t)(m->subs - TEXT_LINES) : 0;
    } else {
        const char* t = m->text;
        if(paged) {
            t = pg->body; /* terminated on arrival; no copy, the GUI's stack is small */
        } else { /* the test's name stands above already */
            const char* name = np_task_name(m->task);
            size_t n = strlen(name);
            if(strncmp(t, name, n) == 0 && t[n] == '\n') t += n + 1u;
        }
        m->subs = draw_text(c, t, sub);
        last = m->subs > TEXT_LINES ? (uint8_t)(m->subs - TEXT_LINES) : 0;
    }
    if(sub > last) sub = last;
    if(!m->running) m->sub = sub; /* while it runs, more may still come */
    m->subs = (uint8_t)(last + 1u);
    if(!h.full) draw_header(c, m, h.title ? h.title : title);
    if(last) elements_scrollbar_pos(c, 127, 0, 64, sub, (size_t)last + 1u);
    if(m->toast_until && (int32_t)(m->toast_until - furi_get_tick()) > 0) {
        int32_t w = canvas_string_width(c, m->toast) + 8;
        canvas_set_color(c, ColorWhite);
        canvas_draw_box(c, 60 - w / 2, 50, (size_t)w + 2, 14);
        canvas_set_color(c, ColorBlack);
        canvas_draw_rframe(c, 61 - w / 2, 51, (size_t)w, 13, 2);
        canvas_draw_str_aligned(c, 61, 61, AlignCenter, AlignBottom, m->toast);
    }
}

static bool result_view_input(InputEvent* event, void* context) {
    ResultView* instance = context;
    if(event->key == InputKeyOk && event->type == InputTypeLong) {
        if(instance->save && !result_view_running(instance)) instance->save(instance->context);
        return true;
    }
    if(event->type != InputTypeShort && event->type != InputTypeRepeat) return false;
    if(event->key == InputKeyBack) return false;
    if(event->key == InputKeyOk) {
        if(event->type == InputTypeShort && instance->callback) instance->callback(instance->context);
        return true;
    }
    with_view_model(
        instance->view,
        ResultModel * m,
        {
            m->toast_until = 0;
            bool paged = !m->running && m->pages > 1u;
            InputKey k = event->key;
            if(!paged && k == InputKeyLeft) k = InputKeyUp;
            if(!paged && k == InputKeyRight) k = InputKeyDown;
            if(k == InputKeyUp && m->sub) m->sub--;
            else if(k == InputKeyDown && m->sub + 1u < m->subs) m->sub++;
            else if(k == InputKeyLeft || k == InputKeyRight) {
                m->page = (uint8_t)((m->page + (k == InputKeyRight ? 1u : m->pages - 1u)) % m->pages);
                m->sub = 0;
            }
        },
        true);
    return true;
}

ResultView* result_view_alloc(void) {
    ResultView* instance = malloc(sizeof(ResultView));
    instance->callback = NULL;
    instance->context = NULL;
    instance->view = view_alloc();
    view_allocate_model(instance->view, ViewModelTypeLocking, sizeof(ResultModel));
    view_set_context(instance->view, instance);
    view_set_draw_callback(instance->view, result_view_draw);
    view_set_input_callback(instance->view, result_view_input);
    return instance;
}

void result_view_free(ResultView* instance) {
    view_free(instance->view);
    free(instance);
}

View* result_view_get_view(ResultView* instance) {
    return instance->view;
}

void result_view_set_callback(ResultView* instance, ResultViewCallback ok, ResultViewCallback save, void* context) {
    instance->callback = ok;
    instance->save = save;
    instance->context = context;
}

void result_view_start(ResultView* instance, uint8_t task, bool feet) {
    with_view_model(
        instance->view,
        ResultModel * m,
        {
            bool again = m->task == task && !m->pages;
            uint8_t sub = m->sub;
            memset(m, 0, sizeof(*m));
            m->task = task;
            m->feet = feet;
            m->running = true;
            m->started = furi_get_tick();
            if(again) m->sub = sub; /* run again: stay on the same screen of the result */
        },
        true);
}

void result_view_update(ResultView* instance, const NpResults* res, const char* text, uint8_t view) {
    with_view_model(
        instance->view,
        ResultModel * m,
        {
            m->res = *res;
            strlcpy(m->text, text, sizeof(m->text));
            m->view = view;
        },
        true);
}

void result_view_set_pages(ResultView* instance, const NpPage* pages, uint8_t count) {
    with_view_model(
        instance->view,
        ResultModel * m,
        {
            m->page_data = pages;
            m->pages = count < MAX_PAGES ? count : MAX_PAGES;
            m->page = 0;
            m->sub = 0;
        },
        true);
}

void result_view_done(ResultView* instance, uint8_t result) {
    with_view_model(
        instance->view,
        ResultModel * m,
        {
            m->running = false;
            m->result = result;
        },
        true);
}

bool result_view_running(ResultView* instance) {
    bool on = false;
    with_view_model(instance->view, ResultModel * m, { on = m->running; }, false);
    return on;
}

void result_view_message(ResultView* instance, const char* text) {
    with_view_model(
        instance->view,
        ResultModel * m,
        {
            m->running = false;
            m->view = NpViewText;
            m->pages = 0;
            m->result = NpResultInfo;
            strlcpy(m->text, text, sizeof(m->text));
        },
        true);
}

void result_view_toast(ResultView* instance, const char* text) {
    with_view_model(
        instance->view,
        ResultModel * m,
        {
            strlcpy(m->toast, text, sizeof(m->toast));
            m->toast_until = (furi_get_tick() + furi_ms_to_ticks(2500)) | 1u;
        },
        true);
}

void result_view_tick(ResultView* instance) {
    bool redraw = false;
    with_view_model(
        instance->view,
        ResultModel * m,
        {
            redraw = m->running || m->toast_until;
            if(m->toast_until && (int32_t)(m->toast_until - furi_get_tick()) <= 0) m->toast_until = 0;
        },
        false);
    with_view_model(instance->view, ResultModel * m, { UNUSED(m); }, redraw);
}
