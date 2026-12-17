#!/usr/bin/env python3
"""playscript - compile a readable playthrough script into loomrun/ScummVM
input (LOOM_INPUT lines "<frame> <x> <y> [L|R|K<key>]").

Waits are resolved by running loomrun up to the current point (loomrun is
deterministic and matches ScummVM with --random-seed=1, so the frames it finds
are valid for both engines).

Commands (one per line, '#' starts a comment):
  wait N                 advance N frames
  idle [HOLD]            wait until the player has control and nothing moves,
                         for HOLD frames in a row (default 20)
  room R                 wait until room R is current
  exit X Y R|*           click X,Y (Y '-': the ego's height) until room R (*: any other room)
  var V=X                wait until Var[V] == X
  bit B.N=X [HOLD]       wait until Bit[B.N] == X (for HOLD frames)
  click X Y | rclick X Y mouse to X,Y and click (screen coordinates 320x200)
  move X Y               mouse to X,Y
  obj N [DX DY]          click the middle of object N (+ offset), wherever it is now
  dobj N                 double-click object N (examine)
  key CODE|'c'           press a key (ScummVM key code or a character)
  type TEXT              type characters
  draft NAME|NOTES [reverse]  play a draft's notes (reverse: the opposite draft)
                         on the distaff (e.g. "draft opening" or "draft eced")
  gap N                  frames between actions (default 4) / notes (default 16: the game drops a draft after a 30-frame pause: 'notegap N')
  notegap N
  checkpoint NAME        prints the frame and room (and copies them into the output as a comment,
                         which tools/checkplay.py verifies)

usage: playscript.py SCRIPT [-o OUT] [--data DIR] [--loomrun PATH] [--limit FRAMES] [--sound speaker|adlib]
GPLv2+."""
import argparse
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile

NOTE_X = {'c': 32, 'd': 60, 'e': 84, 'f': 108, 'g': 132, 'a': 156, 'b': 180, 'C': 212}  # the distaff's verbs 1..8
NOTE_Y = 156
DOUBLE_CLICK_GAP = 4


