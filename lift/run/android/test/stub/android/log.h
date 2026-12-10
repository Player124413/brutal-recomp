/* A stand-in for the NDK's <android/log.h>, for the host syntax check only
   (test/check_syntax.sh). The real Android build uses the NDK's header. */
#ifndef ANDROID_LOG_H_STUB
#define ANDROID_LOG_H_STUB
#include <stdio.h>
enum { ANDROID_LOG_UNKNOWN = 0, ANDROID_LOG_DEFAULT, ANDROID_LOG_VERBOSE, ANDROID_LOG_DEBUG,
       ANDROID_LOG_INFO, ANDROID_LOG_WARN, ANDROID_LOG_ERROR, ANDROID_LOG_FATAL, ANDROID_LOG_SILENT };
static inline int __android_log_print(int prio, const char *tag, const char *fmt, ...) {
    (void)prio; (void)tag; (void)fmt;
    return 0;
}
static inline int __android_log_write(int prio, const char *tag, const char *text) {
    (void)prio; (void)tag; (void)text;
    return 0;
}
#endif
