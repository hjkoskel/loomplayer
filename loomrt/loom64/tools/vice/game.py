#!/usr/bin/env python3
"""loom64 game check (LOOM64PLAYABLE.md step 1): boots the game's test build (src/game/main.c -DGAME_REPLAY)
from its own disk 1 in VICE (warp, PAL, an emulated 1581, a 2 MB REU), as a player would: disk 1's boot
file, the overlay banks from disk 1's LOOM64.OVL into the REU (the REU image holds only the replay and
the tick to stop at, nothing of the program). The game plays the replay to tick TICKS and stops with the
picture shown; the screenshot must equal loomrt's C64 picture of that tick (cmpshot.py). Its VIC-II
state then (OUTDIR/c64.vic) is for tools/p4/viccmp.py.

  game.py DISK1.d81 REPLAY.bin TICKS REF.rgb OUTDIR [DISK2.d81 ...]

REF.rgb: loomrun's picture of tick TICKS (--rgb-frames TICKS TICKS: a 6-byte header, then 320x200 rgb24).

Prints the real time the start-up took (to the first tick) and the progress.

DISKTEST=T (LOOM64PLAYABLE.md step 4): at tick T the drive is emptied and the game made to ask for its disk
again (src/game/main.c FORGET); the first request gets disk 2 (the wrong one), the second disk 1. Both
must be refused before it, and the run must still equal loomrt to TICKS. Screenshots of the requests:
OUTDIR/ask-empty.png, OUTDIR/ask-wrong.png. GPLv2+."""
import os
import re
import socket
import struct
import subprocess
import sys
import time

REPLAY, STOP_AT, VIC_OUT = 0x1E4000, 0x1FFF00, 0x1F1000  # (src/game/main.c)
REU_SIZE = 2 << 20

disk1, replay, ticks, ref, outdir = sys.argv[1:6]
disks = [os.path.abspath(disk1)] + [os.path.abspath(d) for d in sys.argv[6:]]
ticks = int(ticks)
os.makedirs(outdir, exist_ok=True)
here = os.path.dirname(os.path.abspath(__file__))

image = bytearray(REU_SIZE)
rp = open(replay, 'rb').read()
assert REPLAY + len(rp) <= 0x1F0000, 'the replay reaches the display stage'
image[REPLAY:REPLAY + len(rp)] = rp
image[STOP_AT:STOP_AT + 2] = struct.pack('<H', ticks)
reu = os.path.join(outdir, 'reu.img')
open(reu, 'wb').write(image)

with socket.socket() as s_:
    s_.bind(('127.0.0.1', 0))
    port = s_.getsockname()[1]
