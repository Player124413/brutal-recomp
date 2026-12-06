/* glibc ctype tables, scanf, locale and calendar functions. */
#include <ctype.h>
#include <locale.h>
#include <string.h>
#include <time.h>
#include "runtime.h"

/* __ctype_*_loc return a pointer to a pointer to entry 0 of a table -128..255 */
static u32 ctype_table(int width, u32 (*value)(int)) {
    u32 table = heap_alloc(384 * width, 16), ptr = heap_alloc(4, 16);
    for (int i = -128; i < 256; i++) {
        u32 v = value(i < 0 ? i + 256 : i);
        if (width == 2) wr16(table + 2 * (i + 128), v); else wr32(table + 4 * (i + 128), v);
    }
    wr32(ptr, table + 128 * width);
    return ptr;
}
static u32 classes(int c) { /* bit values of glibc's _ISbit on little endian, C locale */
    if (c > 127) return 0;
    return (isupper(c) ? 0x100 : 0) | (islower(c) ? 0x200 : 0) | (isalpha(c) ? 0x400 : 0) |
           (isdigit(c) ? 0x800 : 0) | (isxdigit(c) ? 0x1000 : 0) | (isspace(c) ? 0x2000 : 0) |
           (isprint(c) ? 0x4000 : 0) | (isgraph(c) ? 0x8000 : 0) | (isblank(c) ? 1 : 0) |
           (iscntrl(c) ? 2 : 0) | (ispunct(c) ? 4 : 0) | (isalnum(c) ? 8 : 0);
}
static u32 lower(int c) { return c < 128 ? tolower(c) : c; }
static u32 upper(int c) { return c < 128 ? toupper(c) : c; }
IMP(__ctype_b_loc) { static u32 t; if (!t) t = ctype_table(2, classes); RET(t); }
IMP(__ctype_tolower_loc) { static u32 t; if (!t) t = ctype_table(4, lower); RET(t); }
IMP(__ctype_toupper_loc) { static u32 t; if (!t) t = ctype_table(4, upper); RET(t); }

/* All scanf arguments are pointers. A single 'l' on an integer means 32 bit for
   the guest and 64 bit for the host, so it is dropped. */
static void host_format(char *out, size_t cap, const char *f) {
    size_t n = 0;
    while (*f && n + 4 < cap) {
        if (*f != '%') { out[n++] = *f++; continue; }
        out[n++] = *f++;
        while (*f && (*f == '*' || (*f >= '0' && *f <= '9')) && n + 4 < cap) out[n++] = *f++;
        if (f[0] == 'l' && f[1] != 'l' && strchr("diouxn", f[1])) f++;
    }
    out[n] = 0;
}
#define PTRS(i) P(i), P(i+1), P(i+2), P(i+3), P(i+4), P(i+5), P(i+6), P(i+7), \
    P(i+8), P(i+9), P(i+10), P(i+11), P(i+12), P(i+13), P(i+14), P(i+15)
IMP(__isoc99_sscanf) { char f[1024]; host_format(f, sizeof f, S(1)); RET(sscanf(S(0), f, PTRS(2))); }

IMP(strcoll) { RET(strcmp(S(0), S(1))); }
IMP(strerror) { static u32 s; if (!s) s = heap_alloc(128, 16); snprintf((char *)host_ptr(s), 128, "%s", strerror(A(0))); RET(s); }
IMP(localeconv) { /* only decimal_point, thousands_sep, grouping are ever read */
    static u32 s;
    if (!s) {
        s = heap_alloc(64, 16); u32 t = heap_alloc(4, 16);
        strcpy((char *)host_ptr(t), ".");
        for (u32 i = 0; i < 64; i += 4) wr32(s + i, t + 1);
        wr32(s, t);
    }
    RET(s);
}

/* i386 struct tm: nine ints, then gmtoff and zone (32 bit) */
static u32 put_tm(const struct tm *t) {
    static u32 g;
    if (!g) g = heap_alloc(48, 16);
    const int *v = &t->tm_sec;
    for (int i = 0; i < 9; i++) wr32(g + 4 * i, v[i]);
    wr32(g + 36, 0); wr32(g + 40, 0);
    return g;
}
static struct tm get_tm(u32 g) {
    struct tm t = {0};
    int *v = &t.tm_sec;
    for (int i = 0; i < 9; i++) v[i] = rd32(g + 4 * i);
    return t;
}
IMP(localtime) { time_t t = (s32)rd32(A(0)); RET(put_tm(localtime(&t))); }
IMP(gmtime) { time_t t = (s32)rd32(A(0)); RET(put_tm(gmtime(&t))); }
IMP(mktime) { struct tm t = get_tm(A(0)); RET(mktime(&t)); }
IMP(difftime) { fpush(c, (double)((s32)A(0) - (s32)A(1))); }
IMP(strftime) { struct tm t = get_tm(A(3)); RET(strftime(S(0), A(1), S(2), &t)); }

/* wchar_t is 32 bit on both sides */
#include <wchar.h>
#include <wctype.h>
IMP(iswspace) { RET(iswspace(A(0))); }
IMP(iswalnum) { RET(iswalnum(A(0))); }
IMP(wcslen) { RET(wcslen(P(0))); }
IMP(wcsncpy) { wcsncpy(P(0), P(1), A(2)); RET(A(0)); }
