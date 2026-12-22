#!/usr/bin/env python3
"""loom64: splits cc65's assembly output into resident code and REU overlay banks (LOOM64PORT.md 15).

usage: ovlsplit.py PLAN CFG_IN CFG_OUT STUBS_OUT OUTDIR WINDOW_START WINDOW_SIZE REU_BASE MODULE.s ...

PLAN: lines "bank name" (ovlsearch's output; bank 0 = resident), several files separated by commas;
a bank may be a name instead (a hand-made plan's), which gets a number after the numbered banks. A
function not in the plan stays resident. The bank "driver" is resident too, for code that calls into
banks many times (the main loop): banked code calls it through a stub "jsr ovl_call0" and its address,
so the calls it makes return to it without loading its caller's bank again; that is loaded once, when
it returns. Each module is written to OUTDIR with:
  - a function of bank k: its code in segment OVLk, its name _O_<module>_<name>, exported;
  - a call of an overlay function (jsr, jmp, a branch, labelled or not): direct (the _O_ name) from
    code of the same bank, else through the function's stub (made only for functions that something
    here calls from another bank or takes the address of: code the split does not see calls an
    exported one by its name, which only a stub has, so a missing stub fails the link); its address
    taken anywhere (a pointer, called later from whatever bank is in) is always the stub's (its own
    name for an exported function; _S_<module>_<name> for a static one). Data (tables of function
    addresses such as the opcode table) is resident, so it always takes the stub.
A line "copy name" (a small helper many banks call): the function stays in its bank, and each other bank
whose code calls it gets a copy of it, _O_<module>_<name>_b<k>, which that bank's calls go to directly
(no bank copied in, nor the caller's again after it). The copy's read-only data goes into its bank with
it; a function with writable data (its own static variables) cannot be copied. The copies' own calls are
made from their bank, so a copied helper's copied callees are copied there too.
STUBS_OUT: the stubs ("jsr ovl_call", the bank, the offset of the function's address in the table at
the start of the bank) and the bank table ovl_reu/ovl_len that
src/lib/ovl.s loads banks with: from REU_BASE (64 KB aligned), as many banks to each 64 KB of the REU
as fit, the rest of it padding, as no REU transfer may cross a 64 KB boundary (src/lib/reu.c).
CFG_OUT: CFG_IN with its "#OVL-MEMORY" and "#OVL-SEGMENTS" lines replaced by one memory area per
bank (all run at WINDOW_START, filled to WINDOW_SIZE, one after another in the file %O.ovl, with the
padding between, which is the REU image of the overlays).
GPLv2+."""
import os
import re
import sys

plan_f, cfg_in, cfg_out, stubs_out, outdir = sys.argv[1:6]
win_start, win_size, reu_base = (int(x, 0) for x in sys.argv[6:9])
sources = sys.argv[9:]

plan, labels, copy = {}, {}, set()
for path in plan_f.split(','):
    for line in open(path):
        f = line.split()
        if len(f) == 2 and not line.startswith('#'):
            if f[0] == 'copy':
                copy.add(f[1])
                continue
            plan[f[1]] = int(f[0]) if f[0].isdigit() else f[0]
drivers = {f for f, b in plan.items() if b == 'driver'}
for f in drivers:
    plan[f] = 0
# named banks (a hand-made plan's) follow the numbered ones
top = max([b for b in plan.values() if isinstance(b, int)] + [0])
for name in plan:
    b = plan[name]
    if not isinstance(b, int):
        if b not in labels:
            top += 1
            labels[b] = top
        plan[name] = labels[b]

SYM = re.compile(r'\b_\w+\b')
mods = {}  # module -> {'lines', 'procs': {name: bank}, 'exports': set}
for path in sources:
    m = os.path.basename(path)[:-2]
    lines = open(path).read().split('\n')
    procs, exports = {}, set()
    for line in lines:
        p = re.match(r'^\.proc\s+(_\w+):', line)
        if p:
            procs[p.group(1)] = plan.get(p.group(1), 0)
        e = re.match(r'^\s*\.export\s+(_\w+)', line)
        if e:
            exports.add(e.group(1))
    mods[m] = {'lines': lines, 'procs': procs, 'exports': exports}

