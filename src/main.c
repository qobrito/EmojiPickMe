#include <GLES2/gl2.h>
#include <stdio.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include "plat.h"

int main(void)
{
    if (!plat_init(480, 720, "emoji-pick-me"))
        return 1;
    for (;;) {
        plat_wait(-1);
        struct event ev;
        while (plat_next_event(&ev)) {
            if (ev.type == EV_CLOSE || (ev.type == EV_KEY && ev.keysym == XKB_KEY_Escape)) {
                plat_fini();
                return 0;
            }
            if (ev.type == EV_KEY && ev.text[0])
                printf("typed: %s\n", ev.text);
        }
        if (plat_frame_due()) {
            int w, h;
            plat_buffer_size(&w, &h);
            glViewport(0, 0, w, h);
            glClearColor(0.6f * 0.8f, 0.5f * 0.8f, 0.3f * 0.8f, 0.8f); /* premultiplied */
            glClear(GL_COLOR_BUFFER_BIT);
            plat_swap();
        }
    }
}
