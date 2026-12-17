# loomrt — minimal Loom (DOS/EGA) runtime in C + raylib

A small, portable runtime for **your own copy** of Loom (DOS, EGA, SCUMM v3). No game data is
included or distributed. Derived from ScummVM's SCUMM engine; licensed **GPL-2.0-or-later**.

Plan: `../LOOMRUNTIMEPLAN.md`. Status: **Phases 0–8 done** (tooling, static rendering, VM core, actors and
costumes, interaction, PC-speaker sound, save/load, full playthrough: release 1.0; then AdLib music). The whole
game can be played from the opening to the end credits, on Practice and on Expert, with AdLib or PC-speaker
sound. Scripted playthroughs of the whole game match ScummVM frame for frame, the audio (both devices) matches
sample for sample, and the screens match pixel for pixel. Saving and loading through the game's own F5 screen
also matches ScummVM.

## Build

```
make            # builds the tools, build/loomrun (headless) and build/loomplay (raylib); needs raylib via pkg-config
make check      # lfl_dump + opscan + roomcheck + 1200 headless intro frames + a save/load round trip against DATA
                # (default ../originalLoom)
make playthrough  # replays the whole game, Practice and Expert, to the end credits (also part of make check)
build/loomplay ../originalLoom      # play: mouse, Esc skips cutscenes, Space pauses, F8 restarts, '.' skips a line,
                                    #       Shift+S sound on/off, F5 save/load screen, F11 debug line
build/loomplay ../originalLoom --savedir DIR       # saves: default $LOOMRT_SAVEDIR, else ~/.local/share/loomrt
build/loomplay ../originalLoom --seed N            # fixed random seed (default: from the clock)
build/loomplay ../originalLoom --sound speaker     # PC speaker instead of AdLib (the default)
build/loomplay ../originalLoom --c64               # Commodore 64 look (after `make c64`, see below); F9 switches EGA <-> C64
build/loomplay ../originalLoom --sid               # Commodore 64 sound (after `make sid`, see below); F10 switches SID <-> AdLib
```

## Tools

| tool | purpose |
|---|---|
| `lfl_dump <dir> [--rooms]` | load + XOR-decode all LFLs, verify chunk chains, report index status (stale/missing) |
| `opscan <dir>` | decode **every** script, self-check jumps/entries, print opcode & sub-op coverage (markdown) |
| `loomdis <dir> global N` / `room R [entry\|exit\|local ID\|object ID]` | disassemble scripts |
| `roomcheck <dir> [--ref pngdir] [--export outdir]` | decode all room backgrounds, z-planes and object images; optional pixel compare / PNG export (local only) |
| `roomview <dir> [room]` | raylib room viewer: ←/→ room, A/D scroll, O objects, M mask, B boxes, F fit, S screenshot |
| `loomrun <dir> [--frames N] [--input F] [--trace OUT] [--ops] [--ppm FRAME OUT] [--boxes] [--seed N]` | headless engine run (seed 1 by default, like `scummvm --random-seed=1`); writes a loomtrace; `--boxes` lists the final room's walk boxes |
| `loomrun <dir> ... --sound adlib\|speaker` | music device (default `speaker` here, so the tests and references stay as they were); sets `VAR_SOUNDCARD` to 3 or 0. Without `--pcm`, AdLib runs only the player, not the OPL synthesis (same game state, much faster) |
| `loomrun <dir> ... --objects` | after the run: room state, objects with their screen click points, visible actors, the drafts (notes, verbs, known/used) |
| `loomrun <dir> ... --profile OUT` | count every script instruction run, by script and offset |
| `make pseudoscript` | every script as readable pseudocode in `../pseudoscript` (`PSEUDO=`), each line with how often it ran in the whole-game playthrough; plus the variables, the scripts' callers and a profile (`tools/pseudoscript.py`; its README explains the script machine) |
| `loomrun <dir> ... --until COND[:HOLD] FROM` | prints the first frame after FROM where COND (`idle`, `room=R`, `var=V=X`, `bit=B.N=X`) holds for HOLD frames |
| `loomrun <dir> ... --c64 PACK` | `--ppm` and `--video` show the C64 mode; prints sprite and clash statistics |
| `c64export <dir> OUT` / `c64conv IN OUT` | the C64 pack: game graphics out, converted (see C64 mode) |
| `sidexport <dir> OUT` / `sidconv IN OUT.sid` | the .sid: AdLib sounds out (music data, effects captured), converted (see SID mode) |
| `l64export <dir> OUT` | for loom64: the game's logic, z-planes and costume structure (`sidconv -l64` writes its sounds, `loomrun --resuse` which room visit uses what) |
| `sidrender FILE.sid SOUND SECONDS OUT.raw [REGS]` | one sound through loomrt's 6502 + SID (and the SID registers per frame) |
| `loomrun <dir> ... --sid FILE.sid` | `--pcm` and `--video` with the SID sound |
| `loomrun <dir> ... --rgb-frames FROM TO OUT` | each frame's picture from FROM to TO (as `--video` shows it, so the C64 mode with `--c64`), raw rgb24 320x200, each after a 6-byte header: frame (low 16 bits), mouse x, mouse y |
| `loomrun <dir> ... --video OUT` | raw rgb24 320x200 video at 60 fps (cursor drawn, each picture repeated per jiffy, so it stays in step with `--pcm`); a FIFO works, see `tools/playvideo.py` |
| `tools/checkplay.py INPUT [--expect TEXT]` | plays a compiled input with loomrun and checks its checkpoints (room on frame) and the expected text |
| `tools/playscript.py SCRIPT [-o OUT]` | compiles a readable playthrough script (`tests/play/*.play`: `obj`, `dobj`, `draft`, `idle`, `exit`, ...) into input for both loomrun and ScummVM; see its header |
| `loomrun <dir> --replay REF.trace [--sound-check] [--pcm OUT]` | replays a ScummVM trace (delta, input, random; music timer and sound status unless `--sound-check`) and diffs it frame by frame; `--pcm` writes the sound output |
| `loomplay <dir> [--scale N] [--sound adlib\|speaker]` | raylib player |

