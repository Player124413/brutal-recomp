/* Linux and Switch builds: with WINDOW=1 the game gets a real window, keyboard, mouse
   and game controllers from the host's SDL2, in place of the stubs. */
#include <SDL2/SDL.h>
#include <pthread.h>
#include <string.h>
#include <unistd.h>
#include "gl.h"
void gl_cache_new_context(void); /* gl/cache.c */
/* gl/thread.c: with GLTHREAD=1 the first context goes to the GL thread and the render thread's calls with it */
extern int gl_threading;
extern int gl_queue;
int gl_queued_here(void);
void gl_finish_queue(void);
void gl_thread_start(void (*start)(void));
void gl_host(void (*fn)(void), int wait);
#include "runtime.h"

static SDL_Window *window;
static u32 window_handle;
enum { OBJECTS = 64 };
static void *objects[OBJECTS]; /* host pointers behind guest handles */
static u32 handles[OBJECTS];

static u32 keep(void *host) {
    if (!host) return 0;
    for (int i = 0; i < OBJECTS; i++)
        if (objects[i] == host) return handles[i];
    for (int i = 0; i < OBJECTS; i++)
        if (!objects[i]) {
            objects[i] = host;
            if (!handles[i]) handles[i] = heap_alloc(16, 16);
            return handles[i];
        }
    die(0, "too many SDL objects");
}
static void *host_of(u32 handle) {
    for (int i = 0; i < OBJECTS; i++)
        if (objects[i] && handles[i] == handle) return objects[i];
    return 0;
}
static void drop(u32 handle) {
    for (int i = 0; i < OBJECTS; i++)
        if (handles[i] == handle) objects[i] = 0;
}
static u32 guest_string(const char *s) {
    static struct { const char *host; u32 guest; } cache[64];
    static int n;
    if (!s) return 0;
    for (int i = 0; i < n; i++)
        if (cache[i].host == s) return cache[i].guest;
    u32 p = heap_alloc(strlen(s) + 1, 16);
    strcpy((char *)host_ptr(p), s);
    if (n < 64) { cache[n].host = s; cache[n++].guest = p; }
    return p;
}

#define W(name) static void w_##name(Cpu *c)
W(SDL_CreateWindow) { /* title, x, y, w, h, flags */
    if (!window) {
#ifdef __SWITCH__ /* desktop OpenGL, as the game uses it; not OpenGL ES */
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_COMPATIBILITY);
#endif
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
        SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
        SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 1);
        int width, height;
        screen_size(&width, &height);
        window = SDL_CreateWindow("Brütal Legend (recompiled)", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                  width, height, SDL_WINDOW_OPENGL);
        if (!window) die(c, "SDL: %s", SDL_GetError());
        window_handle = heap_alloc(16, 16);
    }
    RET(window_handle);
}
static void *address(const char *name) { return SDL_GL_GetProcAddress(name); }
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
/* what the render thread asks the GL thread to do, and the answer */
static SDL_GLContext the_context;
static int the_result;
static void thread_take(void) { SDL_GL_MakeCurrent(window, the_context); }
static void thread_interval(void) { the_result = SDL_GL_SetSwapInterval(the_result); }
W(SDL_GL_CreateContext) {
    gl_cache_new_context(); /* the new context is current in this thread */
    if (gl_queue) die(c, "GLTHREAD=1 works with one context, the game made a second one");
    pthread_mutex_lock(&lock);
    SDL_GLContext context = SDL_GL_CreateContext(window);
    if (!context) die(c, "SDL: %s", SDL_GetError());
    gl_use_host(address);
    u32 handle = keep(context);
    pthread_mutex_unlock(&lock);
    if (gl_threading) { /* the GL thread takes the context and keeps it (gl/thread.c) */
        SDL_GL_MakeCurrent(window, 0);
        the_context = context;
        gl_thread_start(thread_take);
    }
    RET(handle);
}
W(SDL_GL_MakeCurrent) {
    gl_cache_new_context();
    /* the game passes the context to another of its threads: the GL thread keeps it, the queue is emptied */
    if (gl_queued_here()) { gl_finish_queue(); RET(0); return; }
    RET(SDL_GL_MakeCurrent(A(1) ? window : 0, A(1) ? host_of(A(1)) : 0));
}

/* FPS=1: the frames per second in the top left corner, drawn with scissored clears
   (seven segment digits) so that it needs no shaders and no state of the game. */
