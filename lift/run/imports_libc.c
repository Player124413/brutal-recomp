/* libc, libm and C++ runtime support. */
#include <errno.h>
#include <ctype.h>
#include <math.h>
#include <string.h>
#include <strings.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "runtime.h"

/* memory */
IMP(malloc) { RET(heap_alloc(A(0), 16)); }
IMP(free) { heap_free(A(0)); }
IMP(calloc) {
    u64 n = (u64)A(0) * A(1);
    u32 p = n >> 32 ? 0 : heap_alloc(n, 16);
    if (p) memset(host_ptr(p), 0, n);
    RET(p);
}
IMP(realloc) {
    u32 old = A(0), n = A(1), p = 0;
    if (!old) p = heap_alloc(n, 16);
    else if (!n) heap_free(old);
    else if (n <= heap_size(old)) p = old;
    else if ((p = heap_alloc(n, 16))) {
        memcpy(host_ptr(p), host_ptr(old), heap_size(old));
        heap_free(old);
    }
    RET(p);
}
IMP(memalign) { RET(heap_alloc(A(1), A(0))); }
IMP(posix_memalign) { u32 p = heap_alloc(A(2), A(1)); wr32(A(0), p); RET(p ? 0 : 12); }
IMP(getpagesize) { RET(4096); }

/* strings */
IMP(memcpy) { memcpy(P(0), P(1), A(2)); RET(A(0)); }
IMP(memmove) { memmove(P(0), P(1), A(2)); RET(A(0)); }
IMP(memset) { memset(P(0), A(1), A(2)); RET(A(0)); }
IMP(memcmp) { RET(memcmp(P(0), P(1), A(2))); }
IMP(memchr) { RETP(memchr(P(0), A(1), A(2))); }
IMP(strlen) { RET(strlen(S(0))); }
IMP(strcmp) { RET(strcmp(S(0), S(1))); }
IMP(strncmp) { RET(strncmp(S(0), S(1), A(2))); }
IMP(strcasecmp) { RET(strcasecmp(S(0), S(1))); }
IMP(strncasecmp) { RET(strncasecmp(S(0), S(1), A(2))); }
IMP(strcpy) { strcpy(S(0), S(1)); RET(A(0)); }
IMP(stpcpy) { RETP(stpcpy(S(0), S(1))); }
IMP(strncpy) { strncpy(S(0), S(1), A(2)); RET(A(0)); }
IMP(strcat) { strcat(S(0), S(1)); RET(A(0)); }
IMP(strncat) { strncat(S(0), S(1), A(2)); RET(A(0)); }
IMP(strchr) { RETP(strchr(S(0), A(1))); }
IMP(strrchr) { RETP(strrchr(S(0), A(1))); }
IMP(strstr) { RETP(strstr(S(0), S(1))); }
IMP(strpbrk) { RETP(strpbrk(S(0), S(1))); }
IMP(strspn) { RET(strspn(S(0), S(1))); }
IMP(strcspn) { RET(strcspn(S(0), S(1))); }
IMP(__strdup) {
    u32 n = strlen(S(0)) + 1, p = heap_alloc(n, 16);
    if (p) memcpy(host_ptr(p), P(0), n);
    RET(p);
}
IMP(strtol) { char *end; s32 v = strtol(S(0), &end, A(2)); if (A(1)) wr32(A(1), guest_address(end)); RET(v); }
IMP(strtoul) { char *end; u32 v = strtoul(S(0), &end, A(2)); if (A(1)) wr32(A(1), guest_address(end)); RET(v); }
IMP(strtod) { char *end; double v = strtod(S(0), &end); if (A(1)) wr32(A(1), guest_address(end)); fpush(c, v); }
IMP(tolower) { RET(tolower((int)A(0))); }
IMP(toupper) { RET(toupper((int)A(0))); }
IMP(isalnum) { RET(isalnum((int)A(0))); }
IMP(isalpha) { RET(isalpha((int)A(0))); }
IMP(isspace) { RET(isspace((int)A(0))); }

