#!/usr/bin/env python3
"""pseudoscript - Loom's scripts as readable pseudocode. GPLv2+.

  pseudoscript.py [--profile PROF] LOOMDIS DATADIR OUTDIR

Runs `LOOMDIS DATADIR all` (every script region, decoded by src/disasm.c) and writes OUTDIR:
  (README.md there is written by hand: how the script machine works; this does not touch it)
  globals/NNN.txt      each global script
  rooms/RRR.txt        each room: its entry and exit scripts, local scripts, objects' verb code
  variables.md         every global variable and bit: name (where known), how often read and
                       written, and by which scripts
  profile.md           with --profile (loomrun --profile over a playthrough): where the instructions run
                       go; and each line of the pseudocode starts with how often it ran (- never)
  scripts.md           every global script: a title, who starts it, what it starts

The structure is recovered from the jumps: `unless (c) goto` + `jump` become if / else if / else,
while, do .. until and loop { .. break }; whatever does not nest is left as goto with a label. Each
line keeps the instruction's offset on the left (as in loomdis and loomrt's traces). Comments after
`//` are added: object names, script titles, what an engine variable is.

The output is derived from the game data (fine in the project's private repository)."""
import collections
import os
import re
import subprocess
import sys

args = sys.argv[1:]
profpath = None
if args[:1] == ['--profile']:
    profpath = args[1]
    args = args[2:]
loomdis, datadir, outdir = args[:3]
here = os.path.dirname(os.path.abspath(__file__))

# ---------------------------------------------------------------- names

ENGINE_VARS = {}  # from src/engine.h: VAR_EGO = 1 -> ego
for name, n in re.findall(r'VAR_([A-Z0-9_]+) = (\d+)', open(os.path.join(here, '..', 'src', 'engine.h')).read()):
    ENGINE_VARS[int(n)] = name.lower()
ENGINE_VARS[0] = 'result'  # (VAR_KEYPRESS in the engine, but the scripts use it as a scratch result: isScriptRunning etc.)

DRAFTS = ['opening', 'straw', 'dyeing', 'nightvision', 'twisting', 'sleep', 'emptying', 'invisibility', 'terror',
          'sharpening', 'reflection', 'healing', 'silence', 'shaping', 'unmaking', 'transcendence']
REVERSE = {'opening': 'closing', 'straw': 'gold', 'dyeing': 'bleaching', 'twisting': 'untwisting', 'sleep': 'waking',
           'emptying': 'filling', 'invisibility': 'appearance', 'sharpening': 'dulling', 'silence': 'sound',
           'shaping': 'unshaping', 'unmaking': 'making'}
GAME_VARS = {  # Loom's own (worked out from the scripts and loomrt; see variables.md). Arrays: drafts[2 * d]
    # (notes, 3 bits each from bit 0, note - 1; 0x1000 reversible, 0x2000 known, 0x4000 used), drafts[2 * d + 1]
    # (its verbs); spun[0..3] = Var[86..89] the notes clicked; draftNotes[0..3] = Var[82..85] (global 23)
    98: 'notesSpun', 101: 'spunVerbs', 102: 'iconObj', 103: 'selectedObj', 104: 'iconImage', 105: 'clickCount',
    106: 'walkX', 107: 'walkY', 108: 'clickX', 109: 'clickY', 110: 'lastClickX', 111: 'lastClickY', 112: 'lastRoom',
    122: 'notesKnown', 123: 'difficulty', 162: 'soundMode', 163: 'sfx', 164: 'music', 165: 'textSpeed', 166: 'msgY',
}
BITS = {  # (worked out from globals 2, 3, 6, 20, 22, 26, 31)
    '214.2': 'walkingToObj', '214.3': 'clickHandled', '214.4': 'draftReady', '214.5': 'spinning',
    '214.6': 'notePlaying', '214.7': 'draftHandled', '214.8': 'draftKnown', '214.9': 'draftReversible', '214.13': 'inCutscene',
    '214.15': 'noSpinningHere',
}
for i, d in enumerate(DRAFTS):
    GAME_VARS[50 + 2 * i] = f'draft_{d}'        # notes (3 bits each), 0x2000 known, 0x4000 used
    GAME_VARS[51 + 2 * i] = f'draftVerbs_{d}'   # forward verb | reverse verb << 8

VERBS = {54: 'examine (double-click, or the icon)', 55: 'clicked (before walking there)', 56: 'reached (after walking there)',
         57: 'icon (sets iconImage)', 85: 'any draft (tried first)', 86: 'any other draft (tried last)', 255: 'default'}
v = 58
for d in DRAFTS:  # (loomrun --objects: draftVerbs_*)
    VERBS[v] = f'draft {d}'
    v += 1
    if d in REVERSE:
        VERBS[v] = f'draft {d} reversed ({REVERSE[d]})'
        v += 1
NOTES = 'cdefgabC'