The output of these tools is derived from the game data (the repository is private, so it may be
committed; `build/` itself is ignored as build output).

## Whole-game tests

The route itself, written for people: `PLAYTHRU.md`.

The game is played from the title screen to the end credits by scripts in `tests/play/`:
`difficulty/{practice,expert}.play` (the choice on the title screen) followed by the chapters `01_cliff.play` ..
`14_loom.play`. They are written in a small language (`obj 523`, `dobj 466`, `draft opening reverse`, `idle`,
`checkpoint pool`, ...; see the header of `tools/playscript.py`) and compiled by running loomrun: every wait
is resolved against the engine itself. The result is plain input (frame, mouse x/y, click), with no game data.

| command | what it checks | time |
|---|---|---|
| `make playthrough` (in `make check`) | **strict**: replays the frozen inputs `tests/play/{practice,expert}.input`, once with the PC speaker and once with AdLib (the music device changes no game timing that the route depends on). At every checkpoint the game must be in the recorded room on the recorded frame, and the credits must be printed. Any change in game behaviour or timing fails it. | seconds |
| `make playthrough-adaptive` | **adaptive**: recompiles the `.play` scripts against the current build, so waits follow new timing, then checks the result the same way: can the game still be finished? | ~7 min per difficulty after a rebuild (answers are cached in `build/playscript.cache`) |
| `make playthrough-video` | nothing: **records** both frozen playthroughs for people to watch: `build/video/{practice,expert}-adlib.mkv` (`VIDEO_SOUND=speaker` for the PC speaker). 60 fps in step with the game's jiffies, cursor drawn, H.264 + AAC, a keyframe every second, one chapter per checkpoint, and an optional subtitle track with the frame and room on screen. Needs ffmpeg. One input: `tools/playvideo.py INPUT [-o OUT.mkv\|.mp4] [--sound] [--frames N] [--scale N] [--square]` | ~6 min per difficulty |
| `make playthrough-update` | freezes the adaptive inputs as the new strict ones, after a change that intentionally alters timing | as above |

A failure names the last checkpoint passed and the first one missed, e.g.
`practice.input: FAIL at checkpoint 'cell' (frame 35684): room 37, expected 38; broke after checkpoint 'rusty'`.
To look at it: `build/loomrun ../originalLoom --frames F --input tests/play/practice.input --objects --ppm F shot.ppm`.

