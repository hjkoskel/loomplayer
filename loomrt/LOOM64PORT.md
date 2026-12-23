# LOOM64PORT — Loom on a real Commodore 64 (plan)

A port of loomrt to the Commodore 64: the game runs on a PAL C64 from D81 disk images (a 1581 drive). The code lives in
`./loom64`. It is written in C with cc65, with assembly where speed or size demands it. It builds on
what loomrt already has:

- the SCUMM v3 engine as a known-good reference (traces of whole playthroughs);
- the C64 mode's VIC-II model and the asset conversion it validated;
- the SID mode's 6502 sound driver and converted sounds.

Status: **phase 1 done** (2026-12-03). Results and the decisions they led to: sections 11 (phase 0)
and 12 (phase 1).

## 1. Decisions (from the user)

| Decision | Choice |
|---|---|
| Machine | **Stock PAL C64 only**: 64 KB, no REU or other expansion (985248 Hz, 312 raster lines, 50 Hz frames). No NTSC timing paths. **Development route (2026-12-03):** the game is first built complete with a 2 MB REU in VICE (P3-P8), then fitted to the stock C64 (P9, section 14). |
| Drive | **A single 1581** (device 8; changed from the 1541 after phase 1, see 10). All disk access, including saves, works with one drive and disk swaps. |
| Media | **D81 disk images** (1581, 80 tracks of 40 sectors, 3200 blocks; about 780 KB of file data a disk): the game takes **2 disks**. mkdisks can still write D64s (`-format d64`, 13 disks) for comparison. |
| Toolchain | **cc65** (cl65/ca65/ld65; V2.18 installed, `c64-overlay.cfg` available), with **ca65 assembly** for hot paths, IRQ code, the loader and the SID driver. loomrt's logic is ported by hand to C89 (2026-12-04, section 15). |
| Look | The loomrt C64 mode: multicolour bitmap 160x200 with per-area background colours (raster split), actors as multiplexed MC sprites (those beyond 8 per line painted into the bitmap), and loomrt's own C64 font (`tools/c64conv/font-c64.txt`). |
| Sound | The loomrt SID mode: the AdLib arrangement in 3 voices (melody, bass, arpeggio chords), effects stealing a voice, spell notes as loud square beeps, PAL clock and 50 Hz play rate. |
| Use | Personal use. The disk images contain converted game data, so they are build outputs (`build/loom64/`, git-ignored), as with the other derived files of this project. |
| Copy protection | Skipped, as in loomrt. All three difficulty levels supported. |
| **Correctness** | **A must.** The game must behave exactly as loomrt (and so as the original): same scripts, same outcomes, whole game completable on every difficulty. Where the C64 is too slow, the game runs slower, never simplified. Every phase is gated by the differential test (section 6). |
| **Quality** | **Kept high.** No dropping of detail to save disks or memory: all rooms, object states, animations, music and effects, at the C64 mode's full quality. |
| Disks | **Multiple disks are fine.** The game asks for a specific disk by number when it needs one, and checks it is the right one. |
| Loading | **A progress bar** whenever the loader works (room changes, music, disk reads), so the player sees it is not stuck. |

## 2. What we already have (reuse map)

| loomrt piece | Use in loom64 |
|---|---|
| `src/*.c` engine (vm, opcodes, object, boxes, actor, camera, room, text, charset, costume, verbs, sound queue, save, loop) | **The behavioural reference.** The port reimplements it for a 16-bit, 64 KB machine; every function has a loomrt counterpart to compare against. |
| `build/loomrun --trace` / playthrough inputs `tests/play/{practice,expert}.input` (40 checkpoints each, credits reached) | **Differential testing**: the C64 build replays the same inputs; its state at checkpoints must equal loomrt's. |
| `tools/c64export` + `tools/c64conv` (Go, mc64convert) | Room, object and verb-image cells (already exact VIC-II cell format: 8 bitmap bytes, screen byte, colour byte), costume cels halved with their colour slots. These are re-packed for the C64: compressed, column-wise. |
| `src/c64.c` (VIC-II model) | The **rules**, proven on the whole game: cell fitting (`cell_encode`), sprite allocation and multiplexing (lower number in front, reuse after a 1-line gap, the rest painted into the bitmap), shared sprite colours, text clash policy. It is the golden reference for screenshots (`loomrun --c64 --ppm`). |
| `tools/c64conv/font-c64.txt` | The text font, used as is (original design, 3+1 pixel cells). |
| `tools/sidconv/driver.asm` (64tass), `sidconv` | **The sound driver, used on the real machine.** It needs to load sound data in parts (see 7) and to be assembled with ca65 (or kept as a 64tass binary). |
| `src/cpu6502.c`, `src/sid.c` | A quick check of 6502 code without starting VICE (sidrender-style unit runs of driver and loader routines). |
| `make check-c64`, `make check-sid` | Proof that the C64 look and SID sound are presentation-only. loom64 keeps that split: the logic is the engine's, and the presentation is the C64 mode's rules. |

## 3. The budget (measured from the game data and loomrt)

### 3.1 Data

| Data | Original (LFL) | C64 form (from the loomrt pack) | Estimate packed for disk |
|---|---|---|---|
| Room backgrounds (73 rooms) | 662 KB (EGA RLE strips) | 658 KB of cells; widest rooms 120x18 cells = 21.6 KB, median 7.2 KB | ~250-330 KB (LZ, column-wise) |
| Room other: objects, local scripts, boxes, z-planes | 445 KB | object images 190 KB of cells; z-planes halved to MC resolution | ~180-220 KB |
| Verb images (distaff, icons) | in objects | only those the game shows (setVerbObject); a few dozen of the 573 exported | ~10-20 KB |
| Costumes (159) | 634 KB | 3042 cels = 9487 sprite blocks = 607 KB as raw sprite data | ~250-330 KB (stored as half-width RLE, made into sprites at run time) |
| Global scripts (115) | 61 KB | the SCUMM v3 bytecode, unchanged | ~45 KB |
| Sounds | 168 KB (AdLib + speaker) | 41 KB SID data (driver 2.4 KB) | ~41 KB |
| Charset/font, 00.LFL index | 7 KB | font 1 KB, own index | ~5 KB |
| **Total** | **2.1 MB** | **~1.7 MB unpacked** | **~0.8-1.0 MB: about 5-6 disk sides** |

Loom is built from regions (the island, the Glassmakers, the Shepherds, the Forge, Crystalgard, the
swamp, the Abbey...). Disks are cut by region so a swap happens on a journey, not in a scene.

### 3.2 Memory (64 KB, ROMs banked out while playing)

A proposed map, to be confirmed by the P0 spikes:

| Range | Size | Use |
|---|---|---|
| `$0000-$00FF` | 256 | zero page: cc65 runtime + engine hot variables (script PC, actor pointers) |
| `$0100-$01FF` | 256 | 6502 stack |
| `$0200-$07FF` | 1.5 KB | sprite multiplexer tables, loader buffers, IRQ state |
| `$0800-$9FFF` | 38 KB | **code** (resident) + cc65 C stack + engine state |
| `$A000-$BFFF` | 8 KB | **resource heap** (under BASIC ROM, which is banked out) |
| `$C000-$C3FF` | 1 KB | screen RAM (VIC bank 3): MC colours `%01/%10` |
| `$C400-$CFFF` | 3 KB | sprite blocks (48) |
| `$D000-$DFFF` | 4 KB | I/O; the RAM under it holds 64 more sprite blocks (the VIC in bank 3 sees RAM here) and heap |
| `$E000-$FF3F` | 8 KB | the bitmap (under the KERNAL ROM) |
| `$D800` colour RAM | 1 KB (nibbles) | `%11` colours; it cannot be double-buffered |

The engine state that must stay resident (sizes from loomrt):
- 800 VARs × 2 bytes, plus 2048 bit variables: 1.9 KB;
- 1000 global object owner/state entries: 1 KB;
- 13 actors, 20 script slots, the 100-entry resource tables and strings: about 2 KB.

That totals about 5-6 KB. The heap must hold the current room's scripts, objects, boxes and z-plane,
its compressed background, the costumes on screen and the current music. That is easily 20-30 KB in
big rooms, more than `$A000-$BFFF`. Hence:

- **The target is fixed: stock 64 KB, one 1581 (first planned: one 1541), no REU.** P0 measures the engine's code size under
  cc65 against a budget of about 28 KB resident. If the code or the heap does not fit, the remedies
  are, in this order:
  1. **Assembly** for the densest code. Hand-written 6502 is typically 2-3x smaller than cc65 output
     for table-driven code like opcode handlers.
  2. **Code overlays** for what runs rarely: room entry/exit setup, save/load, title and difficulty
     screens, the disk-request screen. Overlays are **duplicated on every disk**, so loading one never
     needs a swap (single drive).
  3. **A smaller resident heap, more reloading**: resources the room does not need right now (costumes
     of actors off screen, music not playing, global scripts not running) are dropped and loaded again
     when used. This is slower, with the progress bar showing, but never wrong.
  4. **All of RAM in use**: the RAM under BASIC, KERNAL and I/O is used for data and sprite blocks;
     the ROMs are banked in only during KERNAL disk access.
- Quality and correctness are not traded for memory (section 1); time is.

### 3.3 Time

PAL: 19,656 cycles per frame (63 × 312). In DOS the game logic runs a tick every **6 jiffies** of 1/60 s
(99.8% of loomrt's playthrough frames), 10 ticks a second. **The PAL port runs on 50 Hz** (user
decision, 2026-12-04): a tick is **5 frames** of the raster (0.0998 s), and the engine still advances
the game's timers by 6 jiffies a tick, so the logic and replays are the same as in DOS. That gives
**~98,300 cycles per tick** for:

| Work per tick | Estimate | Notes |
|---|---|---|
| IRQs: raster splits, multiplexer, SID play, mouse, the tick count (all 50 Hz) | ~15-25 K | multiplexer ~2-4 K per frame with 10-16 sprites |
| Bad lines + sprite DMA | ~8-12 K | bitmap mode: 25 bad lines per frame |
| Script interpreter | ~5-25 K | measured (11): Loom runs 13 opcodes per tick on average, 54 at the 99th percentile; the assembly core takes ~430 cycles per opcode (cc65 C: 1,400-1,900) |
| Actors: walking (boxes), animation | ~5-15 K | box math 16-bit; path tables cached per room |
| Sprite building: cel → sprite blocks, z-plane masking | ~10-20 K | only when a cel or position changes; masks AND'ed from a per-room MC z-plane |
| Camera scroll (one cell column = 8 game px) | ~45 K when it happens | shift 640 cells (bitmap 5 KB + screen 640 B + colour RAM 640 B) + decode the new column; spread over 2 frames, colour RAM raced in the border |
| Text, verbs | small | per change only |

That fits, but without much room to spare. Assembly goes first into opcode dispatch, cell copying/scrolling,
sprite masking and decompression. When the C64 is slower than the 5-frame tick, the engine sees a larger
delta, as SCUMM does on a slow PC. The game stays correct, only less smooth.

## 4. Architecture

```
loom64/
  Makefile               cl65 builds, the disk builder, VICE test runs
  cfg/loom64.cfg         ld65 memory map (3.2), overlay segments
  src/
    main.c               boot, region/disk handling, main loop
    vm.c opcodes.c       SCUMM v3 interpreter (dispatch + hot opcodes in vm.s)
    object.c actor.c boxes.c camera.c verbs.c text.c save.c sound.c loop.c
    room.c               room entry, column decoder, object cells
    sprites.c            cel -> sprite blocks, masking, allocation (src/c64.c rules)
    res.c                resource manager: heap, LRU, load requests by index
    irq.s                raster IRQ chain (50 Hz): splits, multiplexer, SID play, the game tick
    loader.s             disk loader (KERNAL first, own fast loader later)
    lz.s                 decompressor (streamed into the heap or straight into the bitmap)
    mouse.s              1351 mouse (SID POT) + joystick cursor
    sid/driver.s         the loomrt SID driver (ca65), with per-sound data loading
  tools/
    mkdisks/             Go: game data -> C64 resources -> D81 images (reuses c64conv/sidconv code)
    replay/              playthrough inputs -> C64 replay files; VICE remote-monitor checkpoint dumper
```

### 4.1 Engine

- **Port, not a recompile.** loomrt is C99 with 32-bit ints, mallocs and 64 KB arrays. loom64 keeps
  the same structure and names, but uses `uint8_t`/`int16_t` everywhere, static tables, and no
  floating point (cc65 has none). Each module has its loomrt file as the specification, so a mismatch
  in a trace points at one function.