SCRIPT_TITLES = {  # global scripts whose job is plain from the code (the rest: scripts.md lists callers)
    1: 'boot: messages, keys, costumes, sounds; then the title room',
    2: 'cutscene start (VAR_CUTSCENE_START_SCRIPT): no cursor, no input, other scripts frozen',
    3: 'cutscene end (VAR_CUTSCENE_END_SCRIPT)',
    5: 'verb script: every click and key (VAR_VERB_SCRIPT)',
    6: 'clicks in the room: runs for ever, one pass a tick; select, walk to, double-click',
    7: 'run object L0\'s verb L1 (if near enough)', 8: 'show object L0\'s icon (0: none)',
    9: 'spin the last draft again (Practice\'s button, verb 53)', 10: 'a note clicked on the distaff',
    11: '"That thread is too high for me!"', 12: '"Maybe I ought to stand a bit closer."',
    13: '"I suppose I ought to point at something first."', 20: 'spin the notes clicked (spun[0..3])',
    21: 'spinning ends', 23: 'unpack draft L0: draftNotes[0..3] (1..8), spunVerbs, draftKnown, draftReversible', 22: 'which draft was spun: then cast it (26)', 26: 'cast the spun draft on selectedObj: verbs 85, its own, 86',
    27: 'show a note spun (Practice)', 28: 'forget the notes spun', 31: 'play one note (notePlaying while it sounds)',
    40: 'music L0 (unless off)',
    14: 'room entry, after the room\'s own (VAR_ENTRY_SCRIPT2)', 15: 'room exit, after the room\'s own (VAR_EXIT_SCRIPT2)',
    41: 'a draft that does nothing here: the puff over the object',
}

# ---------------------------------------------------------------- parse loomdis

text = subprocess.run([loomdis, datadir, 'all'], check=True, capture_output=True, text=True).stdout
Region = collections.namedtuple('Region', 'kind room id start end info verbs ins')
regions = []
cur = None
for line in text.splitlines():
    m = re.match(r'=== (\w+) room/file (\d+) id (\d+)\s+\[([0-9A-F]+)\.\.([0-9A-F]+)\)', line)
    if m:
        cur = Region(m[1], int(m[2]), int(m[3]), int(m[4], 16), int(m[5], 16), {}, {}, [])
        regions.append(cur)
        continue
    m = re.match(r'    object (\d+) "(.*)" x=(-?\d+) y=(-?\d+) w=(\d+) h=(\d+) parent=(\d+)/(\d+) walk=\((-?\d+),(-?\d+)\) dir=(\d+)(?: room-offset=([0-9A-F]+))?', line)
    if m:
        cur.info.update(name=m[2], x=int(m[3]), y=int(m[4]), w=int(m[5]), h=int(m[6]), parent=int(m[7]), pstate=int(m[8]), base=int(m[12] or '0', 16))
        continue
    m = re.match(r'    verb +(\d+) -> ([0-9A-F]+)', line)
    if m:
        cur.verbs.setdefault(int(m[2], 16), []).append(int(m[1]))
        continue
    m = re.match(r'  ([0-9A-F]{4}): \[([0-9A-F]{2})\] (.*)$', line)
    if m:
        t, warn = m[3], None
        if '   ; WARN ' in t:
            t, warn = t.split('   ; WARN ', 1)
        cur.ins.append(dict(pc=int(m[1], 16), op=int(m[2], 16), text=t, warn=warn))

WIO = {0: 'object', 1: 'room', 2: 'global', 3: 'local', 4: 'object'}  # (src/engine.h WIO_*)
RUNS = collections.Counter()  # (kind, room, id, pc) -> instructions run
PROF = {}
if profpath:
    objroom0 = {r.id: r.room for r in regions if r.kind == 'object'}
    objbase = {r.id: r.info.get('base', 0) for r in regions if r.kind == 'object'}
    for line in open(profpath):
        f = line.split()
        if f[0] == 'P':
            PROF = dict(zip(f[1::2], map(int, f[2::2])))
            continue
        where, room, num, offs, n = map(int, f)
        kind = WIO[where]
        if kind == 'room' and num in (10001, 10002):
            key = ('entry' if num == 10002 else 'exit', room, 0)
        elif kind == 'room':  # (a room object's verb code: where it is, WIO_ROOM)
            key = ('object', objroom0.get(num, room), num)
            offs -= objbase.get(num, 0)  # (loomdis: from the object's code block)
        elif kind == 'global':
            key = ('global', 0, num)
        elif kind == 'object':
            key = ('object', objroom0.get(num, room), num)
            offs -= objbase.get(num, 0)  # (loomdis: from the object's code block)
        else:
            key = ('local', room, num)
        RUNS[key + (offs,)] += n


def runs_key(r):
    return (r.kind, 0 if r.kind == 'global' else r.room, 0 if r.kind in ('entry', 'exit') else r.id)


objname = {r.id: r.info['name'] for r in regions if r.kind == 'object' and r.info.get('name')}
if profpath:  # (every profiled offset must be an instruction's)
    starts = {runs_key(r) + (x['pc'],) for r in regions for x in r.ins}
    miss = [k for k in RUNS if k not in starts]
    print(f'profile: {sum(RUNS.values())} instructions, {len(RUNS)} places; {len(miss)} places not an instruction'
          + ''.join(f'\n  {m}' for m in miss[:10]))
