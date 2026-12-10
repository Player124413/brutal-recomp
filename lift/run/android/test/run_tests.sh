#!/bin/sh
# The host side tests of the Android port (no phone, no NDK): the GLSL and ARB
# translators, the texture format rules, and the NAME=VALUE parser behind the
# launcher's graphics switches and gl_env.txt. From the repo root:
#   sh lift/run/android/test/run_tests.sh
set -e
cd "$(dirname "$0")/../../../.." || exit 1
out=build/android-test
mkdir -p "$out"
CC=${CC:-gcc}
FLAGS="-std=gnu11 -O1 -g -Wall -Wextra -Wno-unused-parameter"
$CC $FLAGS -Wno-misleading-indentation -o "$out/unit" \
    lift/run/android/test/unit.c \
    lift/run/android/gl/glsl120_es300.c \
    lift/run/android/gl/arbprog.c \
    lift/run/android/gl/formats.c
"$out/unit"

$CC $FLAGS -o "$out/env" \
    lift/run/android/test/env_check.c \
    lift/run/android/env.c
"$out/env"
