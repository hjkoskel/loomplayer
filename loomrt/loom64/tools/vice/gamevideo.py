#!/usr/bin/env python3
"""loom64 playthrough video: records the game's test build (src/game/main.c -DGAME_REPLAY) as it plays a replay
in VICE (PAL, an emulated 1581, a 2 MB REU), frame by frame, as the C64 shows it: the real speed, the load
bar, the disk swaps, the picture being composed. The VICE counterpart of tools/playvideo.py (loomrt).

  gamevideo.py DISK1.d81 REPLAY.bin TICKS OUT.mkv [--disk DISK2.d81 ...] [--input INPUT] [--last LAST.ppm]
               [--scale N] [--square] [--no-border] [--crf N] [--preset P] [--keyint S] [--no-sound] [--frames-log LOG]

TICKS: the tick to stop at (0: the replay's end). INPUT (loomrt's tests/play/*.input, which the replay was made
from): a chapter for each "# checkpoint NAME at frame F" that is reached (loomrt's frame F is the game's tick F).
LAST.ppm: the last frame (with the border), for tools/vice/cmpshot.py against loomrun's picture of tick TICKS.

How: VICE runs with its binary monitor and a checkpoint on the display interrupt's frame count (irq_frames,
written once a frame at the frame's end, line 252, src/game/irq.s), so it stops after every frame is drawn.
At each stop it reads the screen (504x312, all borders: the binary monitor's display get), the emulated clock
(the text monitor's stopwatch: interrupts are off for parts of the start-up, so a frame's number comes from the
clock, not from the count of stops; a frame without a stop repeats the one before), and the game's state
($02E0-$02FA, src/game/main.c: the tick, the disk wanted, stopped; a disk request is answered as game.py does).
Out: H.264 + AAC in Matroska (or MP4 by OUT's name), 50.12 fps (PAL: 985248 / 19656), nearest-neighbour
scaling, a keyframe a second, a chapter per checkpoint and a subtitle track (off by default) with the tick and
the C64 time.

The sound: VICE's wav sound device (written, not played), switched on at the first frame, so picture and sound
start together; it is sample-exact to the frames (ticks 1-50: 52.565 s of sound for 52.569 s of picture). VICE
writes no sound in warp, so with sound the game runs at the real speed once main starts (the boot in warp):
about 1.5x the C64 time it records. --no-sound keeps warp on (about 3x faster than that); its frames equal
the real-speed run's, clock and picture (checked at ticks 1-50: VICE skips no drawing in warp here).

The video is derived from your game data: keep it local (build/ is ignored). GPLv2+."""
import argparse
import os
import re
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time
import zlib

import numpy as np

REPLAY, STOP_AT = 0x1E4000, 0x1FFF00  # (src/game/main.c, as tools/vice/game.py)
REU_SIZE = 2 << 20
CLOCK, FRAME = 985248, 63 * 312  # PAL: cycles a second, cycles a frame
FULL_W, FULL_H, INNER_X, INNER_Y = 504, 312, 136, 51  # VICE's x64sc PAL canvas, the 320x200 window in it
BORDER_X, BORDER_TOP, BORDER_BOTTOM = 32, 35, 37  # VICE's "normal" borders: 384x272
STATUS = 0x02E0  # .. $02FA: R_FRAMES (the tick) at +0, STATE +$17, WANT +$18, ACK +$19 (src/game/main.c)


def free_port():
    with socket.socket() as s:
        s.bind(('127.0.0.1', 0))
        return s.getsockname()[1]


def connect(port, tries=100):
    for _ in range(tries):
        try:
            return socket.create_connection(('127.0.0.1', port), timeout=60)
        except OSError:
            time.sleep(0.1)
    raise SystemExit(f'VICE did not open its monitor on port {port}')


class MonError(Exception):
    pass


