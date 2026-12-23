#!/usr/bin/env python3
"""What building actor pictures offline would save: reads the PC build's PCLOG (src/gfx/compose.c).

Each compose's actors: S (as the last compose's), H (from the picture cache), M (made, kept in the
cache), U (made, not kept), F (a cel could not be read); b 1: the picture does not depend on its place
on the screen, so its key (costume, cels, their offsets, direction, C64 colours) names it offline.
Then the compose's shared colours (C) and each actor's sprites packed and covered (P).

The C64 costs are the rates measured in LOOM64PLAYABLE.md 8b (2026-12-23): making a picture about 15 ms
and 0.1 ms a pixel (w x h), packing about 6 ms a sprite. Estimates.
GPLv2+."""
import sys
from collections import Counter, defaultdict

PIC_MS = 15.0    # a picture made, pics_make (its bank, its place, the counts)
MAKE_MS = 0.1    # each pixel of it (src/p4/apic.s)
PACK_MS = 6.0    # a sprite, actor_sprites (colour choice, packing)
SPR_W, SPR_H = 12, 21


def sprites(w, h):
    return -(-w // SPR_W) * -(-h // SPR_H)


def composes_in(path, lo, hi):
    """the log's lines, only those of composes in ticks lo..hi (a compose: its A lines, C, its P lines)"""
    buf, keep = [], False
    for line in open(path):
        if line.startswith('C '):
            t = int(line.split()[4])
            keep = lo <= t <= hi
        if line.startswith('A ') and buf and buf[-1].startswith('P '):
            buf = []
        buf.append(line)
        if line.startswith('C ') and not keep:
            buf = []
        if keep and line.startswith('P '):
            yield from buf
            buf = []


def main(path, ticks, lo=0, hi=1 << 30):
    paths = Counter()
    make_ms = defaultdict(float)       # (path, b) -> ms
    made_n = Counter()
    catalog = {}                       # b=1 key -> (w, h)
    uses = Counter()                   # b=1 key -> pictures that were made (not S/H) with it
    packs = Counter()                  # reason -> sprites packed
    pack_keys = set()                  # (key, mc1, mc2) of uncovered packs of b=1 pictures
    pack_keys_all = Counter()
    cur = {}                           # actor -> (path, b, key, w, h) in this compose
    last = {}                          # actor -> its key in the last compose (for S)
    composes = 0
    for line in composes_in(path, lo, hi):
        f = line.split()
        if not f:
            continue
        if f[0] == 'A':
            k, p, size, w, h = int(f[1]), f[2], int(f[3]), int(f[4]), int(f[5])
            paths[p] += 1
            if p == 'S':
                lk = last.get(k)
                cur[k] = ('S', lk[1] if lk else 0, lk[2] if lk else None, w, h)
                continue
            b = int(f[6])
            key = f[7] if len(f) > 7 else ''
            cur[k] = (p, b, key, w, h)
            if b and key:
                catalog[key] = (w, h)
            if p in 'MUF':
                made_n[(p, b)] += 1
                make_ms[(p, b)] += PIC_MS + w * h * MAKE_MS
                if b and key:
                    uses[key] += 1
        elif f[0] == 'C':
            mc = (int(f[2]), int(f[3]))
            tick = int(f[4])
            composes += 1
        elif f[0] == 'P':
            k, n, cv = int(f[1]), int(f[2]), int(f[3])
            p, b, key, w, h = cur.get(k, ('?', 0, None, 0, 0))
            packs['covered' if cv else 'not covered'] += cv + (n - cv) and n
            packs['covered sprites'] += cv
            unc = n - cv
            if unc:
                why = ('picture as before (colours changed)' if p == 'S' else
                       'picture from the cache' if p == 'H' else 'picture made')
                packs[(why, 'placeless' if b and key else 'placed')] += unc
                if b and key:
                    pack_keys.add((key, mc))
                    pack_keys_all[(key, mc)] += unc
            if k == max(cur):  # the compose's last actor: its keys are the last compose's next time
                last = cur
                cur = {}
    total_packed = sum(v for k, v in packs.items() if isinstance(k, tuple)) + packs['covered sprites']

    def s(ms):
        return f'{ms / 1000:,.0f} s'

    print(f'{composes:,} composes with actors over {ticks:,} ticks')
    print('actor pictures:', ', '.join(f'{p} {n:,}' for p, n in sorted(paths.items())))
    print()
    tm = sum(make_ms.values())
    print(f'pictures made: {sum(made_n.values()):,}, about {s(tm)} of C64 time ({tm / ticks:.0f} ms a tick)')
    for b in (1, 0):
        n = sum(v for (p, bb), v in made_n.items() if bb == b)
        ms = sum(v for (p, bb), v in make_ms.items() if bb == b)
        print(f'  {"placeless (could come from disk)" if b else "placed (masked or clipped)"}: {n:,}, {s(ms)}')
    print()
    px = sum(w * h for w, h in catalog.values())
    spr = sum(sprites(w, h) for w, h in catalog.values())
    print(f'catalog of placeless pictures seen: {len(catalog):,}')
    print(f'  as pixels (one byte each, as pics_make keeps them): {px:,} bytes')
    print(f'  as packed sprites (64 bytes each, one colour pair): {spr * 64:,} bytes ({spr:,} sprites)')
    once = sum(1 for k in catalog if uses[k] <= 1)
    print(f'  made only once or never in the run (cached already): {once:,}')
    print()
    print(f'sprites packed: {total_packed:,}, about {s(total_packed * PACK_MS)} ({total_packed * PACK_MS / ticks:.0f} ms a tick)')
    print(f'  covered by text or a box (must stay at run time): {packs["covered sprites"]:,}')
    for k, v in sorted(((k, v) for k, v in packs.items() if isinstance(k, tuple)), key=lambda x: -x[1]):
        print(f'  {k[0]}, {k[1]}: {v:,}')
    pairs = Counter(mc for _, mc in pack_keys)
    print(f'  placeless (picture, colour pair) combinations packed: {len(pack_keys):,} '
          f'over {len(pairs)} colour pairs; packed sprites {sum(sprites(*catalog[k]) for k, _ in pack_keys) * 64:,} bytes')


if __name__ == '__main__':
    # pclog.py LOG [FIRST LAST]: the whole replay (7100 ticks) or ticks FIRST..LAST
    if len(sys.argv) > 3:
        main(sys.argv[1], int(sys.argv[3]) - int(sys.argv[2]) + 1, int(sys.argv[2]), int(sys.argv[3]))
    else:
        main(sys.argv[1], 7100)
