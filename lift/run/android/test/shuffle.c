/* The SSE shuffles the lifter writes: x86_shuffle (shufps, unpck*) and x86_shuffle_self (pshufd).
 *
 * On GCC these are __builtin_shuffle of a mask, on clang a loop in cpu.h — and the NDK is clang while
 * Linux and the Switch are GCC, so both have to mean the same thing. This test computes every mask there
 * is straight from the definition ("the mask indexes the concatenation of the two vectors") and compares;
 * check_shuffle.sh runs it under both compilers and compares what they printed, so a divergence between
 * the two builds of the game would show up here rather than as a wrong picture on a phone.
 */
#include "cpu.h"
#include <stdio.h>

static int checks, failed;

static void bad(const char *what, int mask, int lane) {
    if (failed++ < 5)
        printf("  %s: mask %d (0%o), lane %d\n", what, mask, mask, lane);
}

/* Every 3 bit lane pattern, 4 lanes: 4096 masks, the whole domain of the 3 argument form. */
static void check_shuffle(void) {
    for (int k = 0; k < 8 * 8 * 8 * 8; k++) {
        v4u a = {0x11111111u, 0x22222222u, 0x33333333u, 0x44444444u};
        v4u b = {0x55555555u, 0x66666666u, 0x77777777u, 0x88888888u};
        v4u m;
        for (int i = 0; i < 4; i++)
            m[i] = (u32)(k >> (3 * i)) & 7u;
        v4u r = x86_shuffle(a, b, m);
        checks++;
        for (int i = 0; i < 4; i++) {
            u32 want = m[i] < 4 ? a[m[i]] : b[m[i] - 4];
            if (r[i] != want)
                bad("x86_shuffle", k, i);
        }
    }
}

/* Every 2 bit lane pattern: the 2 argument form, which the lifter only ever calls with lanes 0..3. */
static void check_shuffle_self(void) {
    for (int k = 0; k < 4 * 4 * 4 * 4; k++) {
        v4u a = {0xa0a0a0a0u, 0xb1b1b1b1u, 0xc2c2c2c2u, 0xd3d3d3d3u};
        v4u m;
        for (int i = 0; i < 4; i++)
            m[i] = (u32)(k >> (2 * i)) & 3u;
        v4u r = x86_shuffle_self(a, m);
        checks++;
        for (int i = 0; i < 4; i++) {
            if (r[i] != a[m[i]])
                bad("x86_shuffle_self", k, i);
        }
    }
}

/* And the constant masks, which is what the lifter actually emits: a mask it built from the instruction,
 * so the compiler sees it and turns the loop into one instruction. */
static void check_constant_masks(void) {
    Xmm t, s;
    for (int i = 0; i < 4; i++) {
        t.d[i] = 0x10u + (u32)i;
        s.d[i] = 0x20u + (u32)i;
    }
    Xmm r = t;
    r.vd = x86_shuffle(t.vd, s.vd, (v4u){0, 0, 4, 4});
    u32 want1[4] = {0x10, 0x10, 0x20, 0x20};
    checks++;
    for (int i = 0; i < 4; i++)
        if (r.d[i] != want1[i])
            bad("constant {0,0,4,4}", 0, i);

    r.vd = x86_shuffle(t.vd, s.vd, (v4u){0, 4, 1, 5});   /* unpcklps */
    u32 want2[4] = {0x10, 0x20, 0x11, 0x21};
    checks++;
    for (int i = 0; i < 4; i++)
        if (r.d[i] != want2[i])
            bad("constant {0,4,1,5}", 0, i);

    r.vd = x86_shuffle_self(t.vd, (v4u){3, 2, 1, 0});    /* pshufd $0x1b */
    u32 want3[4] = {0x13, 0x12, 0x11, 0x10};
    checks++;
    for (int i = 0; i < 4; i++)
        if (r.d[i] != want3[i])
            bad("constant {3,2,1,0}", 0, i);
}

int main(void) {
    check_shuffle();
    check_shuffle_self();
    check_constant_masks();
    printf("%d shuffle masks, %d failed\n", checks, failed);
    return failed != 0;
}
