# The Khronos headers the host checks compile against

The NDK brings `EGL/`, `GLES3/` and `KHR/` with it, so the Android build itself needs
none of this. The host checks (`test/check_syntax.sh`, `test/check_gl4es.sh`) compile
the same sources with a normal C compiler, and a development machine has no GLES
headers at all — so the five files here are the upstream ones, copied in once:

    EGL/egl.h            EGL/eglext.h        EGL/eglplatform.h
    GLES3/gl3.h          GLES3/gl3platform.h

They live under `test/` on purpose: `lift/run/android/include/` is on the include path
of the real NDK build, and an `EGL/eglplatform.h` from upstream would shadow the NDK's
one (which is what makes `EGLNativeWindowType` an `ANativeWindow *` there). A directory
that only a check names cannot do that.

`KHR/khrplatform.h` is not here: the one in `lift/run/android/include/KHR/` is already
on the check's include path, and it is the one the desktop GL headers use as well.

Updating: replace the files from
`https://github.com/KhronosGroup/EGL-Registry` (`api/EGL/`) and
`https://github.com/KhronosGroup/OpenGL-Registry` (`api/GLES3/`), all five at the same
time, and run `sh lift/run/android/build.sh check`.
