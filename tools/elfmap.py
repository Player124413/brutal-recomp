#!/usr/bin/env python3
"""Map Buddha.bin.x86: functions, subsystems, imports, instruction usage.

Needs binutils (nm, objdump, c++filt). Results go to out/analysis/.
"""
import argparse
import collections
import re
import subprocess
from pathlib import Path

SUBSYSTEMS = [
    ("Havok", r"^(hk|HK_)"),
    ("Scaleform", r"^(G[A-Z][A-Za-z]|png_|jpeg_|jinit_)"),
    ("Lua", r"^lua[A-Za-z]*(_|$)"),
    ("Bink", r"^_?(Bink|Rad|YUV)"),
    ("C++ runtime/boost", r"^(std|boost|__gnu_cxx|__cxxabiv1)::"),
    ("Game components (Co*)", r"^Co[A-Z]"),
]

IMPORTS = [
    ("OpenGL/GLU/GLX", r"^glu?[A-Z]|^glX"),
    ("SDL2", r"^SDL_"),
    ("FMOD", r"FMOD"),
    ("Steam", r"^Steam"),
    ("zlib", r"^(inflate|deflate|crc32|compress|uncompress|adler32)"),
    ("pthread/semaphores", r"^(pthread_|sem_)"),
    ("C++ ABI/exceptions", r"^(__cxa|_Unwind|__gxx|_Z)"),
]

X87 = re.compile(r"^f(?!emms)")
SIMD = re.compile(r"%xmm")
MMX = re.compile(r"%mm[0-7]")


def run(*cmd, stdin=None):
    return subprocess.run(cmd, input=stdin, capture_output=True, text=True,
                          errors="replace", check=True).stdout


def classify(name, table, default):
    for label, pattern in table:
        if re.search(pattern, name):
            return label
    return default


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("binary", type=Path)
    ap.add_argument("-o", "--out", type=Path, default=Path("out/analysis"))
    args = ap.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    binary = str(args.binary.resolve())
    report = []

    funcs = {}
    for line in run("nm", "-S", "--defined-only", binary).splitlines():
        p = line.split()
        if len(p) == 4 and p[2] in "tTwW":
            funcs.setdefault(int(p[0], 16), (int(p[1], 16), p[3]))
    addrs = sorted(funcs)
    names = run("c++filt", stdin="\n".join(funcs[a][1] for a in addrs)).splitlines()

    sizes = collections.defaultdict(lambda: [0, 0])
    with open(args.out / "functions.tsv", "w") as f:
        for a, name in zip(addrs, names):
            size = funcs[a][0]
            bare = re.sub(r"^(non-virtual |virtual )?thunk to ", "", name).split("(")[0]
            sub = classify(bare, SUBSYSTEMS, "other game/engine code")
            sizes[sub][0] += 1
            sizes[sub][1] += size
            f.write(f"{a:08x}\t{size}\t{sub}\t{name}\n")
    report.append(f"## Functions: {len(addrs)} unique addresses with size info\n")
    report.append("Grouped by name prefix (heuristic).\n")
    report.append("| Subsystem | Functions | MB |\n|---|---|---|")
    for k, (n, s) in sorted(sizes.items(), key=lambda kv: -kv[1][1]):
        report.append(f"| {k} | {n} | {s / 1e6:.2f} |")

    imports = collections.defaultdict(list)
    for line in run("nm", "-D", "--undefined-only", binary).splitlines():
        name = line.split()[-1].split("@")[0]
        imports[classify(name, IMPORTS, "libc/libm/other")].append(name)
    with open(args.out / "imports.txt", "w") as f:
        for k, v in sorted(imports.items()):
            f.write(f"[{k}]\n" + "".join(f"  {n}\n" for n in sorted(v)))
    report.append(f"\n## Dynamic imports: {sum(map(len, imports.values()))}\n")
    report.append("| Group | Symbols |\n|---|---|")
    for k, v in sorted(imports.items(), key=lambda kv: -len(kv[1])):
        report.append(f"| {k} | {len(v)} |")

    mnem = collections.Counter()
    kinds = collections.Counter()
    proc = subprocess.Popen(
        ["objdump", "-d", "--no-show-raw-insn", "-j", ".text", binary],
        stdout=subprocess.PIPE, text=True, errors="replace")
    insn = re.compile(r"^\s*[0-9a-f]+:\t(.*)$")
    for line in proc.stdout:
        m = insn.match(line)
        if not m:
            continue
        parts = m.group(1).split()
        if not parts:
            continue
        while len(parts) > 1 and parts[0] in ("lock", "rep", "repz", "repnz", "data16", "cs", "ds"):
            parts = parts[1:]
        op, rest = parts[0], " ".join(parts[1:])
        mnem[op] += 1
        if X87.match(op):
            kinds["x87 FPU"] += 1
        elif SIMD.search(rest):
            kinds["SSE (xmm)"] += 1
        elif MMX.search(rest):
            kinds["MMX"] += 1
        if op.startswith(("jmp", "call")) and rest.startswith("*"):
            kinds["indirect call" if op.startswith("call") else "indirect jmp"] += 1
        if rest.startswith("%gs:") or "%gs:" in rest:
            kinds["TLS access (gs:)"] += 1
        if op in ("cpuid", "rdtsc", "int", "sysenter", "(bad)"):
            kinds[op] += 1
    if proc.wait():
        raise SystemExit("objdump failed")
    total = sum(mnem.values())
    report.append(f"\n## .text instructions: {total} ({len(mnem)} distinct mnemonics)\n")
    report.append("| Kind | Count |\n|---|---|")
    for k, v in kinds.most_common():
        report.append(f"| {k} | {v} |")
    covered = need = 0
    for _, v in mnem.most_common():
        covered += v
        need += 1
        if covered >= 0.99 * total:
            break
    report.append(f"\n{need} mnemonics cover 99 % of all instructions.")
    (args.out / "mnemonics.tsv").write_text(
        "".join(f"{k}\t{v}\n" for k, v in mnem.most_common()))

    text = "\n".join(report) + "\n"
    (args.out / "summary.md").write_text(text)
    print(text)


if __name__ == "__main__":
    main()
