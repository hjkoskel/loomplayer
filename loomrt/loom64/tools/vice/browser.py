#!/usr/bin/env python3
"""loom64 phase 2 room browser check: runs src/browser in VICE with an emulated 1581. At each
checkpoint (a room's start, middle and end of its scroll) it saves a screenshot, ROOM-CAM.png in
OUTDIR. When the browser asks for a disk ($02F8) the drive first keeps the old disk, then is empty
(both must be refused), then gets the disk asked for. Prints the results ($02E0..).
With --reu, VICE has a 2 MB REU: the browser shows every room twice, and the second pass must read
no sector and ask for no disk (its screenshots get the suffix -2).
  browser.py [--reu] browser.prg OUTDIR loom64-1.d81 loom64-2.d81 ...
GPLv2+."""
import os, re, socket, subprocess, sys, time

args = sys.argv[1:]
reu = args[0] == '--reu'
if reu:
    args = args[1:]
prg = os.path.abspath(args[0])
outdir = os.path.abspath(args[1])
disks = [os.path.abspath(a) for a in args[2:]]
os.makedirs(outdir, exist_ok=True)
for f in os.listdir(outdir):
    if f.endswith('.png'):
        os.remove(os.path.join(outdir, f))
port = 6510 + os.getpid() % 1000
# -initbreak ready: the monitor opens at BASIC's prompt, before the program is loaded, so the test
# flag ($02FA) is set before it runs
p = subprocess.Popen(['x64sc', '-pal', '-warp', '-sounddev', 'dummy', '+confirmonexit', '-drive8type', '1581',
                      '-drive8truedrive', '-autostartprgmode', '1', '-remotemonitor', '-remotemonitoraddress',
                      f'127.0.0.1:{port}', '-initbreak', 'ready', '-8', disks[0], '-autostart', prg]
                     + (['-reu', '-reusize', '2048'] if reu else []),
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


PROMPT = re.compile(rb'\(C:\$[0-9a-f]{4}\) ')
conn, stopped = None, False


def cmd(c, wait=5.0):
    """one monitor command over one connection kept for the whole run. A command sent while the
    C64 runs stops it: the reply starts with a prompt, then the output and the next prompt; while
    it is stopped, the reply is the output and a prompt. "x" lets the C64 run (no reply)."""
    global conn, stopped
    if conn is None:
        conn = socket.create_connection(('127.0.0.1', port), timeout=10)
        stopped = False
    conn.settimeout(wait)
    conn.sendall((c + '\n').encode())
    if c == 'x':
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
    out = cmd(f'm {a:04x} {a + n - 1:04x}')
    vals = []
    for line in out.splitlines():
        if '>C:' in line:
            line = line[line.index('>C:'):]
            # (a short line's ASCII column could pass for bytes: take only as many as are left)
            vals += [int(w, 16) for w in line[9:].split()[:min(16, n - len(vals))]]
    return vals[:n]


def go(*pokes):
    for a, v in pokes:
        cmd(f'> {a:04x} {v:02x}')
    cmd('x')


start = time.time()
attached, status, empty_tested, refused_seen, shots = 1, 1, set(), 0, 0
seen = {}  # (room, camera) -> the room area's CRC in each pass
try:
    for _ in range(50):
        time.sleep(0.5)
        try:
            go((0x02fa, 0x54))
            break
        except OSError:
            pass
    while time.time() - start < 3600:
        time.sleep(0.15)
        st = mem(0x02f7, 3)
        if len(st) < 3:
            cmd('x')
            continue
        if st[0] == 1:
            status = 0
            break
        if st[0] == 2:
            room, cam = mem(0x02f0, 2)
            c = mem(0x02e7, 2)
            seen.setdefault((room, cam), []).append(c[0] | c[1] << 8)
            name = f'{outdir}/{room:02d}-{cam:03d}'
            if os.path.exists(name + '.png'):
                name += '-2'  # the second pass
            cmd(f'screenshot "{name}.png" 2')
            shots += 1
            go((0x02f9, 1))
            continue
        want = st[1]
        if not want or want == attached:
            cmd('x')
            continue
        if want > len(disks):
            print(f'it wants disk {want}; there are {len(disks)}')
            break
        refused = mem(0x02e9, 1)[0]
        if want not in empty_tested:
            print(f'disk {attached} refused when it wants {want}; now an empty drive', flush=True)
            cmd('detach 8')
            empty_tested.add(want)
            refused_seen = refused
            go((0x02f9, 1))
            continue
        if refused == refused_seen:
            cmd('x')
            continue
        cmd(f'attach "{disks[want - 1]}" 8')
        attached = want
        print(f'empty drive refused; disk {want} in ({time.time() - start:.0f} s)', flush=True)
        go((0x02f9, 1))
    cmd(f'screenshot "{outdir}/end.png" 2')
    r = mem(0x02e0, 16)
    rooms, bad, ndisks, refused = r[0] | r[1] << 8, r[2] | r[3] << 8, r[4], r[9]
    sectors, frames, heap = r[10] | r[11] << 8, r[12] | r[13] << 8, r[14] | r[15] << 8
    t = mem(0x02f2, 4)
    banks, pass2 = t[0] | t[1] << 8, t[2] | t[3] << 8
    c = mem(0x02fb, 4)
    crc1, crc2 = c[0] | c[1] << 8, c[2] | c[3] << 8
    print(f'{rooms} rooms shown ({ndisks} disk visits), {bad} failed, {refused} wrong disks refused, '
          f'{shots} screenshots in {outdir} ({time.time() - start:.0f} s)')
    print(f'{sectors} sectors read; loading and drawing took {frames / 50.12:.1f} s of C64 time; heap {heap} bytes')
    if bad:
        print(f'first failure: reason {r[5]} (1 room logic, 2 cel list, 3 background header, 4 a background block), room {r[6]}')
    if reu:
        diff = sorted(k for k, v in seen.items() if len(set(v)) > 1)
        if diff:
            print('room areas that differ between the passes (room, camera):', diff)
        print(f'REU: {banks} banks ({banks * 64} KB); second pass: {pass2} sectors read; '
              f'room areas: CRC {crc1:04x} first pass, {crc2:04x} second ({"equal" if crc1 == crc2 else "DIFFERENT"}, summed over the checkpoints)')
    if status or bad or refused != 2 * (len(disks) - 1):
        status = 1
    if reu and (banks != 32 or pass2 != 0 or rooms != 2 * 73 or crc1 != crc2):
        status = 1
finally:
    p.kill()
sys.exit(status)
