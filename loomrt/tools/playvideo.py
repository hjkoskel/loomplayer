#!/usr/bin/env python3
"""playvideo - record a compiled playthrough input (tests/play/*.input) as a video file for review.

Plays INPUT with loomrun and encodes picture and sound with ffmpeg into a Matroska file (H.264 + AAC; mpv,
VLC and most players; -o NAME.mp4 gives an MP4 instead, whose chapters some players do not show):
  - constant 60 fps, in step with the game's 60 Hz jiffies: each picture is held for as many jiffies as the
    game shows it, so picture and sound stay in sync over the whole game
  - the mouse cursor is drawn, so the clicks can be followed
  - a keyframe every second (--keyint) and at every checkpoint, so players can seek anywhere
  - a chapter per checkpoint ("# checkpoint NAME at frame F room R" in the input)
  - a subtitle track (off by default; turn it on in the player) with the frame and room on screen, to take
    a moment back to loomrun: loomrun DATA --frames F --input INPUT --objects --ppm F shot.ppm

The video is derived from your game data: keep it local (the default output is under build/, which is ignored).

usage: playvideo.py INPUT [-o OUT.mkv|OUT.mp4] [--data DIR] [--loomrun PATH] [--sound speaker|adlib] [--frames N]
                    [--scale N] [--square] [--crf N] [--preset P] [--keyint SECONDS] [--c64 PACK [--c64-scenes TABLE]] [--sid FILE]
GPLv2+."""
import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile

W, H, FPS, RATE = 320, 200, 60, 44100


