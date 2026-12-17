"""loom64: tools/ovl/loadmodel.py CALLSEQ NM BANKS MAP DRIVERS FIRST LAST: src/lib/ovl.s's loads over the PC call sequence, ticks
FIRST..LAST (by _scummLoop entries): bytes by bank, and the calls / returns that load. SHOW=TICK lists that tick's loads in order. Banks: obj/p4/split/stubs.s.banks; the
sequence: make ovlplan-p4's first steps (the PC build has to be the same code). GPLv2+."""
import array, collections, re, sys
seqf, nmf, banksf, mapf, drv, lo, hi = sys.argv[1:8]
lo, hi = int(lo), int(hi)
import os
SHOW = int(os.environ.get('SHOW', '-1'))
drivers = set(drv.split(','))
sym = {}
for l in open(nmf):
    f = l.split()
    if len(f) == 3 and f[1] in 'tT': sym[int(f[0], 16)] = '_' + f[2]
bank = {}
for l in open(banksf):
    n, b = l.split()
    m = re.match(r'_O_[a-z0-9]+_(\w+)$', n); bank['_' + m.group(1)] = int(b)
size = collections.Counter()
for b, s in re.findall(r'^OVLT?(\d+)(?:_\d+)?\s+\S+\s+\S+\s+([0-9A-F]+)', open(mapf).read(), re.M): size[int(b)] += int(s, 16)
raw = array.array('q'); raw.frombytes(open(seqf, 'rb').read())
PC_ONLY = {('_costume_draw', '_getClass'), ('_costume_draw', '_getMaskFromBox')}
cur = 0; ostk = []; fstk = []; ign = 0; tick = 0
loads = collections.Counter(); why = collections.Counter(); calls = collections.Counter()
def load(b, reason):
    global cur
    cur = b
    if lo <= tick <= hi:
        loads[b] += 1; why[(reason, b)] += size[b]
        if tick == SHOW: print(f'   [{b:2}] {size[b]:5}  {reason}')
for v in raw:
    if v == 0:
        if ign: ign -= 1; continue
        f, b, st = fstk.pop()
        if st:
            ostk.pop()
            if ostk and ostk[-1] and ostk[-1] != cur:
                load(ostk[-1], 'return to ' + (fstk[-1][0] if fstk else '?') + ' from ' + f)
        continue
    n = sym.get(v, '?')
    if n == '_cell_encode' and fstk and fstk[-1][0] == '_compose_paint': n = '_cell_encode_p'
    if ign or (fstk and (fstk[-1][0], n) in PC_ONLY): ign += 1; continue
    if n == '_scummLoop': tick += 1
    b = bank.get(n, 0)
    ctx = fstk[-1][1] if fstk else 0
    st = False
    if n in drivers and ctx:
        ostk.append(0); st = True
    elif b and b != ctx:
        ostk.append(b); st = True
        if lo <= tick <= hi: calls[(fstk[-1][0] if fstk else '-', n)] += 1
        if cur != b: load(b, 'call ' + (fstk[-1][0] if fstk else '-') + ' -> ' + n)
    fstk.append((n, b, st))
nt = hi - lo + 1
tot = sum(size[b] * c for b, c in loads.items())
print(f'ticks {lo}-{hi}: {sum(loads.values())} loads, {tot / 1024:.0f} KB, {tot / nt / 1024:.1f} KB a tick, {tot / 985248:.1f} s of DMA')
for b, c in sorted(loads.items(), key=lambda x: -x[1] * size[x[0]])[:15]:
    fs = sorted(n for n, bb in bank.items() if bb == b)
    print(f'  bank {b:2} {size[b]:5} B x {c:5} = {size[b] * c / 1024:6.0f} KB  {" ".join(fs)[:100]}')
print('the loads by cause (KB):')
for (w, b), v in why.most_common(int(__import__('os').environ.get('TOP', '30'))): print(f'  {v / 1024:6.0f}  [{b}] {w}')
