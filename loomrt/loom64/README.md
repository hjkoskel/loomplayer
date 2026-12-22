# loom64

Loom on a stock PAL Commodore 64 with a 1581 drive, from D81 disk images (2 disks): a port of loomrt (the parent directory) to
cc65 C and 6502 assembly. The plan, its decisions and the measured results are in
[../LOOM64PORT.md](../LOOM64PORT.md).

Status: **phase 1 done**: the whole game converted and laid out on disks, verified on the C64. The game
does not run yet.

## Needs

- cc65 (cl65, ca65, ld65; tested with 2.18), Go 1.22+;
- VICE (`x64sc`, `c1541`, `vsid`) for the tests; ImageMagick (`magick`) for the screenshot comparison;
- loomrt built in the parent directory, with its C64 pack and SID source (`make`, `make c64`, `make sid` there)
  and `build/l64export` (`make` there builds it);
- the game data where loomrt finds it (`DATA`, default `../../originalLoom` from here).

Everything built from the game data goes to `../build/loom64/`. Keep it local.

## Phase 0 (`make` targets)

| Target | What it does |
|---|---|
| `make spike` | `../build/loom64/spike/spike.d64`: a viewer that loads frames of the game from the disk (loom64's own sector-chain index, KERNAL block reads) and shows them with the raster interrupt (background splits, multiplexed sprites) while the SID driver plays a music. `SPIKE_FRAMES` (playthrough frames) and `SPIKE_TUNE` (sound number) choose what. |
| `make spike-run` | the spike disk in VICE (space: next frame) |
| `make spike-check` | every spike frame in VICE equals loomrt's C64 render, pixel for pixel |
| `make bench` | the interpreter core's code size (C and assembly) and speed: a loop of Loom's common opcodes timed with the CIA |
| `make test` | Go unit tests (the D81/D64 writer, checked against `c1541`; LZ; the C64 forms and the index) |

## Phase 1 (`make` targets)

| Target | What it does |
|---|---|
| `make disks` (default) | the game as loom64 disks: `../build/loom64/disks/loom64-1.d81`, `-2.d81` and `disks.list` (`make -B disks DISK_FORMAT=d64`: 1541 disks instead). Runs both whole-game playthroughs with `loomrun --resuse` to learn which room visit uses what, then `tools/mkdisks` (sizes and layout are printed and kept in `mkdisks.txt`), and writes [diskplan.md](diskplan.md): what each disk holds, and how the same files would split over D64 (1541) disks. Disk 1 boots the phase 1 check for now. |
| `make disks-check` | boots disk 1 in VICE; the check program reads every resource on every disk, unpacks it with the 6502 decoder and compares its CRC with the index, while the script swaps disks when asked. Drive 8 is a 1581 (a 1541 for D64s); `P1_TDE=--tde` emulates the real drive instead of VICE's virtual one. |
| `make loader-check` | phase 2: the 1581 fast loader (`src/drive/d1581.s` in the drive, `src/lib/fastload.s` on the C64) reads and verifies every resource on every disk in VICE with an emulated 1581. It must refuse the previous disk and an empty drive before the right disk goes in. It reports the loader's speed in C64 time. |
| `make browser-check` | phase 2: the room browser shows every room from disk in VICE with an emulated 1581: drawn from its background blocks and scrolled from end to end, with its room logic and cel list loaded into the heap. It asks for the other disk, which goes in only after the previous disk and an empty drive are refused. Screenshots of each room's start, middle and end go to `build/loom64/browser/`. |
| `make browser-check-reu` | the development route (`LOOM64PORT.md` 14): the same with a 2 MB REU, every room shown twice. The second pass must come from the REU alone (0 sectors read, no disk asked for), and its room areas must match the first pass's (a CRC of bitmap, screen and colour RAM at every checkpoint). |

`tools/memplan.py` (phase 2) reports how much heap the game needs frame by frame, from loomrt's trace, `loomrun --celuse` and `mkdisks -sizes` (LOOM64PORT.md 13.1).

Do not "validate" a loom64 disk with c1541 or a drive: the resources are sector chains without
directory entries, and validation frees them.

## The game (LOOM64PLAYABLE.md)

| Target | What it does |
|---|---|
| `make game` | the game on disks: `../build/loom64/game/loom64-1.d81` (disk 1 with the game as its boot file and the overlays as `LOOM64.OVL`), disk 2 from `make disks`. Needs a 1581 and a 2 MB REU; PAL. |
| `make game-run` | the game in VICE |
| `make game-video GAME_VIDEO_TICKS=N` | a playthrough video from VICE (`tools/vice/gamevideo.py`): the game's test build plays the practice replay to tick N (default 1495), captured frame by frame as the C64 shows it (borders, load bar, the real speed) with the SID sound, into `../build/loom64/video/practice-vice-N.mkv` (H.264 + AAC, 50.12 fps, chapters, a tick subtitle track). Runs at the real speed for the sound, about 1.5× the C64 time; `GAME_VIDEO_OPTS=--no-sound` runs in warp. Its last frame must equal loomrt's C64 picture of tick N (a tick that composes in both, as 355 or 1495). |
| `make game-check GAME_TICKS=N` | the game's test build boots from its own disk 1 in VICE, replays the practice input to tick N, and stops. Its VIC-II state must equal loomrt's, and its screen loomrt's C64 picture of that tick, pixel for pixel. |

## Layout

```
cfg/spike.cfg         ld65 map of the spike viewer (SID driver at $1000, code from $2C00)
cfg/bench.cfg         ld65 map of the benchmark (zero page $02-$8F for the program)
cfg/p1check.cfg       ld65 map of the phase 1 check (program below $2800, buffers above)
src/spike/main.c      the viewer: index, sector chains, frame setup
src/spike/display.s   the raster interrupt: runs loomrt's per-frame program of register writes
src/engine            phase 3: loomrt's game logic ported by hand to C89 (LOOM64PORT.md 15)
src/bench/engine      phase 0's interpreter subset: vm.[ch], ops.c, vmcore.s (the hot path in assembly),
                      optab.h (the opcode table, generated from loomrt's disassembler)
src/bench/main.c      interpreter benchmark
src/lib/unlz.s        the LZ decoder (format: tools/lz)
src/lib/crc16.s       CRC-16/CCITT-FALSE
src/lib/fastload.s    the fast loader, C64 side (flinstall.c uploads the drive side)
src/drive/d1581.s     the fast loader, drive side (runs in the 1581)
src/p2load            the phase 2 loader check
cfg/loom64.cfg        the game's memory map (src/lib/heap.s: the heap is what it leaves)
src/lib/res.[ch]      the resource manager: disk index, disk requests, byte ranges of a resource,
                      a heap of whole resources with LRU eviction; with an REU, a cache of every chain read
src/lib/reu.[ch]      the REU: detection (size), DMA to and from it
src/browser           the phase 2 room browser (display.s: its raster interrupt)
src/p1check/main.c    phase 1 check: reads, unpacks and checks every resource on every disk
tools/d64             Go: D81 and D64 writer (PRG files and index-only sector chains)
tools/mkspike         Go: loomrun --vic dumps + test .sid -> the spike disk
tools/lz              Go: loom64's LZ (optimal parse) and its reference decoder
tools/mkdisks         Go: loomrt's exports -> C64 forms (forms.go) -> disk layout (layout.go) -> D81s (write.go)
tools/memplan.py      heap demand per frame, from loomrt runs (phase 2)
tools/vice/           VICE helpers: remote monitor, screenshot comparison, the spike, phase 1 and phase 2 checks,
                      the game check (game.py)
src/game/main.c       the game: the loop, a tick each 5 frames, the REU's map (-DGAME_REPLAY: its test build)
src/game/boot.s       the start-up (ONCE): drive and REU checks, LOOM64.OVL from disk 1 into the REU
src/game/irq.s        the display interrupt: the compose's display program (splits, sprites)
tools/ovlpack         Go: the overlay banks packed for disk 1 (LOOM64.OVL)
```

GPLv2+, like loomrt.
