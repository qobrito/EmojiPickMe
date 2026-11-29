/* Writes an RGBA image as PNG (for screenshots and debugging). */
#ifndef PNG_H
#define PNG_H

#include <stdbool.h>
#include <stdint.h>

bool png_write(const char *path, const uint32_t *rgba, int w, int h);

#endif
