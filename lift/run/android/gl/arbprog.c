/* arbprog.c: ARB assembly programs -> GLSL ES 3.00. See arbprog.h.
   Plain C, so test/arb_test.c can run it on the host. */
#define _GNU_SOURCE
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "arbprog.h"
#include "glsl120_es300.h" /* the alpha test uniform names */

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
static void put(Buf *b, const char *s) { add(b, s, strlen(s)); }
static void putf(Buf *b, const char *fmt, ...) {
    char tmp[512];
    va_list a;
    va_start(a, fmt);
    int n = vsnprintf(tmp, sizeof tmp, fmt, a);
    va_end(a);
    if (n > 0) add(b, tmp, n < (int)sizeof tmp ? (size_t)n : sizeof tmp - 1);
}

/* ---- tokens ---- */
enum { T_WORD, T_NUM, T_PUNCT, T_END };
typedef struct { int kind; char text[64]; int line; } Tok;
enum { MAX_TOKENS = 4096 };

static int word_char(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.' ||
           c == '[' || c == ']' || c == '!';
}
static int tokenize(const char *src, Tok *toks, int max, char *err, size_t errcap) {
    int n = 0, line = 1;
    for (size_t i = 0; src[i];) {
        char c = src[i];
        if (c == '\n') { line++; i++; continue; }
        if (c == ' ' || c == '\t' || c == '\r') { i++; continue; }
        if (c == '#') { while (src[i] && src[i] != '\n') i++; continue; }
        if (n >= max) { snprintf(err, errcap, "program too long"); return -1; }
        if (c == ',' || c == ';' || c == '{' || c == '}' || c == '=' || c == '(' || c == ')' || c == '|' ||
            c == '-' || c == '+') {
            toks[n].kind = T_PUNCT;
            toks[n].text[0] = c;
            toks[n].text[1] = 0;
            toks[n].line = line;
            n++;
            i++;
            continue;
        }
        if ((c >= '0' && c <= '9') || (c == '.' && src[i + 1] >= '0' && src[i + 1] <= '9')) {
            size_t j = i;
            while (src[j] && (src[j] == '.' || (src[j] >= '0' && src[j] <= '9') || src[j] == 'e' || src[j] == 'E' ||
                              ((src[j] == '-' || src[j] == '+') && (src[j - 1] == 'e' || src[j - 1] == 'E'))))
                j++;
            snprintf(toks[n].text, sizeof toks[n].text, "%.*s", (int)(j - i), src + i);
            toks[n].kind = T_NUM;
            toks[n].line = line;
            n++;
            i = j;
            continue;
        }
        if (word_char((unsigned char)c)) {
            size_t j = i;
            while (src[j] && word_char((unsigned char)src[j])) j++;
            snprintf(toks[n].text, sizeof toks[n].text, "%.*s", (int)(j - i > 63 ? 63 : j - i), src + i);
            toks[n].kind = T_WORD;
            toks[n].line = line;
            n++;
            i = j;
            continue;
        }
        snprintf(err, errcap, "unexpected character '%c'", c);
        return -1;
    }
    toks[n].kind = T_END;
    toks[n].text[0] = 0;
    toks[n].line = line;
    return n;
}

/* ---- symbols, declarations and the GLSL being written ---- */
enum { MAX_SYMS = 96, MAX_DECLS = 64 };
typedef struct { char name[48]; char repr[96]; } Sym;

typedef struct {
    int stage;
    ArbResult *out;
    const char *who;
    Sym syms[MAX_SYMS];
    int nsyms;
    char decls[MAX_DECLS][192]; /* global declarations, emitted before the body */
    int ndecls;
    char locals[MAX_DECLS][160]; /* TEMP and literal PARAM, declared in the body */
    int nlocals;
    Buf body;
    int temps; /* TEMP count, for the note */
    int attrs; /* ATTRIB count: the generic attribute index in ARB_vertex_program */
    int params;
} Gen;

static void gerr(Gen *g, const char *fmt, ...) {
    if (g->out->fatal) return;
    va_list a;
    va_start(a, fmt);
    vsnprintf(g->out->error, sizeof g->out->error, fmt, a);
    va_end(a);
    g->out->fatal = 1;
}
static void gnote(Gen *g, const char *what) {
    size_t at = strlen(g->out->notes);
    if (at + strlen(what) + 2 >= sizeof g->out->notes) return;
    snprintf(g->out->notes + at, sizeof g->out->notes - at, "%s\n", what);
}
static int decl_has(Gen *g, const char *line) {
    for (int i = 0; i < g->ndecls; i++)
        if (!strcmp(g->decls[i], line)) return 1;
    return 0;
}
static void decl(Gen *g, const char *line) {
    if (decl_has(g, line) || g->ndecls == MAX_DECLS) return;
    snprintf(g->decls[g->ndecls], sizeof g->decls[0], "%s", line);
    g->ndecls++;
}
static void local(Gen *g, const char *line) {
    for (int i = 0; i < g->nlocals; i++)
        if (!strcmp(g->locals[i], line)) return;
    if (g->nlocals == MAX_DECLS) return;
    snprintf(g->locals[g->nlocals], sizeof g->locals[0], "%s", line);
    g->nlocals++;
}
static Sym *sym(Gen *g, const char *name) {
    for (int i = 0; i < g->nsyms; i++)
        if (!strcmp(g->syms[i].name, name)) return &g->syms[i];
    return NULL;
}
static void define(Gen *g, const char *name, const char *repr) {
    Sym *s = sym(g, name);
    if (!s) {
        if (g->nsyms == MAX_SYMS) { gerr(g, "%s: too many names", g->who); return; }
        s = &g->syms[g->nsyms++];
        snprintf(s->name, sizeof s->name, "%s", name);
    }
    snprintf(s->repr, sizeof s->repr, "%s", repr);
}

