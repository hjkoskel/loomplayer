#!/usr/bin/env python3
"""loom64 phase 4 check in pieces (LOOM64PORT.md 16.4): the replay's ticks are split into pieces of
about equal cost, and each piece runs in a VICE of its own (p3.py --p4 --from), all at once. A piece
runs the engine alone up to its first tick, then composes from there (gfx_resume, with the compose
state a full run has then: the sprite rotation and the kept shared colours; ROTS, written by p3host
with P4_ROTS) through its last tick. Its trace is compared through its last tick, its VIC-II states
from its first; the states of all pieces are compared with the reference together at the end.

  p4par.py [--jobs N (default: the physical cores)] [--costs LOG] [--engine LOG] [--hours H] [--plan] ROTS REF.vic P4.PRG REPLAY.bin REF.trace LOOM.l64src
           OUTDIR FRAMES loom64-1.d81 ...

--costs LOG: the "frame N (T s)" lines of a full run's p3.py log (the real time it took to each tick)
for the split; without it every tick costs the same. --engine LOG: such lines of a run of the engine alone
(p3.py --p4 --from FRAMES+1 0 ...); without it the engine costs ENGINE s of real time a tick. This run's costs are written to OUTDIR/costs.log for the next. --plan: print the split only. The pieces' own times are written to OUTDIR/pieces.log.
GPLv2+."""
import os
import re
import struct
import subprocess
import sys
import time

EVERY = 10  # the C64 build keeps every 10th tick's state (src/p3/main.c P4_EVERY)
ENGINE = 0.09  # real seconds a tick, the engine alone in warp, without --engine (measured: LOOM64PORT.md 16.4)

args = sys.argv[1:]
plan_only, engine = False, None


