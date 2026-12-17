#!/usr/bin/env python3
"""Runs VICE (x64sc, PAL, warp) on a disk image, waits, then sends monitor commands over the
remote monitor and prints the replies; optionally saves a screenshot. loom64's test helper.
  vicemon.py DISK.d64 SECONDS [--shot OUT.png] [--port N] -- 'm d000 d02e' 'r' ...
GPLv2+."""
import os, socket, subprocess, sys, time

def main():
    args = sys.argv[1:]
    cmds = []
    if '--' in args:
        i = args.index('--')
        args, cmds = args[:i], args[i + 1:]
    disk, secs = args[0], float(args[1])
    shot = port = None
    port = 6510 + os.getpid() % 1000
    if '--shot' in args:
        shot = args[args.index('--shot') + 1]
    p = subprocess.Popen(['x64sc', '-pal', '-warp', '-sounddev', 'dummy', '+confirmonexit',
                          '-remotemonitor', '-remotemonitoraddress', f'127.0.0.1:{port}',
                          '-autostart', disk], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        time.sleep(secs)
        s = socket.create_connection(('127.0.0.1', port), timeout=5)
        def send(c):
            s.sendall((c + '\n').encode())
            out = b''
            s.settimeout(1.5)
            try:
                while True:
                    d = s.recv(65536)
                    if not d:
                        break
                    out += d
            except socket.timeout:
                pass
            return out.decode(errors='replace')
        send('')
        for c in cmds:
            print(f'> {c}')
            print(send(c))
        if shot:
            send(f'screenshot "{os.path.abspath(shot)}" 2')
        send('quit')
    finally:
        time.sleep(0.5)
        p.kill()

main()
