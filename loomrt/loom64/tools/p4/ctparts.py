#!/usr/bin/env python3
"""loom64: the timed build's (-DCTIME) parts over a stretch: tools/vice/p3.py's run log with
PEEK_AT=T PEEK=_cte:224,_cteL:224 (the counters at the stretch's start, PEEK0, and its end, PEEK): each
part's C64 seconds (cte: cycles; cteL: of them, loading). GPLv2+.   ctparts.py RUN.log"""
import sys
NAMES = {
    0: 'loop: begin', 1: 'loop: input', 2: 'loop: scripts', 3: 'loop: 3', 4: 'loop: 4', 5: 'loop: 5',
    6: 'loop: 6', 7: 'loop: 7', 8: 'loop: 8', 9: 'loop: end', 10: 'actors 10', 11: 'actors 11',
    12: 'actor draw 12', 13: 'actors 13', 14: 'actors 14', 15: 'costume load 15', 16: 'costume 16',
    17: 'costume 17', 18: 'costume 18', 19: 'render 19', 20: 'render 20', 21: 'render 21',
    22: 'gfx actor 22', 23: 'gfx actor 23', 24: 'compose 24', 25: 'compose 25',
    26: 'paint_band rects', 27: 'text marks_resolve', 28: 'text layout', 29: 'paint_band glyphs',
    30: 'bitmap: text_prepare', 31: 'bitmap: row fetch', 32: 'bitmap: layout_text', 33: 'bitmap: paint_band',
    34: 'bitmap: bm_gather', 35: 'bitmap: cc_find', 36: 'bitmap: decode/merge/encode', 37: 'bitmap: rows same',
    38: 'ab_setup clear', 39: 'ab_setup colours/rows', 40: 'sprites: ap_key+hash', 41: 'sprites: key search',
    42: 'sprites: reuse copy', 43: 'sprites: key store', 44: 'sprites: pc_make', 45: 'sprites: records',
    46: 'ab_setup rest', 48: 'slices 48', 49: 'slices 49', 50: 'slices 50', 51: 'actor_band whole cel',
    52: 'slices 52', 53: 'actor_band cel read', 54: 'actor_band entry', 55: 'actor_band slice cols'}
L = open(sys.argv[1]).read().split('\n')


def get(prefix, name):
    for l in L:
        if l.startswith(prefix + ' ') and (' ' + name + ' ') in l:
            v = l.split(' ' + name + ' ')[1].split()
            b = [int(x, 16) for x in v[:224]]
            return [b[4 * i] | b[4 * i + 1] << 8 | b[4 * i + 2] << 16 | b[4 * i + 3] << 24 for i in range(56)]


a, z = get('PEEK0', '_cte'), get('PEEK', '_cte')
al, zl = get('PEEK0', '_cteL'), get('PEEK', '_cteL')
d = [(z[i] - a[i]) & 0xFFFFFFFF for i in range(56)]
dl = [(zl[i] - al[i]) & 0xFFFFFFFF for i in range(56)] if al and zl else [0] * 56
C = 985248
print(f'engine (0-29 but 26-29): {sum(d[i] for i in range(30) if i < 26) / C:7.1f} s; compose (26-55): '
      f'{sum(d[i] for i in range(26, 56)) / C:7.1f} s')
for i in sorted(range(56), key=lambda i: -d[i]):
    if d[i]:
        print(f'{i:3} {NAMES.get(i, "?"):28} {d[i] / C:7.1f} s' + (f'  (loading {dl[i] / C:.1f})' if dl[i] else ''))
