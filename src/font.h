/* Hand-drawn 5x7 pixel font with Latin and Cyrillic, see font.c. */
#ifndef PIXEL_FONT_H
#define PIXEL_FONT_H

#include <stdbool.h>
#include <stdint.h>

#include "canvas.h"

#define FONT_W 5        /* glyph width */
#define FONT_H 11       /* line height: 2 rows of marks + 7 + 2 of descender */
#define FONT_ADVANCE 6  /* every character is this wide (monospace) */
#define FONT_TOP 2      /* first row of a capital letter inside the line */

/* One supported character: how to draw it and how it is folded for search. */
struct charmap_entry {
    uint32_t cp;
    uint32_t base;  /* glyph to draw */
    uint16_t above; /* combining mark above, 0 = none */
    uint16_t below; /* combining mark below, 0 = none */
    uint32_t fold;  /* lowercase without diacritics, for search */
};

void font_init(void);
bool font_has(uint32_t cp);
/* Lowercase without diacritics: 'Ё' -> 'е', 'Ł' -> 'l'; unknown cp as is. */
uint32_t font_fold(uint32_t cp);
const struct charmap_entry *charmap_find(uint32_t cp);

int font_width(const char *utf8);
/* Rows of one glyph, bit 4 = leftmost pixel. */
void font_glyph(uint32_t cp, uint8_t rows[FONT_H]);
/* Draws a line of text with its top-left corner at x,y. If max_w > 0 and
 * the text is wider, it is cut with "…". Returns the width drawn. */
int font_draw(struct canvas *c, int x, int y, const char *utf8, uint32_t color, int max_w);
/* The same with every pixel drawn as a scale x scale square. */
int font_draw_scaled(struct canvas *c, int x, int y, const char *utf8, uint32_t color, int max_w,
                     int scale);

#endif