objroom = {r.id: r.room for r in regions if r.kind == 'object'}
locals_of = collections.defaultdict(set)
for r in regions:
    if r.kind == 'local':
        locals_of[r.room].add(r.id)

# ---------------------------------------------------------------- naming inside the text


def var_name(n):
    return ENGINE_VARS.get(n) or GAME_VARS.get(n)


def rename(t):
    def var(m):
        nm = var_name(int(m[1]))
        return nm if nm else m[0]
    t = re.sub(r'Var\[(\d+)\]', var, t)
    t = re.sub(r'Bit\[(\d+\.\d+)\]', lambda m: BITS.get(m[1], m[0]), t)
    t = re.sub(r'Var\[86 \+ ', 'spun[', t)
    t = re.sub(r'Var\[82 \+ ', 'draftNotes[', t)
    t = re.sub(r'Var\[50 \+ ', 'drafts[', t)
    t = re.sub(r'Local\[(\d+)\]', r'L\1', t)
    return t


OBJ_FUNCS = r'(setClass|ifClassOfIs|drawObject|setState|getState|startObject|setObjectName|getObjectOwner|setOwnerOf|' \
            r'pickupObject|getDist|findObject|getObjectState|setObjectState|walkActorToObject|putActorAtObject|' \
            r'getActorRoom|ifState|ifNotState|loadRoomWithEgo)'


def comments(t, room):
    """the names a line's numbers stand for"""
    out = []
    for fn, args in re.findall(r'(\w+(?:\[\w+\])?)\(([^()]*(?:\([^()]*\)[^()]*)*)\)', t):
        nums = re.findall(r'(?<![\w.\[])(\d+)(?![\w\]])', args)
        if not nums:
            continue
        base = fn.split('[')[0]
        if base in ('startScript', 'chainScript', 'stopScript', 'isScriptRunning', 'freezeScripts'):
            if args.split(',')[0].strip().isdigit():
                s = int(args.split(',')[0])
                if s in locals_of.get(room, ()):
                    out.append(f'{s}: this room\'s local script')
                elif s in SCRIPT_TITLES:
                    out.append(f'{s}: {SCRIPT_TITLES[s]}')
        elif re.fullmatch(OBJ_FUNCS, base):
            first = args.split(',')[0].strip()
            idx = [first] if base not in ('walkActorToObject', 'putActorAtObject') else [args.split(',')[1].strip()] if ',' in args else []
            for o in idx:
                if o.isdigit() and int(o) in objname:
                    out.append(f'{o} "{objname[int(o)]}"')
    for o in re.findall(r'(?:Var\[102\]|Var\[103\])\s*==\s*(\d+)', t):  # comparisons with an object
        if int(o) in objname:
            out.append(f'{o} "{objname[int(o)]}"')
    return out


# ---------------------------------------------------------------- structure

def classify(ins):
    t = ins['text']
    m = re.fullmatch(r'jump goto ([0-9A-F]{4})', t)
    if m:
        ins['kind'], ins['target'] = 'jump', int(m[1], 16)
        return
    m = re.fullmatch(r'unless \((.*)\) goto ([0-9A-F]{4})', t)
    if m:
        ins['kind'], ins['target'], ins['cond'] = 'cond', int(m[2], 16), m[1]
        return
    ins['kind'] = 'stmt'


def negate(c):
    if c.startswith('!(') and c.endswith(')'):
        d = 0
        for k, ch in enumerate(c[1:], 1):
            d += (ch == '(') - (ch == ')')
            if d == 0:
                break
        if k == len(c) - 1:
            return c[2:-1]
    if '||' in c or '&&' in c:
        return f'!({c})'
    if re.fullmatch(r'[\w.]+(\[\w+\])?\(.*\)', c) and c.count('(') == c.count(')'):
        return f'!{c}'
    m = re.fullmatch(r'!(\w+(\[[\d.]+\])?)', c)
    if m:
        return m[1]
    for a, b in (('==', '!='), ('!=', '=='), ('<=', '>'), ('>=', '<'), ('<', '>='), ('>', '<=')):
        p = re.fullmatch(rf'([^<>=!]+) {re.escape(a)} ([^<>=!]+)', c)
        if p:
            return f'{p[1]} {b} {p[2]}'
    return f'!({c})' if ' ' in c or '(' in c else f'!{c}'


