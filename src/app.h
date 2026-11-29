/* The picker itself: what is written on the paper and how it reacts. */
#ifndef APP_H
#define APP_H

#include <stdbool.h>

#include "plat.h"

/* dry_run: do not touch the clipboard and the files (screenshots) */
bool app_init(const char *lang_override, bool dry_run);
void app_event(const struct event *ev, double now);
/* Advances animations and draws a frame into framebuffer `target`
 * (0 = the window). Returns false once the window should go away. */
bool app_frame(double now, int buf_w, int buf_h, unsigned target);
/* True if an emoji was picked (it is already in the clipboard). */
bool app_picked(void);
/* Opens the settings page right away (for screenshots). */
void app_show_settings(void);

#endif