class Compiler:
    def __init__(self, loomrun, data, limit, sound='speaker'):
        self.loomrun, self.data, self.limit = loomrun, data, limit
        self.base = ['--sound', sound]  # the music device changes timing (VAR_MUSIC_TIMER)
        self.frame = 1
        self.mx, self.my = 160, 100
        self.events = []  # (frame, text)
        self.gap, self.notegap = 4, 16
        self.tmp = tempfile.NamedTemporaryFile('w', suffix='.input', delete=False)
        self.tmp.close()
        # answers are cached per loomrun binary, in the build directory
        st = os.stat(loomrun)
        self.binid = f"{st.st_size}:{st.st_mtime_ns}"
        self.cachefile = os.path.join(os.path.dirname(os.path.abspath(loomrun)), 'playscript.cache')
        try:
            with open(self.cachefile) as f:
                self.cache = json.load(f)
        except (OSError, ValueError):
            self.cache = {}

    def save_cache(self):
        try:
            with open(self.cachefile + '.tmp', 'w') as f:
                json.dump(self.cache, f)
            os.replace(self.cachefile + '.tmp', self.cachefile)
        except OSError:
            pass

    def emit(self, kind=''):
        self.events.append((self.frame, f"{self.frame} {self.mx} {self.my}{' ' + kind if kind else ''}"))

    def run(self, frames, *extra):
        text = '\n'.join(t for _, t in self.events) + '\n'
        # loomrun is deterministic: the same input and query give the same answer
        key = hashlib.sha1(json.dumps([self.binid, text, frames, extra] + ([self.base] if self.base != ['--sound', 'speaker'] else [])).encode()).hexdigest()
        if key in self.cache:
            return self.cache[key]
        with open(self.tmp.name, 'w') as f:
            f.write(text)
        cmd = [self.loomrun, self.data, *self.base, '--frames', str(frames), '--input', self.tmp.name, '--trace', os.devnull, *extra]
        out = subprocess.run(cmd, capture_output=True, text=True).stdout
        self.cache[key] = out
        if 'FATAL' in out:
            raise SystemExit(f"loomrun: {out.strip()}")
        return out

    def until(self, cond, hold=1):
        out = self.run(self.frame + self.limit, '--until', f"{cond}:{hold}", str(self.frame))
        m = re.search(r'until \S+ at (\d+)', out)
        if not m:
            raise SystemExit(f"frame {self.frame}: '{cond}' not reached within {self.limit} frames")
        self.frame = int(m.group(1)) + 1

    def objects(self):
        out = self.run(self.frame - 1, '--objects') if self.frame > 1 else ''
        objs, drafts = {}, {}
        self.visible = {}
        self.ego = None
        for line in out.splitlines():
            m = re.match(r'state: room (\d+)', line)
            if m:
                self.room = int(m.group(1))
            m = re.match(r'actor\s+\d+ \(ego\).* screen (-?\d+),(-?\d+)', line)
            if m:
                self.ego = (int(m.group(1)), int(m.group(2)))
            m = re.match(r'obj\s+(\d+).*? at (-?\d+),(-?\d+) size (\d+)x(\d+) click (-?\d+),(-?\d+)', line)
            if m:
                ox, oy, ow, oh, cx, cy = (int(m.group(i)) for i in range(2, 8))
                objs[int(m.group(1))] = (cx, cy)
                if ox < 316 and ox + ow > 4:  # the middle of its visible part
                    self.visible[int(m.group(1))] = ((max(ox, 0) + min(ox + ow, 320)) // 2, cy)
            m = re.match(r'draft (\S+)\s+(\S{4})', line)
            if m:
                drafts[m.group(1)] = m.group(2)
        return objs, drafts

    def click(self, x, y, kind='L'):
        self.mx, self.my = x, y
        self.emit(kind)
        self.frame += self.gap

    def command(self, words, lineno):
        c, a = words[0], words[1:]
        if c == 'wait':
            self.frame += int(a[0])
        elif c == 'idle':
            self.until('idle', int(a[0]) if a else 20)
        elif c == 'exit':  # exit X Y ROOM|*: click X,Y (Y '-' = the ego's height) until ROOM (or any other room)
            self.objects()
            start = self.room
            done = (lambda r: r != start) if a[2] == '*' else (lambda r, t=int(a[2]): r == t)
            for _ in range(8):
                self.objects()
                if done(self.room):
                    break
                y = self.ego[1] if a[1] == '-' and self.ego else int(a[1] if a[1] != '-' else 100)
                self.click(int(a[0]), y)
                self.until('idle', 20)
            self.objects()
            if not done(self.room):
                raise SystemExit(f"line {lineno}: exit to room {a[2]} not reached (in room {self.room})")
            print(f"  exit: room {start} -> {self.room} at frame {self.frame}", file=sys.stderr)
        elif c == 'room':
            self.until(f"room={a[0]}")
        elif c == 'var':
            self.until(f"var={a[0]}")
        elif c == 'bit':  # bit 214.15=0
            self.until(f"bit={a[0]}", int(a[1]) if len(a) > 1 else 1)
        elif c in ('click', 'rclick'):
            self.click(int(a[0]), int(a[1]), 'L' if c == 'click' else 'R')
        elif c == 'move':
            self.mx, self.my = int(a[0]), int(a[1])
            self.emit()
            self.frame += 1
        elif c in ('obj', 'dobj'):
            n = int(a[0])
            for _ in range(12):  # off screen: walk towards it until the camera shows it
                objs, _ = self.objects()
                if n not in objs:
                    raise SystemExit(f"line {lineno}: object {n} not in the room at frame {self.frame}")
                x, y = objs[n]
                if 0 <= x < 320:
                    break
                # walk sideways along the ego's own height, which is walkable ground
                ey = self.ego[1] if self.ego else min(max(y, 20), 139)
                ex = 40 if x < 0 else 280
                if self.ego and abs(self.ego[0] - ex) < 30:  # already there: go all the way to the edge
                    ex = 8 if x < 0 else 312
                self.click(ex, ey)
                self.until('idle', 20)
            else:
                if n not in self.visible:
                    raise SystemExit(f"line {lineno}: object {n} stays off screen (at {x},{y})")
                objs[n] = self.visible[n]  # it will not scroll into view: click the part that shows
            x, y = objs[n]
            if len(a) >= 3:
                x, y = x + int(a[1]), y + int(a[2])
            if c == 'dobj':
                self.mx, self.my = x, y
                self.emit('L')
                self.frame += DOUBLE_CLICK_GAP
            self.click(x, y)
        elif c == 'key':
            k = a[0]
            code = ord(k[1]) if len(k) == 3 and k[0] == "'" else int(k)
            self.emit(f"K{code}")
            self.frame += self.gap
        elif c == 'type':
            for ch in ' '.join(a):
                self.emit(f"K{ord(ch)}")
                self.frame += self.gap
        elif c == 'draft':  # draft NAME|NOTES [reverse]
            notes = a[0]
            if not all(n in NOTE_X for n in notes) or len(notes) != 4:
                _, drafts = self.objects()
                if notes not in drafts:
                    raise SystemExit(f"line {lineno}: unknown draft {notes}")
                notes = drafts[notes]
            if len(a) > 1 and a[1] == 'reverse':
                notes = notes[::-1]
            for n in notes:
                self.click(NOTE_X[n], NOTE_Y)
                self.frame += self.notegap - self.gap
        elif c == 'gap':
            self.gap = int(a[0])
        elif c == 'notegap':
            self.notegap = int(a[0])
        elif c == 'checkpoint':  # recorded with the room, for tools/checkplay.py
            self.objects()
            print(f"checkpoint {' '.join(a)}: frame {self.frame} room {self.room}", file=sys.stderr)
            self.events.append((self.frame, f"# checkpoint {' '.join(a)} at frame {self.frame} room {self.room}"))
        else:
            raise SystemExit(f"line {lineno}: unknown command {c}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('script')
    ap.add_argument('-o', '--out')
    ap.add_argument('--data', default='../originalLoom')
    ap.add_argument('--loomrun', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'build', 'loomrun'))
    ap.add_argument('--limit', type=int, default=20000, help='frames a wait may take')
    ap.add_argument('--sound', default='speaker', choices=['speaker', 'adlib'], help='music device (loomrun --sound)')
    args = ap.parse_args()

    comp = Compiler(args.loomrun, args.data, args.limit, args.sound)
    try:
        with open(args.script) as f:
            for lineno, line in enumerate(f, 1):
                line = line.split('#', 1)[0].strip() if not line.lstrip().startswith('type') else line.strip()
                if line:
                    comp.command(line.split(), lineno)
    finally:
        os.unlink(comp.tmp.name)
        comp.save_cache()
    text = f"# compiled from {os.path.basename(args.script)} by playscript.py; ends at frame {comp.frame}; sound {args.sound}\n"
    text += '\n'.join(t for _, t in comp.events) + '\n'
    if args.out:
        with open(args.out, 'w') as f:
            f.write(text)
    else:
        sys.stdout.write(text)
    print(f"end frame {comp.frame}", file=sys.stderr)


if __name__ == '__main__':
    main()
