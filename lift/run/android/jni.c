/* The JNI edge: what the Kotlin side calls.

   The game itself runs on a thread of its own, started here, and it is the same
   main() the Linux build uses (main.c): the loader, the relocations, the
   constructors, then the game. Everything the Activity has to say to it comes
   through these functions, and nothing of the Activity's threads reaches into the
   game's memory. */
#define _GNU_SOURCE
#include <jni.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <android/log.h>
#include <android/native_window_jni.h>
#include "android.h"
#include "config.h"
#include "input.h"
#include "runtime.h"
#include "gl/egl_android.h"

#define TAG "brutal-jni"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, TAG, __VA_ARGS__)

int main(int argc, char **argv); /* main.c */
extern volatile unsigned gl_fps; /* imports_sdl.c: the last second's frames */

static pthread_t game_thread;
static int game_started, game_running;
static char start_path[512];

/* ---- the surface ---- */
static ANativeWindow *window; /* our own reference, the game's EGL layer takes another */

static void surface_set(JNIEnv *env, jobject surface) {
    ANativeWindow *w = surface ? ANativeWindow_fromSurface(env, surface) : 0;
    /* the egl layer keeps its own reference; this one is only for the size */
    if (window) ANativeWindow_release(window);
    window = 0;
    if (w) {
        int width = ANativeWindow_getWidth(w), height = ANativeWindow_getHeight(w);
        android_config.display_w = width;
        android_config.display_h = height;
        LOGI("surface %dx%d", width, height);
        window = w; /* kept for the size queries; released with the next surface */
    }
    android_window_surface_changed(w);
}

/* ---- the game thread ---- */
static void *game_main(void *argument) {
    (void)argument;
    game_running = 1;
    char *argv[2];
    /* main() asks platform_start(argv[1]) for the path; Android passes it in, the
       loader itself builds the guest's stack from it (main.c) */
    argv[0] = start_path;
    argv[1] = start_path;
    int r = main(2, argv);
    LOGI("the game returned %d", r);
    game_running = 0;
    android_audio_stop();
    return 0;
}

/* ---- JNI ---- */
JNIEXPORT void JNICALL Java_dev_brutal_recomp_NativeGame_configure(JNIEnv *env, jclass cls, jstring root, jstring bin,
                                                                  jstring log_path, jstring cache, jint display_w,
                                                                  jint display_h, jint refresh, jstring res,
                                                                  jboolean gl_thread, jboolean vsync, jboolean stats,
                                                                  jboolean fps, jstring switches) {
    (void)cls;
    const char *s;
    if ((s = (*env)->GetStringUTFChars(env, root, 0))) { snprintf(android_config.root, sizeof android_config.root, "%s", s); (*env)->ReleaseStringUTFChars(env, root, s); }
    if ((s = (*env)->GetStringUTFChars(env, bin, 0))) { snprintf(android_config.bin, sizeof android_config.bin, "%s", s); (*env)->ReleaseStringUTFChars(env, bin, s); }
    if (log_path && (s = (*env)->GetStringUTFChars(env, log_path, 0))) { snprintf(android_config.log, sizeof android_config.log, "%s", s); (*env)->ReleaseStringUTFChars(env, log_path, s); }
    if (cache && (s = (*env)->GetStringUTFChars(env, cache, 0))) { snprintf(android_config.cache, sizeof android_config.cache, "%s", s); (*env)->ReleaseStringUTFChars(env, cache, s); }
    if (res && (s = (*env)->GetStringUTFChars(env, res, 0))) { snprintf(android_config.res, sizeof android_config.res, "%s", s); (*env)->ReleaseStringUTFChars(env, res, s); }
    android_config.display_w = display_w;
    android_config.display_h = display_h;
    android_config.refresh = refresh;
    /* the graphics section of the launcher, as NAME=VALUE pairs: gl4es switches and
       the GL layer's own (NOFLUSH, GLCACHE), see platform.c and docs/android.md */
    android_config.switches[0] = 0;
    if (switches && (s = (*env)->GetStringUTFChars(env, switches, 0))) {
        snprintf(android_config.switches, sizeof android_config.switches, "%s", s);
        (*env)->ReleaseStringUTFChars(env, switches, s);
    }
    android_config.gl_thread = gl_thread;
    android_config.vsync = vsync;
    android_config.stats = stats;
    android_config.fps_overlay = fps;
}