class Structurer:
    def __init__(self, ins, endpc):
        self.ins = ins
        self.endpc = endpc
        self.at = {x['pc']: i for i, x in enumerate(ins)}
        self.labels = set()

    def pc(self, i):
        return self.ins[i]['pc'] if i < len(self.ins) else self.endpc

    def build(self, lo, hi, loop=None, noloop=None):
        """nodes for ins[lo:hi]; loop: (head pc, exit pc) of the loop around it"""
        out, i = [], lo
        hipc = self.pc(hi)
        while i < hi:
            x = self.ins[i]
            pc = x['pc']
            # a loop: the farthest jump back to here within the range
            j = None
            if i != noloop:
                for k in range(hi - 1, i, -1):
                    y = self.ins[k]
                    if y['kind'] in ('jump', 'cond') and y['target'] == pc:
                        j = k
                        break
            if j is not None:
                y = self.ins[j]
                exitpc = self.pc(j + 1)
                inner = (pc, exitpc)
                if y['kind'] == 'cond':
                    body = self.build(i, j, inner, noloop=i)
                    out.append(('do', pc, body, y['cond'], y['pc']))
                elif x['kind'] == 'cond' and x['target'] == exitpc:
                    out.append(('while', pc, x['cond'], self.build(i + 1, j, inner)))
                else:
                    out.append(('loop', pc, self.build(i, j, inner, noloop=i)))
                i = j + 1
                continue
            if x['kind'] == 'cond':
                T = x['target']
                if T > pc and T <= hipc and T in self.at or T == hipc:
                    t = self.at.get(T, hi) if T != hipc else hi
                    k = t - 1
                    z = self.ins[k] if k > i else None
                    if z and z['kind'] == 'jump' and z['target'] > T and z['target'] <= hipc and \
                            (z['target'] in self.at or z['target'] == hipc) and not (loop and z['target'] == loop[1] and z['target'] > hipc):
                        e = self.at.get(z['target'], hi) if z['target'] != hipc else hi
                        out.append(('if', pc, x['cond'], self.build(i + 1, k, loop), self.build(t, e, loop)))
                        i = e
                        continue
                    out.append(('if', pc, x['cond'], self.build(i + 1, t, loop), []))
                    i = t
                    continue
                if loop and T == loop[1]:
                    out.append(('if', pc, negate(x['cond']), [('stmt', pc, 'break', [])], []))
                elif loop and T == loop[0]:
                    out.append(('if', pc, negate(x['cond']), [('stmt', pc, 'continue', [])], []))
                else:
                    self.labels.add(T)
                    out.append(('if', pc, negate(x['cond']), [('stmt', pc, f'goto L_{T:04X}', [])], []))
                i += 1
                continue
            if x['kind'] == 'jump':
                T = x['target']
                if T == self.pc(i + 1) and i + 1 <= hi:
                    i += 1  # (to the next instruction: nothing)
                    continue
                if loop and T == loop[1]:
                    out.append(('stmt', pc, 'break', []))
                elif loop and T == loop[0]:
                    out.append(('stmt', pc, 'continue', []))
                else:
                    self.labels.add(T)
                    out.append(('stmt', pc, f'goto L_{T:04X}', []))
                i += 1
                continue
            out.append(('stmt', pc, x['text'], [x['warn']] if x['warn'] else []))
            i += 1
        return out


WAITS = []  # (region, breakHere pc, cond pc, cond): the wait-until loops
TICKLOOPS = []  # (region, head pc, pcs): loops that give up the tick inside (breakHere, wait.*, delay)


def node_pcs(nodes):
    out = set()
    for n in nodes:
        if n[0] == 'stmt':
            out.add(n[1])
        elif n[0] == 'if':
            out.add(n[1])
            out |= node_pcs(n[3]) | node_pcs(n[4])
        elif n[0] == 'while':
            out.add(n[1])
            out |= node_pcs(n[3])
        elif n[0] == 'do':
            out.add(n[4])
            out |= node_pcs(n[2])
        elif n[0] == 'loop':
            out |= node_pcs(n[2])
    return out


def yields(nodes):
    return any(n[0] == 'stmt' and re.match(r'(breakHere|wait\.|delay)', n[2]) for n in nodes)
CUR = [None]
SHOWN = collections.Counter()  # (the self-check: every instruction but the jumps shown once)


def render(nodes, room, depth, lines, labels):
    ind = '    ' * depth

    def label(pc):
        if pc in labels:
            lines.append(f'      L_{pc:04X}:')
            labels.discard(pc)

    def emit(pc, s, notes=()):
        if pc is not None:
            label(pc)
        if pc is not None:
            SHOWN[pc] += 1
        c = comments(s, room) + list(notes)
        s = rename(s)
        lines.append(f'{pc:04X}  {ind}{s}' + (f'   // {"; ".join(c)}' if c else '') if pc is not None else f'      {ind}{s}')

    for n in nodes:
        if n[0] == 'stmt':
            emit(n[1], n[2], n[3])
        elif n[0] == 'if':
            _, pc, cond, then, els = n
            if not els and len(then) == 1 and then[0][0] == 'stmt' and then[0][1] == pc:  # (if (c) break/continue/goto)
                emit(pc, f'if ({cond}) {then[0][2]}')
                continue
            emit(pc, f'if ({cond}) {{')
            render(then, room, depth + 1, lines, labels)
            while els:
                if len(els) == 1 and els[0][0] == 'if' and els[0][1] not in labels and \
                        not (not els[0][4] and len(els[0][3]) == 1 and els[0][3][0][0] == 'stmt' and els[0][3][0][1] == els[0][1]):
                    _, pc2, c2, t2, e2 = els[0]
                    SHOWN[pc2] += 1
                    lines.append(f'{pc2:04X}  {ind}}} else if ({rename(c2)}) {{' +
                                 (f'   // {"; ".join(comments(c2, room))}' if comments(c2, room) else ''))
                    render(t2, room, depth + 1, lines, labels)
                    els = e2
                else:
                    lines.append(f'      {ind}}} else {{')
                    render(els, room, depth + 1, lines, labels)
                    els = []
            lines.append(f'      {ind}}}')
        elif n[0] == 'do':
            _, pc, body, cond, cpc = n
            if yields(body):
                TICKLOOPS.append((CUR[0], pc, node_pcs([n])))
            SHOWN[cpc] += 1
            if len(body) == 1 and body[0][0] == 'stmt' and body[0][2] == 'breakHere()':
                WAITS.append((CUR[0], pc, cpc, rename(cond)))
                emit(pc, f'wait until ({cond})', ['one check a tick'])
                continue
            label(pc)
            lines.append(f'      {ind}do {{')
            render(body, room, depth + 1, lines, labels)
            lines.append(f'{cpc:04X}  {ind}}} until ({rename(cond)})')
        elif n[0] == 'while':
            _, pc, cond, body = n
            if yields(body):
                TICKLOOPS.append((CUR[0], pc, node_pcs([n])))
            emit(pc, f'while ({cond}) {{')  # (its jump back: not shown)
            render(body, room, depth + 1, lines, labels)
            lines.append(f'      {ind}}}')
        elif n[0] == 'loop':
            _, pc, body = n
            if yields(body):
                TICKLOOPS.append((CUR[0], pc, node_pcs([n])))
            label(pc)
            lines.append(f'      {ind}loop {{')
            render(body, room, depth + 1, lines, labels)
            lines.append(f'      {ind}}}')


