#!/bin/sh
# gl4es on the development machine: build the vendored copy the way the Android
# build does, link it with our glue, and run the glue against a pretend driver.
#
#   sh lift/run/android/test/check_gl4es.sh
#
# Needs a host C compiler; no NDK, no cmake, no phone. The first run compiles the
# ~80 gl4es files (about half a minute) into build/android-check/gl4es; after that
# the script only rebuilds what changed.
set -e
cd "$(dirname "$0")/../../../.." || exit 1

CC=${CC:-gcc}
GL4ES=third_party/gl4es
out=build/android-check/gl4es
# gl4es's own includes first, then the stand-in <android/log.h> it needs for
# USE_ANDROID_LOG: a machine without an SDK has no android/ headers, and the stub is
# what the phone's liblog takes the place of
inc="-I$GL4ES/include -I$GL4ES/src -I$GL4ES/src/gl -I$GL4ES/src/glx -Ilift/run/android/test/stub"
# -DANDROID: what the NDK defines, and what makes the upstream EGL/eglplatform.h in
# test/khronos type a window as struct ANativeWindow * instead of an integer
glue_inc="-DANDROID -I$GL4ES/include -Ilift/run/android/test/stub -Ilift/run/android/test/khronos
          -Ilift/run/android/gl -Ilift/run/android"
# the same definitions the CMake target uses
defs="-DGL4ES=1 -DANDROID -DNOX11 -DNO_GBM -DNOEGL -DNO_LOADER -DNO_INIT_CONSTRUCTOR
      -DSTATICLIB -DDEFAULT_ES=3 -DUSE_ANDROID_LOG"

mkdir -p "$out/obj"
# Recompile when target flags change, not just when vendored source timestamps do.
if [ "$(cat "$out/definitions" 2>/dev/null)" != "$defs" ]; then
    rm -f "$out"/obj/*.o
    printf '%s' "$defs" > "$out/definitions"
fi
for f in "$GL4ES"/src/gl/*.c "$GL4ES"/src/gl/math/*.c "$GL4ES"/src/gl/wrap/*.c "$GL4ES"/src/glx/hardext.c; do
    o="$out/obj/$(echo "$f" | tr '/' '_' | sed 's/\.c$/.o/')"
    if [ ! -f "$o" ] || [ "$f" -nt "$o" ]; then
        $CC -std=gnu11 -c -O1 -w $defs $inc -o "$o" "$f"
    fi
done
ar rcs "$out/libgl4es.a" "$out"/obj/*.o

$CC -std=gnu11 -c -O1 -w $defs $glue_inc -o "$out/glue.o" lift/run/android/gl4es_glue.c
$CC -std=gnu11 -O1 -w -DANDROID -Ilift/run/android/test/khronos -Ilift/run/android/test/stub \
    -Ilift/run/android/include -Ithird_party/gl4es/src -Ithird_party/gl4es/include \
    -o "$out/gl4es_check" lift/run/android/test/gl4es/gl4es_check.c \
    lift/run/android/test/gl4es/fake_gles.c "$out/glue.o" "$out/libgl4es.a" -lm

"$out/gl4es_check"
"$out/gl4es_check" off

# the conversion itself: the number gl4es holds for the draw buffers decides whether the
# game's four-target shaders can compile at all (test/gl4es/shaderconv_check.c)
$CC -std=gnu11 -O1 -w $defs $inc -o "$out/shaderconv_check" \
    lift/run/android/test/gl4es/shaderconv_check.c lift/run/android/test/gl4es/fake_gles.c \
    "$out/libgl4es.a" -lm
"$out/shaderconv_check"
