#include "canvas.h"

#include <stdlib.h>

bool canvas_init(struct canvas *c, int w, int h)
{
    c->w = w;
    c->h = h;
    c->px = calloc((size_t)w * (size_t)h, sizeof *c->px);
    return c->px != NULL;
}

void canvas_free(struct canvas *c)
{
    free(c->px);
    c->px = NULL;
}

static inline uint32_t blend(uint32_t dst, uint32_t src)
{
    uint32_t a = CH_A(src);
    if (a == 255)
        return src;
    if (a == 0)
        return dst;
    uint32_t na = 255 - a;
    uint32_t r = (CH_R(src) * a + CH_R(dst) * na + 127) / 255;
    uint32_t g = (CH_G(src) * a + CH_G(dst) * na + 127) / 255;
    uint32_t b = (CH_B(src) * a + CH_B(dst) * na + 127) / 255;
    uint32_t da = a + (CH_A(dst) * na + 127) / 255;
    return RGBA(r, g, b, da);
}

void canvas_put(struct canvas *c, int x, int y, uint32_t color)
{
    if (x < 0 || y < 0 || x >= c->w || y >= c->h)
        return;
    uint32_t *p = &c->px[(size_t)y * (size_t)c->w + (size_t)x];
    *p = blend(*p, color);
}

void canvas_fill(struct canvas *c, int x, int y, int w, int h, uint32_t color)
{
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++)
            canvas_put(c, i, j, color);
}

void canvas_blit(struct canvas *c, int x, int y, const uint32_t *src, int sw, int sh)
{
    for (int j = 0; j < sh; j++)
        for (int i = 0; i < sw; i++)
            canvas_put(c, x + i, y + j, src[j * sw + i]);
}