/* The one entry point the Activity uses, and the one the rest of the C side uses
   (android.h). */
void android_game_start(const char *argv0) {
    snprintf(start_path, sizeof start_path, "%s", argv0 && argv0[0] ? argv0 : "Buddha.bin.x86");
    game_started = 1;
    if (pthread_create(&game_thread, 0, game_main, 0)) {
        LOGE("no thread for the game");
        game_started = 0;
        return;
    }
    pthread_setname_np(game_thread, "brutal-game");
}

JNIEXPORT jboolean JNICALL Java_dev_brutal_recomp_NativeGame_start(JNIEnv *env, jclass cls) {
    (void)env;
    (void)cls;
    if (game_started) return JNI_FALSE;
    android_game_start(android_config.bin[0] ? android_config.bin : "Buddha.bin.x86");
    return game_started ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_dev_brutal_recomp_NativeGame_surface(JNIEnv *env, jclass cls, jobject surface) {
    (void)cls;
    surface_set(env, surface);
}

JNIEXPORT void JNICALL Java_dev_brutal_recomp_NativeGame_stop(JNIEnv *env, jclass cls) {
    (void)env;
    (void)cls;
    android_input_quit_request();
    android_audio_stop();
}

JNIEXPORT jboolean JNICALL Java_dev_brutal_recomp_NativeGame_running(JNIEnv *env, jclass cls) {
    (void)env;
    (void)cls;
    return game_running ? JNI_TRUE : JNI_FALSE;
}

/* The overlay: one call per touch event, with the state it worked out. */
JNIEXPORT void JNICALL Java_dev_brutal_recomp_NativeGame_pad(JNIEnv *env, jclass cls, jint buttons, jint lx, jint ly,
                                                            jint rx, jint ry, jint lt, jint rt) {
    (void)env;
    (void)cls;
    android_pad_set((unsigned)buttons, lx, ly, rx, ry, lt, rt);
}
JNIEXPORT void JNICALL Java_dev_brutal_recomp_NativeGame_padExternal(JNIEnv *env, jclass cls, jboolean connected,
                                                                    jint buttons, jint lx, jint ly, jint rx, jint ry,
                                                                    jint lt, jint rt) {
    (void)env;
    (void)cls;
    android_pad_external(connected, (unsigned)buttons, lx, ly, rx, ry, lt, rt);
}
JNIEXPORT void JNICALL Java_dev_brutal_recomp_NativeGame_quit(JNIEnv *env, jclass cls) {
    (void)env;
    (void)cls;
    android_input_quit_request();
}

/* The settings the launcher shows, with what the runtime works out itself. */
JNIEXPORT jstring JNICALL Java_dev_brutal_recomp_NativeGame_deviceInfo(JNIEnv *env, jclass cls) {
    (void)cls;
    char text[512];
    snprintf(text, sizeof text, "%s|%d|%ld|%llu|%d", android_device_name(), android_core_count(),
             android_max_frequency(android_fastest_core()) / 1000, android_memory_mb(), android_device_tier());
    return (*env)->NewStringUTF(env, text);
}

/* The overlay's counter (Setting: frames per second). */
JNIEXPORT jint JNICALL Java_dev_brutal_recomp_NativeGame_fps(JNIEnv *env, jclass cls) {
    (void)env;
    (void)cls;
    return (jint)gl_fps;
}

JNIEXPORT void JNICALL Java_dev_brutal_recomp_NativeGame_volume(JNIEnv *env, jclass cls, jfloat value) {
    (void)env;
    (void)cls;
    (void)value;
    /* the mixer inside the game has its own volume; this is the phone's */
}

void android_game_request_quit(void) { android_input_quit_request(); }

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *vm, void *reserved) {
    (void)vm;
    (void)reserved;
    LOGI("native library loaded");
    return JNI_VERSION_1_6;
}
