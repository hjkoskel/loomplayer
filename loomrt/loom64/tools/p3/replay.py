#!/usr/bin/env python3
"""loom64 phase 3: the replay stream the engine test builds play (LOOM64PORT.md 15).

usage: replay.py INPUT REF.trace REF.timer FRAMES OUT.bin

From loomrt's input file (tests/play/*.input), and from a loomrt run of it (loomrun --input INPUT
--sound adlib --trace REF.trace --l64timer REF.timer) what the logic cannot know before P5, the
music timer each frame and each isSoundRunning answer:

  "L64R", u16 frames (0: more than 65,535, all the file holds), then per frame:
    u16 music timer (updateMusicTimer's value),
    u8 events, each: u8 kind ('L' left click, 'R' right click, 'K' key, 'M' move, 'V' set variable,
                               'S' start script), s16 x, s16 y, u16 code, s16 value
    u8 answers, each: u8 isSoundRunning's answer, in order.

The stream is derived from the game's behaviour: keep it local (build/). GPLv2+."""
import struct
import sys


def main():
    inp, trace, timer, frames, out = sys.argv[1:6]
    frames = int(frames)
    events = {}
    for line in open(inp):
        if line.startswith('#'):
            continue
        f = line.split()
        if len(f) < 3:
            continue
        fr, x, y = int(f[0]), int(f[1]), int(f[2])
        act = f[3] if len(f) > 3 else ''
        kind = act[0] if act else 'M'
        rest = act[1:]
        code, val = 0, 0
        if rest:
            sep = [c for c in '=,' if c in rest]
            if sep:
                a, b = rest.split(sep[0], 1)
                code, val = int(a or 0), int(b or 0)
            else:
                code = int(rest)
        events.setdefault(fr, []).append((kind, x, y, code, val))
    timers = {}
    for line in open(timer):
        _, fr, v = line.split()
        timers[int(fr)] = int(v)
    answers, fr = {}, 0
    for line in open(trace):
        if line[0] == 'F':
            fr = int(line.split()[1])
        elif line[0] == 'N':
            answers.setdefault(fr, []).append(int(line.split()[2]))
    b = bytearray(b'L64R' + struct.pack('<H', frames if frames <= 0xFFFF else 0))  # 0: all in the file
    for fr in range(1, frames + 1):
        b += struct.pack('<H', timers.get(fr, 0) & 0xFFFF)
        ev = events.get(fr, [])
        b.append(len(ev))
        for kind, x, y, code, val in ev:
            b += struct.pack('<BhhHh', ord(kind), x, y, code, val)
        an = answers.get(fr, [])
        b.append(len(an))
        b += bytes(an)
    open(out, 'wb').write(b)
    print(f'{out}: {frames} frames, {sum(len(v) for k, v in events.items() if k <= frames)} events, {len(b)} bytes')


main()
