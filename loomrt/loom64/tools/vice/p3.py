#!/usr/bin/env python3
"""loom64 phase 3 check (LOOM64PORT.md 15): the engine's test build (src/p3) replays loomrt's input
in VICE (warp, an emulated 1581, a 2 MB REU) and its trace is compared with loomrt's.

The REU image is made first: the overlay banks (p3.prg.ovl) at OVL, the replay at REPLAY. VICE writes
the image back when it quits; the trace is read from it (untrace.py) and compared (compare.py).

  p3.py [--p4] [--profile] [--hours H] [--from F R] [--sample [--dense]] [--progress N] P3.PRG REPLAY.bin REF.trace LOOM.l64src OUTDIR FRAMES loom64-1.d81 ...

--from F R (with --p4): a piece of the replay: run through FRAMES, compose from tick F on with the compose
state R (gfx_resume: the sprite rotation, the kept shared colours; tools/vice/p4par.py runs the pieces).
--p4: the phase 4 test build (src/p3/main.c -DP4, LOOM64PORT.md 16.4): a 16 MB REU; its VIC-II states
are written to OUTDIR/c64.vic, and the compose's statistics printed.
GPLv2+."""
import os
import re
import socket
import subprocess
import sys
import time

import struct

OVL, REPLAY, TRACE = 0x140000, 0x180000, 0x188000  # (src/p3/main.c; P4: below)
VIC, GFX_ST, PIECE = 0x200000, 0xff0000, 0xff0200  # (src/p3/main.c, P4)
P4 = '--p4' in sys.argv
PROFILE = '--profile' in sys.argv
DENSE = '--dense' in sys.argv  # (with --sample: VICE at the C64's own speed while sampling, not warp: a sample every 50 ms of C64 time, not about every second)
SAMPLE = '--sample' in sys.argv  # (with --from F: from tick F on, else all) at each poll: the PC, the bank in the window and the stubs' banks (OUTDIR/samples.txt)
HOURS = None
if '--hours' in sys.argv:  # the time cap (default 6)
    i = sys.argv.index('--hours')
    HOURS = float(sys.argv[i + 1])
    del sys.argv[i:i + 2]  # VICE's profiler over the run: a flat summary and the call graph at the end
EVERY = 500  # a progress line each time this many ticks are done (--progress N)
if '--progress' in sys.argv:
    i = sys.argv.index('--progress')
    EVERY = int(sys.argv[i + 1])
    del sys.argv[i:i + 2]
FROM, ROT = 0, 0
if '--from' in sys.argv:  # a piece (p4par.py): compose from tick F on, the compose state then R (the sprite rotation, the kept shared colours)
    i = sys.argv.index('--from')
    FROM, ROT = int(sys.argv[i + 1]), int(sys.argv[i + 2])
    del sys.argv[i:i + 3]
SFROM = None  # (--sample-from T: sample from tick T on, whatever --from says: the engine alone late in a run)
if '--sample-from' in sys.argv:
    i = sys.argv.index('--sample-from')
    SFROM = int(sys.argv[i + 1])
    del sys.argv[i:i + 2]
argv = [a for a in sys.argv if a not in ('--p4', '--profile', '--sample', '--dense')]
REU_SIZE = (16 if P4 else 2) << 20


def tod_secs(t):
    """CIA 1's time of day (h m s tenths, BCD; the hours 12-hour, bit 7 PM; 12 o'clock is 0 here) in seconds"""
    h = int(f'{t[0] & 0x1F:x}') % 12 + (12 if t[0] & 0x80 else 0)
    return h * 3600 + int(f'{t[1]:x}') * 60 + int(f'{t[2]:x}') + int(f'{t[3]:x}') / 10

if P4:
    REPLAY, TRACE = 0xB00000, 0xB80000  # (src/p3/main.c P4: a whole playthrough's)

prg, replay, ref, src, outdir, frames = argv[1:7]
if SFROM is None:
    SFROM = FROM if FROM <= int(frames) else 0