def paren(c, op):
    other = '&&' if op == '||' else '||'
    return f'({c})' if other in c else c


def merge_conds(ins, entries):
    """short-circuit conditions back into one: `unless (a) goto N; jump B; N:` is `unless (!a) goto B`;
    `unless (a) goto B; unless (b) goto T; B:` is `unless (!a || b) goto T`; `unless (a) goto T; unless (b)
    goto T` is `unless (a && b) goto T`. Only where nothing else jumps into the middle."""
    while True:
        targets = collections.Counter(x['target'] for x in ins if x['kind'] in ('jump', 'cond')) + collections.Counter(entries)
        pcs = [x['pc'] for x in ins]
        done = False
        for i in range(len(ins) - 2):
            a, b, c = ins[i], ins[i + 1], ins[i + 2]
            if a['kind'] == 'cond' and b['kind'] == 'jump' and a['target'] == c['pc'] and targets[b['pc']] == 0 \
                    and targets[c['pc']] == 1:
                a = dict(a, cond=negate(a['cond']), target=b['target'], absorbed=a.get('absorbed', []) + [b['pc']] + b.get('absorbed', []))
                ins[i:i + 2] = [a]
                done = True
                break
        if done:
            continue
        for i in range(len(ins) - 1):
            a, b = ins[i], ins[i + 1]
            if a['kind'] != 'cond' or b['kind'] != 'cond' or targets[b['pc']]:
                continue
            nxt = ins[i + 2]['pc'] if i + 2 < len(ins) else None
            if a['target'] == nxt and targets[nxt] == 1 and b['target'] > b['pc']:
                cond = f'{paren(negate(a["cond"]), "||")} || {paren(b["cond"], "||")}'
            elif a['target'] == b['target'] and a['target'] > b['pc']:
                cond = f'{paren(a["cond"], "&&")} && {paren(b["cond"], "&&")}'
            else:
                continue
            ins[i:i + 2] = [dict(a, cond=cond, target=b['target'], text=f'unless ({cond}) goto {b["target"]:04X}',
                                 absorbed=a.get('absorbed', []) + [b['pc']] + b.get('absorbed', []))]
            done = True
            break
        if not done:
            return ins


def flow_check(r, ins, parts, cuts):
    """the structure's control flow against the jumps': each instruction's next (a condition's: when true,
    when false), jumps followed. Returns the differences."""
    at = {x['pc']: i for i, x in enumerate(ins)}

    def resolve(p):
        seen = set()
        while p in at and ins[at[p]]['kind'] == 'jump' and p not in seen:
            seen.add(p)
            p = ins[at[p]]['target']
        return p if p in at else ('END' if p == r.end else f'X{p:04X}')

    want = {}
    for i, x in enumerate(ins):
        nxt = ins[i + 1]['pc'] if i + 1 < len(ins) else r.end
        if x['kind'] == 'cond':
            want[x['pc']] = (resolve(nxt), resolve(x['target']))
        elif x['kind'] == 'stmt':
            want[x['pc']] = (resolve(nxt),)
    got = {}

    def jump_of(n):  # a break/continue/goto's target, resolved
        m = re.fullmatch(r'goto L_([0-9A-F]{4})', n[2])
        return resolve(int(m[1], 16)) if m else None

    def entry(nodes, after, loop):
        if not nodes:
            return after
        n = nodes[0]
        if n[0] == 'stmt':
            if n[2] == 'break':
                return loop[1]
            if n[2] == 'continue':
                return loop[0]
            j = jump_of(n)
            return j if j is not None else n[1]
        if n[0] in ('if', 'while'):
            return n[1]
        return entry(n[2], after, loop)  # (do, loop: the body's first)

    def walk(nodes, after, loop):
        for k, n in enumerate(nodes):
            nxt = entry(nodes[k + 1:], after, loop)
            if n[0] == 'stmt':
                if n[2] in ('break', 'continue') or jump_of(n) is not None:
                    continue
                got[n[1]] = (nxt,)
            elif n[0] == 'if':
                _, pc, cond, then, els = n
                got[pc] = (entry(then, nxt, loop), entry(els, nxt, loop))
                if len(then) == 1 and then[0][1] == pc:  # (`if (!c) goto`: c negated, from one instruction)
                    got[pc] = got[pc][::-1]
                walk(then, nxt, loop)
                walk(els, nxt, loop)
            elif n[0] == 'while':
                _, pc, cond, body = n
                got[pc] = (entry(body, pc, (pc, nxt)), nxt)
                walk(body, pc, (pc, nxt))
            elif n[0] == 'do':
                _, pc, body, cond, cpc = n
                head = entry(body, cpc, None)
                got[cpc] = (nxt, head)
                walk(body, cpc, (head, nxt))
            elif n[0] == 'loop':
                _, pc, body = n
                head = entry(body, None, None)
                walk(body, head, (head, nxt))

    for (a, nodes), b in zip(parts, cuts[1:]):
        walk(nodes, resolve(b), None)
    return [f'{where(r)} {pc:04X}: jumps {want[pc]}, pseudocode {got.get(pc)}' for pc in want if got.get(pc) != want[pc]]


