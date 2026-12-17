#!/usr/bin/env python3
"""
lfl_inspect.py - General inspection utility for Loom .LFL binary files.

Usage:
    python lfl_inspect.py <file.lfl> [--hex N] [--strings] [--runs] [--stats]

Features:
  * basic stats (size, byte histogram)
  * hex dump of the first/whole file
  * printable string extraction
  * "run" analysis: contiguous regions of non-0xFF bytes (helps find structure
    in files that are mostly FF-padded, e.g. masks/bitmaps/tables)
"""
import sys
from collections import Counter


def hex_dump(data: bytes, start: int = 0, length: int | None = None, width: int = 16):
    end = len(data) if length is None else min(len(data), start + length)
    for i in range(start, end, width):
        chunk = data[i:i + width]
        hexs = " ".join(f"{b:02X}" for b in chunk).ljust(width * 3 - 1)
        asc = "".join(chr(b) if 32 <= b < 127 else "." for b in chunk)
        print(f"{i:06X}  {hexs}  |{asc}|")


def find_strings(data: bytes, min_len: int = 4):
    out = []
    cur = bytearray()
    start = None
    for i, b in enumerate(data):
        if 32 <= b < 127 or b in (9, 10, 13):
            if not cur:
                start = i
            cur.append(b)
        else:
            if len(cur) >= min_len and start is not None:
                out.append((start, bytes(cur)))
            cur = bytearray()
    if len(cur) >= min_len and start is not None:
        out.append((start, bytes(cur)))
    return out


def find_nonff_runs(data: bytes):
    """Return list of (start, end_exclusive) for runs of non-0xFF bytes."""
    runs = []
    i = 0
    n = len(data)
    while i < n:
        if data[i] != 0xFF:
            j = i
            while j < n and data[j] != 0xFF:
                j += 1
            runs.append((i, j))
            i = j
        else:
            i += 1
    return runs


def find_zero_runs(data: bytes):
    runs = []
    i = 0
    n = len(data)
    while i < n:
        if data[i] == 0x00:
            j = i
            while j < n and data[j] == 0x00:
                j += 1
            runs.append((i, j))
            i = j
        else:
            i += 1
    return runs


def main():
    args = sys.argv[1:]
    if not args or args[0] in ("-h", "--help"):
        print(__doc__)
        sys.exit(0)

    path = args[0]
    data = open(path, "rb").read()
    print(f"== {path} ==  size={len(data)} (0x{len(data):X})")

    if "--hex" in args:
        n = int(args[args.index("--hex") + 1]) if len(args) > args.index("--hex") + 1 else 512
        hex_dump(data, length=n)

    if "--allhex" in args:
        hex_dump(data)

    if "--stats" in args or "--stats" not in args and True:
        c = Counter(data)
        print(f"\nbyte histogram (top 20):")
        for v, n in c.most_common(20):
            bar = "#" * min(60, round(n / len(data) * 100))
            print(f"  {v:3d} ({v:02X}): {n:5d}  {bar}")

    if "--strings" in args:
        strs = find_strings(data)
        print(f"\nprintable strings (>=4 chars): {len(strs)}")
        for off, s in strs[:80]:
            print(f"  {off:06X}: {s.decode('latin1')!r}")

    if "--runs" in args or True:
        runs = find_nonff_runs(data)
        total = sum(e - s for s, e in runs)
        print(f"\nnon-FF byte regions: {len(runs)} (total {total} bytes)")
        # show first 60 and last 20 runs compactly
        def fmt(run):
            s, e = run
            return f"{s:05X}-{e:05X} ({e-s:4d})"
        shown = runs[:60] + (["..."] if len(runs) > 80 else []) + (runs[-20:] if len(runs) > 80 else [])
        for r in shown:
            print("  " + fmt(r) if isinstance(r, tuple) else r)

    if "--zeroruns" in args:
        zr = find_zero_runs(data)
        big = [(s, e) for s, e in zr if e - s >= 4]
        print(f"\nzero runs (>=4 bytes): {len(big)}")
        for s, e in big[:80]:
            print(f"  {fmt((s, e))}")


if __name__ == "__main__":
    main()
