#!/usr/bin/env python3
"""checkplay - play a compiled playthrough input (from tools/playscript.py) with loomrun and check it.

Every "# checkpoint NAME at frame F room R" comment in the input must hold: at frame F the game must be in
room R. With --expect TEXT, a message containing TEXT must have been printed by the end (the end credits).
The input's first line gives the last frame ("ends at frame N") and the music device it was compiled for
("; sound adlib"; none means the PC speaker), which loomrun is run with.

On failure it names the last checkpoint that passed and the first one that did not, which brackets the
part of the playthrough (tests/play/NN_*.play) that broke.

usage: checkplay.py INPUT [--data DIR] [--loomrun PATH] [--expect TEXT] [--trace OUT] [--sound speaker|adlib]
GPLv2+."""
import argparse
import os
import re
import subprocess
import sys
import tempfile


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('input')
    ap.add_argument('--data', default='../originalLoom')
    ap.add_argument('--loomrun', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'build', 'loomrun'))
    ap.add_argument('--expect', help='text that must be printed by the end')
    ap.add_argument('--trace', help='keep the trace here (default: a temporary file)')
    ap.add_argument('--sound', choices=['speaker', 'adlib'], help='music device (default: the one the input was compiled for)')
    args = ap.parse_args()

    with open(args.input) as f:
        text = f.read()
    m = re.search(r'ends at frame (\d+)', text)
    if not m:
        raise SystemExit(f"{args.input}: no 'ends at frame N' header (not compiled by playscript.py?)")
    end = int(m.group(1))
    sm = re.search(r'ends at frame \d+; sound (\w+)', text)
    sound = args.sound or (sm.group(1) if sm else 'speaker')  # default: the device the input was compiled for
    checkpoints = [(n, int(fr), int(r)) for n, fr, r in
                   re.findall(r'^# checkpoint (.+) at frame (\d+) room (\d+)$', text, re.M)]
    if not checkpoints:
        raise SystemExit(f"{args.input}: no checkpoints with rooms (recompile it with playscript.py)")

    trace = args.trace or tempfile.NamedTemporaryFile(suffix='.trace', delete=False).name
    try:
        r = subprocess.run([args.loomrun, args.data, '--sound', sound, '--frames', str(end), '--input', args.input, '--trace', trace],
                           capture_output=True, text=True)
        if r.returncode != 0 or 'FATAL' in r.stdout:
            raise SystemExit(f"loomrun failed: {(r.stdout + r.stderr).strip()}")
        rooms, found = {}, args.expect is None
        want = {fr for _, fr, _ in checkpoints}
        with open(trace, errors='replace') as f:
            for line in f:
                if line.startswith('F '):
                    fm = re.match(r'F (\d+) .*room=(\d+)', line)
                    if fm and int(fm.group(1)) in want:
                        rooms[int(fm.group(1))] = int(fm.group(2))
                elif not found and line.startswith('T ') and args.expect in line:
                    found = True
    finally:
        if not args.trace:
            os.unlink(trace)

    name = os.path.basename(args.input)
    passed = None
    for cp, fr, room in checkpoints:
        got = rooms.get(fr)
        if got != room:
            where = f"after checkpoint '{passed}'" if passed else "before the first checkpoint"
            print(f"{name}: FAIL at checkpoint '{cp}' (frame {fr}): room {got}, expected {room}; broke {where}")
            return 1
        passed = cp
    if not found:
        print(f"{name}: FAIL: all {len(checkpoints)} checkpoints passed, but '{args.expect}' was never printed")
        return 1
    print(f"{name}: ok, {len(checkpoints)} checkpoints, {end} frames, {sound}" + (" (reached the credits)" if args.expect else ""))
    return 0


if __name__ == '__main__':
    sys.exit(main())
