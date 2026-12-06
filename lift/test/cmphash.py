#!/usr/bin/env python3
"""Compare two hashrun outputs: cmphash.py x86.tsv aarch64.tsv"""
import collections
import sys


def load(path):
    with open(path) as f:
        return {(p[0], p[1]): p[2:] for p in (line.split() for line in f)}


a, b = load(sys.argv[1]), load(sys.argv[2])
runs, funcs = collections.Counter(), collections.defaultdict(set)
for key in sorted(a.keys() | b.keys()):
    x, y = a.get(key), b.get(key)
    if x is None or y is None:
        kind = "missing"
    elif x[0] != "ok" and y[0] != "ok":
        kind = "both aborted"
    elif x[0] != y[0]:
        kind = "only one side completed"
    elif x[1] == y[1]:
        kind = "identical"
    elif x[2] == y[2]:
        kind = "differ only in NaN bits"
    else:
        kind = "differ"
    runs[kind] += 1
    funcs[kind].add(key[0])
for kind, n in runs.most_common():
    print(f"{kind:26} {n:>7} runs  {len(funcs[kind]):>5} functions")
for kind in ("differ", "only one side completed"):
    print(f"{kind}:", " ".join(sorted(funcs[kind])[:40]))
