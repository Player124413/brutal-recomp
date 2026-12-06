#!/bin/sh
# CPU time per frame in the first mission, with the dummy graphics: a fixed button
# script into the mission, then nothing, and the profiler from second 220 on.
#   lift/run/linux/bench.sh [build directory below build/]   (OPT, GUEST_BASE as in run.sh)
# Runs in a game folder of its own and starts a new game every time.
cd "$(dirname "$0")/../../.." || exit 1
dir=${1:-linux}
rm -rf "build/$dir/bench"
DIR=$dir ROOT=bench BIN=brutal NOMOVIES=1 NOSOUND=1 STATS=1 PROFILE=220 \
    PRESS=40:6,55:0,70:6,85:0,100:6,115:0,135:0,155:0,175:0,195:0 lift/run/linux/run.sh test 320 > /dev/null
grep '^stats' build/$dir/log.txt | tail -8
tools/dev python3 -P lift/run/profile.py build/$dir/brutal build/$dir/profile.bin build/all/gen/names.tsv 30
