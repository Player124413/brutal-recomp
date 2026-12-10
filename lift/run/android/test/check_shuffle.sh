#!/bin/sh
# The SSE shuffles the lifter writes, and the shapes of generated code in general.
#
# x86_shuffle / x86_shuffle_self (shufps, pshufd, unpck*) are GCC's __builtin_shuffle on Linux and on the
# Switch, and a loop in lift/runtime/cpu.h on clang — which is what the NDK is, so the phone takes the other
# path through the same generated C. The two paths have to mean the same thing, and they have to compile.
#
#   sh lift/run/android/test/check_shuffle.sh
#
# If clang is installed, the same test is compiled by both compilers and their output compared; the NDK
# itself is not needed for that (the APK job compiles test/ndk_probe.c with the NDK's clang for aarch64).
set -e
cd "$(dirname "$0")/../../../.." || exit 1
CC=${CC:-cc}
CLANG=${CLANG:-clang}
out=build/android-check
mkdir -p "$out"
inc=-Ilift/runtime
src=lift/run/android/test/shuffle.c
probe=lift/run/android/test/ndk_probe.c

compiler() {   # compiler name -> path or "not installed"
    case "$1" in
        */*) [ -x "$1" ] && echo "$1" || true ;;
        *) command -v "$1" 2>/dev/null || true ;;
    esac
}

one() {   # one compiler: build the test, run it, build the probe
    cc="$1"
    name="$2"
    "$cc" -std=gnu11 -O2 -Wall -Wextra -Wno-unused-parameter $inc "$src" -o "$out/shuffle-$name" -lm
    "$out/shuffle-$name"                       # prints "N shuffle masks, M failed" and exits 1 on failure
    "$cc" -std=gnu11 -O2 -Wall -Wno-unused-parameter $inc -c "$probe" -o "$out/ndk_probe-$name.o"
}

gcc_bin=$(compiler "$CC")
[ -n "$gcc_bin" ] || { echo "no C compiler ($CC)"; exit 1; }
gcc_out=$(one "$gcc_bin" gcc)
echo "gcc ($($gcc_bin -dumpversion 2>/dev/null || echo '?')): $gcc_out"
case "$gcc_out" in
    *", 0 failed"*) ;;
    *) echo "FAILED: the GCC build of x86_shuffle does not follow the definition"; exit 1 ;;
esac

clang_bin=$(compiler "$CLANG")
if [ -z "$clang_bin" ]; then
    echo "clang: not installed, skipped (the two paths are only compared where both exist)"
    echo "ok"
    exit 0
fi
clang_out=$(one "$clang_bin" clang)
echo "clang ($("$clang_bin" --version 2>/dev/null | head -1 | sed 's/^clang version //')): $clang_out"
case "$clang_out" in
    *", 0 failed"*) ;;
    *) echo "FAILED: the clang build of x86_shuffle does not follow the definition"; exit 1 ;;
esac
if [ "$gcc_bin" != "$clang_bin" ] && [ "$gcc_out" != "$clang_out" ]; then
    echo "FAILED: gcc and clang disagree: '$gcc_out' against '$clang_out'"
    exit 1
fi
echo "ok"
