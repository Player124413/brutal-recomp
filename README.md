# brutal-recomp

A static recompilation of **Brütal Legend** (the GOG Linux build, 32 bit x86) for the Nintendo Switch 1, for
x86-64 Linux, and for 64 bit Android (arm64-v8a).

The game's program is translated ahead of time, instruction by instruction, into C. That C is compiled for the
target and linked with a runtime which stands in for everything the game expects from a 32 bit Linux: libc,
threads, files, SDL, OpenGL and sound.

**This repository contains no part of the game.** You need your own copy (the GOG Linux installer); everything
derived from it, the generated C and the finished program included, is made on your machine and must not be
passed on.

Not affiliated with Double Fine Productions, Electronic Arts, GOG or Nintendo.

## State

- Linux (x86-64): runs into the game, used for debugging and measuring.
- Switch 1 (Atmosphère homebrew, `.nro`): runs into the first mission with sound at 25 to 30 frames a second in
  handheld mode. Little beyond the first mission has been tried.
- Android (arm64-v8a, Android 8 and later): the launcher (with a graphics section for the switches that move
  the frame rate), the touch controls and the whole native layer are written and are checked on the
  development machine (syntax check, 61 unit tests of the translators, and
  gl4es built for the host with the glue run against a pretend driver); the APK itself has **not** been built
  and the game has not run on a phone yet, because this checkout has no NDK. What is missing is a machine with
  the SDK, not code. `docs/android.md` says what is there and what to expect.
- Videos play without sound. Online multiplayer does not work (it needs Steam).

The notes in `docs/` are in German; `docs/stand.md` is the running log of what works and what is open.

## How it is built

Everything runs in containers (Podman), nothing is installed on the host.

    podman build -t brutal-dev tools/container
    python3 -I tools/extract_installer.py gog_brutal_legend_2.0.0.3.sh game --all
    tools/dev python3 -P lift/lifter.py emit game/Buddha.bin.x86 --all -o build/all/gen
    tools/dev make -s -f lift/run/Makefile ARCH=linux -j6        # the Linux build
    tools/switch make -s -f lift/run/switch/Makefile -j6         # build/nx/brutal.nro

`lift/run/switch/README.md` says what goes on the SD card and which switches `env.txt` knows.

The Android build needs the SDK and the NDK (Android Studio, or `ANDROID_HOME` with a command line SDK) instead
of the container:

    sh lift/run/android/build.sh            # wrappers, syntax check, unit tests, Gradle
    # app/game/build/outputs/apk/debug/game-debug.apk

`.github/workflows/android.yml` does the same on a runner when there is no SDK here: one job runs the checks
that need none, the next builds the APK with the NDK and uploads it (that job has run: the NDK build of this
tree works, and the artifact is 1.9 MB — the runtime without the game, see the note there).

That job can also build the game in. "Run workflow" has a `game_url` field: paste a direct link to your own
`Buddha.bin.x86` (or set the `GAME_URL` secret instead, since a run page is public, and optionally
`GAME_SHA256`), and the job downloads it, checks that it is a 32 bit x86 ELF, lifts it, and builds the
generated C into the APK — the data files still go to the phone by hand, as below. `game_url: fixture` does
the same with a three-instruction stand-in, which is how the path itself is tested without the game. Push
runs never download anything: they build the runtime only.

The game data goes into `Android/data/dev.brutal.recomp/files/game/` on the phone, and the launcher has a
button for it — "Import game data" opens the system folder picker (SD card, USB stick, Downloads: anything
the Storage Access Framework can read, no storage permission needed) and copies the picked folder there,
skipping files that are already whole and refusing to start when the space is not there. The launcher says
where the files belong and checks that they are all there; USB and a file manager keep working.
`docs/android.md` has the details.

## Layout

| Path | What |
|---|---|
| `lift/lifter.py`, `lift/translate.py` | the translator, x86 to C (uses capstone) |
| `lift/runtime/` | the model of the guest CPU which the generated C is written against |
| `lift/run/` | the runtime: imports, OpenGL wrappers and cache, GL thread, sound, Linux and Switch platform code |
| `lift/run/android/` | the Android layer: platform, AAudio sound, touch and pad input, EGL, the glue to gl4es, the built-in desktop-GL-on-GLES fallback, the JNI edge |
| `third_party/gl4es/` | gl4es (MIT, vendored): desktop OpenGL 2.x on OpenGL ES, the layer in front of the driver on Android. `VENDOR.md` has the commit and what was left out |
| `app/` | the Android app: launcher, touch controls with an editor, and the Gradle/NDK build |
| `lift/test/` | differential test: translated functions against the original code |
| `tools/` | installer and pack file readers, the container, analysis |

## License

MIT, see `LICENSE`. It covers the code and notes in this repository only: not the game, and nothing made from
it.

`third_party/gl4es` is MIT as well, with its own copyright holders; see `third_party/gl4es/LICENSE` and
`third_party/gl4es/VENDOR.md`.