/* ---- naming ---- */
/* fragment inputs (the fragment program's ATTRIB declarations) */
static const char *fragment_input(Gen *g, const char *rhs) {
    if (!strcmp(rhs, "fragment.color")) return "v_color";
    if (!strcmp(rhs, "fragment.texcoord[0]")) return "v_texcoord0";
    if (!strcmp(rhs, "fragment.texcoord[1]")) return "v_texcoord1";
    if (!strcmp(rhs, "fragment.texcoord[2]")) return "v_texcoord2";
    if (!strcmp(rhs, "fragment.texcoord[3]")) return "v_texcoord3";
    if (!strcmp(rhs, "fragment.texcoord[4]")) return "v_texcoord4";
    if (!strcmp(rhs, "fragment.texcoord[5]")) return "v_texcoord5";
    if (!strcmp(rhs, "fragment.texcoord[6]")) return "v_texcoord6";
    if (!strcmp(rhs, "fragment.texcoord[7]")) return "v_texcoord7";
    if (!strcmp(rhs, "fragment.position")) return "gl_FragCoord";
    return NULL;
}
/* outputs */
static const char *output_of(Gen *g, const char *rhs) {
    if (!strcmp(rhs, "result.position")) return "gl_Position";
    if (!strcmp(rhs, "result.color")) return g->stage == ARB_FRAGMENT ? "gles_fragcolor" : "v_color";
    if (!strcmp(rhs, "result.depth")) return "gl_FragDepth";
    if (!strcmp(rhs, "result.texcoord[0]")) return "v_texcoord0";
    if (!strcmp(rhs, "result.texcoord[1]")) return "v_texcoord1";
    if (!strcmp(rhs, "result.texcoord[2]")) return "v_texcoord2";
    if (!strcmp(rhs, "result.texcoord[3]")) return "v_texcoord3";
    if (!strcmp(rhs, "result.texcoord[4]")) return "v_texcoord4";
    if (!strcmp(rhs, "result.texcoord[5]")) return "v_texcoord5";
    if (!strcmp(rhs, "result.texcoord[6]")) return "v_texcoord6";
    if (!strcmp(rhs, "result.texcoord[7]")) return "v_texcoord7";
    if (!strcmp(rhs, "result.fogcoord")) return "v_fogcoord";
    return NULL;
}
/* state matrices: ARB names -> one of four uniforms the compat layer fills */
static int matrix_index(const char *rhs) {
    if (!strcmp(rhs, "state.matrix.mvp")) return 0;
    if (!strncmp(rhs, "state.matrix.modelview", 22)) return 1;
    if (!strncmp(rhs, "state.matrix.projection", 23)) return 2;
    if (!strncmp(rhs, "state.matrix.texture", 20)) return 3;
    return -1;
}
/* ---- operands ---- */
typedef struct { int neg, abs; char word[64]; int numeric; float value; } Src;

static int parse_src(Gen *g, Tok *t, int *i, Src *s, int depth) {
    memset(s, 0, sizeof *s);
    int sign = 1;
    while (t[*i].kind == T_PUNCT && (t[*i].text[0] == '-' || t[*i].text[0] == '+')) {
        if (t[*i].text[0] == '-') sign = -sign;
        (*i)++;
    }
    if (t[*i].kind == T_PUNCT && t[*i].text[0] == '|') {
        s->abs = 1;
        (*i)++;
    }
    if (t[*i].kind == T_PUNCT && t[*i].text[0] == '{') { /* { 0.5 } literal, the x component is used */
        (*i)++;
        if (t[*i].kind == T_NUM) s->value = (float)strtod(t[*i].text, 0);
        else s->value = 1;
        s->numeric = 1;
        if (t[*i].kind != T_END) (*i)++;
        if (t[*i].kind == T_PUNCT && t[*i].text[0] == '}') (*i)++;
        s->neg = sign < 0;
        return 1;
    }
    if (t[*i].kind == T_NUM) {
        s->numeric = 1;
        s->value = (float)strtod(t[*i].text, 0);
        (*i)++;
        s->neg = sign < 0;
        return 1;
    }
    if (t[*i].kind == T_WORD) {
        snprintf(s->word, sizeof s->word, "%s", t[*i].text);
        (*i)++;
        s->neg = sign < 0;
        if (depth == 0 && t[*i].kind == T_PUNCT && t[*i].text[0] == '|') s->abs = 1, (*i)++;
        if (s->abs && (!t[*i].kind || t[*i].kind != T_PUNCT)) { /* nothing */ }
        return 1;
    }
    gerr(g, "%s: operand expected at line %d", g->who, t[*i].line);
    return 0;
}

