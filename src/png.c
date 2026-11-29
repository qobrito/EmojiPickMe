#include "png.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

static void put32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

static bool chunk(FILE *f, const char *type, const unsigned char *data, uint32_t len)
{
    unsigned char hdr[8];
    put32(hdr, len);
    memcpy(hdr + 4, type, 4);
    uLong crc = crc32(0, hdr + 4, 4);
    crc = crc32(crc, data, len);
    unsigned char tail[4];
    put32(tail, (uint32_t)crc);
    return fwrite(hdr, 1, 8, f) == 8 && (len == 0 || fwrite(data, 1, len, f) == len) &&
           fwrite(tail, 1, 4, f) == 4;
}

bool png_write(const char *path, const uint32_t *rgba, int w, int h)
{
    /* every row starts with filter byte 0 ("none") */
    size_t row = (size_t)w * 4 + 1, raw_len = row * (size_t)h;
    unsigned char *raw = malloc(raw_len);
    uLongf z_len = compressBound(raw_len);
    unsigned char *z = malloc(z_len);
    bool ok = false;
    FILE *f = NULL;
    if (!raw || !z)
        goto out;
    for (int y = 0; y < h; y++) {
        raw[y * row] = 0;
        memcpy(raw + y * row + 1, rgba + (size_t)y * (size_t)w, (size_t)w * 4);
    }
    if (compress2(z, &z_len, raw, raw_len, 6) != Z_OK)
        goto out;
    f = fopen(path, "wb");
    if (!f)
        goto out;
    unsigned char ihdr[13];
    put32(ihdr, (uint32_t)w);
    put32(ihdr + 4, (uint32_t)h);
    ihdr[8] = 8;  /* bits per channel */
    ihdr[9] = 6;  /* RGBA */
    ihdr[10] = ihdr[11] = ihdr[12] = 0;
    ok = fwrite("\x89PNG\r\n\x1a\n", 1, 8, f) == 8 && chunk(f, "IHDR", ihdr, 13) &&
         chunk(f, "IDAT", z, (uint32_t)z_len) && chunk(f, "IEND", NULL, 0);
out:
    if (f && fclose(f) != 0)
        ok = false;
    free(raw);
    free(z);
    return ok;
}
