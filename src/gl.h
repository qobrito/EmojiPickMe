/* Small OpenGL ES 2 helpers: shaders, meshes, 4x4 matrices. */
#ifndef GL_H
#define GL_H

#include <GLES2/gl2.h>
#include <stdbool.h>

/* Compiles and links a program; attribute locations are bound in order:
 * 0 a_pos, 1 a_normal, 2 a_uv, 3 a_color. Returns 0 on error. */
GLuint gl_program(const char *vs, const char *fs);

/* Interleaved vertex as the scene uses it. */
struct vertex {
    float pos[3];
    float normal[3];
    float uv[2];
    float color[4];
};

/* A growable triangle list, uploaded into a VBO. */
struct mesh {
    struct vertex *v;
    int n, cap;
    GLuint vbo;
};

void mesh_add(struct mesh *m, struct vertex v);
/* Adds the quad a-b-c-d (counter-clockwise) as two triangles. */
void mesh_quad(struct mesh *m, struct vertex a, struct vertex b, struct vertex c, struct vertex d);
void mesh_upload(struct mesh *m);
void mesh_draw(const struct mesh *m);
void mesh_free(struct mesh *m);

/* Column-major 4x4 matrices, like GLSL. */
typedef float mat4[16];
void mat4_identity(mat4 m);
void mat4_mul(mat4 out, const mat4 a, const mat4 b); /* out = a * b */
void mat4_perspective(mat4 m, float fovy, float aspect, float near, float far);
void mat4_translate(mat4 m, float x, float y, float z);
void mat4_rotate_x(mat4 m, float a);
void mat4_rotate_y(mat4 m, float a);
void mat4_rotate_z(mat4 m, float a);

#endif