def region_text(r):
    CUR[0] = r
    for x in r.ins:
        classify(x)
    ins = merge_conds(list(r.ins), list(r.verbs) + [r.start])
    for x in ins:
        for pc in x.get('absorbed', []):
            SHOWN[pc] += 1
    s = Structurer(ins, r.end)
    # each verb's entry starts a part of its own (no block crosses one)
    cuts = sorted(set([r.start] + [e for e in r.verbs if e != r.start] + [r.end]))
    parts = []
    for a, b in zip(cuts, cuts[1:]):
        lo = s.at.get(a)
        hi = s.at.get(b, len(ins))
        if lo is None:
            continue
        parts.append((a, s.build(lo, hi)))
    FLOW.extend(flow_check(r, ins, parts, [c for c in cuts if s.at.get(c) is not None or c == r.end]))
    lines = []
    labels = set(s.labels)
    for a, nodes in parts:
        if a in r.verbs:
            names = ', '.join(f'{v} {VERBS.get(v, verb_name(v))}' for v in sorted(r.verbs[a]))
            lines.append('')
            lines.append(f'    on verb {names}:')
        render(nodes, r.room, 1 if r.kind == 'object' else 0, lines, labels)
    for x in r.ins:  # (a cond that became `if (!c) goto/break` is shown at its pc: its stmt)
        want = 0 if x['kind'] == 'jump' else 1
        got = SHOWN[x['pc']]
        if x['kind'] == 'cond' and got == 2:  # (a do .. until's cond is also the body's last pc? never: distinct)
            pass
        if got != want and not (x['kind'] == 'jump' and got == 1):
            if not (x['kind'] == 'jump' and got == 1):
                BAD.append(f'{where(r)} {x["pc"]:04X} {x["text"]}: shown {got}')
    SHOWN.clear()
    for pc in sorted(labels):  # (a label past the last instruction, or in a part not shown)
        lines.append(f'      L_{pc:04X}:   // (target not at an instruction here)')
    if RUNS:  # (how often each line ran, in front)
        k = runs_key(r)
        out = []
        for ln in lines:
            m = re.match(r'([0-9A-F]{4})  ', ln)
            if m:
                pc = int(m[1], 16)
                n = RUNS.get(k + (pc,), 0)
                # (a merged condition ran as its first instruction)
                out.append(f'{n if n else "-":>8} {ln}')
            elif ln.strip():
                out.append(' ' * 9 + ln)
            else:
                out.append(ln)
        lines = out
    return lines


def verb_name(v):
    if 1 <= v <= 8:
        return f'note {NOTES[v - 1]}'
    return ''


# ---------------------------------------------------------------- cross references

BAD = []
FLOW = []
starts = collections.defaultdict(set)   # global script -> who starts it
calls = collections.defaultdict(set)    # who -> global scripts
reads = collections.defaultdict(collections.Counter)
writes = collections.defaultdict(collections.Counter)


def where(r):
    if r.kind == 'global':
        return f'global {r.id}'
    if r.kind == 'object':
        nm = r.info.get('name')
        return f'room {r.room} object {r.id}' + (f' "{nm}"' if nm else '')
    return f'room {r.room} {r.kind}' + (f' {r.id}' if r.kind == 'local' else '')


for r in regions:
    w = where(r)
    for x in r.ins:
        t = x['text']
        for fn, s in re.findall(r'(startScript|chainScript)(?:\[\w+\])?\((\d+)', t):
            s = int(s)
            if not (r.kind != 'global' and s in locals_of.get(r.room, ())):
                starts[s].add(w)
                calls[w].add(s)
        m = re.match(r'((?:Var|Bit)\[[\d.]+\]) (=|\+=|-=|\*=|/=|\+\+|--|&=|\|=)', t)
        target = m[1] if m else None
        if not m:
            m2 = re.match(r'((?:Var|Bit)\[[\d.]+\]) = ', t)
            target = m2[1] if m2 else None
        if target:
            writes[target][w] += 1
        for v in re.findall(r'(?:Var|Bit)\[[\d.]+\]', t):
            if v == target and t.startswith(v + ' ') and not re.match(re.escape(v) + r' (\+=|-=|\*=|/=|\+\+|--|&=|\|=)', t):
                continue
            reads[v][w] += 1

