/* The scroll, built from primitives every frame:
 *
 *   - the sheet: a flat strip at z = 0 with the paper canvas on it;
 *   - two rolls of paper (cylinders) behind it: the paper curls back,
 *     away from the camera, over the top roll and under the bottom one;
 *     the front of each roll touches the sheet plane, so the sheet flows
 *     into it; they turn when the paper moves;
 *   - roll ends with a spiral of rolled layers (seen when tilted).
 *
 * Lighting comes in a few hard steps, like hand-shaded pixel art.
 *
 * PS1 look: vertices snap to the pixel grid, textures are mapped affinely
 * (they "swim" on tilted surfaces), the frame is rendered small and then
 * enlarged with 15-bit colour, Bayer dithering, scanlines, a colour
 * fringe and grain (post shader). At rest the sheet faces the camera and
 * one paper pixel is exactly one framebuffer pixel, so text stays crisp.
 */
#include "scene.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "gl.h"

#define PI 3.14159265f
#define CAM_DIST 700.0f
#define ROLL_TEX 64   /* roll surface texture, repeats */
#define CAP_TEX 32    /* spiral on the roll ends */
#define ROLL_SEGS 28  /* polygons around a roll: few, it is 1997 */
#define LATHE_SEGS 10

static const char *SCENE_VS =
    "uniform mat4 u_mvp;\n"
    "uniform mat3 u_normal;\n"
    "uniform vec2 u_res;\n"
    "uniform vec3 u_light;\n"
    "uniform float u_shade;\n"   /* how strongly the light shapes the surface */
    "attribute vec3 a_pos;\n"
    "attribute vec3 a_normal;\n"
    "attribute vec2 a_uv;\n"
    "attribute vec4 a_color;\n"
    "varying vec3 v_uvw;\n"
    "varying vec4 v_color;\n"
    "varying float v_lit;\n"
    "void main() {\n"
    "    vec4 p = u_mvp * vec4(a_pos, 1.0);\n"
    "    /* no subpixel precision: snap to the pixel grid */\n"
    "    vec2 ndc = p.xy / p.w;\n"
    "    ndc = floor((ndc * 0.5 + 0.5) * u_res + 0.5) / u_res * 2.0 - 1.0;\n"
    "    p.xy = ndc * p.w;\n"
    "    /* a surface gets darker as it turns away from the viewer (so the\n"
    "       paper curling back over a roll reads as round), plus a little\n"
    "       light from the top left; a surface facing the camera stays\n"
    "       exactly 1.0, so the sheet at rest has the canvas colours */\n"
    "    vec3 n = normalize(u_normal * a_normal);\n"
    "    v_lit = max(1.0 - u_shade * (1.0 - n.z), 0.42) + 0.12 * (dot(n, u_light) - u_light.z);\n"
    "    v_color = a_color;\n"
    "    /* affine texturing: uv*w and w are interpolated perspective-\n"
    "       correctly, their ratio is then linear in screen space */\n"
    "    v_uvw = vec3(a_uv * p.w, p.w);\n"
    "    gl_Position = p;\n"
    "}\n";

static const char *SCENE_FS =
    "precision mediump float;\n"
    "uniform sampler2D u_tex;\n"
    "uniform float u_bands;\n"  /* 0 = smooth light, else that many steps */
    "varying vec3 v_uvw;\n"
    "varying vec4 v_color;\n"
    "varying float v_lit;\n"
    "float bayer2(vec2 a) { a = floor(a); return fract(a.x / 2.0 + a.y * a.y * 0.75); }\n"
    "void main() {\n"
    "    vec4 t = texture2D(u_tex, v_uvw.xy / v_uvw.z);\n"
    "    if (t.a < 0.5) discard;\n"
    "    float lit = v_lit;\n"
    "    /* hard light steps; a checker of the two neighbours at each edge */\n"
    "    if (u_bands > 0.0) lit = floor(lit * u_bands + bayer2(gl_FragCoord.xy) * 0.5 + 0.25) / u_bands;\n"
    "    /* shadows on paper are warm brown, not grey */\n"
    "    vec3 shade = lit < 1.0 ? mix(vec3(0.56, 0.40, 0.25), vec3(1.0), (lit - 0.42) / 0.58)\n"
    "                           : vec3(lit);\n"
    "    gl_FragColor = vec4(clamp(t.rgb * v_color.rgb * shade, 0.0, 1.0), 1.0);\n"
    "}\n";