/* Stable merge sort like glibc's; the scratch space is guest memory because the
   comparator receives pointers into it. */
static void merge_sort(Cpu *c, u32 base, u32 n, u32 size, u32 cmp, u32 tmp) {
    if (n < 2) return;
    u32 left = n / 2, mid = base + left * size, end = base + n * size;
    merge_sort(c, base, left, size, cmp, tmp);
    merge_sort(c, mid, n - left, size, cmp, tmp);
    u32 a = base, b = mid, out = tmp;
    while (a < mid && b < end) {
        u32 args[2] = {a, b};
        u32 *from = (s32)call_guest(c, cmp, 2, args) <= 0 ? &a : &b;
        memcpy(host_ptr(out), host_ptr(*from), size);
        *from += size; out += size;
    }
    memcpy(host_ptr(out), host_ptr(a), mid - a);
    out += mid - a;
    memcpy(host_ptr(base), host_ptr(tmp), out - tmp);
}
IMP(qsort) {
    u32 base = A(0), n = A(1), size = A(2), cmp = A(3);
    u32 tmp = heap_alloc(n * size, 16);
    if (!tmp) die(c, "qsort: out of guest memory");
    merge_sort(c, base, n, size, cmp, tmp);
    heap_free(tmp);
}

/* time, environment */
IMP(time) { u32 t = time(0); if (A(0)) wr32(A(0), t); RET(t); }
IMP(gettimeofday) { struct timeval t; gettimeofday(&t, 0); if (A(0)) { wr32(A(0), t.tv_sec); wr32(A(0) + 4, t.tv_usec); } RET(0); }
IMP(clock) { RET(clock()); }
IMP(usleep) { unsigned long long t0 = time_ns(); usleep(A(0)); RET(0); wait_note(c, "usleep", t0); }
IMP(getenv) { RET(0); }
IMP(getpid) { RET(1000); }
IMP(getuid) { RET(1000); }
IMP(setlocale) { static u32 s; if (!s) { s = heap_alloc(2, 16); strcpy((char *)host_ptr(s), "C"); } RET(s); }
IMP(rand) { RET(rand() & 0x7fffffff); }
IMP(srand) { srand(A(0)); }

/* math: float and double results come back in st(0) */
#define MATH1(name) IMP(name) { fpush(c, name(F64(0))); } IMP(name##f) { fpush(c, name##f(F32(0))); }
MATH1(sin) MATH1(cos) MATH1(tan) MATH1(asin) MATH1(acos) MATH1(atan) MATH1(exp) MATH1(log)
MATH1(sqrt) MATH1(floor) MATH1(ceil)
IMP(sinh) { fpush(c, sinh(F64(0))); }
IMP(cosh) { fpush(c, cosh(F64(0))); }
IMP(sinhf) { fpush(c, sinhf(F32(0))); }
IMP(tanhf) { fpush(c, tanhf(F32(0))); }
IMP(log10f) { fpush(c, log10f(F32(0))); }
IMP(pow) { fpush(c, pow(F64(0), F64(2))); }
IMP(powf) { fpush(c, powf(F32(0), F32(1))); }
IMP(atan2) { fpush(c, atan2(F64(0), F64(2))); }
IMP(atan2f) { fpush(c, atan2f(F32(0), F32(1))); }
IMP(fmod) { fpush(c, fmod(F64(0), F64(2))); }
IMP(fmodf) { fpush(c, fmodf(F32(0), F32(1))); }
IMP(ldexp) { fpush(c, ldexp(F64(0), (int)A(2))); }
IMP(frexp) { int e; double v = frexp(F64(0), &e); wr32(A(2), e); fpush(c, v); }
IMP(modf) { double i, v = modf(F64(0), &i); wrf64(A(2), i); fpush(c, v); }
IMP(trunc) { fpush(c, trunc(F64(0))); }
IMP(sincos) { double v = F64(0); wrf64(A(2), sin(v)); wrf64(A(3), cos(v)); }
IMP(sincosf) { float v = F32(0); wrf32(A(1), sinf(v)); wrf32(A(2), cosf(v)); }

