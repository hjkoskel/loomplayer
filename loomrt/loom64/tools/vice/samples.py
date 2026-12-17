#!/usr/bin/env python3
"""Summarize p3.py --sample's samples (OUTDIR/samples.txt: tick, PC, the bank in the window, the stubs'
banks outermost first): where the C64's time goes, by function (self) and by the stub calls the
time is under (inclusive: each overlay function called through a stub counts once a sample).

  samples.py OUTDIR [FIRST_TICK [LAST_TICK]]

Functions are found from the program's labels (OUTDIR/prog.lbl: resident ones, and each overlay
function's place in the window as ._O_module_function) and each overlay function's bank (OUTDIR/
banks.txt: tools/ovl/ovlsplit.py's), copied there by p3.py when the run began.
GPLv2+."""
import bisect
import collections
import os
import re
import sys

outdir = sys.argv[1]
path = os.path.join(outdir, 'samples.txt')
lo = int(sys.argv[2]) if len(sys.argv) > 2 else 0
hi = int(sys.argv[3]) if len(sys.argv) > 3 else 1 << 30
lbl = [(int(a, 16), n[1:]) for a, n in re.findall(r'^al ([0-9A-F]+) (\S+)', open(os.path.join(outdir, 'prog.lbl')).read(), re.M)]
bank = {}  # overlay function (module_name) -> its bank
for line in open(os.path.join(outdir, 'banks.txt')):
    n, b = line.split()
    bank[n[3:]] = int(b)
stub_at = {}  # stub address -> overlay function
for a, n in lbl:
    if n.startswith('_S_'):
        stub_at[a] = n[3:]
WIN0 = min(a for a, n in lbl if n.startswith('_O_'))
inbank = collections.defaultdict(list)
for a, n in lbl:
    if n.startswith('_O_') and n[3:] in bank:
        inbank[bank[n[3:]]].append((a, n[3:]))
for b in inbank:
    inbank[b].sort()
res = sorted((a, n) for a, n in lbl if a < WIN0 and not n.startswith(('__', '_S_')) and re.match(r'_?[a-z]', n))
resa = [a for a, _ in res]


def where(pc, b):
    if pc >= WIN0:
        fs = inbank.get(b, [])
        i = bisect.bisect_right([a for a, _ in fs], pc) - 1
        return f'{fs[i][1]} (bank {b})' if i >= 0 else f'bank {b} ?'
    i = bisect.bisect_right(resa, pc) - 1
    return res[i][1] if i >= 0 else f'${pc:04x}'


selfc, bankc, chainc, n = collections.Counter(), collections.Counter(), collections.Counter(), 0
helper = collections.Counter()
withh = collections.Counter()  # C functions: their own time and the runtime helpers they called (the stack walked)
helperc = collections.Counter()  # runtime helper time by the C function found under it


def is_c(name):
    return name.startswith('_') or '(bank' in name


def c_caller(deep, cur):
    """the first return address in the stack's top bytes that is in a C function (helpers push bytes
    and call each other: each offset is tried)"""
    bs = bytes.fromhex(deep)
    for k in range(len(bs) - 1):
        r = (bs[k] | bs[k + 1] << 8) - 2
        if r < 0x0800:
            continue
        w = where(r, cur)
        if is_c(w):
            return w
    return None
for line in open(path):
    f = line.split()
    if len(f) < 3 or not lo <= int(f[0]) <= hi:
        continue
    pc, cur = int(f[1], 16), int(f[2])
    chain = [int(x) for x in f[3].split(',')] if len(f) > 3 and f[3] not in ('', '-') else []
    n += 1
    me = where(pc, cur)
    selfc[me] += 1
    if len(f) > 4 and f[4] != '-' and not me.startswith('_') and '(bank' not in me:  # a runtime helper: its caller
        r = int(f[4], 16)
        # (the caller's bank: the window's, unless the stub stack says the helper was called from resident code)
        helper[f'{me} <- {where(r, cur)}'] += 1
    if is_c(me):
        withh[me] += 1
    elif len(f) > 5 and f[5] != '-':
        w = c_caller(f[5], cur)
        if w:
            withh[w] += 1
            helperc[w] += 1
    bankc[cur if pc >= WIN0 else 'resident'] += 1
    for b in set(chain + ([cur] if pc >= WIN0 else [])):
        chainc[b] += 1
if not n:
    sys.exit('no samples')
print(f'{n} samples, ticks {lo}..{hi if hi < 1 << 30 else "end"}')
print('self (the function the PC is in):')
for k, v in selfc.most_common(25):
    print(f'  {100 * v / n:5.1f}%  {k}')
print('runtime helpers by caller (the return address on the 6502 stack; a helper that pushed first is misread):')
for k, v in helper.most_common(15):
    print(f'  {100 * v / n:5.1f}%  {k}')
if withh:
    print('C functions with the runtime helpers they called (the 6502 stack walked to the first C caller):')
    for k, v in withh.most_common(30):
        print(f'  {100 * v / n:5.1f}%  {k}  (helpers {100 * helperc[k] / n:.1f}%)')
names = collections.defaultdict(list)
for f, b in bank.items():
    names[b].append(f)
print('under each bank (the window or a stub call in progress):')
for k, v in chainc.most_common(15):
    print(f'  {100 * v / n:5.1f}%  bank {k}: {" ".join(sorted(names[k])[:6])}{" ..." if len(names[k]) > 6 else ""}')