/* soft shadow under the scroll: a rounded rectangle fading out */
static const char *SHADOW_VS =
    "uniform mat4 u_mvp;\n"
    "attribute vec3 a_pos;\n"
    "attribute vec2 a_uv;\n"
    "varying vec2 v_uv;\n"
    "void main() { v_uv = a_uv; gl_Position = u_mvp * vec4(a_pos, 1.0); }\n";

static const char *SHADOW_FS =
    "precision mediump float;\n"
    "uniform vec2 u_size;\n"
    "uniform float u_soft;\n"
    "varying vec2 v_uv;\n"
    "void main() {\n"
    "    vec2 d = min(v_uv, u_size - v_uv);\n"
    "    float e = clamp(min(d.x, d.y) / u_soft, 0.0, 1.0);\n"
    "    gl_FragColor = vec4(0.0, 0.0, 0.0, 0.30 * e * e);\n"
    "}\n";

static const char *POST_VS =
    "attribute vec3 a_pos;\n"
    "void main() { gl_Position = vec4(a_pos.xy, 0.0, 1.0); }\n";

static const char *POST_FS =
    "precision mediump float;\n"
    "uniform sampler2D u_scene;\n"
    "uniform vec2 u_low;\n"   /* framebuffer size */
    "uniform float u_pix;\n"  /* window pixels per framebuffer pixel */
    "uniform float u_time;\n"
    "uniform float u_glitch;\n"
    "float hash(vec2 p) { return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453); }\n"
    "/* 4x4 ordered dither threshold, 0..1 */\n"
    "float bayer2(vec2 a) { a = floor(a); return fract(a.x / 2.0 + a.y * a.y * 0.75); }\n"
    "float bayer4(vec2 a) { return bayer2(0.5 * a) * 0.25 + bayer2(a); }\n"
    "vec4 at(vec2 win) { return texture2D(u_scene, (floor(win / u_pix) + 0.5) / u_low); }\n"
    "void main() {\n"
    "    vec2 win = gl_FragCoord.xy;\n"
    "    vec2 low = floor(win / u_pix);\n"
    "    /* a few lines twitch sideways while something moves */\n"
    "    float row = hash(vec2(low.y, floor(u_time * 24.0)));\n"
    "    if (row > 1.0 - 0.06 * u_glitch) win.x += u_pix * (row > 1.0 - 0.03 * u_glitch ? 1.0 : -1.0);\n"
    "    /* colour fringe: red and blue are taken half a pixel apart */\n"
    "    vec4 c = at(win);\n"
    "    float shift = max(1.0, floor(u_pix / 2.0));\n"
    "    c.r = at(win - vec2(shift, 0.0)).r;\n"
    "    c.b = at(win + vec2(shift, 0.0)).b;\n"
    "    /* grain */\n"
    "    c.rgb += (hash(low + fract(u_time) * 97.0) - 0.5) * 0.035;\n"
    "    /* scanlines: the lower half of every big pixel is a bit darker */\n"
    "    if (u_pix >= 2.0 && mod(win.y, u_pix) < u_pix / 2.0) c.rgb *= 0.93;\n"
    "    /* 15-bit colour with ordered dithering, alpha in 8 steps */\n"
    "    float th = bayer4(low);\n"
    "    c.rgb = floor(clamp(c.rgb, 0.0, 1.0) * 31.0 + th) / 31.0;\n"
    "    c.a = floor(c.a * 8.0 + th) / 8.0;\n"
    "    gl_FragColor = vec4(c.rgb * c.a, c.a);\n"
    "}\n";