def cores():
    """physical cores (a VICE in warp a core: two on one core's threads run at about half speed)"""
    try:
        ids = set(re.findall(r'^physical id\s*:\s*(\d+)\n(?:.*\n)*?core id\s*:\s*(\d+)', open('/proc/cpuinfo').read(), re.M))
        if ids:
            return len(ids)
    except OSError:
        pass
    return max(1, (os.cpu_count() or 2) // 2)


jobs, costs, hours = cores(), None, None
while args and args[0].startswith('--'):
    o = args.pop(0)
    if o == '--jobs':
        jobs = int(args.pop(0))
    elif o == '--costs':
        costs = args.pop(0)
    elif o == '--engine':
        engine = args.pop(0)
    elif o == '--plan':
        plan_only = True
    elif o == '--hours':
        hours = args.pop(0)
    else:
        sys.exit(f'unknown option {o}')
rots, refvic, prg, replay, ref, src, outdir, frames = args[:8]
disks = args[8:]
frames = int(frames)
here = os.path.dirname(os.path.abspath(__file__))
os.makedirs(outdir, exist_ok=True)
rot = open(rots, 'rb').read()


def rotation(f):
    """the compose state before tick f's compose (gfx_resume; ROTS: gfx_resume_state after each tick from tick 1)"""
    return 0xFF000000 if f <= 1 else struct.unpack_from('<I', rot, 4 * (f - 2))[0]


def progress(log, rate):
    """the real time to each tick: from a p3.py log's "frame N (T s)" lines, else rate a tick"""
    cum = [rate * f for f in range(frames + 1)]
    if not log:
        return cum
    pts = [(0, 0.0)] + [(int(a), float(b)) for a, b in re.findall(r'^frame (\d+) \((\d+) s\)', open(log).read(), re.M)]
    if len(pts) < 2:
        return cum
    if pts[-1][0] < frames:  # (beyond the log: its last rate)
        (a0, t0), (a1, t1) = pts[-2], pts[-1]
        pts.append((frames, t1 + (t1 - t0) / max(1, a1 - a0) * (frames - a1)))
    for (a0, t0), (a1, t1) in zip(pts, pts[1:]):
        for f in range(a0 + 1, min(a1, frames) + 1):
            cum[f] = t0 + (t1 - t0) * (f - a0) / max(1, a1 - a0)
    return cum


eng = progress(engine, ENGINE)  # the engine alone (a p3.py --from FRAMES+1 run's log)
cum = progress(costs, 1.0)  # engine and compose (a full run's log)


def compose_cost(a, b):  # ticks a..b, less the engine
    return max(0.0, cum[b] - cum[a - 1] - (eng[b] - eng[a - 1]))


def piece_cost(a, b):
    return eng[b] + compose_cost(a, b)


def split(limit):
    """pieces from the end backwards, each as long as it stays within limit"""
    out, b = [], frames
    while b >= 1:
        a = b
        while a > 1 and piece_cost(a - 1, b) <= limit:
            a -= 1
        if a > 1 and a % 2 == 0:  # (a piece starts at a tick that composes: an odd one, gfx_composes)
            a = a + 1 if a < b else a - 1
        out.append((a, b))
        b = a - 1
    return out[::-1]


lo, hi = piece_cost(1, 1), piece_cost(1, frames)
for _ in range(60):
    mid = (lo + hi) / 2
    if len(split(mid)) <= jobs:
        hi = mid
    else:
        lo = mid
pieces = split(hi)
print(f'{len(pieces)} pieces at once, about {hi:.0f} s each (estimate): ' +
      ', '.join(f'{a}-{b}' for a, b in pieces), flush=True)
if plan_only:
    sys.exit(0)

start = time.time()
procs = []
for i, (a, b) in enumerate(pieces):
    d = os.path.join(outdir, f'piece{i:02d}')
    for f in ('c64.vic', 'ours.trace', 'trace.bin'):
        if os.path.exists(os.path.join(d, f)):
            os.remove(os.path.join(d, f))
    cmd = [sys.executable, os.path.join(here, 'p3.py'), '--p4', '--progress', '20', '--from', str(a), str(rotation(a))]
    if hours:
        cmd += ['--hours', hours]
    cmd += [prg, replay, ref, src, d, str(b)] + disks
    os.makedirs(d, exist_ok=True)
    log = open(os.path.join(d, 'piece.log'), 'w')
    procs.append((i, a, b, d, subprocess.Popen(cmd, stdout=log, stderr=subprocess.STDOUT), log))

bad = 0
plog = open(os.path.join(outdir, 'pieces.log'), 'w')
left = list(procs)
while left:
    time.sleep(5)
    for pr in list(left):
        i, a, b, d, p, log = pr
        if p.poll() is None:
            continue
        left.remove(pr)
        log.close()
        text = open(os.path.join(d, 'piece.log')).read()
        last = [l for l in text.splitlines() if not re.match(r'frame \d+ \(', l)]
        line = f'piece {i} ticks {a}-{b}: exit {p.returncode}, {time.time() - start:.0f} s'
        print(line, flush=True)
        plog.write(line + '\n' + '\n'.join(last) + '\n')
        plog.flush()
        if p.returncode:
            bad += 1
            print('\n'.join(last[-8:]), flush=True)

# the costs this time, for the next split (--costs): each piece's compose time from its progress
# lines (less the engine's, as --engine has it), added up over the ticks, with the engine's
comp = [0.0] * (frames + 1)
for i, a, b, d, p, log in procs:
    pts = [(int(f), float(t)) for f, t in re.findall(r'^frame (\d+) \((\d+) s\)', open(os.path.join(d, 'piece.log')).read(), re.M)]
    pts = [(f, t) for f, t in pts if f >= a - 1 and f <= b]
    for (f0, t0), (f1, t1) in zip(pts, pts[1:]):
        per = max(0.0, (t1 - t0) - (eng[f1] - eng[f0])) / max(1, f1 - f0)
        for f in range(f0 + 1, f1 + 1):
            comp[f] = per
with open(os.path.join(outdir, 'costs.log'), 'w') as out:
    t = 0.0
    for f in range(1, frames + 1):
        t += comp[f]
        if f % 20 == 0 or f == frames:
            out.write(f'frame {f} ({eng[f] + t:.0f} s)\n')

# the pieces' VIC-II states, in tick order, against the reference
allvic = os.path.join(outdir, 'c64.vic')
with open(allvic, 'wb') as out:
    for i, a, b, d, p, log in procs:
        v = os.path.join(d, 'c64.vic')
        if os.path.exists(v):
            out.write(open(v, 'rb').read())
sys.path.insert(0, os.path.join(here, '..', 'p4'))
import viccmp  # (every reference tick through FRAMES must be there, once)
want = [f for f, _ in viccmp.records(refvic) if f <= frames and f % EVERY == 0]
got = [f for f, _ in viccmp.records(allvic)]
if got != want:
    print(f'the pieces have {len(got)} VIC-II states; the reference {len(want)} through tick {frames}')
    bad += 1
r = subprocess.run([sys.executable, os.path.join(here, '..', 'p4', 'viccmp.py'), '--subset', refvic, allvic])
print(f'{len(pieces)} pieces, {bad} failed; real {time.time() - start:.0f} s')
sys.exit(1 if bad or r.returncode else 0)
