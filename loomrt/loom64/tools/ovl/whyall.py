#!/usr/bin/env python3
"""loom64: whyall.py CALLSEQ NM BANKS MAP [N]: whyload.py's model of src/lib/ovl.s over the PC call sequence, for
every bank at once and with ovlsplit.py's copies (a "copy" helper called from a bank that has its copy runs
there: no load): the calls and returns that load a bank, weighed by the bytes copied (the bank's size + 60).
GPLv2+."""
import array, collections, re, sys
seqf, nmf, banksf, mapf = sys.argv[1:5]
N = int(sys.argv[5]) if len(sys.argv) > 5 else 40
drivers = {'_processActors', '_scummLoop'}
sym = {}
for l in open(nmf):
    f = l.split()
    if len(f) == 3 and f[1] in 'tT': sym[int(f[0], 16)] = '_' + f[2]
bank, copies = {}, collections.defaultdict(set)
for l in open(banksf):
    n, b = l.split()
    m = re.match(r'_O_[a-z0-9]+_(\w+?)_b(\d+)$', n)
    if m and int(m.group(2)) == int(b):
        copies['_' + m.group(1)].add(int(b)); continue
    m = re.match(r'_O_[a-z0-9]+_(\w+)$', n)
    bank['_' + m.group(1)] = int(b)
size = collections.Counter()
for b, s in re.findall(r'^OVLT?(\d+)(?:_\d+)?\s+\S+\s+\S+\s+([0-9A-F]+)', open(mapf).read(), re.M): size[int(b)] += int(s, 16)
raw = array.array('q'); raw.frombytes(open(seqf, 'rb').read())
PC_ONLY = {('_costume_draw', '_getClass'), ('_costume_draw', '_getMaskFromBox'),
           ('_remapDirection', '_getClass'), ('_remapDirection', '_getBoxFlags')}  # (actor.c: the PC's checks)
cur, ostk, fstk, ign = 0, [], [], 0
why = collections.Counter(); byb = collections.Counter()
for v in raw:
    if v == 0:
        if ign: ign -= 1; continue
        f, b, st = fstk.pop()
        if st:
            ostk.pop()
            if ostk and ostk[-1] and ostk[-1] != cur:
                cur = ostk[-1]; byb[cur] += 1
                why[(cur, 'return to ' + (fstk[-1][0] if fstk else '?') + ' from ' + f)] += 1
        continue
    n = sym.get(v, '?')
    if ign or (fstk and (fstk[-1][0], n) in PC_ONLY): ign += 1; continue
    ctx = fstk[-1][1] if fstk else 0
    b = bank.get(n, 0)
    if b and ctx in copies.get(n, ()): b = ctx
    st = False
    if n in drivers and ctx:
        ostk.append(0); st = True
    elif b and b != ctx:
        ostk.append(b); st = True
        if cur != b:
            cur = b; byb[b] += 1
            why[(b, 'call ' + (fstk[-1][0] if fstk else '-') + ' -> ' + n)] += 1
    fstk.append((n, b, st))
tot = sum(n * (size[b] + 60) for b, n in byb.items())
print(f'model: {sum(byb.values())} loads, {tot / 1e6:.2f} MB')
print('by bank (loads, KB):', ', '.join(f'{b}: {n} {n * (size[b] + 60) / 1e3:.0f}' for b, n in sorted(byb.items(), key=lambda x: -x[1] * (size[x[0]] + 60))[:16]))
for (b, w), n in sorted(why.items(), key=lambda x: -x[1] * (size[x[0][0]] + 60))[:N]:
    print(f'{n * (size[b] + 60) / 1e3:8.0f} KB {n:7} bank {b:2} ({size[b]})  {w}')
