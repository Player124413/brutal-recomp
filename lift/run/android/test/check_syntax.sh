#!/bin/sh
# Compile the Android layer on the development machine, without the NDK: the C
# files are checked against the Khronos GLES/EGL headers and the small stand-ins
# in test/stub. This catches the mistakes that would otherwise only show up in a
# Gradle build, which needs a phone setup.
#
#   sh lift/run/android/test/check_syntax.sh
#
# The Khronos headers it compiles against are in test/khronos (see the README there).
set -e
cd "$(dirname "$0")/../../../.." || exit 1
CC=${CC:-gcc}
# The Khronos headers the sources include: the NDK has them, a development machine
# does not, so the five files are in the repository (test/khronos/README.md) and this
# check needs no network. They must not come from lift/run/android/include/, which is
# on the include path of the real NDK build: an upstream EGL/eglplatform.h there would
# shadow the NDK's own.
# -DANDROID is what the NDK compiler defines, and the upstream EGL/eglplatform.h in
# test/khronos needs it to make EGLNativeWindowType a struct ANativeWindow * (the
# generic answer is khronos_uintptr_t, and passing a window pointer to that is an error
# in gcc 14). Same macro, same answer as the phone.
khronos=lift/run/android/test/khronos
stub=lift/run/android/test/stub
out=build/android-check
mkdir -p "$out"   # the per-file logs go here; the fetcher used to make this by accident

# gcc 14 made a handful of implicit conversions errors instead of warnings, and the
# runner image has gcc 14 while a development machine may have 12. Asking the older
# compiler to treat them as errors too means a mistake shows up here and not only in
# CI; the probe skips whatever this compiler does not know.
strict=""
for w in int-conversion implicit-function-declaration incompatible-pointer-types implicit-int \
         return-mismatch enum-int-mismatch declaration-missing-parameter-type; do
    if printf 'int f(void) { return 0; }\n' | $CC -std=gnu11 -fsyntax-only -Werror=$w -x c - >/dev/null 2>&1; then
        strict="$strict -Werror=$w"
    fi
done
echo "the compiler is asked to be strict about:${strict:- nothing it knows by name}"

flags="-std=gnu11 -fsyntax-only -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers
       -DANDROID -DANDROID_GL -DGL4ES=1 -DGUEST_BASE=0x2000000000ull -DFP_DOUBLE -DLIFTED -DPRM=1
       -DEGL_NO_X11
       -I$stub -I$khronos -Ilift/run/android/include -Ilift/run/android -Ilift/run/android/gl
       -Ilift/run -Ilift/runtime -Ilift/test -Ibuild/android/wrappers"
status=0
for f in lift/run/android/gl/glsl120_es300.c lift/run/android/gl/arbprog.c \
         lift/run/android/gl/formats.c lift/run/android/gl/compat.c lift/run/android/gl/egl_android.c \
         lift/run/android/input.c lift/run/android/platform.c lift/run/android/audio.c \
         lift/run/android/window.c lift/run/android/gl4es_glue.c lift/run/android/jni.c \
         lift/run/android/env.c; do
    printf '%-46s' "$f"
    if $CC $flags "$f" 2> "$out/$(basename "$f").log"; then
        echo ok
    else
        echo FAILED
        status=1
        sed -n 1,24p "$out/$(basename "$f").log"
    fi
done
# the platform independent part of the runtime, as the Android build compiles it
# (posix.c is left out: android/platform.c takes its place)
for f in lift/run/*.c; do
    case "$f" in lift/run/posix.c) continue ;; esac
    printf '%-46s' "$f"
    if $CC -std=gnu11 $strict -fsyntax-only -Wall -Wno-unused-parameter -DANDROID -DANDROID_GL -DGUEST_BASE=0x2000000000ull \
          -DFP_DOUBLE -DLIFTED -DEGL_NO_X11 -I$stub -I$khronos -Ilift/run/android/include -Ilift/run/android/gl \
          -Ilift/run -Ilift/runtime -Ilift/test -Ibuild/android/wrappers "$f" 2> "$out/$(basename "$f").log"; then
        echo ok
    elif grep -q "zlib.h: No such file" "$out/$(basename "$f").log"; then
        # the host has no zlib development headers; the NDK has them, and this file
        # is checked there
        echo "skipped (no zlib.h on the host)"
    else
        echo FAILED
        status=1
        sed -n 1,12p "$out/$(basename "$f").log"
    fi
done

# the shared graphics layer, as the Android build compiles it
for f in lift/run/gl/real.c lift/run/gl/cache.c lift/run/gl/thread.c; do
    printf '%-46s' "$f"
    if $CC -std=gnu11 $strict -fsyntax-only -Wall -DANDROID -DANDROID_GL -DGL4ES=1 -DGUEST_BASE=0x2000000000ull \
          -DFP_DOUBLE -DLIFTED -DEGL_NO_X11 -I$stub -I$khronos -Ilift/run/android/include \
          -Ilift/run/android -Ilift/run/android/gl -Ilift/run/gl \
          -Ilift/run -Ilift/runtime -Ilift/test "$f" 2> "$out/$(basename "$f").log"; then
        echo ok
    else
        echo FAILED
        status=1
        sed -n 1,24p "$out/$(basename "$f").log"
    fi
done
# the generated GL wrappers, against the desktop headers they are made from
if [ -s build/android/wrappers/wrappers.c ]; then
    printf '%-46s' "build/android/wrappers/wrappers.c"
    if $CC -std=gnu11 $strict -fsyntax-only -Wall -Wno-unused-parameter -DANDROID -DANDROID_GL -DGUEST_BASE=0x2000000000ull \
          -DFP_DOUBLE -DLIFTED -DPRM=1 -DEGL_NO_X11 -I$stub -I$khronos -Ilift/run/android/include \
          -Ilift/run/android -Ilift/run/android/gl -Ilift/run/gl -Ilift/run -Ilift/runtime -Ilift/test \
          build/android/wrappers/wrappers.c 2> "$out/wrappers.c.log"; then
        echo ok
    else
        echo FAILED
        status=1
        sed -n 1,12p "$out/wrappers.c.log"
    fi
fi

# the JNI edge: every argument list in jni.c has to match NativeGame.kt, which
# nothing else can check (a mismatch is an UnsatisfiedLinkError on the phone)
printf '%-46s' "the JNI edge (NativeGame.kt against jni.c)"
if python3 -P lift/run/android/test/check_jni.py > build/android-check/jni.log 2>&1; then
    echo ok
else
    echo FAILED
    status=1
    sed -n 1,24p build/android-check/jni.log
fi

exit $status