/* Split a name into base and swizzle, using the symbol table for the base. */
static int resolve(Gen *g, const char *word, char *out, size_t cap) {
    Sym *s = sym(g, word);
    if (s) { snprintf(out, cap, "%s", s->repr); return 1; }
    /* trailing .xyzw (or .rgba / .stpq) is a swizzle */
    const char *dot = strrchr(word, '.');
    if (dot && dot[1] && !dot[2] /* one to four letters */) {
        char base[48];
        snprintf(base, sizeof base, "%.*s", (int)(dot - word), word);
        if ((s = sym(g, base))) { snprintf(out, cap, "%s%s", s->repr, dot); return 1; }
    }
    if (dot && dot[1] && dot[2] && !dot[3] && !dot[4] && !dot[5]) {
        char base[48];
        snprintf(base, sizeof base, "%.*s", (int)(dot - word), word);
        if ((s = sym(g, base))) { snprintf(out, cap, "%s%s", s->repr, dot); return 1; }
    }
    /* state.matrix.mvp.row[3] and friends: a row of a matrix uniform */
    if (!strncmp(word, "state.matrix.", 13)) {
        char mname[64];
        const char *rowp = strstr(word, ".row[");
        const char *colp = strstr(word, ".col[");
        const char *br = rowp ? rowp : colp;
        int idx = -1;
        if (br && br[6] >= '0' && br[6] <= '9') idx = br[6] - '0';
        size_t mlen = br ? (size_t)(br - word) : strlen(word);
        snprintf(mname, sizeof mname, "%.*s", (int)mlen, word);
        int k = matrix_index(mname);
        if (k < 0) k = 0;
        {
            char line[64];
            snprintf(line, sizeof line, "uniform mat4 arb_matrix%d;", k);
            decl(g, line);
        }
        if (idx >= 0) {
            if (rowp)
                snprintf(out, cap, "vec4(arb_matrix%d[0][%d], arb_matrix%d[1][%d], arb_matrix%d[2][%d], arb_matrix%d[3][%d])",
                         k, idx, k, idx, k, idx, k, idx);
            else
                snprintf(out, cap, "arb_matrix%d[%d]", k, idx);
            return 1;
        }
        snprintf(out, cap, "arb_matrix%d", k);
        return 1;
    }
    if (!strncmp(word, "texture[", 8)) {
        int n = atoi(word + 8);
        if (n < 0 || n > 7) return 0;
        snprintf(out, cap, "arb_sampler[%d]", n);
        return 1;
    }
    if (!strncmp(word, "program.local[", 14)) {
        int n = atoi(word + 14);
        if (n < 0 || n > 31) return 0;
        snprintf(out, cap, "arb_local[%d]", n);
        return 1;
    }
    if (!strncmp(word, "program.env[", 12)) {
        int n = atoi(word + 12);
        if (n < 0 || n > 31) return 0;
        snprintf(out, cap, "arb_env[%d]", n);
        return 1;
    }
    const char *fi = fragment_input(g, word);
    if (fi) { snprintf(out, cap, "%s", fi); return 1; }
    const char *oo = output_of(g, word);
    if (oo) { snprintf(out, cap, "%s", oo); return 1; }
    if (!strncmp(word, "vertex.attrib[", 14)) {
        int n = atoi(word + 14);
        char name[24];
        snprintf(name, sizeof name, "arb_attr%d", n);
        decl(g, "");
        snprintf(out, cap, "%s", name);
        return 1;
    }
    if (!strncmp(word, "fragment.attrib[", 16)) {
        int n = atoi(word + 16);
        char name[24];
        snprintf(name, sizeof name, "arb_fattr%d", n);
        /* generic fragment attributes are varyings: name them like the vertex side */
        snprintf(out, cap, "v_attr%d", n);
        return 1;
    }
    return 0;
}

/* Write a source operand as a GLSL expression of type vec4 (or float with scalar). */
static int emit_src(Gen *g, Src *s, Buf *b, int scalar) {
    if (s->numeric) {
        if (scalar) putf(b, "(%s%g)", s->neg ? "-" : "", s->value);
        else putf(b, "(%svec4(%g))", s->neg ? "-" : "", s->value);
        if (s->abs) gerr(g, "%s: |constant| is not supported", g->who);
        return 1;
    }
    char expr[160];
    if (!resolve(g, s->word, expr, sizeof expr)) {
        gerr(g, "%s: unknown name '%s'", g->who, s->word);
        return 0;
    }
    /* vertex.position and friends, when a program names them directly */
    if (!strcmp(s->word, "vertex.position")) snprintf(expr, sizeof expr, "arb_attr0");
    else if (!strcmp(s->word, "vertex.normal")) snprintf(expr, sizeof expr, "arb_attr1");
    if (s->abs) {
        if (scalar) putf(b, "%sabs(%s)", s->neg ? "-" : "", expr);
        else putf(b, "%sabs(%s)", s->neg ? "-" : "", expr);
        return 1;
    }
    /* an operand written as one component (v.x) is a float; wrap it so the GLSL type fits */
    size_t len = strlen(expr);
    int single = len >= 2 && expr[len - 2] == '.' && (expr[len - 1] == 'x' || expr[len - 1] == 'r') &&
                 len >= 3 && (expr[len - 3] == ']' || expr[len - 3] == ')' ||
                              (expr[len - 3] >= 'a' && expr[len - 3] <= 'z') ||
                              (expr[len - 3] >= '0' && expr[len - 3] <= '9'));
    if (scalar) {
        if (single) putf(b, "%s(%s)", s->neg ? "-" : "", expr);
        else putf(b, "%s(%s).x", s->neg ? "-" : "", expr);
    } else {
        if (single) putf(b, "%svec4(%s)", s->neg ? "-" : "", expr);
        else putf(b, "%s%s", s->neg ? "-" : "", expr);
    }
    return 1;
}

