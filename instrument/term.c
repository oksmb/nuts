#include "term.h"
#include "console.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* a cell: glyph in bits 0-8 (ASCII, 128.. the table below, 256.. braille), colour 9-12,
 * reverse 13 */
#define CELL(g, c) ((uint16_t)((g) | ((c) & 0x0Fu) << 9 | (((c) & CReverse) ? 1u << 13 : 0u)))
#define UNKNOWN    0xFFFFu

static uint16_t back[TERM_ROWS][TERM_COLS], front[TERM_ROWS][TERM_COLS];
static uint8_t cols = 80, rows = 24;
static int cr, cc;

static const uint16_t glyphs[] = {
    0x2500, 0x2502, 0x250C, 0x2510, 0x2514, 0x2518, 0x251C, 0x2524, 0x252C, 0x2534, 0x253C, /* ─│┌┐└┘├┤┬┴┼ */
    0x2501, 0x256D, 0x256E, 0x256F, 0x2570, /* ━╭╮╯╰ */
    0x2581, 0x2582, 0x2583, 0x2584, 0x2585, 0x2586, 0x2587, 0x2588, /* ▁..█ */
    0x258F, 0x258E, 0x258D, 0x258C, 0x258B, 0x258A, 0x2589, /* ▏..▉ */
    0x2591, 0x2592, 0x2593, /* ░▒▓ */
    0x25CF, 0x25CB, 0x25C6, 0x25B2, 0x25BC, 0x25B6, 0x25C0, 0x25A0, /* ●○◆▲▼▶◀■ */
    0x2190, 0x2191, 0x2192, 0x2193, 0x2194, /* ←↑→↓↔ */
    0x2022, 0x00B7, 0x03A9, 0x00B5, 0x00B0, 0x2026, 0x2713, 0x2717, 0x203A, /* •·Ωµ°…✓✗› */
    0x2504, 0x00D7, 0x2580, /* ┄×▀ */
};

/* 256-colour foregrounds; every terminal in use has them */
static const char* const sgr[CCount] = {
    [CText] = "0",          [CDim] = "0;38;5;245",     [CFrame] = "0;38;5;240",
    [CWhite] = "0;1",       [CRed] = "0;38;5;203",     [CYellow] = "0;38;5;221",
    [CGreen] = "0;38;5;78", [CCyan] = "0;38;5;80",     [CBlue] = "0;38;5;75",
    [CMagenta] = "0;38;5;177", [COrange] = "0;38;5;215",
};

void term_reset(uint8_t c, uint8_t r) {
    cols = c < TERM_COLS ? c : TERM_COLS;
    rows = r < TERM_ROWS ? r : TERM_ROWS;
    memset(front, 0xFF, sizeof(front));
    term_clear();
}

uint8_t term_cols(void) {
    return cols;
}

uint8_t term_rows(void) {
    return rows;
}

void term_clear(void) {
    for(int r = 0; r < TERM_ROWS; r++)
        for(int c = 0; c < TERM_COLS; c++) back[r][c] = ' ';
    cr = cc = 0;
}

void term_at(int row, int col) {
    cr = row;
    cc = col;
}

static void put(uint16_t glyph, uint8_t color) {
    if(cr >= 0 && cr < rows && cc >= 0 && cc < cols) back[cr][cc] = CELL(glyph, color);
    cc++;
}

/* one UTF-8 character of at most three bytes; returns its length */
static size_t decode(const char* s, size_t n, uint16_t* glyph) {
    const uint8_t* u = (const uint8_t*)s;
    if(u[0] < 0x80) {
        *glyph = u[0] >= 0x20 && u[0] < 0x7F ? u[0] : '?';
        return 1;
    }
    uint32_t cp = 0;
    size_t len = 1;
    if((u[0] & 0xE0) == 0xC0 && n >= 2) {
        cp = (uint32_t)(u[0] & 0x1F) << 6 | (u[1] & 0x3F);
        len = 2;
    } else if((u[0] & 0xF0) == 0xE0 && n >= 3) {
        cp = (uint32_t)(u[0] & 0x0F) << 12 | (uint32_t)(u[1] & 0x3F) << 6 | (u[2] & 0x3F);
        len = 3;
    }
    *glyph = '?';
    if(cp >= 0x2800 && cp < 0x2900) *glyph = (uint16_t)(256u + (cp - 0x2800));
    for(size_t i = 0; i < sizeof(glyphs) / sizeof(glyphs[0]); i++)
        if(glyphs[i] == cp) *glyph = (uint16_t)(128u + i);
    return len;
}

