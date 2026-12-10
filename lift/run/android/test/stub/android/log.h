/* A stand-in for the NDK's <android/log.h>, for the host checks (test/check_syntax.sh
   and the gl4es build in test/check_gl4es.sh). The real Android build uses the NDK's
   header.

   The two inline ones are for our own code: it logs and that is all. gl4es goes
   through __android_log_vprint, which is declared here but not defined — the check
   links it to test/gl4es/fake_gles.c, the same way the phone links it to liblog. */
#ifndef ANDROID_LOG_H_STUB
#define ANDROID_LOG_H_STUB
#include <stdarg.h>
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
int __android_log_vprint(int prio, const char *tag, const char *fmt, va_list ap);
#endif