def ts(sec, sep='.'):
    ms = int(round(sec * 1000))
    return f"{ms // 3600000:02d}:{ms // 60000 % 60:02d}:{ms // 1000 % 60:02d}{sep}{ms % 1000:03d}"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('input')
    ap.add_argument('-o', '--out', help='output file (default build/video/NAME-SOUND.mkv)')
    ap.add_argument('--data', default='../originalLoom')
    ap.add_argument('--loomrun', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'build', 'loomrun'))
    ap.add_argument('--sound', choices=['speaker', 'adlib'], help='music device (default: the one the input was compiled for)')
    ap.add_argument('--frames', type=int, help='stop after this game frame (default: the end of the input)')
    ap.add_argument('--scale', type=int, default=3, help='pixel scale, nearest neighbour (default 3: 960x600)')
    ap.add_argument('--square', action='store_true', help='square pixels (default: 5:6 pixels, the 4:3 picture of a DOS monitor)')
    ap.add_argument('--crf', type=int, default=18, help='x264 quality (lower is better; default 18)')
    ap.add_argument('--preset', default='veryfast', help='x264 preset (default veryfast)')
    ap.add_argument('--keyint', type=float, default=1.0, help='seconds between keyframes (default 1)')
    ap.add_argument('--c64', metavar='PACK', help='record the C64 mode with this pack (make c64: build/c64/loom.c64pak)')
    ap.add_argument('--c64-scenes', metavar='TABLE', help="with --c64: the per-scene colour rule (loomrun --c64-scenes-out makes TABLE)")
    ap.add_argument('--sid', metavar='FILE', help='the sound as the SID plays it (make sid: build/sid/loom.sid; AdLib timing)')
    args = ap.parse_args()

    if not shutil.which('ffmpeg'):
        raise SystemExit('ffmpeg not found')
    with open(args.input) as f:
        text = f.read()
    m = re.search(r'ends at frame (\d+)(?:; sound (\w+))?', text)
    if not m:
        raise SystemExit(f"{args.input}: no 'ends at frame N' header (not compiled by playscript.py?)")
    end = min(int(m.group(1)), args.frames or 1 << 30)
    sound = 'adlib' if args.sid else (args.sound or m.group(2) or 'speaker')
    label = 'SID' if args.sid else sound
    checkpoints = [(n, int(fr), int(r)) for n, fr, r in
                   re.findall(r'^# checkpoint (.+) at frame (\d+) room (\d+)$', text, re.M) if int(fr) <= end]
    name = os.path.splitext(os.path.basename(args.input))[0]
    out = args.out or os.path.join(os.path.dirname(os.path.abspath(args.loomrun)), 'video', f"{name}-{'sid' if args.sid else sound}{'-c64' if args.c64 else ''}{'-scenes' if args.c64 and args.c64_scenes else ''}.mkv")
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    base = [args.loomrun, args.data, '--sound', sound, '--frames', str(end), '--input', args.input]

    # the scratch files (raw sound: ~5 MB per game minute) go next to the output, not to /tmp
    with tempfile.TemporaryDirectory(prefix='.playvideo-', dir=os.path.dirname(os.path.abspath(out))) as tmp:
        # 1. a quick run without sound synthesis for the timing (delta per frame) and rooms
        trace = os.path.join(tmp, 'run.trace')
        r = subprocess.run(base + ['--trace', trace], capture_output=True, text=True)
        if r.returncode != 0 or 'FATAL' in r.stdout:
            raise SystemExit(f"loomrun failed: {(r.stdout + r.stderr).strip()}")
        start, rooms = [0], [0]  # start[f]: jiffy at which the picture after frame f appears
        with open(trace, errors='replace') as f:
            for line in f:
                if line.startswith('F '):
                    fm = re.match(r'F (\d+) delta=(\d+) room=(\d+)', line)
                    start.append(start[-1] + int(fm.group(2)))
                    rooms.append(int(fm.group(3)))
        total = start[-1] / FPS

        def at(frame):  # seconds at which the state before `frame` is on screen
            return start[max(0, min(frame - 1, len(start) - 1))] / FPS

        # chapters and the keyframes that start them
        chapters = [('start', 0.0)] + [(f"{cp} (room {room}, frame {fr})", at(fr)) for cp, fr, room in checkpoints]
        meta = os.path.join(tmp, 'chapters.txt')
        with open(meta, 'w') as f:
            f.write(f";FFMETADATA1\ntitle=Loom playthrough: {name} ({label})\n")
            for i, (title, t0) in enumerate(chapters):
                t1 = chapters[i + 1][1] if i + 1 < len(chapters) else total
                if t1 <= t0:
                    continue
                title = title.replace('=', r'\=').replace(';', r'\;').replace('#', r'\#')
                f.write(f"[CHAPTER]\nTIMEBASE=1/1000\nSTART={int(t0 * 1000)}\nEND={int(t1 * 1000)}\ntitle={title}\n")

        # subtitles: frame, room and the last checkpoint, once per second
        srt = os.path.join(tmp, 'frames.srt')
        with open(srt, 'w') as f:
            fr, cpi, n = 1, -1, 0
            for sec in range(int(total) + 1):
                while fr + 1 < len(start) and start[fr] <= sec * FPS:
                    fr += 1
                while cpi + 1 < len(checkpoints) and checkpoints[cpi + 1][1] <= fr:
                    cpi += 1
                label = f"frame {fr} · room {rooms[min(fr, len(rooms) - 1)]}"
                if cpi >= 0:
                    label += f" · after '{checkpoints[cpi][0]}'"
                n += 1
                f.write(f"{n}\n{ts(sec, ',')} --> {ts(min(sec + 1, total), ',')}\n{label}\n\n")

        # 2. the real run: picture through a FIFO into the encoder, sound to a file
        fifo = os.path.join(tmp, 'video.rgb')
        os.mkfifo(fifo)
        pcm = os.path.join(tmp, 'sound.pcm')
        silent = os.path.join(tmp, 'video.mkv')
        vf = f"scale={W * args.scale}:{H * args.scale}:flags=neighbor" + (",setsar=1" if args.square else ",setsar=5/6")
        keys = ','.join(['0'] + [f"{t:.3f}" for _, t in chapters[1:]])
        enc = subprocess.Popen(['ffmpeg', '-hide_banner', '-loglevel', 'error', '-y',
                                '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', f"{W}x{H}", '-r', str(FPS), '-i', fifo,
                                '-vf', vf, '-c:v', 'libx264', '-preset', args.preset, '-crf', str(args.crf),
                                '-tune', 'animation', '-pix_fmt', 'yuv420p',
                                '-g', str(int(args.keyint * FPS)), '-force_key_frames', keys, silent])
        print(f"{name}: recording {end} frames ({ts(total)}), {label}", file=sys.stderr)
        r = subprocess.run(base + ['--video', fifo, '--pcm', pcm] + (['--c64', args.c64] if args.c64 else []) +
                           (['--c64-scenes', args.c64_scenes] if args.c64 and args.c64_scenes else []) +
                           (['--sid', args.sid] if args.sid else []),
                           capture_output=True, text=True)
        if enc.wait() != 0:
            raise SystemExit('ffmpeg (video) failed')
        if r.returncode != 0 or 'FATAL' in r.stdout:
            raise SystemExit(f"loomrun failed: {(r.stdout + r.stderr).strip()}")

        # 3. sound, chapters and subtitles added; the video stream is copied
        mp4 = out.lower().endswith(('.mp4', '.m4v', '.mov'))
        r = subprocess.run(['ffmpeg', '-hide_banner', '-loglevel', 'error', '-y',
                            '-i', silent, '-f', 's16le', '-ar', str(RATE), '-ac', '1', '-i', pcm, '-i', meta, '-i', srt,
                            '-map', '0:v', '-map', '1:a', '-map', '3:s', '-map_metadata', '2', '-map_chapters', '2',
                            '-c:v', 'copy', '-c:a', 'aac', '-b:a', '160k', '-c:s', 'mov_text' if mp4 else 'srt',
                            '-metadata:s:s:0', 'language=eng', '-metadata:s:s:0', 'title=frame / room',
                            '-disposition:s:0', '0'] + (['-movflags', '+faststart'] if mp4 else []) + [out])
        if r.returncode != 0:
            raise SystemExit('ffmpeg (mux) failed')
    print(f"{name}: wrote {out} ({os.path.getsize(out) // (1 << 20)} MB, {len(chapters)} chapters)", file=sys.stderr)
    return 0


if __name__ == '__main__':
    sys.exit(main())
