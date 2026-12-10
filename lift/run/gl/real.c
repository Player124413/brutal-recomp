/* OpenGL on the host through EGL without a display (Mesa), for the game's
   desktop GL. The wrappers are generated; here is what needs thought: contexts,
   pointers the game keeps (strings, mapped buffers, sync objects) and arrays of
   pointers. SHOT=s saves the picture every s seconds to dump/; only the three
   frames before a picture are drawn unless DRAW=1. */
#include <pthread.h>
#include <string.h>
#include <time.h>
#include "real.h"
#include <EGL/eglext.h>
#ifdef ANDROID_GL
/* the Android build: OpenGL ES 3.00 through EGL, and the desktop GL emulation in
   front of it. Two of those exist: gl4es (third_party/gl4es, the default) and the
   built-in one (android/gl/compat.c), which GL4ES=0 switches back to. */
#include "compat.h"
#include "egl_android.h"
#ifdef GL4ES
#include "gl4es_glue.h"
#endif
#endif

int gl_drawing, gl_check, gl_no_flush;
#define HOST(name, ...) ({ static __typeof__(&name) h_; if (!h_) h_ = (__typeof__(&name))gl_address(#name); h_(__VA_ARGS__); })
#define glGetError_() ({ static __typeof__(&glGetError) h_; if (!h_) h_ = (__typeof__(&glGetError))gl_address("glGetError"); h_(); })
#define glGetIntegerv_(...) HOST(glGetIntegerv, __VA_ARGS__)
#define glReadPixels_(...) HOST(glReadPixels, __VA_ARGS__)
#define glGetBufferParameteriv_(...) HOST(glGetBufferParameteriv, __VA_ARGS__)
unsigned draw_calls;

static EGLDisplay display;
static EGLConfig config;
static EGLSurface surface;
static EGLContext first;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
enum { CONTEXTS = 32, WIDTH = 1280, HEIGHT = 720 };
static EGLContext contexts[CONTEXTS];
static u32 handles[CONTEXTS];

static void *(*resolver)(const char *name);
static void settings(void) {
    gl_check = getenv("GLERR") != 0;
    gl_timing = getenv("GLTIME") != 0;
    gl_no_flush = getenv("NOFLUSH") && strcmp(getenv("NOFLUSH"), "0");
    gl_cache_setup();
#ifdef ANDROID_GL
    /* the GL thread is on unless the settings say otherwise: on the Switch it
       raised the game from 18-26 to 26-30 FPS (docs/stand.md). NOFLUSH is left
       alone: it cost 15 FPS there, so android/platform.c does not set it. */
    gl_threading = !getenv("GLTHREAD") || strcmp(getenv("GLTHREAD"), "0");
#else
    gl_threading = getenv("GLTHREAD") && strcmp(getenv("GLTHREAD"), "0");
#endif
    if (gl_threading && gl_checking) { gl_threading = 0; fprintf(stderr, "gl thread: off, GLCACHE=check asks the driver from the render thread\n"); }
    gl_drawing = !getenv("SHOT") || getenv("DRAW");
}
void gl_use_host(void *(*address)(const char *name)) {
    resolver = address;
    settings();
    if (getenv("WINDOW")) gl_drawing = 1;
}
void *gl_address(const char *name) {
#ifdef ANDROID_GL
    /* The desktop GL emulation first, then the driver: what GLES cannot do is
       emulated, and everything else the driver knows is asked directly. */
#ifdef GL4ES
    if (android_gl4es_enabled()) { /* gl4es, unless GL4ES=0 */
        void *translated = android_gl4es_address(name);
        if (translated) return translated;
    } else
#endif
    {
        void *emulated = gl_compat_address(name);
        if (emulated) return emulated;
    }
#endif
    void *p = resolver ? resolver(name) : (void *)eglGetProcAddress(name);
    if (!p) fprintf(stderr, "gl: no host function %s\n", name);
    return p;
}
void gl_checked(const char *name) {
    static const char *seen[256];
    static int n;
    GLenum e = glGetError_();
    if (!e) return;
    for (int i = 0; i < n; i++)
        if (!strcmp(seen[i], name)) return;
    if (n < 256) seen[n++] = name;
    fprintf(stderr, "gl: error %04x after %s\n", e, name);
}