When the game behaviour must stay identical to ScummVM, compare the strict inputs against a ScummVM reference
(below): the inputs work unchanged with `LOOM_INPUT`. At release 1.0 both whole-game runs (Practice 70160 frames,
Expert 70071) match ScummVM in every trace record, byte for byte in the speaker PCM (and for Practice in the
AdLib PCM too, Phase 8), and pixel for pixel in the
screenshots taken along the way.

## C64 mode

An optional look: the game as a Commodore 64 could show it, within the VIC-II's limits. Only the picture
changes; the game runs exactly as in EGA mode (`make check-c64` plays the whole game in it and compares the
trace with an EGA run).

- **Screen**: one multicolour bitmap, 160x200. Each 4x8 cell shows the background colour plus at most 3 of
  its own. The background colour may differ between the text band, the room and the verb area (a raster split).
- **Rooms, objects, verb images (the distaff)** are converted ahead of time by `tools/c64conv` with
  mc64convert. Objects are solved inside their whole room, so their cells match the cells around them.
- **Actors and the cursor are hardware sprites**: multicolour 12x21 (24x21 game pixels), 2 colours shared by all
  sprites (kept from frame to frame while they still serve nearly as well, so a still actor keeps its colours)
  and 1 of each sprite's own; the cursor is a hires sprite. There are 8 sprites, reused further down the
  screen once their previous use has ended (multiplexing), and only where the raster interrupt can rewrite them
  in time: each frame is decided as the program of register writes the real C64 runs (loom64), with a cycle
  model of its handler. Sprites are placed front to back; those that cannot be placed are painted into the
  bitmap in their actor's colours (with the cells' colour limits), so crowded scenes stay still, as in the
  original, instead of flickering. The picture is composed every second game tick (loom64 needs the
  time), and on any tick that shows or removes the pause or restart banner. `loomrun ... --c64 PACK --ppm F OUT --vic VIC` also writes frame F as VIC-II state and
  interrupt program (loom64's display tests use it). Hiding actors behind the scenery (z-plane) and behind
  text is done on the sprite data, in software. Costume cels are halved ahead of time, keeping their colour slots,
  so the scripts' actor palette changes still work.
- **Text** is drawn into the bitmap with loomrt's own C64 font: an original 3-pixel-wide design for
  multicolour pixels, not taken from the game, so it lives in the repository (`tools/c64conv/mkfont.py`
  generates `tools/c64conv/font-c64.txt`; edit the table there and `make c64` again). Each line is laid out
  with this font's widths: paragraphs keep their left edge, other lines stay centred where the game put them. Where text meets a cell that
  already uses 3 other colours, it wins and the cell's least important colour gives way (attribute clash).

Build the pack (needs Go and the converter library at `../../mc64convert`, i.e. next to the `loomplayer`
folder; `tools/c64conv/go.mod` points to it):

```
make c64              # build/c64/loom.c64pak (about 2.4 MB, seconds), previews in build/c64/preview/
build/loomplay ../originalLoom --c64
make check-c64        # whole game in C64 mode: same trace as EGA, plus sprite/clash statistics
make playthrough-video-c64   # the playthrough videos in the C64 look
C64CONV_FLAGS='-palette "Colodore (PAL)" -font tools/c64conv/font-c64.txt' make -B c64   # another palette (c64conv -list-palettes)
```

Over the whole Practice game: up to 32 sprites shown at once (38 wanted), sprites left out in about 14% of
frames, text clashing with colours in about 8.5%. Anything missing from the pack is converted at run time with
a simpler method; the F11 line in loomplay counts those (0 with a full pack).

The pack and everything under `build/c64/` are derived from the game data (fine in this private repository).

## SID mode

An optional sound: Loom's music and effects as a Commodore 64's SID chip can play them, built the same
way as the C64 look (export, convert, a file on disk that loomrt loads). The file is a standard PSID
`.sid`: a 6502 sound driver (`tools/sidconv/driver.asm`) with every sound in it, one subtune per sound,
so it also plays in any SID player (sidplayfp, VICE's `vsid`). loomrt plays it on its own 6502 and SID
emulation (`src/cpu6502.c`, `src/sid.c`), calling the driver like a C64 game would: start and stop a
sound, and play once per frame. The game logic keeps running the AdLib player for its timing, so the
game is exactly the AdLib game (`make check-sid`); every sound it starts or stops goes to the SID too.

- **Music** is converted from the AdLib arrangement (up to 9 voices) to the SID's 3: voice 1 the melody
  (the highest line), voice 2 the bass (the lowest), voice 3 everything else, as arpeggio chords (one note
  per frame, the C64 way of playing harmony on one voice). Each AdLib instrument becomes a SID waveform
  (sawtooth, pulse with a slow width sweep, triangle; noise for the one percussive one) and an ADSR from
  the OPL envelope's real times.
- **Effects** are captured from the AdLib player and the emulated OPL frame by frame (pitch and loudness)
  and replayed as SID register changes; loudness follows the sustain level. The spell notes (the
  distaff's c d e f g a b c, sounds 1-8) are plain loud beeps instead: a square wave on one voice at full
  level for the note's length, so a draft is heard over the music (`sidconv -beeps` chooses which effects). The looping ambience (an
  effect that never repeats exactly) loops at the point where it is closest to its start.
- **3 voices, shared**: an effect takes the voice that matters least (chords, then bass, then melody)
  and gives it back when it ends; the music keeps its place meanwhile.
- **PAL**: the SID runs at the PAL clock (985248 Hz) and the driver plays once per PAL frame (50 Hz,
  the vertical blank; the PSID says so), in loomrt too: every 882 samples, whatever the game's 60 Hz.
- **Tuning**: by default the notes are exactly those of the AdLib original (within 0.2 cents), which is
  itself about 15.5 cents flat of standard pitch (A = 436.1 Hz). For standard pitch instead:
  `build/sidconv -tuning a440 build/sid/loom.sidsrc build/sid/loom.sid` (music and spell notes on A440,
  the other effects raised by the same 15.5 cents).

```
make sid                       # build/sid/loom.sid (about 41 KB, $1000-$B038), needs Go
build/loomplay ../originalLoom --sid           # F10: SID <-> AdLib, any time
build/loomplay ../originalLoom --c64 --sid     # the whole C64 experience
make check-sid                 # whole game with the SID rendered: same trace as AdLib
make playthrough-video-c64     # videos in the C64 look with the SID sound
make playthrough-video-c64-scenes   # the same with sprite colours fixed per room (a variant, LOOM64PORT.md 13.4)
build/sidrender build/sid/loom.sid 25 30 out.raw   # one sound, 30 s, raw s16 mono 44.1 kHz
vsid -tune 24 build/sid/loom.sid                # in VICE (subtunes follow the sound numbers; there is no sound 24)
```

`tools/sidconv/driver.bin` is the assembled driver and is kept in the repository, so building the .sid
needs no assembler; after changing `driver.asm`, `make sid-driver` reassembles it with 64tass.
The .sid is derived from the game data (fine in this private repository).

## loom64: Loom on a real C64

`loom64/` is a port to a stock PAL Commodore 64 with a 1581 drive (2 D81 disks, cc65 + assembly), built on the C64 mode's rules
and the SID driver. Plan and results: [LOOM64PORT.md](LOOM64PORT.md); how to build and run its tests:
[loom64/README.md](loom64/README.md). Its build outputs, like everything made from the game data, go to
`build/loom64/` and stay local.

## Reference trace (ScummVM)

`tools/scummvm-trace.patch` adds a `LOOM_TRACE` recorder to ScummVM (format: `docs/TRACE_FORMAT.md`).
Apply it to a ScummVM checkout (or a `git worktree`) and build only the SCUMM engine:

```
git apply /path/to/loomrt/tools/scummvm-trace.patch
./configure --disable-all-engines --enable-engine=scumm --disable-engine=he,scumm_7_8 --enable-release
make -j$(nproc)
LOOM_TRACE=ref.trace LOOM_TRACE_OPS=1 LOOM_FAST=1 LOOM_FRAMES=2000 LOOM_INPUT=tests/practice.input \
  ./scummvm --random-seed=1 --music-driver=pcspk --render-mode=ega --talkspeed=113 -p <datadir> loom
build/loomrun <datadir> --replay ref.trace          # diff loomrt against it
```

For sound, add `LOOM_AUDIO_SYNC=1 LOOM_PCM=ref.pcm` and `--music-volume=255`, then compare with
`build/loomrun <datadir> --replay ref.trace --sound-check --pcm ours.pcm` and `cmp ref.pcm ours.pcm`.
For AdLib, run ScummVM with `--music-driver=adlib --opl-driver=nuked --music-volume=255 --sfx-volume=255`
instead of `--music-driver=pcspk`, and loomrun with `--sound adlib`. Under `LOOM_AUDIO_SYNC` the patch takes the
emulated OPL chip off the mixer, runs it at 44100 Hz and pulls its samples once per frame. It writes the left
channel, which is what loomrt plays, and warns once that the right one differs: Nuked's OPL3 delays some
operators by one sample on one side only.

Add `LOOM_SHOT=240,1600 LOOM_SHOT_DIR=dir` to save ScummVM's screen after those frames (`LOOM_SHOT_RANGE=3892-4191`:
after each frame of a range). Then run
`build/loomrun <datadir> --replay ref.trace --ppm 1600 ours.ppm` and compare the two images.

loomrt's random numbers are a port of ScummVM's `Common::RandomSource`, so a free-running loomrun with the
default seed 1 follows the same course as `scummvm --random-seed=1`. That is why input compiled with
loomrun (`make build/practice.input`) can be fed to ScummVM unchanged as `LOOM_INPUT`.

## Layout

```
src/res.[ch]     resource loader: XOR, index, chunk validation, room + object header parsing
src/disasm.[ch]  v3 opcode table + operand decoder (shared by tools and, later, the VM)
src/gfx.[ch]     EGA strip/mask decoder, object drawing rules (pure C; raylib only in tools)
src/engine.h     engine state (mirrors ScummEngine) and module interfaces
src/vm.c         script slots, scheduler, cutscenes, sentence (script.cpp)
src/opcodes.c    the opcodes Loom uses (script_v5/v4/v3.cpp)
src/object.c src/room.c src/boxes.c src/actor.c src/camera.c src/verbs.c
src/text.c src/charset.[ch]   messages, drawString, CharsetRendererV3
src/costume.[ch] classic costume loader, animation and renderer
src/render.[ch]  frame composition (room canvas + screen/text layers)
src/loop.c       resetScumm/resetScummVars, scummLoop, processInput
src/trace.[ch]   loomtrace writer (same format as the ScummVM patch)
src/sound.[ch]   sound queue, isSoundRunning, music timer, output ring buffer
src/save.[ch]    save games (own format) for o4_saveLoadGame / loadVars
src/player_v2.[ch] PC speaker player (port of ScummVM Player_V2Base / Player_V2)
src/player_ad.[ch] AdLib player (port of ScummVM Player_AD, with EmulatedChip's 472 Hz callback timing)
src/c64.[ch]     C64 mode: pack loader, VIC-II model (cells, sprites, multiplexer), cell fitter
src/c64pack.h    formats shared by c64export, c64conv and c64.c
src/sidplay.[ch] SID mode: loads the .sid, calls its driver, renders; sound.c keeps it in step
src/sid.[ch]     a SID chip (oscillators, noise, ring/sync, ADSR counters, filter)
src/cpu6502.[ch] a 6502 CPU for the driver
src/sidpack.h    the sidexport source format and the driver's entry points
src/opl/         Nuked-OPL3 1.8-fast.2 as in ScummVM, C core only (LGPL-2.1-or-later, compatible with the GPL)
src/main.c       raylib player
tools/           lfl_dump, opscan, loomdis, roomcheck, roomview, loomrun, ScummVM trace patch
tests/           input scripts (no game data): practice, walk, distaff (test hooks), esc, village, saveload
tests/play/      the full playthrough (PLAYTHRU.md is the same route as a guide for people): 14 chapters, difficulty/{practice,expert}.play, and the frozen
                 compiled inputs practice.input / expert.input
docs/            findings and formats
```
