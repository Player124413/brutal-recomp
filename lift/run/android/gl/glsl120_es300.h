/* Desktop GLSL (1.10 / 1.20, as the game's shaders are written) into GLSL ES 3.00,
   for Android, where only OpenGL ES exists.

   The game ships 13 shader containers with "#version 120" (see docs/importe.md);
   they use attribute/varying, gl_FragColor and texture2D. All of that is gone in
   GLSL ES 3.00. What cannot be translated (the fixed function builtins such as
   gl_Vertex, gl_ModelViewMatrix, gl_TexCoord) is reported as fatal instead of
   producing a shader that silently draws nothing.

   Fragment shaders get a wrapper around main which applies the alpha test: GLES
   has no GL_ALPHA_TEST, the game uses glAlphaFunc. */
#ifndef GLSL120_ES300_H
#define GLSL120_ES300_H
#include <stddef.h>

enum { GLSL_STAGE_VERTEX = 0, GLSL_STAGE_FRAGMENT = 1 };

typedef struct {
    int fatal;      /* 1: the shader cannot be expressed in GLSL ES 3.00 */
    int warnings;
    char error[256];    /* the first fatal reason, "" if none */
    char notes[1024];   /* what was changed, one line each, for the log */
} GlslResult;

/* Translate source into a malloc'd, NUL terminated string; NULL if fatal.
   name is only used in messages ("vertex shader 3"). */
char *glsl120_to_es300(int stage, const char *source, const char *name, GlslResult *out);
void glsl_free(char *text);

/* For the logs and the reporting: what a GLSL ES 3.00 fragment shader needs to
   know about the alpha test. The compat layer sets these uniforms. */
#define GLES_ALPHA_TEST_UNIFORM "gles_alpha_test"
#define GLES_ALPHA_REF_UNIFORM "gles_alpha_ref"

#endif
