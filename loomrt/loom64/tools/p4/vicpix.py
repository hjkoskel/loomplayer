#!/usr/bin/env python3
"""loom64: two VIC-II state files (LOOMVIC2 records, as viccmp.py reads them) rendered to pixels and compared, the
frames OUT has: what a viewer sees, where viccmp.py compares the state (a pair of shared sprite colours the
other way round, or a sprite on another hardware sprite, differ there and not here).
  vicpix.py REF OUT [MAX_REPORTS]
The rendering (both files alike): the 320x200 bitmap in multicolour (cells: 8 bitmap bytes, screen byte,
colour byte), the background from the program's background entries by raster line, then the program's
sprites (X - 24, Y - 50: loomrt's c64.c SPRX0, SPRY0), hardware sprite 0 in front, all sprites in front of
the bitmap; the colours as VIC-II indices. GPLv2+."""
import struct
import sys

SPRX0, SPRY0, RASTER0 = 24, 50, 51


def records(path):
    d = open(path, 'rb').read()
    o, out = 0, {}
    while o < len(d):
        frame, = struct.unpack_from('<I', d, o)
        if d[o + 4:o + 12] != b'LOOMVIC2':
            sys.exit(f'{path}: bad record at {o}')
        h = d[o + 12:o + 20]
        n = 4 + 8 + 8 + 10000 + 64 * h[3] + 8 * h[4]
        out[frame] = d[o:o + n]
        o += n
    return out


def render(r):
    h = r[12:20]
    bg0, mc1, mc2, ns, ne = h[0], h[1], h[2], h[3], h[4]
    cells = r[20:10020]
    sdata = r[10020:10020 + 64 * ns]
    prog = [r[10020 + 64 * ns + 8 * k:10020 + 64 * ns + 8 * k + 8] for k in range(ne)]
    bgs = sorted((e[0], e[6]) for e in prog if e[1] == 2 and e[0] != 255)
    px = bytearray(320 * 200)
    for y in range(200):
        bg = bg0
        for line, v in bgs:
            if line <= RASTER0 + y: bg = v
        row, yy = divmod(y, 8)
        for c in range(40):
            o = 10 * (row * 40 + c)
            b, scr, col = cells[o + yy], cells[o + 8], cells[o + 9]
            cols = (bg, scr >> 4, scr & 15, col & 15)
            for k in range(4):
                v = cols[(b >> (6 - 2 * k)) & 3]
                i = y * 320 + c * 8 + 2 * k
                px[i] = px[i + 1] = v
    spr = sorted((e for e in prog if e[1] == 0), key=lambda e: -e[2])  # (hardware sprite 0 last: in front)
    for e in spr:
        hw, x, mc, y0, own, idx = e[2], (e[3] | (e[4] & 1) << 8) - SPRX0, (e[4] >> 1) & 1, e[5] - SPRY0, e[6], e[7]
        if idx >= ns: continue
        dat = sdata[64 * idx:64 * idx + 63]
        for sy in range(21):
            y = y0 + sy
            if not 0 <= y < 200: continue
            for sx in range(24):
                byte = dat[sy * 3 + sx // 8]
                if mc:
                    bits = (byte >> (6 - (sx & 6))) & 3
                    if not bits: continue
                    v = (0, mc1, own, mc2)[bits]
                else:
                    if not byte & (0x80 >> (sx & 7)): continue
                    v = own
                xx = x + sx
                if 0 <= xx < 320: px[y * 320 + xx] = v & 15
    return px


def main():
    ref, out = records(sys.argv[1]), records(sys.argv[2])
    maxr = int(sys.argv[3]) if len(sys.argv) > 3 else 20
    n = bad = 0
    for f in sorted(out):
        if f not in ref: continue
        n += 1
        if ref[f] == out[f]: continue
        a, b = render(ref[f]), render(out[f])
        d = [i for i in range(64000) if a[i] != b[i]]
        if d:
            bad += 1
            if bad <= maxr:
                ys = sorted({i // 320 for i in d})
                print(f'frame {f}: {len(d)} pixels differ, lines {ys[0]}..{ys[-1]}, first at x {d[0] % 320} y {d[0] // 320}')
    print(f'{n} frames compared, {bad} with pixels that differ')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
