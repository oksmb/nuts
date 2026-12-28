/* A terminal screen kept in RAM. Drawing goes to a buffer; term_flush() sends the terminal
 * only the cells that differ from what it already shows, so nothing ever flickers and an
 * idle screen sends nothing. Rows and columns count from 0. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TERM_COLS 120
#define TERM_ROWS 40

typedef enum {
    CText = 0,
    CDim,
    CFrame,
    CWhite, /* bold */
    CRed,
    CYellow,
    CGreen,
    CCyan,
    CBlue,
    CMagenta,
    COrange,
    CCount,
} TermColor;
#define CReverse 0x10 /* or'ed to a colour */

void term_reset(uint8_t cols, uint8_t rows); /* size; the terminal's contents are unknown */
uint8_t term_cols(void);
uint8_t term_rows(void);
void term_clear(void);
void term_at(int row, int col);
/** UTF-8 text at the cursor. Only the glyphs in term.c's table and braille exist; \n ends it. */
void term_text(uint8_t color, const char* s);
void term_textn(uint8_t color, const char* s, size_t n);
void term_fmt(uint8_t color, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
void term_repeat(uint8_t color, const char* glyph, int n);
/** Set one dot of the 2 x 4 a cell has: x in half columns, y in quarter rows. */
void term_dot(int x, int y, uint8_t color);
void term_line(int x0, int y0, int x1, int y1, uint8_t color);
void term_flush(void);
