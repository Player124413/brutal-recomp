/* A stand-in for the NDK's <android/native_window_jni.h>, for the host syntax check. */
#ifndef ANDROID_NATIVE_WINDOW_JNI_H_STUB
#define ANDROID_NATIVE_WINDOW_JNI_H_STUB
#include <jni.h>
#include <android/native_window.h>
static inline ANativeWindow *ANativeWindow_fromSurface(JNIEnv *env, jobject surface) {
    (void)env; (void)surface; return 0;
}
#endif
