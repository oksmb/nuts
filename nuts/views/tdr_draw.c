#include "tdr_draw.h"
#include "../proto/nuts_options.h"

#include <stdio.h>

#define X0 9
#define X1 121

static int32_t mag(int32_t v) {
    return v < 0 ? -v : v;
}

static void format_len(char* buf, size_t size, uint32_t dm, bool feet) {
    if(feet)
        snprintf(buf, size, "%luft", (unsigned long)((dm * 328u + 500u) / 1000u));
    else if(dm < 150u)
        snprintf(buf, size, "%lu.%lum", (unsigned long)(dm / 10u), (unsigned long)(dm % 10u));
    else
        snprintf(buf, size, "%lum", (unsigned long)((dm + 5u) / 10u));
}

/* one pair's reflections around `base`; the height is drawn as an area, the outline smooth */
static void draw_trace(Canvas* c, const int8_t* v, uint8_t first, uint8_t n, int32_t base, int32_t half, int32_t peak) {
    for(int32_t x = X0; x <= X1; x++) {
        int32_t at = (x - X0) * (n - 1) * 16 / (X1 - X0); /* sample, 4 bits of fraction */
        int32_t k = at / 16, f = at % 16;
        if(k < first) { /* the launched pulse covers this part: nothing to be seen */
            if((x & 1) == 0) canvas_draw_line(c, x, base - 1, x, base + 1);
            continue;
        }
        int32_t y = v[k] * (16 - f) + (k + 1 < n ? v[k + 1] * f : v[k] * f);
        int32_t dy = y * half / (peak * 16);
        if(dy > half) dy = half;
        if(dy < -half) dy = -half;
        if(dy) canvas_draw_line(c, x, base, x, base - dy);
        else if(x % 3 == 0) canvas_draw_dot(c, x, base);
    }
}

/* no waveform: a line to where the cable test found something, and a mark there */
static void draw_basic(Canvas* c, const NpTdrPair* p, int32_t base, int32_t half, uint32_t max_dm) {
    if(p->status == NpTdrOk || !p->distance_dm) {
        canvas_draw_line(c, X0, base, X1, base);
        return;
    }
    int32_t x = X0 + (int32_t)((uint32_t)p->distance_dm * (uint32_t)(X1 - X0) / max_dm);
    canvas_draw_line(c, X0, base, x, base);
    canvas_draw_line(c, x, base, x, p->amplitude < 0 ? base + half : base - half);
}

void tdr_draw_waveform(Canvas* c, const NpTdr* t, bool feet, uint8_t zoom, int32_t top, int32_t axis) {
    static const char name[4][2] = {"A", "B", "C", "D"};
    bool traced = t->trace_len > 1u && t->trace_step_dm;
    bool all = zoom >= 4u;
    uint8_t first = np_tdr_first(t), n = np_tdr_points(t); /* to just past the end of the cable */
    uint32_t max_dm = traced ? (uint32_t)(n - 1u) * t->trace_step_dm : np_tdr_end_dm(t) * 9u / 8u;
    if(!max_dm) max_dm = 100;

    canvas_set_font(c, FontSecondary);
    int32_t lane = all ? (axis - top - 1) / 4 : axis - top - 1;
    for(uint8_t p = 0; p < 4u; p++) {
        if(!all && p != zoom) continue;
        /* each pair by itself: its trace is relative to its own launch, which differs tenfold */
        int32_t peak = 18; /* at least: a clean cable stays flat */
        for(uint8_t k = first; traced && k < n; k++)
            if(mag(t->trace[p][k]) > peak) peak = mag(t->trace[p][k]);
        int32_t y0 = top + (all ? p * lane : 0), base = y0 + lane / 2, half = lane / 2 - 1;
        canvas_draw_str(c, 0, base + 3, name[p]);
        if(!all) {
            canvas_draw_str(c, 0, y0 + 9, "+");
            canvas_draw_str(c, 1, y0 + lane - 1, "-");
        }
        if(traced) draw_trace(c, t->trace[p], first, n, base, half, peak);
        else draw_basic(c, &t->pair[p], base, half, max_dm);
        uint32_t dm = t->pair[p].distance_dm; /* the end the cable test found */
        if(traced && dm && dm <= max_dm) {
            int32_t x = X0 + (int32_t)(dm * (uint32_t)(X1 - X0) / max_dm);
            for(int32_t y = y0; y < y0 + lane; y += 2) canvas_draw_dot(c, x, y);
        }
    }

    char b[16];
    canvas_draw_line(c, X0, axis, X1, axis);
    for(int32_t i = 0; i <= 4; i++) {
        int32_t x = X0 + (X1 - X0) * i / 4;
        canvas_draw_line(c, x, axis, x, axis + 2);
    }
    canvas_draw_str(c, X0, 64, "0");
    format_len(b, sizeof(b), max_dm / 2u, feet);
    canvas_draw_str_aligned(c, (X0 + X1) / 2, 64, AlignCenter, AlignBottom, b);
    format_len(b, sizeof(b), max_dm, feet);
    canvas_draw_str_aligned(c, X1 + 1, 64, AlignRight, AlignBottom, b);
}