/* A destination: name plus optional write mask. */
typedef struct { char name[160]; char mask[8]; } Dst;
static int parse_dst(Gen *g, Tok *t, int *i, Dst *d) {
    memset(d, 0, sizeof *d);
    if (t[*i].kind != T_WORD) { gerr(g, "%s: destination expected at line %d", g->who, t[*i].line); return 0; }
    char word[64];
    snprintf(word, sizeof word, "%s", t[*i].text);
    (*i)++;
    char expr[160];
    if (!resolve(g, word, expr, sizeof expr)) {
        gerr(g, "%s: unknown destination '%s'", g->who, word);
        return 0;
    }
    snprintf(d->name, sizeof d->name, "%s", expr);
    /* the swizzle is part of the resolved name; a trailing mask on a symbol was resolved above */
    (void)word;
    return 1;
}

static int mask_of(const char *name, char *base, size_t cap, char *mask, size_t maskcap) {
    /* "r0.xyz" -> base "r0", mask "xyz"; "arb_local[3]" -> no mask */
    const char *dot = strrchr(name, '.');
    if (!dot) { snprintf(base, cap, "%.*s", (int)(cap - 1), name); mask[0] = 0; return 0; }
    int n = 0;
    for (const char *q = dot + 1; *q && n < 4; q++, n++)
        if (!strchr("xyzwrgbastpq", *q)) return 0;
    if (!n || dot[1] == 0) { snprintf(base, cap, "%.*s", (int)(cap - 1), name); mask[0] = 0; return 0; }
    snprintf(base, cap, "%.*s", (int)(dot - name), name);
    snprintf(mask, maskcap, "%.*s", n, dot + 1);
    return 1;
}
static void store(Gen *g, Dst *d, const char *value, int scalar) {
    Buf *b = &g->body;
    char base[96], mask[8];
    int masked = mask_of(d->name, base, sizeof base, mask, sizeof mask);
    int single_target = !strcmp(base, "gl_FragDepth") || !strcmp(base, "v_fogcoord");
    if (!masked) {
        if (scalar || single_target) putf(b, "    %s = %s;\n", base, value);
        else putf(b, "    %s = %s;\n", base, value);
        return;
    }
    for (const char *q = mask; *q; q++) {
        if (scalar || single_target) putf(b, "    %s.%c = %s;\n", base, *q, value);
        else putf(b, "    %s.%c = (%s).%c;\n", base, *q, value, *q);
    }
}