static void start(void) {
#ifdef ANDROID_GL
    /* called with the context lock held (gl_create_context) */
    display = android_egl_display();
    config = android_egl_config();
    if (display == EGL_NO_DISPLAY) die(0, "EGL: no display");
    surface = android_egl_create_surface();
    if (surface == EGL_NO_SURFACE) die(0, "EGL: no surface");
    settings();
    return;
#else
    PFNEGLGETPLATFORMDISPLAYEXTPROC platform = (void *)eglGetProcAddress("eglGetPlatformDisplayEXT");
    display = platform(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, 0);
    if (!eglInitialize(display, 0, 0) || !eglBindAPI(EGL_OPENGL_API)) die(0, "EGL: %x", eglGetError());
    static const EGLint attributes[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 24,
        EGL_STENCIL_SIZE, 8, EGL_NONE};
    static const EGLint size[] = {EGL_WIDTH, WIDTH, EGL_HEIGHT, HEIGHT, EGL_NONE};
    EGLint n = 0;
    if (!eglChooseConfig(display, attributes, &config, 1, &n) || !n) die(0, "EGL: no config");
    surface = eglCreatePbufferSurface(display, config, size);
    settings();
#endif
}
static u32 wanted; /* for the GL thread: the context to make current, and how that went */
static int made;
static void make_wanted(void);
u32 gl_create_context(void) {
    pthread_mutex_lock(&lock);
    if (!display) start();
    int i = 0;
    while (i < CONTEXTS && contexts[i]) i++;
#ifdef ANDROID_GL
    /* an OpenGL ES 3.00 context: without EGL_CONTEXT_CLIENT_VERSION the driver
       gives an ES 1.1 one, which cannot run the translated shaders */
    static const EGLint context_attributes[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    EGLContext context = i < CONTEXTS ? eglCreateContext(display, config, first, context_attributes) : EGL_NO_CONTEXT;
#else
    EGLContext context = i < CONTEXTS ? eglCreateContext(display, config, first, 0) : EGL_NO_CONTEXT;
#endif
    if (!context) die(0, "EGL: no context, %x", eglGetError());
    if (!first) first = context;
    contexts[i] = context;
    u32 handle = handles[i] = heap_alloc(16, 16);
    gl_who_event("creates context", handle);
    pthread_mutex_unlock(&lock);
    if (gl_queue) die(0, "GLTHREAD=1 works with one context, the game made a second one");
#ifdef ANDROID_GL
    android_egl_swap_interval(getenv("VSYNC") && !strcmp(getenv("VSYNC"), "0") ? 0 : 1);
    gl_compat_new_context(); /* nothing of the old context's objects is valid here */
#ifdef GL4ES
    android_gl4es_new_context();
#endif
#endif
    if (gl_threading) { /* the GL thread takes the context and keeps it, see thread.c */
        gl_cache_new_context();
        wanted = handle;
        gl_thread_start(make_wanted);
        return handle;
    }
    /* as SDL does, the new context becomes current */
    gl_make_current(handle);
    return handle;
}
static int make_current(u32 handle);
static void make_wanted(void) { made = make_current(wanted); }
int gl_make_current(u32 handle) {
    gl_who_event("makes current", handle);
    gl_cache_new_context();
    /* the game passes the context to another of its threads: the GL thread keeps it, the queue is emptied */
    if (gl_queued_here()) { gl_finish_queue(); return 0; }
    return make_current(handle);
}
static int make_current(u32 handle) {
#ifdef ANDROID_GL
    eglBindAPI(EGL_OPENGL_ES_API); /* per thread */
#else
    eglBindAPI(EGL_OPENGL_API); /* per thread */
#endif
    if (!handle) return eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT) ? 0 : -1;
    for (int i = 0; i < CONTEXTS; i++) {
        if (handles[i] != handle) continue;
        /* the surface can be current in one thread only */
        if (eglMakeCurrent(display, surface, surface, contexts[i]) ||
            eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, contexts[i])) {
#ifdef ANDROID_GL
            android_egl_note_context(contexts[i]); /* the GL thread, so a new surface can be made current */
#ifdef GL4ES
            /* gl4es queries the driver when it starts itself: a context has to be
               current, and this is the first moment there is one */
            android_gl4es_init();
#endif
#endif
            return 0;
        }
        fprintf(stderr, "EGL: make current failed, %x\n", eglGetError());
    }
    return -1;
}

