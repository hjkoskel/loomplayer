# loomtrace format (v1)

Differential-testing trace shared by the patched ScummVM (`tools/scummvm-trace.patch`) and, later, by
loomrt itself. It is plain text, one record per line, in frame order.

Enable it in the patched ScummVM with environment variables:

```
LOOM_TRACE=/path/out.trace        # frame records
LOOM_TRACE_OPS=1                  # also one X line per executed opcode (large)
LOOM_INPUT=/path/input.txt        # scripted input: lines "<frame> <x> <y> [L|R|K<key>|V<var>=<val>|S<script>[,<arg>]]"
                                  # K<key>: ScummVM key value (27 Esc, 32 Space, 46 '.', 315.. F1..)
                                  # V/S: test hooks that write a variable / start a global script,
                                  # e.g. "1500 0 0 V122=4" + "1500 0 0 S18,2" hands Bobbin the distaff
LOOM_FRAMES=2000                  # quit after this many frames
LOOM_FAST=1                       # no waiting between frames (sets _fastMode = 2)
LOOM_SHOT=240,1600                # write shot_<frame>.ppm (screen after that frame)
LOOM_SHOT_DIR=/path               # where the shots go (default .)
LOOM_AUDIO_SYNC=1                 # PC speaker player at 44100 Hz, advanced by delta*735 samples as each
                                  # frame starts instead of by the mixer thread: M and N become deterministic
LOOM_PCM=/path/out.pcm            # with LOOM_AUDIO_SYNC: the speaker output as raw s16le mono 44100 Hz
```

For sound comparisons also pass `--music-volume=255` (ScummVM's default 192 scales the samples) and
`--music-driver=pcspk`. Then `loomrun DATA --replay REF --sound-check --pcm ours.pcm` compares M and N
instead of injecting them, and `cmp ref.pcm ours.pcm` compares the audio. Listen with
`ffplay -f s16le -ar 44100 -ac 1 ours.pcm` (ffmpeg 7+: `-ch_layout mono`).

For save/load tests give ScummVM an empty `--savepath` and loomrt an empty `--savedir`: each engine writes
its own save format, and the same input drives the game's F5 screen in both (`tests/saveload.input`).

Also pass `--talkspeed=113`. ScummVM otherwise replaces the boot script's `VAR_CHARINC = 5` with
`9 - talkspeed` from its config (`writeVar`, `_currentRoom == 0`), which changes the text timing. Pass
`--render-mode=ega` so `VAR_VIDEOMODE` is 13, as in loomrt.

`loomrun DATA --input FILE` reads the same input format, so one input file drives both sides.

Run with a fixed seed so runs are repeatable: `scummvm --random-seed=1 ...`. The `R` lines make the
seed unimportant for replay, but a fixed seed makes two ScummVM runs comparable.

| Line | Meaning | Use in loomrt |
|---|---|---|
| `H loomtrace 1 vars=N objects=N actors=N slots=N` | header | sanity check |
| `F <frame> delta=<d> room=<r> cam=<x>` | start of a main-loop iteration (`scummLoop(delta)`) | compare |
| `I <mx> <my> <lbtn> <rbtn> <mouseAndKeyboardStat>` | input state as the frame starts | **inject** (replay) |
| `X <slot> <script> <offs> <opcode>` | opcode about to execute (offs = from script base) | compare (optional) |
| `R <max> <value>` | result of `getRandomNr(max)` | **inject** |
| `T <textslot> <message>` | `printString` argument; `\xFFccAABB` escapes kept | compare |
| `N <sound> <running>` | result of `isSoundRunning(sound)` (sound id != 0) | compare with `--sound-check` (LOOM_AUDIO_SYNC references), else inject |
| `M <value>` | `VAR_MUSIC_TIMER` at frame end | compare with `--sound-check`, else inject (without LOOM_AUDIO_SYNC it follows the audio thread) |
| `V <idx> <value>` | word variable changed since previous frame end (v3 bit vars live here) | compare |
| `S <slot> num= st= where= offs= delay= freeze= cso=` | script slot changed | compare |
| `A <id> room= x= y= cost= face= mov= vis= elev= box=` | actor changed | compare |
| `O <obj> state= owner=` | global object state/owner changed | compare |
| `C <obj> <classbits>` | object class bits changed | compare |

Records after `F` and before the next `F` belong to that frame. `V/S/A/O/C/M` are written at the
end of the frame (after `scummLoop` returns). `X/R/T` are written while the frame runs.

Replay model for loomrt: for each `F`, set delta, apply the `I` input, run one frame, and feed `R`
values to `getRandomNr` in order and `M` to `VAR_MUSIC_TIMER`. Then diff the `V/S/A/O/C` records
it produces against the reference. The first mismatching frame points at the bug.
