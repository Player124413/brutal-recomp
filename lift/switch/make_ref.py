#!/usr/bin/env python3
"""make_ref.py x86.tsv arm.tsv ref.bin: the runs that completed on x86, with their
hashes. Runs that hit the time limit under qemu are left out, the console has none."""
import struct
import sys


def load(path):
    with open(path) as f:
        return {(p[0], int(p[1])): p[2:] for p in (line.split() for line in f)}


x86, arm = load(sys.argv[1]), load(sys.argv[2])
skipped = 0
with open(sys.argv[3], "wb") as out:
    for key in sorted(x86):
        r = x86[key]
        if r[0] != "ok":
            continue
        if arm[key][0] == "timeout":
            skipped += 1
            continue
        out.write(struct.pack("<IIQQ", int(key[0], 16), key[1], int(r[1], 16), int(r[2], 16)))
print(f"skipped {skipped} runs that timed out under qemu")
