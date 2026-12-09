/* GLTHREAD=1: the game's OpenGL calls run on a thread of their own, so that the driver's work is done on
   another core while the game goes on.

   The game has one context, which its main thread and its render thread pass to each other with
   SDL_GL_MakeCurrent. Here the GL thread takes that context when it is made and keeps it; whichever thread of
   the game "has" the context writes its calls into a queue (one writer at a time, as the game itself makes
   sure). A wrapper (gen_gl.py) is a function which takes its arguments from the guest stack, so a queued call
   is that function plus a copy of the argument words: the GL thread runs it with a Cpu of its own whose stack
   pointer points at the copy, which lies in guest memory for that reason.

   Calls which return something, or take pointers into the game's memory, are run by the GL thread while the
   calling thread waits (gl_sync): the function then gets the caller's own Cpu. Small arrays (uniform values)
   are copied into the queue instead. When the game passes the context on, the queue is emptied first. */
#include <pthread.h>
#include <sched.h>
#include <string.h>
#include "real.h"

int gl_threading;    /* GLTHREAD=1 */
int gl_queue;        /* the GL thread has the context: the game's threads queue their calls */

enum { ARENA = 32 << 20, HEADER = 32, WRAP = 1, SYNC = 2, HOST = 4, BIGGEST = 4 << 20 };
typedef struct { void (*fn)(Cpu *); Cpu *cpu; void (*host)(void); u32 size, flags; } Queued;
_Static_assert(sizeof(Queued) <= HEADER, "queue header");

static u32 arena;                /* guest address of the queue */
static unsigned long long head, tail; /* bytes written and bytes done since the start; the place is % ARENA */
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t work = PTHREAD_COND_INITIALIZER, drained = PTHREAD_COND_INITIALIZER;
static int idle, waiting;        /* the GL thread sleeps; the render thread sleeps until the queue is empty */
static pthread_t worker;
static int started;
static unsigned long long syncs, queued, waits_full;
static unsigned long long idle_ns, host_ns, reported; /* GLTIME=1 */

static Queued *entry_at(unsigned long long position) { return (Queued *)host_ptr(arena + (u32)(position % ARENA)); }
static unsigned long long done(void) { return __atomic_load_n(&tail, __ATOMIC_ACQUIRE); }

static void *run(void *start) {
    static Cpu cpu; /* the registers of queued calls: only the stack pointer is used */
    current_cpu = &cpu;
    platform_thread(-1);
    ((void (*)(void))start)();
    __atomic_store_n(&started, 1, __ATOMIC_RELEASE);
    unsigned long long at = 0;
    for (;;) {
        unsigned long long end = __atomic_load_n(&head, __ATOMIC_ACQUIRE);
        if (at == end) {
            unsigned long long idle_from = gl_timing ? time_ns() : 0;
            /* nothing to do: look again for a while (the game is in the middle of a frame), then sleep */
            for (int spin = 0; spin < 4000 && at == end; spin++) {
                if (spin > 200) sched_yield();
                end = __atomic_load_n(&head, __ATOMIC_ACQUIRE);
            }
            if (at == end) {
                pthread_mutex_lock(&lock);
                __atomic_store_n(&idle, 1, __ATOMIC_SEQ_CST);
                while (at == (end = __atomic_load_n(&head, __ATOMIC_SEQ_CST))) pthread_cond_wait(&work, &lock);
                __atomic_store_n(&idle, 0, __ATOMIC_SEQ_CST);
                pthread_mutex_unlock(&lock);
            }
            if (idle_from) __atomic_add_fetch(&idle_ns, time_ns() - idle_from, __ATOMIC_RELAXED);
        }
        while (at != end) {
            Queued *e = entry_at(at);
            if (e->flags & HOST) {
                unsigned long long from = gl_timing ? time_ns() : 0;
                e->host();
                if (from) __atomic_add_fetch(&host_ns, time_ns() - from, __ATOMIC_RELAXED);
            }
            else if (e->flags & SYNC) e->fn(e->cpu);
            else if (!(e->flags & WRAP)) {
                cpu.sp.e = guest_address(e) + HEADER; /* the word there stands for the return address */
                e->fn(&cpu);
            }
            at += e->size;
            __atomic_store_n(&tail, at, __ATOMIC_RELEASE);
        }
        if (__atomic_load_n(&waiting, __ATOMIC_SEQ_CST)) {
            pthread_mutex_lock(&lock);
            pthread_cond_broadcast(&drained);
            pthread_mutex_unlock(&lock);
        }
    }
    return 0;
}
/* room for a header and size bytes in one piece; the caller fills it and calls publish */
static Queued *reserve(u32 size) {
    size = HEADER + ((size + 31) & ~31u);
    u32 place = head % ARENA, left = ARENA - place;
    if (left < size) { /* does not fit before the end: an entry which only says "go on at the start" */
        while (head + left - done() > ARENA) { waits_full++; sched_yield(); }
        Queued *e = entry_at(head);
        e->flags = WRAP; e->size = left;
        __atomic_store_n(&head, head + left, __ATOMIC_RELEASE);
    }
    while (head + size - done() > ARENA) { waits_full++; sched_yield(); }
    Queued *e = entry_at(head);
    e->size = size; e->flags = 0;
    return e;
}
static void publish(Queued *e) {
    __atomic_store_n(&head, head + e->size, __ATOMIC_SEQ_CST);
    queued++;
    if (__atomic_load_n(&idle, __ATOMIC_SEQ_CST)) {
        pthread_mutex_lock(&lock);
        pthread_cond_signal(&work);
        pthread_mutex_unlock(&lock);
    }
}
/* wait until the GL thread has done everything queued so far */
void gl_finish_queue(void) {
    for (int spin = 0; spin < 2000; spin++) {
        if (done() == head) return;
        if (spin > 100) sched_yield();
    }
    pthread_mutex_lock(&lock);
    __atomic_store_n(&waiting, 1, __ATOMIC_SEQ_CST);
    while (done() != head) {
        struct timespec t;
        clock_gettime(CLOCK_REALTIME, &t);
        t.tv_nsec += 2000000; /* the GL thread looks at "waiting" without the lock: do not rely on its signal alone */
        if (t.tv_nsec >= 1000000000) { t.tv_nsec -= 1000000000; t.tv_sec++; }
        pthread_cond_timedwait(&drained, &lock, &t);
    }
    __atomic_store_n(&waiting, 0, __ATOMIC_SEQ_CST);
    pthread_mutex_unlock(&lock);
}