/* ---- instructions ---- */
static const char *const opcodes[] = {
    "MOV", "MUL", "ADD", "SUB", "MAD", "DP3", "DP4", "RSQ", "RCP", "MIN", "MAX", "ABS", "FRC", "FLR",
    "POW", "LOG", "EX2", "SLT", "SGE", "SGT", "XPD", "NRM", "KIL", "TEX", "TXB", "TXP", "LIT",
};
static int known_opcode(const char *op) {
    for (size_t i = 0; i < sizeof opcodes / sizeof *opcodes; i++)
        if (!strcmp(opcodes[i], op)) return 1;
    return 0;
}
static int instruction(Gen *g, Tok *t, int *i) {
    const char *op = t[*i].text;
    int line = t[*i].line;
    (*i)++;
    if (!known_opcode(op)) {
        gerr(g, "%s: opcode '%s' (line %d) is not translated", g->who, op, line);
        return 0;
    }
    if (t[*i].kind == T_PUNCT && t[*i].text[0] == '(') {
        gerr(g, "%s: condition codes on '%s' (line %d) are not translated", g->who, op, line);
        return 0;
    }
    if (t[*i].kind == T_PUNCT && t[*i].text[0] == '{') { /* { ... } after KIL is allowed to be a literal */
        /* fall through: the literal is a source operand */
    }
    Dst d;
    if (!strcmp(op, "KIL")) {
        Src s;
        if (!parse_src(g, t, i, &s, 0)) return 0;
        put(&g->body, "    { vec4 k = ");
        if (!emit_src(g, &s, &g->body, 0)) return 0;
        put(&g->body, "; if (any(lessThan(k, vec4(0.0)))) discard; }\n");
        g->out->instructions++;
        return 1;
    }
    if (!strcmp(op, "TEX") || !strcmp(op, "TXB") || !strcmp(op, "TXP")) {
        Dst td;
        if (!parse_dst(g, t, i, &td)) return 0;
        if (t[*i].kind == T_PUNCT && t[*i].text[0] == ',') (*i)++;
        Src coord;
        if (!parse_src(g, t, i, &coord, 0)) return 0;
        if (t[*i].kind == T_PUNCT && t[*i].text[0] == ',') (*i)++;
        int unit = 0;
        if (t[*i].kind == T_WORD && !strncmp(t[*i].text, "texture[", 8)) {
            unit = atoi(t[*i].text + 8);
            (*i)++;
        }
        if (t[*i].kind == T_PUNCT && t[*i].text[0] == ',') (*i)++;
        if (t[*i].kind == T_WORD || t[*i].kind == T_NUM) (*i)++; /* the target: 2D, CUBE, 3D, RECT */
        if (strcmp(op, "TEX")) gnote(g, "TXB/TXP translated as TEX (no bias, no projective lookup)");
        Buf x = {0};
        putf(&x, "texture(arb_sampler[%d], (", unit);
        if (!emit_src(g, &coord, &x, 0)) { free(x.s); return 0; }
        put(&x, ").xy)");
        store(g, &td, x.s, 0);
        free(x.s);
        g->out->instructions++;
        return 1;
    }
    if (!parse_dst(g, t, i, &d)) return 0;
    if (t[*i].kind == T_PUNCT && t[*i].text[0] == ',') (*i)++;
    Src a, b, c;
    memset(&b, 0, sizeof b);
    memset(&c, 0, sizeof c);
    if (!parse_src(g, t, i, &a, 0)) return 0;
    int nsrc = 1;
    if (t[*i].kind == T_PUNCT && t[*i].text[0] == ',') { (*i)++; if (!parse_src(g, t, i, &b, 0)) return 0; nsrc = 2; }
    if (t[*i].kind == T_PUNCT && t[*i].text[0] == ',') { (*i)++; if (!parse_src(g, t, i, &c, 0)) return 0; nsrc = 3; }

    Buf x = {0};
    int scalar = 0;
    if (!strcmp(op, "MOV")) { if (!emit_src(g, &a, &x, 0)) return 0; }
    else if (!strcmp(op, "MUL")) { if (nsrc < 2) goto arity; if (!emit_src(g, &a, &x, 0)) return 0; put(&x, " * "); if (!emit_src(g, &b, &x, 0)) return 0; }
    else if (!strcmp(op, "ADD")) { if (nsrc < 2) goto arity; if (!emit_src(g, &a, &x, 0)) return 0; put(&x, " + "); if (!emit_src(g, &b, &x, 0)) return 0; }
    else if (!strcmp(op, "SUB")) { if (nsrc < 2) goto arity; if (!emit_src(g, &a, &x, 0)) return 0; put(&x, " - "); if (!emit_src(g, &b, &x, 0)) return 0; }
    else if (!strcmp(op, "MAD")) {
        if (nsrc < 3) goto arity;
        if (!emit_src(g, &a, &x, 0)) return 0; put(&x, " * "); if (!emit_src(g, &b, &x, 0)) return 0;
        put(&x, " + "); if (!emit_src(g, &c, &x, 0)) return 0;
    }
    else if (!strcmp(op, "DP3") ) {
        if (nsrc < 2) goto arity;
        scalar = 1;
        put(&x, "dot(");
        if (!emit_src(g, &a, &x, 0)) return 0;
        put(&x, ".xyz, ");
        if (!emit_src(g, &b, &x, 0)) return 0;
        put(&x, ".xyz)");
    }
    else if (!strcmp(op, "DP4")) {
        if (nsrc < 2) goto arity;
        scalar = 1;
        put(&x, "dot(");
        if (!emit_src(g, &a, &x, 0)) return 0;
        put(&x, ", ");
        if (!emit_src(g, &b, &x, 0)) return 0;
        put(&x, ")");
    }
    else if (!strcmp(op, "RSQ")) { scalar = 1; put(&x, "inversesqrt("); if (!emit_src(g, &a, &x, 1)) return 0; put(&x, ")"); }
    else if (!strcmp(op, "RCP")) { scalar = 1; put(&x, "(1.0 / "); if (!emit_src(g, &a, &x, 1)) return 0; put(&x, ")"); }
    else if (!strcmp(op, "MIN")) { put(&x, "min("); if (!emit_src(g, &a, &x, 0)) return 0; put(&x, ", "); if (!emit_src(g, &b, &x, 0)) return 0; put(&x, ")"); }
    else if (!strcmp(op, "MAX")) { put(&x, "max("); if (!emit_src(g, &a, &x, 0)) return 0; put(&x, ", "); if (!emit_src(g, &b, &x, 0)) return 0; put(&x, ")"); }
    else if (!strcmp(op, "ABS")) { put(&x, "abs("); if (!emit_src(g, &a, &x, 0)) return 0; put(&x, ")"); }
    else if (!strcmp(op, "FRC")) { put(&x, "fract("); if (!emit_src(g, &a, &x, 0)) return 0; put(&x, ")"); }
    else if (!strcmp(op, "FLR")) { put(&x, "floor("); if (!emit_src(g, &a, &x, 0)) return 0; put(&x, ")"); }
    else if (!strcmp(op, "POW")) { put(&x, "pow("); if (!emit_src(g, &a, &x, 0)) return 0; put(&x, ", "); if (!emit_src(g, &b, &x, 0)) return 0; put(&x, ")"); }
    else if (!strcmp(op, "LOG")) { put(&x, "log2("); if (!emit_src(g, &a, &x, 0)) return 0; put(&x, ")"); }
    else if (!strcmp(op, "EX2")) { put(&x, "exp2("); if (!emit_src(g, &a, &x, 0)) return 0; put(&x, ")"); }
    else if (!strcmp(op, "SLT")) { put(&x, "vec4(lessThan("); if (!emit_src(g, &a, &x, 0)) return 0; put(&x, ", "); if (!emit_src(g, &b, &x, 0)) return 0; put(&x, "))"); }
    else if (!strcmp(op, "SGE")) { put(&x, "vec4(greaterThanEqual("); if (!emit_src(g, &a, &x, 0)) return 0; put(&x, ", "); if (!emit_src(g, &b, &x, 0)) return 0; put(&x, "))"); }
    else if (!strcmp(op, "SGT")) { put(&x, "vec4(greaterThan("); if (!emit_src(g, &a, &x, 0)) return 0; put(&x, ", "); if (!emit_src(g, &b, &x, 0)) return 0; put(&x, "))"); }
    else if (!strcmp(op, "XPD")) { put(&x, "vec4(cross("); if (!emit_src(g, &a, &x, 0)) return 0; put(&x, ".xyz, "); if (!emit_src(g, &b, &x, 0)) return 0; put(&x, ".xyz), 0.0)"); }
    else if (!strcmp(op, "NRM")) { put(&x, "vec4(normalize("); if (!emit_src(g, &a, &x, 0)) return 0; put(&x, ".xyz), 0.0)"); }
    else if (!strcmp(op, "LIT")) {
        /* lit(dst.x) = (1, max(x, 0), x > 0 ? pow(max(y, 0), clamp(w, -128, 128)) : 0, 1) */
        put(&x, "vec4(1.0, max(");
        if (!emit_src(g, &a, &x, 0)) return 0;
        put(&x, ".x, 0.0), (");
        if (!emit_src(g, &a, &x, 0)) return 0;
        put(&x, ".x > 0.0) ? pow(max(");
        /* the operand appears twice already; a third time is a copy, not an evaluation */
        if (!emit_src(g, &a, &x, 0)) return 0;
        put(&x, ".y, 0.0), clamp(");
        if (!emit_src(g, &a, &x, 0)) return 0;
        put(&x, ".w, -128.0, 128.0)) : 0.0, 1.0)");
    } else {
        gerr(g, "%s: opcode '%s' (line %d) is not translated", g->who, op, line);
        free(x.s);
        return 0;
    }
    if (x.n) {
        if (x.s[x.n - 1] == 0) x.s[x.n - 1] = 0;
        store(g, &d, x.s, scalar);
    }
    free(x.s);
    g->out->instructions++;
    if (g->out->fatal) return 0;
    return 1;
arity:
    gerr(g, "%s: '%s' at line %d has too few operands", g->who, op, line);
    return 0;
}