class Binmon:
    """VICE's binary monitor (API 2)"""
    STOPPED, RESUMED = 0x62, 0x63

    def __init__(self, port):
        self.s = connect(port)
        self.rid = 0
        self.stopped = False

    def _recvn(self, n):
        b = bytearray()
        while len(b) < n:
            d = self.s.recv(min(n - len(b), 1 << 20))
            if not d:
                raise SystemExit('VICE closed the binary monitor')
            b += d
        return bytes(b)

    def _read(self):
        _, _, ln, rt, err, rid = struct.unpack('<BBIBBI', self._recvn(12))
        body = self._recvn(ln)
        if rt == self.STOPPED:
            self.stopped = True
        elif rt == self.RESUMED:
            self.stopped = False
        return rt, err, rid, body

    def req(self, cmd, body=b''):
        self.rid += 1
        self.s.sendall(struct.pack('<BBIIB', 2, 2, len(body), self.rid, cmd) + body)
        while True:
            rt, err, rid, b = self._read()
            if rid == self.rid:
                if err:
                    raise MonError(f'binary monitor command {cmd:#04x}: error {err:#04x}')
                return b

    def wait_stop(self):
        while not self.stopped:
            self._read()

    def resume(self):
        self.req(0xAA)
        self.stopped = False

    def banks(self):
        b = self.req(0x82)
        n, o, out = struct.unpack_from('<H', b)[0], 2, {}
        for _ in range(n):
            size = b[o]
            bid, nl = struct.unpack_from('<HB', b, o + 1)
            out[b[o + 4:o + 4 + nl].decode()] = bid
            o += size + 1
        return out

    def mem(self, a, n, bank):
        b = self.req(0x01, struct.pack('<BHHBH', 0, a, a + n - 1, 0, bank))
        return b[2:2 + n]

    def poke(self, a, data, bank):
        self.req(0x02, struct.pack('<BHHBH', 0, a, a + len(data) - 1, 0, bank) + bytes(data))

    def checkpoint(self, a, op, temporary=False):
        """op: 2 a store, 4 an execution"""
        self.req(0x12, struct.pack('<HHBBBB', a, a, 1, 1, op, int(temporary)))

    def resource(self, name, value):
        n, v = name.encode(), value.encode()
        self.req(0x52, bytes([0, len(n)]) + n + bytes([len(v)]) + v)  # (a string resource)

    def palette(self):
        b = self.req(0x91, b'\x00')
        n = struct.unpack_from('<H', b)[0]
        pal = np.zeros((256, 3), np.uint8)
        for i in range(n):
            pal[i] = list(b[2 + i * 4 + 1:2 + i * 4 + 4])
        return pal

    def display(self):
        b = self.req(0x84, b'\x00\x00')
        hdr, w, h, ox, oy, iw, ih, bpp, ln = struct.unpack_from('<IHHHHHHBI', b)
        if (w, h, ox, oy, iw, ih, bpp) != (FULL_W, FULL_H, INNER_X, INNER_Y, 320, 200, 8):
            raise SystemExit(f'an unexpected VICE canvas: {w}x{h}, window {iw}x{ih} at {ox},{oy}, {bpp} bpp')
        return np.frombuffer(b, np.uint8, w * h, 4 + hdr).reshape(h, w)


class Textmon:
    """VICE's remote (text) monitor: the stopwatch and attach, which the binary monitor lacks. Used only while the
    binary monitor holds the machine stopped. VICE also writes to it unasked (a checkpoint's hit, a prompt), so
    each command first drains what is waiting and then reads until its own answer and a prompt."""
    PROMPT = re.compile(rb'\(C:\$[0-9a-f]{4}\) ')

    def __init__(self, port):
        self.s = connect(port)

    def _drain(self):
        self.s.setblocking(False)
        try:
            while self.s.recv(65536):
                pass
        except BlockingIOError:
            pass
        finally:
            self.s.setblocking(True)

    def cmd(self, c, answer=None):
        """c's output: the text up to the prompt after answer (a pattern), or after anything"""
        self._drain()
        self.s.sendall((c + '\n').encode())
        want = re.compile(answer.encode() + rb'.*?\(C:\$[0-9a-f]{4}\) ' if answer else self.PROMPT.pattern, re.S)
        out = b''
        while not want.search(out):
            d = self.s.recv(65536)
            if not d:
                raise SystemExit('VICE closed the remote monitor')
            out += d
        return out.decode(errors='replace')

    def clock(self):
        return int(re.search(r'Stopwatch:\s+(\d+)', self.cmd('sw', r'Stopwatch:\s+\d+')).group(1))


