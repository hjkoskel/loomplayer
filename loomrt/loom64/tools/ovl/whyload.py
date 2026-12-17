"""loom64: whyload.py CALLSEQ NM BANKS DRIVERS TARGET: a model of src/lib/ovl.s over the PC call sequence; which
calls (caller -> callee) and returns (into function) load bank TARGET GPLv2+."""
import array, collections, re, sys
seqf, nmf, banksf, drivers, target = sys.argv[1], sys.argv[2], sys.argv[3], set(sys.argv[4].split(',')), int(sys.argv[5])
sym = {}
for l in open(nmf):
    f = l.split()
    if len(f) == 3 and f[1] in 'tT': sym[int(f[0], 16)] = '_' + f[2]
bank = {}
for l in open(banksf):
    n, b = l.split()
    m = re.match(r'_O_[a-z0-9]+_(\w+)$', n)
    bank['_' + m.group(1)] = int(b)
raw = array.array('q'); raw.frombytes(open(seqf, 'rb').read())
PC_ONLY = {('_costume_draw', '_getClass'), ('_costume_draw', '_getMaskFromBox')}
cur = 0
ostk = []  # the stub calls active: bank (0 for a driver's)
fstk = []  # (function, its code bank, a stub call?)
ign = 0
why = collections.Counter(); loads = collections.Counter(); byb = collections.Counter()
for v in raw:
    if v == 0:
        if ign: ign -= 1; continue
        f, b, st = fstk.pop()
        if st:
            ostk.pop()
            if ostk and ostk[-1] and ostk[-1] != cur:
                cur = ostk[-1]; byb[cur] += 1
                if cur == target: why['return to ' + (fstk[-1][0] if fstk else '?') + ' from ' + f] += 1
        continue
    n = sym.get(v, '?')
    if ign or (fstk and (fstk[-1][0], n) in PC_ONLY): ign += 1; continue
    b = bank.get(n, 0)
    ctx = fstk[-1][1] if fstk else 0
    st = False
    if n in drivers and ctx:
        ostk.append(0); st = True
    elif b and b != ctx:
        ostk.append(b); st = True
        if cur != b:
            cur = b; byb[b] += 1
            if b == target: why['call ' + (fstk[-1][0] if fstk else '-') + ' -> ' + n] += 1
    fstk.append((n, b if b else ctx if False else b, st))
    # (resident code runs in no bank: its callees' stubs are judged against 0)
print('model loads by bank:', ', '.join(f'{b}: {n}' for b, n in byb.most_common(8)))
for w, n in why.most_common(20): print(f'{n:7}  {w}')