/* ---- declarations ---- */
static int declaration(Gen *g, Tok *t, int *i, const char *kind) {
    char names[16][64];
    int nnames = 0;
    while (t[*i].kind == T_WORD && nnames < 16) {
        snprintf(names[nnames++], sizeof names[0], "%s", t[*i].text);
        (*i)++;
        if (t[*i].kind == T_PUNCT && t[*i].text[0] == ',') { (*i)++; continue; }
        break;
    }
    if (!strcmp(kind, "TEMP")) {
        for (int k = 0; k < nnames; k++) {
            define(g, names[k], names[k]);
            char line[80];
            snprintf(line, sizeof line, "vec4 %s;", names[k]);
            local(g, line);
            g->temps++;
        }
        return 1;
    }
    if (t[*i].kind == T_PUNCT && t[*i].text[0] == '=') (*i)++;
    if (!strcmp(kind, "PARAM")) {
        if (t[*i].kind == T_PUNCT && t[*i].text[0] == '{' && t[*i + 1].kind == T_WORD &&
            !strncmp(t[*i + 1].text, "state.matrix.", 13)) {
            /* PARAM name[4] = { state.matrix.mvp }; : four rows of a matrix */
            char rhs[64];
            snprintf(rhs, sizeof rhs, "%s", t[*i + 1].text);
            int k = matrix_index(rhs);
            if (k < 0) k = 0;
            char line[64];
            snprintf(line, sizeof line, "uniform mat4 arb_matrix%d;", k);
            decl(g, line);
            for (int n = 0; n < nnames; n++) {
                char plain[48] = {0};
                int len = (int)strcspn(names[n], "[");
                snprintf(plain, sizeof plain, "%.*s", len, names[n]);
                char repr[96];
                snprintf(repr, sizeof repr, "arb_matrix%d", k);
                define(g, plain, repr);
                for (int row = 0; row < 4; row++) {
                    char indexed[64], col[160];
                    snprintf(indexed, sizeof indexed, "%s[%d]", plain, row);
                    snprintf(col, sizeof col, "vec4(arb_matrix%d[0][%d], arb_matrix%d[1][%d], arb_matrix%d[2][%d], arb_matrix%d[3][%d])",
                             k, row, k, row, k, row, k, row);
                    define(g, indexed, col);
                }
            }
            /* skip to the closing brace */
            while (t[*i].kind != T_END && !(t[*i].kind == T_PUNCT && t[*i].text[0] == '}')) (*i)++;
            if (t[*i].kind == T_PUNCT) (*i)++;
            return 1;
        }
        if (t[*i].kind == T_PUNCT && t[*i].text[0] == '{') { /* literal */
            (*i)++;
            float v[4] = {0, 0, 0, 0};
            for (int k = 0; k < 4 && t[*i].kind != T_END; k++) {
                int sign = 1;
                while (t[*i].kind == T_PUNCT && (t[*i].text[0] == '-' || t[*i].text[0] == '+')) {
                    if (t[*i].text[0] == '-') sign = -sign;
                    (*i)++;
                }
                if (t[*i].kind == T_NUM) { v[k] = sign * (float)strtod(t[*i].text, 0); (*i)++; }
                if (t[*i].kind == T_PUNCT && t[*i].text[0] == ',') (*i)++;
                if (t[*i].kind == T_PUNCT && t[*i].text[0] == '}') break;
            }
            if (t[*i].kind == T_PUNCT && t[*i].text[0] == '}') (*i)++;
            for (int k = 0; k < nnames; k++) {
                define(g, names[k], names[k]);
                char line[1152];
                snprintf(line, sizeof line, "const vec4 %s = vec4(%.9g, %.9g, %.9g, %.9g);", names[k], v[0], v[1], v[2], v[3]);
                local(g, line);
            }
            return 1;
        }
        if (t[*i].kind == T_WORD) {
            char rhs[64];
            snprintf(rhs, sizeof rhs, "%s", t[*i].text);
            (*i)++;
            char repr[96];
            if (!resolve(g, rhs, repr, sizeof repr)) {
                gerr(g, "%s: unknown parameter source '%s'", g->who, rhs);
                return 0;
            }
            if (!strncmp(repr, "arb_local[", 10)) decl(g, "uniform vec4 arb_local[32];");
            else if (!strncmp(repr, "arb_env[", 8)) decl(g, "uniform vec4 arb_env[32];");
            else if (!strncmp(repr, "arb_matrix", 10)) {
                char line[160];
                snprintf(line, sizeof line, "uniform mat4 %s;", repr);
                decl(g, line);
            } else if (!strncmp(repr, "arb_attr", 8) || !strncmp(repr, "v_", 2) || !strncmp(repr, "gl_", 3) ||
                       !strncmp(repr, "arb_texcoord", 12)) {
                /* an ATTRIB/OUTPUT name used as a parameter source: alias to it */
            } else {
                char line[160];
                snprintf(line, sizeof line, "uniform vec4 %s;", repr);
                decl(g, line);
            }
            for (int k = 0; k < nnames; k++) define(g, names[k], repr);
            return 1;
        }
        gerr(g, "%s: PARAM without a source", g->who);
        return 0;
    }
    if (!strcmp(kind, "ATTRIB") || !strcmp(kind, "OUTPUT")) {
        if (t[*i].kind != T_WORD) { gerr(g, "%s: %s without a source", g->who, kind); return 0; }
        char rhs[64];
        snprintf(rhs, sizeof rhs, "%s", t[*i].text);
        (*i)++;
        char repr[96];
        if (g->stage == ARB_VERTEX && !strcmp(kind, "ATTRIB")) {
            /* ARB_vertex_program: generic attribute n is the n-th ATTRIB declaration */
            int n = g->attrs++;
            snprintf(repr, sizeof repr, "arb_attr%d", n);
            char line[192];
            snprintf(line, sizeof line, "layout(location = %d) in vec4 %s;", n, repr);
            decl(g, line);
        } else if (!resolve(g, rhs, repr, sizeof repr)) {
            gerr(g, "%s: unknown %s source '%s'", g->who, kind, rhs);
            return 0;
        }
        if (g->stage == ARB_FRAGMENT && !strcmp(kind, "ATTRIB")) {
            if (!strncmp(repr, "v_", 2)) {
                char line[160];
                snprintf(line, sizeof line, "in vec4 %s;", repr);
                decl(g, line);
            }
        }
        if (!strcmp(kind, "OUTPUT")) {
            if (!strncmp(repr, "v_", 2)) {
                char line[160];
                snprintf(line, sizeof line, "%s vec4 %s;", g->stage == ARB_VERTEX ? "out" : "in", repr);
                decl(g, line);
            } else if (!strncmp(repr, "gl_FragDepth", 12)) {
                /* builtin */
            }
        }
        if (g->stage == ARB_VERTEX && !strcmp(kind, "ATTRIB")) {
            /* vertex.position and friends may also be named directly in an instruction */
            if (!strcmp(rhs, "vertex.position")) define(g, "vertex.position", repr);
            else if (!strcmp(rhs, "vertex.normal")) define(g, "vertex.normal", repr);
            else if (!strcmp(rhs, "vertex.color")) define(g, "vertex.color", repr);
            if (!strncmp(rhs, "vertex.texcoord[", 16)) {
                char line[160];
                snprintf(line, sizeof line, "out vec4 v_texcoord%.8s;", rhs + 16);
                decl(g, line);
            }
        }
        for (int k = 0; k < nnames; k++) {
            if (g->stage == ARB_VERTEX && !strcmp(kind, "ATTRIB") && !strcmp(names[k], rhs))
                continue; /* the name itself was bound above */
            define(g, names[k], repr);
        }
        return 1;
    }
    if (!strcmp(kind, "ALIAS")) {
        if (t[*i].kind != T_WORD || nnames < 1) { gerr(g, "%s: ALIAS without a source", g->who); return 0; }
        char repr[96];
        if (!resolve(g, t[*i].text, repr, sizeof repr)) {
            gerr(g, "%s: ALIAS of unknown '%s'", g->who, t[*i].text);
            return 0;
        }
        (*i)++;
        define(g, names[0], repr);
        return 1;
    }
    gerr(g, "%s: unknown declaration '%s'", g->who, kind);
    return 0;
}

