/* What the Android layer's own files say to each other (and to the JNI entry). */
#ifndef ANDROID_H
#define ANDROID_H
#include <android/native_window.h>

/* audio.c */
void android_audio_stop(void);
void android_audio_stats(void);

/* window.c: the SDL overrides, installed by host_setup() (runtime.h), and the
   window coming and going */
void android_window_setup(void);
void android_window_surface_changed(ANativeWindow *window);

/* jni.c: the game thread, started from Java */
void android_game_start(const char *argv0);
void android_game_request_quit(void);

#endif