static struct {
    GLuint scene_prog, shadow_prog, post_prog;
    GLuint paper_tex, roll_tex, cap_tex, white_tex;
    GLuint fbo, fbo_tex, fbo_depth;
    GLuint tri_vbo;
    struct mesh paper, roll, cap, shadow;
} S;

/* ───────────── procedural textures ───────────── */

static uint32_t rng_state;
static uint32_t rng(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return rng_state;
}
static int rnd(int n) { return (int)(rng() % (uint32_t)n); }

static GLuint make_texture(const uint32_t *px, int w, int h, bool repeat)
{
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    GLint wrap = repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    return t;
}

/* the outer layer of a roll: parchment with fibres and faded ink that
 * shows through, so you can see the roll turn */
static GLuint make_roll_texture(void)
{
    static uint32_t px[ROLL_TEX * ROLL_TEX];
    rng_state = 0x9E3779B9u;
    for (int y = 0; y < ROLL_TEX; y++)
        for (int x = 0; x < ROLL_TEX; x++) {
            int n = rnd(9) - 4;
            px[y * ROLL_TEX + x] = RGBA(236 + n, 226 + n, 200 + n, 255);
        }
    for (int i = 0; i < 40; i++) { /* fibres along the paper */
        int x = rnd(ROLL_TEX), y = rnd(ROLL_TEX), len = 3 + rnd(8);
        for (int k = 0; k < len; k++)
            px[y * ROLL_TEX + (x + k) % ROLL_TEX] = RGBA(222, 210, 182, 255);
    }
    for (int i = 0; i < 14; i++) { /* ink from the other side */
        int x = rnd(ROLL_TEX), y = rnd(ROLL_TEX), len = 4 + rnd(14);
        for (int k = 0; k < len; k++)
            if (rnd(5))
                px[y * ROLL_TEX + (x + k) % ROLL_TEX] = RGBA(205, 192, 172, 255);
    }
    return make_texture(px, ROLL_TEX, ROLL_TEX, true);
}

/* roll end: a spiral of paper layers */
static GLuint make_cap_texture(void)
{
    static uint32_t px[CAP_TEX * CAP_TEX];
    float c = (CAP_TEX - 1) / 2.0f;
    for (int y = 0; y < CAP_TEX; y++)
        for (int x = 0; x < CAP_TEX; x++) {
            float dx = (float)x - c, dy = (float)y - c, r = sqrtf(dx * dx + dy * dy);
            float a = atan2f(dy, dx) / (2 * PI) + 0.5f;
            float s = fmodf(r / 2.6f - a + 10.0f, 1.0f);
            uint32_t col = s < 0.3f ? RGBA(196, 180, 148, 255) : RGBA(232, 220, 192, 255);
            if (r > c + 0.5f)
                col = 0;
            px[y * CAP_TEX + x] = col;
        }
    return make_texture(px, CAP_TEX, CAP_TEX, false);
}

/* ───────────── geometry ───────────── */

static struct vertex V(float x, float y, float z, float nx, float ny, float nz, float u, float v,
                       const float col[4])
{
    struct vertex r = {{x, y, z}, {nx, ny, nz}, {u, v}, {col[0], col[1], col[2], col[3]}};
    return r;
}

static const float WHITE[4] = {1, 1, 1, 1};

/* a roll of paper around the x axis, centre (y, z = -ROLL_R): behind the
 * sheet, its front line touching the sheet's edge */