char *arb_program_to_glsl_es(int stage, const char *source, const char *name, ArbResult *out, ArbParams *params) {
    memset(out, 0, sizeof *out);
    if (params) memset(params, 0, sizeof *params);
    if (!source) { snprintf(out->error, sizeof out->error, "%s: no source", name ? name : "program"); out->fatal = 1; return NULL; }
    Tok toks[MAX_TOKENS];
    char err[128];
    int n = tokenize(source, toks, MAX_TOKENS, err, sizeof err);
    if (n < 0) { snprintf(out->error, sizeof out->error, "%s: %s", name ? name : "program", err); out->fatal = 1; return NULL; }

    Gen g;
    memset(&g, 0, sizeof g);
    g.stage = stage;
    g.out = out;
    g.who = name ? name : (stage == ARB_FRAGMENT ? "fragment program" : "vertex program");

    int i = 0;
    Buf code = {0};
    if (toks[i].kind == T_WORD && !strncmp(toks[i].text, "!!ARB", 5)) {
        if (!strncmp(toks[i].text, "!!ARBvp", 7) && stage != ARB_VERTEX)
            gnote(&g, "a vertex program was handed to the fragment stage");
        if (!strncmp(toks[i].text, "!!ARBfp", 7) && stage != ARB_FRAGMENT)
            gnote(&g, "a fragment program was handed to the vertex stage");
        i++;
    } else {
        snprintf(out->error, sizeof out->error, "%s: not an ARB program (no !!ARBvp1.0 / !!ARBfp1.0)", g.who);
        out->fatal = 1;
        return NULL;
    }
    while (toks[i].kind != T_END && !out->fatal) {
        if (toks[i].kind == T_PUNCT && toks[i].text[0] == ';') { i++; continue; }
        if (toks[i].kind != T_WORD) {
            snprintf(out->error, sizeof out->error, "%s: '%s' at line %d", g.who, toks[i].text, toks[i].line);
            out->fatal = 1;
            break;
        }
        const char *word = toks[i].text;
        if (!strcmp(word, "PARAM") || !strcmp(word, "TEMP") || !strcmp(word, "ATTRIB") || !strcmp(word, "OUTPUT") ||
            !strcmp(word, "ALIAS")) {
            i++;
            declaration(&g, toks, &i, word);
        } else if (!strcmp(word, "ADDRESS") || !strcmp(word, "OPTION")) {
            snprintf(out->error, sizeof out->error, "%s: '%s' (line %d) is not supported by GLES", g.who, word, toks[i].line);
            out->fatal = 1;
        } else if (!strcmp(word, "END")) {
            i++;
        } else {
            instruction(&g, toks, &i);
        }
        /* skip to the end of the statement */
        while (toks[i].kind != T_END && !(toks[i].kind == T_PUNCT && toks[i].text[0] == ';')) i++;
        if (toks[i].kind == T_PUNCT) i++;
        if (g.body.bad) { snprintf(out->error, sizeof out->error, "%s: out of memory", g.who); out->fatal = 1; }
    }
    if (out->fatal) { free(code.s); free(g.body.s); return NULL; }

    /* the uniforms the compat layer always provides */
    if (g.stage == ARB_VERTEX) decl(&g, "uniform vec4 arb_local[32];");
    else decl(&g, "uniform vec4 arb_local[32];");
    decl(&g, "uniform vec4 arb_env[32];");
    decl(&g, "uniform vec4 arb_param[32];");
    if (g.stage == ARB_FRAGMENT) decl(&g, "uniform sampler2D arb_sampler[8];");

    put(&code, "#version 300 es\n/* translated from an ARB program: arbprog.c */\nprecision highp float;\nprecision highp int;\n");
    for (int k = 0; k < g.ndecls; k++)
        if (g.decls[k][0]) { put(&code, g.decls[k]); put(&code, "\n"); }
    if (g.stage == ARB_FRAGMENT) put(&code, "out vec4 gles_fragcolor;\n");
    put(&code, "void gles_arb_body(void) {\n");
    for (int k = 0; k < g.nlocals; k++) { put(&code, "    "); put(&code, g.locals[k]); put(&code, "\n"); }
    if (g.body.n) add(&code, g.body.s, g.body.n);
    put(&code, "}\n");
    if (g.stage == ARB_FRAGMENT) {
        put(&code, "uniform int " GLES_ALPHA_TEST_UNIFORM ";\nuniform float " GLES_ALPHA_REF_UNIFORM ";\n");
        put(&code,
            "void main(void) {\n    gles_arb_body();\n"
            "    if (gles_alpha_test != 0) {\n"
            "        float gles_a = gles_fragcolor.a;\n"
            "        bool gles_keep = true;\n"
            "        int gles_f = gles_alpha_test;\n"
            "        if (gles_f == 0x200) gles_keep = false;\n"
            "        else if (gles_f == 0x201) gles_keep = gles_a < gles_alpha_ref;\n"
            "        else if (gles_f == 0x202) gles_keep = gles_a == gles_alpha_ref;\n"
            "        else if (gles_f == 0x203) gles_keep = gles_a <= gles_alpha_ref;\n"
            "        else if (gles_f == 0x204) gles_keep = gles_a > gles_alpha_ref;\n"
            "        else if (gles_f == 0x205) gles_keep = gles_a != gles_alpha_ref;\n"
            "        else if (gles_f == 0x206) gles_keep = gles_a >= gles_alpha_ref;\n"
            "        if (!gles_keep) discard;\n"
            "    }\n}\n");
    } else {
        put(&code, "void main(void) { gles_arb_body(); }\n");
    }
    free(g.body.s);
    if (code.bad) { free(code.s); snprintf(out->error, sizeof out->error, "%s: out of memory", g.who); out->fatal = 1; return NULL; }
    if (params) {
        /* named parameters, in declaration order: the compat layer binds them */
        for (int k = 0; k < g.nsyms && params->count < 64; k++) {
            const char *repr = g.syms[k].repr;
            if (!strncmp(repr, "arb_param", 9) || !strncmp(repr, "arb_local", 9) || !strncmp(repr, "arb_env", 7))
                continue;
            snprintf(params->name[params->count++], sizeof params->name[0], "%s", g.syms[k].name);
        }
    }
    return code.s;
}

void arb_free(char *text) { free(text); }