disks = [os.path.abspath(a) for a in argv[7:]]
prg = os.path.abspath(prg)
os.makedirs(outdir, exist_ok=True)
here = os.path.dirname(os.path.abspath(__file__))

image = bytearray(REU_SIZE)
ovl = open(prg + '.ovl', 'rb').read()
assert OVL + len(ovl) <= 0x180000, 'the overlays reach the replay'
image[OVL:OVL + len(ovl)] = ovl
rp = open(replay, 'rb').read()
assert REPLAY + len(rp) <= TRACE, 'the replay reaches the trace'
image[REPLAY:REPLAY + len(rp)] = rp
if P4:
    image[PIECE:PIECE + 10] = struct.pack('<HHIBB', FROM & 0xFFFF, int(frames) & 0xFFFF, ROT, FROM >> 16, int(frames) >> 16)
reu = os.path.join(outdir, 'reu.img')
open(reu, 'wb').write(image)
print(f'REU image: {len(ovl)} bytes of overlays, a replay of {len(rp)} bytes')

with socket.socket() as s_:  # a free port (several run at once)
    s_.bind(('127.0.0.1', 0))
    port = s_.getsockname()[1]
p = subprocess.Popen(['x64sc', '-pal', '-warp', '-sounddev', 'dummy', '+confirmonexit', '-drive8type', '1581',
                      '-drive8truedrive', '-autostartprgmode', '1', '-remotemonitor', '-remotemonitoraddress',
                      f'127.0.0.1:{port}', '-reu', '-reusize', str(REU_SIZE >> 10), '-reuimage', reu, '-reuimagerw',
                      '-8', disks[0], '-autostart', prg],
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

PROMPT = re.compile(rb'\(C:\$[0-9a-f]{4}\) ')
conn, stopped = None, False


def cmd(c, wait=5.0):
    """a monitor command (see browser.py)"""
    global conn, stopped
    if conn is None:
        conn = socket.create_connection(('127.0.0.1', port), timeout=10)
        stopped = False
    conn.settimeout(wait)
    conn.sendall((c + '\n').encode())
    if c in ('x', 'quit'):
        stopped = False
        return ''
    need = 1 if stopped else 2
    out = b''
    try:
        while len(PROMPT.findall(out)) < need:
            d = conn.recv(65536)
            if not d:
                break
            out += d
    except socket.timeout:
        pass
    stopped = True
    return out.decode(errors='replace')


def mem(a, n):
    """n bytes from a. Only the lines of this reply count: a reply to an earlier command can still be
    on its way (the prompts get out of step), so each line's address is checked."""
    vals = []
    for _ in range(6):
        out = cmd(f'm {a:04x} {a + n - 1:04x}')
        vals, want = [], a
        for line in out.splitlines():
            m = re.search(r'>C:([0-9a-f]{4})  ((?:[0-9a-f]{2} {1,2}){1,16})', line)
            if not m or int(m.group(1), 16) != want:
                continue
            row = [int(w, 16) for w in m.group(2).split()]
            vals += row[:n - len(vals)]
            want += len(row)
            if len(vals) >= n:
                return vals
    return vals


def go(*pokes):
    for a, v in pokes:
        cmd(f'> {a:04x} {v:02x}')
    cmd('x')


start = time.time()
status, attached, last = 1, 1, 0
moved = time.time()  # when the frame count last changed
try:
    for _ in range(50):
        time.sleep(0.5)
        try:
            cmd('x')
            break
        except OSError:
            pass
    if PROFILE:
        lbl = prg[:-4] + '.lbl'
        if os.path.exists(lbl):
            cmd(f'll "{lbl}"', 10)
        cmd('prof on')
        cmd('x')
    samples = GADDR = None
    dense_on = peek0 = False
    if SAMPLE:
        lbl = {l.split()[2][1:]: int(l.split()[1], 16) for l in open(prg[:-4] + '.lbl') if l.startswith('al ')}
        CUR = lbl['_ovl_cur']
        GADDR = lbl['_G'] if os.environ.get('SAMPLE_SCRIPT') else None
        SP, STK = CUR + 1, CUR + 2  # (src/lib/ovl.s: ovl_sp, then ovl_stk, follow _ovl_cur)
        samples = open(os.path.join(outdir, 'samples.txt'), 'w', buffering=1)
        import shutil  # (the program's labels and stubs, as they are now: samples.py names the samples with them)
        shutil.copy(prg[:-4] + '.lbl', os.path.join(outdir, 'prog.lbl'))
        shutil.copy(os.path.join(os.path.dirname(prg), 'obj', 'p4', 'split', 'stubs.s.banks'), os.path.join(outdir, 'banks.txt'))
    CAP = (HOURS or 6) * 3600  # (a full phase 4 run takes about 8 h at present)
    stopping = False
    while True:
        if not stopping and time.time() - start > CAP:
            print(f'time is up: the replay is asked to end at the next frame', flush=True)
            go((0x02fa, 1))  # (src/p3/main.c STOP: it ends as at the replay's end, with its results)
            stopping, moved = True, time.time()
        time.sleep(0.05 if SAMPLE and last >= SFROM else 1.0)
        st = mem(0x02f7, 2)
        if len(st) < 2:
            if time.time() - moved > 60:
                print('the monitor does not answer', flush=True)
                break
            cmd('x')
            continue
        if st[0] == 1:
            break
        want = st[1]
        if want and want != attached:
            if want > len(disks):
                w = mem(0x02f5, 2)
                print(f'it wants disk {want} for resource {w[0]}/{w[1]}; there are {len(disks)}')
                l = mem(0x02a7, 25)
                i = l[24] if l[24] <= 21 else 0
                print('the last resources asked for (type/id: disk):',
                      ' '.join(f'{l[j]}/{l[j + 1]}:{l[j + 2]}' for j in [(i + 3 * k) % 24 for k in range(8)]))
                break
            cmd(f'attach "{disks[want - 1]}" 8')
            attached = want
            print(f'disk {want} in', flush=True)
            go((0x02f9, 1))
            continue
        if want:
            go((0x02f9, 1))
            continue
        f = mem(0x02e0, 2) + mem(0x02cb, 1)
        n = f[0] | f[1] << 8 | (f[2] << 16 if len(f) > 2 else 0)
        if n // EVERY != last // EVERY:
            print(f'frame {n} ({time.time() - start:.0f} s)', flush=True)
        if n != last:
            moved = time.time()
        elif time.time() - moved > 60:
            print(f'stuck at frame {n}: no progress for 60 s', flush=True)
            print(cmd('r'))
            print(cmd('m 02e0 02fa'))
            print(cmd('d'))
            break
        last = n
        if os.environ.get('PEEK_AT') and os.environ.get('PEEK') and n >= int(os.environ['PEEK_AT']) and not peek0:
            # (PEEK_AT=T: the counters once at tick T, as PEEK0, without sampling: a stretch's own counts are the
            # end's PEEK less these)
            peek0 = True
            lb0 = {l.split()[2][1:]: int(l.split()[1], 16) for l in open(prg[:-4] + '.lbl') if l.startswith('al ')}
            for it in os.environ['PEEK'].split(','):
                nm, ln = it.split(':')
                print(f'PEEK0 {n} {nm} ' + ' '.join(f'{v:02x}' for v in mem(lb0[nm], int(ln))), flush=True)
        if samples and n >= SFROM:
            if DENSE and not dense_on:
                cmd('warp off')
                dense_on = True
                if os.environ.get('PEEK'):  # (the counters where sampling starts: PEEK0, as PEEK at the end)
                    lb0 = {l.split()[2][1:]: int(l.split()[1], 16) for l in open(prg[:-4] + '.lbl') if l.startswith('al ')}
                    for it in os.environ['PEEK'].split(','):
                        nm, ln = it.split(':')
                        print(f'PEEK0 {n} {nm} ' + ' '.join(f'{v:02x}' for v in mem(lb0[nm], int(ln))), flush=True)
            for _ in range(4):  # (a reply can lag one command behind: as in mem)
                m = re.search(r'\n\.;([0-9a-f]{4}) [0-9a-f]{2} [0-9a-f]{2} [0-9a-f]{2} ([0-9a-f]{2}) ', cmd('r'))
                if m:
                    break
            ret, deep = '', ''
            if m:  # the return address on top of the 6502 stack: who called the routine the PC is in
                s6 = int(m.group(2), 16)
                rs = mem(0x101 + s6, min(16, 0xff - s6)) if s6 < 0xfe else []
                if len(rs) >= 2:
                    ret = f'{(rs[0] | rs[1] << 8) - 2:04x}'
                    deep = ''.join(f'{v:02x}' for v in rs)  # (the stack's top 16 bytes: samples.py walks them)
            c = mem(CUR, 1)
            sp = mem(SP, 1)
            k = sp[0] if sp and sp[0] <= 64 else 0
            stk = mem(STK, k) if k else []
            scr = ''
            if GADDR is not None:  # (SAMPLE_SCRIPT=1: the script running and its opcode, a 7th field
                # cur:number:where:opcode, src/engine/vmcore.s's offsets; '-' when none runs)
                g = mem(GADDR + 0x382, 8)
                if len(g) == 8 and g[0] < 16:
                    s = mem(GADDR + g[0] * 18 + 6, 6)
                    if len(s) == 6:
                        scr = f'{g[0]}:{s[0] | s[1] << 8}:{s[5]}:{g[7]:02x}'
                scr = ' ' + (scr or '-')
            if m and c:
                samples.write(f'{n} {m.group(1)} {c[0]} {",".join(map(str, stk)) or "-"} {ret or "-"} {deep or "-"}{scr}\n')
        cmd('x')
    if PROFILE:
        cmd('prof off')
        def drain(c):  # (a long reply: read until the monitor is quiet for 5 s)
            conn.sendall((c + '\n').encode())
            out = b''
            conn.settimeout(5)
            try:
                while True:
                    d = conn.recv(65536)
                    if not d:
                        break
                    out += d
            except socket.timeout:
                pass
            return out.decode(errors='replace')
        drain('')
        open(os.path.join(outdir, 'profile.txt'), 'w').write(drain('prof flat 1000') + drain('prof graph depth 4'))
        print('profile in ' + os.path.join(outdir, 'profile.txt'))
    r = mem(0x02e0, 23)
    st = mem(0x02c2, 9)
    l = mem(0x02a7, 26)  # (the test build's last resources asked for: src/lib/res.c RES_LOG)
    if len(l) == 26:
        print(f'res_get last failed: {l[25]} (1 no entry, 2 no heap, 3/4 read, 5 unpack, 6 CRC)')
        i = l[24] if l[24] <= 21 else 0
        print('the last resources asked for (type/id:disk):',
              ' '.join(f'{l[j]}/{l[j + 1]}:{l[j + 2]}' for j in [(i + 3 * k) % 24 for k in range(8)]))
    n = r[0] | r[1] << 8 | mem(0x02cb, 1)[0] << 16
    fatal, fscript, fpc, fop = r[2], r[3] | r[4] << 8, r[5] | r[6] << 8, r[7]
    tlen = r[8] | r[9] << 8 | r[10] << 16
    overflow, loads, heap, err = r[11], r[12] | r[13] << 8, r[14] | r[15] << 8, r[16]
    tod = r[17:21]
    secs = tod_secs(tod)
    if r[2]:  # a fatal error: the heap's blocks, for a look (heapdump.bin: its bytes)
        mp = open(prg[:-4] + '.map').read()
        hs = int(re.search(r'\b_heap_start\s+([0-9A-F]{6})', mp).group(1), 16)
        hl = r[14] | r[15] << 8
        dump = os.path.join(outdir, 'heapdump.bin')
        cmd(f'save "{dump}" 0 {hs:04x} {hs + hl - 1:04x}', 10)
        time.sleep(1)
    if os.environ.get('PEEK'):  # (PEEK=label:bytes,...: the test build's memory at the end, in hex)
        lb = {l.split()[2][1:]: int(l.split()[1], 16) for l in open(prg[:-4] + '.lbl') if l.startswith('al ')}
        for it in os.environ['PEEK'].split(','):
            nm, ln = it.split(':')
            print(f'PEEK {nm} ' + ' '.join(f'{v:02x}' for v in mem(lb[nm], int(ln))))
    cmd('quit')
    p.wait(timeout=60)
finally:
    if p.poll() is None:
        p.kill()

print(f'{n} frames in {secs:.0f} s of C64 time ({1000 * secs / max(n, 1):.0f} ms a frame; the game runs a frame every '
      f'100 ms), {loads} overlay loads (low 16 bits), heap {heap} bytes, trace {tlen} bytes '
      f'({time.time() - start:.0f} s), C stack {st[0] | st[1] << 8} of 512 bytes used')
if P4 and FROM <= n:  # (the C64 time of the ticks composed: from tick FROM on)
    t0 = tod_secs(st[5:9])
    print(f'composed: ticks {max(FROM, 1)}-{n} in {secs - t0:.1f} s of C64 time, {(secs - t0) / (n - max(FROM, 1) + 1):.3f} s a tick '
          f'(the engine before them: {t0:.1f} s)')
if err:
    print(f'error {err} (1 no REU compare, 2 bad replay, 3 engine_init)')
if overflow:
    print('the trace overflowed')
if fatal:
    print(f'FATAL {fatal} at frame {n + 1} (script {fscript}, pc {fpc}, opcode {fop:02X})')
image = open(reu, 'rb').read()
open(os.path.join(outdir, 'trace.bin'), 'wb').write(image[TRACE:TRACE + tlen])
if P4:
    vlen = st[2] | st[3] << 8 | st[4] << 16
    open(os.path.join(outdir, 'c64.vic'), 'wb').write(image[VIC:VIC + vlen])
    names = ('sprites dropped clashes maxSprites maxWanted dropFrames clashFrames splitBad frames maxGlyphs maxRects '
             'maxVcells maxCov maxCelBytes maxActorW maxCels maxRuns overflow missing actorBegins actorCels celsKept '
             'actorsKept actorsReused picHits').split()  # (src/gfx/compose.h GfxStats)
    g = struct.unpack_from(f'<{len(names)}H', image, GFX_ST)
    print('compose: ' + ', '.join(f'{k} {v}' for k, v in zip(names[3:], g[3:])) + f'; VIC-II states {vlen} bytes')
    if g[17] or g[18]:
        overflow = 1
    c = image[GFX_ST + 0x100:GFX_ST + 0x100 + 288]
    loads = sorted(((c[k] | c[96 + k] << 8 | c[192 + k] << 16, k + 1) for k in range(96)), reverse=True)  # (banks 1-96)
    print('overlay loads by bank (most first): ' + ', '.join(f'{k}: {n}' for n, k in loads[:12] if n) +
          f'; {sum(n for n, _ in loads)} in all')
    with open(os.path.join(outdir, 'loads.txt'), 'w') as out:  # (every bank's: tools/vice/loadbytes.py)
        out.write(''.join(f'{k} {n}\n' for n, k in loads if n))
ours = os.path.join(outdir, 'ours.trace')
subprocess.run([sys.executable, os.path.join(here, '..', 'p3', 'untrace.py'), os.path.join(outdir, 'trace.bin'), ours],
               check=True)
r = subprocess.run([sys.executable, os.path.join(here, '..', 'p3', 'compare.py'), src, ref, ours, frames])
sys.exit(1 if (r.returncode or err or overflow or fatal or n < int(frames)) else 0)