static void save_picture(unsigned number) {
    static unsigned char pixels[WIDTH * HEIGHT * 4];
    REAL(glBindFramebuffer);
    GLint read = 0, pack = 0;
    glGetIntegerv_(GL_READ_FRAMEBUFFER_BINDING, &read);
    glGetIntegerv_(GL_PIXEL_PACK_BUFFER_BINDING, &pack);
    if (pack) return; /* try the next frame */
    fp(GL_READ_FRAMEBUFFER, 0);
    glReadPixels_(0, 0, WIDTH, HEIGHT, GL_RGB, GL_UNSIGNED_BYTE, pixels);
    fp(GL_READ_FRAMEBUFFER, read);
    char name[64];
    snprintf(name, sizeof name, "dump/shot%04u.ppm", number);
    FILE *f = fopen(name, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", WIDTH, HEIGHT);
    for (int y = HEIGHT - 1; y >= 0; y--) fwrite(pixels + y * WIDTH * 3, 3, WIDTH, f);
    fclose(f);
}
static void swap_now(void);
void gl_swap(void) {
    if (!getenv("SHOT")) return;
    if (gl_queued_here()) gl_host(swap_now, 1);
    else swap_now();
}
static void swap_now(void) {
    static time_t begin, next;
    static int drawn;
    static struct timespec last;
    const char *every = getenv("SHOT");
    if (!every) return;
    time_t now = time(0);
    if (!begin) { begin = now; next = now + atoi(every); }
    if (now < next) return;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    if (!gl_drawing) { gl_drawing = 1; drawn = 0; last = t; return; }
    fprintf(stderr, "drawn frame at %ld s took %.1f s\n", (long)(now - begin),
            t.tv_sec - last.tv_sec + (t.tv_nsec - last.tv_nsec) * 1e-9);
    last = t;
    if (++drawn < 3) return;
    save_picture(now - begin);
    fprintf(stderr, "picture at %ld s\n", (long)(now - begin));
    next = time(0) + atoi(every);
    drawn = 0;
    gl_drawing = getenv("DRAW") || getenv("WINDOW");
}

/* Strings live in the guest heap. */
static u32 keep(const GLubyte *s) {
    static struct { const GLubyte *host; u32 guest; } cache[1024];
    static int n;
    if (!s) return 0;
    for (int i = 0; i < n; i++)
        if (cache[i].host == s && !strcmp((const char *)s, (char *)host_ptr(cache[i].guest))) return cache[i].guest;
    u32 p = heap_alloc(strlen((const char *)s) + 1, 16);
    strcpy((char *)host_ptr(p), (const char *)s);
    if (n < 1024) { cache[n].host = s; cache[n++].guest = p; }
    return p;
}
IMP(glGetString) { GL_VIA_THREAD(glGetString); GL_COUNTED("glGetString"); REAL(glGetString); RET(keep(fp(A(0)))); }
IMP(glGetStringi) { GL_VIA_THREAD(glGetStringi); GL_COUNTED("glGetStringi"); REAL(glGetStringi); RET(keep(fp(A(0), A(1)))); }

static void shader_source(Cpu *c, __typeof__(&glShaderSource) fp) { /* shader, count, strings, lengths */
    u32 n = A(1);
    const GLchar **strings = malloc(n * sizeof *strings);
    for (u32 i = 0; i < n; i++) strings[i] = (const GLchar *)host_ptr(rd32(A(2) + 4 * i));
    fp(A(0), n, strings, P(3));
    free(strings);
}
IMP(glShaderSource) { GL_VIA_THREAD(glShaderSource); GL_COUNTED("glShaderSource"); REAL(glShaderSource); shader_source(c, fp); }
IMP(glShaderSourceARB) { GL_VIA_THREAD(glShaderSourceARB); GL_COUNTED("glShaderSourceARB"); REAL(glShaderSource); shader_source(c, fp); }

/* Mapped buffers: the game gets a copy in its own memory, which is written back when it unmaps.
   The copy is filled from the driver only when it has to be: reading a buffer back waits for the graphics card.
   It need not be read when the copy already holds what the buffer holds (known: everything that changed the
   buffer since went through the copy) or when the contents are undefined (fresh: glBufferData without data).
   What changes buffers on the card's side (see BUFFERS in gen_gl.py) calls gl_buffers_changed(). */
enum { BUFFERS = 1 << 18 };
static struct { u32 copy, size, offset, length, written, real_size, usage, quick, mapped; unsigned known, fresh; } maps[BUFFERS];
static unsigned buffer_epoch = 1;
static unsigned long long map_count, map_reads, map_read_bytes, map_written_bytes, map_wrong;
void gl_buffers_changed(void) { __atomic_add_fetch(&buffer_epoch, 1, __ATOMIC_RELAXED); }
void gl_buffers_deleted(GLsizei n, const GLuint *ids) {
    for (GLsizei i = 0; i < n; i++)
        if (ids[i] < BUFFERS) maps[ids[i]].known = maps[ids[i]].fresh = maps[ids[i]].real_size = maps[ids[i]].mapped = 0;
}
void gl_map_report(unsigned frames) {
    if (!map_count) return;
    fprintf(stderr, "gl buffers: %.1f maps per frame, %.1f read back (%.1f KB), %.1f KB written back\n",
            (double)map_count / frames, (double)map_reads / frames, map_read_bytes / 1024.0 / frames,
            map_written_bytes / 1024.0 / frames);
    if (gl_checking) fprintf(stderr, "gl buffers: checked, %llu copies differed from the driver's buffer\n", map_wrong);
    map_count = map_reads = map_read_bytes = map_written_bytes = 0;
}
static GLuint bound_buffer(GLenum target) {
    GLenum query = target == GL_ARRAY_BUFFER ? GL_ARRAY_BUFFER_BINDING
                 : target == GL_ELEMENT_ARRAY_BUFFER ? GL_ELEMENT_ARRAY_BUFFER_BINDING
                 : target == GL_PIXEL_PACK_BUFFER ? GL_PIXEL_PACK_BUFFER_BINDING
                 : target == GL_PIXEL_UNPACK_BUFFER ? GL_PIXEL_UNPACK_BUFFER_BINDING
                 : target == GL_UNIFORM_BUFFER ? GL_UNIFORM_BUFFER_BINDING
                 : target; /* GL_COPY_READ_BUFFER and GL_COPY_WRITE_BUFFER are their own query */
    GLint id = 0;
    glGetIntegerv_(query, &id);
    return id > 0 && id < BUFFERS ? id : 0;
}
/* keep: what the buffer holds must still be there afterwards (the game did not say it may be thrown away) */
static u32 map(GLenum target, u32 offset, u32 length, int keep, int write) {
    GLuint id = bound_buffer(target);
    if (!id) return 0;
    GLint size = 0;
    glGetBufferParameteriv_(target, GL_BUFFER_SIZE, &size);
    if (length == ~0u) length = size;
    if (!size || offset + length > (u32)size) return 0;
    unsigned now = __atomic_load_n(&buffer_epoch, __ATOMIC_RELAXED);
    if (maps[id].size < (u32)size) {
        if (maps[id].copy) heap_free(maps[id].copy);
        maps[id].copy = heap_alloc(size, 64);
        maps[id].size = size;
        maps[id].known = 0;
    }
    map_count++;
    /* the card writes into pixel pack buffers (glReadPixels): those are always read */
    int have = gl_cache && target != GL_PIXEL_PACK_BUFFER && (maps[id].known == now || maps[id].fresh == now);
    if (keep && !have) {
        REAL(glGetBufferSubData) 0;
        fp(target, 0, size, host_ptr(maps[id].copy)); /* all of it, once */
        map_reads++; map_read_bytes += size;
        if (target != GL_PIXEL_PACK_BUFFER) maps[id].known = now;
    } else if (keep && gl_checking && maps[id].known == now) {
        REAL(glGetBufferSubData) 0;
        void *real = malloc(length);
        fp(target, offset, length, real);
        if (memcmp(real, host_ptr(maps[id].copy + offset), length) && map_wrong++ < 20)
            fprintf(stderr, "gl buffers: the copy of buffer %u differs from the driver's (%u bytes at %u)\n", id, length, offset);
        free(real);
    }
    maps[id].offset = offset; maps[id].length = length; maps[id].written = write;
    maps[id].mapped = 1;
    return maps[id].copy + offset;
}
static void write_back(GLenum target, GLuint id, u32 offset, u32 length) {
    REAL(glBufferSubData);
    fp(target, offset, length, host_ptr(maps[id].copy + offset));
    map_written_bytes += length;
}
/* glBufferData and glBufferSubData change the buffer: the copy follows, or is no longer known */
static void buffer_data(Cpu *c) { /* target, size, data, usage */
    REAL(glBufferData);
    fp(A(0), (s32)A(1), P(2), A(3));
    GLuint id = bound_buffer(A(0));
    if (!id) return;
    unsigned now = __atomic_load_n(&buffer_epoch, __ATOMIC_RELAXED);
    maps[id].known = maps[id].fresh = 0;
    maps[id].real_size = A(1); maps[id].usage = A(3); maps[id].mapped = 0;
    if (!A(2)) maps[id].fresh = now; /* contents undefined */
    else if (maps[id].copy && A(1) <= maps[id].size) { memcpy(host_ptr(maps[id].copy), P(2), A(1)); maps[id].known = now; }
}
static void buffer_sub_data(Cpu *c) { /* target, offset, size, data */
    REAL(glBufferSubData);
    fp(A(0), (s32)A(1), (s32)A(2), P(3));
    GLuint id = bound_buffer(A(0));
    if (!id) return;
    unsigned now = __atomic_load_n(&buffer_epoch, __ATOMIC_RELAXED);
    if (maps[id].copy && (maps[id].known == now || maps[id].fresh == now) && (u64)A(1) + A(2) <= maps[id].size)
        memcpy(host_ptr(maps[id].copy + A(1)), P(3), A(2));
    else maps[id].known = maps[id].fresh = 0;
}
IMP(glBufferData) { GL_VIA_THREAD(glBufferData); GL_COUNTED("glBufferData"); buffer_data(c); if (gl_check) gl_checked("glBufferData"); }
IMP(glBufferDataARB) { GL_VIA_THREAD(glBufferDataARB); GL_COUNTED("glBufferDataARB"); buffer_data(c); }
IMP(glBufferSubData) { GL_VIA_THREAD(glBufferSubData); GL_COUNTED("glBufferSubData"); buffer_sub_data(c); if (gl_check) gl_checked("glBufferSubData"); }
IMP(glBufferSubDataARB) { GL_VIA_THREAD(glBufferSubDataARB); GL_COUNTED("glBufferSubDataARB"); buffer_sub_data(c); }
/* These void** queries need a 32-bit guest result, never a host-sized store.
   Buffer maps are guest shadow copies, not the driver's mapping. */
static void buffer_pointer(Cpu *c) {
    if (A(1) != GL_BUFFER_MAP_POINTER) return;
    GLuint id = bound_buffer(A(0));
    wr32(A(2), id && maps[id].mapped ? maps[id].copy + maps[id].offset : 0);
}
IMP(glGetBufferPointerv) { GL_VIA_THREAD(glGetBufferPointerv); buffer_pointer(c); }
IMP(glGetBufferPointervARB) { GL_VIA_THREAD(glGetBufferPointervARB); buffer_pointer(c); }
static void attrib_pointer(Cpu *c) {
    REAL(glGetVertexAttribPointerv);
    if (A(1) != GL_VERTEX_ATTRIB_ARRAY_POINTER) return;
    void *pointer = 0;
    fp(A(0), A(1), &pointer);
    uintptr_t value = (uintptr_t)pointer;
    wr32(A(2), value < 0x08000000u ? (u32)value : guest_address(pointer));
}
IMP(glGetVertexAttribPointerv) { GL_VIA_THREAD(glGetVertexAttribPointerv); attrib_pointer(c); }
IMP(glGetVertexAttribPointervARB) { GL_VIA_THREAD(glGetVertexAttribPointervARB); attrib_pointer(c); }

static void map_whole(Cpu *c) { /* target, access */
    RET(map(A(0), 0, ~0u, 1, A(1) != GL_READ_ONLY));
}
IMP(glMapBuffer) { GL_VIA_THREAD(glMapBuffer); GL_COUNTED("glMapBuffer"); map_whole(c); }
IMP(glMapBufferARB) { GL_VIA_THREAD(glMapBufferARB); GL_COUNTED("glMapBufferARB"); map_whole(c); }
/* GLTHREAD=1: the game maps buffers 70 to 80 times a frame, always to fill them anew. That needs nothing from
   the driver: the game gets the copy, and what it wrote is queued for the GL thread when it unmaps. Both return
   0 when the GL thread has to do it after all (the buffer is not known here, or the game wants to read). */
static void run_write_back(Cpu *c) { REAL(glBufferSubData); fp(A(0), (s32)A(1), (s32)A(2), P(3)); }
/* target, size, usage, data: the game asked for new storage (invalidate buffer), as the driver's map would give */
static void run_new_storage(Cpu *c) { REAL(glBufferData); fp(A(0), (s32)A(1), A(3) ? P(3) : 0, A(2)); }
static int quick_map(Cpu *c) { /* target, offset, length, access */
    u32 access = A(3);
    GLuint id = gl_cache_bound_buffer(A(0));
    if (!(access & (GL_MAP_INVALIDATE_RANGE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT))) return 0;
    if (access & (GL_MAP_READ_BIT | GL_MAP_FLUSH_EXPLICIT_BIT)) return 0;
    if (!id || id >= BUFFERS || !maps[id].real_size || (u64)A(1) + A(2) > maps[id].real_size) {
        static int told;
        if (!told++) fprintf(stderr, "gl buffers: map through the GL thread: buffer %u, size %u, access %x\n", id, id < BUFFERS ? maps[id].real_size : 0, access);
        return 0;
    }
    if (maps[id].size < maps[id].real_size) {
        if (maps[id].copy) heap_free(maps[id].copy);
        maps[id].copy = heap_alloc(maps[id].real_size, 64);
        maps[id].size = maps[id].real_size;
        maps[id].known = 0;
    }
    if (access & GL_MAP_INVALIDATE_BUFFER_BIT) maps[id].fresh = __atomic_load_n(&buffer_epoch, __ATOMIC_RELAXED);
    maps[id].offset = A(1); maps[id].length = A(2); maps[id].written = (access & GL_MAP_WRITE_BIT) != 0;
    maps[id].mapped = 1;
    maps[id].quick = access & GL_MAP_INVALIDATE_BUFFER_BIT ? 2 : 1;
    map_count++;
    RET(maps[id].copy + A(1));
    return 1;
}
static int quick_unmap(Cpu *c) { /* target */
    GLuint id = gl_cache_bound_buffer(A(0));
    if (!id || id >= BUFFERS || !maps[id].quick) return 0;
    int renew = maps[id].quick == 2;
    maps[id].quick = 0;
    if (maps[id].length > 4u << 20) return 0; /* too much to copy into the queue: unmap() writes it back */
    if (maps[id].written) {
        const void *data = host_ptr(maps[id].copy + maps[id].offset);
        if (renew && !maps[id].offset && maps[id].length == maps[id].real_size) {
            u32 words[4] = {A(0), maps[id].real_size, maps[id].usage, 0};
            gl_async_words(run_new_storage, words, 4, 3, data, maps[id].length);
        } else {
            if (renew) {
                u32 words[4] = {A(0), maps[id].real_size, maps[id].usage, 0};
                gl_async_words(run_new_storage, words, 4, 3, 0, 0);
            }
            u32 words[4] = {A(0), maps[id].offset, maps[id].length, 0};
            gl_async_words(run_write_back, words, 4, 3, data, maps[id].length);
        }
        map_written_bytes += maps[id].length;
    }
    maps[id].written = maps[id].mapped = 0;
    RET(1);
    return 1;
}
IMP(glMapBufferRange) { /* target, offset, length, access */
    if (gl_queued_here()) { static GlProf *quick; if (!quick) quick = gl_prof_extra("glMapBufferRange (without the driver)"); if (quick_map(c)) { quick->calls++; return; } }
    GL_VIA_THREAD(glMapBufferRange); GL_COUNTED("glMapBufferRange");
    u32 access = A(3);
    GLuint id = bound_buffer(A(0));
    /* the whole buffer may be thrown away: whatever the copy holds will do from now on */
    if (id && access & GL_MAP_INVALIDATE_BUFFER_BIT) maps[id].fresh = __atomic_load_n(&buffer_epoch, __ATOMIC_RELAXED);
    int discard = access & (GL_MAP_INVALIDATE_RANGE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT);
    RET(map(A(0), A(1), A(2), !discard, (access & GL_MAP_WRITE_BIT) != 0));
}
static void unmap(Cpu *c) {
    GLuint id = bound_buffer(A(0));
    if (id && maps[id].written) write_back(A(0), id, maps[id].offset, maps[id].length);
    if (id) maps[id].written = maps[id].quick = maps[id].mapped = 0;
    RET(1);
}
IMP(glUnmapBuffer) {
    if (gl_queued_here() && quick_unmap(c)) return;
    GL_VIA_THREAD(glUnmapBuffer); GL_COUNTED("glUnmapBuffer"); unmap(c);
}
IMP(glUnmapBufferARB) { GL_VIA_THREAD(glUnmapBufferARB); GL_COUNTED("glUnmapBufferARB"); unmap(c); }
IMP(glFlushMappedBufferRange) { GL_VIA_THREAD(glFlushMappedBufferRange); GL_COUNTED("glFlushMappedBufferRange"); /* target, offset into the mapping, length */
    GLuint id = bound_buffer(A(0));
    if (id) write_back(A(0), id, maps[id].offset + A(1), A(2));
}

/* EXT direct-state maps must use the same guest copies as target-based maps.
   Temporarily bind ARRAY_BUFFER (not ELEMENT_ARRAY_BUFFER, which changes a VAO),
   then restore it before returning to the game/cache. Runs only on the GL worker. */
static GLuint named_bind(GLuint id) {
    GLint previous = 0;
    glGetIntegerv_(GL_ARRAY_BUFFER_BINDING, &previous);
    HOST(glBindBuffer, GL_ARRAY_BUFFER, id);
    return previous;
}
IMP(glMapNamedBufferEXT) {
    GL_VIA_THREAD(glMapNamedBufferEXT);
    GLuint previous = named_bind(A(0));
    RET(map(GL_ARRAY_BUFFER, 0, ~0u, 1, A(1) != GL_READ_ONLY));
    HOST(glBindBuffer, GL_ARRAY_BUFFER, previous);
}
IMP(glMapNamedBufferRangeEXT) {
    GL_VIA_THREAD(glMapNamedBufferRangeEXT);
    GLuint previous = named_bind(A(0));
    int discard = A(3) & (GL_MAP_INVALIDATE_RANGE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT);
    RET(map(GL_ARRAY_BUFFER, A(1), A(2), !discard, (A(3) & GL_MAP_WRITE_BIT) != 0));
    HOST(glBindBuffer, GL_ARRAY_BUFFER, previous);
}
IMP(glUnmapNamedBufferEXT) {
    GL_VIA_THREAD(glUnmapNamedBufferEXT);
    GLuint id = A(0), previous = named_bind(id);
    if (id < BUFFERS && maps[id].mapped) {
        if (maps[id].written) write_back(GL_ARRAY_BUFFER, id, maps[id].offset, maps[id].length);
        maps[id].written = maps[id].mapped = maps[id].quick = 0;
        RET(1);
    } else RET(0);
    HOST(glBindBuffer, GL_ARRAY_BUFFER, previous);
}
IMP(glFlushMappedNamedBufferRangeEXT) {
    GL_VIA_THREAD(glFlushMappedNamedBufferRangeEXT);
    GLuint id = A(0);
    if (id >= BUFFERS || !maps[id].mapped || (u64)A(1) + A(2) > maps[id].length) return;
    GLuint previous = named_bind(id);
    write_back(GL_ARRAY_BUFFER, id, maps[id].offset + A(1), A(2));
    HOST(glBindBuffer, GL_ARRAY_BUFFER, previous);
}
IMP(glGetNamedBufferPointervEXT) {
    GL_VIA_THREAD(glGetNamedBufferPointervEXT);
    if (A(1) != GL_BUFFER_MAP_POINTER) return;
    GLuint id = A(0);
    wr32(A(2), id < BUFFERS && maps[id].mapped ? maps[id].copy + maps[id].offset : 0);
}

/* Sync objects are 64 bit pointers on the host; the game holds an index. */
enum { SYNCS = 4096 };
static GLsync syncs[SYNCS];
static GLsync sync_of(u32 i) { return i && i < SYNCS ? syncs[i] : 0; }
IMP(glFenceSync) { GL_VIA_THREAD(glFenceSync); GL_COUNTED("glFenceSync");
    REAL(glFenceSync);
    static u32 next;
    u32 i = 1 + __atomic_fetch_add(&next, 1, __ATOMIC_RELAXED) % (SYNCS - 1);
    syncs[i] = fp(A(0), A(1));
    RET(i);
}
IMP(glClientWaitSync) { GL_VIA_THREAD(glClientWaitSync); GL_COUNTED("glClientWaitSync");
    REAL(glClientWaitSync);
    RET(sync_of(A(0)) ? fp(sync_of(A(0)), A(1), rd64(c->sp.e + 12)) : GL_ALREADY_SIGNALED);
}
IMP(glWaitSync) { GL_VIA_THREAD(glWaitSync); GL_COUNTED("glWaitSync");
    REAL(glWaitSync);
    if (sync_of(A(0))) fp(sync_of(A(0)), A(1), rd64(c->sp.e + 12));
}
IMP(glDeleteSync) { GL_VIA_THREAD(glDeleteSync); GL_COUNTED("glDeleteSync");
    REAL(glDeleteSync);
    if (sync_of(A(0))) { fp(sync_of(A(0))); syncs[A(0)] = 0; }
}

static void multi_draw(Cpu *c, int base) { /* mode, counts, type, indices, n, base vertices */
    __atomic_add_fetch(&draw_calls, 1, __ATOMIC_RELAXED);
    if (!gl_drawing) return;
    for (u32 i = 0; i < A(4); i++) {
        const void *indices = gl_pointer(rd32(A(3) + 4 * i));
        if (base) {
            REAL(glDrawElementsBaseVertex);
            fp(A(0), rd32(A(1) + 4 * i), A(2), indices, rd32(A(5) + 4 * i));
        } else {
            REAL(glDrawElements);
            fp(A(0), rd32(A(1) + 4 * i), A(2), indices);
        }
    }
}
IMP(glMultiDrawElements) { GL_VIA_THREAD(glMultiDrawElements); GL_COUNTED("glMultiDrawElements"); multi_draw(c, 0); }
IMP(glMultiDrawElementsEXT) { GL_VIA_THREAD(glMultiDrawElementsEXT); GL_COUNTED("glMultiDrawElementsEXT"); multi_draw(c, 0); }
IMP(glMultiDrawElementsBaseVertex) { GL_VIA_THREAD(glMultiDrawElementsBaseVertex); GL_COUNTED("glMultiDrawElementsBaseVertex"); multi_draw(c, 1); }

/* GLX, as far as the game and GLEW ask */
IMP(glXGetProcAddressARB) {
    const char *name = S(0);
    Import fn = find_import(name);
    if (!fn) fprintf(stderr, "gl: unresolved guest function %s (requested from %08x)\n",
                     name, rd32(c->sp.e));
    RET(fn ? fake_function(name, fn) : 0);
}
IMP(glXQueryVersion) { wr32(A(1), 1); wr32(A(2), 4); RET(1); }
IMP(glXGetClientString) { static u32 s; if (!s) s = keep((const GLubyte *)""); RET(s); }

/* GLTHREAD=1: the check which the game was not made to wait for (gen_gl.py) */
void gl_framebuffer_later(Cpu *c) {
    REAL(glCheckFramebufferStatus);
    GLenum status = fp(A(0));
    static int told;
    if (status != GL_FRAMEBUFFER_COMPLETE && told++ < 5)
        fprintf(stderr, "gl thread: framebuffer status %x, the game was told that it is complete\n", status);
}
