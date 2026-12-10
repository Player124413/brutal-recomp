#!/usr/bin/env python3
"""Do the JNI functions in jni.c still take the arguments NativeGame.kt passes?

The pairing is by name only: a JNI function has no signature in its C name, so
nothing checks it until the app runs and throws UnsatisfiedLinkError — on a phone,
where the only thing you see is a launcher that does nothing. This reads both sides
and compares the argument lists, so adding a setting to configure() means fixing
both files or the build fails here.

Run by test/check_syntax.sh (and so by build.sh); exits non-zero on a mismatch.
"""
import re
import sys

KOTLIN = "app/game/src/main/java/dev/brutal/recomp/NativeGame.kt"
NATIVE = "lift/run/android/jni.c"

# Kotlin type -> the jni type the C side must use for it
EXPECTED = {
    "String": "jstring",
    "Boolean": "jboolean",
    "Int": "jint",
    "Long": "jlong",
    "Float": "jfloat",
    "Surface?": "jobject",
    "ByteArray?": "jbyteArray",
}


def kotlin_functions(text):
    """('configure', [(name, 'String'), ...]) for every external fun"""
    out = {}
    for match in re.finditer(r"external fun (\w+)\(([^)]*)\)", text, re.S):
        name, args = match.group(1), match.group(2)
        params = []
        for piece in args.split(","):
            piece = " ".join(piece.split())
            if not piece:
                continue
            params.append(tuple(side.strip() for side in piece.split(":", 1)))
        out[name] = params
    return out


def native_functions(text):
    """('configure', ['jstring', ...]) for every Java_dev_brutal_recomp_NativeGame_*"""
    out = {}
    pattern = r"Java_dev_brutal_recomp_NativeGame_(\w+)\(([^{]*?)\)\s*\{"
    for match in re.finditer(pattern, text, re.S):
        name = match.group(1)
        params = [" ".join(p.split()) for p in match.group(2).split(",") if p.strip()]
        params = params[2:]  # JNIEnv *, jclass
        out[name] = [" ".join(p.split()[:-1]) for p in params]  # the type, not the name
    return out


def main():
    kotlin = kotlin_functions(open(KOTLIN, encoding="utf-8").read())
    native = native_functions(open(NATIVE, encoding="utf-8").read())
    problems = 0
    for name, params in sorted(kotlin.items()):
        if name not in native:
            print(f"  missing in jni.c: Java_dev_brutal_recomp_NativeGame_{name}")
            problems += 1
            continue
        want = [EXPECTED.get(kind, "?") for _, kind in params]
        have = native[name]
        if want != have:
            print(f"  {name}: Kotlin passes {len(want)} ({', '.join(want)})")
            print(f"  {' ' * len(name)}  jni.c takes   {len(have)} ({', '.join(have)})")
            problems += 1
        else:
            print(f"  {name:<14} {len(want)} arguments, {', '.join(want)}")
    for name in sorted(set(native) - set(kotlin)):
        print(f"  in jni.c but not in NativeGame.kt: {name}")
        problems += 1
    print(f"jni: {'ok' if not problems else str(problems) + ' mismatched'}")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