# the banks that have functions, numbered from 1 in order (a later plan can take every function
# out of an earlier one's bank)
used = sorted({b for d in mods.values() for b in d['procs'].values() if b})
renum = {b: k + 1 for k, b in enumerate(used)}
for d in mods.values():
    for f in d['procs']:
        d['procs'][f] = renum.get(d['procs'][f], 0)

# exported functions by name; statics stay per module
glob = {}
for m, d in mods.items():
    for f, b in d['procs'].items():
        if f in d['exports']:
            glob[f] = (m, b)

def impl(m, f):
    return f'_O_{m}_{f[1:]}'

def stub(m, f, exported):
    return f if exported else f'_S_{m}_{f[1:]}'

CALL = re.compile(r'^(\w+:)?\s*(jsr|jmp|b[a-z]{2})\s')


def resolve(m, sym):
    """the function sym names in module m's code: (its module, its bank), or None"""
    if sym in mods[m]['procs']:
        return m, mods[m]['procs'][sym]
    return glob.get(sym)


def body(m, f):
    """function f's lines in module m, from its .proc line to its .endproc"""
    lines = mods[m]['lines']
    i = next(i for i, l in enumerate(lines) if re.match(r'^\.proc\s+' + f + r':', l))
    j = next(j for j in range(i, len(lines)) if lines[j].startswith('.endproc'))
    return lines[i:j + 1]


# the copies: (module, function) -> the banks that get one; its callers' banks, then those of the copies'
# own calls (until none is added)
copies = {}


def calls_from(m, lines, ctx):
    for line in lines:
        if line.lstrip().startswith(';') or not CALL.match(line):
            continue
        for sym in SYM.findall(line):
            r = resolve(m, sym)
            if r and sym in copy and r[1] and ctx and r[1] != ctx:
                yield (r[0], sym)


for m, d in mods.items():
    ctx = 0
    for line in d['lines']:
        p = re.match(r'^\.proc\s+(_\w+):', line)
        if p:
            ctx = d['procs'][p.group(1)]
        elif line.startswith('.endproc'):
            ctx = 0
        else:
            for k in calls_from(m, [line], ctx):
                copies.setdefault(k, set()).add(ctx)
added = True
while added:
    added = False
    for (m, f), banks in list(copies.items()):
        for b in list(banks):
            for k in calls_from(m, body(m, f), b):
                if b not in copies.setdefault(k, set()):
                    copies[k].add(b)
                    added = True
for (m, f) in copies:
    for line in body(m, f):
        if re.match(r'^\.segment\s+"(BSS|DATA|ZEROPAGE|INIT)"', line):
            sys.exit(f'{f}: has writable data, cannot be copied')


def copy_name(m, f, b):
    return f'_O_{m}_{f[1:]}_b{b}'


