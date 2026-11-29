#include "gl.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static GLuint compile(GLenum type, const char *src)
{
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetShaderInfoLog(s, sizeof log, NULL, log);
        fprintf(stderr, "emoji-pick-me: shader error:\n%s\n", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

GLuint gl_program(const char *vs, const char *fs)
{
    GLuint v = compile(GL_VERTEX_SHADER, vs), f = compile(GL_FRAGMENT_SHADER, fs);
    if (!v || !f)
        return 0;
    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glBindAttribLocation(p, 0, "a_pos");
    glBindAttribLocation(p, 1, "a_normal");
    glBindAttribLocation(p, 2, "a_uv");
    glBindAttribLocation(p, 3, "a_color");
    glLinkProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(p, sizeof log, NULL, log);
        fprintf(stderr, "emoji-pick-me: shader link error:\n%s\n", log);
        glDeleteProgram(p);
        return 0;
    }
    return p;
}

void mesh_add(struct mesh *m, struct vertex v)
{
    if (m->n == m->cap) {
        int cap = m->cap ? m->cap * 2 : 256;
        struct vertex *nv = realloc(m->v, sizeof *nv * (size_t)cap);
        if (!nv)
            return;
        m->v = nv;
        m->cap = cap;
    }
    m->v[m->n++] = v;
}

void mesh_quad(struct mesh *m, struct vertex a, struct vertex b, struct vertex c, struct vertex d)
{
    mesh_add(m, a);
    mesh_add(m, b);
    mesh_add(m, c);
    mesh_add(m, a);
    mesh_add(m, c);
    mesh_add(m, d);
}

void mesh_upload(struct mesh *m)
{
    if (!m->vbo)
        glGenBuffers(1, &m->vbo);
    glBindBuffer(GL_ARRAY_BUFFER, m->vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(sizeof *m->v * (size_t)m->n), m->v,
                 GL_DYNAMIC_DRAW);
}

void mesh_draw(const struct mesh *m)
{
    if (!m->n)
        return;
    glBindBuffer(GL_ARRAY_BUFFER, m->vbo);
    GLsizei st = sizeof(struct vertex);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(2);
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, st, (void *)offsetof(struct vertex, pos));
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, st, (void *)offsetof(struct vertex, normal));
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, st, (void *)offsetof(struct vertex, uv));
    glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, st, (void *)offsetof(struct vertex, color));
    glDrawArrays(GL_TRIANGLES, 0, m->n);
}

void mesh_free(struct mesh *m)
{
    if (m->vbo)
        glDeleteBuffers(1, &m->vbo);
    free(m->v);
    memset(m, 0, sizeof *m);
}

void mat4_identity(mat4 m)
{
    memset(m, 0, sizeof(mat4));
    m[0] = m[5] = m[10] = m[15] = 1;
}

void mat4_mul(mat4 out, const mat4 a, const mat4 b)
{
    mat4 r;
    for (int c = 0; c < 4; c++)
        for (int row = 0; row < 4; row++) {
            float s = 0;
            for (int k = 0; k < 4; k++)
                s += a[k * 4 + row] * b[c * 4 + k];
            r[c * 4 + row] = s;
        }
    memcpy(out, r, sizeof r);
}

void mat4_perspective(mat4 m, float fovy, float aspect, float n, float f)
{
    float t = 1.0f / tanf(fovy / 2);
    memset(m, 0, sizeof(mat4));
    m[0] = t / aspect;
    m[5] = t;
    m[10] = (f + n) / (n - f);
    m[11] = -1;
    m[14] = 2 * f * n / (n - f);
}

void mat4_translate(mat4 m, float x, float y, float z)
{
    mat4_identity(m);
    m[12] = x;
    m[13] = y;
    m[14] = z;
}

void mat4_rotate_x(mat4 m, float a)
{
    mat4_identity(m);
    m[5] = cosf(a);
    m[6] = sinf(a);
    m[9] = -sinf(a);
    m[10] = cosf(a);
}

void mat4_rotate_y(mat4 m, float a)
{
    mat4_identity(m);
    m[0] = cosf(a);
    m[2] = -sinf(a);
    m[8] = sinf(a);
    m[10] = cosf(a);
}

void mat4_rotate_z(mat4 m, float a)
{
    mat4_identity(m);
    m[0] = cosf(a);
    m[1] = sinf(a);
    m[4] = -sinf(a);
    m[5] = cosf(a);
}