void term_textn(uint8_t color, const char* s, size_t n) {
    while(n && *s && *s != '\n') {
        uint16_t g;
        size_t k = decode(s, n, &g);
        put(g, color);
        s += k;
        n -= k;
    }
}

void term_text(uint8_t color, const char* s) {
    term_textn(color, s, strlen(s));
}

void term_fmt(uint8_t color, const char* fmt, ...) {
    char b[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    term_text(color, b);
}

void term_repeat(uint8_t color, const char* glyph, int n) {
    uint16_t g;
    decode(glyph, strlen(glyph), &g);
    while(n-- > 0) put(g, color);
}

void term_dot(int x, int y, uint8_t color) {
    static const uint8_t bit[4][2] = {{0x01, 0x08}, {0x02, 0x10}, {0x04, 0x20}, {0x40, 0x80}};
    int c = x >> 1, r = y >> 2;
    if(x < 0 || y < 0 || c >= cols || r >= rows) return;
    uint16_t g = back[r][c] & 0x1FFu;
    g = g >= 256u ? g : 256u; /* anything else in the cell gives way to the curve */
    back[r][c] = CELL(g | bit[y & 3][x & 1], color);
}

void term_line(int x0, int y0, int x1, int y1, uint8_t color) {
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y1 - y0 : y0 - y1;
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx - dy;
    for(;;) {
        term_dot(x0, y0, color);
        if(x0 == x1 && y0 == y1) return;
        int e2 = 2 * err;
        if(e2 > -dy) {
            err -= dy;
            x0 += sx;
        }
        if(e2 < dx) {
            err += dx;
            y0 += sy;
        }
    }
}

/* ---- to the terminal ---------------------------------------------------- */

static char obuf[256];
static size_t olen;
static bool lost; /* the terminal stopped reading: what it shows is no longer known */

static void osend(void) {
    if(olen && !lost && !console_write(obuf, olen)) lost = true;
    olen = 0;
}

static void oput(const char* s, size_t n) {
    if(olen + n > sizeof(obuf)) osend();
    memcpy(obuf + olen, s, n);
    olen += n;
}

static void oglyph(uint16_t g) {
    if(g < 128u) {
        char ch = (char)g;
        oput(&ch, 1);
        return;
    }
    uint32_t cp = g >= 256u ? 0x2800u + (g - 256u) : glyphs[g - 128u];
    char u[3];
    if(cp < 0x800u) {
        u[0] = (char)(0xC0 | cp >> 6);
        u[1] = (char)(0x80 | (cp & 0x3F));
        oput(u, 2);
    } else {
        u[0] = (char)(0xE0 | cp >> 12);
        u[1] = (char)(0x80 | (cp >> 6 & 0x3F));
        u[2] = (char)(0x80 | (cp & 0x3F));
        oput(u, 3);
    }
}

void term_flush(void) {
    int at_r = -1, at_c = -1, attr = -1;
    lost = false;
    char e[32];
    for(int r = 0; r < rows; r++) {
        for(int c = 0; c < cols; c++) {
            uint16_t v = back[r][c];
            if(v == front[r][c]) continue;
            /* the last cell of the last row would scroll some terminals */
            if(r == rows - 1 && c == cols - 1) continue;
            if(at_r != r || at_c != c) {
                /* a short gap is cheaper to send again than to jump over, if its colour fits */
                bool fill = at_r == r && c > at_c && c - at_c <= 3;
                for(int k = at_c; fill && k < c; k++) fill = (back[r][k] >> 9) == (uint16_t)attr;
                if(fill) {
                    for(int k = at_c; k < c; k++) oglyph(back[r][k] & 0x1FFu);
                } else {
                    oput(e, (size_t)snprintf(e, sizeof(e), "\x1b[%d;%dH", r + 1, c + 1));
                }
            }
            if((v >> 9) != (uint16_t)attr || attr < 0) {
                attr = v >> 9;
                oput(e, (size_t)snprintf(e, sizeof(e), "\x1b[%s%sm", sgr[(attr & 0x0F) < CCount ? attr & 0x0F : 0],
                                         attr & 0x10 ? ";7" : ""));
            }
            oglyph(v & 0x1FFu);
            front[r][c] = v;
            at_r = r;
            at_c = c + 1;
        }
    }
    if(attr >= 0) oput("\x1b[0m", 4);
    osend();
    if(lost) memset(front, 0xFF, sizeof(front)); /* the next one sends everything */
}