# ---------------------------------------------------------------- write

os.makedirs(os.path.join(outdir, 'globals'), exist_ok=True)
os.makedirs(os.path.join(outdir, 'rooms'), exist_ok=True)


def header(r):
    h = [f'// {where(r)}  [{r.start:04X}..{r.end:04X}), {len(r.ins)} instructions']
    if r.kind == 'object':
        i = r.info
        h.append(f'// at {i["x"]},{i["y"]} size {i["w"]}x{i["h"]}' + (f', drawn with object {i["parent"]} in state {i["pstate"]}' if i['parent'] else ''))
    if r.kind == 'global':
        if r.id in SCRIPT_TITLES:
            h.append(f'// {SCRIPT_TITLES[r.id]}')
        if starts.get(r.id):
            h.append('// started by: ' + ', '.join(sorted(starts[r.id], key=sortkey)))
    if calls.get(where(r)):
        h.append('// starts: ' + ', '.join(f'global {s}' for s in sorted(calls[where(r)])))
    return h


def sortkey(w):
    return [int(n) if n.isdigit() else n for n in re.split(r'(\d+)', w)]


ORDER = {'entry': 0, 'exit': 1, 'local': 2, 'object': 3}
rooms = collections.defaultdict(list)
for r in regions:
    if r.kind == 'global':
        body = header(r) + [''] + region_text(r)
        open(os.path.join(outdir, 'globals', f'{r.id:03d}.txt'), 'w').write('\n'.join(body) + '\n')
    else:
        rooms[r.room].append(r)
for room, rs in sorted(rooms.items()):
    rs.sort(key=lambda r: (ORDER[r.kind], r.id))
    named = [r.info['name'] for r in rs if r.kind == 'object' and r.info.get('name')]
    out = [f'// room {room}' + (': ' + ', '.join(named) if named else ''),
           f'// {sum(1 for r in rs if r.kind == "local")} local scripts, {sum(1 for r in rs if r.kind == "object")} objects with code', '']
    for r in rs:
        out.append('/' * 100)
        out += header(r)
        out += region_text(r)
        out.append('')
    open(os.path.join(outdir, 'rooms', f'{room:03d}.txt'), 'w').write('\n'.join(out) + '\n')

with open(os.path.join(outdir, 'scripts.md'), 'w') as f:
    f.write('# Global scripts\n\nEach global script: its size, its title (where plain from the code), who starts it, what it starts.\n\n')
    f.write('| Script | Instructions | Title | Started by | Starts |\n|---|---|---|---|---|\n')
    for r in sorted((r for r in regions if r.kind == 'global'), key=lambda r: r.id):
        by = sorted(starts.get(r.id, ()), key=sortkey)
        bys = ', '.join(by[:6]) + (f', … ({len(by)} in all)' if len(by) > 6 else '')
        f.write(f'| [{r.id}](globals/{r.id:03d}.txt) | {len(r.ins)} | {SCRIPT_TITLES.get(r.id, "")} | {bys} | '
                f'{", ".join(map(str, sorted(calls.get(where(r), ()))))} |\n')

with open(os.path.join(outdir, 'variables.md'), 'w') as f:
    f.write('# Global variables and bits\n\nVar[n]: the game\'s 16-bit variables (0–49 the engine\'s, src/engine.h; the rest '
            'the game\'s). Bit[v.b]: bit flags. Counts are instructions in the scripts, not runs. Names: those the '
            'pseudocode uses.\n\n| Variable | Name | Written | Read | Written by (most) | Read by (most) |\n|---|---|---|---|---|---|\n')
    keys = set(reads) | set(writes)

    def vkey(k):
        return [int(n) for n in re.findall(r'\d+', k)]
    for k in sorted(keys, key=lambda k: (k.startswith('Bit'), vkey(k))):
        m = re.match(r'Var\[(\d+)\]', k)
        nm = var_name(int(m[1])) if m else BITS.get(k[4:-1], '')
        top = lambda c: ', '.join(f'{w} ({n})' if n > 1 else w for w, n in c.most_common(4)) + (f', … ({len(c)} places)' if len(c) > 4 else '')
        f.write(f'| {k} | {nm or ""} | {sum(writes[k].values())} | {sum(reads[k].values())} | {top(writes[k])} | {top(reads[k])} |\n')

