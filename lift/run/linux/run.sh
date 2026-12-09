#!/bin/sh
# The native Linux build, for debugging. From anywhere:
#   lift/run/linux/run.sh                 play in a window (run on the host, needs a desktop)
#   lift/run/linux/run.sh test [seconds]  without a display, in the container; log in build/linux/log.txt
#   lift/run/linux/run.sh gdb             under gdb, without a display, in the container
# test and gdb take FILES, TRACE, TRACE_AT, STATS, PRESS, SHOT, DRAW, GLERR, DUMP, NOMOVIES,
# PROFILE, AUDIO (write the sound to a .wav file), GAMELANG (de, en, ...: language of a new profile), BIN
# from the environment. DIR=name builds and runs build/name instead of build/linux
# (with GUEST_BASE or OPT for a variant); ROOT=name is the game folder inside it.
cd "$(dirname "$0")/../../.." || exit 1
out=build/${DIR:-linux}
tools/dev make -s -f lift/run/Makefile ARCH=linux -j4 ${GENDIR:+GENDIR=$GENDIR} OUT=$out ${OPT:+OPT=$OPT} ${GUEST_BASE:+GUEST_BASE=$GUEST_BASE} \
    $out/${BIN:-brutal-gl} || exit 1
root=$out/${ROOT:-root}
if [ ! -d "$root" ]; then
    # the game writes saves and settings: give it copies, link the large data
    mkdir -p "$root/Data" "$root/dump" && cp -r game/OGL game/DFCONFIG "$root/" && ln -s ../../../game/Linux "$root/Linux" &&
    cp game/Buddha.bin.x86 "$root/" || exit 1
    for d in game/Data/*; do
        n=${d##*/}
        if [ "$n" = Cutscenes ]; then ln -s ../../../../game/Data/Cutscenes "$root/Data/Cutscenes"
        else cp -r "$d" "$root/Data/$n"; fi || exit 1
    done
fi
# the lifted FMOD libraries are loaded from lib/
[ -e "$root/lib" ] || ln -s ../../../game/lib "$root/lib"
# the sound banks (Win/Audio): the game makes an empty folder of that name when they are missing
if [ -d game/Win ] && [ ! -L "$root/Win" ]; then
    [ -z "$(find "$root/Win" -type f 2>/dev/null | head -1)" ] && rm -rf "$root/Win" && ln -s ../../../game/Win "$root/Win"
fi
if [ -n "$NOMOVIES" ]; then rm -f "$root/Data/Cutscenes"
# (without the link the game makes an empty directory there)
elif [ -d game/Data/Cutscenes ] && { rmdir "$root/Data/Cutscenes" 2>/dev/null; [ ! -e "$root/Data/Cutscenes" ]; }; then ln -s ../../../../game/Data/Cutscenes "$root/Data/Cutscenes"
fi
vars="${FILES:+FILES=1} ${TRACE:+TRACE=1} ${TRACE_AT:+TRACE_AT=$TRACE_AT} ${STATS:+STATS=1} ${DUMP:+DUMP=1} ${PRESS:+PRESS=$PRESS}
      ${SHOT:+SHOT=$SHOT} ${DRAW:+DRAW=1} ${GLERR:+GLERR=1} ${PROFILE:+PROFILE=$PROFILE} ${MEMORY:+MEMORY=1} ${AUDIO:+AUDIO=$AUDIO} ${FMODLOG:+FMODLOG=1} ${NOSOUND:+NOSOUND=1} ${GAMELANG:+GAMELANG=$GAMELANG} ${LISTMISSING:+LISTMISSING=1} ${STEAMSERVER:+STEAMSERVER=$STEAMSERVER} ${PLAYERNAME:+PLAYERNAME=$PLAYERNAME} ${STEAMID:+STEAMID=$STEAMID} ${STEAMLOG:+STEAMLOG=1}"
# BIN=brutal: the build with the dummy graphics
bin=${BIN:-brutal-gl}
case "${1:-play}" in
play)
    cd "$root" && exec env WINDOW=1 $vars ../$bin Buddha.bin.x86 ;;
test)
    tools/dev sh -c "cd $root && timeout ${2:-300} env $(echo $vars) ../$bin Buddha.bin.x86" > $out/log.txt 2>&1
    echo "exit=$?"
    tail -n 6 $out/log.txt | cut -c1-400
    python3 -I lift/run/names.py build/all/gen/names.tsv $out/log.txt ;;
gdb)
    DEVFLAGS="-it --cap-add=SYS_PTRACE" exec tools/dev sh -c "cd $root && env $(echo $vars) gdb -x ../../../lift/run/linux/gdbinit --args ../$bin Buddha.bin.x86" ;;
*)
    echo "usage: $0 [play|test [seconds]|gdb]" >&2; exit 2 ;;
esac
