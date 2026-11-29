/* emoji-pick-me: a dmenu-style emoji picker for Wayland, drawn as a
 * PS1-era paper scroll. See README.md. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include "app.h"
#include "data.h"
#include "font.h"
#include "offscreen.h"
#include "plat.h"
#include "png.h"
#include "scene.h"

static double now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

#ifndef VERSION
#define VERSION "unknown"
#endif

static void usage(FILE *f)
{
    fputs("usage: emoji-pick-me [--lang CODE]\n"
          "       emoji-pick-me --shot FILE.png [--lang CODE] [--query TEXT] [--down N]\n"
          "                     [--settings] [--time SECONDS] [--scale N] [--tilt X,Y]\n"
          "\n"
          "Opens the picker; type to search, Enter copies the emoji and closes.\n"
          "--lang CODE   language of names for this run (ru, de, sr_Latn, en...)\n"
          "--version     print the version\n"
          "--list-langs  print the available languages\n"
          "--shot FILE   render one frame into a PNG without opening a window\n",
          f);
}

/* Draws one frame without a window: for screenshots and checks. */
static int shot(const char *path, const char *lang, const char *query, int down, bool settings,
                double t, int scale, float tilt_x, float tilt_y)
{
    int w = WIN_W * scale, h = WIN_H * scale;
    unsigned fbo = offscreen_init(w, h);
    if (!fbo || !app_init(lang, true))
        return 1;
    if (settings)
        app_show_settings();
    double t0 = 1000.0;
    app_frame(t0, w, h, fbo);
    for (const char *p = query; p && *p;) { /* type the query one character at a time */
        struct event ev = {.type = EVENT_KEY};
        int n = 1;
        while ((p[n] & 0xC0) == 0x80)
            n++;
        memcpy(ev.text, p, (size_t)n);
        app_event(&ev, t0);
        p += n;
    }
    for (int i = 0; i < down; i++)
        app_event(&(struct event){.type = EVENT_KEY, .keysym = XKB_KEY_Down}, t0);
    if (tilt_x != 0 || tilt_y != 0) { /* put the mouse where the tilt points */
        struct event ev = {.type = EVENT_MOTION,
                           .x = WIN_W / 2.0 * (1 + tilt_y / 0.12),
                           .y = WIN_H / 2.0 * (1 + tilt_x / 0.07)};
        app_event(&ev, t0);
    }
    /* run the animations up to the requested moment */
    for (double s = 0; s < t; s += 1.0 / 60)
        app_frame(t0 + s, w, h, fbo);
    app_frame(t0 + t, w, h, fbo);
    uint32_t *px = malloc(sizeof *px * (size_t)w * (size_t)h);
    if (!px)
        return 1;
    offscreen_read(px, w, h);
    bool ok = png_write(path, px, w, h);
    free(px);
    if (!ok)
        fprintf(stderr, "emoji-pick-me: cannot write %s\n", path);
    return ok ? 0 : 1;
}

int main(int argc, char **argv)
{
    const char *lang = NULL, *shot_path = NULL, *query = NULL;
    int down = 0, scale = 1;
    bool settings = false, list_langs = false;
    double t = 2.0;
    float tilt_x = 0, tilt_y = 0;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(a, "-h") || !strcmp(a, "--help")) {
            usage(stdout);
            return 0;
        } else if (!strcmp(a, "--version")) {
            puts("emoji-pick-me " VERSION);
            return 0;
        } else if (!strcmp(a, "--list-langs")) {
            list_langs = true;
        } else if (!strcmp(a, "--settings")) {
            settings = true;
        } else if (v && !strcmp(a, "--lang")) {
            lang = v, i++;
        } else if (v && !strcmp(a, "--shot")) {
            shot_path = v, i++;
        } else if (v && !strcmp(a, "--query")) {
            query = v, i++;
        } else if (v && !strcmp(a, "--down")) {
            down = atoi(v), i++;
        } else if (v && !strcmp(a, "--time")) {
            t = atof(v), i++;
        } else if (v && !strcmp(a, "--scale")) {
            scale = atoi(v) < 1 ? 1 : atoi(v) > 4 ? 4 : atoi(v), i++;
        } else if (v && !strcmp(a, "--tilt")) {
            if (sscanf(v, "%f,%f", &tilt_x, &tilt_y) != 2)
                tilt_x = tilt_y = 0;
            i++;
        } else {
            usage(stderr);
            return 2;
        }
    }

    font_init();
    if (!data_init(NULL))
        return 1;
    if (list_langs) {
        for (int i = 0; i < data_lang_count(); i++) {
            const char *code, *name;
            data_lang_at(i, &code, &name);
            printf("%-8s %s\n", code, name);
        }
        return 0;
    }
    if (shot_path)
        return shot(shot_path, lang, query, down, settings, t, scale, tilt_x, tilt_y);

    if (!plat_init(WIN_W, WIN_H, "emoji-pick-me"))
        return 1;
    if (!app_init(lang, false)) {
        plat_fini();
        return 1;
    }
    for (;;) {
        plat_wait(plat_frame_due() ? 0 : 50);
        struct event ev;
        while (plat_next_event(&ev))
            app_event(&ev, now());
        if (!plat_frame_due())
            continue;
        int w, h;
        plat_buffer_size(&w, &h);
        if (!app_frame(now(), w, h, 0))
            break;
        plat_swap();
    }
    if (app_picked())
        plat_serve_clipboard(); /* forks: the child keeps the clipboard alive */
    plat_fini();
    return 0;
}