def ts(sec, sep='.'):
    ms = int(round(sec * 1000))
    return f"{ms // 3600000:02d}:{ms // 60000 % 60:02d}:{ms // 1000 % 60:02d}{sep}{ms % 1000:03d}"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('disk1')
    ap.add_argument('replay')
    ap.add_argument('ticks', type=int)
    ap.add_argument('out')
    ap.add_argument('--disk', action='append', default=[], help='disk 2 (and on), for the game\'s disk requests')
    ap.add_argument('--input', help="loomrt's input the replay came from: chapters at its checkpoints")
    ap.add_argument('--last', help='write the last frame here (PPM, with the border)')
    ap.add_argument('--lbl', help='the build\'s labels (default: DISK1\'s folder/gametest.lbl)')
    ap.add_argument('--scale', type=int, default=3, help='pixel scale, nearest neighbour (default 3)')
    ap.add_argument('--square', action='store_true', help='square pixels (default: the PAL C64\'s, 0.9365:1)')
    ap.add_argument('--no-border', action='store_true', help='only the 320x200 window')
    ap.add_argument('--crf', type=int, default=18)
    ap.add_argument('--preset', default='veryfast')
    ap.add_argument('--keyint', type=float, default=1.0, help='seconds between keyframes (default 1)')
    ap.add_argument('--no-sound', action='store_true', help='no sound, VICE in warp all the way (much faster)')
    ap.add_argument('--frames-log', help='write each video frame\'s clock, tick and picture hash here')
    args = ap.parse_args()
    if not shutil.which('ffmpeg') or not shutil.which('x64sc'):
        raise SystemExit('needs ffmpeg and VICE (x64sc)')

    lbl = args.lbl or os.path.join(os.path.dirname(os.path.abspath(args.disk1)), 'gametest.lbl')
    labels = {l.split()[2].lstrip('.'): int(l.split()[1], 16) for l in open(lbl) if l.startswith('al ')}
    irq_frames = labels['_irq_frames']
    disks = [os.path.abspath(args.disk1)] + [os.path.abspath(d) for d in args.disk]
    checkpoints = []
    if args.input:
        checkpoints = [(n, int(f)) for n, f in re.findall(r'^# checkpoint (.+) at frame (\d+) room \d+$',
                                                          open(args.input).read(), re.M)]
    out = os.path.abspath(args.out)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    if args.no_border:
        x0, y0, w, h = INNER_X, INNER_Y, 320, 200
    else:
        x0, y0, w, h = INNER_X - BORDER_X, INNER_Y - BORDER_TOP, 320 + 2 * BORDER_X, 200 + BORDER_TOP + BORDER_BOTTOM

    with tempfile.TemporaryDirectory(prefix='.gamevideo-', dir=os.path.dirname(out)) as tmp:
        image = bytearray(REU_SIZE)
        rp = open(args.replay, 'rb').read()
        assert REPLAY + len(rp) <= 0x1F0000, 'the replay reaches the display stage'
        image[REPLAY:REPLAY + len(rp)] = rp
        image[STOP_AT:STOP_AT + 2] = struct.pack('<H', args.ticks)
        reu = os.path.join(tmp, 'reu.img')
        open(reu, 'wb').write(image)
        wav = os.path.join(tmp, 'sound.wav')
        video = os.path.join(tmp, 'video.mkv')

        bport, tport = free_port(), free_port()
        vice = subprocess.Popen(
            ['x64sc', '-pal', '-warp', '-sounddev', 'dummy',
             '+confirmonexit', '-drive8type', '1581', '-drive8truedrive',
             '-binarymonitor', '-binarymonitoraddress', f'ip4://127.0.0.1:{bport}',
             '-remotemonitor', '-remotemonitoraddress', f'127.0.0.1:{tport}',
             '-reu', '-reusize', str(REU_SIZE >> 10), '-reuimage', reu, '-reuimagerw', '-autostart', disks[0]],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        fps = f'{CLOCK}/{FRAME}'
        sar = '1/1' if args.square else '1873/2000'
        enc = subprocess.Popen(
            ['ffmpeg', '-v', 'error', '-y', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', f'{w}x{h}', '-framerate', fps,
             '-i', '-', '-vf', f'scale={w * args.scale}:{h * args.scale}:flags=neighbor,setsar={sar}',
             '-c:v', 'libx264', '-preset', args.preset, '-crf', str(args.crf), '-pix_fmt', 'yuv420p',
             '-g', str(max(1, round(args.keyint * CLOCK / FRAME))), video],
            stdin=subprocess.PIPE)

        bm = tm = None
        frames = []  # per video frame: (clock, tick)
        log = open(args.frames_log, 'w') if args.frames_log else None
        start, filled, stops = time.time(), 0, 0
        result = None
        try:
            time.sleep(0.5)
            bm = Binmon(bport)
            bm.req(0x81)  # (the info command: any command stops the machine)
            bm.wait_stop()
            tm = Textmon(tport)
            banks = bm.banks()
            ram = banks.get('ram', 0)
            pal = bm.palette()
            bm.checkpoint(labels['_main'], 4, temporary=True)  # (not before: the KERNAL loads the game over irq_frames)
            bm.resume()
            bm.wait_stop()
            bm.checkpoint(irq_frames, 2)
            if not args.no_sound:  # (VICE records no sound in warp: the game runs at the real speed)
                tm.cmd('warp off')
            print(f'the game started after {time.time() - start:.0f} s', flush=True)
            bm.resume()
            c0, prev, attached, last_tick, moved, tail = None, None, 1, -1, time.time(), None
            while True:
                bm.wait_stop()
                stops += 1
                clock = tm.clock()
                st = bm.mem(STATUS, 0x1B, ram)
                tick, state, want = st[0] | st[1] << 8, st[0x17], st[0x18]
                pic = pal[bm.display()[y0:y0 + h, x0:x0 + w]].tobytes()
                if c0 is None:  # the first frame: the sound starts with it
                    c0 = clock
                    if not args.no_sound:  # (VICE's wav device as the sound device: written, not played)
                        bm.resource('SoundDeviceArg', wav)
                        bm.resource('SoundDeviceName', 'wav')
                    print(f'the first frame after {time.time() - start:.0f} s (C64 clock {clock})', flush=True)
                k = round((clock - c0) / FRAME)
                if k >= len(frames):
                    while len(frames) < k:  # (frames without a stop: interrupts off; the picture before)
                        enc.stdin.write(prev)
                        frames.append(frames[-1])
                        filled += 1
                    enc.stdin.write(pic)
                    frames.append((clock, tick))
                    if log:
                        log.write(f'{k} {clock - c0} {tick} {zlib.crc32(pic):08x}\n')
                prev = pic
                if tick // 100 != last_tick // 100 and tick:
                    print(f'tick {tick}: {len(frames)} frames, {(clock - c0) / CLOCK:.0f} s of C64 time '
                          f'({time.time() - start:.0f} s)', flush=True)
                if tick != last_tick:
                    last_tick, moved = tick, time.time()
                elif time.time() - moved > 600:
                    print(f'stuck at tick {tick}', flush=True)
                    result = False
                    break
                if state == 1 and tail is None:  # (stopped: the stop tick, the replay's end or a fatal error)
                    fatal, err = st[2], st[0x10]
                    print(f'stopped after tick {tick}' + (f'; FATAL {fatal}' if fatal else '') +
                          (f'; error {err}' if err else ''), flush=True)
                    result = not fatal and not err and (not args.ticks or tick == args.ticks)
                    tail = len(frames) + round(CLOCK / FRAME)  # (a second more of real frames: the last compose's
                    # sprites show only from the next frame's end, when the interrupt swaps its table in)
                if tail is not None and len(frames) >= tail:
                    break
                if want:  # (a disk request: the disk it wants, then the acknowledgement, as tools/vice/game.py)
                    if want != attached:
                        if want > len(disks):
                            print(f'it wants disk {want}; there are {len(disks)} (--disk)', flush=True)
                            result = False
                            break
                        tm.cmd(f'attach "{disks[want - 1]}" 8')
                        attached = want
                        print(f'tick {tick}: disk {want} in', flush=True)
                    bm.poke(STATUS + 0x19, [1], ram)
                bm.resume()
            if args.last and prev:
                with open(args.last, 'wb') as f:
                    f.write(f'P6\n{w} {h}\n255\n'.encode() + prev)
            if bm and bm.stopped:
                bm.resource('SoundDeviceName', 'dummy')  # (the WAV closed, its header written)
        finally:
            enc.stdin.close()
            enc.wait()
            if log:
                log.close()
            try:
                if bm:
                    bm.req(0xBB)  # quit
            except (OSError, SystemExit, MonError):
                pass
            try:
                vice.wait(timeout=10)
            except subprocess.TimeoutExpired:
                vice.kill()
        if not frames:
            raise SystemExit('no frames')
        n = len(frames)
        sec = n * FRAME / CLOCK
        print(f'{n} frames ({filled} repeated: interrupts off), {sec:.1f} s; {stops} stops in {time.time() - start:.0f} s',
              flush=True)

        # the chapters (the first frame at or after each checkpoint's tick) and the subtitles (each tick's frames)
        meta = os.path.join(tmp, 'chapters.txt')
        with open(meta, 'w') as f:
            f.write(';FFMETADATA1\n')
            marks = []
            for name, tk in checkpoints:
                at = next((i for i, (_, t) in enumerate(frames) if t >= tk), None)
                if at is not None:
                    marks.append((at, name))
            for j, (at, name) in enumerate(marks):
                end = marks[j + 1][0] if j + 1 < len(marks) else n
                f.write(f'[CHAPTER]\nTIMEBASE=1/{CLOCK}\nSTART={at * FRAME}\nEND={end * FRAME}\ntitle={name}\n')
        srt = os.path.join(tmp, 'ticks.srt')
        with open(srt, 'w') as f:
            i, cue = 0, 0
            while i < n:
                j = i
                while j < n and frames[j][1] == frames[i][1]:
                    j += 1
                cue += 1
                f.write(f'{cue}\n{ts(i * FRAME / CLOCK, ",")} --> {ts(j * FRAME / CLOCK, ",")}\n'
                        f'tick {frames[i][1]}, C64 {ts(i * FRAME / CLOCK)}\n\n')
                i = j
        cmd = ['ffmpeg', '-v', 'error', '-y', '-i', video]
        sound = os.path.exists(wav) and os.path.getsize(wav) > 44
        if sound:
            cmd += ['-i', wav]
        else:
            print('no sound was recorded', flush=True)
        cmd += ['-f', 'ffmetadata', '-i', meta, '-i', srt, '-map', '0:v']
        if sound:
            cmd += ['-map', '1:a', '-c:a', 'aac', '-b:a', '192k']
        si = 2 if sound else 1
        cmd += ['-map', f'{si + 1}:s', '-map_metadata', str(si), '-map_chapters', str(si), '-c:v', 'copy',
                '-c:s', 'mov_text' if out.endswith('.mp4') else 'srt', '-disposition:s:0', '0', out]
        subprocess.run(cmd, check=True)
        if sound:
            a = subprocess.run(['ffprobe', '-v', 'error', '-show_entries', 'format=duration', '-of', 'csv=p=0', wav],
                               capture_output=True, text=True).stdout.strip()
            print(f'sound: {a} s for {sec:.1f} s of picture', flush=True)
        print(out)
    sys.exit(0 if result else 1)


if __name__ == '__main__':
    main()
