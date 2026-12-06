#!/usr/bin/env python3
"""Extract game files from the GOG Linux installer without executing it.

The installer is a shell script with a zip archive appended.
"""
import argparse
import fnmatch
import shutil
import sys
import zipfile
from pathlib import Path, PurePosixPath

PREFIX = "data/noarch/game/"
DEFAULT = ["Buddha.bin.x86", "DFCONFIG", "lib/*", "Data/Config/*", "OGL/*", "Linux/Packs/*"]


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("installer", type=Path)
    ap.add_argument("dest", type=Path)
    ap.add_argument("--all", action="store_true", help="also audio and videos (~9 GB)")
    args = ap.parse_args()
    patterns = ["*"] if args.all else DEFAULT

    count = size = 0
    with zipfile.ZipFile(args.installer) as z:
        for info in z.infolist():
            if info.is_dir() or not info.filename.startswith(PREFIX):
                continue
            rel = info.filename[len(PREFIX):]
            if not any(fnmatch.fnmatchcase(rel, p) for p in patterns):
                continue
            parts = PurePosixPath(rel).parts
            if rel.startswith("/") or ".." in parts:
                sys.exit(f"unsafe path in archive: {rel!r}")
            out = args.dest.joinpath(*parts)
            out.parent.mkdir(parents=True, exist_ok=True)
            with z.open(info) as src, open(out, "wb") as dst:
                shutil.copyfileobj(src, dst, 1 << 20)
            count += 1
            size += info.file_size
    print(f"{count} files, {size / 1e9:.2f} GB -> {args.dest}")


if __name__ == "__main__":
    main()
