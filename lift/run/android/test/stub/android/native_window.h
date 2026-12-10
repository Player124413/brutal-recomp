/* A stand-in for the NDK's <android/native_window.h>, for the host syntax check. */
#ifndef ANDROID_NATIVE_WINDOW_H_STUB
#define ANDROID_NATIVE_WINDOW_H_STUB
#include <stdint.h>
struct ANativeWindow;
typedef struct ANativeWindow ANativeWindow;
static inline void ANativeWindow_acquire(ANativeWindow *w) { (void)w; }
static inline void ANativeWindow_release(ANativeWindow *w) { (void)w; }
static inline int32_t ANativeWindow_getWidth(ANativeWindow *w) { (void)w; return 1920; }
static inline int32_t ANativeWindow_getHeight(ANativeWindow *w) { (void)w; return 1080; }
static inline int32_t ANativeWindow_getFormat(ANativeWindow *w) { (void)w; return 1; }
/* the pixel formats the real header defines (android/native_window.h) */
enum { WINDOW_FORMAT_RGBA_8888 = 1, WINDOW_FORMAT_RGBX_8888 = 2, WINDOW_FORMAT_RGB_565 = 4 };
static inline int32_t ANativeWindow_setBuffersGeometry(ANativeWindow *w, int32_t width, int32_t height, int32_t format) {
    (void)w; (void)width; (void)height; (void)format;
    return 0;
}
#endif
