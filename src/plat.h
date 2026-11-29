/* Platform layer: a Wayland window without any toolkit.
 *
 * The window is a wlr-layer-shell overlay in the middle of the screen with
 * exclusive keyboard focus (like dmenu/fuzzel); if the compositor has no
 * layer-shell it falls back to a plain borderless xdg-shell window.
 * Everything that comes from the outside world (keys, mouse, signals,
 * key repeat) is turned into `struct event`s that the app pulls with
 * plat_next_event(). Rendering is EGL + OpenGL ES 2.
 */
#ifndef PLAT_H
#define PLAT_H

#include <stdbool.h>
#include <stdint.h>

enum ev_type {
    EVENT_KEY,      /* key press or repeat: keysym + mods, text if it types something */
    EVENT_MOTION,   /* pointer moved: x, y in surface coordinates */
    EVENT_BUTTON,   /* mouse button: button (BTN_*), pressed */
    EVENT_SCROLL,   /* wheel / touchpad: dy in surface pixels, positive = down */
    EVENT_LEAVE,    /* pointer left the window */
    EVENT_CLOSE,    /* compositor closed us or we got SIGTERM/SIGINT */
};

enum { MOD_SHIFT = 1, MOD_CTRL = 2, MOD_ALT = 4 };

struct event {
    enum ev_type type;
    uint32_t keysym;
    /* the same key in the first layout without modifiers: Ctrl+, is
     * Ctrl+comma even when the Russian layout is active */
    uint32_t base_keysym;
    uint32_t mods;
    char text[16]; /* UTF-8, empty if the key does not type anything */
    double x, y, dy;
    uint32_t button;
    bool pressed;
};

enum cursor { CURSOR_DEFAULT, CURSOR_POINTER, CURSOR_GRAB };

/* Connects, creates the window of w*h surface pixels and an EGL context.
 * Returns false (with a message on stderr) if anything is missing. */
bool plat_init(int w, int h, const char *app_id);
void plat_fini(void);

/* Waits up to timeout_ms (-1 = forever) for something to happen and
 * dispatches it. Returns as soon as there are events or a frame is due. */
void plat_wait(int timeout_ms);
bool plat_next_event(struct event *ev);

/* Size of the GL framebuffer in real pixels (= surface size * scale). */
void plat_buffer_size(int *w, int *h);
int plat_scale(void);

/* True when the compositor wants a new frame (frame callback arrived). */
bool plat_frame_due(void);
/* Presents what was drawn and asks for the next frame callback. */
void plat_swap(void);

void plat_set_cursor(enum cursor c);

/* Puts text into the clipboard. Wayland clipboards belong to the client
 * that offers the data, so after the window is closed the process must
 * stay alive to serve paste requests: plat_serve_clipboard() hides the
 * window, forks into the background and keeps serving until another
 * program takes the clipboard over. Returns only in the parent. */
void plat_set_clipboard(const char *utf8);
void plat_serve_clipboard(void);

#endif
