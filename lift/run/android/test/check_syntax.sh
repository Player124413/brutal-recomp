#!/bin/sh
# Compile the Android layer on the development machine, without the NDK: the C
# files are checked against the Khronos GLES/EGL headers and the small stand-ins
# in test/stub. This catches the mistakes that would otherwise only show up in a
# Gradle build, which needs a phone setup.
#
#   sh lift/run/android/test/check_syntax.sh
#
# The Khronos headers are fetched once into build/android-check/include (they are
# not part of the repository: the real build takes them from the NDK).
set -e
cd "$(dirname "$0")/../../../.." || exit 1
inc=build/android-check/include
stub=lift/run/android/test/stub
CC=${CC:-gcc}
fetch() { # path-in-repo url
    [ -s "$inc/$1" ] && return 0
    mkdir -p "$(dirname "$inc/$1")"
    if ! curl -sf -m 60 -H "Accept: application/vnd.github.raw" "https://api.github.com/repos/$2" -o "$inc/$1"; then
        echo "could not fetch $1" >&2
        return 1
    fi
}
# Every Khronos header the sources include, one line each: the NDK has them, a
# development machine usually does not. Fetched one by one and only when missing, so
# a first run that was interrupted picks up where it stopped — and so that a file
# that was never on this list (EGL/eglext.h, which real.c includes for eglGetProcAddress
# and which an older version of this script did not fetch) is noticed here instead of
# passing quietly on the machine that happens to have it.
gl=KhronosGroup/OpenGL-Registry/contents/api
egl=KhronosGroup/EGL-Registry/contents/api
missing=0
for path in GLES3/gl3.h GLES3/gl3platform.h EGL/egl.h EGL/eglext.h EGL/eglplatform.h; do
    [ -s "$inc/$path" ] || missing=1
done
if [ "$missing" = 1 ]; then
    echo "fetching the Khronos headers into $inc"
fi
fetch GLES3/gl3.h "$gl/GLES3/gl3.h"
fetch GLES3/gl3platform.h "$gl/GLES3/gl3platform.h"
fetch EGL/egl.h "$egl/EGL/egl.h"
fetch EGL/eglext.h "$egl/EGL/eglext.h"
fetch EGL/eglplatform.h "$egl/EGL/eglplatform.h"
mkdir -p "$inc/KHR"
[ -s "$inc/KHR/khrplatform.h" ] || cp lift/run/android/include/KHR/khrplatform.h "$inc/KHR/"

out=build/android-check
flags="-std=gnu11 -fsyntax-only -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers
       -DANDROID_GL -DGL4ES=1 -DGUEST_BASE=0x2000000000ull -DFP_DOUBLE -DLIFTED -DPRM=1
       -DEGL_NO_X11
       -I$stub -I$inc -Ilift/run/android/include -Ilift/run/android -Ilift/run/android/gl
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
    if $CC -std=gnu11 -fsyntax-only -Wall -Wno-unused-parameter -DANDROID_GL -DGUEST_BASE=0x2000000000ull \
          -DFP_DOUBLE -DLIFTED -DEGL_NO_X11 -I$stub -I$inc -Ilift/run/android/include -Ilift/run/android/gl \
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
    if $CC -std=gnu11 -fsyntax-only -Wall -DANDROID_GL -DGL4ES=1 -DGUEST_BASE=0x2000000000ull \
          -DFP_DOUBLE -DLIFTED -DEGL_NO_X11 -I$stub -I$inc -Ilift/run/android/include \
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
    if $CC -std=gnu11 -fsyntax-only -Wall -Wno-unused-parameter -DANDROID_GL -DGUEST_BASE=0x2000000000ull \
          -DFP_DOUBLE -DLIFTED -DPRM=1 -DEGL_NO_X11 -I$stub -I$inc -Ilift/run/android/include \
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
