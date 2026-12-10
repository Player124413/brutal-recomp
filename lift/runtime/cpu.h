/* Guest CPU model for lifted x86-32 code. */
#ifndef CPU_H
#define CPU_H
#include <math.h>
#include <stdint.h>
#include <string.h>

typedef uint8_t u8;   typedef int8_t s8;
typedef uint16_t u16; typedef int16_t s16;
typedef uint32_t u32; typedef int32_t s32;
typedef uint64_t u64; typedef int64_t s64;

/* x87 registers: 80 bit where the host has it, double elsewhere (ARM64). */
#ifdef FP_DOUBLE
typedef double fp_t;
#define FPF(name) name
#else
typedef long double fp_t;
#define FPF(name) name##l
#endif

typedef union { u32 e; u16 x; struct { u8 l, h; } b; } Reg;
/* the v* members are GCC vectors: packed SSE operations become one host vector instruction (SSE, NEON) */
typedef float v4f __attribute__((vector_size(16)));
typedef double v2df __attribute__((vector_size(16)));
typedef u32 v4u __attribute__((vector_size(16)));
typedef s32 v4i __attribute__((vector_size(16)));
typedef u64 v2q __attribute__((vector_size(16)));
typedef s64 v2s __attribute__((vector_size(16)));
typedef union { u8 b[16]; u16 w[8]; u32 d[4]; s32 i[4]; u64 q[2]; float f[4]; double df[2];
                v4f vf; v2df vdf; v4u vd; v4i vi; v2q vq; } Xmm;

/* The lifter writes the SSE shuffles (pshufd, shufps, unpck*) as a shuffle of two 128 bit vectors with a
   mask, which is GCC's __builtin_shuffle — one host instruction there (SSE, NEON). clang does not have that
   builtin (its __builtin_shufflevector wants the indices spelled out one at a time, and here the mask is a
   vector), so on clang the same shuffle is a loop over the mask, with the mask indexing the concatenation of
   the two vectors the way GCC defines it. The mask is a constant at every call site, so the optimiser turns
   the loop back into a shuffle instruction; lift/run/android/test/check_shuffle.sh runs both versions of the
   same test against each other to be sure they agree. */
#if defined(__clang__)
static inline v4u x86_shuffle(v4u a, v4u b, v4u m) {
    v4u r;
    for (int i = 0; i < 4; i++) r[i] = m[i] < 4 ? a[m[i]] : b[m[i] - 4];
    return r;
}
static inline v4u x86_shuffle_self(v4u a, v4u m) { return x86_shuffle(a, a, m); }
#else
/* Variadic so that the mask, a compound literal with commas in it, arrives whole and unbracketed. */
#define x86_shuffle(...) __builtin_shuffle(__VA_ARGS__)
#define x86_shuffle_self(...) __builtin_shuffle(__VA_ARGS__)
#endif

typedef struct Cpu {
    Reg a, c, d, bx, sp, bp, si, di;
    Xmm x[8];
    fp_t st[8];
    u32 top;
    u16 fsw, fcw;
    u32 gs; /* guest address of the thread's TLS block */
    u32 rot, rotations; /* x87_rotate: by how much top was moved in all, and how often */
} Cpu;

typedef void (*GuestFn)(Cpu *);
void guest_indirect(Cpu *c, u32 target);
_Noreturn void guest_trap(Cpu *c, u32 addr);
void guest_import(Cpu *c, unsigned n); /* must pop the return address */
void guest_rdtsc(Cpu *c);
void guest_cpuid(Cpu *c);

#ifdef GUEST_SEGMENTS
/* Where the guest addresses cannot be mapped (Switch): the game image, the data
   area and the stack of the tests live in separate buffers. Anything else calls
   guest_fault. Each buffer needs 16 spare bytes at its end. */
extern u8 *g_seg[3];
extern const u32 g_seg_addr[3], g_seg_size[3];
_Noreturn void guest_fault(u32 addr);
static inline void *gptr(u32 a) {
    for (int i = 0; i < 3; i++)
        if (a - g_seg_addr[i] < g_seg_size[i]) return g_seg[i] + (a - g_seg_addr[i]);
    guest_fault(a);
}
#define GPTR(a) gptr(a)
#else
#ifdef GUEST_BASE /* a constant window: cheaper than loading the base every time */
#define g_base ((uintptr_t)GUEST_BASE)
#elif defined(LIFTED)
/* the lifted code sees the base as a constant (it is set once before the game runs), so that the compiler
   keeps it in a register instead of loading it after every store */
extern const uintptr_t g_base_const __asm__("g_base");
#define g_base g_base_const
#else
extern uintptr_t g_base;
#endif
#define GPTR(a) ((void *)(g_base + (u32)(a)))
#endif
/* Guest memory is read and written through one union type of its own, so that the compiler (with
   -fstrict-aliasing) knows that such an access never touches the Cpu, and can keep the guest registers in host
   registers. All guest accesses go through this type, so they still alias each other. */
typedef union { u8 m8; u16 m16; u32 m32; u64 m64; float mf32; double mf64; } __attribute__((packed)) GuestMem;
#define DEF_MEM(n, T) \
    static inline T rd##n(u32 a) { return ((const GuestMem *)GPTR(a))->m##n; } \
    static inline void wr##n(u32 a, T v) { ((GuestMem *)GPTR(a))->m##n = v; }
