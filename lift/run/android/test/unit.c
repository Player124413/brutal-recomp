/* Host tests for the parts of the Android port that need no phone: the GLSL and
   ARB translators, and the texture format decisions. Build and run from the repo
   root:   sh lift/run/android/test/run_tests.sh
   They run on the development machine, not on Android. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../gl/glsl120_es300.h"
#include "../gl/arbprog.h"
#include "../gl/formats.h"

static int failures, checks;
static void ok(int cond, const char *what, const char *detail) {
    checks++;
    if (cond) return;
    failures++;
    printf("FAIL: %s\n", what);
    if (detail) printf("      %s\n", detail);
}
static void has(const char *text, const char *needle, const char *what) {
    checks++;
    if (text && strstr(text, needle)) return;
    failures++;
    printf("FAIL: %s: does not contain '%s'\n", what, needle);
    if (text) printf("---- output ----\n%s----------------\n", text);
}
static void hasnt(const char *text, const char *needle, const char *what) {
    checks++;
    if (!text || !strstr(text, needle)) return;
    failures++;
    printf("FAIL: %s: still contains '%s'\n", what, needle);
}

static const char *vertex_shader =
    "#version 120\n"
    "// a shader like the game's: attribute, varying, texture matrix free\n"
    "attribute vec4 a_position;\n"
    "attribute vec3 a_normal;\n"
    "attribute vec2 a_uv;\n"
    "uniform mat4 u_mvp;\n"
    "uniform mat4 u_world;\n"
    "varying vec2 v_uv;\n"
    "varying vec3 v_normal;\n"
    "void main() {\n"
    "    v_uv = a_uv;\n"
    "    v_normal = mat3(u_world) * a_normal;   /* varying in a comment must not be renamed */\n"
    "    gl_Position = u_mvp * a_position;\n"
    "}\n";

static const char *fragment_shader =
    "#version 120\n"
    "uniform sampler2D u_diffuse;\n"
    "uniform vec4 u_tint;\n"
    "varying vec2 v_uv;\n"
    "varying vec3 v_normal;\n"
    "void main() {\n"
    "    vec4 tex = texture2D(u_diffuse, v_uv);\n"
    "    gl_FragColor = tex * u_tint;\n"
    "    if (tex.a < 0.01) gl_FragColor = vec4(0.0);\n"
    "}\n";

static void test_glsl(void) {
    GlslResult r;
    char *v = glsl120_to_es300(GLSL_STAGE_VERTEX, vertex_shader, "vertex test", &r);
    ok(v != NULL && !r.fatal, "the vertex shader translates", r.error);
    if (v) {
        has(v, "#version 300 es", "vertex shader version");
        has(v, "in vec4 a_position;", "attribute becomes in");
        has(v, "out vec2 v_uv;", "varying becomes out");
        hasnt(v, "attribute ", "no attribute left");
        hasnt(v, "varying ", "no varying left");
        hasnt(v, "#version 120", "the old version line is gone");
        hasnt(v, "varying in a comment", "comments are dropped (they cannot confuse the driver)");
        has(v, "precision highp float;", "vertex precision");
        glsl_free(v);
    }

    char *f = glsl120_to_es300(GLSL_STAGE_FRAGMENT, fragment_shader, "fragment test", &r);
    ok(f != NULL && !r.fatal, "the fragment shader translates", r.error);
    if (f) {
        has(f, "in vec2 v_uv;", "fragment varying becomes in");
        has(f, "texture(u_diffuse", "texture2D becomes texture");
        has(f, "out vec4 gles_fragcolor;", "the fragment output is declared");
        has(f, "gles_fragcolor = tex * u_tint", "gl_FragColor is renamed");
        has(f, "void gles_main(void);", "main is renamed");
        has(f, "void main(void) {", "a wrapper main is added");
        has(f, "discard", "the alpha test is in the wrapper");
        has(f, "0x203", "the alpha test knows GL_LEQUAL");
        hasnt(f, "gl_FragColor", "no desktop output name left");
        glsl_free(f);
    }

    /* a comment that names a desktop builtin must not stop the translation */
    const char *commented = "#version 120\n/* was: gl_Vertex */\nattribute vec4 p;\nvoid main() { gl_Position = p; }\n";
    char *c = glsl120_to_es300(GLSL_STAGE_VERTEX, commented, "commented", &r);
    ok(c != NULL && !r.fatal, "a commented out builtin is harmless", r.error);
    if (c) glsl_free(c);

    /* desktop fixed function state: must be refused, with the name in the message */
    const char *too_desktop = "#version 120\nvoid main() { gl_Position = gl_ModelViewProjectionMatrix * gl_Vertex; }\n";
    char *d = glsl120_to_es300(GLSL_STAGE_VERTEX, too_desktop, "fixed function", &r);
    ok(d == NULL && r.fatal, "fixed function builtins are refused", r.error);
    ok(strstr(r.error, "gl_ModelViewProjectionMatrix") != NULL, "the message names the builtin", r.error);
    ok(strstr(r.error, "fixed function") != NULL, "the message says why", r.error);
    if (d) glsl_free(d);

    /* a fragment shader that samples a cube map and uses derivatives */
    const char *fancy = "#version 120\n"
                        "varying vec3 v_dir;\nuniform samplerCube u_env;\n"
                        "void main() { vec3 c = textureCube(u_env, v_dir).rgb; gl_FragColor = vec4(c, 1.0); }\n";
    f = glsl120_to_es300(GLSL_STAGE_FRAGMENT, fancy, "cube", &r);
    ok(f != NULL, "textureCube translates", r.error);
    if (f) { has(f, "texture(u_env", "textureCube becomes texture"); glsl_free(f); }
}

