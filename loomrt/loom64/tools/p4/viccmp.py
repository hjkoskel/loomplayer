#!/usr/bin/env python3
"""Compare two files of VIC-II states (loomrun --vic-every, p3host P4_VIC): per record, u32 frame, then
loomrt's LOOMVIC2 form (src/c64.h c64_vic_dump). Reports the first frames that differ and where.
usage: viccmp.py [--subset] REF OUT [MAX_REPORTS]
  --subset: only REF's records of the frames OUT has (the C64 test build keeps every 10th)
GPLv2+."""
import struct
import sys


def records(path):
    d = open(path, 'rb').read()
    o, out = 0, []
    while o < len(d):
        frame, = struct.unpack_from('<I', d, o)
        if d[o + 4:o + 12] != b'LOOMVIC2':
            sys.exit(f'{path}: bad record at {o}')
        h = d[o + 12:o + 20]
        nshown, ndp = h[3], h[4]
        n = 4 + 8 + 8 + 10000 + 64 * nshown + 8 * ndp
        out.append((frame, d[o:o + n]))
        o += n
    return out


def explain(a, b):
    """where two records differ"""
    if a[12:20] != b[12:20]:
        return f'header (bg, mc1, mc2, sprites, entries) {list(a[12:17])} vs {list(b[12:17])}'
    cells = [(i // 400, i % 400 // 10) for i in range(10000) if a[20 + i] != b[20 + i]]
    if cells:
        rows = sorted({r for r, _ in cells})
        return f'{len(cells)} cell bytes in rows {rows[:8]}{"..." if len(rows) > 8 else ""}, first at row {cells[0][0]} column {cells[0][1]}'
    ns = a[15]
    s0 = 20 + 10000
    for k in range(ns):
        if a[s0 + 64 * k:s0 + 64 * k + 64] != b[s0 + 64 * k:s0 + 64 * k + 64]:
            return f'sprite {k} data'
    d0 = s0 + 64 * ns
    for k in range(a[16]):
        ea, eb = a[d0 + 8 * k:d0 + 8 * k + 8], b[d0 + 8 * k:d0 + 8 * k + 8]
        if ea != eb:
            return f'program entry {k}: {list(ea)} vs {list(eb)}'
    return 'length'


def main():
    subset = '--subset' in sys.argv
    args = [a for a in sys.argv[1:] if a != '--subset']
    if len(args) < 2:
        sys.exit(__doc__)
    ref, out = records(args[0]), records(args[1])
    if subset:
        have = {f for f, _ in out}
        ref = [(f, r) for f, r in ref if f in have]
        if not out:
            sys.exit('no records')
    limit = int(args[2]) if len(args) > 2 else 5
    reports = 0
    for (fa, a), (fb, b) in zip(ref, out):
        if fa != fb:
            sys.exit(f'frames out of step: {fa} vs {fb}')
        if a != b:
            print(f'frame {fa}: {explain(a, b)}')
            reports += 1
            if reports >= limit:
                break
    if len(ref) != len(out):
        print(f'{len(ref)} records vs {len(out)}')
        reports += 1
    if reports:
        sys.exit(1)
    print(f'equal: {len(ref)} frames, through frame {ref[-1][0] if ref else 0}')


if __name__ == "__main__":
    main()