DEF_MEM(8, u8) DEF_MEM(16, u16) DEF_MEM(32, u32) DEF_MEM(64, u64)
DEF_MEM(f32, float) DEF_MEM(f64, double)
static inline Xmm rd128(u32 a) { Xmm v; memcpy(&v, GPTR(a), 16); return v; }
static inline void wr128(u32 a, Xmm v) { memcpy(GPTR(a), &v, 16); }

static inline void push32(Cpu *c, u32 v) { c->sp.e -= 4; wr32(c->sp.e, v); }
static inline u32 pop32(Cpu *c) { u32 v = rd32(c->sp.e); c->sp.e += 4; return v; }
static inline u8 parity8(u32 v) { return !__builtin_parity(v & 0xff); }

#define ST(i) (c->st[(c->top + (i)) & 7])
static inline void fpush(Cpu *c, fp_t v) { c->top = (c->top - 1) & 7; c->st[c->top] = v; }
static inline void fpop(Cpu *c) { c->top = (c->top + 1) & 7; }

/* The lifted code addresses the x87 registers by fixed numbers: where it cannot know top (after a call, where
   paths meet) it says what top it wants, X87_AT(k). If top is something else, the eight registers are turned
   until it is: programs see the registers only relative to top, so this changes nothing for them. */
static __attribute__((noinline, cold, unused)) void x87_rotate(Cpu *c, u32 want) {
    fp_t old[8];
    u32 by = (want - c->top) & 7;
    memcpy(old, c->st, sizeof old);
    for (int i = 0; i < 8; i++) c->st[(i + by) & 7] = old[i];
    c->top = want; c->rot = (c->rot + by) & 7; c->rotations++;
}
#define X87_AT(k) do { if (__builtin_expect(c->top != (k), 0)) x87_rotate(c, k); } while (0)

static inline void fcompare(Cpu *c, fp_t a, fp_t b) {
    u16 f = isunordered(a, b) ? 0x4500 : a < b ? 0x0100 : a == b ? 0x4000 : 0;
    c->fsw = (c->fsw & ~0x4700) | f;
}
static inline u16 fstatus(Cpu *c) { return (c->fsw & ~0x3800) | (c->top << 11); }

static inline fp_t fround(Cpu *c, fp_t v) {
    switch ((c->fcw >> 10) & 3) {
    case 0: return FPF(rint)(v);
    case 1: return FPF(floor)(v);
    case 2: return FPF(ceil)(v);
    default: return FPF(trunc)(v);
    }
}
/* x87 loads of float/double quiet signaling NaNs. The compiler may fold a
   round trip through fp_t away, so on x86 load with the real instruction. */
static inline fp_t ldf32(u32 a) {
#if defined(FP_DOUBLE) || !(defined(__i386__) || defined(__x86_64__))
    return rdf32(a);
#else
    float f = rdf32(a); fp_t v; __asm__ volatile("flds %1" : "=t"(v) : "m"(f)); return v;
#endif
}
static inline fp_t ldf64(u32 a) {
#if defined(FP_DOUBLE) || !(defined(__i386__) || defined(__x86_64__))
    return rdf64(a);
#else
    double f = rdf64(a); fp_t v; __asm__ volatile("fldl %1" : "=t"(v) : "m"(f)); return v;
#endif
}

/* addss/mulss with two NaNs return the first one, but C lets the compiler swap
   the operands. Only the differential test needs that bit exact. */
#ifdef STRICT_NAN
#define NANFIRST(p, e) ((p) != (p) ? (p) + (p) : (e))
#else
#define NANFIRST(p, e) (e)
#endif
/* addps/mulps (k f) and addpd/mulpd (k df) on the whole register: lane by lane where NaNs must be exact */
#ifdef STRICT_NAN
#define VNAN(d, s, n, k, op) for (int i_ = 0; i_ < (n); i_++) \
    { __typeof__((d).k[0]) p = (d).k[i_], q = (s).k[i_]; (d).k[i_] = NANFIRST(p, p op q); }
#else
#define VNAN(d, s, n, k, op) ((d).v##k = (d).v##k op (s).v##k)
#endif

/* Out of range and NaN give the x86 "integer indefinite" value. */
static inline s16 to_i16(fp_t v) { return v >= -32768 && v <= 32767 ? (s16)v : INT16_MIN; }
static inline s32 to_i32(fp_t v) { return v >= -2147483648.0 && v < 2147483648.0 ? (s32)v : INT32_MIN; }
static inline s64 to_i64(fp_t v) {
    return v >= -9223372036854775808.0 && v < 9223372036854775808.0 ? (s64)v : INT64_MIN;
}

static inline fp_t rdf80(u32 a) {
#ifdef FP_DOUBLE
    u64 m = rd64(a); u16 se = rd16(a + 8); int e = se & 0x7fff; double v;
    if (e == 0x7fff) v = (m << 1) ? NAN : INFINITY;
    else v = ldexp((double)m, (e ? e : 1) - 16383 - 63);
    return se & 0x8000 ? -v : v;
#else
    long double v = 0; memcpy(&v, GPTR(a), 10); return v;
#endif
}
static inline void wrf80(u32 a, fp_t v) {
#ifdef FP_DOUBLE
    u16 se = signbit(v) ? 0x8000 : 0; u64 m = 0; int e;
    if (isnan(v)) { se |= 0x7fff; m = 0xc000000000000000ull; }
    else if (isinf(v)) { se |= 0x7fff; m = 0x8000000000000000ull; }
    else if (v != 0) { double f = frexp(fabs(v), &e); m = (u64)ldexp(f, 64); se |= e + 16382; }
    wr64(a, m); wr16(a + 8, se);
#else
    memcpy(GPTR(a), &v, 10);
#endif
}
#endif
