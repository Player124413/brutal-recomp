#!/bin/sh
# Collects what goes on the SD card in build/nx/sdcard/switch/brutal (hard links:
# no extra space). About 8 GB, no file near the 4 GB limit of FAT32.
cd "$(dirname "$0")/../../.." || exit 1
to=build/nx/sdcard/switch/brutal
rm -rf build/nx/sdcard && mkdir -p "$to" &&
cp -al game/Linux game/Data game/OGL game/Win "$to/" && mkdir "$to/lib" && cp -l game/lib/libfmod*.so "$to/lib/" && cp -l game/DFCONFIG game/Buddha.bin.x86 "$to/" &&
cp -l build/nx/brutal.nro "$to/brutal.nro" && du -shL "$to"
