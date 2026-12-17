#!/usr/bin/env python3
"""loom64 phase 1 check: boots disk 1 (the p1check program) in VICE and inserts the disks it asks
for ($02F8) until it has finished ($02F7), then prints its results ($02E0..).
  p1check.py [--tde] loom64-1.d81 loom64-2.d81 ...   (or .d64 images)
Drive 8 is a 1581 for D81 images, a 1541 for D64s. Without --tde the drive is VICE's virtual one
(fast); --tde emulates the real drive. GPLv2+."""
import os, socket, subprocess, sys, time

args = sys.argv[1:]
tde = '--tde' in args
disks = [os.path.abspath(a) for a in args if a != '--tde']
port = 6510 + os.getpid() % 1000
drive = ['-drive8type', '1581' if disks[0].lower().endswith('.d81') else '1541']
drive += ['-drive8truedrive'] if tde else ['+drive8truedrive', '-busdevice8']
p = subprocess.Popen(['x64sc', '-pal', '-warp', '-sounddev', 'dummy', '+confirmonexit', *drive, '-remotemonitor',
                      '-remotemonitoraddress', f'127.0.0.1:{port}', '-autostart', disks[0]],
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

start = time.time()
attached, status = 1, 1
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
        if want and want != attached:
            if want > len(disks):
                print(f'it wants disk {want}; there are {len(disks)}')
                break
            cmd(f'attach "{disks[want - 1]}" 8')
            cmd('x')
            attached = want
            print(f'disk {want} in ({time.time() - start:.0f} s)', flush=True)
            time.sleep(1)
            cmd('> 02f9 01')
            cmd('x')
    r = mem(0x02e0, 14)
    ok, bad, ndisks = r[0] | r[1] << 8, r[2] | r[3] << 8, r[4]
    nbytes = r[10] | r[11] << 8 | r[12] << 16 | r[13] << 24
    print(f'{ndisks} disks checked: {ok} resources fine, {bad} failed, {nbytes} bytes unpacked ({time.time() - start:.0f} s)')
    if bad:
        print(f'first failure: disk {r[5]} type {r[6]} id {r[7]} reason {r[8]} (1 read, 2 length, 3 unpack, 4 CRC, 5 index)')
    if status or bad or ndisks != len(disks):
        status = 1
finally:
    p.kill()
sys.exit(status)