static void test_arb(void) {
    ArbResult r;
    ArbParams p;
    const char *vp =
        "!!ARBvp1.0\n"
        "ATTRIB pos = vertex.position;\n"
        "ATTRIB nrm = vertex.normal;\n"
        "PARAM mvp[4] = { state.matrix.mvp };\n"
        "PARAM half = { 0.5, 0.5, 0.5, 1.0 };\n"
        "OUTPUT opos = result.position;\n"
        "OUTPUT ocol = result.color;\n"
        "TEMP t;\n"
        "DP4 opos.x, pos, mvp[0];\n"
        "DP4 opos.y, pos, mvp[1];\n"
        "DP4 opos.z, pos, mvp[2];\n"
        "DP4 opos.w, pos, mvp[3];\n"
        "DP3 t.x, nrm, nrm;\n"
        "RSQ t.y, t.x;\n"
        "MAD ocol, pos, t.y, half;\n"
        "END\n";
    char *v = arb_program_to_glsl_es(ARB_VERTEX, vp, "vertex program test", &r, &p);
    ok(v != NULL && !r.fatal, "the ARB vertex program translates", r.error);
    if (v) {
        has(v, "#version 300 es", "arb vertex version");
        has(v, "layout(location = 0) in vec4 arb_attr0;", "the first ATTRIB is attribute 0");
        has(v, "layout(location = 1) in vec4 arb_attr1;", "the second ATTRIB is attribute 1");
        has(v, "uniform mat4 arb_matrix0;", "state.matrix.mvp becomes a matrix uniform");
        has(v, "gl_Position.x = ", "writing one component of the position");
        has(v, "dot(arb_attr0, vec4(", "DP4 becomes a dot product");
        has(v, "inversesqrt", "RSQ becomes inversesqrt");
        has(v, "const vec4 half = vec4(0.5", "a literal PARAM becomes a constant");
        has(v, "vec4 t;", "TEMP becomes a local");
        has(v, "void main(void) { gles_arb_body(); }", "the vertex wrapper");
        ok(r.instructions == 7, "the instructions were counted", NULL);
        arb_free(v);
    }

    const char *fp =
        "!!ARBfp1.0\n"
        "ATTRIB uv = fragment.texcoord[0];\n"
        "PARAM scale = { 2.0, 2.0, 1.0, 1.0 };\n"
        "TEMP c;\n"
        "TEX c, uv, texture[0], 2D;\n"
        "MUL c, c, scale;\n"
        "MOV result.color, c;\n"
        "KIL c;\n"
        "END\n";
    char *f = arb_program_to_glsl_es(ARB_FRAGMENT, fp, "fragment program test", &r, &p);
    ok(f != NULL && !r.fatal, "the ARB fragment program translates", r.error);
    if (f) {
        has(f, "in vec4 v_texcoord0;", "fragment.texcoord[0] is the matching varying");
        has(f, "uniform sampler2D arb_sampler[8];", "texture units become samplers");
        has(f, "texture(arb_sampler[0], (", "TEX becomes a texture lookup");
        has(f, "gles_fragcolor = c;", "result.color is the fragment output");
        has(f, "discard", "KIL becomes discard");
        has(f, "void main(void) {\n    gles_arb_body();", "the fragment wrapper");
        has(f, "gles_alpha_test", "the alpha test is applied to ARB programs too");
        arb_free(f);
    }

    /* an opcode from a different generation: must be reported, not guessed */
    const char *weird = "!!ARBvp1.0\nTEMP a;\nFLR a, a;\nBRA somewhere;\nEND\n";
    char *w = arb_program_to_glsl_es(ARB_VERTEX, weird, "weird", &r, &p);
    ok(w == NULL && r.fatal, "an unknown opcode is refused", r.error);
    ok(strstr(r.error, "BRA") != NULL, "the message names the opcode", r.error);
    if (w) arb_free(w);
}

