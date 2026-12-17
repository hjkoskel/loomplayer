#!/usr/bin/env python3
"""loom64 memory planning: how much heap the game needs, frame by frame, from loomrt runs.
  memplan.py SIZES TRACE [CELUSE] [--heap KB,KB...]
SIZES: mkdisks -sizes (lines: type id unpacked stored; type 0: costume offset bytes of a cel).
TRACE: loomrun --trace of a whole playthrough; CELUSE: loomrun --celuse of the same run.

Per frame the live set is: the current room's logic (unpacked), its background (kept packed), its
objects (kept packed), the global scripts in running slots (unpacked), and the costumes of the actors
visible in the room. Costumes are counted two ways:
  - whole: every visible actor's costume unpacked;
  - cached (with CELUSE): each costume's structure (tables, cel headers) plus a cache of the cels drawn
    in the last W frames, for several W; a cel drawn again after more than W frames is a reload.
Sounds are not in the trace; the largest sound is reported on its own. GPLv2+."""
import sys
from collections import Counter, deque

RLOG, RBG, ROBJ, COST, SCRP, SND = 1, 2, 3, 4, 5, 6
FPS = 10  # a playthrough frame is a game tick: 6 jiffies, 0.1 s
WINDOWS = (1, 10, 50)  # frames: this frame only, 1 and 5 seconds

args = [a for a in sys.argv[1:] if not a.startswith('--')]
heaps = []
for a in sys.argv[1:]:
    if a.startswith('--heap='):
        heaps = [int(x) * 1024 for x in a[7:].split(',')]

sizes, cel = {}, {}
for line in open(args[0]):
    t, i, u, s = map(int, line.split())
    if t == 0:
        cel[(i, u)] = s
    else:
        sizes[(t, i)] = (u, s)
structure = {}
for (t, i), (u, s) in sizes.items():
    if t == COST:
        structure[i] = u - sum(b for (c, o), b in cel.items() if c == i)


def u(t, i):
    return sizes.get((t, i), (0, 0))[0]


def s(t, i):
    return sizes.get((t, i), (0, 0))[1]


draws = {}  # frame -> [(costume, offset)]
if len(args) > 2:
    for line in open(args[2]):
        f, c, o = map(int, line.split())
        draws.setdefault(f, []).append((c, o))

room, frame = 0, 0
actors, slots, sounds = {}, {}, {}
rows = []  # per frame: base (room + scripts), whole costumes, structures, visible costumes
windows = {w: {'q': deque(), 'last': {}, 'bytes': 0, 'loads': 0, 'sizes': []} for w in WINDOWS}


def fields(words):
    d = {}
    for w in words:
        if '=' in w:
            k, v = w.split('=', 1)
            d[k] = int(v)
    return d


def account():
    costs = {a['cost'] for a in actors.values() if a.get('room') == room and a.get('vis') and a.get('cost')}
    scripts = {sl['num'] for sl in slots.values() if sl.get('st') and sl.get('where') == 2 and sl.get('num')}
    base = u(RLOG, room) + s(RBG, room) + s(ROBJ, room) + sum(u(SCRP, n) for n in scripts)
    resident = u(RLOG, room) + sum(u(SCRP, n) for n in scripts) + sum(u(SND, n) for n, on in sounds.items() if on)
    rows.append((frame, room, base, sum(u(COST, c) for c in costs), sum(structure.get(c, 0) for c in costs), resident))
    # cel caches: cels drawn this frame enter (or refresh); cels older than W frames leave
    for w, st in windows.items():
        for k in draws.get(frame, ()):
            last = st['last'].get(k)
            if last is None:
                st['bytes'] += cel.get(k, 0)
                st['loads'] += 1
            st['last'][k] = frame
            st['q'].append((frame, k))
        while st['q'] and st['q'][0][0] <= frame - w:
            f0, k = st['q'].popleft()
            if st['last'].get(k) == f0:
                del st['last'][k]
                st['bytes'] -= cel.get(k, 0)
        st['sizes'].append(st['bytes'])


for line in open(args[1]):
    w = line.split()
    if not w:
        continue
    if w[0] == 'F':
        if frame:
            account()
        frame = int(w[1])
        room = fields(w[2:]).get('room', room)
    elif w[0] == 'A':
        actors.setdefault(int(w[1]), {}).update(fields(w[2:]))
    elif w[0] == 'S':
        slots.setdefault(int(w[1]), {}).update(fields(w[2:]))
    elif w[0] == 'N':
        sounds[int(w[1])] = int(w[2])
account()

n = len(rows)


def report(name, totals):
    v = sorted(totals)
    i = max(range(n), key=lambda k: totals[k])
    print(f'{name:34s} median {v[n // 2] / 1024:5.1f} KB  99% {v[n * 99 // 100] / 1024:5.1f}  '
          f'99.9% {v[n * 999 // 1000] / 1024:5.1f}  max {v[-1] / 1024:5.1f} (frame {rows[i][0]}, room {rows[i][1]})')
    for h in heaps:
        over = sum(1 for t in totals if t > h)
        print(f'{"":34s} heap {h // 1024} KB: {over} frames ({100 * over / n:.2f}%) over')


print(f'{n} frames. Room data and scripts alone:')
report('room + scripts', [r[2] for r in rows])
report('+ whole costumes', [r[2] + r[3] for r in rows])
if draws:
    for w, st in windows.items():
        secs = w / FPS
        report(f'+ structures + cels of last {secs:g} s', [r[2] + r[4] + st['sizes'][k] for k, r in enumerate(rows)])
        print(f'{"":34s} cel loads: {st["loads"]} ({st["loads"] / (n / FPS / 60):.1f} a minute)')
if draws:
    print('Streamed model: background and object images read from disk when drawn (not kept);')
    print('resident = room logic + running scripts + playing sounds + costume structures + cel cache:')
    for w, st in windows.items():
        report(f'resident, cels of last {w / FPS:g} s', [r[5] + r[4] + st['sizes'][k] for k, r in enumerate(rows)])
big = max((u(SND, i), i) for (t, i) in sizes if t == SND)
print(f'largest sound: {big[0]} bytes (sound {big[1]}); largest costume structure: '
      f'{max(structure.values())} bytes (costume {max(structure, key=structure.get)})')