static void add_roll(float yc, float scroll)
{
    const float x0 = -PAPER_W / 2.0f, x1 = PAPER_W / 2.0f, zc = -ROLL_R;
    const int xs = 6;
    for (int i = 0; i < ROLL_SEGS; i++) {
        float a0 = 2 * PI * (float)i / ROLL_SEGS, a1 = 2 * PI * (float)(i + 1) / ROLL_SEGS;
        /* the front of the roll moves together with the paper */
        float v0 = (a0 * ROLL_R - scroll) / ROLL_TEX, v1 = (a1 * ROLL_R - scroll) / ROLL_TEX;
        /* angle 0 = facing the camera */
        float y0 = yc + ROLL_R * sinf(a0), z0 = zc + ROLL_R * cosf(a0);
        float y1 = yc + ROLL_R * sinf(a1), z1 = zc + ROLL_R * cosf(a1);
        for (int k = 0; k < xs; k++) {
            float xa = x0 + (x1 - x0) * (float)k / xs, xb = x0 + (x1 - x0) * (float)(k + 1) / xs;
            float ua = xa / ROLL_TEX, ub = xb / ROLL_TEX;
            mesh_quad(&S.roll, V(xa, y0, z0, 0, sinf(a0), cosf(a0), ua, v0, WHITE),
                      V(xb, y0, z0, 0, sinf(a0), cosf(a0), ub, v0, WHITE),
                      V(xb, y1, z1, 0, sinf(a1), cosf(a1), ub, v1, WHITE),
                      V(xa, y1, z1, 0, sinf(a1), cosf(a1), ua, v1, WHITE));
        }
    }
    /* the two ends, with the spiral turning with the roll */
    float turn = -scroll / ROLL_R;
    for (int side = -1; side <= 1; side += 2) {
        float x = side * PAPER_W / 2.0f;
        for (int i = 0; i < ROLL_SEGS; i++) {
            float a0 = 2 * PI * (float)i / ROLL_SEGS, a1 = 2 * PI * (float)(i + 1) / ROLL_SEGS;
            struct vertex c = V(x, yc, zc, (float)side, 0, 0, 0.5f, 0.5f, WHITE);
            struct vertex p0 = V(x, yc + ROLL_R * sinf(a0), zc + ROLL_R * cosf(a0), (float)side, 0,
                                 0, 0.5f + 0.5f * cosf(a0 + turn), 0.5f + 0.5f * sinf(a0 + turn),
                                 WHITE);
            struct vertex p1 = V(x, yc + ROLL_R * sinf(a1), zc + ROLL_R * cosf(a1), (float)side, 0,
                                 0, 0.5f + 0.5f * cosf(a1 + turn), 0.5f + 0.5f * sinf(a1 + turn),
                                 WHITE);
            mesh_add(&S.cap, c);
            mesh_add(&S.cap, p0);
            mesh_add(&S.cap, p1);
        }
    }
}

static void add_sheet(float y_top, float len)
{
    const int ys = 14, xs = 4;
    const float x0 = -PAPER_W / 2.0f;
    for (int j = 0; j < ys; j++) {
        float ya = y_top - len * (float)j / ys, yb = y_top - len * (float)(j + 1) / ys;
        float va = (y_top - ya) / PAPER_H, vb = (y_top - yb) / PAPER_H;
        for (int i = 0; i < xs; i++) {
            float xa = x0 + PAPER_W * (float)i / xs, xb = x0 + PAPER_W * (float)(i + 1) / xs;
            float ua = (xa - x0) / PAPER_W, ub = (xb - x0) / PAPER_W;
            mesh_quad(&S.paper, V(xa, yb, 0, 0, 0, 1, ua, vb, WHITE),
                      V(xb, yb, 0, 0, 0, 1, ub, vb, WHITE), V(xb, ya, 0, 0, 0, 1, ub, va, WHITE),
                      V(xa, ya, 0, 0, 0, 1, ua, va, WHITE));
        }
    }
}

/* ───────────── camera ───────────── */

static float fovy(void) { return 2 * atanf((FB_H / 2.0f) / CAM_DIST); }

/* model = rotate_y * rotate_x around the scroll's centre */
static void model_matrix(const struct scene_state *s, mat4 m)
{
    mat4 rx, ry;
    mat4_rotate_x(rx, s->tilt_x);
    mat4_rotate_y(ry, s->tilt_y);
    mat4_mul(m, ry, rx);
}

static void mvp_matrix(const struct scene_state *s, mat4 mvp, mat4 model)
{
    mat4 proj, view, pv;
    mat4_perspective(proj, fovy(), (float)FB_W / FB_H, CAM_DIST - 300, CAM_DIST + 300);
    mat4_translate(view, 0, 0, -CAM_DIST);
    mat4_mul(pv, proj, view);
    model_matrix(s, model);
    mat4_mul(mvp, pv, model);
}

