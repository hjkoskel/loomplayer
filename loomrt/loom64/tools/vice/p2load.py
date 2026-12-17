#!/usr/bin/env python3
"""loom64 phase 2 loader check: runs src/p2load (the fast loader reading every resource) in VICE with
an emulated 1581 (the drive code needs the real drive) and changes disks when it asks ($02F8).
Before the right disk goes in, the drive is first left with the previous disk and then empty: both
must be refused. Prints the results ($02E0..) and the loader's speed in C64 time.
  p2load.py p2load.prg loom64-1.d81 loom64-2.d81 ...
GPLv2+."""
import os, socket, subprocess, sys, time

prg = os.path.abspath(sys.argv[1])
disks = [os.path.abspath(a) for a in sys.argv[2:]]
port = 6510 + os.getpid() % 1000
p = subprocess.Popen(['x64sc', '-pal', '-warp', '-sounddev', 'dummy', '+confirmonexit', '-drive8type', '1581',
                      '-drive8truedrive', '-autostartprgmode', '1', '-remotemonitor', '-remotemonitoraddress',
                      f'127.0.0.1:{port}', '-8', disks[0], '-autostart', prg],
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def cmd(c):
    s = socket.create_connection(('127.0.0.1', port), timeout=10)
    s.settimeout(0.7)
    s.sendall((c + '\n').encode())
    out = b''
    try:
        while True:
            d = s.recv(65536)
            if not d:
                break
            out += d
    except socket.timeout:
        pass
    s.close()
    return out.decode(errors='replace')


def mem(a, n):
    out = cmd(f'm {a:04x} {a + n - 1:04x}')
    cmd('x')
    vals = []
    for line in out.splitlines():
        if '>C:' in line:  # (the first line also carries the monitor's prompt)
            line = line[line.index('>C:'):]
            vals += [int(w, 16) for w in line[9:].split()[:16] if len(w) == 2]
    return vals[:n]


def ready():
    cmd('> 02f9 01')
    cmd('x')


start = time.time()
attached, status, empty_tested, refused_seen = 1, 1, set(), 0
try:
    time.sleep(3)
    while time.time() - start < 3600:
        time.sleep(1)
        st = mem(0x02f7, 3)
        if len(st) < 3:
            continue
        if st[0] == 1:
            status = 0
            break
        want = st[1]
        if not want or want == attached:
            continue
        if want > len(disks):
            print(f'it wants disk {want}; there are {len(disks)}')
            break
        refused = mem(0x02e9, 1)[0]
        if want not in empty_tested:
            # it refused the previous disk; now try an empty drive
            print(f'disk {attached} refused when it wants {want}; now an empty drive', flush=True)
            cmd('detach 8')
            cmd('x')
            empty_tested.add(want)
            refused_seen = refused
            time.sleep(1)
            ready()
            continue
        if refused == refused_seen:
            continue  # still trying the empty drive
        cmd(f'attach "{disks[want - 1]}" 8')
        cmd('x')
        attached = want
        print(f'empty drive refused; disk {want} in ({time.time() - start:.0f} s)', flush=True)
        time.sleep(1)
        ready()
    r = mem(0x02e0, 21)
    ok, bad, ndisks, refused = r[0] | r[1] << 8, r[2] | r[3] << 8, r[4], r[9]
    unpacked = r[10] | r[11] << 8 | r[12] << 16 | r[13] << 24
    read = r[14] | r[15] << 8 | r[16] << 16 | r[17] << 24
    jiffies = r[18] | r[19] << 8 | r[20] << 16
    print(f'{ndisks} disks checked: {ok} resources fine, {bad} failed, {unpacked} bytes unpacked, '
          f'{refused} wrong disks refused ({time.time() - start:.0f} s)')
    if jiffies:
        print(f'loader: {read} bytes read in {jiffies / 60:.1f} s of C64 time: {read / (jiffies / 60):.0f} bytes/s')
    if bad:
        print(f'first failure: disk {r[5]} type {r[6]} id {r[7]} reason {r[8]} (1 read, 2 length, 3 unpack, 4 CRC, 5 index, 6 random access)')
    if status or bad or ndisks != len(disks) or refused != 2 * (len(disks) - 1):
        status = 1
finally:
    p.kill()
sys.exit(status)
