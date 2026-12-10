# gl4es, vendored

`third_party/gl4es` is a copy of [ptitSeb/gl4es](https://github.com/ptitSeb/gl4es), the
desktop OpenGL 2.x implementation on top of OpenGL ES 2.0/3.0.

- Upstream: <https://github.com/ptitSeb/gl4es>
- Commit: `8b1a3da5d2331d0f88b70be25963182d46eed857` (2026-11-11, "Merge pull request #536"),
  version 1.1.7
- Licence: MIT, see `LICENSE` in this directory (the repository's own MIT licence covers
  our code, not this one; both are MIT, with different copyright holders)

## What was left out

Only files this build does not use were removed, nothing was changed:

| Removed | Why |
|---|---|
| `traces/` (46 MB) | recorded API traces for the upstream regression tests |
| `spec/`, `refs/`, `media/` | GL specification texts and test references |
| `tests/`, `test.cmake`, `debian/`, `GL4ES.cbp`, build scripts | upstream's own harness and packaging; we build it from `lift/run/android/CMakeLists.txt` |

`CMakeLists.txt` was left out as well, since our build defines the target itself (see
below); `README.md`, `USAGE.md`, `COMPILE.md` and `CHANGELOG.md` are upstream's
documentation and are kept for reference.

## How it is built here

`lift/run/android/CMakeLists.txt`, target `gl4es` (static), from
`src/gl/*.c`, `src/gl/math/*.c`, `src/gl/wrap/*.c` and `src/glx/hardext.c` — the exact file
set upstream's `src/CMakeLists.txt` names for this configuration — with:

    ANDROID NOX11 NO_GBM NOEGL NO_LOADER NO_INIT_CONSTRUCTOR STATICLIB
    DEFAULT_ES=2 USE_ANDROID_LOG

- `NOX11`/`NOEGL`: the EGL context and surface belong to `lift/run/android/gl/egl_android.c`;
  gl4es only translates the calls in between.
- `NO_LOADER`: gl4es does not `dlopen` `libGLESv2` itself but asks us for the entry
  points (`set_getprocaddress(eglGetProcAddress)`), so it uses the driver that belongs to
  our context.
- `STATICLIB`/`NO_INIT_CONSTRUCTOR`: it is linked into `libbrutal.so` and started by
  `android_gl4es_init()` once a context is current.
- `DEFAULT_ES=2`: the backend is GLES 2.0, which every GLES 3.0 context still offers.

The host check `lift/run/android/test/check_gl4es.sh` builds the same file set with the
host compiler and runs the glue against a pretend driver; see `docs/android.md`.

## Updating

1. Check out the new commit, copy `src/`, `include/`, `version.h`, `LICENSE`, `README.md`,
   `USAGE.md`, `COMPILE.md`, `CHANGELOG.md` here.
2. Compare the file lists: `src/gl/**/*.c` plus `src/glx/hardext.c` must still be what
   upstream's `src/CMakeLists.txt` selects for `NO_LOADER`/`NOX11`/`NOEGL`.
3. `sh lift/run/android/test/check_gl4es.sh` — it fails if a name the game needs is no
   longer answered, or if the ARB-program lookups move.
4. Update the commit hash above.