stubs = {}  # stub name -> (bank, impl name)
stubs0 = set()  # the drivers called from banked code
for m, d in mods.items():
    procs, exports = d['procs'], d['exports']
    # (an exported overlay function gets a stub when code here calls it from elsewhere: code the split
    # does not see would call it by name, which only the stub has, and fails to link)

    def target(sym, ctx, call):
        """what a reference to sym from code of bank ctx becomes"""
        if sym in procs:
            b, exported = procs[sym], sym in exports
            owner = m
        elif sym in glob:
            owner, b = glob[sym]
            exported = True
        else:
            return sym
        if not b and sym in drivers and ctx and call:
            if not exported:
                sys.exit(f'{sym}: a driver must be exported')
            stubs0.add(sym)
            return '_R' + sym
        if not b:
            return sym
        if b == ctx and call:
            return impl(owner, sym)
        if call and ctx and ctx in copies.get((owner, sym), ()):
            return copy_name(owner, sym, ctx)
        s = stub(owner, sym, exported)
        stubs[s] = (b, impl(owner, sym))
        return s

    out, ctx, cur, left = [], 0, None, None
    for line in d['lines']:
        p = re.match(r'^\.proc\s+(_\w+):(.*)$', line)
        if p:
            cur = p.group(1)
            ctx = procs[cur]
            if ctx:
                # (the label is in the segment current at .proc: cc65 switches inside it)
                out.append(f'.segment\t"OVL{ctx}"')
                line = f'.proc\t{impl(m, cur)}:{p.group(2)}'
            elif left:  # (src/engine/*.s: cc65 names the segment before each function)
                sys.exit(f'{m}: {cur} is resident, but would be in the bank of {left} before it: .segment "CODE" needed')
            out.append(line)
            continue
        if re.match(r'^\s*\.segment\s', line):
            left = None
        if line.startswith('.endproc'):
            left = cur if ctx else left
            cur, ctx = None, 0
            out.append(line)
            continue
        e = re.match(r'^\s*\.(export|import)\s+(_\w+)\s*$', line)
        if e:
            sym = e.group(2)
            if e.group(1) == 'export' and procs.get(sym):
                line = f'\t.export\t\t{impl(m, sym)}'
            elif e.group(1) == 'import' and glob.get(sym, (None, 0))[1]:
                continue  # .autoimport finds whichever name the code now uses
            out.append(line)
            continue
        if ctx and re.match(r'^\.segment\s+"CODE"', line):
            out.append(f'.segment\t"OVL{ctx}"')
            continue
        if line.lstrip().startswith(';'):
            out.append(line)
            continue
        call = re.match(r'^(\w+:)?\s*(jsr|jmp|b[a-z]{2})\s', line) is not None
        out.append(SYM.sub(lambda mo: target(mo.group(0), ctx, call), line))
    # the copies of this module's functions, each in its bank (its read-only data with it)
    for (cm, f), banks in sorted(copies.items()):
        if cm != m:
            continue
        for b in sorted(banks):
            for line in body(m, f):
                if line.startswith('.proc'):
                    out.append(f'.segment\t"OVL{b}"')
                    out.append(re.sub(r'^\.proc\s+_\w+:', f'.proc\t{copy_name(m, f, b)}:', line))
                elif re.match(r'^\.segment\s+"(CODE|RODATA)"', line):
                    out.append(f'.segment\t"OVL{b}"')
                elif line.lstrip().startswith(';') or line.startswith('.endproc'):
                    out.append(line)
                else:
                    call = CALL.match(line) is not None
                    out.append(SYM.sub(lambda mo: target(mo.group(0), b, call), line))
    # static overlay functions are exported under their _O_ name too (stubs and same-bank callers)
    extra = [f'\t.export\t\t{impl(m, f)}' for f, b in procs.items() if b and f not in exports]
    extra += [f'\t.export\t\t{copy_name(m, f, b)}' for (cm, f), bs in sorted(copies.items()) if cm == m for b in sorted(bs)]
    i = next(i for i, l in enumerate(out) if l.startswith('\t.macpack') or l.startswith('\t.export'))
    out[i:i] = extra
    with open(os.path.join(outdir, m + '.s'), 'w') as f:
        f.write('\n'.join(out))

nbanks = max([b for d in mods.values() for b in d['procs'].values()] + [0])
assert reu_base & 0xffff == 0, 'the overlays start at a 64 KB boundary'
assert win_size & 0xff == 0 and win_size < 0x1000, 'src/lib/ovl.s: a bank at a page, its length / 16 in a byte'
per64k = 0x10000 // win_size  # banks in each 64 KB
pad = 0x10000 - per64k * win_size
# the limits: the test builds count each bank's loads in arrays of 96, banks 1-96 (src/lib/ovl.s OVL_COUNT), and the
# banks are in the REU's 256 KB from REU_BASE (src/p3/main.c)
assert nbanks <= 96, f'{nbanks} banks: src/lib/ovl.s counts loads for 96'
assert nbanks <= 4 * per64k, f'{nbanks} banks: the REU has room for {4 * per64k}'


def bank_addr(k):
    """bank k's address in the REU"""
    return reu_base + (k - 1) // per64k * 0x10000 + (k - 1) % per64k * win_size


# every overlay function's bank (its window name, then the bank: tools/vice/samples.py)
with open(stubs_out + '.banks', 'w') as f:
    for m, d in sorted(mods.items()):
        for fn, b in sorted(d['procs'].items()):
            if b:
                f.write(f'{impl(m, fn)} {b}\n')
            for c in sorted(copies.get((m, fn), ())):
                f.write(f'{copy_name(m, fn, c)} {c}\n')