static void test_formats(void) {
    TexPlan p = tex_plan(0x83F3 /* DXT5 */, 0, 0, 4096);
    ok(p.verdict == TEX_TRANSCODE && p.dxt == DXT5, "DXT5 is transcoded", p.why);
    ok(p.internal == FMT_GL_RGBA8, "DXT5 becomes RGBA8", NULL);
    ok(tex_plan(0x1908, 0x1908, 0x1401, 0).verdict == TEX_PASS, "RGBA8 passes", NULL);
    ok(tex_plan(0x1909, 0x1909, 0x1401, 0).verdict == TEX_PASS, "luminance passes", NULL);
    TexPlan bgra = tex_plan(0x1908, 0x80E1, 0x8367, 0);
    ok(bgra.verdict == TEX_SWIZZLE, "BGRA is reordered", bgra.why);
    /* compressed data that is neither S3TC nor anything we can decode: refused
       loudly. If the game's own data ever turns out to be ETC2, this is the line
       that says so in the log (and the port would then upload it as it is). */
    ok(tex_plan(0x9278 /* COMPRESSED_RGBA8_ETC2_EAC */, 0, 0, 4096).verdict == TEX_UNSUPPORTED,
       "compressed formats other than S3TC are refused", NULL);
    ok(tex_plan(0x1907, 0x1907, 0x1401, 0).verdict == TEX_PASS, "RGB8 passes", NULL);

    /* a DXT1 block: red and blue, all pixels red */
    unsigned char block[8] = {0x00, 0xF8 /* 0xF800: red */, 0x1F, 0x00 /* 0x001F: blue */, 0, 0, 0, 0};
    unsigned char px[4 * 4 * 4];
    ok(dxt_decode(DXT1, block, 4, 4, px) == 0, "the DXT1 block decodes", NULL);
    ok(px[0] > 240 && px[1] < 15 && px[2] < 15, "index 0 is the first colour", NULL);
    ok(px[3] == 255, "opaque", NULL);
    /* index 3 in four colour mode: two thirds of the way to colour 1 */
    block[4] = 0xC0; /* two bits per pixel, pixel 3 = 3 */
    dxt_decode(DXT1, block, 4, 4, px);
    ok(px[12] > 60 && px[12] < 100 && px[14] > 50, "index 3 is the interpolation", NULL);
    /* with c0 < c1 the fourth index is transparent black */
    unsigned char block2[8] = {0x1F, 0x00, 0x00, 0xF8, 0xC0, 0, 0, 0};
    dxt_decode(DXT1, block2, 4, 4, px);
    ok(px[12] == 0 && px[13] == 0 && px[14] == 0 && px[15] == 0, "the three colour mode has a transparent index", NULL);
    /* DXT5 alpha: both endpoints and the middle of the table */
    unsigned char d5[16] = {0, 255, 0x08, 0, 0, 0, 0, 0, 0x00, 0xF8, 0x1F, 0x00, 0, 0, 0, 0};
    /* alpha: 3 bit indices, pixel 0 = 0 (alpha 0), pixel 1 = 1 (alpha 255) */
    dxt_decode(DXT5, d5, 4, 4, px);
    ok(px[3] == 0 && px[4 + 3] == 255, "DXT5 alpha endpoints", NULL);

    unsigned char src[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    unsigned char dst[8];
    bgra_to_rgba(dst, src, 2);
    ok(dst[0] == 3 && dst[1] == 2 && dst[2] == 1 && dst[3] == 4, "BGRA -> RGBA", NULL);
}

int main(void) {
    test_glsl();
    test_arb();
    test_formats();
    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