/* the top roll stays put; the bottom one drops as the scroll opens */
static float top_y(void) { return PAPER_H / 2.0f; }

bool scene_locate(const struct scene_state *s, float fx, float fy, float *px, float *py)
{
    float t = tanf(fovy() / 2);
    float nx = fx / FB_W * 2 - 1, ny = 1 - fy / FB_H * 2;
    /* ray from the camera in world space */
    float o[3] = {0, 0, CAM_DIST}, d[3] = {nx * t * FB_W / FB_H, ny * t, -1};
    /* into object space: the inverse of a rotation is its transpose */
    mat4 m;
    model_matrix(s, m);
    float oo[3], dd[3];
    for (int i = 0; i < 3; i++) {
        oo[i] = m[i * 4 + 0] * o[0] + m[i * 4 + 1] * o[1] + m[i * 4 + 2] * o[2];
        dd[i] = m[i * 4 + 0] * d[0] + m[i * 4 + 1] * d[1] + m[i * 4 + 2] * d[2];
    }
    if (fabsf(dd[2]) < 1e-6f)
        return false;
    float k = -oo[2] / dd[2]; /* where the ray meets the sheet plane z = 0 */
    *px = oo[0] + k * dd[0] + PAPER_W / 2.0f;
    *py = top_y() - (oo[1] + k * dd[1]);
    return true;
}

/* ───────────── public ───────────── */

bool scene_init(void)
{
    S.scene_prog = gl_program(SCENE_VS, SCENE_FS);
    S.shadow_prog = gl_program(SHADOW_VS, SHADOW_FS);
    S.post_prog = gl_program(POST_VS, POST_FS);
    if (!S.scene_prog || !S.shadow_prog || !S.post_prog)
        return false;

    S.roll_tex = make_roll_texture();
    S.cap_tex = make_cap_texture();
    uint32_t white = RGBA(255, 255, 255, 255);
    S.white_tex = make_texture(&white, 1, 1, false);
    uint32_t blank[4] = {0};
    S.paper_tex = make_texture(blank, 2, 2, false);

    glGenTextures(1, &S.fbo_tex);
    glBindTexture(GL_TEXTURE_2D, S.fbo_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, FB_W, FB_H, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glGenRenderbuffers(1, &S.fbo_depth);
    glBindRenderbuffer(GL_RENDERBUFFER, S.fbo_depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, FB_W, FB_H);
    glGenFramebuffers(1, &S.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, S.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, S.fbo_tex, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, S.fbo_depth);
    bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    /* one triangle covering the whole window */
    static const float tri[] = {-1, -1, 0, 3, -1, 0, -1, 3, 0};
    glGenBuffers(1, &S.tri_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, S.tri_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof tri, tri, GL_STATIC_DRAW);
    return ok;
}

void scene_set_paper(const struct canvas *paper)
{
    glBindTexture(GL_TEXTURE_2D, S.paper_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, paper->w, paper->h, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                 paper->px);
}

static void draw_with(GLuint prog, const struct mesh *m, GLuint tex, const mat4 mvp,
                      const mat4 model, float shade, float bands)
{
    glUseProgram(prog);
    glUniform1f(glGetUniformLocation(prog, "u_shade"), shade);
    glUniform1f(glGetUniformLocation(prog, "u_bands"), bands);
    glUniformMatrix4fv(glGetUniformLocation(prog, "u_mvp"), 1, GL_FALSE, mvp);
    float nm[9] = {model[0], model[1], model[2], model[4], model[5],
                   model[6], model[8], model[9], model[10]};
    glUniformMatrix3fv(glGetUniformLocation(prog, "u_normal"), 1, GL_FALSE, nm);
    glUniform2f(glGetUniformLocation(prog, "u_res"), FB_W, FB_H);
    /* light from the top left, mostly from the front */
    glUniform3f(glGetUniformLocation(prog, "u_light"), -0.34f, 0.48f, 0.81f);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);
    glUniform1i(glGetUniformLocation(prog, "u_tex"), 0);
    mesh_draw(m);
}

