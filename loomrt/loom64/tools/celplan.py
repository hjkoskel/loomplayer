#!/usr/bin/env python3
"""loom64: which costume cels make the game wait for the disk (LOOM64PORT.md 13.1).
  celplan.py SIZES TRACE CELUSE [--heap=KB] [--policy=lru|mru] [--sector-ms=MS,MS] [--spare-ms=MS] [--top=N]
             [--preload] [--paged=L64SRC]
SIZES: mkdisks -sizes; TRACE: loomrun --trace; CELUSE: loomrun --celuse of the same playthrough.

Model, per game tick (0.1 s):
  - resident: the room's logic, running global scripts, playing sounds and the tables of the
    costumes on screen (as memplan.py); the rest of the heap (--heap, default 22 KB) caches cels;
  - the cels drawn in a tick must be in memory: a cel not cached is read from disk (one sector
    read each, --sector-ms for each loader speed) and the least recently used cels are dropped;
  - a tick has --spare-ms (default 50) for loading; loading beyond that makes the tick longer: the
    game waits. That wait is what the report charges to each costume, room and cel.
  --preload: at room entry the room's cels (those the playthrough draws there, in first-use order)
    are read with the room, as far as the cache holds them; those reads are not counted as waits;
  --paged=L64SRC: scripts are paged: of the room's logic only the header, boxes and object headers
    stay (32 bytes an object), and each running script keeps 512 bytes (2 pages) instead of all of
    it (global, local, entry/exit and verb scripts alike).
GPLv2+."""
import sys
from collections import OrderedDict, defaultdict

RLOG, RBG, ROBJ, COST, SCRP, SND = 1, 2, 3, 4, 5, 6
FPS = 10

args = [a for a in sys.argv[1:] if not a.startswith('--')]
opt = dict(a[2:].split('=', 1) for a in sys.argv[1:] if a.startswith('--') and '=' in a)
heap = int(opt.get('heap', 22)) * 1024
sector_ms = [float(x) for x in opt.get('sector-ms', '85,35').split(',')]
spare_ms = float(opt.get('spare-ms', 50))
top = int(opt.get('top', 15))
preload = 'preload' in [a[2:] for a in sys.argv[1:]]
paged = opt.get('paged')
policy = opt.get('policy', 'lru')  # lru: drop the least recently used; mru: the most recently used cel not
                                   # drawn this tick (tried: 4-6 times as many reads; lru stays)

sizes, cel = {}, {}
for line in open(args[0]):
    t, i, u, s = map(int, line.split())
    if t == 0:
        cel[(i, u)] = s
    else:
        sizes[(t, i)] = (u, s)
structure = defaultdict(int)
for (t, i), (u, s) in sizes.items():
    if t == COST:
        structure[i] = u - sum(b for (c, o), b in cel.items() if c == i)


def u(t, i):
    return sizes.get((t, i), (0, 0))[0]


# --paged: the part of each room's logic that stays (header, boxes, object headers)
logic_kept = {}
if paged:
    import struct
    d = open(paged, 'rb').read()
    o = 12
    while d[o:o + 4] != b'END\x00':
        n = struct.unpack_from('<I', d, o + 4)[0]
        data = d[o + 8:o + 8 + n]
        if d[o:o + 4] == b'RLOG':
            r, p = struct.unpack_from('<H', data, 0)[0], data[6:]
            nobj, nsnd, nscr = p[20], p[23], p[24]
            q = 29 + 4 * nobj + nsnd + nscr
            while q < len(p) and p[q]:
                q += 3
            boxes = max(0, struct.unpack_from('<H', p, 0x0A)[0] - struct.unpack_from('<H', p, 0x15)[0])
            logic_kept[r] = min(len(p), q + 1 + boxes + 32 * nobj)
        o += 8 + n


draws = defaultdict(list)
for line in open(args[2]):
    f, c, o = map(int, line.split())
    draws[f].append((c, o))


def fields(words):
    return {k: int(v) for k, v in (w.split('=', 1) for w in words if '=' in w)}


# per tick: room and resident bytes
ticks = []
room, frame = 0, 0
actors, slots, sounds = {}, {}, {}


