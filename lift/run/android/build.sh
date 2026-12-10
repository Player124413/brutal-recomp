#!/bin/sh
# The Android build, in the order it has to happen:
#
#   1. the GL wrappers          (needs the Khronos headers, both in include/)
#   2. the syntax check         (needs nothing but a host compiler; catches what
#                                would otherwise only show up in a Gradle build)
#   3. the unit tests           (the translators and the format policy, 61 checks; the
#                                shuffles of generated code under gcc and clang)
#   3a. gl4es                   (built for the host, the glue run against a fake
#                                driver: names, the GL4ES=0 switch, the init order)
#   3b. the Kotlin type check   (needs kotlinc; the app against stubs of the API)
#   4. Gradle                   (needs the SDK, the NDK and a JDK)
#
# Everything before step 4 runs anywhere; step 4 needs Android Studio's SDK or a
# command line SDK with ANDROID_HOME set. Usage:
#
#   sh lift/run/android/build.sh             everything
#   sh lift/run/android/build.sh check       everything but Gradle
#   sh lift/run/android/build.sh wrappers    only the GL wrappers, nothing else: what a
#                                            CI job that goes straight to Gradle needs
#
# The lifted game (build/all/gen) and FMOD (build/fmod) are not made here: they come
# from the lifter, as for the Switch and Linux builds (see the README).
set -e
cd "$(dirname "$0")/../../.." || exit 1

wrappers=build/android/wrappers/wrappers.c
headers=lift/run/android/include/GL

step() { printf '\n== %s\n' "$1"; }

step "GL wrappers"
if [ ! -s "$headers/glext.h" ] || [ ! -s "$headers/gl.h" ]; then
    echo "missing $headers/gl.h or $headers/glext.h" >&2
    exit 1
fi
mkdir -p build/android/wrappers
python3 lift/run/gl/gen_gl.py "$headers/gl.h" "$headers/glext.h" > "$wrappers"
echo "$(wc -l < "$wrappers") lines, $(grep -c '^IMP(' "$wrappers") wrappers"

if [ "$1" = wrappers ]; then
    exit 0
fi

step "syntax check of the Android layer"
sh lift/run/android/test/check_syntax.sh

step "translator and format tests"
sh lift/run/android/test/run_tests.sh

step "the SSE shuffles the lifter writes, under both compilers"
sh lift/run/android/test/check_shuffle.sh

step "gl4es: build it for the host and run the glue against a pretend driver"
sh lift/run/android/test/check_gl4es.sh

step "Kotlin type check (if a kotlinc is at hand)"
if command -v kotlinc >/dev/null 2>&1 || [ -n "$KOTLINC" ]; then
    sh app/tools/check_kotlin.sh
else
    echo "no kotlinc: the app's Kotlin is only checked by Gradle"
fi

if [ "$1" = check ]; then
    exit 0
fi

step "Gradle"
cd app || exit 1
if [ -x ./gradlew ]; then
    ./gradlew "${GRADLE_TASK:-:game:assembleDebug}"
elif command -v gradle >/dev/null 2>&1; then
    gradle "${GRADLE_TASK:-:game:assembleDebug}"
else
    cat >&2 <<'EOF'
No Gradle found. Either open this folder in Android Studio (it makes the wrapper
and builds), or install Gradle and run:  cd app && gradle :game:assembleDebug

The APK ends up in app/game/build/outputs/apk/debug/game-debug.apk
EOF
    exit 1
fi
