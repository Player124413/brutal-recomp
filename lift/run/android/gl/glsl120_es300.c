/* glsl120_es300.c: see glsl120_es300.h. Plain C, no GL, so it can be tested on the host
   (test/glsl_test.c). */
#define _GNU_SOURCE
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "glsl120_es300.h"

typedef struct { char *s; size_t n, cap; int bad; } Buf;

static int grow(Buf *b, size_t more) {
    if (b->bad) return 0;
    if (b->n + more + 1 <= b->cap) return 1;
    size_t cap = b->cap ? b->cap : 4096;
    while (cap < b->n + more + 1) cap *= 2;
    char *s = realloc(b->s, cap);
    if (!s) { b->bad = 1; return 0; }
    b->s = s; b->cap = cap;
    return 1;
}
static void add(Buf *b, const char *s, size_t n) {
    if (!n || !grow(b, n)) return;
    memcpy(b->s + b->n, s, n);
    b->n += n;
    b->s[b->n] = 0;
}
static void puts_(Buf *b, const char *s) { add(b, s, strlen(s)); }
static void newline(Buf *b) { add(b, "\n", 1); }

/* One rewrite rule. to == NULL means "this cannot be done on GLES": fatal. */
typedef struct { const char *from, *to; } Rule;

/* Desktop fixed function state and other things GLSL ES 3.00 does not have. They
   are listed so that a shader which needs them is reported, instead of failing to
   compile on the phone with a driver message. */
static const Rule vertex_rules[] = {
    {"attribute", "in"},
    {"varying", "out"},
    {"texture2D", "texture"},
    {"texture2DLod", "textureLod"},
    {"texture2DProj", "textureProj"},
    {"textureCube", "texture"},
    {"textureCubeLod", "textureLod"},
    {"texture3D", "texture"},
    {"texture1D", "texture"},
    {"shadow2D", "texture"},
    {"gl_Vertex", NULL}, {"gl_Normal", NULL}, {"gl_Color", NULL}, {"gl_SecondaryColor", NULL},
    {"gl_MultiTexCoord0", NULL}, {"gl_MultiTexCoord1", NULL}, {"gl_MultiTexCoord2", NULL},
    {"gl_MultiTexCoord3", NULL}, {"gl_MultiTexCoord4", NULL}, {"gl_MultiTexCoord5", NULL},
    {"gl_MultiTexCoord6", NULL}, {"gl_MultiTexCoord7", NULL},
    {"gl_FogCoord", NULL}, {"gl_FogFragCoord", NULL}, {"gl_ClipVertex", NULL}, {"gl_TexCoord", NULL},
    {"gl_FrontColor", NULL}, {"gl_BackColor", NULL}, {"gl_FrontSecondaryColor", NULL},
    {"gl_ModelViewMatrix", NULL}, {"gl_ProjectionMatrix", NULL}, {"gl_ModelViewProjectionMatrix", NULL},
    {"gl_NormalMatrix", NULL}, {"gl_TextureMatrix", NULL}, {"gl_ModelViewMatrixInverse", NULL},
    {"gl_ProjectionMatrixInverse", NULL}, {"gl_ModelViewProjectionMatrixInverse", NULL},
    {"gl_NormalScale", NULL}, {"gl_FrontMaterial", NULL}, {"gl_BackMaterial", NULL},
    {"gl_LightSource", NULL}, {"gl_LightModel", NULL}, {"gl_Fog", NULL}, {"gl_Point", NULL},
    {"noise1", NULL}, {"noise2", NULL}, {"noise3", NULL}, {"noise4", NULL},
    {"texture2DRect", NULL}, {"sampler2DRect", NULL}, {"sampler1D", NULL}, {"sampler3DRect", NULL},
};

