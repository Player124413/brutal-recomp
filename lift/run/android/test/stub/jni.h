/* A minimal <jni.h>, for the host syntax check only: the shape of the real header
   (in C, JNIEnv is a pointer to the function table, so the code says (*env)->X). */
#ifndef JNI_H_STUB
#define JNI_H_STUB
#include <stdint.h>
typedef int8_t jbyte; typedef uint16_t jchar; typedef int16_t jshort;
typedef int32_t jint; typedef int64_t jlong; typedef float jfloat; typedef double jdouble;
typedef jint jsize; typedef uint8_t jboolean; typedef int32_t jclass; typedef int32_t jstring;
typedef int32_t jobject; typedef int32_t jarray; typedef int32_t jthrowable; typedef int32_t jmethodID;
#define JNI_TRUE 1
#define JNI_FALSE 0
#define JNI_VERSION_1_6 0x00010006
#define JNIEXPORT
#define JNICALL
typedef struct JavaVM JavaVM;
struct JNINativeInterface_;
typedef const struct JNINativeInterface_ *JNIEnv;
typedef const struct JNINativeInterface_ *JNIEnv_;
struct JNINativeInterface_ {
    void *reserved0;
    void *reserved1;
    void *reserved2;
    void *reserved3;
    const char *(*GetStringUTFChars)(JNIEnv *, jstring, jboolean *);
    void (*ReleaseStringUTFChars)(JNIEnv *, jstring, const char *);
    jstring (*NewStringUTF)(JNIEnv *, const char *);
    jint (*GetVersion)(JNIEnv *);
};
typedef struct JNIInvokeInterface_ *JavaVM_;
#endif