void scene_draw(const struct scene_state *s, int buf_w, int buf_h, unsigned target)
{
    float open = s->open < 0 ? 0 : s->open > 1 ? 1 : s->open;
    float len = PAPER_H * open, yt = top_y(), yb = yt - len;

    S.paper.n = S.roll.n = S.cap.n = S.shadow.n = 0;
    if (len >= 1)
        add_sheet(yt, len);
    /* while the scroll opens, the bottom roll also turns as it unrolls */
    float bottom = s->scroll - len + PAPER_H;
    add_roll(yt, s->scroll);
    add_roll(yb, bottom);

    /* shadow: a rectangle behind, a bit lower and to the right */
    float soft = 12, sx0 = -PAPER_W / 2.0f - 10, sx1 = PAPER_W / 2.0f + 10;
    float sy0 = yb - ROLL_R - 8, sy1 = yt + ROLL_R + 8, z = -2 * ROLL_R - 4;
    float w = sx1 - sx0, h = sy1 - sy0, ox = 6, oy = -8;
    mesh_quad(&S.shadow, V(sx0 + ox, sy0 + oy, z, 0, 0, 1, 0, 0, WHITE),
              V(sx1 + ox, sy0 + oy, z, 0, 0, 1, w, 0, WHITE),
              V(sx1 + ox, sy1 + oy, z, 0, 0, 1, w, h, WHITE),
              V(sx0 + ox, sy1 + oy, z, 0, 0, 1, 0, h, WHITE));

    mesh_upload(&S.paper);
    mesh_upload(&S.roll);
    mesh_upload(&S.cap);
    mesh_upload(&S.shadow);

    mat4 mvp, model;
    mvp_matrix(s, mvp, model);

    /* 1. the scene, small */
    glBindFramebuffer(GL_FRAMEBUFFER, S.fbo);
    glViewport(0, 0, FB_W, FB_H);
    glClearColor(0, 0, 0, 0);
    glClearDepthf(1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glDisable(GL_CULL_FACE);

    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(S.shadow_prog);
    glUniformMatrix4fv(glGetUniformLocation(S.shadow_prog, "u_mvp"), 1, GL_FALSE, mvp);
    glUniform2f(glGetUniformLocation(S.shadow_prog, "u_size"), w, h);
    glUniform1f(glGetUniformLocation(S.shadow_prog, "u_soft"), soft);
    mesh_draw(&S.shadow);
    glDisable(GL_BLEND);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    /* the rolls get strong stepped light, the sheet a gentle smooth one so
     * that its colours stay exact at rest */
    draw_with(S.scene_prog, &S.roll, S.roll_tex, mvp, model, 1.5f, 5);
    draw_with(S.scene_prog, &S.cap, S.cap_tex, mvp, model, 1.5f, 5);
    draw_with(S.scene_prog, &S.paper, S.paper_tex, mvp, model, 0.6f, 0);
    glDisable(GL_DEPTH_TEST);

    /* 2. blown up through the filter */
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glViewport(0, 0, buf_w, buf_h);
    glUseProgram(S.post_prog);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, S.fbo_tex);
    glUniform1i(glGetUniformLocation(S.post_prog, "u_scene"), 0);
    glUniform2f(glGetUniformLocation(S.post_prog, "u_low"), FB_W, FB_H);
    glUniform1f(glGetUniformLocation(S.post_prog, "u_pix"), (float)buf_w / FB_W);
    glUniform1f(glGetUniformLocation(S.post_prog, "u_time"), fmodf(s->time, 1000.0f));
    glUniform1f(glGetUniformLocation(S.post_prog, "u_glitch"), s->glitch);
    glBindBuffer(GL_ARRAY_BUFFER, S.tri_vbo);
    glDisableVertexAttribArray(1);
    glDisableVertexAttribArray(2);
    glDisableVertexAttribArray(3);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, 0);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}