def account():
    costs = {a['cost'] for a in actors.values() if a.get('room') == room and a.get('vis') and a.get('cost')}
    scripts = {sl['num'] for sl in slots.values() if sl.get('st') and sl.get('where') == 2 and sl.get('num')}
    if paged:
        running = sum(1 for sl in slots.values() if sl.get('st'))
        res = logic_kept.get(room, u(RLOG, room)) + 512 * running
    else:
        res = u(RLOG, room) + sum(u(SCRP, n) for n in scripts)
    res += sum(u(SND, n) for n, on in sounds.items() if on) + sum(structure[c] for c in costs)
    ticks.append((frame, room, res))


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

# each room's cels in first-use order (for --preload)
roomcels = defaultdict(list)
seen = set()
for f, r, res in ticks:
    for k in draws.get(f, []):
        if (r, k) not in seen:
            seen.add((r, k))
            roomcels[r].append(k)

# the cache, tick by tick: misses per tick
cache = OrderedDict()
used = 0
miss = []  # per tick: list of cels read
entry_reads = 0
last = None
for f, r, res in ticks:
    cap = max(heap - res, 0)
    now = draws.get(f, [])
    if preload and r != last:
        for k in roomcels[r]:
            if k in cache:
                continue
            if used + cel.get(k, 0) > cap:
                break
            cache[k] = cel.get(k, 0)
            used += cache[k]
            entry_reads += 1
    last = r
    got = []
    for k in now:
        if k in cache:
            cache.move_to_end(k)
        else:
            cache[k] = cel.get(k, 0)
            used += cache[k]
            got.append(k)
    pinned = set(now)
    for k in (list(cache) if policy == 'lru' else list(reversed(cache))):
        if used <= cap:
            break
        if k in pinned:
            continue
        used -= cache.pop(k)
    miss.append(got)

total_s = len(ticks) / FPS
print(f'{len(ticks)} ticks ({total_s / 60:.0f} min of play), heap {heap // 1024} KB, {spare_ms:g} ms a tick for loading')
print(f'cel reads during play: {sum(len(m) for m in miss)} ({sum(len(m) for m in miss) / (total_s / 60):.0f} a minute)'
      + (f'; read at room entry: {entry_reads}' if preload else ''))


def mmss(f):
    s = f / FPS
    return f'{int(s // 60)}:{int(s % 60):02d}'


for ms in sector_ms:
    wait = [max(0.0, len(m) * ms - spare_ms) / 1000 for m in miss]
    by_cost, by_room, by_cel, by_scene = defaultdict(float), defaultdict(float), defaultdict(float), defaultdict(float)
    reads_cost = defaultdict(int)
    first = {}
    for (f, r, res), m, wt in zip(ticks, miss, wait):
        for k in m:
            reads_cost[k[0]] += 1
        if not wt:
            continue
        share = wt / len(m)
        for k in m:
            by_cost[k[0]] += share
            by_cel[k] += share
            by_scene[(r, k[0])] += share
            first.setdefault((r, k[0]), f)
        by_room[r] += wt
    tot = sum(wait)
    slow = sum(1 for x in wait if x)
    print(f'\n== {ms:g} ms a sector read ({254 / ms:.1f} KB/s): the game waits {tot:.0f} s in all '
          f'({100 * tot / total_s:.1f}% longer), in {slow} ticks')
    print('costumes that make it wait (s waited, cels read in the whole game):')
    for c, x in sorted(by_cost.items(), key=lambda kv: -kv[1])[:top]:
        n = sum(1 for k in cel if k[0] == c)
        print(f'  costume {c:3d}: {x:6.1f} s  ({reads_cost[c]} reads; {n} cels, {sum(cel[k] for k in cel if k[0] == c)} bytes)')
    print('rooms (s waited):', ', '.join(f'{r}: {x:.0f}' for r, x in sorted(by_room.items(), key=lambda kv: -kv[1])[:top]))
    print('scenes (room, costume: s waited, first at play time):')
    for (r, c), x in sorted(by_scene.items(), key=lambda kv: -kv[1])[:top]:
        print(f'  room {r:2d} costume {c:3d}: {x:6.1f} s  (first at {mmss(first[(r, c)])}, tick {first[(r, c)]})')
    print('cels (s waited):', ', '.join(f'{c}@{o}: {x:.1f}' for (c, o), x in sorted(by_cel.items(), key=lambda kv: -kv[1])[:top]))