/* the audio device behind the ALSA emulation: SDL queues what FMOD mixes */
static SDL_AudioDeviceID audio;
static unsigned audio_bytes_per_second, audio_frame_bytes;
int audio_device_open(unsigned rate, unsigned channels) {
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)) return -1;
    SDL_AudioSpec want = {0}, have;
    want.freq = rate; want.format = AUDIO_S16SYS; want.channels = channels; want.samples = 1024;
    audio = SDL_OpenAudioDevice(0, 0, &want, &have, 0);
    if (!audio) { fprintf(stderr, "audio: %s\n", SDL_GetError()); return -1; }
    audio_frame_bytes = channels * 2;
    audio_bytes_per_second = rate * audio_frame_bytes;
    SDL_PauseAudioDevice(audio, 0);
    return 0;
}
void audio_device_write(const s16 *samples, unsigned frames) {
    /* keep about 150 ms queued: enough against hiccups, short enough to stay in step with the picture */
    while (SDL_GetQueuedAudioSize(audio) > audio_bytes_per_second * 3 / 20) SDL_Delay(2);
    SDL_QueueAudio(audio, samples, frames * audio_frame_bytes);
}
static void fps_overlay(void) {
    static int on = -1;
    static Uint64 start, frames;
    static int shown;
    if (on < 0) on = getenv("FPS") && strcmp(getenv("FPS"), "0");
    if (!on) return;
    Uint64 now = SDL_GetPerformanceCounter(), freq = SDL_GetPerformanceFrequency();
    if (!start) start = now;
    frames++;
    if (now - start >= freq / 2) {
        shown = (int)(frames * freq * 10 / (now - start)); /* tenths */
        frames = 0; start = now;
    }
#define GLF(ret, name, args) static ret (*name) args; if (!name) name = (ret (*) args)SDL_GL_GetProcAddress(#name); if (!name) return;
    GLF(void, glEnable, (unsigned))
    GLF(void, glDisable, (unsigned))
    GLF(unsigned char, glIsEnabled, (unsigned))
    GLF(void, glScissor, (int, int, int, int))
    GLF(void, glClearColor, (float, float, float, float))
    GLF(void, glClear, (unsigned))
    GLF(void, glGetIntegerv, (unsigned, int *))
    GLF(void, glGetFloatv, (unsigned, float *))
    GLF(void, glGetBooleanv, (unsigned, unsigned char *))
    GLF(void, glColorMask, (unsigned char, unsigned char, unsigned char, unsigned char))
    GLF(void, glBindFramebuffer, (unsigned, unsigned))
    int fb, box[4], width, height;
    screen_size(&width, &height);
    float color[4];
    unsigned char mask[4];
    unsigned char was = glIsEnabled(0x0C11); /* GL_SCISSOR_TEST */
    glGetIntegerv(0x8CA6, &fb);              /* framebuffer binding */
    glGetIntegerv(0x0C10, box);              /* scissor box */
    glGetFloatv(0x0C22, color);              /* clear color */
    glGetBooleanv(0x0C23, mask);             /* color write mask */
    glBindFramebuffer(0x8D40, 0);
    glColorMask(1, 1, 1, 1);
    glEnable(0x0C11);
    static const unsigned char seg[10] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
    /* segment bits: a top, b top right, c bottom right, d bottom, e bottom left, f top left, g middle */
    static const struct { int x, y, w, h; } part[7] = {
        {1, 0, 4, 1}, {5, 1, 1, 4}, {5, 6, 1, 4}, {1, 10, 4, 1}, {0, 6, 1, 4}, {0, 1, 1, 4}, {1, 5, 4, 1}};
    const int u = 4, left = 12, top = 12;
    char text[16];
    int n = snprintf(text, sizeof text, "%d", shown / 10);
    int digits = n;
    /* black plate, one digit is 7 units wide */
    glScissor(left - 6, height - (top + 11 * u + 6), digits * 7 * u + 12, 11 * u + 12);
    glClearColor(0, 0, 0, 1);
    glClear(0x4000);
    glClearColor(1, 0.9f, 0.1f, 1);
    for (int d = 0; d < digits; d++)
        for (int k = 0; k < 7; k++)
            if (seg[text[d] - '0'] >> k & 1) {
                glScissor(left + d * 7 * u + part[k].x * u, height - (top + (part[k].y + part[k].h) * u),
                          part[k].w * u, part[k].h * u);
                glClear(0x4000);
            }
    glScissor(box[0], box[1], box[2], box[3]);
    if (!was) glDisable(0x0C11);
    glClearColor(color[0], color[1], color[2], color[3]);
    glColorMask(mask[0], mask[1], mask[2], mask[3]);
    glBindFramebuffer(0x8D40, fb);
}
static unsigned long long presented; /* frames the GL thread has shown */
static void present(void) {
    gl_swap();
    fps_overlay();
    unsigned long long t0 = time_ns();
    SDL_GL_SwapWindow(window);
    swap_spent += time_ns() - t0;
    __atomic_add_fetch(&presented, 1, __ATOMIC_RELEASE);
}
W(SDL_GL_SwapWindow) {
    (void)c;
    if (!gl_queued_here()) { frame_stats(); present(); return; }
    /* the game may be one frame ahead of the GL thread, not more */
    static unsigned long long submitted;
    frame_stats();
    gl_host(present, 0);
    submitted++;
    while (__atomic_load_n(&presented, __ATOMIC_ACQUIRE) + 1 < submitted) usleep(200);
}
W(SDL_GL_SetSwapInterval) {
    if (gl_queued_here()) { the_result = A(0); gl_host(thread_interval, 1); RET(the_result); return; }
    RET(SDL_GL_SetSwapInterval(A(0)));
}

