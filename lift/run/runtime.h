/* Host runtime for the lifted game. */
#ifndef RUNTIME_H
#define RUNTIME_H
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include "table.h"

typedef void (*Import)(Cpu *c);
void register_import(const char *name, Import fn);
Import find_import(const char *name);
void override_import(const char *name, Import fn);
void host_setup(void); /* runs before the game; a platform layer may override imports */
/* A guest function address that runs a host handler (GL entry points, vtables
   of stubbed objects). The handler sees the stack like an import. */
u32 fake_function(const char *name, Import fn);
#define IMP(name) \
    static void imp_##name(Cpu *c); \
    __attribute__((constructor)) static void reg_##name(void) { register_import(#name, imp_##name); } \
    static void imp_##name(Cpu *c)

/* The guest's 4 GB lie at g_base in the host (0 unless built with GUEST_BASE).
   Guest NULL stays NULL. */
static inline void *host_ptr(u32 a) { return a ? GPTR(a) : 0; }
_Noreturn void bad_host_pointer(const void *p);
static inline u32 guest_address(const void *p) {
    if (!p) return 0;
    uintptr_t a = (uintptr_t)p - g_base;
    if (a >> 31 >> 1) bad_host_pointer(p);
    return (u32)a;
}

/* cdecl arguments, counted in 32 bit slots; slot 0 is above the return address */
#define A(i) rd32(c->sp.e + 4 + 4 * (i))
#define P(i) host_ptr(A(i))
#define S(i) ((char *)host_ptr(A(i)))
#define F32(i) rdf32(c->sp.e + 4 + 4 * (i))
#define F64(i) rdf64(c->sp.e + 4 + 4 * (i))
#define RET(v) (c->a.e = (u32)(v))
#define RETP(p) (c->a.e = guest_address(p))
#define RET64(v) do { u64 r_ = (v); c->a.e = (u32)r_; c->d.e = (u32)(r_ >> 32); } while (0)

extern __thread Cpu *current_cpu; /* for the fault handler */
/* Fresh registers, thread local storage and the given stack for a guest thread. */
void guest_context(Cpu *c, u32 stack_top);
void set_guest_errno(int e); /* i386 Linux number */
int guest_errno_of(int host);
void profile_save(void);
void dump_threads(int sig); /* signals the guest threads one after another */

/* Call a guest function with 32 bit arguments (cdecl); returns eax. */
u32 call_guest(Cpu *c, u32 fn, int n, const u32 *args);

/* The platform (posix.c, switch/platform.c) */
/* zeroed read write guest memory, page aligned: 0 done, 1 the address is taken, -1 no memory */
int guest_map(u32 addr, u32 size);
unsigned long long time_ns(void);                     /* monotonic, for the STATS report */
void wait_note(Cpu *c, const char *what, unsigned long long start); /* a blocking import took time_ns() - start */
void wait_report(unsigned frames);                    /* print and reset the biggest waits of the render thread */
const char *platform_start(const char *game); /* first thing in main; may change the path */
void platform_signals(void);                   /* fault reports, time limit */
void platform_backtrace(void);                 /* prints the guest functions on the stack */
void platform_thread(int index);               /* first thing in a new guest thread */
void platform_report(void);                    /* STATS: CPU time of every thread, where the platform can tell */
void screen_size(int *w, int *h);              /* 1280x720, or RES=WxH from the environment */
void audio_report(void);                       /* STATS: how much sound went out and how loud */
void print_guest_frames(void *const *frames, int n);

/* sound (imports_audio.c): the sink under the ALSA emulation. audio_device_* is the host device (SDL in
   linux/window.c; weak defaults do nothing): open returns 0 when it works; write blocks while it is full. */
int audio_start(unsigned rate, unsigned channels);
void audio_write(const s16 *samples, unsigned frames);
int audio_device_open(unsigned rate, unsigned channels);
void audio_device_write(const s16 *samples, unsigned frames);

/* shared libraries (modules.c) */
void modules_load(void);
void modules_init(Cpu *c);
u32 module_export(const char *name);                       /* guest address, 0 if none */
int module_table(unsigned i, const Entry **table, unsigned *count);
void module_import(Cpu *c, unsigned n);                    /* import number >= 0x1000 */
const char *module_import_name(unsigned n);
void guest_indirect(Cpu *c, u32 target);
_Noreturn void die(Cpu *c, const char *format, ...);

void heap_init(u32 base, u32 size);
u32 heap_used(void); /* high water mark */
u32 heap_alloc(u32 size, u32 align);
void heap_free(u32 p);
u32 heap_size(u32 p);
_Noreturn void die(Cpu *c, const char *format, ...);
#endif
