/* gl4es' shader conversion, on the development machine, without a driver.
 *
 * The phone log is full of "ERROR: 0:NNN: '[' : array index out of range '1'" and
 * "3 compilation errors. No code generated." — three per shader, always the same.
 * Three is the clue: those are the deferred shaders, which write four targets,
 * gl_FragData[0] through [3]. gl4es leaves gl_FragData alone (it is a built-in of
 * GLSL ES 1.00) and only adds "#extension GL_EXT_draw_buffers : enable" when it
 * believes the driver has more than one draw buffer (shaderconv.c). With one, the
 * shader goes to the driver unchanged, the driver sizes gl_FragData to one element,
 * and reports every index above it — [1], [2] and [3], three errors.
 *
 * So the number gl4es holds in hardext.maxdrawbuffers decides whether this game can
 * draw at all, and that number comes from the ES level gl4es was told (gl4es_glue.c):
 * on ES 3 the draw buffers are core and are queried, on "ES 2" they are counted from
 * the extension string only, and GL_EXT_draw_buffers is not listed by an ES 3 driver.
 *
 * This runs ConvertShader() twice with the two profiles and checks both outcomes, so
 * that the day the glue stops saying "ES 3" the reason is in a test and not in a log.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "gl/init.h"
#include "glx/hardext.h"
#include "gl/shaderconv.h"

/* the same shape as the game's deferred shaders: four targets */
static const char *mrt_fragment =
    "uniform sampler2D g_samNormal;\n"
    "void main() {\n"
    "    vec4 c = texture2D(g_samNormal, vec2(0.5));\n"
    "    gl_FragData[0] = c;\n"
    "    gl_FragData[1] = c * 0.5;\n"
    "    gl_FragData[2] = c * 0.25;\n"
    "    gl_FragData[3] = c * 0.125;\n"
    "}\n";

static int failures;
static void ok(int condition, const char *what) {
    if (!condition) { printf("  FAILED: %s\n", what); failures++; }
}

/* ConvertShader() reads hardext (what the driver can do) and globals4es (switches);
   without a driver there is nothing else to set up. */
static char *convert(int es, int maxdrawbuffers) {
    memset(&hardext, 0, sizeof hardext);
    memset(&globals4es, 0, sizeof globals4es);
    hardext.esversion = es;
    hardext.drawbuffers = maxdrawbuffers > 1;
    hardext.maxdrawbuffers = maxdrawbuffers;
    hardext.maxcolorattach = maxdrawbuffers;
    hardext.highp = 1;
    shaderconv_need_t need;
    memset(&need, 0, sizeof need);
    return ConvertShader(mrt_fragment, 0, &need);
}

int main(void) {
    printf("gl4es shader conversion check\n");

    /* what the phone has, once the glue tells gl4es the truth: ES 3.00, four buffers */
    char *es3 = convert(3, 4);
    ok(es3 != 0, "the shader converts with an ES 3 profile");
    if (es3) {
        ok(strstr(es3, "#extension GL_EXT_draw_buffers") != 0,
           "ES 3: the draw-buffer extension is added, so gl_FragData[1..3] are legal");
        ok(strstr(es3, "gl_FragData[3]") != 0, "ES 3: the fourth target is still written");
        ok(strncmp(es3, "#version 100", 12) == 0, "ES 3: still a GLSL ES 1.00 shader");
        free(es3);
    }

    /* what it was before: "ES 2", one buffer — and the shader goes out as it is */
    char *es2 = convert(2, 1);
    ok(es2 != 0, "the shader converts with an ES 2 profile");
    if (es2) {
        ok(strstr(es2, "GL_EXT_draw_buffers") == 0,
           "ES 2: no extension, which is what makes the driver report index 1, 2 and 3");
        ok(strstr(es2, "gl_FragData[1]") != 0,
           "ES 2: the out-of-range writes are passed on, not dropped");
        free(es2);
    }

    printf("%s\n", failures ? "FAILED" : "ok");
    return failures ? 1 : 0;
}
