#include "offscreen.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

unsigned offscreen_init(int w, int h)
{
    PFNEGLGETPLATFORMDISPLAYEXTPROC get_display =
        (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    if (!get_display) {
        fprintf(stderr, "emoji-pick-me: EGL has no eglGetPlatformDisplayEXT\n");
        return 0;
    }
    EGLDisplay dpy = get_display(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, NULL, NULL)) {
        fprintf(stderr, "emoji-pick-me: no surfaceless EGL display (needs Mesa)\n");
        return 0;
    }
    eglBindAPI(EGL_OPENGL_ES_API);
    /* no window: the default EGL_WINDOW_BIT would match nothing */
    static const EGLint cfg_attr[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE,
                                      EGL_OPENGL_ES2_BIT, EGL_NONE};
    EGLConfig cfg;
    EGLint n = 0;
    if (!eglChooseConfig(dpy, cfg_attr, &cfg, 1, &n) || n < 1) {
        fprintf(stderr, "emoji-pick-me: no offscreen EGL config\n");
        return 0;
    }
    static const EGLint ctx_attr[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctx_attr);
    if (ctx == EGL_NO_CONTEXT || !eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx)) {
        fprintf(stderr, "emoji-pick-me: cannot create an offscreen GL context\n");
        return 0;
    }
    GLuint tex, fbo;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        fprintf(stderr, "emoji-pick-me: offscreen framebuffer is incomplete\n");
        return 0;
    }
    return fbo;
}

void offscreen_read(uint32_t *rgba, int w, int h)
{
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    /* GL rows go from the bottom */
    uint32_t *tmp = malloc(sizeof *tmp * (size_t)w);
    if (!tmp)
        return;
    for (int y = 0; y < h / 2; y++) {
        uint32_t *a = rgba + (size_t)y * (size_t)w, *b = rgba + (size_t)(h - 1 - y) * (size_t)w;
        memcpy(tmp, a, sizeof *tmp * (size_t)w);
        memcpy(a, b, sizeof *tmp * (size_t)w);
        memcpy(b, tmp, sizeof *tmp * (size_t)w);
    }
    free(tmp);
}
