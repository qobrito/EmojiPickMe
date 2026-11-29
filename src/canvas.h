/* A CPU-side RGBA image. Paper, text and pictures are drawn into it pixel
 * by pixel and then uploaded as a texture. */
#ifndef CANVAS_H
#define CANVAS_H

#include <stdbool.h>
#include <stdint.h>

/* Pixels are R,G,B,A bytes in memory (= GL_RGBA, GL_UNSIGNED_BYTE). */
#define RGBA(r, g, b, a) \
    ((uint32_t)(r) | (uint32_t)(g) << 8 | (uint32_t)(b) << 16 | (uint32_t)(a) << 24)
#define CH_R(c) ((c) & 0xFF)
#define CH_G(c) (((c) >> 8) & 0xFF)
#define CH_B(c) (((c) >> 16) & 0xFF)
#define CH_A(c) ((c) >> 24)

struct canvas {
    int w, h;
    uint32_t *px;
    int clip_x0, clip_y0, clip_x1, clip_y1; /* drawing is limited to this */
};

bool canvas_init(struct canvas *c, int w, int h);
void canvas_free(struct canvas *c);
/* Limits all drawing to a rectangle; canvas_noclip() lifts it. */
void canvas_clip(struct canvas *c, int x, int y, int w, int h);
void canvas_noclip(struct canvas *c);
/* Puts a pixel, blending by the colour's alpha; outside pixels are ignored. */
void canvas_put(struct canvas *c, int x, int y, uint32_t color);
void canvas_fill(struct canvas *c, int x, int y, int w, int h, uint32_t color);
/* Copies an RGBA image (alpha-blended) with its top-left corner at x,y. */
void canvas_blit(struct canvas *c, int x, int y, const uint32_t *src, int sw, int sh);

#endif
