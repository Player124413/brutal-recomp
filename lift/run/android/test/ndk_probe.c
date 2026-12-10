/* The shapes the lifter writes, in one file that has to compile anywhere the game is built: GCC on x86-64
 * (Linux, and the differential tests), GCC on aarch64 (the Switch) and clang from the NDK on arm64 (the
 * phone). Nothing here is called; it exists so that "the NDK cannot compile what the lifter emits" is a
 * ten second step in the workflow instead of the last thing a forty minute build does.
 *
 * check_shuffle.sh compiles it with the host compiler, and the APK job compiles it with the NDK's clang
 * for aarch64 — same file, so a fix in one place is checked in both.
 */
#include "cpu.h"
#include "guest_jmp.h"      /* what funcs.h brings in as well */
#include "guest_atomic.h"

/* pshufd: one vector, a mask */
Xmm probe_pshufd(Xmm a) {
    Xmm s = a;
    a.vd = x86_shuffle_self(s.vd, (v4u){3, 2, 1, 0});
    return a;
}

/* shufps: two vectors, a mask that reaches into the second */
Xmm probe_shufps(Xmm a, Xmm b) {
    Xmm t = a, s = b;
    a.vd = x86_shuffle(t.vd, s.vd, (v4u){0, 4, 1, 5});
    return a;
}

/* unpcklps / unpckhps */
Xmm probe_unpck(Xmm a, Xmm b) {
    Xmm t = a, s = b;
    a.vd = x86_shuffle(t.vd, s.vd, (v4u){2, 6, 3, 7});
    return a;
}

/* cvtdq2ps and the other direction, which are vector conversions */
Xmm probe_convert(Xmm a) {
    Xmm s = a, r;
    r.vf = __builtin_convertvector(s.vi, v4f);
    r.vi = __builtin_convertvector(s.vf, v4i);
    return r;
}

/* cmpss/cmpps/cmppd: a vector compare, the result used as a mask */
Xmm probe_compare(Xmm a, Xmm b) {
    Xmm t = a, s = b;
    t.vd = (v4u)(t.vf == s.vf);
    t.vq = (v2q)(t.vdf < s.vdf);
    t.vd = (v4u)(t.vf != t.vf);
    return t;
}

/* the scalar odds and ends the lifter emits */
u32 probe_bits(u32 q, u32 v) {
    u32 r = __builtin_ctz(q | 1u);
    r += 31 - __builtin_clz(v | 1u);
    r += __builtin_bswap32(v);
    r += (u32)__builtin_parity(v & 0xff);
    return r;
}

double probe_float(double d, float f) {
    return rint(d) + (double)rintf(f);
}

/* the two headers funcs.h also pulls in: the guest setjmp and the 8 byte compare and swap */
int probe_cas(Cpu *c, u32 where, u64 want, u64 value) {
    if (guest_cas64(where, &want, value))
        GUEST_SETJMP(c);
    return (int)want;
}