/* The event structures are the same on i386 and x86-64, except those that carry
   pointers, which are dropped. */
W(SDL_PollEvent) {
    SDL_Event e;
    while (SDL_PollEvent(A(0) ? &e : 0)) {
        if (!A(0)) { RET(1); return; }
        if (e.type >= SDL_USEREVENT || e.type == SDL_SYSWMEVENT || e.type == SDL_DROPFILE ||
            e.type == SDL_DROPTEXT)
            continue;
        if (e.type == SDL_QUIT) { fprintf(stderr, "window closed\n"); _exit(0); }
        memcpy(P(0), &e, 56);
        RET(1);
        return;
    }
    RET(0);
}
W(SDL_GetKeyboardState) {
    static u32 keys;
    int n;
    const Uint8 *host = SDL_GetKeyboardState(&n);
    if (!keys) keys = heap_alloc(SDL_NUM_SCANCODES, 16);
    memcpy(host_ptr(keys), host, n);
    if (A(0)) wr32(A(0), n);
    RET(keys);
}
W(SDL_GetModState) { RET(SDL_GetModState()); }
W(SDL_GetMouseState) { RET(SDL_GetMouseState(P(0), P(1))); }
W(SDL_GetRelativeMouseState) { RET(SDL_GetRelativeMouseState(P(0), P(1))); }
W(SDL_SetRelativeMouseMode) { RET(SDL_SetRelativeMouseMode(A(0))); }

W(SDL_NumJoysticks) { RET(SDL_NumJoysticks()); }
W(SDL_IsGameController) { RET(SDL_IsGameController(A(0))); }
W(SDL_GameControllerOpen) { RET(keep(SDL_GameControllerOpen(A(0)))); }
W(SDL_GameControllerClose) { void *h = host_of(A(0)); if (h) SDL_GameControllerClose(h); drop(A(0)); }
W(SDL_GameControllerGetAttached) { RET(host_of(A(0)) ? SDL_GameControllerGetAttached(host_of(A(0))) : 0); }
/* a joystick handle is the controller's handle plus one */
W(SDL_GameControllerGetJoystick) { RET(A(0) ? A(0) + 1 : 0); }
W(SDL_GameControllerName) { RET(host_of(A(0)) ? guest_string(SDL_GameControllerName(host_of(A(0)))) : 0); }
W(SDL_GameControllerGetAxis) { RET(host_of(A(0)) ? SDL_GameControllerGetAxis(host_of(A(0)), A(1)) : 0); }
/* the game wants the Xbox layout (bottom button is A); SDL reports the Nintendo labels, so A/B and X/Y are swapped.
   (SDL_GAMECONTROLLER_USE_BUTTON_LABELS=0 made no difference on the console.) */
static int button(u32 b) {
#ifdef __SWITCH__
    if (b < 4) return b ^ 1; /* A B X Y = 0 1 2 3 */
#endif
    return b;
}
W(SDL_GameControllerGetButton) { RET(host_of(A(0)) ? SDL_GameControllerGetButton(host_of(A(0)), button(A(1))) : 0); }
static SDL_Joystick *joystick(u32 h) {
    SDL_GameController *g = h ? host_of(h - 1) : 0;
    return g ? SDL_GameControllerGetJoystick(g) : 0;
}
W(SDL_JoystickInstanceID) { RET(joystick(A(0)) ? SDL_JoystickInstanceID(joystick(A(0))) : -1); }
W(SDL_JoystickName) { RET(joystick(A(0)) ? guest_string(SDL_JoystickName(joystick(A(0)))) : 0); }
W(SDL_JoystickIsHaptic) { RET(0); }

void host_setup(void) {
    if (!getenv("WINDOW")) return;
    /* at once: the game asks for controllers before it opens a window */
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER)) die(0, "SDL: %s", SDL_GetError());
#define USE(name) override_import(#name, w_##name);
    USE(SDL_CreateWindow) USE(SDL_GL_CreateContext) USE(SDL_GL_MakeCurrent) USE(SDL_GL_SwapWindow)
    USE(SDL_GL_SetSwapInterval) USE(SDL_PollEvent) USE(SDL_GetKeyboardState) USE(SDL_GetModState)
    USE(SDL_GetMouseState) USE(SDL_GetRelativeMouseState) USE(SDL_SetRelativeMouseMode) USE(SDL_NumJoysticks)
    USE(SDL_IsGameController) USE(SDL_GameControllerOpen) USE(SDL_GameControllerClose)
    USE(SDL_GameControllerGetAttached) USE(SDL_GameControllerGetJoystick) USE(SDL_GameControllerName)
    USE(SDL_GameControllerGetAxis) USE(SDL_GameControllerGetButton) USE(SDL_JoystickInstanceID)
    USE(SDL_JoystickName) USE(SDL_JoystickIsHaptic)
}