/* 64 bit division helpers of libgcc */
#define ARG64(i) (A(i) | (u64)A((i) + 1) << 32)
IMP(__divdi3) { RET64((s64)ARG64(0) / (s64)ARG64(2)); }
IMP(__moddi3) { RET64((s64)ARG64(0) % (s64)ARG64(2)); }
IMP(__udivdi3) { RET64(ARG64(0) / ARG64(2)); }
IMP(__umoddi3) { RET64(ARG64(0) % ARG64(2)); }

/* C++ runtime: function statics and destructors at exit (never run) */
IMP(__cxa_atexit) { RET(0); }
IMP(__cxa_guard_acquire) { RET(!rd8(A(0))); }
IMP(__cxa_guard_release) { wr8(A(0), 1); }
IMP(__cxa_guard_abort) { (void)c; }
IMP(_ZNSt8ios_base4InitC1Ev) { (void)c; }
IMP(_ZNSt8ios_base4InitD1Ev) { (void)c; }
static __thread u32 guest_errno;
static u32 errno_slot(void) {
    if (!guest_errno) { guest_errno = heap_alloc(4, 16); wr32(guest_errno, 0); }
    return guest_errno;
}
void set_guest_errno(int e) { wr32(errno_slot(), e); }
/* A host errno in i386 Linux numbers. Up to 34 they agree everywhere. */
int guest_errno_of(int host) {
    if (host <= 34) return host;
    if (host == ENAMETOOLONG) return 36;
    if (host == ENOSYS) return 38;
    if (host == ENOTEMPTY) return 39;
    if (host == ETIMEDOUT) return 110;
    /* sockets: i386 Linux numbers */
    switch (host) {
    case ENOTSOCK: return 88; case EMSGSIZE: return 90; case EAFNOSUPPORT: return 97; case EADDRINUSE: return 98;
    case EADDRNOTAVAIL: return 99; case ENETUNREACH: return 101; case ECONNABORTED: return 103;
    case ECONNRESET: return 104; case ENOBUFS: return 105; case EISCONN: return 106; case ENOTCONN: return 107;
    case ECONNREFUSED: return 111; case EHOSTUNREACH: return 113; case EALREADY: return 114;
    case EINPROGRESS: return 115;
    }
    return 5; /* EIO */
}
IMP(__errno_location) { RET(errno_slot()); }
IMP(abort) { die(c, "guest called abort"); }
IMP(exit) { die(c, "guest called exit(%d)", (int)A(0)); }
IMP(strtok) { RETP(strtok(P(0), S(1))); }

/* The Switch gives a game three cores. */
IMP(sysconf) { RET(A(0) == 30 /* _SC_PAGESIZE */ ? 4096 : A(0) == 84 || A(0) == 83 /* processors */ ? 3 : -1); }

/* ---- for the lifted FMOD libraries ---- */
IMP(ldexpf) { fpush(c, ldexpf(F32(0), (int)A(1))); }
IMP(log10) { fpush(c, log10(F64(0))); }
IMP(_ZdlPv) { heap_free(A(0)); } /* operator delete */
IMP(fcntl) { RET(0); }
IMP(chmod) { RET(0); }
IMP(chown) { RET(0); }
IMP(utime) { RET(0); }
IMP(__cxa_finalize) { RET(0); }
IMP(__gmon_start__) { RET(0); }
IMP(pthread_attr_setschedpolicy) { RET(0); }
IMP(__assert_fail) { die(c, "assertion failed: %s (%s:%u, %s)", S(0), S(1), A(2), A(3) ? S(3) : "?"); }
IMP(__stack_chk_fail) { die(c, "stack smashing detected"); }