kinds = collections.Counter(r.kind for r in regions)
if RUNS:
    total = sum(RUNS.values())
    frames = PROF.get('frames', 1)
    by_region = collections.Counter()
    text_of = {}
    for r in regions:
        k = runs_key(r)
        for x in r.ins:
            n = RUNS.get(k + (x['pc'],), 0)
            by_region[where(r)] += n
            text_of[(where(r), x['pc'])] = (rename(x['text']), n, x['op'])
    with open(os.path.join(outdir, 'profile.md'), 'w') as f:
        f.write(f'''# Where the game logic's time goes

One playthrough (loomrun --profile, the input of `make check-c64`: Practice, the whole game):
**{frames:,} ticks, {total:,} script instructions run**, {total / frames:.1f} a tick on average, at most
{PROF.get("max", 0)} in one tick. The pseudocode files show each line's count in front (`-`: never ran in this
playthrough, which is one path through the game: not dead code).

## The scripts that ran the most instructions

| Script | Instructions | Share | A tick |
|---|---|---|---|
''')
        for w, n in by_region.most_common(30):
            f.write(f'| {w} | {n:,} | {100 * n / total:.1f}% | {n / frames:.2f} |\n')
        f.write('\n## The lines that ran the most\n\n| Script | Offset | Runs | Instruction |\n|---|---|---|---|\n')
        hot = sorted(text_of.items(), key=lambda kv: -kv[1][1])[:40]
        for (w, pc), (t, n, op) in hot:
            f.write(f'| {w} | {pc:04X} | {n:,} | `{t[:90]}` |\n')
        wsum = collections.Counter()
        for r, pc, cpc, cond in WAITS:
            k = runs_key(r)
            wsum[(where(r), pc, cond)] += RUNS.get(k + (pc,), 0) + RUNS.get(k + (cpc,), 0)
        wt = sum(wsum.values())
        f.write(f'''
## Waiting: `wait until (c)` loops

A `wait until` is `do breakHere() until (c)`: two instructions a tick while it waits (the script is resumed,
gives up the tick, is resumed again next tick to test c). {len(WAITS)} such loops in the scripts; in this
playthrough they ran **{wt:,} instructions ({100 * wt / max(1, total):.1f}% of all)**. The busiest:

| Script | Offset | Instructions | Waits for |
|---|---|---|---|
''')
        for (w, pc, cond), n in wsum.most_common(25):
            f.write(f'| {w} | {pc:04X} | {n:,} | `{cond}` |\n')
        inloop = collections.defaultdict(set)
        for r, pc, pcs in TICKLOOPS:
            inloop[runs_key(r)] |= pcs
        lt = sum(RUNS.get(k + (pc,), 0) for k, pcs in inloop.items() for pc in pcs)
        outer = {}
        for r, pc, pcs in TICKLOOPS:  # (outermost only)
            if not any(r2 is r and p2 is not pcs and pcs < p2 for r2, pc2, p2 in TICKLOOPS):
                outer[(where(r), pc)] = sum(RUNS.get(runs_key(r) + (q,), 0) for q in pcs)
        waitops = sum(n for (w, pc), (t, n, op) in text_of.items() if t.startswith('wait.'))
        f.write(f'''
## Loops that run once a tick

All loops that give up the tick inside (breakHere, wait.*, delay): the script comes back each tick to go
round once more. {len(TICKLOOPS)} such loops; they ran **{lt:,} instructions ({100 * lt / max(1, total):.1f}% of all)**.
Besides, `wait.forActor`/`wait.forMessage`/… re-run themselves each tick until done: {waitops:,} runs. The
busiest (outermost) loops:

| Script | Offset | Instructions |
|---|---|---|
''')
        for (w, pc), n in sorted(outer.items(), key=lambda kv: -kv[1])[:25]:
            f.write(f'| {w} | {pc:04X} | {n:,} |\n')
        ops = collections.Counter()
        for (w, pc), (t, n, op) in text_of.items():
            name = re.match(r'[A-Za-z_.]+(\[\w+\])?', t)
            nm = 'unless (…) goto' if t.startswith('unless') else 'jump' if t.startswith('jump') else \
                'assignment, arithmetic' if re.match(r'(\w+|Var\[.*?\]|Bit\[.*?\]|Local\[.*?\]|spun\[.*?\]) ?(=|\+=|-=|\*=|/=|&=|\|=|\+\+|--)', t) else \
                (name[0].split('.')[0] if name else t.split('(')[0])
            ops[nm] += n
        f.write('\n## Instructions by kind\n\n| Kind | Runs | Share |\n|---|---|---|\n')
        for nm, n in ops.most_common(30):
            f.write(f'| {nm} | {n:,} | {100 * n / total:.1f}% |\n')
        never = sum(1 for (w, pc), (t, n, op) in text_of.items() if n == 0)
        f.write(f'\n{never:,} of {len(text_of):,} instructions never ran in this playthrough.\n')

gotos = 0
for root, _, files in os.walk(outdir):
    for fn in files:
        if fn.endswith('.txt'):
            gotos += len(re.findall(r'goto L_', open(os.path.join(root, fn)).read()))
print(f'self-check: {len(BAD)} instructions not shown once' + ''.join('\n  ' + b for b in BAD[:20]))
print(f'flow check: {len(FLOW)} instructions whose next differs' + ''.join('\n  ' + b for b in FLOW[:20]))
print(f'{gotos} gotos left')
print(f'{len(regions)} regions: ' + ', '.join(f'{v} {k}' for k, v in kinds.items()) + f'; {sum(len(r.ins) for r in regions)} instructions')
