#!/usr/bin/env python3
"""Where the CPU time goes: profile.py binary profile.bin names.tsv [lines [log.txt of the Switch [profile-lr.bin]]]
(in the dev container; samples outside the binary count as "shared libraries")."""
import bisect
import collections
import re
import struct
import subprocess
import sys

symbols = []
for line in subprocess.run(["nm", "-n", "--defined-only", sys.argv[1]], capture_output=True, text=True,
                           check=True).stdout.splitlines():
    a, kind, name = line.split(" ", 2)
    if kind in "tTwW":
        symbols.append((int(a, 16), name))
starts = [a for a, _ in symbols]
table = dict(line.rstrip("\n").split("\t") for line in open(sys.argv[3]))
data = open(sys.argv[2], "rb").read()
shift = 0
if len(sys.argv) > 5:  # Switch: the samples are absolute, the log names where platform_start was loaded
    runtime = int(re.search(r"module at (0x[0-9a-f]+)", open(sys.argv[5]).read()).group(1), 16)
    shift = runtime - next(a for a, n in symbols if n == "platform_start")
hits = collections.Counter()
lrs = [x for (x,) in struct.iter_unpack("<Q", open(sys.argv[6], "rb").read())] if len(sys.argv) > 6 else None


def symbol_of(pc):
    i = bisect.bisect_right(starts, pc) - 1
    return symbols[i][1] if i >= 0 and pc <= starts[-1] + 4096 else "(shared libraries)"


for n, (pc,) in enumerate(struct.iter_unpack("<Q", data)):
    pc -= shift
    if lrs and symbol_of(pc).startswith("svc"):  # a system call: say who made it
        hits[symbol_of(pc) + " <- " + symbol_of(lrs[n] - shift)] += 1
        continue
    i = bisect.bisect_right(starts, pc) - 1
    hits[symbols[i][1] if i >= 0 and pc <= starts[-1] + 4096 else "(shared libraries)"] += 1
total = sum(hits.values())
top = hits.most_common(int(sys.argv[4]) if len(sys.argv) > 4 else 40)
plain = [re.sub(r"F_([0-9a-f]{8})", lambda m: table.get(m.group(1), m.group(0)), n) for n, _ in top]
plain = subprocess.run(["c++filt", "-p"], input="\n".join(plain), capture_output=True, text=True).stdout.splitlines()
game = sum(v for n, v in hits.items() if n.startswith("F_"))
print(f"{total} samples, {100 * game / max(total, 1):.0f} % in game functions")
for (raw, n), name in zip(top, plain):
    print(f"{100 * n / total:5.1f} %  {name[:110]}")