static const Rule fragment_rules[] = {
    {"varying", "in"},
    {"texture2D", "texture"},
    {"texture2DProj", "textureProj"},
    {"texture2DLod", "textureLod"},
    {"texture2DProjLod", "textureProjLod"},
    {"textureCube", "texture"},
    {"textureCubeLod", "textureLod"},
    {"texture3D", "texture"},
    {"texture1D", "texture"},
    {"shadow2D", "texture"},
    {"gl_FragColor", "gles_fragcolor"},
    {"attribute", NULL},
    {"gl_FragData", NULL}, /* multiple render targets: the game writes one */
    {"gl_Vertex", NULL}, {"gl_Normal", NULL}, {"gl_Color", NULL}, {"gl_SecondaryColor", NULL},
    {"gl_FrontColor", NULL}, {"gl_BackColor", NULL}, {"gl_TexCoord", NULL},
    {"gl_FogFragCoord", NULL}, {"gl_ClipVertex", NULL},
    {"gl_ModelViewMatrix", NULL}, {"gl_ProjectionMatrix", NULL}, {"gl_ModelViewProjectionMatrix", NULL},
    {"gl_NormalMatrix", NULL}, {"gl_TextureMatrix", NULL},
    {"gl_FrontMaterial", NULL}, {"gl_LightSource", NULL}, {"gl_Fog", NULL},
    {"noise1", NULL}, {"noise2", NULL}, {"noise3", NULL}, {"noise4", NULL},
    {"texture2DRect", NULL}, {"sampler2DRect", NULL}, {"sampler1D", NULL}, {"sampler3DRect", NULL},
};