with open(stubs_out, 'w') as f:
    f.write('; loom64: overlay stubs and the bank table, generated by tools/ovl/ovlsplit.py. GPLv2+.\n')
    f.write('\t.import\tovl_call, ovl_call0\n\t.export\tovl_reu_mid, ovl_reu_hi, ovl_len_lo, ovl_len_hi, ovl_len_16\n')
    for s in sorted(stubs0):
        f.write(f'\t.export\t_R{s}\n\t.import\t{s}\n')
    f.write(f'\t.export\tovl_banks\n\tovl_banks = {nbanks}\n')
    for s in sorted(stubs):
        b, t = stubs[s]
        f.write(f'\t.export\t{s}\n\t.import\t{t}\n')
    # each bank starts with the addresses of its functions that stubs call; a stub names the bank and
    # the entry's offset in that table
    entries = {}
    for s in sorted(stubs):
        b, t = stubs[s]
        entries.setdefault(b, []).append(t)
    for b in sorted(entries):
        if len(entries[b]) > 128:
            sys.exit(f'bank {b}: {len(entries[b])} entry points (a stub addresses 128)')
        f.write(f'\n.segment\t"OVLT{b}"\n')
        for t in entries[b]:
            f.write(f'\t.addr\t{t}\n')
    f.write('\n.segment\t"CODE"\n')
    for s in sorted(stubs0):
        f.write(f'_R{s}:\tjsr\tovl_call0\n\t.addr\t{s}\n')
    for s in sorted(stubs):
        b, t = stubs[s]
        f.write(f'{s}:\tjsr\tovl_call\n\t.byte\t{b}, {2 * entries[b].index(t)}\n')
    f.write('\n.segment\t"RODATA"\n')
    # index 0 unused (bank 0 is resident)
    addrs = [0] + [bank_addr(k) for k in range(1, nbanks + 1)]
    f.write('ovl_reu_mid:\t.byte\t' + ', '.join(f'${a >> 8 & 0xff:02x}' for a in addrs) + '\n')
    f.write('ovl_reu_hi:\t.byte\t' + ', '.join(f'${a >> 16 & 0xff:02x}' for a in addrs) + '\n')
    for k in range(1, nbanks + 1):
        f.write(f'\t.import\t__OVL{k}_SIZE__, __OVL{k}_RUN__\n')
    # (a bank's length: its entry table and its code)
    ln = lambda k: f'(__OVL{k}_RUN__ + __OVL{k}_SIZE__ - ${win_start:04X})'
    f.write('ovl_len_lo:\t.byte\t0' + ''.join(f', <{ln(k)}' for k in range(1, nbanks + 1)) + '\n')
    f.write('ovl_len_hi:\t.byte\t0' + ''.join(f', >{ln(k)}' for k in range(1, nbanks + 1)) + '\n')
    # (and in 16 bytes, rounded up: what a call to it spoils of its caller's bank)
    f.write('ovl_len_16:\t.byte\t0' + ''.join(f', <(({ln(k)} + 15) / 16)' for k in range(1, nbanks + 1)) + '\n')

cfg = open(cfg_in).read()
memory = ''.join(f'    OVLM{k}: file = "%O.ovl", start = ${win_start:04X}, size = ${win_size:04X}, fill = yes;\n' +
                 (f'    OVLPAD{k}: file = "%O.ovl", start = $0000, size = ${pad:04X}, fill = yes;\n'
                  if pad and k % per64k == 0 and k < nbanks else '')
                 for k in range(1, nbanks + 1))
segments = ''.join(f'    OVLT{k}: load = OVLM{k}, type = ro, optional = yes;\n'
                   f'    OVL{k}: load = OVLM{k}, type = ro, define = yes, optional = yes;\n' for k in range(1, nbanks + 1))
cfg = cfg.replace('#OVL-MEMORY\n', memory).replace('#OVL-SEGMENTS\n', segments)
open(cfg_out, 'w').write(cfg)
print(f'{nbanks} banks, {len(stubs)} stubs, {sum(len(b) for b in copies.values())} copies')
