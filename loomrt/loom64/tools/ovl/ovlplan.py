#!/usr/bin/env python3
"""loom64: the input of ovlsearch (LOOM64PORT.md 15): every engine function's cc65 code size (from
ca65 listings of the cc65 output) and the call sequence of a replay on the PC (p3host built with
-finstrument-functions and tools/ovl/callseq.c).

usage: ovlplan.py LISTINGS_DIR CALLSEQ.bin SYMBOLS OUT RESIDENT WINDOW [EVERY [EXTRA]]
  SYMBOLS: `nm` of the instrumented p3host ("address type name").
  EVERY: keep only every EVERY-th tick of the sequence (and what comes before the first): a sample, so
  the search's input stays small when the compose's many calls are in it (phase 4: LOOM64PORT.md 16.4).
  EXTRA: the hand-made placements that override the plan ("bank function", a named bank, or 0 for
  resident): the search keeps those functions where they are, so it plans around them. A numbered bank
  other than 0 would mean one of the plan's own, which the search renumbers: refused.
GPLv2+."""
import array, glob, os, re, struct, sys

lsdir, seqf, symf, out, R, W = sys.argv[1:7]
every = int(sys.argv[7]) if len(sys.argv) > 7 else 1
fixed = {}
if len(sys.argv) > 8:
    for line in open(sys.argv[8]):
        f = line.split()
        if len(f) == 2 and not line.startswith('#') and f[0] != 'copy':  # (copies: tools/ovl/ovlsplit.py)
            if f[0].isdigit() and f[0] != '0':
                sys.exit(f'{sys.argv[8]}: {f[1]} in the plan\'s bank {f[0]}: name the bank instead')
            fixed[f[1]] = '0' if f[0] == 'driver' else f[0]  # (a driver is resident)

# function sizes: a function's CODE bytes between .proc and .endproc
size = {}
for lst in sorted(glob.glob(lsdir + '/*.lst')):
    seg, segpc, cur, start = 'CODE', {}, None, 0
    for line in open(lst, errors='replace'):
        m = re.match(r'^([0-9A-F]{6})r \d+', line)
        if not m:
            continue
        segpc[seg] = int(m.group(1), 16)
        txt = line[24:].split(';')[0].strip()
        s = re.match(r'\.segment\s+"(\w+)"', txt)
        if s:
            seg = s.group(1)
            continue
        p = re.match(r'\.proc\s+(\w+)', txt)
        if p:
            cur, start = p.group(1), segpc.get('CODE', 0)
        elif txt.startswith('.endproc') and cur:
            size[cur] = segpc['CODE'] - start
            cur = None

sym = {}
for line in open(symf):
    f = line.split()
    if len(f) == 3 and f[1] in 'tT':
        sym[int(f[0], 16)] = '_' + f[2]

names = sorted(size)
idx = {n: i for i, n in enumerate(names)}
raw = array.array('Q')
raw.frombytes(open(seqf, 'rb').read())
seq = array.array('i')
calls = [0] * len(names)
tick = idx['_scummLoop']
nt = 0  # ticks begun
skipped = 0
depth = []  # entries of functions not in the engine (none expected) are dropped with their returns
# the PC build's checks: calls the C64 does not make, dropped with all they call (caller, callee)
PC_ONLY = {('_costume_draw', '_getClass'), ('_costume_draw', '_getMaskFromBox')}
stack, ign = [], 0  # the engine functions entered; the depth inside a dropped call
for v in raw:
    if v == 0:
        if ign:
            ign -= 1
            continue
        if depth.pop():
            seq.append(-1)
            stack.pop()
        continue
    n = sym.get(v)
    if ign or (stack and (stack[-1], n) in PC_ONLY):
        ign += 1
        continue
    if n not in idx:
        depth.append(False)
        skipped += 1
        continue
    i = idx[n]
    if i == tick:
        nt += 1
    keep = every == 1 or nt == 0 or (nt - 1) % every == 0
    if not keep:
        depth.append(False)
        continue
    if i == tick:
        seq.append(-2)
    seq.append(i)
    calls[i] += 1
    depth.append(True)
    stack.append(n)
with open(out, 'wb') as f:
    f.write(f'{len(names)} {R} {W}\n'.encode())
    for n in names:
        f.write(f'{size[n]} {calls[idx[n]]} {n} {fixed.get(n, "-")}\n'.encode())
    f.write(seq.tobytes())
print(f'{len(names)} functions, {sum(size.values())} bytes; {len(seq)} events; {skipped} calls outside the engine')
