/* The 3D scene: a paper scroll with two rolls and wooden handles, drawn
 * into a small framebuffer and then blown up through a PS1-style filter. */
#ifndef SCENE_H
#define SCENE_H

#include <stdbool.h>

#include "canvas.h"

/* Everything is measured in pixels of the low-resolution framebuffer.
 * The window is SCENE_PIX times bigger (times the output scale). */
#define FB_W 264
#define FB_H 352
#define SCENE_PIX 2
#define WIN_W (FB_W * SCENE_PIX)
#define WIN_H (FB_H * SCENE_PIX)

/* The paper between the two rolls; the paper canvas has this size. */
#define PAPER_W 192
#define PAPER_H 280
#define ROLL_R 13
#define ROLL_OVERLAP 4 /* rows of paper hidden under each roll */

struct scene_state {
    float open;           /* 0 = rolled up, 1 = fully open */
    float scroll;         /* how far the paper has moved, in pixels (turns the rolls) */
    float tilt_x, tilt_y; /* small rotation towards the mouse, radians */
    float time;           /* seconds, for the film grain */
    float glitch;         /* 0..1: line jitter during transitions */
};

bool scene_init(void);
/* Uploads the paper picture (PAPER_W x PAPER_H). */
void scene_set_paper(const struct canvas *paper);
/* Draws a frame into the framebuffer `target` (0 = the window) of
 * buf_w x buf_h pixels. */
void scene_draw(const struct scene_state *s, int buf_w, int buf_h, unsigned target);
/* Maps a point of the window (in framebuffer pixels from the top-left)
 * to paper canvas coordinates: (0,0) is the top-left corner of the paper,
 * y grows down; points off the paper give coordinates outside
 * [0,PAPER_W) x [0,PAPER_H*open) (the rolls are just above and below). */
bool scene_locate(const struct scene_state *s, float fx, float fy, float *px, float *py);

#endif