- **Scripts stay bytecode.** SCUMM v3 bytecode is compact (61 KB global, the rest in rooms) and is
  interpreted as on the PC. Global scripts are loaded on demand like any resource (the original's model).
- **Determinism** for testing: the same RNG as loomrt (seedable), the same tick deltas in replay mode.
- **Timing:**
  - Everything runs on the 50 Hz raster IRQ: display, sound and the game tick (5 frames). There is
    no 60 Hz timer; VAR_TIMER and the music timer advance 6 jiffies a tick, the game's own units.
  - Music position and `isSoundRunning` follow the driver's own state.
  - The AdLib timing that loomrt used for logic is not available here. The driver's sounds were
    converted from AdLib timing, so their lengths match within a frame.

### 4.2 Display

- **Layout as the loomrt C64 mode:** text rows 0-15 (2 cell rows), room 16-143 (16 rows), verbs 144-199.
  Each area has its own `$D021` background colour via a raster split.
- **Rooms** are stored column by column: one cell column = 18 cells × 10 bytes, LZ-packed per column.
  Entering a room decodes the visible 40 columns. A camera step shifts the screen one column and decodes
  one column, with 6 KB of copying in assembly. Colour RAM is updated while the beam is in the lower
  border/text area.
- **Objects** are pre-solved cells over their room (as `c64conv` does now) and are pasted on state changes.
- **Text** is drawn into the bitmap with the C64 font, with the clash policy of loomrt's `c64.c`.
  Lines are laid out with the C64 font's widths, centred or left-aligned like loomrt.
- **Actors are MC sprites**, built from half-width cels:
  - a costume cel becomes 1-3 sprite columns × n rows of 21 lines;
  - the 2 shared sprite colours are chosen per room (or scene) from the actors present, plus 1 own colour each;
  - the z-plane is kept as a 1-bit MC-resolution mask per room, AND'ed into sprite data when an actor
    moves or changes cel.
- **Multiplexer:**
  - sort by y, 8 hardware sprites reused after a 1-line gap, the cursor allocated first;
  - more than 8 on a line: the left-out ones rotate each frame (flicker), exactly the loomrt rules
    (2026-12-07: painted into the bitmap instead, the same ones while the scene is the same);
  - loomrt's whole-game statistics give a capacity target: up to 32 sprites at once and flicker in
    about 14% of frames.
- **Cursor:** a hires sprite, with the highest priority.

### 4.3 Sound

- The loomrt SID driver (`tools/sidconv/driver.asm`) runs as is on the real chip: it was written as C64
  code. It is called at 50 Hz from the raster IRQ.
- **Change needed:** today the .sid holds all 41 KB at once. loom64 keeps the driver, the frequency and
  instrument tables, and the 8 spell-note beeps (a few hundred bytes) resident. Each music piece (up to
  ~7 KB) is a resource loaded with its room: `sidconv` gets an output mode of one relocatable blob per
  sound (stream offsets relative to the blob), with the driver adding the base.
- The game's sound queue, `startSound`/`stopSound`/`isSoundRunning`, maps onto the driver's
  start/stop/status entry points (as `src/sound.c` does in SID mode).

### 4.4 Input

- **Changed 2026-12-07 (user): joystick driven, no mouse** (1351 mice are rare). The joystick in port 2
  (port 1 too) moves the cursor; fire is the left button. The keyboard is for keys (F-keys and Esc as in
  loomrt, Run/Stop as Esc). Details: [LOOM64PLAYABLE.md](LOOM64PLAYABLE.md) step 2. (Was: the 1351
  mouse in port 1 and the joystick in port 2.)
- **The cursor can also be moved with the keyboard**, so the game is playable with no mouse or
  joystick at all:
  - the cursor keys (and I J K L as an alternative, for one-handed play) move it, accelerating while
    held: 1 pixel per frame at first, up to 4;
  - Shift with a cursor key moves it 8 pixels at once;
  - Space or Return is the left button, and C= (Commodore) the right button.
  - All three devices drive the same cursor, so they can be mixed.
- Spell notes can also be played from the keyboard (C D E F G A B C), useful with a joystick.

### 4.5 Disks and loading

- **Two D81 disks** (phase 1 layout, [loom64/diskplan.md](loom64/diskplan.md)):
  - **disk 1:** the boot PRG, the engine, resident tables, the title and difficulty screens, and the
    story up to the Crystalgard area (practice room visit 124 of 180);
  - **disk 2:** the rest, with copies of the earlier rooms the ending returns to.
  - One swap per playthrough.
- **Resources are not KERNAL files** (a directory holds 144 (D64) or 296 (D81) entries; Loom has ~540
  resources).
  The disk builder writes each resource as a sector chain without a directory entry and records disk,
  track, sector and length in an index on disk 1, so loading is "read this chain".
- **Loader, in two steps:**
  1. KERNAL-based: bank the ROMs in, `U1` block reads (the 1581 understands them as the 1541 does).
     Simple and slow: about 490 bytes/s measured with a 1541 (phase 0).
  2. Own fast loader: drive code via M-W/M-E, 2-bit transfer, IRQs paused, ~5-8 KB/s. The plan does
     not depend on third-party loader code.
     - It is written for the **1581**: its 2 MHz 6502, its job queue and track cache (a whole track
       is read at once, so chains use interleave 1).
     - The 1581's burst mode needs a C128's fast serial bus, so it is not available on a C64.
- **Disk requests:** every image has its own disk ID (`L1`, `L2`, ...) and a label in its directory
  name ("LOOM DISK 3 OF 6").
  - When a resource lives on another disk, the game shows "Please insert LOOM disk 3" with
    "click or press fire when ready" in the text area.
  - It reads the BAM's ID to check. A wrong disk gives "This is disk 2, please insert disk 3", and the
    game waits again.
  - The game state is not touched while waiting.
  - The index on disk 1 is kept in memory, so no swap back to disk 1 is ever needed. Save games are the
    one exception: they go to a disk of the player's choosing.
- **Progress bar:**
  - Every load request (a room entry is a batch: background, objects, scripts, costumes, music) knows
    its total size from the index.
  - The loader draws a bar of 1 to 32 cells into the text area as sectors arrive. With 254 bytes per
    sector, it moves at least every few hundred ms even with the KERNAL loader.
  - The bar uses the fixed text-area colours, so it never clashes.
  - The raster IRQ keeps running during KERNAL-step loads, so the screen and music go on; the fast
    loader pauses IRQs only per sector, and updates the bar between sectors.
  - The bar shows only for loads that take longer than about 0.3 s, so small loads don't flash it.
- **Save games (single drive):**
  - The engine state (VARs, bit vars, objects, actors, script slots, current room; about 6-10 KB,
    loomrt's `save.c` as reference) is written as a KERNAL PRG file (`LOOM SAVE 1`..`8`) to a
    **save disk**. Saving banks the KERNAL in.
  - Loom's own save screen (room 70) drives it, as in loomrt.
  - The flow uses the same disk requests:
    1. "Insert your LOOM save disk".
    2. The disk is checked by its ID (`LS`).
    3. The game saves or loads.
    4. "Insert LOOM disk N" brings the region disk back.
  - A blank disk can be prepared from the save screen: the drive formats it with the `N:` command and
    the save disk ID, after a confirmation.
  - Loading a save asks for the region disk the saved room is on.

## 5. Data pipeline (`loom64/tools/mkdisks`, Go)

Built in phase 1; how it ended up (the formats are in the sources named):

1. **Extract** with the loomrt tools, into files kept in `build/` (derived from the game data):
   - `c64export`/`c64conv`: the C64 pack (cells, cels, verb images, font);
   - `l64export` (new): the rest, from the LFL files:
     - the room chunks without their images, every offset into them fixed;
     - the z-planes at full game resolution: loomrt's C64 mode tests the mask at the game pixel, and
       that pixel's parity follows the actor's x, so a halved mask would not be exact;
     - the costume structure, with each frame entry's cel header;
     - the global scripts, the global object table, and each object image's verb image hash;
   - `sidconv -l64` (new): the driver with its tables, and each sound as a relocatable blob;
   - `loomrun --resuse` (new): per room visit, in playing order, every resource used and every verb
     image copied, for both whole-game playthroughs.
2. **Convert to C64 forms** (`mkdisks/forms.go`):
   - room logic: unchanged (the scripts, objects, boxes);
   - room background (since 2026-12-23; column blocks before): as the game keeps it in the REU, so nothing
     is sorted at a room's entry: a 10-byte header (width and height in cells, background colour, zeros),
     the cells row by row (10 bytes each: bitmap, screen, colour), then the z-plane column by column;
   - room objects: the object images (cells), their own z-planes, and the room's verb images. Backgrounds and
     objects are packed in blocks of 1,280 bytes unpacked (`blocked`: u8 blocks, u16 offsets, the blocks), and
     their CRC is that of the packed bytes (every other resource's: of the unpacked);
   - costumes: the original structure, its frame entries pointing at loom64 cels. A cel is the original
     12-byte header (positions stay in game pixels) plus the half-width slots, column-major RLE;
   - verb images: Loom shows the picture of any object the player picks, so all 595 are kept. The 9
     that several rooms share (the distaff's) are resources; the rest go with their room;
   - sounds: relocatable blobs. The driver, font, colours and global object table are resident, loaded
     at boot.
3. **Compress**: loom64's own byte-oriented LZ (`tools/lz`; 6502 decoder `src/lib/unlz.s`, 175
   bytes; the game's, which copies runs of 6 bytes and more by the REU, 412). Its tokens are literal runs, near matches (1-byte offset) and far matches (2-byte offset),
   chosen by an optimal parse.
4. **Lay out the disks** (`mkdisks/layout.go`):
   1. The practice playthrough is cut **in time**: each disk holds everything a run of consecutive room
      visits uses (as many as fit), so a swap happens only on a room change.
   2. A later visit gets copies of what it needs. Every room's first disk also gets the room's whole
      bundle (what any of its visits used) where that fits.
   3. The expert playthrough is then played over the disks, and anything it misses is added.
   4. Resources no playthrough uses fill the space left on every disk.
   5. Off the tested paths, correctness never depends on the layout. The index on every disk names
      a disk for each resource it lacks, and the engine asks for that one.
5. **Write D64s** (`tools/d64`, `mkdisks/write.go`):
   - every resource is a sector chain without a directory entry, with interleave 10 for the KERNAL step;
   - each chain starts with a 6-byte header: both lengths and the CRC-16 of the unpacked data;
   - each disk's index is a chain from 17/0, 4 bytes for every resource of the game: type, id, and
     where its chain starts on this disk, or (track 0) which disk to ask for (13.4);
   - disk 1 also has the boot PRG `LOOM64` and keeps 200 blocks free for the engine; every disk keeps
     48 blocks free for code overlays;
   - the disks are named `LOOM64 DISK n/N`, with ID `Ln`;
   - output: `build/loom64/disks/loom64-1.d64` ... `-N.d64` and `disks.list`.

## 6. Testing

- **Unit, on the PC**: 6502 routines (decompressor, cell copy, sprite masking, driver) run in loomrt's
  `cpu6502.c` against Go/C reference outputs.
- **Visual**: VICE `x64sc` screenshots at chosen frames vs `loomrun --c64 --ppm` at the same frames.
  The same rules should give the same cells, and sprites are compared allowing for flicker.
- **Differential (the main one)**:
  - `tools/replay` turns `tests/play/*.input` into a replay file on a test disk;
  - a test build of loom64 runs it at fixed 6-jiffy ticks;
  - at every checkpoint it calls a marker routine; a Python script on VICE's remote monitor
    (`-remotemonitor`) stops there, dumps VARs, bit vars, objects and actors, and compares them with
    `loomrun --trace` at the same frame;
  - first mismatch = first bug, as with the ScummVM harness.
  - Whole game, practice and expert, in VICE warp mode.
- **Performance**: per-tick cycle counts with a raster-time marker (border colour) and VICE's cycle
  counter. A regression check that the walk-heavy and crowd scenes (e.g. the Council room, frame 2900
  of the playthrough: 17 sprites) stay within budget.
- **Disks**: the image writer is checked with `c1541` (list and validate, D81 and D64). `make
  disks-check` reads every resource once in VICE, with VICE's virtual 1581 or (`P1_TDE=--tde`) an
  emulated one.
- Real hardware: optional, at the end (a PAL C64 + 1581, or an SD2IEC/1581-compatible device with the
  D81s).

## 7. Phases

The steps from the phase 4 test build to a playable game (the order, the checks, the speed gap): [LOOM64PLAYABLE.md](LOOM64PLAYABLE.md).

Each phase ends with something runnable in VICE and a check that proves it.

| Phase | Work | Done when |
|---|---|---|
| **P0 Spikes** (done, see 11) | (a) cl65 project + ld65 config; a raster IRQ with 3 background splits showing one converted room (cells from the loomrt pack) with Bobbin as sprites. (b) Compile a first engine subset (vm, opcodes, object) with cc65: measure code size and opcode speed. (c) Go D64 writer + KERNAL loader reading one resource chain. (d) The SID driver in ca65 playing a music blob on the real (emulated) chip. | Screenshot matches `loomrun --c64`; size/speed numbers recorded here; **memory decision (3.2) made** |
| **P1 Pipeline** (done, see 12) | `mkdisks`: all C64 forms, compression, region layout, D81 images (D64 optional) | All resources on disks; a test PRG loads and verifies each one (checksums) |
| **P2 Runtime core** (done, see 13) | Memory map, IRQ chain (50 Hz), resource manager with LRU, **fast loader** (moved here from P9: the KERNAL reads ~490 bytes/s, see 11) with progress bar, disk requests with ID check | A room browser: walk through all 73 rooms from disk across all disks, scrolling; wrong disks are refused |
| **P3 Interpreter** (REU route, 14) | VM + opcodes, objects, scripts, verbs (logic only), boxes and walking, save state structures | Replay of the practice input matches loomrt's trace at the first 5 checkpoints |
| **P4 Rendering** | Room draw and scroll, object cells, text and clash rules, distaff/verbs, actor sprites, masking, multiplexer, cursor | Visual checks at the checkpoints; crowd scenes within budget |
| **P5 Sound** | Driver with per-sound loading, the sound queue, spell notes | Sound starts/stops at the same frames as loomrt SID mode |
| **P6 Input** | Mouse, joystick, keyboard (also moving the cursor); spell notes from keys | The game is playable by hand to the end of the island |
| **P7 Save/load** | Save screen (room 70), save files, load | The loomrt save/load test case passes on the C64 |
| **P8 Whole game** (REU route) | All regions, disk swaps, title, difficulty choice, credits | Practice and expert replays reach the credits with all 40 checkpoints equal |
| **P9 Stock C64** | Fit the finished game to 64 KB without the REU: the disk tier of the resource manager, overlays from disk, heap and code budgets (13.4), room 9 | The P8 replays reach the credits on a stock C64 |
| **P10 Speed & polish** | Assembly where profiles say, flicker tuning, smarter prefetch/LRU | Load times and frame rate recorded; optional real-hardware run (PAL C64 + 1581) |

## 8. Risks

| Risk | Mitigation |
|---|---|
| **Code + data do not fit in 64 KB** (biggest risk) | P0 measures early; then the remedies of 3.2 in order (assembly, overlays duplicated on every disk, more reloading, all RAM under the ROMs); no expansion hardware |
| cc65 code too slow for the interpreter | dispatch, variable access and arithmetic opcodes in ca65; profile with VICE |
| Camera scroll with colour RAM (not double-bufferable) tears | update colour RAM in the beam's shadow; scroll at tick rate, not every frame |
| Many disk swaps | solved by the 1581 (P1, 12): 2 D81 disks, 1 swap per playthrough (13 D64s would need 12-15) |
| A 1581 is rarer than a 1541 | D81s also work on 1581-compatible devices (SD2IEC and others); mkdisks still writes D64s (`-format d64`), but the engine's loader targets the 1581 |
| Sprite colours: 2 shared MC colours per room may not suit every actor pair | per-room choice by the converter (it knows which costumes meet), loomrt's rule as default |
| Slow loading | progress bar from the start (P2); fast loader in P9; resources packed; prefetch the next room's data while walking (memory permitting) |
| A rendering shortcut or a slow path changes game behaviour | logic never depends on presentation timing: ticks are game ticks; replays run at fixed ticks and must match loomrt at every checkpoint; no phase is done with a mismatch |
| Save game size vs disk | the state is small (~10 KB, about 40 blocks); saves go to a separate save disk (see 4.5) |
| Swapping with one drive is tedious | everything a region needs is on its disk (shared costumes, scripts and overlays duplicated); swaps only on journeys between regions and for saving |

## 9. Open questions (for the user)

None at the moment. Answered: stock C64 and a single drive (a 1581); as many disks as needed (no quality
cuts); a slower scene is acceptable, an incorrect game is not (see 1).

## 10. Decisions log

- 2026-12-03: plan created. PAL only, D64, cc65 + ca65, built on loomrt's C64 mode rules and SID driver;
  derived disk images stay local build outputs.
- 2026-12-03: multiple disks are fine; quality stays high (no detail cut to save disks); the game asks
  for a specific disk and checks it; the loader shows a progress bar; a correct game is a must (slower
  is acceptable, different is not).
- 2026-12-03: the mouse cursor can also be moved with the keyboard (4.4).
- 2026-12-07: towards a playable game (LOOM64PLAYABLE.md):
  - 5 ticks a second is enough;
  - a 2 MB REU is acceptable at first;
  - joystick driven, no mouse;
  - PAL only;
  - end to end first, then tuning with test and benchmark coverage.
- 2026-12-07: step 1 of LOOM64PLAYABLE.md is done. Disk 1 boots the game, with the overlays loaded from disk
  and the picture from the display interrupt. Disk 1 now keeps 420 blocks free for the game
  (`DISK1_ENGINE`; mkdisks `-engine`). It is still two disks, with one swap in each playthrough.
- 2026-12-03: stock 64 KB PAL C64 (no REU) and a single 1541 (the drive later became a 1581, below). Overlays and shared resources are
  duplicated on every disk; saves use a save disk with prompts.
- 2026-12-03: phase 0 done (section 11). Memory decision: stock 64 KB holds the game only with the
  engine mostly in assembly; C (cc65) for rare paths in overlays. The fast loader moves to P2. loomrt's
  C64 mode now decides the raster interrupt's program (background splits, multiplexer with a timing
  model), and loom64 runs that program as is.
- 2026-12-03: after phase 1: **a single 1581 drive with D81 images** instead of the 1541. The game takes
  2 disks and 1 swap instead of 13 and 12-15 (12). Writer, layout and check support D81; D64 stays an
  option. The fast loader (P2) is written for the 1581.

- 2026-12-03: costume streaming (13.1, 13.6): every animation stays (no cels cut); colours keep the
  usual rule (the per-scene variant is not used). Streaming is limited by three measures:
  - **cels loaded at room entry** (13.7);
  - **a bigger heap**: more engine code in overlays;
  - **less resident data**: scripts paged, object verb scripts loaded when used.
  Mid-scene reads remain only where a room's cels do not fit.
- 2026-12-03: **development route: REU first** (section 14). The whole game is built and checked
  with a 2 MB REU in VICE; then a separate phase fits it to the stock 64 KB C64. The final target
  does not change.
- 2026-12-04: **the PAL port runs on 50 Hz**: no 60 Hz timer; a game tick is 5 frames (3.3).
- 2026-12-04: **phase 3 keeps cc65 and ports loomrt's logic by hand to C89** (cc65 2.18 rejects
  loomrt's C99: declarations after statements, `for` declarations, designated initializers). The
  other choices were llvm-mos sharing loomrt's source, or a C99-to-C89 converter. Section 15.
## 11. Phase 0 results (2026-12-03)

Everything below is reproducible from `loom64/` (`make spike-check`, `make bench`; see loom64/README.md).

### 11.1 Display (spikes a + c): pixel-exact

- **What runs:** a cc65 viewer (`loom64/src/spike`) boots from a D64 and finds frames through loom64's
  own index (a sector chain at 17/0). It reads them with KERNAL `U1` block reads and shows them with a
  raster interrupt (`display.s`, ROMs banked out), while the SID driver plays.
- **What it shows:** frames of the practice playthrough as loomrt's C64 mode composed them
  (`loomrun --vic`).
- **Result:** VICE screenshots equal `loomrun --c64 --ppm` pixel for pixel (`tools/vice/cmpshot.py`) on
  4 frames:
  - the Council scene, 17 multiplexed sprites;
  - two frames with a room/verb background split, one fixed above the split and one below;
  - a frame with the hires cursor.
- **Background splits:** `$D021` changes are made safe by fixing 2 pixel lines next to each split.
  Their `%00` pixels take an explicit cell colour equal to the background. The write may then land
  anywhere in those lines, so it needs no stable raster. Over the whole practice playthrough, 8 cells
  in 70,160 frames could not be fixed (they use 3 colours plus the background on both sides;
  `split cells unfixed` in `make check-c64`). On those cells the C64 may show the wrong background on
  up to 2 lines; P4 gives them a stable-raster write instead.
- **Multiplexer:**
  - **Why the old rule failed:** loomrt's old rule (reuse a sprite after a 1-line gap) is not feasible
    when several reuses fall on the same lines. A table-driven interrupt handler needs about 90 cycles
    per sprite, so late writes showed up as 78 wrong pixels.
  - **The new rule:** loomrt's `c64.c` now builds the frame's whole interrupt program (`dp_build`) and
    reuses a hardware sprite only where a conservative cycle model of the handler meets the deadline.
    The model counts the interrupt entry, 90 cycles per sprite and 30 per background write, and
    subtracts the cycles that sprite DMA and bad lines take.
  - **Result:** the loom64 handler (column tables, precomputed `$D010`/`$D01C`, the 9th raster bit
    handled) runs that program as is, and the result is exact.
  - **The cost:** sprites are dropped (and rotate) in 12,319 of 70,160 frames instead of 9,827
    (17.6% instead of 14%); the game itself is unchanged (`make check-c64`: same trace as EGA). P4's
    real handler (faster entries, unrolled code) can loosen the model's constants again.
- **Loader speed:** the KERNAL path (`U1` + 256 `CHRIN`s per sector) read the 11,259-byte frame in
  1,373 jiffies (22.9 s), **about 490 bytes/s**: half the plan's estimate. A ~25 KB room would take
  close to a minute, so the fast loader is required early (now P2).

### 11.2 Sound (spike d): the driver works on the real chip

- **What runs:** `sidconv -only 1-8,25` builds the driver with 9 sounds, and the viewer links it at
  `$1000`. It calls the driver's init, then play once per frame from the raster interrupt (50 Hz).
- **Result:** music 25 recorded from VICE (`x64sc`, reSID 8580) has 0.964 chroma similarity to
  loomrt's own render of the same sound over 40 s (unrelated moments: 0.38). vsid playing the same
  file scores 0.987.
- **No changes needed:** the driver uses only `$FB/$FC` in zero page and reads no SID registers.

### 11.3 Engine (spike b): speed and size

- **cc65 accepts only C89:** cc65 2.18 rejects `inline`, `for (int ...)` and declarations after
  statements, so loomrt's sources cannot be compiled as they are; the port is a rewrite, as planned.
- **The test:** `loom64/src/engine` has the interpreter core written for cc65 (16-bit, static tables,
  a generated 256-entry opcode table) and the same core's hot path in assembly (`vmcore.s`: the
  opcode loop, operands, word/bit/local variables, 16 common opcodes; the rest falls back to C).
  `src/bench` runs a loop of real Loom opcodes 1001 times; the results check out (variables 1001,
  1001, bit 3 of var 10, local 6).

| Build | Code | Cycles per opcode |
|---|---|---|
| cc65 `-O -Or` | 2,272 bytes (vm.c + ops.c) | 1,911 |
| cc65 `-O -Or -Cl` | 2,215 | 1,616 |
| cc65 `-Oirs -Cl` | 2,346 | 1,413 |
| assembly core | 714 bytes (+ 512 table) | **429** |

- **Workload (loomrt, whole practice playthrough, 70,160 ticks):**
  - opcodes per tick: mean 12.9, median 11, 99th percentile 54, 99.9th percentile 184, max 764 (at
    room entry, where loading hides it);
  - the 6 most frequent opcodes: breakHere, notEqualZero, move, jumpRelative, equalZero, move: about
    half of all executed.
  - With the assembly core the interpreter needs about 23 K cycles at the 99th percentile, a quarter
    of a tick.
- **Size estimate:**
  - cc65's code size matches gcc `-m32 -Os` within 5% on the same C (2,272 vs 2,172 bytes).
  - loomrt's engine modules (logic and EGA rendering) are 61 KB of x86 code: **about 60 KB as cc65
    C**, against a resident budget of about 28 KB.
  - Hand assembly is about 3x denser here, which gives about 16-20 KB for the logic.
  - The C64 display code (multiplexer, sprite building, scrolling, text, decompressor, loader) adds an
    estimated 6-8 KB of assembly.
- **Script slots:** the playthrough never has more than 10 at once (highest slot index 14). loom64
  uses 20 (loomrt: 80), so the script locals take 1 KB instead of 4 KB.

### 11.4 The memory decision

The target stays a stock 64 KB C64 (section 1), which the measurements show is possible **only with
an assembly engine**:

- **Assembly:** the interpreter, variables, objects, boxes and walking, actors, costumes, the
  display, the loader and the decompressor. These are resident, about 22-28 KB.
- **C (cc65):** rarely run or complex code goes to code overlays duplicated on every disk: room
  entry/exit setup, save/load, the title/difficulty screens, the disk-request screen, and the less
  frequent opcodes (via the C fallback that `vmcore.s` already has).
- **Zero page:** loom64 takes `$02-$8F` (BASIC is never used); the KERNAL's area is untouched for
  its disk routines.
- **P2 confirms** this with the real memory map before P3 starts.


## 12. Phase 1 results (2026-12-03)

`make disks` builds the game as loom64 disks; `make disks-check` verifies them on the C64 (loom64/README.md).

- **Verified on the C64:** a check program boots from disk 1 and reads every resource on every disk in
  VICE, swapping disks when asked. It unpacks each one with the 6502 decoder and compares its CRC-16
  with the index:
  - **D81 (1581), the target:** 2 disks, **642 resources fine, 0 failed**, 2.6 MB unpacked, both with
    VICE's virtual drive and with a fully emulated 1581 (its own DOS reading the images);
  - D64 (1541), the first layout: 13 disks, 1,244 resources fine, 0 failed, 3.7 MB unpacked.
- **Sizes** (C64 form → on disk, loom64's LZ):

| Resources | Count | C64 form | On disk |
|---|---|---|---|
| room logic (scripts, objects, boxes) | 73 | 127 KB | 87 KB (68%) |
| room backgrounds (cells + z-plane, column blocks) | 73 | 1,185 KB | 317 KB (27%) |
| room objects (images, z-planes, own verb images) | 73 | 422 KB | 166 KB (39%) |
| costumes (column-major RLE cels) | 159 | 384 KB | 282 KB (73%) |
| global scripts | 115 | 61 KB | 48 KB (79%) |
| sounds | 31 | 39 KB | 20 KB (52%) |
| shared verb images | 9 | 2 KB | 1 KB |
| resident (font, colours, objects, SID driver) | 4 | 8 KB | 2 KB |
| **total** | 537 | 2.2 MB | **923 KB** |

- **Disks** (D81 is the target since this phase; what each disk holds: [loom64/diskplan.md](loom64/diskplan.md)):
  - **D81: 2 disks, 1 swap** in either playthrough (practice room visit 124 of 180, entering room 43);
    4,621 blocks used, 695 of them copies. Disk 1 has 239 blocks to spare, disk 2 1,392.
  - D64 for comparison: 13 disk sides; 3,349 blocks are copies, mostly costumes that most scenes use: Bobbin's (12
    copies), costumes 4 and 2, and hub rooms;
    12 swaps in the practice playthrough, 15 in the expert one. That count led to the 1581.
- **Costume cels:** column-major RLE (Loom's own order) packs 16% smaller than row-major, and the
  costumes take 384 KB unpacked instead of 508 KB. One cel the C64 pack lacks is drawn as nothing,
  as in loomrt.
- **Off-path play:**
  - every room's first disk also gets everything any visit of the room used, where it fits;
  - rooms no playthrough visits (12, 17, 21, 56, 70) go with their nearest room;
  - 39 resources no playthrough uses fill free space on every disk.
- **For P2 (memory):**
  - the largest resource is 12 KB packed and **24 KB unpacked**; costumes up to 20 KB unpacked must be
    resident while on screen;
  - background blocks are at most 908 bytes packed.
- **The KERNAL loader is slow:** at ~490 bytes/s (measured with a 1541), even one large room takes
  most of a minute. The fast loader (for the 1581) stays a P2 item.
- **Decisions:**
  - all 595 verb images are kept, since Loom shows any picked object's picture;
  - z-planes stay at full game resolution (11 / 5.1);
  - layout is decided by visits in time, not by fixed regions (5.4).

## 13. Phase 2 (done, 2026-12-03)

### 13.1 The memory decision, measured

`loom64/tools/memplan.py` replays loomrt's whole practice playthrough (its trace, plus `loomrun
--celuse`: every costume cel drawn) against loom64's resource sizes (`mkdisks -sizes`) and reports
how much heap each frame needs:

| What stays in memory | median | 99% | max |
|---|---|---|---|
| the room's logic, background and objects (packed) + running scripts | 12.8 KB | 25.2 KB | 26.6 KB |
| ... + every visible actor's whole costume | 22.6 KB | 49.3 KB | 60.5 KB |
| **streamed:** room logic + running scripts + playing sounds + costume tables + the cels drawn this frame | 6.4 KB | 20.6 KB | **21.3 KB** |

- Whole costumes do not fit any 64 KB layout, so **loom64 streams**:
  - background and object images are read from disk when they are drawn (room entry, a scroll
    step, an object change), block by block;
  - costumes stay as their tables (at most 835 bytes each), and cels are read when an actor shows
    a new one; once a cel is in its sprite blocks it is not needed again until it changes;
  - room logic, running scripts and the playing sound stay resident.
- That needs a **heap of about 22 KB**, which fixes the rest of the map: about 14 KB of resident
  code, the rest of the engine in overlays.
- The cost is time: an animation that shows many new cels reads them from disk, and the game
  waits for them. The worst scenes show tens of new cels a second (room 9's ending sequence). The
  game stays correct but runs slower there; the cel cache (whatever heap is free) and the fast
  loader decide how much.

### 13.2 The fast loader (1581)

- `src/drive/d1581.s` runs in the drive (uploaded with M-W, started with M-E); `src/lib/fastload.s`
  is the C64 side.
- The drive reads sectors with the ROM's job routine (`$FF54`).
- The C64 clocks everything:
  - commands go 1 bit per CLK edge;
  - replies come 2 bits per ATN edge, read a fixed time after the edge.

  So badlines, sprites and interrupts only slow it down, and it runs with the display and IRQs on.
- Found on the way (the 1581 is not a 1541):
  - its ATN acknowledge works the other way round (bit 4 must stay clear, or DATA is pulled while
    ATN is asserted);
  - its job routine reports a good read as 0, not 1.
- Disks are identified by their index (17/0: "L64I", disk number). Any other disk, or none, is
  refused until the right one is in.
- Two more bugs fixed on the way:
  - **The command handshake:** the drive waits for a command with interrupts on (DOS turns the motor
    off), so the first bit could come while a DOS interrupt delayed the drive. Now the C64 asserts
    CLK and waits for the drive to answer on DATA (its interrupts off) before any timed bit.
  - **The last bits of a reply:** the drive released the lines before the C64 had read the last bit
    pair. Every reply now ends with one more ATN edge pair, and every sector carries an EOR
    checksum; the C64 asks again (up to 4 times) when it does not match.
- **Result** (`make loader-check`, VICE with an emulated 1581):
  - all 642 resources on both disks read and verified (CRC), 0 failed;
  - both wrong disks refused: disk 1 when disk 2 was wanted, and an empty drive;
  - **2,972 bytes/s** in C64 time, 6 times the KERNAL's 490. That counts the C-side copying and the
    KERNAL interrupt. The plan's 5-8 KB/s needs a faster byte loop and reading a chain without a
    command per sector; that is a later step (the protocol stays).

### 13.3 The room browser (built 2026-12-03)

- **`src/lib/res.c`, the resource manager:**
  - reads a disk's index and identifies the disk;
  - asks for a disk and refuses every other (or none);
  - reads any byte range of a resource directly (D81 chains are consecutive sectors);
  - keeps whole resources in a heap, unpacked and CRC-checked, evicting the least recently used.
- **`src/browser`:**
  - shows every room from disk: drawn from its background blocks, scrolled column by column to
    the end;
  - loads each room's logic and cel list into an 18 KB heap;
  - a raster interrupt sets the room's background colour; it waits for the line to begin, or the
    colour change shows on the line above;
  - progress bar while a room loads; disk request text.
- **`make browser-check` (VICE, emulated 1581):**
  - 73 rooms shown from 2 disks, 0 failures;
  - disk 1 and an empty drive refused before disk 2;
  - 1,840 sectors read;
  - 111 screenshots, at each room's start, middle and end, in `build/loom64/browser/`;
  - 57 s.
- Its drawing is plain C (a column scroll moves the whole bitmap). It shows that the data is right,
  not the game's speed: the engine's scroll goes to assembly.
- **Found on the way:**
  - rooms are 18 cells high (144 lines), not 16;
  - a font kept in the heap gets evicted; resident data needs memory of its own.

### 13.4 The memory budget (2026-12-03)

The heap is what is left after everything that must stay in memory. Measured or estimated:

| Range | KB | Use |
|---|---|---|
| `$0000-$07FF` | 2 | zero page, CPU stack, loader buffer, interrupt and multiplexer tables, the C stack |
| `$C000-$C3FF` | 1 | screen RAM |
| `$D000-$DFFF` | 4 | under I/O: 64 sprite blocks (the VIC sees this RAM in bank 3) |
| `$E000-$FF3F` | 8 | the bitmap |
| game state | 7.8 | 800 variables, 2,048 bits, global objects (3.9 KB), actors, 20 script slots, verbs |
| resident data | 6.2 | index 2.4 KB (was 6.4 KB), font 1.1 KB, SID driver 2.4 KB, colours |
| overlay area | 3 | rarely run code (room entry, save, title), loaded from disk |
| **code + heap** | **32** | `$0800-$BFFF` minus the three rows above, plus `$C400-$CFFF` (3 KB, a second heap arena) |

- With the planned **26 KB heap**, about 6 KB is left for code that stays in memory. Phase 0
  estimated the whole engine at 22-28 KB of assembly; what runs every tick (interpreter core,
  actors, costumes and sprites, scrolling, the loader, the decompressor) is probably 12-14 KB. So
  **the heap will be about 18-22 KB**; phase 3 measures it.
- The cel model with paged scripts and room-entry preloading: waits over the practice playthrough
  at 7.3 KB/s:

  | Heap | 18 KB | 20 KB | 22 KB | 24 KB | 26 KB |
  |---|---|---|---|---|---|
  | waits | 239 s | 187 s | 105 s | 52 s | 36 s |
  | of which room 9 | 199 s | 158 s | 80 s | 32 s | 18 s |

  Outside room 9 every heap size waits 25-40 s in two hours. Room 9's ending sequence is the one
  place a smaller heap shows; it can get its own measure (for example, its cels loaded before the
  sequence starts) once the real heap is known.
- **Done to make room:** the index went from 6.4 KB to 2.4 KB. Each resource's lengths and CRC
  moved into a 6-byte header at the start of its chain; the index keeps 4 bytes per resource (type,
  id, where its chain starts, or which disk has it).

### 13.5 The memory map and the interrupt chain (2026-12-03)

- **`cfg/loom64.cfg`, the game's map** (layout in the file):
  - `$0300-$07FF` low RAM (loader buffer, interrupt tables);
  - `$0801-$BFFF` code, data and BSS (game state, resident data), then the heap: everything up to
    the C stack's 512 bytes at the top (`src/lib/heap.s` gives its start and size);
  - `$C400-$CFFF` where code overlays run; sprite blocks under I/O; bitmap under the KERNAL.
- The browser now links on it: 9.5 KB of code, 12 KB of BSS (index, font, buffers), **a 24 KB
  heap** left over.
- **The interrupt chain:** the raster interrupt only (50.12 Hz), which also counts frames; the game
  tick will be 5 frames. (A 60 Hz CIA timer was tried and removed: the PAL port runs on 50 Hz.)
- **The split timing, measured:** the background colour changes on badlines, so its write must land
  before cycle 15. The interrupt now comes two lines early; VICE's monitor shows all 400 sampled writes
  at cycles 3-9 of their line.
- Phase 2 is done: `make disks-check`, `make loader-check` and `make browser-check` pass.

### 13.6 Costume colours fixed per scene (a variant, measured)

The question: can cels be stored already reduced to sprite colours (2 bits a pixel) to save memory?
loomrt's C64 mode, the reference, decides colours at run time:
- the 2 shared colours: every frame, from all actors on screen;
- each sprite block's own colour: from its pixels not covered by text.

So a reduced cel cannot be made in advance under that rule. The variant (`src/c64.h`,
`loomrun --c64-scenes`) changes it to something mkdisks could precompute:
- shared colours fixed per room, from a table (`--c64-scenes-out`: the most common colours over the
  room under the usual rule);
- each cel reduced on its own to the shared pair plus its most common other colour;
- the own colour counted without the text overlay.

Practice playthrough, every frame built both ways:

| | usual rule | per-scene rule |
|---|---|---|
| actor pixels shown differently | | 20.0% (in 56,225 of 70,160 frames) |
| colour error per actor pixel (loomrt's `col_dist`) | 6,436 | 7,974 (+24%) |
| actor pixels clearly off (distance > 20,000) | 8.7% | 10.7% |
| cels shown | 2,464, 285 KB as 4-bit RLE | 6,053 reduced variants, 501 KB as 2-bit RLE |

- **Quality:** worse, by about a quarter more colour error. About 2 more pixels in every 100 are
  shown in a clearly different colour.
- **Size:**
  - one reduced cel averages 83 bytes against 116, 29% smaller;
  - but a cel needs a copy per room and palette (2.5 on average), so the costumes take 76% more
    disk;
  - in memory a room mostly holds one copy per cel, so the saving there is about 29%, not half.
  Room 9's cels (66 KB) would still need about 47 KB.
- **Recommendation:** keep the usual rule as the reference. The reduced form does not solve the
  costume problem, and it costs quality. Applying the usual rule fast enough on the C64 is a P4
  question. (The variant stays in loomrt for measuring.)

### 13.7 Keeping costume reads out of scenes (decided 2026-12-03)

Three measures, modelled with `loom64/tools/celplan.py` over the practice playthrough (117 minutes).
Mid-scene waits are reads beyond 50 ms in a 0.1 s game tick.

| Setup | Wait at 3 KB/s (loader now) | Wait at 7.3 KB/s (target) |
|---|---|---|
| 22 KB heap, cels cached (13.1) | 674 s | 143 s |
| + cels read at room entry (`--preload`) | 637 s | 138 s |
| + 26 KB heap | 322 s | 47 s |
| + paged scripts (`--paged`) | 220 s | **29 s (0.4%)**, room 9: 9 s |
| same, 30 KB heap | 179 s | 23 s |

- **Cels at room entry:** a room's cels in the order the playthroughs first draw them, as far as
  the heap holds them. About 1,960 cel reads move from scenes into room entries, where the game is
  loading anyway (about 70 s in all at the target speed). On its own this changes little; with
  more heap it does.
- **Heap:** 26 KB is the target, so resident code must stay near 10 KB.
- **Paged scripts:** all script code (global, local, entry/exit, object verbs) is read in 256-byte
  pages. A running script keeps about 2 pages; of the room's logic only the header, boxes and object
  headers stay. Object code is only 26% of room logic (16% in room 9); the rest is local scripts.
- **Caveat:** the preload lists come from the same playthroughs the model replays, so the model is
  somewhat optimistic for other routes. A cel no list names is still read when drawn, so other
  routes are only slower, never wrong.
- **On disk (built):**
  - `loomrun --resuse` also logs each cel's first draw per visit ("C room costume offset");
  - **cel lists** (resource type 9): per room, the cels both playthroughs draw there, in first-draw
    order (u16 count, then u8 costume, u8 cel record each);
  - **costumes in two parts:**
    - the tables (structure, plus an 18-byte record per cel: original header, size, data offset
      and length), LZ-packed;
    - then the cel data unpacked, in first-draw order, so one cel is a computed read of one or two
      sectors;
  - **D81 chains in consecutive sectors** (tracks 1-39, then 41-80): byte k of a chain is in
    sector k/254 after the first. `make loader-check` reads every chain's last sector that way.
- **Costs measured:**
  - costumes take 368 KB of disk instead of 282 KB: whole-costume LZ found repeats between cels,
    and cel data can no longer be packed;
  - the set stays at 2 disks and 1 swap (disk 2: 2,309 of 3,072 blocks).
  - The cel records stay in memory with the tables, so the model with the real sizes gives **36 s**
    of waits at the target speed instead of 29 (room 9: 18 s).
  - The model still charges every cel a sector of its own; cels in first-draw order often share
    one, so real reads are fewer.

## 14. Development route: REU first (decided 2026-12-03)

The game is developed complete with a RAM Expansion Unit, so that phases 3-8 build and check the
engine without fighting for memory. Fitting it into a stock 64 KB C64 is a later, separate phase
(P9) with the finished game as its test.

- **The REU is a tier under the resource manager** (`src/lib/res.c`): the first use of a resource
  reads its whole chain from disk into the REU; every later read, whole or a byte range (a cel, a
  background block), is a DMA fetch at about 1 MB/s. The engine's calls do not change.
- **A resource cached in the REU needs no disk:** the index lists every resource in the same order
  on every disk, so a resource's index position names it on any disk. Disk requests come only for
  resources not yet cached.
- **Without an REU** the same code reads from disk, so the stock path stays tested.
- **Size: 2 MB** (VICE `-reu -reusize 2048`): all packed data is 1.02 MB. Bank 0 holds the cache
  table and, later, code overlays; banks 1 and up the cached chains.
- **Built and checked (`make browser-check-reu`):**
  - `src/lib/reu.c`: detection (2 MB found: 32 banks), DMA both ways;
  - `res.c`: the cache tier; `res_where` counts a cached resource as present whatever disk is in;
  - the browser shows every room twice: the first pass fills the REU from disk (1,796 sectors, one
    disk change), the second reads **0 sectors and asks for no disk**;
  - the room area at all 111 checkpoints is the same in both passes (a CRC of bitmap, screen RAM
    and colour RAM at each);
  - without an REU, `make browser-check` still passes (the stock path).
- **What P9 has to solve:** heap and code budgets (13.4), overlays loaded from disk, the cel
  streaming measures (13.7), room 9.

## 15. Phase 3: the interpreter (started 2026-12-04, REU route)

**Done when** a replay of the practice input matches loomrt at the first 5 checkpoints (cliff, frame
950; village 1260; tents 1331; loom 4664; hetchel 7037), and, because loomrt's trace records the whole
game state every frame, at every frame before them.

- **The port:** loomrt's logic modules by hand into C89 for cc65 (`loom64/src/engine/`), function
  by function, keeping loomrt's names and order so a diff of the two reads easily:
  - `vm.c`, `opcodes.c`: scripts, slots, variables, all opcodes (phase 0 has the core);
  - `object.c`, `verbs.c`, `room.c` (startScene), `camera.c` (the logic), `boxes.c`;
  - `actor.c` and the animation part of `costume.c` (walking, turning, frame progress);
  - `text.c` as far as the logic sees it (message timing, VAR_HAVE_MSG, talk delays);
  - `sound.c` as far as the logic sees it (the queue; `isSoundRunning`);
  - `loop.c` (the main loop, input, sentences, cutscenes) and the save structures.
- **No rendering** in this phase: the logic runs and the display shows only a status line.
- **Code size:** loomrt's logic is about 60 KB as cc65 code (11.3), more than fits. On the REU
  route the code is split into **overlays kept in the REU**, swapped by DMA (8 KB in about 8 ms) into
  a fixed window; the per-tick paths (interpreter core, common opcodes, actors) stay resident.
- **Data:** resources come through `res.c` from the REU (14); scripts run from the heap.
- **Nondeterminism:** the RNG is loomrt's (seeded the same). Sound timing differs until P5 (the
  SID driver), so a test build answers `isSoundRunning` from loomrt's trace (its `N` records).
- **The check (`make p3-check`):**
  - a test build replays `tests/play/practice.input` at fixed ticks in VICE (warp, 2 MB REU);
  - each tick it writes the same records as loomrt's trace (`V`, `S`, `A`, `O`, `C`; changes only),
    packed, into a buffer the harness saves through VICE's monitor;
  - a Python script compares that with `loomrun --trace` frame by frame and names the first
    difference.


### 15.1 Built (2026-12-04): equal through frame 7100 in VICE

`make p3-check` passes: the C64 test build (`loom64/src/p3`) replays the practice input in VICE (warp,
1581, 2 MB REU) and its trace equals loomrt's at every frame through 7100, so through all five
checkpoints. `make p3-host-check` (the same engine on the PC, `tools/p3/host.c`) and
`make p3-heap-check` (that, with the C64's heap size and AddressSanitizer) pass too.

- **Engine state** about 16 KB, sized from loomrt's measured maxima (`loomrun --maxima`): 256 vars,
  16 locals, 16 slots, 56 local objects, owner and state packed in a byte, class bits as 3 bytes.
- **Overlays:** cc65's output is split by `tools/ovl/ovlsplit.py` from a plan (bank per function);
  calls from outside a bank go through a stub (`jsr ovl_call; .byte bank; .addr impl`), and
  `src/lib/ovl.s` loads the bank into the window at `$F000` (3840 bytes) by DMA and, on return,
  the caller's bank again. The plan comes from a search (`tools/ovl/ovlsearch.c`) over the replay's
  call sequence measured on the PC: 4.3 KB resident, 61 engine banks (+ 6 of the resource manager
  and the test build), about 16 KB of DMA a tick on average.
  (Since 2026-12-23 this build takes phase 4's plan, `src/engine/overlays-p4.plan` with `src/p4/overlays.extra`: 76
  banks of at most 2,816 bytes, 23 in each 64 KB of the REU; the heap 29,187 bytes. Its own plan, and `make ovlplan`,
  are gone: the plan fell behind the engine's code, and the build failed from 2026-12-22 on.)
- **The heap** (`src/lib/resheap.c`, shared with the PC build): first fit, least recently used
  evicted, kept blocks (room logic, the running global script) placed high; before evicting it
  **compacts** (blocks that are not kept slide down). Without compaction the heap fragmented: a size
  that worked could fail at 1 KB more. With it the need is monotone: the replay needs 14,859 bytes
  (room 9's logic and script 46 kept at once, frame 2248); the test build has 15,963. The PC build
  poisons a moved block's old place, so a pointer held across an allocation would be caught: none is.
- **The host models the C64's sizes:** a costume in the heap is its structure plus an 18-byte record
  per cel (mkdisks `costumeForm`); the host had counted the structure only and passed with too small
  a heap.
- **REU layout** (`src/p3/main.c`): cache `$000000-$13FFFF`, overlays `$140000-`, replay
  `$180000-`, trace `$188000-$1EFFFF`, shadows of the last records `$1F0000-`. **No REU transfer may
  cross a 64 KB boundary:** across `$180000` VICE's 2 MB REU wraps (the REC counts 19 bits), which
  corrupted an overlay bank. `src/lib/reu.c` splits transfers; ovlsplit puts 17 banks in each 64 KB.
- **A cc65 optimizer bug** (2.19, every -O level): `p->f = a > b ? a : b;` with locals as the results
  stores the wrong local (the target's address goes to ptr1 and the results' stack offsets are not
  corrected). It made actor 4 walk a different line at frame 235. Such assignments are written as
  if/else, and `tools/cc65lint.py` runs before every cc65 compile of the test build.
- **Speed:** about 750 ms of C64 time a frame against the game's 100 ms, measured with the trace
  (each frame's records compared against REU shadows) included; P4 measures without it.
- **Debug aids** (off by default): `-DRES_LOG` keeps the last 8 resources asked for and why
  `res_get` last failed at `$02A7` (on in the test build; `p3.py` prints them); `-DP3_WALKDBG=n` adds
  actor n's walk state to both traces; `-DRH_TRACE` adds every heap allocation to both traces.

## 16. Phase 4: rendering (started 2026-12-04, REU route)

**Done when** the C64 shows, at the checkpoints and in crowded scenes, the frame loomrt's C64 mode
shows (`loomrun --c64 --vic` / `--ppm`), and the most crowded scenes stay within the tick budget
(3.3) or are measured and listed.

loomrt's C64 mode (`src/c64.c`) is the specification. loomrt feeds it from its drawing code (`render.c`:
room background and objects, the draw queue, layer clears and boxes, verb images, glyphs from
`charset.c`, actors through `costume_visit_cels`, the cursor) and composes a frame once a tick:
the room's cells under the camera, verb-image cells, text and boxes re-encoded into the cells they
cover, the background splits, actor sprites (2 shared colours), and the multiplexer with its cycle
model. The P3 engine port left all drawing out. P4 ports both halves to C89, in steps:

1. **The data on the host.** mkdisks also writes every resource unpacked into one file
   (`loom.l64res`, a build output), and the host build (`tools/p3/host.c`) reads all resource types
   from it, so the host draws from exactly the C64's data. The original charset's width table goes on
   disk (resident 4): loomrt lays text out with it.
2. **The drawing decisions** (`src/engine/render.c`, `charset.c`, the drawing half of `costume.c`,
   `verbs.c`'s drawing, the cursor): the same calls in the same order as loomrt, into the C64's state
   (room cells, object pastes, layers, glyph list, actor placements).
3. **The compose** (`src/engine/compose.c`): `c64_compose` in C89, producing the VIC-II state in
   loomrt's `LOOMVIC2` form. **Check:** on the host, the VIC state equals `loomrun --c64 --vic` at
   every Nth frame of the practice replay (the sprite rotation set as loomrt's at that frame).
4. **On the C64:** the test build composes each tick and stores the VIC state of chosen frames in the
   REU; the harness compares them (as step 3). Then the display: the raster interrupt (from
   `src/spike/display.s`) runs the composed program, and VICE screenshots equal `loomrun --c64 --ppm`.
5. **Speed:** compose time per tick measured over the replay; the hot parts (cell copies, sprite
   building, text encoding) in assembly as the profile says.

### 16.1 The data, and how the compose fits a C64 (2026-12-04)

- **On disk:** resident 4 is the game charset's widths (`u8 n, u8 height, n widths`, kept), resident
  5 its glyphs (`n x 8` bytes, read only when a script makes a cursor from a character). `mkdisks
  -dump` writes every resource (unpacked and as stored) to `loom.l64res`, which the PC build reads.
- **The reference:** `loomrun --c64 PACK --vic-every N OUT` composes every tick, as the C64 does (the
  sprite rotation depends on it), and writes every Nth frame's `LOOMVIC2` state after its frame
  number. Over the practice replay loomrt's C64 mode never falls back to converting at run time
  ("converted here 0"): every room, object, verb image and cel it shows is on the disks. At most 34
  sprites are wanted at once and 26 shown; 1,751 of 7,100 ticks drop some (they rotate).
- **loomrt's structures do not fit, so the C64 keeps others with the same results:**

  | loomrt | loom64 |
  |---|---|
  | the room's cells, whole width (`rc`), rebuilt at every camera move | only the 40 columns under the camera: the same rebuild (background, then the room's objects, then the draw queue), clipped. Nothing outside the camera's columns is ever shown before the next rebuild. |
  | the canvas's z-plane, whole room | the same 40 columns |
  | two 160x200 layers (64 KB) | layer 1 only ever gets clears (glyphs are separate), so it is always see-through. Layer 0 gets boxes and clears: a short list of rectangles, newest wins; one fully covered is dropped. |
  | `over[200][160]`, then every cell re-encoded | built one cell row (8 lines) at a time: the rectangles, then the glyphs that reach into those lines in loomrt's paint order (layer, y, x), the banner; cells with something over them re-encoded. What covers each cell (nothing, all, or a 32-bit pixel mask) is kept for the sprites' masking. |
  | verb image cells (`vcell`, 10 KB) | a pool of cells, indexed by screen cell |
  | each actor's picture, all actors kept | one actor's picture at a time, built twice: once to count the shared colours, once to cut it into sprites |
  | sprites as 24x21 colour arrays | packed 63-byte sprite blocks as they are made (mc1, mc2 and the sprite's own colour are known by then) |

  Room cells and the z-plane window live in "big memory" (an interface: the REU on the C64, an array
  on the PC); phase 9 decides where they live without an REU.

### 16.2 Built on the PC (2026-12-04): every tick's VIC-II state equal to loomrt's

- **The engine draws:** `src/engine/charset.c` (CharsetRendererV3's logic, measured with the game
  font's widths), `render.c` (loomrt's render.c decisions), the drawing half of `costume.c` (each
  limb's cel, and the actor's top, bottom and strip usage, so `getActorFromPos` works), the text,
  verb and `drawBox` paths, and the cursor images. They call `src/engine/gfx.h`, which
  `src/gfx/compose.c` implements (`src/p3/gfxstub.c` in the phase 3 C64 build). The 8-pixel text
  width stand-in is gone: verbs' click areas and `getStringWidth` use the real widths.
- **`make p4-host-check`** (3 s): the PC build composes every tick of the practice replay and its
  VIC-II state (cells, sprite data, the raster program) equals `loomrun --c64 --vic-every 1` at
  **all 7,100 ticks**. Run further by hand, the PC build equals loomrt through tick 65,535 (the
  replay format's limit) in both the engine trace and every 10th frame's VIC-II state. Over that
  run: at most 38 sprites wanted, 206 glyphs, 14 rectangles, 184 verb image cells, 245 covered
  cells, 1,306 bytes of one cel, an actor 69 multicolour pixels wide. No limit of compose.c's is
  met (`over a limit 0`) and nothing is missing.
- **Found on the way:**
  - l64export left out an object's z-plane when it was all zeros. But drawing an object that has a
    z-plane overwrites the room's mask under it, zeros included. It now draws each object over
    masks of 0x00 and 0xFF and exports the bytes that come out the same: the ones the drawing
    writes. It also uses the height the game draws with (height & ~7).
  - loomrt's dump left the end-of-frame entry's colour byte as an earlier frame had it (an
    uninitialised field); it is now 0.
- **The phase 3 C64 build still passes** on the new overlay plan (`make ovlplan`: 63 banks,
  4,298 bytes resident). Its heap is 14,936 bytes, against 14,859 needed.
- **Next, on the C64:** compose.c's data is 37.8 KB as first written (glyphs, runs, verb image cells,
  the coverage masks, one actor's picture band, a cel, the sprites, the multiplexer's tables). That
  does not fit beside the phase 3 build's 15 KB heap and the bitmap at `$E000`, where the overlay
  window and `HIBSS` sit now. Step 4 needs a memory map with the display in it (16.3).

### 16.3 Fitting the picture into RAM (decided 2026-12-04: shrink to fit now)

The user chose to make the engine's data and the compose's data fit RAM beside the display now,
rather than swap working memory through the REU or keep the compose's tables there. Code may still
come from REU overlays on this route.

**compose.c's data, compacted (both host checks still equal, 7,100 ticks and 65,535):**

| | before | now | how |
|---|---|---|---|
| sprite bytes | 4,480 | 0 | written straight to sprite memory (`spr_put`, the 64 blocks under I/O) |
| verb image cells | 3,805 | 125 | kept in big memory by screen cell; a bit per cell says which |
| the multiplexer's busy lists | 2,048 | 0 | read from the sprites' own assignments |
| a cel's data | 4,096 | 1,320 | the pack's largest cel is 1,306 bytes (`mkdisks -sizes`) |
| an actor's picture band | 3,360 | 1,008 | built 48 multicolour pixels (4 sprites) at a time |
| the actors' cels | 3,172 | 1,001 | one pool of 40 for all actors (the game has up to 21) |
| text runs | 2,550 | 256 | 64 runs (the game has up to 27); widths worked out when needed |
| colour distances | 1,024 | 256 | ranks, made by mkdisks (only compared: the same choices) |
| font, glyphs, scratch | 8,060 | 3,447 | 128 characters; glyph 9 bytes; the room column and zeros reuse the actor buffers |
| **cc65 BSS** | **37,798** | **13,091** | |

compose.c's code is 22.5 KB under cc65: it runs from overlays.

**The map with the display (VIC bank 3, as 3.2 and 13.5):** screen `$C000`, overlay window
`$C400-$CFFF` (3 KB, now `$F000`, 3.75 KB), sprites under I/O, the bitmap `$E000-$FF3F`. That
leaves `$0801-$BFFF`, 46 KB, for everything else. What the P3 build has there, plus the compose:

| | KB |
|---|---|
| resident code and constants (of which overlay stubs 2.0, the test harness 1.5) | 15.1 |
| engine state (`Engine` 15.6, arena 2.0, other modules 2.9) | 20.5 |
| HIBSS today: the index (2.4) and the test's trace and replay buffers | 4.0 |
| the compose's data | 13.1 |
| the heap (P3 needs 14.9 over the practice replay) and the C stack | 15.4 |
| **total** | **68.1** |

That is **about 22 KB over**. Where it can come from, roughly in order of payoff:
- **Engine state (target −6 to −8 KB):** `Actor` is 313 bytes × 13 (4 KB), the class bits 3 KB,
  the verbs 1.7 KB, objects 1.3 KB; script values can be 16-bit (loomrt never reads a value outside
  16 bits in either playthrough, checked 2026-12-04; −1 KB).
- **The test harness out of RAM (−4 to −5 KB):** trace and replay buffers through the REU in small
  pieces; its code into overlays.
- **Compose data (−3 to −5 KB):** the band (1.3 KB) and the coverage masks (2 KB) can share memory
  with work that does not overlap them in time; the glyph list could live in big memory.
- **Resident code (−3 to −5 KB):** fewer, larger overlay stubs; less of the resource layer resident.
- The heap stays at least what P3 measured; 13.4's wait times want more, which is P9's (assembly)
  concern.

#### 16.3.1 The game state, shrunk (2026-12-04)

`Engine` went from 15,592 to 10,044 bytes and the arena from 2,048 to 768: **6.8 KB less**. Each
limit comes from the game data (all of it) or from both playthroughs to the end. Going past one is a
fatal error, never a silent difference. Both playthroughs now run on the PC build through all 70,160
ticks with traces equal to loomrt's (the replay format takes more than 65,535 ticks now: a count of
0 means all the file holds).

| | before | now | why it holds |
|---|---|---|---|
| variables, local variables | 2,048 | 1,040 | 16 bits: no script reads or writes a value outside them (both playthroughs). The four timers the engine advances (11, 12, 13, 47) keep 32 bits apart |
| object classes | 3,000 | 1,013 | after the remap Loom uses classes 1-4, 8 and 18-24, and 18-23 only on actors: a byte per object, a byte per actor |
| walk boxes | 960 | 56 | read in the room resource (which stays put, as the box matrix does); only the flags change |
| actors' limb state | 1,742 | 572 | no costume animates a limb above 8; loops start by command byte 169 and end by 199 |
| actor palettes, names, strips | 1,040 | 559 | entries 16-31 never drawn; Loom names actors only with ""; strips marked go to 200 |
| the arena | 2,048 | 768 | Loom keeps up to 549 bytes in it |

`tools/p3/compare.py` compares variables modulo 2^16, except the timers: bit variables 214-220 use
bit 15, which reads as negative in 16 bits (no script reads those words whole).

#### 16.3.2 The overlay trampoline's flags, the harness, compose sharing (2026-12-04)

- **A latent bug in `src/lib/ovl.s`, found by the new overlay plan:** cc65 branches on a `char`
  result straight after the `jsr` (`jsr _isObjWhere` / `beq`), trusting the flags the function's
  last `lda` left. The trampoline restored A, X, Y in that order on the way back, so the flags were
  Y's. Calls from one bank into another that were tested this way went wrong: in VICE a stopped
  script did not stop (`stop_matching`), and the game drifted from tick 1 or 155 depending on the
  plan. It now restores A last. With it the C64 build, game-state changes included, equals loomrt
  through 7,100 ticks (heap 21,628 bytes).
- **The harness:** the index buffer is 2,560 bytes (the index is 2,457: 612 resources) instead of
  3,072, and the replay's and the trace's buffers 64 bytes instead of 256: 896 bytes. The rest of
  HIBSS is the game's (index, unpacking scratch). The harness was much less than 16.3 guessed.
- **Compose sharing:** the bitmap pass's buffers (the band of text and boxes, the text layout, a row
  of cells) and the sprite pass's (a cel, a slice of an actor's picture) are one union: they are
  never in use at the same time. compose.c's BSS: 13,091 → 10,900 bytes, the host check still
  equal at every tick.

**The budget now**, for `$0801-$BFFF` (47,103 bytes):

| | bytes |
|---|---|
| resident code and constants (overlay stubs, cc65 runtime, loader, resource manager, harness) | 15,365 |
| engine and library BSS (`Engine` 10,044, arena 768 + tables, CRC table 512, the rest) | 13,675 |
| index, unpacking scratch, harness buffers | 3,200 |
| the compose's data | 10,900 |
| the heap (P3's minimum over the practice replay) and the C stack | 15,371 |
| **total** | **58,511** |

**About 11.4 KB over** (from 22). Places not counted yet: `$0400-$07FF` (1 KB, the screen is at
`$C000`), and RAM under I/O past the sprite blocks the game needs (at most 38 sprites are wanted:
40 blocks leave `$DA00-$DFFF`, 1.5 KB, usable with I/O banked out). The rest has to come from
resident code (cc65 output: assembly for the hottest parts, fewer stubs) or a smaller heap, which
P3's waits measure.

#### 16.3.3 Shrinking to fit: code, heap, index, compose (2026-12-04)

Every change below is checked: the PC build equals loomrt over both whole games (practice and expert,
70,160 ticks each, AddressSanitizer on), the picture check is equal at every tick of the 7,100-tick
replay, and in VICE the C64 build equals loomrt through 7,100 ticks (879 ms of C64 time a tick; 813
before these changes). The phase 1 and 2 disk checks and the REU browser check pass on the new disks.

- **Overlay plan with 1.5 KB resident** (`OVL_RESIDENT ?= 1500`, was 4,300): resident code 15,384 →
  12,721. Cost: DMA 39 → 86 KB a tick on average.
- **Stubs of 5 bytes** (`jsr ovl_call`, bank, offset): each bank starts with a table of its entry
  points' addresses (`OVLTk` segments, `tools/ovl/ovlsplit.py`); 328 stubs, 1,968 → 1,640 bytes.
- **The loader's install in ONCE** (`src/lib/flonce.s`: the KERNAL directly, the drive code with
  it): it runs before `main` as a constructor and BSS covers it afterwards; cc65's `cbm_open`/
  `cbm_write` are no longer linked.
- **The harness's run loop in an overlay** (`run`; `main` keeps only what must happen before the
  KERNAL is out); `next_actor_class` in the trace bank.
- **CRC from a 32-byte nibble table** (was 512 bytes in BSS).
- **Write-only fields dropped** (`talkPosX/Y`, `boxscale`, `origLeft`, `hasImage`).
- **The arena without an offset table**: items lie in item order, an item's offset is the sum of the
  lengths before it (228 bytes; every caller already fetched pointers again after an allocation).
- **Index version 3** (`tools/mkdisks/write.go`, `src/lib/res.c`): per type a first id and a count,
  then 2 bytes (track, sector) per id, holes 0/0: 2,457 → 1,395 bytes. p1check and p2load expand it
  into the old table (`src/lib/idxexpand.h`). The harness's index buffer: 2,560 → 1,408.
- **Compact cel records** (`src/engine/celrec.h`): 10 bytes instead of 18 (the original header's
  values as bytes, relY + 64, the length from the next record's offset), flagged by bit 2 of the
  costume's format byte; costume 52 keeps the wide form (one cel 19,970 wide). Costume 1: 2,311 →
  1,665 bytes in the heap.
- **The heap, ordered** (`src/lib/resheap.c`): a room's logic is placed high and, when kept, moved up
  through free space next to it; when an allocation finds no room (only once the free space in all
  would hold it), compaction puts the blocks between kept ones in order: the kept global script
  lowest, the rest low, free space, room logic high. The kept global script may move: the heap tells
  the VM (`rh_moved`, `vm_follow_heap`), which holds only its base and offsets. Before, a running
  script kept wherever it had been loaded split the heap. **The need: 13,851 bytes** for both whole
  games and the replay (was 14,853), and monotone: no size from there to 24,000 fails (swept).
- **Compose**: glyphs 9 → 8 bytes (layer and shadow in one byte); actor pictures built in slices one
  sprite wide (`PIC_W` 24), so the sprite pass's buffers fit in the union beside the bitmap pass's:
  10,900 → 10,509 bytes.
- **The C stack, measured** (the harness fills it, then looks): 278 of 512 bytes used.

**The budget now**, for `$0801-$BFFF` (47,103 bytes):

| | bytes |
|---|---|
| resident code and constants (`$0801` to BSS) | 10,903 |
| engine and library BSS | 12,668 |
| index (1,408), unpacking scratch (512), harness buffers (128) | 2,048 |
| the compose's data | 10,509 |
| the heap (measured need) | 13,851 |
| the C stack | 512 |
| **total** | **50,491** |

**About 3.4 KB over** (from 11.4 this morning, 22 before the game-state work). Not yet counted, and
not yet part of the budget: the display's interrupt code and the multiplexer's tables (phase 4) and
the music driver (phase 5), all resident.

#### 16.3.4 RAM outside `$0801-$BFFF` (2026-12-04)

The game's map (`cfg/loom64.cfg`) gains three areas and the compose puts data in four (`#pragma
bss-name` under cc65; on the PC nothing changes, and the picture check is still equal at every tick):

| area | | in it | bytes |
|---|---|---|---|
| `$0200-$02A6` PAGE2 | the KERNAL's input buffer (unused once it is out; the test builds' results are at `$02A7-`) | the font's widths, the EGA colour map | 144 |
| `$0300-$07FF` LOWRAM | after the loader's buffer (256) | the cover table (`cov`) | 1,000 |
| `$DA40-$DFFF` IORAM | under the I/O area, past the 41 sprite blocks the game wants at most | the font's rows | 1,024 |
| `$FF40-$FFF9` TOPRAM | between the bitmap and the vectors | the rectangles, the background splits | 184 |

cc65's startup clears only BSS, so `gfx_load` clears these. The font's rows are read 8 at a time
(`src/gfx/iofont.s`: `$01 = $34` for the copy, interrupts left on). **So phase 4's interrupt handler
must set `$01` itself and put it back.** A test link of the compose with this map puts every segment
where the table says.

**The budget now**, for `$0801-$BFFF` (47,103 bytes):

| | bytes |
|---|---|
| resident code and constants | 10,903 |
| engine and library BSS | 12,668 |
| index, unpacking scratch, harness buffers | 2,048 |
| the compose's data in BSS | 8,173 |
| the heap (measured need) | 13,851 |
| the C stack | 512 |
| **total** | **48,155** |

**About 1.05 KB over.** What is left outside: 448 bytes under I/O (for data read rarely, through an
accessor), 24 in LOWRAM (phase 4's interrupt and multiplexer tables have to be found room too).

#### 16.3.5 Measured: local scripts as resources of their own (2026-12-04)

Room logic, all 146 rooms (127,340 bytes): local scripts 51%, object headers, verb tables and names
15%, object verb code 11%, entry/exit scripts 9%, boxes 8%, header and tables 5%. Room 9, the heap
peak (7,122): 5,472 of it is 34 local scripts; its verb code only 643. 480 local scripts in the game,
median 63 bytes, 90% under 266, the largest 2,158.

A measurement (`p3sim`: `tools/p3/shadowheap.c`, a second heap that sees every resource the engine
asks for, with each local script a block of its own, loaded when the VM switches to it and kept, and
followed like a global script, only while it runs; the room's logic without them; the game itself
unchanged, its trace still equal): **the heap need falls from 13,851 to 9,130 bytes** (−4,721), the
same for the replay and both whole games. The peak is then elsewhere (the next block that finds no
room is costume 1). At that minimum the local scripts are loaded 3,780 times in the replay's 7,100
ticks (12,983 and 15,989 in the whole games). Not yet counted: where a local script is on the disk
(a table in the room's logic, about 2 bytes a script), and the loads' time without an REU. (The measurement's code is gone: 16.3.6 does it for real.)

#### 16.3.6 Local scripts as resources of their own (2026-12-04)

- **Disks** (`tools/mkdisks` `roomSplit`): a room's logic is its chunk up to the first local script
  (they are its last part: checked, or the build fails), then u16 per entry of its local script table:
  where that script is in the room's new resource, type 10 (`RT_ROOM_LOCALS`): per script u16 its
  length, u16 its packed length, u16 its CRC-16, packed. 86 rooms have one; the index grows to 1,570
  bytes (766 ids of 10 types). The phase 1 and 2 checks read the new form (788 resources, all fine).
- **Engine** (`src/engine/vm.c`): a local script is loaded (`res_get_part`) when the VM switches to it
  and kept only while it runs, as a global script is; `G.scriptOrg` is its block less its offset in
  the room, so every offset (`G.pc`, a slot's, a cutscene's, the trace's) is what it was; the PC build
  checks a read below it. A room change frees the last room's (`res_forget`: one still running is
  renamed and freed when it stops). Scripts are kept where they were loaded: compaction moves them and
  tells the VM (`script_moved`); moving each one at every switch cost time (1,258 ms a tick).
- **The overlay splitter**: a function's address is always its stub's, even in its own bank: the heap
  called `script_moved` through a pointer taken in its bank while the heap's bank was in (the first
  C64 run stopped at tick 1).
- **Checked**: both whole games equal with AddressSanitizer; the C64 equal through 7,100 ticks, at
  1,116 ms a tick (879 before: the loads and the switches' bank changes). **The heap need is 10,054
  bytes** (13,851 before): every size from it to 12,000 passes the replay (each size tried), and both
  whole games every 211 bytes to 24,000; 9,825-10,053 fail (the player's costume finds no room at
  tick 4,373), some smaller sizes pass by luck.

**The budget now**, for `$0801-$BFFF` (47,103 bytes):

| | bytes |
|---|---|
| resident code and constants | 10,910 |
| engine and library BSS | 12,676 |
| index (1,600), unpacking scratch, harness buffers | 2,240 |
| the compose's data in BSS | 8,173 |
| the heap (measured need) | 10,054 |
| the C stack | 512 |
| **total** | **44,565** |

**2,538 bytes to spare**, for phase 4's interrupt code and multiplexer and phase 5's music driver (not
yet counted). The price is time: 27% more a tick than before, on a build already about 11 times too
slow; without an REU (phase 9) each local script loaded is a disk read.

### 16.4 The compose on the C64 (step 4, started 2026-12-04)

- **The test build** (`make ../build/loom64/p4.prg`; `src/p3/main.c -DP4`, `cfg/p4.cfg.in`): the phase 3
  harness with the compose, in the game's memory map: bitmap `$E000`, screen `$C000`, overlay window
  `$C400-$CFFF` (3 KB), sprite blocks under I/O, the data of 16.3.4 in its places, the harness's buffers
  in BSS. Every tick is composed; every 10th tick's VIC-II state goes into the REU (VICE gives the test
  a 16 MB REU; the game itself keeps to 2 MB: the resource cache 1 MB, big memory at `$100000`).
  `tools/vice/p3.py --p4` writes them out and `tools/p4/viccmp.py --subset` compares them with loomrt's.
- **The platform** (`src/p4/plat.c`, `src/p4/spr.s`): big memory in the REU; the cells in the real
  bitmap, screen and colour RAM; sprite blocks read and written with I/O switched out. `MAX_VS` is 41
  (the blocks the map has). Big resources are unpacked into the REU block by block through `celBuf`
  (`big_load` takes the buffer; the PC build fills it with garbage, so the picture check would see a
  conflict): backgrounds were already in blocks; **room objects are now packed in 1 KB blocks too**
  (`tools/mkdisks` `blocked`; the disk checks read the form). That costs 377 disk blocks (disk 2 has
  439 free, one swap per playthrough as before). (Since 2026-12-23 both have blocks of 1,280 bytes, unpacked
  in place in `celBuf`.)
- **Its overlay plan** (`make ovlplan-p4`, `src/engine/overlays-p4.plan`): the compose's calls made the
  search's input 1 GB (hours); the plan is made from every 16th tick (`ovlplan.py` EVERY), 65 MB. The
  heap's compaction has a bank of its own (`src/p4/overlays.extra`). Function addresses always go
  through stubs (16.3.6).
- **cc65 from source** (`make cc65`, into `build/cc65`; the Makefile puts it first on the path): cc65
  2.18 compared an `int` with an `unsigned char` as unsigned (and `int + unsigned char` was unsigned):
  the actors' bottom edge was lost, so the C64 showed no actor sprites. Current cc65 follows C89 (the
  same results as gcc on test cases); resident code shrank (phase 3 by 213 bytes). Phase 3 equal
  through 500 ticks with it.
- **Checked:** 175 ticks: the engine trace equal, the 17 VIC-II states equal (tick 170 with 10 actor
  sprites), the compose's statistics equal to the PC build's. "LOOMVIC2" is written in ASCII bytes (a
  cc65 string literal is PETSCII).
- **Measuring speed:** the test build counts overlay loads per bank (`OVL_COUNT`, printed by
  `p3.py`), and `p3.py --profile` runs VICE's profiler (`prof`; labels from `p4.lbl`) and writes
  `profile.txt` (flat and call graph). The profiler splits time at `jsr` targets: the code of an overlay
  function called through a stub is counted at the trampoline's `jmp` (its inclusive time is at the
  stub `_S_...`), and code called inside a bank at the window's first function (`__OVLnn_RUN__`).
- **First speed findings (20 ticks, 636 M cycles; then 108 M):** the overlay loads are not the cost
  (550 a tick, about 1.6 M cycles); `compose_bitmap` was 97%: every one of the 1,000 cells went through
  a 32-pixel loop with a `u32` shift per pixel, and `cc65`'s stack helpers dominated. Now `paint_band`
  marks the cells it draws in (`tch`) and only those are looked at; the masks are built in bytes; the hot
  functions (`cell_encode`, `cell_decode`) keep static locals, without `s8`/`u8` compares or variable
  shifts; `paint_glyph` skips glyph lines that cannot reach the band. Same VIC states (PC: all 7,100).
  Now about 5.4 M cycles a tick: `paint_band` 29% (glyphs 25%), `cell_encode` 22%. The budget is
  ~98 K: the rest needs step 5's design (re-encode only cells whose input changed; assembly).
- **Only changed rows are composed** (2026-12-04). A screen row's cells are a function of: the room
  window row over it (or zero), its verb cells, its band (the rectangles, glyph runs and banner painted
  in it), the background and the palette; then the background splits' fixes. So:
  - `gfx_room_background` marks every window row; `gfx_room_object` marks a window row only where a
    cell differs; verb cells (put, cleared) mark their screen rows (`winDirty`, `scrDirty`);
  - each row's **paint list** (what `paint_band` paints in it, in its order: the rectangles; each run's
    start, length and glyphs; the banner's state and text; 6-byte items and a trailer of counts) is
    compared with the last compose's in big memory (`BIG_PL`, 1,280 bytes a row; one that does not
    fit is never "the same") and written over it where it differs: equal lists paint equal bands;
  - the frame's layout (split lines, which room, its background colour, the palette as C64 colours),
    `gfx_load`/`gfx_reset` and a full `covMask` mark every row;
  - `fix_lines` marks the rows it looks at: they are composed again next time, so the display holds
    unfixed cells when the splits are made;
  - a row not composed again keeps its display bytes and clash count; its masks are copied from the
    last compose's `covMask` (`BIG_COVOLD`) to their new place and its `cov` entries renumbered.
  **Check:** the PC build with `P4_FULL=1` composes every row every tick; its VIC-II state at every one
  of the 7,100 ticks is byte-identical to the incremental one's (and the statistics equal); the
  reference check at every 10th tick passes. The lists have a bank of their own (`paint_lists`, one
  call a tick); the state costs 371 bytes of BSS.
- **Checked on the C64 (2026-12-05):** in VICE the P4 build runs the whole replay. Its engine trace equals
  loomrt's through tick 7,100, and its VIC-II states equal the reference at all 710 stored ticks
  (every 10th) through 7,100. Statistics: 26 sprites shown at most of 34 wanted; 1,751 ticks drop some,
  251 have clashes; maxCov 218; no overflow; C stack 296 of 512 bytes; heap 10,244 bytes.
  **Speed:** 332,164 s of C64 time, **46.8 s a tick** on average (7.2 s over the first 500), against a
  0.1 s budget. 2.85 M overlay loads: banks 65 (613 k) and 34 (508 k) lead. Real time with VICE in warp
  is 7 h. The late scenes cost most: that is where the speed work begins.
- **The check in pieces (`make p4-check-par`, tools/vice/p4par.py).** The compose's only state from
  tick to tick that is not rebuilt when every row is marked changed is the sprite rotation, and it
  equals `dropFrames` (it goes up on each tick that drops some). So a piece can start anywhere:
  `gfx_resume(rotation)` sets it and marks every row; the ticks before it run the engine alone. The
  rotation at each tick comes from the PC build (`P4_ROTS`: `rots.bin`). A piece's settings are in the
  REU (`PIECE_REU`: first tick composed, last tick run, rotation). p4par.py splits the replay into
  pieces of about equal cost (from a run's progress lines: `--costs`, and the engine alone's:
  `--engine`), runs one VICE per physical core at once, compares each piece's trace through its
  last tick, and all the pieces' VIC-II states together, each stored tick there once. It writes
  `costs.log` for the next split.
  **Checked:** on the PC, composing from ticks 2, 101, 1777, 2345, 3333, 4567, 5001, 5999, 6501,
  6999 and 7091 gives the reference's states at every stored tick after; on the C64, a piece of
  5001–5100 and the 300 first ticks in 4 pieces equal. The engine alone (`--from 7101`) runs the
  whole replay in 657 s real (10,023 s of C64 time, 1.41 s a tick) with its trace equal: the
  compose was ~45 of the 46.8 s.
- **Sampling** (`p3.py --sample`, tools/vice/samples.py): each poll (about one a second, real time)
  records the PC, the bank in the window and the stubs' banks; samples.py names the functions. In
  ticks 6421–6500, 95% of the time was the sprite compose: `actor_band` decoded every cel of the
  actor whole, pixel by pixel in `int`s, for each 24×21 slice, twice (the colour count, then
  `actor_sprites`), and a masked pixel cost one REU transfer.
  - `actor_band` now walks a cel's runs once a slice and paints a run's lines in the band as a
    segment; what depends on the column only (its pixel, its strip, the band's mask bytes: one
    transfer) once a column. Ticks 6421–6500: ~290 → ~72 s of C64 time a tick.
  - The colour count keeps each slice in big memory (`BIG_APIC`, 32 KB; an actor whose slices do not
    all fit is made again, as before) and `actor_sprites` reads it back. `actor_sprites` looks at each
    pixel once (the visible ones into `vis`), with byte counters, and asks `covered()` only if a cell
    under the sprite has cover.
  Both: the PC build's VIC-II state equal at all 7,100 ticks.
- **Speed, 2026-12-05 (each change: the PC build's VIC-II state equal at all 7,100 ticks and its trace
  through 7,100, then the C64's 300 first ticks in pieces; times in C64 seconds, measured on short
  stretches with `p3.py --sample`, whose `composed:` line gives the time of the ticks composed):**
  - Unchanged actors are not made again: an actor's key (its `ActorRef` but `cel0`, its cels, the
    z-plane's generation `maskGen`) is looked up among the last compose's; on a match its slices are
    copied from the last buffer and its colour counts and overflows taken as they were (`BIG_APIC`:
    two 32 KB buffers, then the keys). An actor with a cel that could not be read is not kept. 44% of
    the replay's actors are reused (mostly the ones standing still).
  - `gfx_room_object` copies an object's z-plane a block of rows at a time (one transfer in, one per
    column out, not two per byte), and writes a column only where it changed (so `maskGen` changes
    only then).
  - The room's cells are kept by rows too (`BIG_BGR`, made at the room's load): `gfx_room_background`
    copies each window row in one transfer (it was a transfer and a 32-bit multiply per cell). Engine
    alone, ticks 1–3000: 4,828 → 4,091 s. (Since 2026-12-23 the disk has them by rows: no `BIG_BGR`.)
  - `processActors`' exchange sort computes each actor's key once (it multiplied in `long`s for every
    comparison): 4,091 → 3,575 s (1.19 s a tick).
  - `dp_build`: each hardware sprite's users are listed once (the use just above is looked for among
    them only), the keys are in arrays, the indices sorted and `dp` put in that order in place.
  - The late stretch (ticks 6421–6440, the heaviest): about 290 s a composed tick → 72 (actor_band) →
    15.0 now; ticks 2001–2300: 5.55 s.
  - Tried and not kept: the overlay plan made again from today's code (`make ovlplan-p4`): its model
    said 594 → 240 KB copied a tick, the C64 measured the same (5.55 vs 5.56 s a tick, ticks
    2001–2300). tools/ovl/ovlsplit.py now numbers the banks that have functions from 1, so a plan
    whose banks the extras empty still links.
  - The big memory placement (src/p4/plat.c): below `BIG_APIC` from REU $100000 (it must end before the
    overlays at $140000: a compile-time check); from `BIG_APIC` on at REU $FC0000, below `gfx_st`, the
    VIC-II states ending there.
  Static data grew with this (dp_build's arrays, the key buffer, `vis`): the heap is 8,623 bytes,
  from 10,247. To be won back.
- **Speed and the heap, 2026-12-05 (later; the same checks):**
  - The heap is part of the speed: at the C64's size the PC build (`P3_HEAP`) allocates 17,258 times
    over the replay, compacts 14,534 times and moves 19.2 MB (2.7 KB a tick), and 5 allocations fail
    (a 5 KB global script and the room's logic kept, the free space between them in two pieces). The
    allocations against the heap's size: 9,896 bytes 17,258 (5 failures); 10,200 15,261; 10,400 11,386;
    10,700 6,810; 11,000 2,359; 11,500 1,674; none fail from 10,200 up.
  - Heap won back (8,623 → 10,235 bytes): compose's short-lived buffers (the key buffer, the mask
    line, the cover columns, dp_build's and compose_mux's arrays) share the work union `W` (they are
    never live while the bitmap pass uses it); actor_sprites masks the slice in place (no `vis`); the
    overlay window is 2,816 bytes (the banks are at most 2,762), and `cdist` is at $CF00-$CFFF
    (WINBSS, cfg/p4.cfg.in); the test harness keeps its actor records in the REU and its replay and
    trace buffers are 16 bytes.
  - The background splits no longer make their rows composed again each tick: the rows they fix are
    kept as composed in big memory (`BIG_UNFIX`), the fixes are made from that copy, and a row no
    longer fixed is put back from it. `fix_line` works a byte (4 pixels) at a time.
  - `dp_build`: the sprites are put in y order once a compose (compose_mux), so each hardware
    sprite's next use follows its use just above and the entries come nearly sorted; a trial (whether
    the handler keeps up) works on arrays through the sorted indices, and `dp` is made only by the
    last call. compose_mux keeps the sprites' y and hardware sprite in arrays (no ×7 index) and takes
    the rotation's 32-bit remainder once.
  - Assembly for the C64 build where C was slow: a screen row to and from the display
    (src/p4/disp.s), the resource heap's `rh_find` (src/lib/rhfind.s; the PC build and the browser
    keep the C), and actor_sprites' pixel count and packing where no cover is under the sprite
    (src/p4/spx.s).
  - The overlay copying weighed by bank size (tools/vice/loadbytes.py on p3.py's loads.txt): the
    costume drawing's bank was 35% of the bytes copied, reloaded after each call out (costume_load,
    the class, the box mask, celExtent and gfx_actor_cel for each cel). costume_draw now calls out
    and costume_limbs (the limbs' walk, with celExtent and markDirty in its bank) calls nothing
    outside; the cels go to compose in one call (`gfx_actor_draw`); newDirToOldDir is resident. The
    bytes copied fell 153 → 124 MB in ticks 1–1000, the time only 3%: the copying is about 12% of
    the engine's time.
  - Measured: the late stretch (ticks 6421–6440) 15.0 → 9.71 → 7.48 → **6.35 s a composed tick**;
    ticks 2001–2100 4.60 s; the engine alone, ticks 1–3000, 3,575 → 3,456 s (1.15 s a tick; the
    engine's times move a few per cent from run to run with the disk's timing). Left in the late
    stretch: the multiplexer's trials (compose_mux, dp_build) about a third, the slices and keys
    (compose_sprites) a third, actor_sprites a fifth.
  - More room for the heap: `res_get`'s miss path (`res_load`) and `big_load` went to overlay banks,
    and the window shrank to 2816 bytes (the save and load opcodes to a bank of rare ones): heap
    10,235 → 11,716 bytes (11,573 with the later code). Its use in the PC build, by size: 9,896 bytes
    17,258 allocations over the replay (5 failed: a kept 5 KB global script and the kept room logic
    leave free space in pieces), 10,200 15,261, 10,700 6,810, 11,000 2,359, 11,500 1,674. The engine
    alone, ticks 1–3000: 3,456 → **2,770 s** (0.92 s a tick).
  - Text: the rectangles and glyphs carry a change flag (one drawn again as it was is no change), and
    compose lays out the text and makes the rows' paint lists only when it is set (or everything is
    dirty, or the pause message shows); else every row's list is as it was and the text is laid out
    only if a row is painted. Over the replay 251 of 7,100 composes make the lists. Glyph items go to
    the list without pl_item's seven arguments.
  - The multiplexer's trials take each raster line's cycles from a table made once a compose (63, less
    the DMA, less a bad line's), with byte arithmetic; ticks 6421–6480 made about 15 trials a compose
    of 11 entries each.
  - The REU calls keep the addresses in statics and read the REU address's bytes as they lie (no
    32-bit shifts); `reu_compare` is one loop.
  - Byte compares where cc65's int compares (pushax, tosicmp) were the cost: dp_build sorts and
    simulates on the lines and deadlines + 256 as two bytes (in order as the ints, from -256);
    compose_mux, when the sprites' y span less than 256 lines (else the ints, as before), keeps them
    as bytes above the least for its y sort and overlap test; actor_band's pixel loop counts lines in
    bytes, and its `/ 2` of a signed int (a division helper) is shifts rounding toward 0;
    actor_sprites' cover cells are bytes. What compose_mux does once a compose (the cycle table, the
    y order, making dp) is in a bank of its own (mux_prepare, dp_make), so the trials' bank holds
    compose_mux and dp_build alone.
  - actor_sprites makes the colour-to-bits table again only when the sprite's own colour changes;
    spx_pack packs a full row (12 pixels) from four tables of the bits already shifted, indexed by the
    colour AND 31 (transparent, $FF: entry 31, 0), 4 pixels a call; the tables (128 bytes) are in
    compose's scratch union (`compose_W`, first), actor_sprites' alone while it runs. The heap paid
    ~210 bytes of code for it (11,292 now).
  - Measured, ticks 6421–6480 a composed tick: 6.41 → 5.90 → 4.94 (text, REU) → 4.74 (dp_build) →
    4.50 (compose_mux, actor_band) → **4.33 s** (spx_pack). Left: compose_sprites' bank 42% (its
    callees: actor_sprites 23%, the slices 16%), the multiplexer 26% (dp_build's trials, about 15 a
    compose), the bitmap 9%.
  - The multiplexer's trials are incremental (mux_try): each sprite shown has one entry (its id:
    nsplits + the sprite), so a trial adds the sprite's and changes the next use's of that hardware
    sprite; the kept order with those two merged in is the trial's, and the handler is simulated from
    the first place that differs, from its state kept before each place (valid up to a place, with a
    place where it is known to fail). The PC build keeps the whole build (dp_build_ref) and stops if a
    trial's verdict or the final program differs from it. The hardware sprite numbers are compared as
    bytes (cc65 widens signed chars to ints).
  - actor_band clips each cel to the band once (its rows rlo .. rhi - 1, the band row as a byte) and
    takes the actor's C64 colours and the rows' places in pic from tables made once a band; the actor
    pointers of actor_band and actor_sprites are statics; fix_line takes its cell and flags in statics.
  - actor_sprites: each colour's nearer shared colour once a call, so an own colour costs one compare
    a colour; the cover scan steps a row pointer (no ×40); compose_sprites steps through the last
    compose's records. On the C64 the slices' colour count is spx_count's, a sprite's width at a time.
  - Measured, ticks 6421–6480: 4.33 → 4.08 (incremental trials) → 3.47 (byte compares, actor_band) →
    3.30 → 3.23 → 3.18 → **3.12 s a composed tick** (each slice half's colour counts kept after its
    pixels, read by actor_sprites where no cover is over the sprite instead of counting again); the
    heap 11,128 bytes. Ticks 2001–2100: 4.60 → **2.52 s** a composed tick, the engine before them
    2,242 → 1,799 s (0.90 s a tick).
- **Structural: whole sprites and cel walks kept, 2026-12-06 (the same checks):**
  - Measured first (the PC build, ticks 6421–6480): one actor of 36 sprite places, its slices reused in
    56 of 60 composes, yet each compose read, counted and packed its 27 sprites again; and actor_band
    walked 37,251 runs to paint 2,375 (94% of the cel's runs re-read for other slices and bands: each of
    a remake's ~18 slice calls walked the whole 57-column, 126-line cel). Ticks 2001–2100: 20,178 runs
    walked for 10,434 painted.
  - **Sprites kept:** after each slice's pixels and halves' counts, each half's sprite (SPR_REC, 65
    bytes: kept / empty / not kept, its own colour, its 63 bytes), written by actor_sprites when no
    cover was under it. An actor whose slices were copied from the last compose (apSame), with the same
    two shared colours, takes each uncovered sprite from there (spr_put) without reading the slice
    (read only when a sprite of it is made). Shown working by spoiling the reused colour on the PC
    (the VIC-II states differ from frame 413). actor_sprites' bank was 70 bytes over: the shared
    colours' table (baseB, baseD) is made by compose_sprites.
  - **Cel walks kept:** actor_band walks a cel whole once an actor (its first band and slice) and keeps
    in big memory (BIG_CST: 40 cels × 160 columns × 5 bytes) where each column's walk stopped: at the
    band's end in the slice's columns, at its start in the others'. A later band or slice walks only its
    own columns (found from the cel's x and direction), from there to the band's end (cel_col,
    cel_walk). The PC build stops if a resumed column is not the slice's, is past the band's start, or
    if a column beside the range is the slice's. The columns' places share kbuf (compose_sprites stores
    an actor's key before its slices are made); cel_read is in the resource bank it calls (two bank
    loads less a cel), actor_slices in a bank of its own (actorpic: 2,797 of 2,816 bytes).
  - The heap first fell 192 bytes (the buffer in the scratch union), and the engine's ticks before
    6421 slowed 5,173 → 5,279 s: the engine is that sensitive to the heap. With kbuf shared and the
    cels' flags as bits, 11,062 bytes (−45), the engine 5,224 s.
  - Measured, ticks 6421–6480 a composed tick: 3.12 → 2.88 (sprites kept) → **2.68 s** (cel walks
    kept). Ticks 2001–2100: 2.52 s, as before (small actors, one or two slices a band: little was
    walked twice). Left in 6421–6480: actor_sprites' own C 7%, the multiplexer 14% (sprites are dropped
    each frame, so the rotation changes the assignment: not reusable), the bitmap 16%; in 2001–2100
    overlay loads 10% and the actors' remakes.
- **Overlays and the heap, 2026-12-06 (the same checks):**
  - The overlay copying measured (p3.py's loads by bank × the banks' sizes, tools/vice/loadbytes.py):
    795 MB in ticks 1–6480, about 15% of the run; a quarter of it the actor drawing's banks in turn
    (processActors and costume_draw, costume_load and animateCostume, costume_limbs, gfx_actor_draw).
    animateCostume, costume_load, costume_increaseAnims and increaseAnim are in processActors' bank
    now (src/p4/overlays.extra; 2,634 bytes): 795 → 778 MB, the engine's ticks 5,224 → 5,181 s.
  - A simulator of src/lib/ovl.s's rules over the PC's call sequence (made as `make ovlplan-p4` makes
    it) matched the C64's loads by bank (bank 43: 92,360 against 93,397 counted); over its request
    stream, a second window of 2 KB would save about 5% of the run, 1 KB 3.3%, the 8 hottest small banks
    resident (2 KB) 4%. Not done: the heap is worth more.
  - **The heap's price measured:** the same build with 1 KB less heap (10,046 bytes): the engine's ticks
    5,181 → 6,659 s (+28%). The PC build at the C64's heap size: 1,929 allocations in the run, but its
    compaction moved 20 MB (115 MB at 10,046): each compaction moves every block above the gap, and
    cc65's memmove costs ~16 cycles a byte, the rotation of two blocks (three reverses in C) more.
  - Tried and not kept: evicting a run of blocks side by side (the one used longest ago) instead of
    compacting: no moves at all and as many allocations, but the heap fragments: at 9,000 bytes 7
    allocations find no room (2 before), at 8,000 47 (2).
  - **Compaction through the REU:** the same choices, the moves staged in the REU (rh_stash, rh_fetch:
    two DMAs, two cycles a byte; at REU $FEC800, 14 KB, above big memory, below gfx_st); the PC build
    stages in a buffer, so AddressSanitizer checks the same path. Its trace is byte for byte the old
    one's (heap 10,046, where the PC's model already found no room 5 times, the same 5). The engine's
    ticks before 6421: 5,181 → **4,963 s**; before 2001: 1,799 → **1,748 s**. Heap 11,056 bytes.
- **The engine profiled, 2026-12-06 (ticks 1–2000 without the compose, sampled; the same checks):**
  - Overlay loads 15%, cc65's `mul8x8` 6.3% (structs indexed in loops: the slots, objects, verbs and
    actors), the CRC 6% (its routines are unexported, so the samples were counted at `crc16_init`),
    the disk 3%. Room setup (gfx_room_background) was 15.7%: the CRC of the background and objects (130
    of its 382 samples) and its transposition into rows, a 10-byte transfer per cell.
  - **big_load's CRC from a byte table** (crc_block in plat.c, inline assembly, in big_load's bank; the
    table made each call in compose's idle pic and kbuf: 256 low and 256 high bytes, about 30 cycles a
    byte against 230). **The transposition** reads 8 columns at a time into the scratch union and writes
    each row's part of them in one transfer. 1,748 → 1,643 s.
  - **Loops step pointers** over G.slot, G.objs, G.verbs and G.actors (runAllScripts, updateObjectStates,
    findVerbAtPos, walkActors, processActors, getScriptSlot, the freezes, the object and script
    searches, draw_room_objects and others): 1,643 → 1,522 s. executeScript keeps a pointer to the
    current slot (made again only when currentScript changes; didexec is still set each opcode), and
    processActors' sort key multiplies (32 bits) only for an actor with a layer: 1,522 → **1,499 s**.
  - Tried and not kept: making the hottest small banks resident (getClass, executeScript, scummLoop and
    sound: 723 bytes; the simulator said −3%): ticks 1–2000 the same (they allocate in the heap 82 times),
    but the engine before 6421 took 5,541 s against 4,390: later in the game the heap thrashes (the PC
    model: 12,040 allocations at 10,318 bytes, 2,225 at 11,041; a 5 KB global script, 5/46, loaded
    1,290 times). No bank merge helps either (the simulator: a merged bank makes each of its loads bigger).
  - Measured, ticks 1–6420 without the compose: 4,963 → **4,390 s**; ticks 6421–6480 composed 2.64 s
    a tick; heap 11,041 bytes.
  - Later in the game (ticks 2001–6420) res_load and the heap are 17%: compaction restarted its scan
    from the heap's start after every swap. It now goes on from the block before the swap (the same
    final order: only neighbours strictly out of order are swapped, never two of a rank), with its
    merge copied into its own bank (cmerge). merge's, compact's and rh_alloc's variables are statics in
    zero page (free there; the heap would pay for them elsewhere). The PC heap traces (each event with
    its offset) are byte-identical to before at heaps of 11,041, 10,046 and 9,000 bytes.
    Ticks 1–6420: 4,390 → **4,294 s**; composed 2.63 s a tick; heap 11,041 bytes.
- **Overlay loading cut, 2026-12-06** (the same checks; ticks 1–2000 without the compose, and 6421–6480):
  - Most of the bytes copied were the actors' drawing: per actor the window went actors (bank 43, 2.6
    KB) → costume limbs (2.2 KB) → 43 → the compose's actor calls (1.9 KB) → 43 → getClass → 43.
  - **processActors draws every actor, then animates every one** (ScummVM does both to each in turn:
    neither reads what the other changes of another actor; the PC checks are equal). The drawing is one
    bank (render_draw_actors, costume_draw, its own copy of costume_load into dc, the limbs, celExtent,
    markDirty, 2,606 bytes), and **gfx_actor_draw only keeps the call** (the engine fills gfx_actor,
    gfx.h; it goes to big memory, BIG_CALLS, 2 KB: the heap's compaction stage in the REU starts 1.25
    KB later and is 13,056 bytes, still more than the heap); **gfx_actors_done** makes them, in the
    compose's bank. Per tick the drawing bank and the compose's are each loaded once, not once an actor.
  - To fit one bank: the cel record read once per limb (dc_cel_info: a PC check compares it with
    celrec.h's macros), the bounds check a function (dc_in), NeverClip read where class_bit keeps it
    (G.actorClass; a PC check against getClass), celExtent's clipping reduced to what decides its
    return (with the cel on the screen: a width not positive), the walk's variables in zero page
    (free; statics in BSS take from the heap, and zero page is shorter code).
  - Ticks 1–2000: 1,499 → **1,415 s** (−5.6%): copying in the busiest banks 113 → 53 MB, _ovl_load
    19.6% → 13.1% of the samples. Ticks 1–6420: 4,294 → **4,070 s**; composed 2.64 s a tick. Heap
    11,041 → 11,011 bytes.
  - Tried and not kept: **banks placed in the window** (each bank at its own offset, chosen by a
    simulator from the call trace; a bank stays valid until one is loaded over its bytes, so small hot
    ones stay beside others). Loads 313K → 170K for ticks 1–2000, but those were small banks: 1,499 →
    1,492 s, and its tables and code took 248 bytes of heap, which made ticks 1–6420 slower (4,294 →
    4,694 s). (Zero page is not cleared at the start: its bitmap needed a constructor.)
  - What is left is spread thin: the main loop's bank (379 bytes, 16 loads a tick, after each call it
    makes) and the script interpreter's small banks.
- **The overlay plan made again, 2026-12-06:** `make ovlplan-p4` as it was gave a plan that copies
  much more (the simulator over the PC's call sequence: 1.10 → 2.04 GB in ticks 1–7100 with the
  compose), for two reasons:
  - It did not know src/p4/overlays.extra, which then took functions out of its banks and put others
    in; and the extras' numbered banks (44, 5) meant the old plan's banks, other ones in the new.
    Now **the extras name their banks** (`actors`, `mux`; a number other than 0 is refused) and
    ovlplan.py gives them to ovlsearch, which **keeps those functions where they are** and plans the
    rest around them (others may join a named bank).
  - From its greedy start the search ends far from the hand-tuned plan: its model is right (the
    simulator agrees on the same 1-in-16 ticks: 79 against its 78.6 MB), the search is local. Now it
    **starts from the plan before** (the Makefile copies it to `plan.start`) and only improves on it.
  - The resident budget is `P4_OVL_RESIDENT` (1,462 bytes: the engine's resident code as built,
    pl_glyph's 224 included: in no plan, it was resident by default).
  - Result: small moves. Heap 11,011 → **11,075** bytes; the simulator −1.2% copying in ticks 1–6420;
    the C64 ticks 1–2000: 1,415 → **1,410 s** (equal through frame 2000), the 300-tick pieces and the
    PC check equal.
- **The frequent reloads cut, 2026-12-06** (what made each load, from the simulator: the call or the
  return that brought a bank back):
  - The biggest, 29 of 168 MB in ticks 1–2000, was not real: costume_draw's call of getClass is the PC
    build's check only (the C64 reads the class bit). The call sequence on the PC has it, so the plan
    and the simulator counted it: ovlplan.py drops **the PC build's checks' calls** (`PC_ONLY`, with
    what they call). Without it: 139 MB.
  - What was left: the main loop's bank after each call it makes (9 MB), runAllScripts' (847 bytes)
    after each script (5.5 MB), vm_write_var's (841 bytes) for each variable written (6.7 MB), the
    actors' drawing banks in turn; each well under 1% of the run.
  - The search could split banks, but it had 63 of its 64 and no price for them: each bank takes 5
    bytes of the heap (src/lib/ovl.s's table). Now **ovlsearch prices the heap**: a resident byte (code,
    or a bank's 5) costs `P4_OVL_LAMBDA` bytes copied in its sample; at most `P4_OVL_BANKS` (60) banks
    of its own. λ 7,000: 20% less copied, heap −203 bytes (not taken: the late game thrashes); **λ
    10,000: 8% less copied and the heap 264 bytes bigger** (less code resident, banks split).
  - The test build counted loads for banks 0–79 and bank 80 was used: it counted into others' entries
    (its 65,536th load would have changed crc16). The counts are for banks 1–80 now
    (src/lib/ovl.s, p3.py), and ovlsplit.py refuses more banks than they count or the REU holds.
  - Heap 11,075 → **11,339** bytes. Ticks 1–2000: 1,410 → **1,396 s**; the engine before 6421: 4,070 →
    **3,973 s** (−2.4%); composed 2.63 s a tick. Equal through 6480 (trace and VIC-II states), the PC
    checks equal through 7100, the 300-tick pieces too.
- **How the hottest code calls between banks, 2026-12-07** (simulator: 357 MB copied in ticks 1–6420):
  - **The actors' chain** (70 MB): processActors went to the drawing's bank, that to the compose's,
    back to the drawing's (only to return), back to processActors'. Now processActors is **a driver**
    (below) that calls `actors_sort`, `render_draw_actors`, `gfx_actors_done` and `actors_animate` in
    turn, each in its bank: four loads a tick, none to return.
  - **The walkbox mask** (9 MB): costume_draw called getMaskFromBox (the boxes' bank, then its own again,
    for each actor). It reads the mask itself (a box out of range still goes to getMaskFromBox, for
    its fatal error; the PC build checks it against getMaskFromBox: ovlplan.py drops that call).
  - **scummLoop** (35 MB: its bank loaded again after each of ~16 calls a tick) is now its calls only,
    its own work in loop_begin, loop_vars, loop_effect, loop_end (78 bytes; the plan keeps it
    resident).
  - **Drivers** (src/lib/ovl.s `ovl_call0`, tools/ovl/ovlsplit.py, bank `driver` in
    src/p4/overlays.extra): resident code called from banked code still had its caller's bank on the
    trampoline's stack, so each call it made loaded that bank again on return: scummLoop resident made
    the harness's `run` (1,581 bytes) load 45,000 times in ticks 1–2000 (1,396 → 1,444 s; the PC's
    sequence has no harness, so neither the plan nor the simulator saw it). A driver is called from
    banked code through `jsr ovl_call0; .addr driver`, which puts no bank (0) on the stack: its calls
    return to it without a load, its caller's bank is loaded once when it returns.
  - The planner counts each load's set-up too (60 cycles: `LOAD_COST`); λ 14,000 keeps the heap.
  - Tried and not kept: executeScript and executeOpcode resident (112 bytes; their bank is loaded again
    after each opcode, 230,000 times), and a resident setResult with the plain variable's case (124
    bytes: a 32-bit range check): in the planner's model each costs more heap than it saves.
  - Heap 11,339 → **11,327** bytes. Ticks 1–2000: 1,396 → **1,374 s** (loads 247,000 → 205,000); the
    engine before 6421: 3,973 → **3,908 s**; composed 2.63 s a tick. Equal through 6480 (trace and
    VIC-II states), the PC checks through 7100, the 300-tick pieces.
- **Banks loaded for nothing, 2026-12-07:**
  - scummLoop (resident) tests what makes displayDialog (no message), checkExecVerbs (no input) and
    loop_effect (no effect) return at once, so their banks (835, ~900, ~600 bytes) are loaded only
    when there is something to do.
  - actors_sort is not in the actors' bank (2,115 bytes) any more: it was loaded twice a tick, for the
    sort and for the animation; the plan puts the sort in a bank of 566.
  - setResult writes a plain variable itself (as var_store; the rest goes to vm_write_var), so its
    bank (298 bytes, with getResultPos and the moves) does without vm_write_var's (864).
  - The simulator: 369 → 346 M cycles of overlay work in ticks 1–6420. Heap 11,327 → 11,283 bytes.
  - Tried in the simulator, not kept: the interpreter's small banks merged (executeScript's, the
    variables' and compares', setResult's: 362–389 M cycles): a bigger bank is loaded again after
    every opcode whose handler is elsewhere. The actors' chain is at its floor (one load each a tick;
    the drawing and the compose's actor code do not fit one bank). getScriptBaseAddress' bank is
    loaded once a script whatever runs it.
  - Ticks 1–2000: 1,374 → **1,364 s**; the engine before 6421: 3,908 → **3,881 s**; composed 2.63 s a
    tick. Equal through 6480 (trace and VIC-II states), the PC checks through 7100, the 300-tick
    pieces. _ovl_load is 10.7% of the samples in ticks 1–2000 (from 19.6% at the start of these
    rounds); what is left of it is spread over the interpreter's banks.
- **Disk and REU reads, 2026-12-07:**
  - The fast loader's sector transfer (13.2's protocol unchanged: the C64 clocks 2 bits per ATN
    edge). The C64 side (`src/lib/fastload.s` sector) is one inlined loop for the status, the 256
    bytes and the checksum: an edge every 14 cycles, the pair read 10 after it, the four reads
    combined with shifts and EORs without masking (a constant from the port's other bits, `fix`,
    worked out in fl_init), the store's address self-modified (`fl_buf` page aligned: the `FLBUF`
    segment in each cfg). The drive side (`src/drive/d1581.s`) has the byte's four port values from
    two 16-entry nibble tables, worked out before its first edge: each pair is on the lines at most
    6.5 us after its edge and the next ready 4 us later. recvbyte is gone.
  - `make loader-check`: 787 resources fine, 0 failed; **3,363 → 5,036 bytes/s** in C64 time.
  - big_load (a room's background and objects into the REU's display memory) checks a resource's
    CRC once: while its chain stays in the REU, unpacking it again gives the same bytes, so the mark
    (`res_checked`, in the unpacked copies' table, which res_get's resources use instead) skips the
    CRC and the building of its table (256 entries in C) on later visits.
  - Heap 11,283 → **11,276** bytes. Ticks 1–2000: 1,364 → **1,343 s** (_fl_read 4.9% → 2.8% of the
    samples); the engine before 6421: 3,881 → **3,822 s**; composed 2.63 s a tick. Equal through 6480
    (trace and VIC-II states), the PC checks through 7100, the 300-tick pieces.
  - Drive prefetch: after a reply the drive reads the sector the sent one links to while the C64
    works, and sends it at once if the next command asks for it (only the next command may use it).
    A disk's first read (17/0 in res_mount and p2load) has bit 7 of its track set (FL_FRESH): from
    the disk, never what was read ahead from a disk taken out meanwhile. The C64's waits for the
    drive: 6.3 M polls → 1.1 M. `make loader-check` 5,036 → **5,249 bytes/s** (787 fine); ticks
    1–2000 1,343 → 1,342 s (in the game the chains are read into the REU once: little to gain).
    It costs the game's heap nothing (the drive code is in ONCE; no C64 data); the browser's
    resident copy of the drive code grows 73 bytes. Equal through 2000, the PC checks, the 300-tick
    pieces, the browser (both wrong disks refused).
- **The background splits and the multiplexer's scans, 2026-12-07:**
  - compose_splits kept: the splits and their fixes depend on G.screenB, G.screenH, the room's
    background colour and the rows they read only. While those are as last time and compose_bitmap
    has made none of those rows again, last time's fixes are still on the display: nothing is done.
    fix_line calls in ticks 1–7100: 526,080 → 6,960. The row flags fixd/fixNow are bits of one array
    (fx: FX_D, FX_NOW, FX_SPLIT).
  - compose_mux: a hardware sprite's uses never overlap each other, so only its uses just above and
    below the sprite placed (in y order) can overlap it. One pass over dGy finds them for all 8
    hardware sprites (W.d.hp, hq: in the work union, no heap), for the overlap test and for
    mux_try, which no longer scans (before: all sprites for each hardware sprite, then again in
    mux_try).
  - Measured, not done: an actor's picture key without its position. Of 14,364 pictures made again in
    ticks 1–7100, 11 differed from the last compose's only in position; the rest are new cels.
  - Heap 11,276 → **11,292** bytes. Composed ticks 6421–6480: 2.63 → **2.36 s** a tick; the engine
    before them 3,825 s. Equal through 6480 (trace and VIC-II states), the PC checks through 7100
    (the multiplexer's own check, dp_build_ref, included), the 300-tick pieces.
- **The actors' sprites as they were, 2026-12-07:**
  - Measured first: in ticks 6421–6480, 2,016 of the 2,160 actor sprites already took
    actor_sprites' "as it was" path (the actor's slices and sprites kept, the shared colours the
    same, no cover); what that path cost was its own work.
  - The sprite blocks keep their bytes from compose to compose. While the actors and their sprites
    are, from the first, the last compose's again (the same number of actors and sprites before
    them; each actor's kept sprites taken from the last compose's actor of the same index:
    apSame 2), each sprite goes to the block it went to then: its record's state and colour are
    read (2 bytes, not 65), and the block is not written (spr_put). Any other sprite ends it for the
    rest of the compose; dirty_all (gfx_load, gfx_resume) forgets the blocks. Its 3 bytes are in
    page 2 (PAGE2BSS: not cleared, dirty_all sets them first).
  - The cover test works out the sprite's first and last cell column from its x and width; the
    pixels' columns (mxs) are made only when something covers it.
  - A reused actor's slices (8.9 KB a tick in 6421–6480) are still copied between the two buffers
    through C64 RAM: about 2.5% of a tick, not done.
  - Heap **11,292** bytes (unchanged: lo, hi reuse statics free then). Composed ticks 6421–6480:
    2.36 → **2.24 s** a tick (bank 5: about 21% → 12% of the samples). Equal through 6480 (trace
    and VIC-II states), the PC checks through 7100 (every tick's sprite blocks), the 300-tick pieces.
- **The multiplexer's trials, 2026-12-07:**
  - Measured first (the PC build, ticks 6421–6480, a tick): 27 sprites, 22 trials (none failing),
    200 program entries simulated (515 raster-line steps), 280 merge steps, 729 scan steps. The
    samples: most of mux_try's in the handler's simulation, most of compose_mux's in the scans.
  - mux_try stops simulating where the trial rejoins the kept order: past its changes (the entry put
    in, the next use's moved), each place is the kept one's a place later (tAl); while the kept order
    is known to keep up to its end, a trial in the state the kept one was in before the same entry
    goes on exactly as it did. Its states, kept a place later, are moved up (memmove) and the trial
    keeps up. tK0, the first change, comes from the merge (no compare loop). Simulated entries
    200 → 114 a tick, raster-line steps 515 → 278.
  - compose_mux: the hardware sprites used within SPR_H lines of the sprite placed are found from
    its place in y order outwards, up to the first sprite farther (W.d.busy); only a hardware sprite
    not used there is tried, and only its uses just above and below are looked for, beyond those
    lines and only where it has any (each hardware sprite's first and last place: W.d.lo, hi). Scan
    steps 729 → 408 a tick. The sprites' places (W.d.pos) are made by mux_prepare.
  - Bank 68 (compose_mux's) was then 69 bytes over its window: the end of compose_mux (vs[].hw, the
    rotation, the counts) went to dp_make (bank 65), and mux_reset no longer calls key_set and key_gt
    (in bank 68: two bank loads a call) but does their work itself.
  - Heap 11,292 → **11,302** bytes (statics and two stubs fewer; the new arrays are in W.d, in the
    work union). Composed ticks 6421–6480: 2.24 → **2.18 s** a tick (banks 68 and 65: about 22% →
    17% of the samples). Equal through 6480 (trace and VIC-II states), the PC checks through 7100
    (each trial's verdict and the program checked against dp_build_ref), the 300-tick pieces.
- **Text, 2026-12-07:**
  - Measured first: the late sample's 2.18 s a tick was mostly a few ticks. One new line of dialogue
    (tick 6458) took 38 of the 127 samples (about 39 s): 15 in the engine recording its 139 glyphs
    (glyphs_clear, about 69 glyphs looked at each, with C-stack compares, a width call and an 8-byte
    memcpy for each glyph kept), 21 in painting the text rows (paint_glyph per pixel with ints and a
    multiply per write, in a bank of its own from paint_band: two bank loads a glyph; then each touched
    cell). The ticks where an actor shows new cels (6453-6456) took about 5 s each (cel_walk,
    actor_band).
  - glyphs_clear walks the glyphs with zero-page pointers (register), its bounds in page 2, and moves a
    glyph only once one before it is dropped.
  - paint_glyph: only the glyph's lines that touch the band; the band's three lines it writes as
    zero-page pointers, x as a byte (from MCW + 1 on every pixel is past the band; x is never below 0,
    counted if it were), its state in W.t.pg. The writes are in the same order. paint_band and
    paint_glyph are in one bank (src/p4/overlays.extra: painttext).
  - compose_bitmap's cell loop: its state and arrays (px, keep, raw, mb, the frame) in W.t.bm (out of
    BSS: 125 bytes of heap), a running pointer and bit for the mask, and the kept pixels' C64 colours
    from the frame's palette (fr.pal), not a c64col call each.
  - Heap 11,302 → **11,445** bytes. Composed ticks 6421–6480: 2.18 → **1.81 s** a tick (the new line:
    38 → 19 samples); the engine before them 3,828 → 3,765 s. Equal through 6480 (trace and VIC-II
    states), the PC checks through 7100 (also with P4_FULL: every row composed each tick), the
    300-tick pieces.
- **Actor picture rebuilds, first step, 2026-12-07:**
  - Dense samples: `tools/vice/p3.py --sample --dense` runs VICE at the C64's own speed (not warp)
    from the first tick sampled on, a sample about every 80 ms of C64 time (1,342 in ticks
    6421–6480, not 127).
  - Measured: a tick where an actor shows new cels (6453–6456) took about 66 samples (5.3 s; a tick
    with nothing new, about 15). On the PC, each such tick rebuilds one actor: 18 bands, 21 cel
    reads (11 KB), 483 columns, about 1,100 runs, 1,460 segments, 3,300 pixels. Over ticks 1–7100
    there are 13,473 rebuilds, about 1.9 a tick: in walking scenes this is the compose's main cost.
  - cel_read keeps the last costume's cel area address in the REU (crCost, crDisk, crAt: page 2;
    src/lib/res.c res_reu_at, res_fetch; the PC build's in tools/p3/host.c), so a cel is one REU
    fetch, not three index lookups, three REU table reads and a header read. A chain stays at its
    REU address while its disk is in; dirty_all forgets it.
  - cel_walk: the masked rows of a segment first, then a plain store loop; the run byte read once
    (bank 59 is full: its "data ended" exits are one check after the loop; a goto cost 4 bytes of
    RODATA in cc65).
  - Heap 11,445 → **11,440** bytes (res_reu_at's stub). Rebuild ticks 66 → 58 samples; composed
    ticks 6421–6480: 1.80 → **1.76 s** a tick. Equal through 6480 (trace and VIC-II states), the PC
    checks through 7100 (its res_fetch fails the run on a read past a resource), the 300-tick
    pieces.
  - What is left of a rebuild (dense samples a rebuild, about 80 ms each): actor_band and its
    callees about 32 (cel_walk 10, half of it the pixel store loop at about 40 cycles a pixel;
    actor_band 3.5, cst_put 1.7, cel_col 1.5, bank loads 2), actor_sprites 10, actor_slices and
    spx_count 6.
- **The assembly walker and the splitter's stubs, 2026-12-07:**
  - cel_walk on the C64 is src/p4/cwalk.s (the PC build keeps the C, the reference). It is written
    as cc65 writes a module and is in P4_S, so tools/ovl/ovlsplit.py puts it in actor_band's bank
    (src/p4/overlays.extra: actorpic) and the calls are direct. Its variables are compose.c's, made
    global (bS .. bCbad, bPx); its places in W (mbuf, pcol, rowAt) and gfx_st.overflow are constants
    that compose.c checks at compile time (cw_places). Zero page: cc65's ptr1-3, tmp1-4, sreg. The
    mask's transfer is C (cel_mask, same bank); rowAt holds pointers into pic now.
  - The bank (59) had 22 bytes free and has 147.
  - ovlsplit.py: a labelled jsr/jmp/branch is a call (it went through the stub, a bank load, even in
    the same bank); an exported function gets a stub only when something the split sees calls it
    from another bank or takes its address (a call by name from code it does not see fails the link,
    not the run). 419 → 351 stubs in p4, 337 → 287 in p3.
  - Heap: p4 11,440 → **11,785** bytes (the stubs 300, resident code the labelled calls saved 40, the
    walker's statics), p3 24,348 → 24,598.
  - Late sample (dense, ticks 6421–6480): the engine before them 3,767 → **3,676 s** (the labelled
    calls); composed ticks 1.76 → **1.73 s**; a rebuild tick 58 → 55 samples, bank 59's share 32 →
    25 a rebuild. Less than the estimate: the walk was 10 of a rebuild's 58, and what is left is
    spread (actor_sprites and spx 10, cel_col, actor_band, bank loads).
  - Equal: the C64 through 6480 (trace and VIC-II states), p3.prg on the C64 through 7100, the PC
    checks through 7100 (also P4_FULL), the 300-tick pieces, the loader check.
- **Fewer rebuilds, measured (PC, ticks 1–7100), 2026-12-07:**
  - 14,365 actor pictures were rebuilt (25,467 slices). Today a picture is kept only if its whole key
    (the actor, its cels and their screen places, maskGen) equals one of the last tick's.
  - Rebuilding only the changed part does not pay: actors have 1.2 cels on average, and in 13,603
    rebuilds a cel differs from that actor's last tick (an animation step). Only 1,729 of 16,944 cels
    were in the last tick's picture at the same place.
  - Animation cycles repeat. Keyed by the cels and their places relative to the picture (when nothing
    depends on the screen place: no masked cel, nothing clipped; 8,564 of the rebuilds), else by the
    whole key as now, a cache of the last N pictures would have held:

    | N | rebuilds saved | slices saved |
    |---|---|---|
    | 8 | 1,402 (10%) | 2,562 |
    | 16 | 3,187 (22%) | 5,477 |
    | 32 | 6,369 (44%) | 11,019 (43%) |
    | 64 | 9,016 (63%) | 16,785 (66%) |

    No key hit had a different picture (a check by the slices' pixels). Its pictures in the REU: about
    1 KB each (1.8 slices of at most 536 bytes); its keys' hashes could be read into W from the REU
    for the search, so it need not cost heap.
  - A hit saves actor_slices (actor_band and the counts: about 30 of a rebuild tick's 55 dense
    samples, 2.4 s); actor_sprites still runs.
- **The picture cache, 2026-12-07:**
  - compose_sprites, when an actor is not as in the last compose, calls pc_make (src/gfx/compose.c):
    the actor's picture from the cache (BIG_PCACHE: 64 pictures of up to 2 KB, their keys at
    BIG_PCKEYS, the index at BIG_PCIDX, all in big memory), else actor_slices and the picture kept
    there. The key: ap_key's, the colours as shown (c64col: G.shadowPalette changes them), and when
    nothing depends on the screen place (no masked cel; the cels from ox on in the screen, their
    lines in 0 .. mainH - 1) the cels' places from the picture's corner, without the place and
    maskGen. Entries are replaced in turn (FIFO: 8,830 hits on the PC, LRU 9,221, without the age
    loop and the index written back at a hit). pcOk (page 2) 0 makes the index again: dirty_all,
    gfx_reset, maskGen going round.
  - Only pictures of 200 or more pixels (w × h) use it (PC_MIN). The first version looked for every
    picture and made the C64 slower: ticks 249–308 127 → 159 s, ticks 1–1500 2,286 → 2,337 s. There a
    tick made about 9 small pictures and found 2. A look-up costs about 75 ms on the C64 (the key,
    its hash, the index and the REU transfers in cc65), as much as making a small picture again.
  - Its scratch is W.a.sx.pc, in a union with spxt (actor_sprites' alone while it runs), so W does
    not grow. pc_make, pc_key and pc_copy are in their own bank (apslices); actor_slices moved to
    bank 54 (covered's, rarely loaded): it is called only at a miss.
  - Big memory grew by 0x24200 bytes. The test build's REU: big memory's upper part (BIG_REU2) and
    the VIC-II states' end (VIC_END) moved from $FC0000 to $F90000. **The game's 2 MB layout (P8)
    needs these 145 KB too.**
  - Heap 11,785 → **11,778** bytes (pc_make's stub, gfx_st.picHits). PC: 5,171 pictures of 25,777 from
    the cache (tools/p3/host.c prints them, tools/vice/p3.py too).
  - Measured on the C64 (warp runs, composed time): ticks 2916–2975 157 → **135 s** (−14%), 4741–4800
    150 → **133 s** (−11%), 249–308 127 → 130 s (+2%), 1–1500 2,286 → **2,223 s** (−2.8%). The late
    scene's rebuilt actor (62 × 106, 9,488 bytes of slices) is too big for an entry: no change there.
    The estimate before it (rebuilds about 40% of the composed run) was wrong: by the sizes, rebuilds
    are about 2,600 s of the whole run's composed time, mostly small pictures.
  - Equal: the PC checks through 7100 (also P4_FULL), the C64 through 1500 (four pieces) and in the
    three stretches above, the 300-tick pieces, the loader check.
- **Slice-level rebuilds, measured (PC, ticks 1–7100), 2026-12-07:**
  - The late scene's slow ticks (6454–6457): actor 0 is two cels of costume 144, a body (62 × 106)
    that stays and a 24 × 17 cel over it that steps through three frames. Each step makes all 18
    slices (9,488 bytes) and their sprites again; the cel touches 2 of them.
  - Rebuilding only the slices a changed cel touches (its old and new rectangles), the others copied
    from the last picture, needs the actor's size, place, colours and mask state as they were. Of
    the 9,194 pictures still made (14,365 not as the last compose, 5,171 from the cache), **435 are
    like that**; 8,526 changed size or place (actors walking), 214 had no last picture, 19 changed
    colours or the z-plane. In the 435: 604 of 1,538 slices touched, 118,449 of 436,723 pixels.
    The slices not touched were all equal to the last picture's (the check by their pixels).
  - So it would save about 318,000 of the 2,031,000 pixels made (16%) and 934 slices' sprite
    packing, about 120 s of C64 time over the whole run by the rebuild costs measured (0.25 ms a
    byte, about 44 ms a slice in actor_sprites): about 1% of the composed time. In the late scene
    it saves 64 of 72 slices (its rebuild ticks about 4.6 s → 1.5 s).
- **Walking actors' rebuilds, 2026-12-07:**
  - Dense samples of ticks 3892–3951 (the stretch with the most rebuild work by the PC's sizes: 198
    pictures, actors walking, most masked so the cache finds 32): 2,592 samples (72 ms each); the
    band walk 680 (cel_walk 176 of them, the rest the columns' C: cel_col, actor_band, cst_put,
    stack helpers, transfers), actor_sprites 324, compose_sprites itself 247, the cache's code 201,
    actor_slices and spx_count 127.
  - src/p4/cwalk.s cel_cols walks a slice's kept columns (the loop that took cel_col, cel_walk and
    cst_put a column): each column's hx and px are the last one's plus the step, its z-plane strip
    tested with byte bounds that actor_band works out once a band (cl_clamp). cel_col and cst_put
    are assembly on the C64 too (the whole-cel loop uses them); the cel's x0 and px of column 0 are
    set once a cel. Their constants are in kold (free while actor_band runs: kold[0..13]); cel_mask
    takes the strip's place in the window as a byte (bMcol). The PC build keeps the C. Bank 59: 18
    bytes free.
  - compose_sprites' key hash: the bytes' sum and their EOR with a rotation, a byte counter and a
    zero-page pointer (it was a 16-bit rotation with a 16-bit stack counter).
  - Heap unchanged (11,778). C64, composed time: ticks 3892–3951 186 → **176 s**, 2916–2975 135 →
    132 s, 6421–6480 104 → 102 s, 1–1500 2,223 → **2,188 s**. Equal: the C64 through 1500 (150 VIC-II
    states) and in those stretches, the 300-tick pieces, the PC checks (also P4_FULL), the loader.
  - Left in a walking stretch, by the samples: the walk itself (cel_walk, about 180), actor_sprites
    (330: spx_pack, its C, spx_tables, spr_put), compose_sprites itself (about 240), the cache's look-up
    (about 190: 14% of look-ups find a picture there).
- **The picture cache's look-ups, and big memory's transfers, 2026-12-07:**
  - Measured on the PC: keys with the actor's screen place in them (masked, or clipped) are 2,169
    look-ups in the game and find 1,252 pictures (58%); those without it 4,818 and 3,919. In ticks
    3892–3951 the place-keyed ones are 91, and none hit: the actors walk. Of the place-keyed hits,
    1,036 are of actors that had moved since the last tick (a picture shown again at a place).
  - C64, place-keyed look-ups (and stores) skipped: ticks 3892–3951 176 → 165 s, 2916–2975 132 → 138 s,
    1–1500 (three pieces) 2,685 → 2,694 s. A miss costs about 0.12 s, a lost hit about 0.2–0.3 s:
    over the game skipping them loses about 200 s. A rule per actor (skip after M misses in a row,
    try every P ticks; simulated on the PC) about breaks even, for a byte an actor. Not done.
  - Instead src/p4/big.s: big_get and big_put write the REU's registers themselves (the address
    mapped with byte sums, cut at 64 KB boundaries as src/lib/reu.c's are), in place of plat.c's C
    over 32-bit locals calling reu_fetch and reu_stash. They and the REU code under them were about
    12–17% of the samples in a walking stretch, and a miss makes about ten. plat.c checks the bank
    numbers. Heap 11,778 → **11,976**.
  - C64, composed time: ticks 3892–3951 176 → **157 s**, 2916–2975 132 → 118 s, 6421–6480 102 → 91 s,
    1–1500 2,188 → **1,992 s** (the engine before 3892 too: 2,427 → 2,241 s). Equal: the C64 through
    1500 (150 VIC-II states) and in those stretches, the 300-tick pieces, the loader, p3-host-check.
  - The cache's code in ticks 3892–3951 is now 136 samples (from 192), its key (pc_key) the most: a
    miss builds it twice (actor_slices uses its scratch). Keeping it would save about 1%.
- **Against ScummVM: activity the original does not have, 2026-12-07.** ScummVM (the original game) is
  the reference; loomrt's C64 mode is guidance for the VIC-II conversion. Tools: the trace patch's
  `LOOM_SHOT_RANGE=a-b` (each frame's screen), `loomrun --rgb-frames FROM TO OUT` (each frame's
  picture in the C64 mode); per 8×8 cell, a C64 change with no change in the original within 3 cells
  is counted.

  | Ticks | Original: changed cells | C64 | C64, no original change near |
  |---|---|---|---|
  | 1–600 (intro, menu) | 39,395 | 31,531 | 37 |
  | 2916–3215 (the elders) | 5,665 | 6,065 | 218 |
  | 3892–4191 (the swan, the loom) | 18,056 | 17,523 | 20 |
  | 6421–6720 (the bird close-up) | 2,026 | 4,561 | 2,437 (273 of 300 frames) |

  - Causes: (1) the sprite rotation: sprites left over when the screen is crowded are dropped, a
    different one each frame, so parts of still actors blink (the close-up: 27 sprites wanted, 23
    shown, drops in 292 of 300 frames; the whole game: drops in 12,319 of 70,160 frames, up to 38
    wanted); (2) the shared sprite colours were the frame's two most used, so a few pixels' change
    flipped one and recoloured every still actor (the elders: colour 3's count went 147–195 against
    colour 8's 155); (3) cels are halved ahead of time from their own left edge, so a cel mirrored
    or placed at the other parity, looking the same in the original, can change (a twinkling star).
  - With every sprite shown (an experiment) and (2) fixed, what is left is a few cells: the intro's
    stars (3) and shared colours that change with the scene (the egg at 4102, when the swan
    transforms).
  - (2) fixed, in loomrt and loom64 alike: the last frame's pair stays, in its order, in the same
    room while it covers at least the best pair's pixels less a quarter (16-bit sums). loom64:
    mc_choose in bank 44 (with gfx_compose), heap 11,976 → 11,970; the pair and its room are part
    of the compose state a piece resumes with (gfx_resume: rots.bin is now 4 bytes a tick). The
    elders' stretch: 218 → 56 cells, the rest the rotation's.
  - Equal against the new reference: p4-host-check, p3-host-check, P4_FULL, a PC run resumed at 2916
    through 7100, the C64 through 1500 (in pieces), 2916–2975 resumed, the 300-tick pieces; loomrt
    check-c64 (the same game as EGA).
  - (3) in loom64 needs each cel halved both ways (about 300 KB more on disk; the two D81s have 249
    and 439 blocks free, some kept for the engine and the overlays). Not done (decided: small).
  - (1) fixed, in loomrt and loom64 alike: the multiplexer places the sprites front to back with no
    rotation; each sprite left over is painted into the bitmap, back to front, from its actor's
    picture (its own colours, not the sprite's three) where nothing is drawn over it: each cell it
    paints in is decoded, its pixels set, and encoded again with its pixels and the text's winning
    their colours (cell_encode's keep; the text's colours as the cell shows them); painted cells on
    the background splits' lines are fixed again (a second fix changes nothing elsewhere). loomrt:
    paint_sprite. loom64: compose_paint in a bank of its own (paint, 757 bytes free) with a copy of
    cell_encode (cell_encode_p; their statics shared), paint_find (each sprite's actor from apVs, its
    slice found as actor_sprites lays them out and read into W.p, at the start of W: below rowbuf)
    in text_prepare's bank, paint_refix and paint_restore in fix_line's (27). A row it paints in is
    kept as it was in big memory (BIG_UNPAINT, 10 KB after the picture cache's index) and put back at
    the next compose's start, so the display is then as composed. compose_paint's variables are in
    W.p. Heap 11,970 → **11,933** (apVs 13 bytes, paintRows 4, stubs). The resume state's rotation is
    gone (rots.bin keeps its 4 bytes a tick: the kept colours).
  - Against ScummVM (loomrt; loom64 is equal to it): C64 changes with no original change within 3
    cells, ticks 6421–6720 2,437 → **0**, 2916–3215 218 → 1, 3892–4191 20 → 17 (the egg's shared
    colours as the swan transforms, and the staff).
  - C64, composed time: 6421–6480 91 → **138 s** (sprites painted in 292 of 300 frames; 218 s when
    painted rows were composed again each time), 3892–3951 157 → 187 s, 2916–2975 117 → 134 s (in
    2936–2975 the painting itself: compose_paint, its cell_encode, decoding), 1–1500 1,992 → 1,998 s.
  - Repainting skipped when nothing changed (2026-12-07): painted rows stay painted until composed
    again (fx FX_P, cleared by compose_bitmap's remade rows; compose_splits, when it fixes again,
    first puts them back). paint_same compares each leftover sprite's record (painted, x, y, ax0, ny,
    nx, pw, then its slice: BIG_PAINTSIG, 41 records of 514 bytes) with the last compose's; when all
    are the same, only rows painted last time (FX_DONE) and composed again since are painted, decided
    before painting (one sprite's repaint must not hide a row from the next); else every painted row
    is put back and all is painted. No leftover sprites: painted rows put back. Heap 11,928.
    6421–6480 138 → **101 s**; 2916–2975 134 s and 3892–3951 188 s unchanged (their sprites move);
    1–1500 1,999 s. Equal: p4-host-check, P4_FULL, p3-host-check, PC resumed at 2916/3892/6421, the
    C64 stretches, the 300-tick and 1–1500 pieces, the loader. (P4_FULL and the normal run each caught
    one bug the other did not: both are needed for this.)
  - The per-pixel loop in assembly (2026-12-07): paint_px (src/p4/paint.s, in the paint bank; C on the
    PC) paints one cell from bounds compose_paint works out once a row (the sprite's lines in it,
    cy0 .. cy1) and once a cell (its columns cx0 .. cx1, the slice's pixel at line cy0, column 0); the
    cover mask is read a byte per two lines; cells all drawn over are skipped before decoding. Its
    places in W are checked (pp_places). Heap unchanged (11,928), paint bank 656 bytes free.
    2916–2975 134 → **126 s**, 3892–3951 188 → **172 s**, 6421–6480 101 → 99 s, 1–1500 1,999 s.
    Painting now costs 9 s, 15 s and 8 s of these (before painting: 117, 157, 91 s). Equal: p4-host-check,
    P4_FULL, p3-host-check, the three C64 stretches, the 300-tick and 1–1500 pieces, the loader.
  - Colour changes left against ScummVM (2026-12-07; tried, not kept): far cells 1–600 35, 2916 1,
    3000 0, 3892 17, 6421 0, 8000 166 (from 14000 on ScummVM and loomrt are out of step: not compared).
    The cauldron (8000): Bobbin's picture is one sprite wide or two as his staff's sparkle grows and
    shrinks, so his sprites are cut again and each takes another own colour (robe light blue / grey,
    the staff's foot brown / grey); the shared pair stays.
    - Still actors' pixels counted twice for the pair (a hash of place, size and colour counts kept per
      actor, in the resume state): 8000 166 → 112 but 3892 17 → 24, pair changes over the whole game
      859 → 920, C64 1–1500 +3%, heap −19. Reverted. (A stronger keep, within 1/2: changes 859 → 354
      but no stretch better.)
    - The sprite grid on a step from the actor's drawing origin: fixed, frames dropping sprites 13,263
      → 37,029; within the fewest sprites (the step where the slack allows): 14,276, 8000 → 121, 2916
      → 0, 3892 → 18. A sprite's own colour kept while nearly as good: nothing more. Not ported: a
      steady cut for Bobbin needs the grid remembered between frames (resume state again).
- **Speed: half-rate compose and more assembly (2026-12-07).** A profile (composed ticks, helpers
  counted with their callers): the picture 60–69%, the engine 14–16%, overlay loads 6–11%; cc65's
  runtime helpers a third of all, spread thin (no function above 8%).
  - Compose every second tick: gfx_composes() is true for an odd G.frame (both engines count
    scummLoop calls in it), or while a banner shows (G.paused, G.restartQuery) and the frame after
    (lastPause); gfx_compose returns at once otherwise, the display as last composed. loomrt's
    c64_compose alike (the last picture copied out; its banner for the banner rule). A resumed piece
    whose first tick does not compose starts at the next (host.c, main.c: from + 1); p4par.py starts
    pieces on odd ticks (a piece at 750 dumped no state for 750). Whole game: 35,080 composes of
    70,160 ticks, the same game as EGA. Heap 11,928 → 11,923.
  - cell_encode in assembly (src/p4/cenc.s, a macro made into cell_encode in bank 19 and
    cell_encode_p in the paint bank; C on the PC): the counts, the slots (strictly most kept, then
    most used, ties to the lower colour), the nearest code only for colours present (only those are
    looked up), the bitmap 4 pixels a byte. cdist is global on the C64 for it. Each bank ~400 bytes
    smaller; heap 11,928.
  - compose_bitmap's cell pixels in assembly (src/p4/bmg.s, bank 19): bm_gather (a cell's 32 band
    pixels: raw, keep, the cover mask, any/all) and bm_merge (the drawn colours over the decoded
    cell); their places in W checked (bm_places). Bank 19 601 bytes free.
  - C64 composed time (each step against the last):

    | Ticks | before | half-rate | + cell_encode | + bm_gather |
    |---|---|---|---|---|
    | 2916–2975 | 126 s | 93 s | 85 s | **81 s** |
    | 3892–3951 | 172 s | 118 s | 110 s | **107 s** |
    | 6421–6480 | 99 s | 73 s | 66 s | **62 s** |
    | 1–1500 | 1,999 s | 1,576 s | 1,502 s | **1,458 s** |

  - Equal: p4-host-check, P4_FULL, p3-host-check, PC resumed at 2916/3892/6421, the three C64
    stretches, the 300-tick and 1–1500 pieces, the loader; loomrt check-c64.
  - Next by the profile (each 2–4%): compose_sprites with pc_key, actor_band, actor_sprites,
    gfx_actor_end, actor_slices; and the script interpreter's banks (executeOpcode and the common
    opcodes are loaded most).
- **The scripts' hot spots (2026-12-07; ../pseudoscript/hotspots.md, from loomrun --profile over the
  whole game):** three changes, each the game unchanged.
  - **The interpreter's handlers together: not done.** The overlay model (ovlsearch over the call
    sequence, the same λ) with the ~2,000 bytes of hot handlers (conditions, jumps, assignments,
    breakHere, executeOpcode, the variables) pinned in one bank: 129.5 → 128.4 KB copied a tick
    (−0.9%, about 1 ms) for 31 bytes more of the heap. The search's placement stays.
  - **findObject's last answer kept: tried, reverted.** Its position and answer in zero page (the last 6
    bytes free there), a flag cleared by whatever changes the room's objects, their states or the
    classes (the PC build checked each kept answer against a search: none differed through 7100). The
    engine before 2916/3892/6421: 1,719/2,242/3,444 → 1,716/2,242/3,437 s (0–0.2%). Not worth zero page
    full and a rule every change to the objects must keep.
  - **The icon box drawn again as it is shown** (global 8 erases it and draws the same icon each tick
    the mouse rests on an object with none selected: 3,491 times in the game):
    - a verb cell put as the last compose showed it (BIG_VSHOWN: vbits as composed, in big memory)
      and with the same contents changes nothing; cleared cells mark their row `2`, decided in
      text_prepare (changed if the row's cells are not those shown);
    - a change of only the rectangle list (`TC_RECTS`) is compared with the list the paint lists
      were made from (BIG_RECTS): equal, no layout and no new lists.
    - Ticks 1561–1620 (Bobbin points at things): composed **174 → 116 s** (−33%); the other
      stretches as before. PC replay: rows remade 3,851 → 3,736. Heap −1 byte (vchg).
  - Equal: p4-host-check, P4_FULL, p3-host-check, PC resumed at 2916/3892/6421/1561, the C64
    stretches 1561/2916/3892/6421, the 300-tick and 1–1500 pieces (1,457 s), the loader. Heap 11,927 (without the findObject cache).
  - Equal: p4-host-check, p3-host-check, P4_FULL, PC runs resumed at 2916 and 6421 through 7100, the
    C64 through 1500 (in pieces), 2916–2975, 3892–3951 and 6421–6480 resumed, the 300-tick pieces,
    the loader; loomrt check-c64 (the same game as EGA).
