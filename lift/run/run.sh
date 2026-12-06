#!/bin/sh
# Link the runtime, run the game under qemu and name the code addresses printed
# on abort. From the repo root: lift/run/run.sh [seconds]
cd "$(dirname "$0")/../.." || exit 1
# GL=1: draw with Mesa (SHOT=s saves pictures to build/run/root/dump/)
prog=brutal${GL:+-gl}
tools/dev make -s -f lift/run/Makefile -j3 build/run/$prog || exit 1
# The game may write configuration: give it copies, only the big packs are linked.
root=build/run/root
if [ ! -d "$root" ]; then
    mkdir -p "$root" && cp -r game/Data game/OGL game/DFCONFIG "$root/" && ln -s ../../../game/Linux "$root/Linux" &&
    cp game/Buddha.bin.x86 "$root/" || exit 1
    if [ -d game/Data/Cutscenes ]; then # large and only read: link
        rm -rf "$root/Data/Cutscenes" && ln -s ../../../../game/Data/Cutscenes "$root/Data/Cutscenes"
    fi
fi
# the lifted FMOD libraries and the sound banks
[ -e "$root/lib" ] || ln -s ../../../game/lib "$root/lib"
if [ -d game/Win ] && [ ! -L "$root/Win" ]; then
    [ -z "$(find "$root/Win" -type f 2>/dev/null | head -1)" ] && rm -rf "$root/Win" && ln -s ../../../game/Win "$root/Win"
fi
# NOMOVIES=1: hide the cutscenes, which the game then skips (much faster to test)
if [ -n "$NOMOVIES" ]; then rm -f "$root/Data/Cutscenes"
# (without the link the game makes an empty directory there)
elif [ -d game/Data/Cutscenes ] && { rmdir "$root/Data/Cutscenes" 2>/dev/null; [ ! -e "$root/Data/Cutscenes" ]; }; then ln -s ../../../../game/Data/Cutscenes "$root/Data/Cutscenes"
fi
tools/dev sh -c "cd $root && timeout ${1:-300} env ${FILES:+FILES=1} ${TRACE:+TRACE=1} ${STATS:+STATS=1} ${DUMP:+DUMP=1} ${PRESS:+PRESS=$PRESS} ${TRACE_AT:+TRACE_AT=$TRACE_AT} ${SHOT:+SHOT=$SHOT} ${DRAW:+DRAW=1} ${GLERR:+GLERR=1} ${MEMORY:+MEMORY=1} ${WINDOW_AT:+WINDOW_AT=$WINDOW_AT} ${AUDIO:+AUDIO=$AUDIO} ${FMODLOG:+FMODLOG=1} ${NOSOUND:+NOSOUND=1} ${GL:+MESA_SHADER_CACHE_DIR=/work/build/run/mesa-cache} qemu-aarch64 ../$prog Buddha.bin.x86" > build/run/log.txt 2>&1
echo "exit=$?"
tail -n 6 build/run/log.txt | cut -c1-400
python3 -I lift/run/names.py build/all/gen/names.tsv build/run/log.txt
