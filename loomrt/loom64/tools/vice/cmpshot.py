#!/usr/bin/env python3
"""Compares a VICE screenshot (with borders, any palette) against loomrt's --c64 --ppm render of
the same frame, pixel by pixel: finds the 320x200 display window, maps VICE's colours to loomrt's
by co-occurrence, and reports the pixels that differ.
  cmpshot.py VICE.png LOOMRT.ppm [DIFF.ppm]
Needs ImageMagick (magick) to read the PNG. GPLv2+."""
import subprocess, sys, collections

def ppm(path):
    d = subprocess.run(['magick', path, 'ppm:-'], capture_output=True, check=True).stdout
    parts, i = [], 0
    while len(parts) < 4:  # P6 w h max
        while d[i] in b' \n\r\t': i += 1
        j = i
        while d[j] not in b' \n\r\t': j += 1
        parts.append(d[i:j]); i = j
    w, h = int(parts[1]), int(parts[2])
    px = d[i + 1:]
    return w, h, [px[k * 3:k * 3 + 3] for k in range(w * h)]

def main():
    vw, vh, v = ppm(sys.argv[1])
    lw, lh, l = ppm(sys.argv[2])
    best = None
    for oy in range(0, vh - lh + 1):
        for ox in range(0, vw - lw + 1, 4):
            # quick: how consistent is the colour mapping on a sample of pixels
            m = collections.defaultdict(collections.Counter)
            for k in range(0, lw * lh, 97):
                y, x = divmod(k, lw)
                m[v[(oy + y) * vw + ox + x]][l[k]] += 1
            score = sum(c.most_common(1)[0][1] for c in m.values())
            if best is None or score > best[0]:
                best = (score, ox, oy)
    _, ox, oy = best
    m = collections.defaultdict(collections.Counter)
    for k in range(lw * lh):
        y, x = divmod(k, lw)
        m[v[(oy + y) * vw + ox + x]][l[k]] += 1
    to = {c: cnt.most_common(1)[0][0] for c, cnt in m.items()}
    diff = []
    for k in range(lw * lh):
        y, x = divmod(k, lw)
        if to[v[(oy + y) * vw + ox + x]] != l[k]:
            diff.append((x, y))
    rows = collections.Counter(y for _, y in diff)
    print(f'display window at ({ox},{oy}); {len(to)} VICE colours; {len(diff)} of {lw * lh} pixels differ')
    if diff:
        print('  rows with differences:', sorted(rows.items())[:20])
    if len(sys.argv) > 3:
        out = bytearray()
        bad = set(diff)
        for k in range(lw * lh):
            y, x = divmod(k, lw)
            out += b'\xff\x00\xff' if (x, y) in bad else bytes(c // 3 for c in l[k])
        open(sys.argv[3], 'wb').write(b'P6\n%d %d\n255\n' % (lw, lh) + out)
    sys.exit(1 if diff else 0)

main()
