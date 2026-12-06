#!/usr/bin/env python3
"""names.py names.tsv log: demangled function for each code address on the last lines."""
import bisect
import re
import shutil
import subprocess
import sys

table = [line.rstrip("\n").split("\t") for line in open(sys.argv[1])]
starts = [int(a, 16) for a, _ in table]
text = "".join(open(sys.argv[2], errors="replace").readlines()[-int(sys.argv[3]) if len(sys.argv) > 3 else -3:])
found = []
for m in re.finditer(r"\b0[89][0-9a-f]{6}\b", text):
    i = bisect.bisect_right(starts, int(m.group(), 16)) - 1
    if i >= 0:
        found.append((m.group(), table[i][1]))
names = [n for _, n in found]
if names and shutil.which("c++filt"):
    names = subprocess.run(["c++filt"], input="\n".join(names), capture_output=True, text=True).stdout.splitlines()
for (a, _), n in zip(found, names):
    print(a, n[:150])
