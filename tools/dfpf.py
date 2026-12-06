#!/usr/bin/env python3
"""Reader for Double Fine "dfpf" version 5 packs (.~h index + .~p data).

Independent implementation; see docs/formats.md.
"""
import argparse
import collections
import struct
import sys
import zlib
from pathlib import Path, PurePosixPath
from typing import NamedTuple

STORED, ZLIB, XMEM = 4, 8, 12


class Entry(NamedTuple):
    name: str
    type: str
    size: int      # body, uncompressed
    meta: int      # metadata header preceding the body
    offset: int    # in .~p
    csize: int     # in .~p
    method: int


def read_index(path: Path):
    h = path.read_bytes()
    if h[:4] != b"dfpf" or h[4] != 5:
        raise ValueError(f"{path}: not a dfpf v5 index")
    ext_off, name_off = struct.unpack_from(">QQ", h, 8)
    n_ext, = struct.unpack_from(">I", h, 24)
    n_files, = struct.unpack_from(">I", h, 32)
    rec_off, = struct.unpack_from(">Q", h, 56)

    types, p = [], ext_off
    for _ in range(n_ext):
        n, = struct.unpack_from(">I", h, p)
        types.append(h[p + 4:p + 4 + n].decode("latin-1").strip(" \0"))
        p += 4 + n + 12

    entries = []
    for i in range(n_files):
        r = int.from_bytes(h[rec_off + 16 * i:rec_off + 16 * i + 16], "big")

        def bits(start, length):   # start counted from the MSB of byte 0
            return (r >> (128 - start - length)) & ((1 << length) - 1)

        s = name_off + bits(24, 21)
        entries.append(Entry(
            name=h[s:h.index(b"\0", s)].decode("latin-1"),
            type=types[bits(116, 7)],
            size=bits(0, 24),
            meta=bits(45, 18),
            offset=bits(64, 29),
            csize=bits(93, 23),
            method=bits(124, 4),
        ))
    return entries


def read_entry(data, e: Entry) -> bytes:
    """Return metadata header (e.meta bytes) followed by the body."""
    data.seek(e.offset)
    raw = data.read(e.csize)
    if len(raw) != e.csize:
        raise ValueError("data file truncated")
    if e.method == STORED:
        out = raw
    elif e.method == ZLIB:
        out = zlib.decompressobj().decompress(raw)
    else:
        raise ValueError(f"unsupported compression {e.method}")
    if len(out) != e.meta + e.size:
        raise ValueError(f"size mismatch: {len(out)} != {e.meta} + {e.size}")
    return out


def safe_path(root: Path, e: Entry) -> Path:
    parts = PurePosixPath(e.name.replace("\\", "/")).parts
    if not parts or ".." in parts or parts[0] == "/":
        raise ValueError(f"unsafe name {e.name!r}")
    p = root.joinpath(*parts)
    return p.with_name(f"{p.name}.{e.type.replace('/', '_')}")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("command", choices=["list", "stats", "verify", "extract"])
    ap.add_argument("index", type=Path, nargs="+", help=".~h files")
    ap.add_argument("-o", "--out", type=Path, default=Path("out/packs"))
    args = ap.parse_args()

    by_type = collections.defaultdict(lambda: [0, 0])
    failed = total = 0
    for path in args.index:
        entries = read_index(path)
        data = None if args.command in ("list", "stats") else open(path.with_suffix(".~p"), "rb")
        for e in entries:
            total += 1
            by_type[e.type][0] += 1
            by_type[e.type][1] += e.size
            if args.command == "list":
                print(f"{e.size:>10} {e.method:>2} {e.type:<24} {e.name}")
            if data is None:
                continue
            try:
                blob = read_entry(data, e)
                if args.command == "extract":
                    out = safe_path(args.out / path.stem, e)
                    out.parent.mkdir(parents=True, exist_ok=True)
                    out.write_bytes(blob)
            except (ValueError, zlib.error) as err:
                failed += 1
                if failed <= 10:
                    print(f"{path.name}: {e.name} [{e.type}]: {err}", file=sys.stderr)
    if args.command == "stats":
        for t, (n, s) in sorted(by_type.items(), key=lambda kv: -kv[1][1]):
            print(f"{n:>7} {s / 1e6:>10.1f} MB  {t}")
    if args.command != "list":
        print(f"{total} entries, {failed} failed")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