/* Queue fn with the words argument words that lie on the guest stack of c. */
void gl_async(void (*fn)(Cpu *), Cpu *c, unsigned words) {
    Queued *e = reserve(4 + 4 * words);
    e->fn = fn;
    memcpy((u8 *)e + HEADER + 4, host_ptr(c->sp.e + 4), 4 * words);
    publish(e);
}
/* The same, and argument number pointer points to bytes bytes which are copied into the queue. */
void gl_async_copy(void (*fn)(Cpu *), Cpu *c, unsigned words, unsigned pointer, u32 count, u32 unit) {
    u32 from = A(pointer), bytes = count * unit;
    if (!from || count > BIGGEST / unit) { gl_sync(fn, c); return; }
    u32 args = 4 + 4 * words;
    Queued *e = reserve(args + bytes);
    e->fn = fn;
    u8 *w = (u8 *)e + HEADER;
    memcpy(w + 4, host_ptr(c->sp.e + 4), 4 * words);
    memcpy(w + args, host_ptr(from), bytes);
    u32 copy = guest_address(w + args);
    memcpy(w + 4 + 4 * pointer, &copy, 4);
    publish(e);
}
/* Queue fn with argument words given here (not on a guest stack); data, if any, is copied behind them and its
   guest address stored in word number pointer. */
void gl_async_words(void (*fn)(Cpu *), const u32 *words, unsigned n, int pointer, const void *data, u32 bytes) {
    u32 args = 4 + 4 * n;
    Queued *e = reserve(args + (data ? bytes : 0));
    e->fn = fn;
    u8 *w = (u8 *)e + HEADER;
    memcpy(w + 4, words, 4 * n);
    if (data) {
        memcpy(w + args, data, bytes);
        u32 copy = guest_address(w + args);
        memcpy(w + 4 + 4 * pointer, &copy, 4);
    }
    publish(e);
}
int gl_on_worker(void) { return gl_queue && pthread_equal(pthread_self(), worker); }
/* a thread of the game while the GL thread has the context */
int gl_queued_here(void) { return gl_queue && !pthread_equal(pthread_self(), worker); }
/* Run fn(c) on the GL thread and wait for it. */
void gl_sync(void (*fn)(Cpu *), Cpu *c) {
    Queued *e = reserve(0);
    e->fn = fn; e->cpu = c; e->flags = SYNC;
    publish(e);
    syncs++;
    gl_finish_queue();
}
/* Run a host function on the GL thread; wait: until it is done. */
void gl_host(void (*fn)(void), int wait) {
    Queued *e = reserve(0);
    e->host = fn; e->flags = HOST;
    publish(e);
    if (wait) gl_finish_queue();
}
/* The render thread has a context and calls this once: the GL thread starts with start(), which makes the
   context current there. Returns when that is done. */
void gl_thread_start(void (*start)(void)) {
    arena = heap_alloc(ARENA, 4096);
    if (!arena) die(0, "no memory for the GL queue");
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 4 << 20);
    if (pthread_create(&worker, &a, run, (void *)start)) die(0, "no GL thread");
    while (!__atomic_load_n(&started, __ATOMIC_ACQUIRE)) sched_yield();
    gl_queue = 1;
    fprintf(stderr, "gl thread: started\n");
}
void gl_thread_report(unsigned frames) {
    if (!gl_threading) return;
    fprintf(stderr, "gl thread: %.0f calls queued per frame, %.1f waited for, queue full %.1f times\n",
            (double)queued / frames, (double)syncs / frames, (double)waits_full / frames);
    queued = syncs = waits_full = 0;
    if (gl_timing && gl_queue) { /* host calls: presenting the frame, which waits for the display */
        unsigned long long now = time_ns(), idle_was = __atomic_exchange_n(&idle_ns, 0, __ATOMIC_RELAXED),
                           host_was = __atomic_exchange_n(&host_ns, 0, __ATOMIC_RELAXED);
        if (reported)
            fprintf(stderr, "gl thread: %.1f ms per frame: %.1f without work, %.1f presenting, %.1f in GL calls\n",
                    (now - reported) * 1e-6 / frames, idle_was * 1e-6 / frames, host_was * 1e-6 / frames,
                    (double)(now - reported - idle_was - host_was) * 1e-6 / frames);
        reported = now;
    }
}
