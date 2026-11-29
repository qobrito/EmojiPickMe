/* Rendering without a window (EGL "surfaceless"), for screenshots:
 * emoji-pick-me --shot file.png ... draws one frame into a PNG. */
#ifndef OFFSCREEN_H
#define OFFSCREEN_H

#include <stdbool.h>
#include <stdint.h>

/* Creates a GL context and a w x h framebuffer; returns its GL name or 0. */
unsigned offscreen_init(int w, int h);
/* Reads the framebuffer as RGBA rows from the top. */
void offscreen_read(uint32_t *rgba, int w, int h);

#endif
