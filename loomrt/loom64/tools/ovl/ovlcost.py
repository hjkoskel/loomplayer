"""loom64: ovlcost.py CALLSEQ NM BANKS MAP OVL_IN MOVES...: the trampoline model (src/lib/ovl.s) over the PC call
sequence: bytes copied, now and with each move "func:bank" (a function to another bank; 0 resident),
its size (cc65's, OVL_IN) moved with it. Drivers: _processActors, _scummLoop. GPLv2+."""
import array, collections, re, sys
seqf, nmf, banksf, mapf, ovlin = sys.argv[1:6]
movesets = sys.argv[6:]
sym = {}
for l in open(nmf):
    f = l.split()
    if len(f) == 3 and f[1] in 'tT': sym[int(f[0], 16)] = '_' + f[2]
bank0 = {}
for l in open(banksf):
    n, b = l.split()
    bank0['_' + re.match(r'_O_[a-z0-9]+_(\w+)$', n).group(1)] = int(b)
size0 = collections.Counter()
for b, s in re.findall(r'^OVLT?(\d+)(?:_\d+)?\s+\S+\s+\S+\s+([0-9A-F]+)', open(mapf).read(), re.M): size0[int(b)] += int(s, 16)
lines = open(ovlin, 'rb').read().split(b'\n')
fsz = {}
for l in lines[1:int(lines[0].split()[0]) + 1]:
    f = l.decode().split(); fsz[f[2]] = int(f[0])
raw = array.array('q'); raw.frombytes(open(seqf, 'rb').read())
ev = []  # (name or None for a return)
ign, stk = 0, []
PC_ONLY = {('_costume_draw', '_getClass'), ('_costume_draw', '_getMaskFromBox')}
for v in raw:
    if v == 0:
        if ign: ign -= 1; continue
        stk.pop(); ev.append(None); continue
    n = sym.get(v, '?')
    if ign or (stk and (stk[-1], n) in PC_ONLY): ign += 1; continue
    stk.append(n); ev.append(n)
drivers = {'_processActors', '_scummLoop'}
def run(bank, size):
    cur, ostk, fstk, total, loads = 0, [], [], 0, 0
    for n in ev:
        if n is None:
            f, b, st = fstk.pop()
            if st:
                ostk.pop()
                if ostk and ostk[-1] and ostk[-1] != cur:
                    cur = ostk[-1]; total += size[cur] + 60; loads += 1
            continue
        b = bank.get(n, 0)
        ctx = fstk[-1][1] if fstk else 0
        st = False
        if n in drivers and ctx:
            ostk.append(0); st = True
        elif b and b != ctx:
            ostk.append(b); st = True
            total += 120
            if cur != b:
                cur = b; total += size[b] + 60; loads += 1
        fstk.append((n, b, st))
    return total, loads
base, bl = run(bank0, size0)
print(f'now: {base / 1e6:.2f} MB-equivalent, {bl} loads')
for ms in movesets:
    bank, size = dict(bank0), collections.Counter(size0)
    for m in ms.split(','):
        f, b = m.split(':'); b = int(b)
        ob = bank.get(f, 0)
        if ob: size[ob] -= fsz[f]
        if b: size[b] += fsz[f]
        bank[f] = b
    over = [k for k in set(bank.values()) if k and size[k] > 2816]
    t, l = run(bank, size)
    print(f'{ms}: {t / 1e6:.2f} ({100 * (t - base) / base:+.2f}%), {l} loads' + (f'  OVER {over}' if over else ''))
