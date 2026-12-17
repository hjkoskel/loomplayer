#!/usr/bin/env python3
"""loom64 phase 0 check: runs the spike disk in VICE, screenshots every frame the viewer shows
(pressing space in between) and compares each with loomrt's render (cmpshot.py).
  spikeshots.py SPIKE.d64 OUTDIR FRAME.ppm...
GPLv2+."""
import os, socket, subprocess, sys, time

disk, outdir, ppms = sys.argv[1], sys.argv[2], sys.argv[3:]
port = 6510 + os.getpid() % 1000
here = os.path.dirname(os.path.abspath(__file__))
p = subprocess.Popen(['x64sc', '-pal', '-warp', '-sounddev', 'dummy', '+confirmonexit', '-remotemonitor',
                      '-remotemonitoraddress', f'127.0.0.1:{port}', '-autostart', disk],
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

def cmd(c):
    s = socket.create_connection(('127.0.0.1', port), timeout=10)
    s.settimeout(1.0)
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

def wait_frame(n):
    # the viewer counts shown frames at $02fc (display.s); wait until frame n is up and running
    for _ in range(600):
        time.sleep(0.5)
        out = cmd('m 02fc 02fc')
        cmd('x')
        if f'C:02fc  {n:02x}' in out:
            time.sleep(1.0)
            return True
    return False

fails = 0
try:
    for k, ppm in enumerate(ppms):
        if not wait_frame(k + 1):
            print(f'frame {k}: never shown')
            fails += 1
            break
        shot = os.path.join(outdir, f'vice{k}.png')
        cmd(f'screenshot "{os.path.abspath(shot)}" 2')
        cmd('x')
        r = subprocess.run([sys.executable, os.path.join(here, 'cmpshot.py'), shot, ppm,
                            os.path.join(outdir, f'diff{k}.ppm')], capture_output=True, text=True)
        print(f'{os.path.basename(ppm)}: {r.stdout.strip()}')
        fails += r.returncode != 0
        cmd('> 02fb 01')  # the next frame
        cmd('x')
finally:
    p.kill()
sys.exit(1 if fails else 0)