static int ident_start(unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
static int ident_char(unsigned char c) { return ident_start(c) || (c >= '0' && c <= '9'); }

static void note(GlslResult *r, const char *fmt, ...) {
    size_t at = strlen(r->notes);
    if (at + 40 >= sizeof r->notes) return;
    va_list a;
    va_start(a, fmt);
    vsnprintf(r->notes + at, sizeof r->notes - at, fmt, a);
    va_end(a);
    size_t n = strlen(r->notes);
    if (n + 2 < sizeof r->notes) { r->notes[n] = '\n'; r->notes[n + 1] = 0; }
    r->warnings++;
}

static void fail(GlslResult *r, const char *name, const char *what, const char *detail, size_t len) {
    if (r->fatal) return;
    snprintf(r->error, sizeof r->error, "%s: %.*s%s", name, (int)len, detail, what);
    r->fatal = 1;
}

/* The alpha test, which GLES lacks: glAlphaFunc sets the function and the
   reference value, glEnable(GL_ALPHA_TEST) switches it on. The uniform holds the
   GL enum, so the shader needs no table of its own. */
static void alpha_test_block(Buf *b) {
    puts_(b,
        "    if (gles_alpha_test != 0) {\n"
        "        float gles_a = gles_fragcolor.a;\n"
        "        bool gles_keep = true;\n"
        "        int gles_f = gles_alpha_test;\n"
        "        if (gles_f == 0x200) gles_keep = false;                          /* GL_NEVER */\n"
        "        else if (gles_f == 0x201) gles_keep = gles_a < gles_alpha_ref;   /* GL_LESS */\n"
        "        else if (gles_f == 0x202) gles_keep = gles_a == gles_alpha_ref;  /* GL_EQUAL */\n"
        "        else if (gles_f == 0x203) gles_keep = gles_a <= gles_alpha_ref;  /* GL_LEQUAL */\n"
        "        else if (gles_f == 0x204) gles_keep = gles_a > gles_alpha_ref;   /* GL_GREATER */\n"
        "        else if (gles_f == 0x205) gles_keep = gles_a != gles_alpha_ref;  /* GL_NOTEQUAL */\n"
        "        else if (gles_f == 0x206) gles_keep = gles_a >= gles_alpha_ref;  /* GL_GEQUAL */\n"
        "        if (!gles_keep) discard;\n"
        "    }\n");
}

char *glsl120_to_es300(int stage, const char *source, const char *name, GlslResult *out) {
    memset(out, 0, sizeof *out);
    if (!source) { fail(out, name ? name : "shader", " has no source", "", 0); return NULL; }
    const int frag = stage == GLSL_STAGE_FRAGMENT;
    const Rule *rules = frag ? fragment_rules : vertex_rules;
    const size_t nrules = frag ? sizeof fragment_rules / sizeof *fragment_rules
                               : sizeof vertex_rules / sizeof *vertex_rules;
    const char *who = name ? name : (frag ? "fragment shader" : "vertex shader");
    Buf body = {0};
    int saw_fragcolor = 0, saw_main = 0, line_start = 1;
    size_t n = strlen(source);

    for (size_t i = 0; i < n;) {
        unsigned char c = (unsigned char)source[i];

        if (line_start) { /* preprocessor lines are taken as a whole */
            size_t j = i;
            while (j < n && (source[j] == ' ' || source[j] == '\t')) j++;
            if (j < n && source[j] == '#') {
                size_t end = j;
                while (end < n && source[end] != '\n') end++;
                const char *line = source + j;
                size_t len = end - j;
                if (len >= 8 && !strncmp(line, "#version", 8)) {
                    note(out, "#version line dropped");
                } else if (len >= 10 && !strncmp(line, "#extension", 10)) {
                    note(out, "#extension line dropped (not needed: ES 3.00 has it, or it has no meaning there)");
                } else if (len >= 7 && !strncmp(line, "#pragma", 7)) {
                    /* no pragmas on the device */
                } else {
                    add(&body, line, len); /* #define and friends are kept as they are */
                }
                i = end;
                continue;
            }
            line_start = 0;
        }

        if (c == '/' && i + 1 < n && (source[i + 1] == '/' || source[i + 1] == '*')) {
            size_t k = i;
            if (source[i + 1] == '/') {
                while (k < n && source[k] != '\n') k++;
            } else {
                k = i + 2;
                while (k + 1 < n && !(source[k] == '*' && source[k + 1] == '/')) k++;
                k = k + 2 <= n ? k + 2 : n;
                for (size_t q = i; q < k; q++)
                    if (source[q] == '\n') newline(&body); /* keep the line count right */
            }
            i = k;
            continue;
        }

        if (ident_start(c)) {
            size_t j = i + 1;
            while (j < n && ident_char((unsigned char)source[j])) j++;
            size_t len = j - i;
            const char *word = source + i;
            int replaced = 0;
            for (size_t k = 0; k < nrules; k++) {
                if (strlen(rules[k].from) != len || strncmp(rules[k].from, word, len)) continue;
                if (!rules[k].to) {
                    snprintf(out->error, sizeof out->error, "%s: '%.*s' has no GLSL ES 3.00 equivalent "
                             "(desktop fixed function state)", who, (int)len, word);
                    out->fatal = 1;
                    free(body.s);
                    return NULL;
                }
                add(&body, rules[k].to, strlen(rules[k].to));
                if (len == 12 && !memcmp(word, "gl_FragColor", 12)) saw_fragcolor = 1;
                else note(out, "%.*s -> %s", (int)len, word, rules[k].to);
                replaced = 1;
                break;
            }
            if (!replaced && frag && len == 4 && !memcmp(word, "main", 4)) {
                /* renamed so that the wrapper below can apply the alpha test */
                puts_(&body, "gles_main");
                saw_main = 1;
                replaced = 1;
            }
            if (!replaced) add(&body, word, len);
            i = j;
            continue;
        }

        if (c == '\n') line_start = 1;
        add(&body, source + i, 1);
        i++;
    }
    if (body.bad) { free(body.s); fail(out, who, " is too large", "", 0); return NULL; }
    if (frag && !saw_main) note(out, "no main() found: the alpha test cannot be applied");
    if (frag && !saw_fragcolor) note(out, "the shader does not write gl_FragColor");

    Buf o = {0};
    puts_(&o, "#version 300 es\n");
    puts_(&o, "/* translated from desktop GLSL: glsl120_to_es300.c */\n");
    puts_(&o, "precision highp float;\nprecision highp int;\n");
    if (frag && saw_fragcolor) puts_(&o, "out vec4 gles_fragcolor;\n");
    if (body.n) {
        add(&o, body.s, body.n);
        if (body.s[body.n - 1] != '\n') newline(&o);
    }
    free(body.s);
    if (frag) {
        if (saw_fragcolor)
            puts_(&o, "uniform int " GLES_ALPHA_TEST_UNIFORM ";\nuniform float " GLES_ALPHA_REF_UNIFORM ";\n");
        if (saw_main) {
            puts_(&o, "void gles_main(void);\nvoid main(void) {\n    gles_main();\n");
            if (saw_fragcolor) alpha_test_block(&o);
            puts_(&o, "}\n");
        }
    }
    if (o.bad) { free(o.s); fail(out, who, " is too large", "", 0); return NULL; }
    return o.s;
}

void glsl_free(char *text) { free(text); }