p = subprocess.Popen(['x64sc', '-pal', '-warp', '-sounddev', 'dummy', '+confirmonexit', '-drive8type', '1581',
                      '-drive8truedrive', '-remotemonitor', '-remotemonitoraddress', f'127.0.0.1:{port}',
                      '-reu', '-reusize', str(REU_SIZE >> 10), '-reuimage', reu, '-reuimagerw', '-autostart', disks[0]],
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

PROMPT = re.compile(rb'\(C:\$[0-9a-f]{4}\) ')
conn, stopped = None, False


def cmd(c, wait=5.0):
    """a monitor command (as p3.py)"""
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
    """n bytes from a (each reply line checked by its address, as p3.py)"""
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
attached, last, moved, first_at = 1, 0, time.time(), None
disktest, dstage = int(os.environ.get('DISKTEST', '0')), 0
barshot = None  # (BARSHOT=1: a screenshot of the load bar, OUTDIR/bar.png, the first time a poll finds it showing)
if os.environ.get('BARSHOT'):
    _lb = {l.split()[2][1:]: int(l.split()[1], 16) for l in open(os.path.join(os.path.dirname(os.path.abspath(disk1)), 'gametest.lbl')) if l.startswith('al ')}
    barshot = (_lb['_ui_bars'], _lb['_res_load_total'])
    bars_seen = 0
ok = None
try:
    for _ in range(50):
        time.sleep(0.5)
        try:
            cmd('x')
            break
        except OSError:
            pass
    while True:
        time.sleep(0.02 if barshot else 1.0)
        st = mem(0x02f7, 2)
        if len(st) < 2:
            cmd('x')
            continue
        if st[0] == 1:
            break
        want = st[1]
        if barshot:
            b, t = mem(barshot[0], 1), mem(barshot[1], 2)
            new = b and b[0] != bars_seen
            if b:
                bars_seen = b[0]
            if new and len(t) == 2 and (t[0] or t[1]) and any(mem(0x02e0, 2)):  # (a new bar, still loading, once the picture shows)
                cmd(f'screenshot "{os.path.join(outdir, "bar.png")}" 2')
                print('the load bar: bar.png', flush=True)
                if os.environ.get('BARDBG'):
                    print('tick', mem(0x02e0, 2), 'total/done', mem(barshot[1], 4), 'd011', mem(0xd011, 1), 'd020', mem(0xd020, 2),
                          'row0 cells 1-4 lines', mem(0xe008, 32), 'scr', mem(0xc000, 8), flush=True)
                barshot = None
            cmd('x')
        if disktest and dstage in (1, 2) and want:  # (the disk-request check: wrong disks first)
            time.sleep(0.5)
            cmd(f'screenshot "{os.path.join(outdir, "ask-empty.png" if dstage == 1 else "ask-wrong.png")}" 2')
            time.sleep(0.5)
            attached = 2 if dstage == 1 else 1
            cmd(f'attach "{disks[attached - 1]}" 8')
            print(f'request {dstage} (wants disk {want}): disk {attached} in', flush=True)
            dstage += 1
            go((0x02f9, 1))
            continue
        if want and want != attached:
            if want > len(disks):
                w = mem(0x02f5, 2)
                print(f'it wants disk {want} for resource {w[0]}/{w[1]}; there are {len(disks)}')
                break
            cmd(f'attach "{disks[want - 1]}" 8')
            attached = want
            print(f'disk {want} in', flush=True)
            go((0x02f9, 1))
            continue
        if want:
            go((0x02f9, 1))
            continue
        f = mem(0x02e0, 2)
        n = f[0] | f[1] << 8
        if disktest and dstage == 0 and n >= disktest:
            cmd('detach 8')
            print(f'tick {n}: the drive emptied, the game asks for its disk again', flush=True)
            dstage = 1
            go((0x02fa, 1))
            continue
        if n and first_at is None and os.environ.get('BREAKZP'):  # (stop where the CPU runs into page 0 or 1, or top RAM: a crash)
            cmd('break exec 0000 01ff')
            cmd('break exec ff40 fff9')
            cmd('x')
        if n and first_at is None:
            first_at = time.time()
            print(f'tick 1 after {first_at - start:.0f} s', flush=True)
        if n // 50 != last // 50:
            print(f'tick {n} ({time.time() - start:.0f} s)', flush=True)
        if n != last:
            moved = time.time()
        elif time.time() - moved > (600 if not n else 120):
            print(f'stuck at tick {n}', flush=True)
            cmd('r')  # (a reply to an earlier command can still be pending: ask twice)
            for _ in range(6):  # (samples: the CPU, the top of the stack; BREAKZP=1 stops at a crash's start)
                for _ in range(4):
                    r = re.search(r'\.;([0-9a-f]{4}) ([0-9a-f]{2}) ([0-9a-f]{2}) ([0-9a-f]{2}) ([0-9a-f]{2}) ([0-9a-f]{2}) ([0-9a-f]{2}) ([01]{8})', cmd('r'), re.I)
                    if r:
                        break
                if r:
                    sp = int(r.group(5), 16)
                    top = mem(0x0100 + sp + 1, 12)
                    print('pc', r.group(1), 'sp', r.group(5), 'flags', r.group(8), 'stack', ' '.join(f'{v:02x}' for v in top), flush=True)
                cmd('x')
                time.sleep(0.15)
            break
        last = n
        cmd('x')
    r = mem(0x02e0, 17)
    n = r[0] | r[1] << 8
    fatal, err = r[2], r[16]
    busy = (r[8] | r[9] << 8 | r[10] << 16 | r[11] << 24) * 64 / (63 * 312)  # (src/game/main.c R_BUSY: the replay build's, in 64 cycles)
    print(f'C64 time the ticks worked: {busy:.0f} frames, {busy / 50.125:.1f} s')
    if os.environ.get('PEEK'):  # (PEEK=label:bytes,...: memory at the end, in hex, by the build's labels)
        lbf = os.environ.get('PEEK_LBL') or os.path.join(os.path.dirname(os.path.abspath(sys.argv[1])), 'gametest.lbl')
        lb = {l.split()[2][1:]: int(l.split()[1], 16) for l in open(lbf) if l.startswith('al ')}
        for it in os.environ['PEEK'].split(','):
            nm, ln = it.split(':')
            print(f'PEEK {nm} ' + ' '.join(f'{v:02x}' for v in mem(lb[nm], int(ln))))
    print(f'stopped after tick {n} ({time.time() - start:.0f} s)' +
          (f'; FATAL {fatal}: script {r[3] | r[4] << 8} pc {r[5] | r[6] << 8:#06x} opcode {r[7]:#04x}' if fatal else '') +
          (f'; error {err}' if err else ''))
    if n == ticks and not fatal and not err:
        shot = os.path.join(outdir, f'tick{ticks}.png')
        cmd(f'screenshot "{shot}" 2')
        time.sleep(1)
        refppm = os.path.join(outdir, f'ref{ticks}.ppm')  # (REF.rgb: loomrun --rgb-frames, a 6-byte header)
        open(refppm, 'wb').write(b'P6\n320 200\n255\n' + open(ref, 'rb').read()[6:6 + 320 * 200 * 3])
        res = subprocess.run([sys.executable, os.path.join(here, 'cmpshot.py'), shot, refppm,
                              os.path.join(outdir, f'diff{ticks}.ppm')], capture_output=True, text=True)
        print(res.stdout.strip())
        ok = res.returncode == 0
    else:
        ok = False
finally:
    try:
        cmd('quit')
    except OSError:
        pass
    try:
        p.wait(timeout=10)
    except subprocess.TimeoutExpired:
        p.kill()
if os.path.exists(reu) and ok is not None:  # the VIC-II state at the stop, as tools/p4/viccmp.py reads them
    img = open(reu, 'rb').read()
    v = img[VIC_OUT:VIC_OUT + 4 + 16 + 10000]
    if v[4:12] == b'LOOMVIC2':
        ns, ne = v[4 + 11], v[4 + 12]
        n = 4 + 16 + 10000 + ns * 64 + ne * 8
        open(os.path.join(outdir, 'c64.vic'), 'wb').write(img[VIC_OUT:VIC_OUT + n])
        print(f'the VIC-II state of tick {struct.unpack("<I", v[:4])[0]}: {outdir}/c64.vic')
sys.exit(0 if ok else 1)
