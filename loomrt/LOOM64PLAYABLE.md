# From test build to a playable Loom on the C64

The steps from where loom64 is now (2026-12-07) to a game someone can sit down and play: on VICE first, then
on a real PAL C64 with a 1581 and an REU. It follows LOOM64PORT.md's phases 5–10, in the order that gets
a playable game soonest, and each step ends with a check, like the earlier phases.

## Decisions (user, 2026-12-07)

- **Speed: 5 ticks a second is enough.** That is 0.2 s a tick; DOS runs 10.
- **A 2 MB REU is acceptable at first.** A stock C64 comes later (step 10).
- **Joystick driven, no mouse:** 1351 mice are rare. The cursor comes from a joystick in port 2, and the
  keyboard is kept for the game's keys.
- **PAL only.**
- **End to end first.** First a whole playable game: boot, input, sound, disk swap, saves, credits. It is
  built so it can be tuned and optimised later, with good coverage from tests and performance benchmarks.

## Where it is now

| | State |
|---|---|
| Disks | **Done.** The whole game on two D81s, fast loader for the 1581, disk requests that refuse a wrong disk (phases 1–2). The game asks for a disk on screen and shows a load bar (step 4, 2026-12-09); the real swap (practice tick 40,375) is checked in step 6. |
| Game logic | **Done, both playthroughs to the credits (step 6, 2026-12-09).** The engine (cc65 C, overlays from the REU) runs the Practice and Expert replays equal to loomrt's trace at every tick, on the C64 (VICE) and on the PC. |
| Picture | **Done, both playthroughs to the credits (step 6).** Bitmap, sprites, multiplexer and text: the VIC-II state at every 10th tick equals loomrt's C64 mode on the C64, and on the PC. |
| Input | **Done (step 2, 2026-12-07)** except input recording: joystick, keyboard, pause, restart. |
| Sound | **Done (step 3, 2026-12-08)** except the timing check against loomrt's `--sid` run: SID only, from the REU, at 50 Hz in the interrupt. |
| Start-up | **Done (step 1, 2026-12-07).** Disk 1 boots the game: drive and REU checked, the overlays loaded from disk, the picture shown by the display interrupt. |
| Save/load | **Not done: dropped by the user (2026-12-09), too much for the C64.** The save screen's opcodes answer as with no saves: saving fails, no save exists. |
| Speed | **About 2.3× too slow** (2026-12-09: the game's ticks 1–1,500 in 685.9 s, 0.46 s a tick; the goal is 0.2 s). Step 8's work paused here by the user. |

**The speed gap.**
- **The budget:** a tick is 5 PAL frames, 0.0998 s, about 98,300 cycles (LOOM64PORT.md 3.3). Interrupts
  and bad lines take part of that.
- **Now:** the engine alone averages **0.53 s a tick** (3,433 s of C64 time for ticks 1–6,420). With the
  picture, a tick takes **1.0–1.9 s** (the test stretches at 6421, 2916, 3892 and 1561).
- **What slower means:** the game stays correct when the C64 is slower, because the engine is given a
  bigger delta, as SCUMM is on a slow PC. But walking, animation and the scripts' own counted waits run in
  ticks, so the game plays in slow motion. At 10× slower it is not playable in practice.

## The steps

Each step ends with a check that the earlier ones keep passing, and adds its own test and benchmark
(step 7 collects them). The game logic must stay exactly loomrt's (slower is fine, different is not).

### 1. A game program instead of the test harness

**Done 2026-12-07.** `make game` builds `build/loom64/game/loom64-1.d81`, and `make game-run` plays it in VICE.
- **The program:** `src/game/main.c`, with the test build's engine and compose. One tick each 5 frames;
  the engine always gets the delta the game asks for, so a slow tick only waits less.
- **The start-up:** `src/game/boot.s`, a constructor in ONCE, so it costs no RAM. It checks the drive
  and the REU (2 MB at least; a message otherwise), finds `LOOM64.OVL` in disk 1's directory and unpacks
  it into the REU with the fast loader.
  - `LOOM64.OVL` is the overlay banks, packed by `tools/ovlpack` in 2 KB pieces: 225 KB into 337
    blocks.
  - Disk 1 now keeps 420 blocks for the game (`DISK1_ENGINE`). It is still two disks, with one swap in
    each playthrough.
- **The display:** `src/game/irq.s`, the phase 0 spike's raster handler. It runs the compose's display
  program, which `gfx_irq_table` writes after each compose. The program goes through the REU into the
  handler's table just after a frame's end.
- **REU (2 MB):** cache, big memory, overlays, the heap's stage, the display stage
  (`src/game/main.c` has the map).
- **Free heap:** 12,299 bytes, 372 more than the test build's.
- **The check, `make game-check GAME_TICKS=N`:** the test build (`-DGAME_REPLAY`) boots from its own
  disk 1 as a player's would. It replays the practice input to tick N and stops. Then:
  - its VIC-II state must equal loomrt's;
  - its VICE screen must equal loomrt's C64 picture of that tick, pixel for pixel.

  Equal at ticks 300 (title), 1500 (Bobbin walking) and 3892 (crowd scene). The plain game boots and
  plays the intro by itself, up to the difficulty screen, which waits for input.
- **Found on the way:**
  - The fast loader's buffer at `$0300` covers the KERNAL's vectors, so the start-up loads with
    interrupts off.
  - The spike's handler read `$D011` before `$D012`. A line 255 that turned 256 between the two reads
    made it wait a whole frame, so every second frame lost its splits. It now reads `$D012` first.
  - A frame may have no background entry: each swap sets `$D021` from the program's header.
  - loomrt's `--ppm N` composes only at tick N, so its sprite rotation differs. The reference picture
    comes from `--video /dev/null --rgb-frames N N`, which composes once every tick, as the game does.
- **Left for later:**
  - The compose writes the bitmap and the sprite blocks in place, so while a tick composes (about 1 s
    now) the screen mixes the old and the new picture.
  - The pause banner's wait for a key comes with input (step 2).

The plan as written:

1. Write `src/game/main.c` next to `src/p3/main.c`, starting from its phase 4 build. It keeps the
   engine, compose, display interrupt and resource manager, and drops the replay, the trace records and
   the VIC-II dumps.
2. Make the boot PRG on disk 1 start the game:
   1. Detect the REU and require at least 2 MB, with a clear message if it is missing.
   2. Install the fast loader.
   3. Read the index.
   4. Copy the overlay banks from disk into the REU (today the harness writes them into the image), and
      set up big memory.
3. Pace the main loop: one tick each 5 raster frames, counted by the interrupt. When a tick takes longer,
   pass the larger delta, as `engine_frame_delta` does.
4. **Keep the test hooks as build options:** the same program built with `-DTEST` reads input from the
   REU and writes the trace records and VIC-II states. Then everything later can be checked against
   loomrt with the existing tools.
5. **Check:**
   - `x64sc -pal -reu -reusize 2048` with disk 1 attached boots into the title and runs on its own.
   - With no input, the game's trace equals loomrt's with no input.

### 2. Joystick and keyboard (phase 6, joystick instead of mouse)

**Joystick, keyboard, pause and restart done 2026-12-07; input recording is still to do.**
- **Reading the sticks:** the display interrupt reads both joystick ports at each frame's end
  (`src/game/irq.s` `input`). The cursor moves at a constant speed, 2 pixels a frame (100 a second),
  with no acceleration (user, 2026-12-07; `STEP` in irq.s).
- **Clicks:** each fire press counts a click. The game loop gives the engine the cursor and one click a
  tick, so two quick presses stay a double click.
- **The live cursor:** the compose draws the cursor only when it composes, every second tick (1–2 s
  now). So the interrupt also moves the cursor's sprite itself, every frame, whenever the frame's
  program gives the cursor a hardware sprite of its own. `gfx_irq_table` names that entry and the
  hotspot in the table's header. The replay's test build leaves the sprite where the compose put it
  (`irq_live` 0), so its checks stay exact.
- **Cost:** the free heap went from 12,299 to 11,931 bytes, because the input and cursor code is
  resident in the interrupt.
- **Checked:**
  - `game-check` at tick 1500 is still equal.
  - In VICE, cursor values set from the monitor move the sprite at once. One click on PRACTICE starts
    the game.
- **The keyboard:** when no stick is pressed, the interrupt scans the keyboard (`keys` in irq.s).
  - Cursor keys move the cursor (with shift: left and up); Return is fire.
  - A newly pressed key becomes the game's key, as ScummVM's codes: letters (shift: capitals), digits,
    `.` `,` (shift: `<` `>` for the text speed), Run/Stop as Esc (skips cutscenes), F1–F8 as 315–322
    (F1, F3, F5, F7; with shift F2, F4, F6, F8), ctrl+letter as 1–26 (ctrl+V: the version).
  - The note keys (q w e r t y u i and c d e f g a b C) are plain letters, so they work as on the PC.
- **Pause and restart:** the game loop waits on the pause banner and on the restart question for a key
  or fire (as loomrt `src/main.c`). The restart's yes key is string 5's last character, either case; a
  restart reinitialises the engine and keeps the random seed, as ScummVM. Quitting is ignored.
- **The disk request** no longer hangs: the game waits for fire or Return after the disk is swapped,
  with a flashing red border until step 4 shows a proper message. The test harness still answers
  through ACK.
- **Cost:** the keyboard's assembler and the new C functions (banked with the harness functions) cost
  297 bytes more; the free heap is 11,659 bytes.
- **Checked:** in VICE, the pause banner shows and a key resumes; F8 asks the restart question and Y
  restarts to the difficulty screen. `game-check` at tick 300 is still equal.
- **To play:** `make game-run`, with port 2 on the numeric keypad (`GAME_JOY`: 8 4 6 2, 0 to fire) or
  a real stick.

The plan as written:

1. **The joystick in port 2 moves the cursor**, read in the 50 Hz interrupt:
   - it moves at a constant speed, with no acceleration (user, 2026-12-07);
   - fire is the left button. Loom needs no right button: a double-click (two quick fires) examines;
   - port 1 works too, for players whose joystick is there. The keyboard matrix shares port 1's lines, so
     port 1 is read only when no key is down.
2. **The keyboard:**
   - the cursor keys also move the cursor;
   - Space or Return also fires;
   - the note keys C D E F G A B play notes on the distaff;
   - Run/Stop is Esc (skip a cutscene), and the F-keys and other keys act as in loomrt.
3. **Into the engine:** the cursor position and the button go where the replay's events go now, and the
   keys into `VAR_KEYPRESS`.
4. **Recording:** the TEST build can also write the session's input to the REU in loomrt's `--input`
   format, so a hand-played session can be replayed in loomrt and the traces compared.
5. **Check:**
   - Play the start by hand in VICE with a joystick (keyset or a real one): the swan, Hetchel, the
     distaff, the egg.
   - Replay the recording in loomrt: the trace must be equal.
   - Add a scripted joystick test: VICE's keyset-joystick driven from the harness through a fixed
     sequence, checked by its trace.

### 3. Sound (phase 5)

Sound affects the game logic, not only what you hear: globals 39 and 40 wait for the music with
`isSoundRunning`.

1. Keep the SID driver (`tools/sidconv/driver.asm`) resident and play it from the 50 Hz interrupt.
2. Add a `sidconv` output mode that writes one relocatable blob per sound, so each piece of music is a
   resource loaded with its room. Keep the note beeps resident.
3. Map `hook_sound_start`, `hook_sound_stop` and `hook_sound_running` onto the driver's entry points.
4. **Check:** sounds start and stop at the same ticks as in loomrt's SID mode (its `--sid` run), and the
   replays still match the trace.

**Done (2026-12-08), all but the check in 4.** SID only (user, 2026-12-08: "do not play adlib, convert
sound to SID format, write SID sound only to disk"): no AdLib data on the disks and no AdLib model in
the C64.

- **On disk:** `sidconv -l64` writes `loom.snd` (the driver image and every sound's blob). `mkdisks`
  puts the driver image in resident 3 and all 31 sounds on disk 1 (none in the room bundles). Two disks
  still, disk 1 469 blocks free, disk 2 385.
- **In the REU:** at start-up `snd_load` (`src/game/main.c`, banked) puts everything in bank $0F: the
  sounds' table (3 bytes a sound) at $0F0000, the pitches at $0F0200, the instruments at $0F0300, the
  sounds unpacked from $0F0500 (about 41 KB). The resource cache keeps banks $00–$0E (`CACHE_BANKS`
  0x0F).
- **The driver (`src/game/sid.s`):** `driver.asm`'s sound logic ported to ca65, with each read of a
  stream copied from the REU (32 bytes into one buffer) instead of read from RAM. Pitches and
  instruments are fetched from the REU too: 2 or 6 bytes, once per note or instrument change. It plays
  from the display interrupt at each frame's end, 50 Hz real time, not per tick.
- **The music timer:** `sidconv` adds a 4th stream to each music in `loom.snd` (not in the `.sid`, which is
  unchanged byte for byte): the frames at which `VAR_MUSIC_TIMER` goes up, computed from Player_AD's
  timing as loomrt does. The driver counts them as the notes play, and `hook_music_timer` returns the
  count. It goes back to 0 when a music starts and stays put when one ends, as Player_AD's.
- **The hooks:** start and stop call the driver. `hook_sound_running` is `queued || driver says it plays`,
  ScummVM's `isSoundRunning` with the SID driver as the player. So the game waits for the SID music,
  which ends at the same time as the AdLib music it was converted from, give or take a frame. The replay
  build still answers from the recording.
- **The REU and the interrupt:** the interrupt's transfers would break a main-program transfer it lands
  in the middle of setting up. Saving and restoring the registers does not work: VICE reads the bank
  register's unused bits as 1s (a written $14 reads back $FC), so a restored bank points past the REU.
  That made overlay loads fetch garbage, and the CPU ran into data. Now every main-program transfer sets
  all its registers and starts with the interrupt off from the first register write to the command
  (`src/lib/reu.c`, `ovl.s`, `src/p4/big.s`; `boot.s` runs before the interrupt), and the driver doesn't
  save anything.
- **Cost:**
  - Heap: 11,535 → 9,520 bytes (−2,015). The driver is 1,750 bytes of code and 170 of data; the
    tables in the REU saved 576 bytes over keeping them in RAM.
  - C64 time, ticks 1–1500 (music from tick 159): 1,148.4 → 1,163.7 s (+1.3%).
- **Checks:** `game-check` to 1500 equal (every pixel), with the music playing.
- **Not done:** the check in 4 (start and stop ticks against loomrt's `--sid` run), and listening to it in
  VICE.

### 4. Title, difficulty, disks

1. The title screen and the difficulty choice, as the game's own scripts draw them.
2. The "insert disk 2" request at the island's end, with the game paused until the right disk is in.
3. The progress bar for loads over 0.3 s.
4. **Check:** a replay across the disk swap. The harness swaps the image when asked, and a wrong disk and
   an empty drive are refused first.

**Done (2026-12-09)**, the check in a short form (below).
- **Title and difficulty:** the game's own scripts draw them; nothing in loom64 is special to them. The
  replays' checks already pass through them (the difficulty screen is on screen at tick 100).
- **The disk request** (`src/game/main.c` ui_ask, ui_wait):
  - The screen's rows 0–1 (Loom's message line and the room's first row) go to the REU ($1E3400, 800
    bytes) and are blanked. Two lines in the game's font: "No LOOM disk in the drive." or "This is LOOM
    disk N.", then "Insert LOOM disk N and press fire."
  - Fire or Return answers. The rows come back as they were, so the compose finds the display as it left
    it.
  - The display interrupt and the music go on while it waits.
- **The load bar** (ui_progress):
  - `res.c` tells it when a chain's copy from the disk into the REU starts and ends, and how far it is
    (`res_load_total`, `res_load_done`).
  - When a copy has taken 0.3 s, rows 0–1 are covered the same way and a light grey bar of up to 38 cells
    (lines 3–4 of row 0) shows its progress. The rows come back when the copy ends.
  - With the 2 MB REU each chain is read from the disk once. Most long loads are room changes, when
    the screen is black.
  - By tick 300 the bar showed 11 times.
- **Cost:** heap 9,705 → **9,689** bytes in the game (−16: the state and the new bank `diskui`'s table
  entry). The messages' text is in `src/game/diskmsg.s`, a function of the `diskui` bank (it returns the
  text's byte i). So the text is in the REU, and in the window only while the request runs. The overlay
  split keeps all initialised data resident, so the text as C strings had cost 88 bytes more (9,601).
  Test build 11,859 → 11,855 (the progress fields). C64 time, ticks 1–1500: 685.9 → 687.3 s.
- **Checks:**
  - `make game-disk-check` (new, about 20 s):
    - At tick 100 the harness empties the drive and the test build asks for its disk again (`FORGET`,
      $02FA, GAME_REPLAY only).
    - The harness answers the first request with disk 2 and the second with disk 1, so both an empty
      drive and a wrong disk are refused (`res_refused` 2).
    - At tick 200 the picture equals loomrt's pixel for pixel, and the VIC-II state is equal.
    - The requests' screenshots: `build/loom64/gametest/disk/ask-empty.png`, `ask-wrong.png`.
  - `game-check` to 1500 equal (picture and VIC-II state); `p4-host-check` equal.
  - `game.py BARSHOT=1` takes a screenshot of the bar once, the first time a poll finds it showing.
- **Not done here:** the swap where the game really needs it, practice tick 40,375 (entering room 43;
  about 5 hours of C64 time now). It belongs to step 6's end-to-end run in pieces.
- **Note:** `game-check` at tick 300 shows 152 pixels off loomrt's picture, with the VIC-II state equal.
  The game skips a compose there while only things move (the motion skip), and loomrt's picture does
  not. None of the differing pixels are in rows 0–1. Ticks 200 and 1500 compare whole.

### 5. Save and load (phase 7): dropped

**Not done (user, 2026-12-09: too much for the C64).** The game uses all 64 KB, including the RAM under
the KERNAL and the KERNAL's work areas, and nothing in loom64 writes to disk. `o_saveLoadGame` answers
as if no save existed (saving fails, loading fails, no slot exists) and `o_saveLoadVars` gives empty
names, so Loom's save screen works and saves nothing. The plan as it was:

1. Write the engine state (variables, bits, objects, actors, script slots, the room) as a KERNAL PRG file
   to a save disk with its own disk ID. Loom's room 70 save screen drives it, as in loomrt.
2. Loading asks for the disk the saved room is on.
3. **Check:** loomrt's save/load test case gives an equal trace on the C64.

### 6. The whole game, end to end (phase 8)

1. Run the Practice and Expert replays to the credits, in parallel pieces (p4par.py): traces and VIC-II
   states equal at all checkpoints, disk swap included.
2. Play the whole game by hand once with the joystick, record it, and compare with loomrt.
3. **This is the playable milestone.** It is correct everywhere, but may still be slower than 5 ticks a
   second.

**Item 1 done (2026-12-09).** Item 2 needs input recording (step 2's open part) and a player.
- **On the PC** (`make full-host-check`, about 15 s): both playthroughs to the credits (Practice 70,160
  ticks, Expert 70,071), loom64's engine and compose (tools/p3/host.c) against loomrt. The traces are
  equal at every tick, the VIC-II states at every 10th (`tools/p4/fullhost.sh`).
- **On the C64** (`make full-check-practice`, `full-check-expert`; the test build in VICE, 16 pieces at
  once on 8 cores, 73 and 70 minutes):
  - Every piece's trace is equal to loomrt's from tick 1 through its last tick, and all VIC-II states at
    every 10th tick are equal: Practice 7,016, Expert 7,007.
  - The disk swap (Practice tick 40,375, entering room 43) is in the run, with the harness swapping the
    image when asked.
- **What the runs found and fixed:**
  - **The resource cache fills.** The resources are 1.1 MB as stored, and the cache in the REU holds 960 KB
    (1 MB in the test build), so it is full by Practice tick 47,791. A resource bigger than the 512-byte
    scratch buffer then could not be unpacked (fatal 17). Now a chain that finds the cache full goes
    to a spill area of 18 KB (`res_spill`; the largest chain is 17,652 bytes) and is copied from the
    disk again when another has been there since. In the game the area is at $1DB400 (free between big
    memory and the heap's stage), in the test build at $AF0000. `res_reu_at` answers 0 for it, so the
    compose reads such a costume's cels through `res_read`. Checked with a test build whose cache
    holds nothing (every chain spilled): 300 ticks equal. Heap: game 9,689 → 9,683, test build −6.
  - **The game would stop at tick 65,536.** Its tick count is 16 bits and the stop test (`tick ==
    stopAt`, 0 in the play build) matched when it wrapped. The stop is now only in the replay build.
  - **The test build counted ticks in 16 bits** (the replay's length, a piece's first and last tick, the
    harness's tick register): now 32 bits (`R_FRAMES_HI` at $02CB, the piece's bits 16–23 after its
    rotation). cc65 makes `u8 << 8` a signed int, so a piece's first tick over 32,767 had become
    negative; the first run's pieces from there never composed.
  - **The 16 MB build's REU layout:** the replay (512 KB, a playthrough's is 302 KB) and the trace (4 MB,
    a playthrough's is about 3.3 MB) moved from the 2 MB layout's places to $B00000 and $B80000; the
    VIC-II states keep $200000–$AEFFFF (9 MB, about 8,700 ticks a piece). The C64 clock's 12-hour hours
    are read right (p3.py `tod_secs`).
- **Speed in the late game:** a piece's composed ticks take 0.54–1.1 s of C64 time a tick in most
  pieces, but up to 3.5 s in Practice ticks 66,027–68,190 and Expert 65,943–68,104. The profile below
  found the cause.

**The late game profiled, and the REU cache cleared when full (2026-12-09).**
- **Profile** (`p3.py --sample --dense --sample-from T`, the engine alone, with counters at the stretch's
  start and end): early room 9 (ticks 4,407–4,699) 0.28 s a tick; late room 34 (49,015–49,299) 0.42 s;
  room 57 (49,922–50,199) 0.125 s.
  - In every stretch, copying banks into the window (`_ovl_load`) is 12–21% of the C64's time: about 50
    copies and 64 KB a tick, the interpreter's bank 4.5 times a tick. The test harness's own checks are
    another 15–18%.
  - Room 34: a script redraws objects every tick; `gfx_room_object` with its helpers is 17%.
  - **The cause of the late slowdown:** between ticks 49,299 and 49,922 (entering room 57) the C64 read
    1,899 sectors (482 KB) and missed the cache 820 times; in the 49,000 ticks before, 3,835 sectors in
    all. With the cache full, each resource the heap evicted came back from the disk through the
    one-chain spill area, two resources taking turns.
- **The change (`src/lib/res.c`):** a chain that does not fit clears the cache (`res_use_reu`), which starts
  again from its beginning; `res_flushes` counts the clears. The compose's remembered costume address
  (`crAt`) also keeps the count it was found at (`crFl`) and is used only while it is the same. The spill
  area stays for a chain bigger than the whole cache (none is). Heap: −1 (game 9,682, test build 11,842).
- **Tried, not kept:** keeping a quarter of the cache free of unpacked copies. It made the run before the
  first clear 7% slower (each heap reload unpacked again).
- **Measured, the whole Practice playthrough on the C64 (`full-check-practice`, C64 s):**

  | | the spill (before) | clear + the quarter kept | **clear** |
  |---|---|---|---|
  | engine alone, ticks 1–68,190 | 32,181 | 31,953 | **30,719 (−4.5%)** |
  | engine and compose, all pieces | 70,076 | 61,994 | **60,762 (−13.3%)** |
  | ticks 47,723–51,534, engine alone | 3,735 | 2,767 | **2,758 (−26%)** |
  | ticks 61,033–63,646, engine alone | 2,049 | 1,679 | **1,682 (−18%)** |

  Before the cache first fills the times are the same.
- **Checks:** all 16 pieces equal through tick 70,160 (traces and VIC-II states), and the Expert playthrough's 16 equal through tick 70,070 (composed pieces 55,908 s of C64 time; the run before was not kept to compare); no disk swap back to
  disk 1 after a clear; a test build with a 64 KB cache, cleared twice in 1,500 ticks, equal;
  `p4-host-check` and `game-disk-check` equal.
- **Next for speed:** bank copying (12–21%), and room 34's object redraws.

**The actors not drawn in a tick that does not compose (2026-12-10).**
- About half of the ticks do not compose (loomrt shows every second frame). In those the engine still
  drew every actor (`render_draw_actors`, `costume_draw`: each limb's cel), 8–10% of an engine-only tick
  and two bank copies (banks 59 and 58), though the compose's capture was already skipped there.
- Besides the picture, the drawing gives only each actor's top, bottom and strips, which only
  `getActorFromPos` reads: the opcode `actorFromPos`, which none of Loom's 983 scripts uses
  (`pseudoscript/`, decoded from every script). The trace does not hold them.
- **The change:** `processActors` (resident) draws only when `gfx_capSkip` (now exported from
  `src/gfx/compose.c`; `src/p3/gfxstub.c`'s is 0) is clear. The animation still runs every tick.
- **Measured:** `game-check` to 1500, 687.3 → **657.8 s (−4.3%)**, 0 pixels differ; `p4-host-check` equal
  through 7,100. Heap **−5 bytes** better (game 9,677, test build 11,837).
- **The object queue too (`src/engine/render.c` `render_handle_drawing`):** in such a tick that redraws
  nothing (no pan, no full redraw, the queue at most half full) the queue waits for the next tick, which
  draws it first, or drops it if it redraws the background (which would have covered it).
  `render_begin_actors` now comes before it in `scummLoop`, as it decides `gfx_capSkip`. A first version
  also put off a pan's redraw; every tick's picture compared (`fullhost.sh ... 1`) found one expert
  picture different (tick 50,687, room 34: objects drawn in turn while the camera pans, the queue
  drawn over a redraw that the next tick did not repeat; put off again, exactly, on 2026-12-22: 8b). Now: both playthroughs equal on every tick
  (70,160 and 70,071 pictures) and in their traces. Heap −1 more (game 9,676, test build 11,836).
- **Measured, the whole Practice playthrough on the C64 (C64 s), with the cache clearing before:**
  engine alone to tick 68,190 30,719 → **28,605 (−6.9%)**; engine and compose, all pieces 60,762 →
  **58,650 (−3.5%)**; ticks 38,929–43,532 engine alone 2,414 → 1,515 (−37%). Ticks 47,723–51,534 got
  slower (2,758 → 3,220): the resources are loaded at other times, so the cache clears at another place.
  All 16 pieces equal.
- **Tools for the bank copies:** `src/lib/ovl.s` with `-D OVL_WHY` (`make OVL_DEFS="-D OVL_WHY"`, test
  build only) logs each load's cause into the REU from $200000 (engine-only runs); the normal builds
  are unchanged. Loading only the part of a bank an entry needs was modelled at −7% of the bytes (about
  1% of the game): not done.

**The non-composing ticks timed by part, and small helpers copied into their callers' banks (2026-12-10).**
- **What a tick that does not compose still spends** (`-DCTIME`, the parts split by the tick's parity:
  `CT_FOLD` in `loop.c`, `cteO`/`cteLO` in `compose.c`, now only with `-DCTIME_PAR` as well: 1.3 KB of heap; game ticks 1–1500, C64 s, engine parts only):
  226.6 in the composing ticks, 182.6 in the others. Of the 182.6: scripts 86.6 (23.8 loading),
  `actors_animate` 25.7 (12.5 of it the costume's load, which the drawing does in a composing tick),
  `walkActors` 23.0, verbs 13.8, input, object states, mouse-over, sound and the sort ~29; actor drawing
  and the object queue 0. The only graphics left is the room's redraw (~13 s, plus 11 s loading); putting
  off a pan's redraw to the next composing tick would save at most ~1.5% and risks the picture showing a
  state too early (the case at expert tick 50,686): not done. So a non-composing tick is game logic.
- **Fusing opcode pairs: not done.** The second opcode's dispatch is ~120 cycles; even every opcode
  fused saves ~2.5 s of 658, and the interpreter's bank is full.
- **Where the C opcodes' bank copies go** (a model of `src/lib/ovl.s` on the PC's call sequence, with
  `vmcore.s`'s opcodes taken out and the game's banks: ~102 s of copying in ticks 1–1500, ~24 s caused by
  C opcodes): mostly small helpers in other banks, each call copying a bank in and the caller's back:
  `derefActor`/`derefActorSafe`/`isValidActor` (bank 27, every actor opcode), `oldDirToNewDir` (in the
  2.2 KB walk bank), `iabs` (in a 2.4 KB bank).
- **The change: `tools/ovl/ovlsplit.py` "copy" lines** (both `overlays.extra`): the function stays in
  its bank, and each other bank whose code calls it gets a copy (`_O_<module>_<name>_b<k>`, its
  read-only data with it; writable data is refused), which that bank calls directly. `ovlplan.py` skips
  those lines. 46 copies of those five, 36–91 bytes each, in the REU's banks.
- **Measured:** `game-check` to 1500, 658.0 → **653.8 s (−0.6%)** (the model said −4.1 s), 0 pixels
  differ, the VIC-II state equal. **Heap +35** (game 9,711): three stubs fewer.
- Not copied (the model: nothing or less than the bigger banks cost): `setResult`, `getResultPos`, the
  variable readers (`BYTE`/`WORD` are resident; `vm_read_var` is 374 bytes).
- **Two more opcodes in `vmcore.s`: `getActorWalkBox` ($7B, $FB) and `ifClassOfIs` ($1D, $9D).** The
  frequent cheap C opcodes (ticks 1–1500: 236 and 226 runs; the whole Practice run 10.7k and 19.8k),
  each a bank copy in, its helpers' banks and the interpreter's bank (2.8 KB) back.
  - Both odd: the dispatch's table is for the even opcodes, so the odd ones compare for these two
    first. `ifClassOfIs` is `getClass`'s rules (the remap of 29–32; classes 1–4, 8, 24 in `classData`,
    17–23 of an actor in `actorClass`, the others 0); an indexed variable, an actor, object or class out
    of range go to the C handler before anything is written. `G.opcode` holds each sub-opcode as C's
    loop has it, so the way to C now stores the opcode in it again. The offsets and class numbers are
    in `vm.c`'s `vmcore_offsets` check; `CALLSEQ_QUIET` leaves the two out of the PC's call sequence.
  - **Room in the full bank (no heap):** `#pragma codesize(push, 100)` (as `-O`, not `-Oi`'s inlining)
    for its C functions (−110 bytes), and `local_get`'s load of a local script not in the heap
    (`local_load`, 48 of 995 calls in ticks 1–1500) in the `rareops` bank (−233). Bank 72: 2,715 of
    2,816 bytes.
  - **Found by `game-check`:** a first version tested the class bit's zero flag after `ldy YS`, which set
    it from Y: the game went another way (tick 1500 after 224 s, the picture different).
  - **Measured:** `game-check` to 1500, 653.8 → **649.7 s (−0.6%)**, 0 pixels differ, VIC-II equal;
    `p4-check-par` (the C64 test build, the trace and VIC-II states) equal through 7,100. **Heap −5**
    (game 9,706).
  - **Both whole playthroughs (copies and handlers together):** `full-check-practice` and
    `full-check-expert` equal, 16 pieces each, through 70,160 and 70,070 (VIC-II states and trace).
    The pieces' C64 time summed: Practice 58,650.4 → **58,362.6 s (−0.5%)**, 0.836 → 0.832 s a tick,
    against `par-skips` from earlier today. Expert 55,907.8 → 52,855.4 s (−5.5%), but its `par-old`
    predates the actor skip, so most of that gain is the skip's. The game-wide gain is smaller than
    ticks 1–1500's (−1.3%); not measured why (perhaps fewer of the two opcodes and helper calls later).

**The compose profiled by part across the game (2026-12-10).**
- **How:** the test build with `-DCTIME -DGFX_MOTION` (the game's compose skip), four 300-tick stretches of
  the Practice playthrough (`p3.py --p4 --from`), each part's cycles at the stretch's start (`PEEK_AT=T`, new
  in `p3.py`: the counters once at tick T) and end. Its heap is 9,237 bytes once the parity split's arrays
  are left out (`-DCTIME_PAR`; with them 8,116, and every run past tick 2,050 failed for heap). C64 s:

  | Stretch | All | s a tick | Engine (marked) | Compose | The rest (harness, interrupts) |
  |---|---|---|---|---|---|
  | 1,561–1,860 (early, walking) | 167.3 | 0.558 | 96.4 (scripts 41.6) | 20.8 (12%) | 50.2 |
  | 28,309–28,608 | 142.7 | 0.476 | 54.8 (scripts 14.5) | 37.3 (26%) | 50.5 |
  | 49,015–49,314 (room 34) | 225.3 | 0.751 | 112.1 (scripts 38.8, the draw queue 38.8) | 63.8 (28%) | 49.4 |
  | 63,647–63,946 (late) | 369.7 | 1.232 | 150.9 (scripts 83.1, costume loads 15.9) | 169.0 (46%) | 49.8 |

  - **Earlier "the compose is half the game" was wrong:** that compared whole test-build runs with and
    without composing, which also differ by the actors' drawing in the engine, the room's redraws and
    the harness's per-frame checks (~0.17 s a tick here, which the game does not pay).
  - **The compose's biggest parts:** the actors' bands (`ab_setup` + `actor_band` in `actor_slices`,
    mark 49): 2.0, 4.3, 10.1, **34.0 s**, growing with the actors' size late; the text layout
    (`layout_text`, mark 32, once a compose: an insertion sort of up to 86 glyphs with `glyph_lt`, then
    the runs): 0, 5.5, **22.2 s in room 34** (0.44 s a compose), 9.0; late, `paint_band` 16.2,
    `bm_gather` 10.3, `text_prepare` 8.1, `sprites_end` 15.0, `compose_paint` 15.3.
  - **Not tried yet:** the actors' bands for an actor whose cels are the same but whose neighbours
    changed.
- **Done: the text layout kept (`compose.c` `layout_text`, `tl_same`, `tl_eq`; `BIG_TLAY`, 4 KB of big
  memory).** `textChg` already kept the paint lists when the text was the same, but the layout itself
  (`order`, `runs`, in the compose's scratch `W`) was made again whenever a row with text was composed.
  Now the last layout is kept with its inputs: the glyph list as stored, the rectangles, the pause's
  banner, the charset (`CS.curId`: the widths). Equal inputs: read back (`nruns`, `txLo`, `txHi` too).
  - **Why the inputs and not `textChg`:** the first version trusted `textChg`; the PC check stopped at
    Practice frame 3,618 (room 6): the game drops glyphs and draws the same ones again in other places
    of the list, no change for `textChg`, but `order` holds their places.
  - **The PC build** lays out again each time it reads back and aborts if it differs (its `Run` has
    padding: the fields are compared).
  - **Room in the bank:** the helpers left to the splitter were resident (heap −431); in the `layout` bank
    (both `overlays.extra`, `overlays-p4.plan`) it overflowed by 249, so `tl_eq` through `layout_text`
    are `#pragma codesize(push, 100)`; the header is on the C stack, `tlOk` in `LOWBSS` (now to $07FA).
    **Heap unchanged** (game 9,706, gametest 9,248, test build 11,866).
  - **Measured (the timed test build, C64 s for 300 ticks; the layout's own time):**

    | Stretch | Before | After |
    |---|---|---|
    | 28,309–28,608 | 142.7 (layout 5.5) | 137.7 (0.4), −3.5% |
    | 49,015–49,314 (room 34) | 225.3 (22.2) | **204.7 (1.4), −9.1%** |
    | 63,647–63,946 | 369.7 (9.0) | 362.0 (0.6), −2.1% |

    `game-check` to 1500: 649.7 → 650.1 s (little text early; the key's compare), 0 pixels differ, VIC-II
    equal.
  - **Both whole playthroughs on the C64 (2026-12-10):** all equal, 0 of 16 pieces failed in each
    (Practice 7,016 frames through 70,160; Expert 7,007 through 70,070). Summed C64 time, against the
    run before (`par-handlers`): **Practice 58,362.6 → 56,175.9 s (−3.7%)**, Expert 52,855.4 → 52,784.9 s
    (−0.1%). Why Expert gains so little is not measured yet.
- **The scripts' time sampled by script and opcode (2026-12-10).** `p3.py --sample --dense` with
  `SAMPLE_SCRIPT=1` (new: each sample also has `cur:number:where:opcode`, the slot running, from `_G`),
  the normal test build, the three Practice stretches:
  - **Late (63,647–63,946): 13.4% of all the C64 time is local scripts loaded again** (`local_load`,
    bank 74, then `res_get_part`: the room's locals read from the REU chain, unpacked, CRC-checked;
    1,099 of 8,200 samples; 60% of the samples with a script running). Local scripts 201, 202, 223
    mostly, each resumed while not in the heap: evicted between ticks (the heap is full late; costumes
    load again there too). The CRC alone is ~8% of the stretch.
  - Earlier no reloads: at 28,309 scripts are 10% of the samples (bank copies, `findObject`,
    `getClass`), in room 34 14% (global 6's `findObject` and local 204's `drawObject`, its `mul8x8`).
- **Done: local scripts' unpacked copies in the REU (`res.c` `res_get_part`).** As `res_load`'s whole
  resources: the first load (CRC checked) leaves a copy at `reuNext`, its place in a table by room and
  number (200-255) at $4000 of the cache's first bank (35 KB, unused before; cleared with the cache).
  A local script evicted and wanted again is one REU fetch. `res_get_part` moved to `rareops` (bank
  74, with `local_load`, its only caller): `res`'s bank 65 overflowed by 320. Heap +5 (game 9,711,
  gametest 9,253, test build 11,871).
  - **Measured, late stretch 63,647–63,946:** the test build 654.5 → **588.3 s (−10.1%)**; the timed
    build 362.0 → 336.3 s (−7.1%), its scripts 83.1 → 57.1 s. Room 34 (no reloads there) 204.7, the
    same. The trace equal in each.
- **Done: the heap's eviction resists the tick's cycle (`resheap.c` `rh_alloc`, `rh_frame`).**
  - **What filled it:** the PC build with `-DRH_TRACE` (each allocation and eviction) on the whole
    Practice replay, `P3_HEAP` as the C64's. Late (63,647–63,946, heap 11,871) 3,207 loads and 3,198
    evictions in 300 ticks, 3 MB: costumes 52, 130, 1 (1.7–1.9 KB) each ~480 times, local scripts
    201, 202, 223, small costumes. Each tick uses the same blocks in turn, a little more than the heap
    holds, so the least recently used is always the next one wanted: every use missed. More heap did
    not help steadily (12,900 worse than 9,711 late; 17,400 worse than 14,400).
  - **Now:** the least recently used of the blocks not used since the tick began (`rh_frame`, set in
    `loop.c` `loop_begin`, zero page); when all were used this tick, the most recently used (the engine
    holds no pointer to an unkept block across an allocation: the AddressSanitizer build checks it).
    Evicting the largest instead was worse (13,682 loads at 11,871).
  - **A room's logic** is kept from its load on and is placed at the top. With the new order the last
    room's logic (unkept, not yet evicted) could still be at the top, so the new one landed below it and
    later split the heap: costume 1 found no room at frame 4,373 (heap 9,711). Now before a room's logic
    is placed the others not kept are freed (in the REU anyway) and the heap compacted.
  - **Whole playthroughs on the PC, loads (Practice / Expert):**

    | Heap | Before | After |
    |---|---|---|
    | 9,711 (game) | 51,578 / 55,309 | **30,364 / 31,711** |
    | 11,871 (test build) | 35,888 / 28,603 | **2,651 / 2,359** |

    At every heap from 8,500 to 13,000 fewer loads, and steadily fewer with more heap now (9,500: 33.7k,
    10,000: 20.4k, 10,500: 9.7k, 11,000: 4.8k, Practice). Before, 8,500, 9,000, 9,250 and 10,000 found
    no room for a resource somewhere; now none.
  - Equal: both playthroughs' traces under AddressSanitizer at 9,711 and 11,871. Heap unchanged
    (`rh_frame`'s line is in `loop_begin`, banked; in `scummLoop`, resident, it cost 16 bytes).
  - **Measured on the C64, late stretch 63,647–63,946 (after the local scripts' copies):** the test
    build (heap 11,871) 588.3 → **370.5 s (−37%)**; the timed build (heap 9,242, near the game's)
    336.3 → **310.0 s (−7.8%)**: scripts 57.1 → 45.9, `animate` 20.2 → 14.1, costume loads 15.9 → 5.3
    s. Both changes there: 654.5 → 370.5 s and 362.0 → 310.0 s (−14.4%). Room 34 (no thrash) 204.7 →
    205.7 s. The trace equal in each.
  - **Both whole playthroughs on the C64 (2026-12-11, `full/prg-heap/p4.prg`: the local scripts'
    copies and this policy, before `IDX_REU`):** all equal, 0 of 16 pieces failed in each (Practice
    7,016 frames through 70,160; Expert 7,007 through 70,070). Summed C64 time (each piece's first
    `composed:`), against `par-tlay`: **Practice 56,175.9 → 53,652.1 s (−4.5%), Expert 52,784.9 →
    50,971.6 s (−3.4%).** Wall time 72 and 58 minutes at 16 jobs.
- **What more heap is worth now (2026-12-11).** The test build with `-DHEAP_CAP=N` (`src/p3/main.c`,
  a measurement: the heap used as if it were N bytes), Practice, C64 s for 300 ticks, the trace equal
  in each. The stretches: the heaviest reloads in the PC's heap trace at 9,711 (room 9, room 34's visit
  at 36,951) and the late one:

  | Heap | Room 9, 3,301–3,600 | Room 34, 36,951–37,250 | Late, 63,647–63,946 |
  |---|---|---|---|
  | 9,711 (the game's) | 341.5 | 325.2 | 382.6 |
  | 10,500 | 303.4 (−11%) | 240.2 (−26%) | 373.4 (−2%) |
  | 11,000 | 264.8 (−22%) | 231.3 (−29%) | 373.2 (−2%) |
  | 11,871 | 247.1 (−28%) | 230.4 (−29%) | 370.5 (−3%) |

  The game's heap is where it costs most: ~1.3 KB more (11,000) takes most of the gain in the rooms that
  reload; the late stretch at 9,711 hardly reloads any more (the eviction change).
- **Done: the resource index in the REU (`res.c` `IDX_REU`, 2026-12-11): heap +1,486.** The search for
  resident RAM (the game's map by module): `G` 9,811 bytes (its arrays already cut to Loom's use),
  `compose_W` 6.6 KB (a union of the compose's phases, free only between composes, while the heap must
  stay), main's `IDX` 1,600 bytes, the SID player 1.9 KB and the bank stubs 2.2 KB (resident by need),
  the arena 768 (Loom uses 549), `reu_compare` (only the test harness calls it).
  - The index is read only when a resource is not in the heap, so it went to the REU first: at $CC00
    of the cache's first bank (after `PART_TABLE`), `res_mount` stashing each sector there; RAM keeps
    the header and type table (`IDX_MAX` 40). An entry is a number (`ent0` 2 + 2 x its place, never
    read through: `spillE == e` still compares entries); `EB(e)` fetches its two bytes (seven places).
    Only the builds with an REU (`$(OBJ)/p3/cc/res.s`: p3, p4, game); the browser keeps it in RAM.
  - **Heap: game 9,711 → 11,197, gametest 9,253 → 10,739, test build 11,871 → 13,357.**
  - (`make ../build/loom64/p3.prg` fails to link, a duplicate `_executeScript`: not this change.)
  - **Checks:** `p4-host-check` 7,100 and `full-host-check` (both playthroughs) equal with the PC's
    check on. `game-check` 1500 equal (0 pixels, the VIC-II state), 655.0 s of C64 (650.1 before:
    the first 1,500 ticks are not short of heap, and a load now fetches its entry from the REU). The
    three stretches 0 problems, the late one with its disk 2 swap (the index re-read into the REU).
  - (`game-check` at its default 300 ticks differs by 152 pixels, rows 20–24 and 55–69: the same
    with and without this change, a gametest disk built without `IDX_REU`; the checks use 1500.)
  - **Speed** (the test build capped at the game's heap, C64 s per 300 ticks; as the 11,000 cap):

    | Stretch | Heap 9,711 | Heap 11,197 |
    |---|---|---|
    | Room 9 (3301) | 341.5 | 265.5 (−22%) |
    | Room 34 (36951) | 325.2 | 233.8 (−28%) |
    | Late (63647) | 382.6 | 377.2 (−1%) |

  - **Both whole playthroughs on the C64 (2026-12-12, `full/prg-idx/p4.prg`, the test build at
    13,357):** all equal, 0 of 16 pieces failed in each. Against `par-heap` (the same without
    `IDX_REU`, heap 11,871): **Practice 53,652.1 → 54,087.2 s (+0.8%), Expert 50,971.6 → 51,389.8 s
    (+0.8%)**, every piece +0.2 to +1.9%. The test build was not short of heap at 11,871 (2.7k loads a
    playthrough on the PC), so this shows the index's cost alone: about 5 ms a tick. Not the overlay
    banks (room 9's stretch: 247.0 → 248.6 s, `_ovl_loads` not more). The same cost is in the capped
    stretches (11,197 with the index against 11,000 without: +0.3%, +1.1%, +1.1%). For the game (9,711
    → 11,197) the heap's gain is far larger. Where the 5 ms goes is not measured yet (a guess:
    `res_need`'s four 2-byte REU fetches).
  - **Fixed (2026-12-12): the entry fetched once.** `res_need` for a resource on the disk in the drive
    fetched the same entry five times (`res_where`: `lookup` and `EB` twice; then `lookup` again, and
    `res_entry`'s `lookup` and `EB`). Now `lookup` leaves the entry's bytes in `eb` and its callers read
    them there (`LAST(e)`, `e` itself without `IDX_REU`); `res_need` calls `lookup` once, and a resource
    on the disk in the drive returns its entry at once (`res_insert` of that disk did nothing, and
    `res_entry` gave the same entry). The new `where` is in the `resget` bank (resident it cost 88
    bytes). **Heap unchanged** (11,197 / 10,739 / 13,357). The stretches at the test build's full heap
    (C64 s per 300 ticks, 0 problems):

    | Stretch | Before `IDX_REU` (11,871) | `IDX_REU` (13,357) | Fixed (13,357) |
    |---|---|---|---|
    | Room 9 (3301) | 247.0 | 248.6 | **246.1** |
    | Room 34 (36951) | 230.4 | 235.3 | **231.1** |
    | Late (63647) | 370.4 | 376.9 | **370.2** |

    (Two of the nine runs, different builds, stuck at frame 158 of the warp before their stretch; both
    passed when run again.) `game-check` 1500 equal (0 pixels, the VIC-II state): **648.3 s** of C64
    (655.0 with the unfixed index, 650.1 before it).
  - **Both whole playthroughs on the C64 with the fix (2026-12-12, `full/prg-fix/p4.prg`):** all
    equal, 0 of 16 pieces failed in each. Summed C64 time: **Practice 53,688.1 s, Expert 51,002.1 s**
    (unfixed `par-idx` 54,087.2 / 51,389.8; before `IDX_REU`, `par-heap`, 53,652.1 / 50,971.6). With
    the fix the index costs +0.07% / +0.06% at the test build's heap, where the extra 1,486 bytes win
    nothing; the game's gain is in the capped stretches above.
- **The late stretch profiled again (2026-12-12),** after the local scripts' copies, the heap policy and
  `IDX_REU`: the timed build (`-DCTIME -DGFX_MOTION`, heap 10,728, near the game's 11,197), C64 s for
  300 ticks:

  | Part | Late 63,647 (was, 2026-12-10) | Room 34, 49,015 |
  |---|---|---|
  | All | **292.7** (369.7), 0.976 s a tick | 206.2, 0.687 s a tick |
  | Engine | 86.0 (150.9): scripts 44.7, walk 6.4, verbs 6.3, animate 5.8 | 114.6: scripts 38.8, draw queue 38.8 |
  | Compose | **159.5 (54%)**, 68 varied composes, 2.35 s each | 42.5 (21%), 50 composes, 0.85 s each |
  | The rest (harness, interrupts) | 47.2 | 49.1 |

  - **The late compose by phase:** sprites 58.2 (`actor_band`, the cels drawn into a slice, 33.7;
    `ab_setup` 6.6; slices made 4.6), bitmap 60.4 (`paint_band` 16.2, `bm_gather` 10.3, `text_prepare`
    8.6, `cc_find` 6.6, row fetch 4.2, `cell_encode` 4.0), the paint phase 15.3, sprites' end 15.0, mux
    8.8.
  - So late, the time is no longer the heap's: it is the compose (big actors' slices, and the text's
    painting), and the scripts. `actor_band` is still cc65 C (`compose.c`).
  - **`actor_band` by part (2026-12-13; timed-build marks `ABE`, kept: none in the other builds),** late
    stretch: a cel's first slice, the whole cel walked 12.0 s; a slice's columns resumed (`big_get`,
    `cel_cols`, `big_put`) 7.8; `ab_setup` 6.6; the cels' reads (and the cels skipped) 5.7.
  - **Tried, not kept: the whole cel's walk in assembly** (`cel_whole` in `cwalk.s`, the columns in one
    call as `cel_cols`; heap +2). Equal, but no faster: 246.1 → 246.3, 231.1 → 231.4, 370.2 → 370.6 s
    (room 9, room 34, late). The C loop around the walks costs nothing that shows: the time is in
    `cel_walk` itself. Reverted (the tried files: the session's scratchpad `ab/tried/`).
    (`ovlsplit.py` sees a `jsr` as a call only after a named label or none: after `:` it took
    `cel_walk`'s stub, resident, −5 bytes of heap.)
- **Finer marks (2026-12-13, timed build only, `TCE` in `compose.c`), late stretch:**
  - `ab_setup` 4.5 s in all: the slice's clear 1.9, the colours 1.0, the rows' places 1.6. Skipping
    the colours or the rows when they repeat needs a byte or two to remember them for at most ~2 s:
    not done (RAM over small gains).
  - `paint_band` 16.2 s: from the bitmap pass's mark to past the rectangles 11.8 s, the glyphs 4.1.
    `text_prepare` 8.6: `marks_resolve` 5.0 (as `bm: text_prepare`), `layout_text` 3.4.
  - The compose's phase 8 (15.3 s) is `compose_paint`: the sprites dropped, painted into the bitmap;
    not text.
- **Done: a rectangle over the whole band skips the clear (`paint_band`).** Counted on the PC (the
  late stretch): every band painted there has one (9-11 rectangles a band, the screen's). The last
  rectangle over all 8 lines and 160 pixels paints over the clear and every rectangle before it: they
  are skipped, the band the same. Heap unchanged. Equal: `p4-host-check`, both playthroughs on the PC
  (trace, VIC-II states every 10th tick), the three stretches on the C64. **Small: 246.1 → 245.9,
  231.1 → 230.8, 370.2 → 369.4 s.** The 11.8 s was mostly not the clear: the mark before it is in
  `compose_bitmap` (bank 64), `paint_band` is in bank 62, a bank copy there and back each text row.
- **The scripts sampled again (2026-12-13, late stretch, the normal test build):** 13% of the samples
  (~46 s). The interpreter's loop and most opcodes are assembly already (`vmcore.s`). Of the scripts'
  samples: bank copies (`_ovl_load`) 36%, vararg opcodes (`G.opcode` 0xFF, their lists' end: the
  verbs' set-up and the like) 29%, global script 31 26% of them; then spread (`setOwnerOf`, actors,
  32-bit multiplies 3%, big memory reads 2%). No single handler worth assembly.
- **The late stretch's bank loads (2026-12-13, `PEEK_AT` of `_ovl_count`, the test build):** 26,165
  in 300 ticks (87 a tick; ~1.9 KB each, so ~50 MB, roughly 50 s of the 369). Most: 72 (the
  interpreter, 1,675), 50 (`actor_slices`, `ab_setup`, 1,509), 52 (`actor_band` and `cwalk.s`, 1,503),
  56 (`gfx_compose`, key, 1,417), 9 (1,226), 81 (`main_run`, 1,202), 61 (picture cache, 1,075), 36
  (variables, `findObject`, 1,026). Banks 62 and 64 (`paint_band`, `compose_bitmap`) are not among
  the first 16 (under 441): the text's 11.8 s is not their copies either.
  - 50 and 52 go back and forth once a slice (`actor_slices` calls `actor_band`): ~3,000 loads, ~6 MB.
    They do not fit one bank (1,647 + 2,316 bytes); 52 has 500 bytes free, `actor_slices` is 896.
  - The same count in the other stretches (300 ticks each): room 9 (3,301) 15,464 loads, banks 50
    and 52 526 + 484; room 34 (36,951) 14,026, 1,360 + 1,236; late 26,165, 1,509 + 1,503. A round
    trip copies ~4 KB: about 2.0 s (0.8%), 5.2 s (2.3%) and 6.1 s (1.6%). To end it, a slice's whole
    path must fit one bank: `actor_band` 1,456 + the walkers and `cel_mask` ~860 + the slices' loop
    ~850 + `ab_setup` 596, ~3,760 bytes for 2,816: only with `actor_band` (and more) in assembly.
    Not done: ~1 KB of assembly for at most 2.3%.

### 7. Test and benchmark coverage (built up through steps 1–6, finished here)

**Tests**, as `make` targets with a short version for every change and a long one for milestones:
- **PC:** p4-host-check, P4_FULL, p3-host-check, resumed runs. These are the quick gate.
- **C64 correctness:**
  - the 300-tick and 1500-tick pieces;
  - the stretches at fixed ticks;
  - the whole-game pieces (long);
  - the joystick test, the disk-swap test and the save/load test.
- **Hardware paths:** the loader check (every resource on every disk, wrong and empty disks refused).

**Benchmarks**, as one `make bench64` that writes a dated table:
- C64 time per tick on fixed stretches covering the kinds of play: walking, a cutscene, a crowd scene,
  pointing at objects, spinning a draft, and a room change with loading;
- for each: the mean, and the share of ticks slower than 0.2 s (the playability target);
- the engine alone and the compose apart, bank loads a tick, free heap, the loader's bytes a second.

A change is kept only when the tests pass and the table shows no regression.

### 8. Speed to 5 ticks a second

**Done so far (2026-12-07): the compose skipped when nothing changed.**
- **The rule:** a compose is skipped when nothing it reads has changed since the last one, so it
  would show the same picture (`compose.c` `compose_same`). It compares:
  - the change marks (room-window rows, verb rows, text, everything);
  - the frame layout and palette, the camera, the cursor and the mouse, and the mask generation;
  - the tick's actors and their cels, which are re-recorded each tick. The last compose's copy is in
    big memory (`BIG_LAST`, 2 KB), and the new key is built in the compose's scratch W.
- **Cost:** 18 bytes of heap. The new functions are in banks 44, 19 and textprep.
- **Checked:**
  - `p4-host-check` is equal at all 7,100 ticks, with the PC build skipping for real.
  - The four C64 stretches are equal; `game-check` is equal at 1500.
- **Skips:** on the PC, 530 of 3,550 composes are skipped. The rest are blocked by:

  | Reason | Composes |
  |---|---|
  | the mouse moved | 1,854 |
  | the cursor's picture or colour changed | 511 |
  | the actors changed | 321 |
  | room rows were redrawn | 239 |
  | the text changed | 164 |

- **C64 time:**

  | Ticks | before | after |
  |---|---|---|
  | 1561–1620 | 118 s | 118 s |
  | 2916–2975 | 82 s | 83 s |
  | 3892–3951 | 107 s | 108 s |
  | 6421–6480 | 63 s | **46 s** |

  The check itself costs under 2% where nothing is skipped.
- **Tried and reverted (2026-12-07): the play build skipping composes when only the cursor moved.**
  The user found the result bad; the mouse's place is part of the key again.

**The engine profiled again (2026-12-07; the engine alone, sampled, ticks 1–7100: 0.525 s a tick):**
- **Where the time goes:**
  - Code-bank loads (`_ovl_load`) are the largest single cost, at 11.6% of the samples.
  - The cc65 stack helpers (pushax, ldaxysp and others) total about 20%.
  - Then the resident-heap search (`rh_find`), REU compares, `mul8x8` and the divide helpers.
  - The busiest banks while sampled: runAllScripts' (bank 40, 24%), the interpreter's (36, 20%),
    the costume/actor drawing (63, 16%), and the per-tick main loop (75, 16%).
- **The simple opcodes:** they ran in C in their own banks (36, 39, 43 and 16), so each needed about
  two bank loads. Those four banks were loaded 233,000 times in 7,100 ticks.
- **Opcode mix (the PC build, the same replay):** 74,301 opcodes, about 10 a tick:

  | Opcode | Share |
  |---|---|
  | breakHere | 21% |
  | equalZero | 10% |
  | isLess | 9% |
  | increment | 9% |
  | wait | 9% |
  | move | 8% |
  | isSoundRunning | 5% |
  | notEqualZero | 4% |
  | jumpRelative | 3% |
  | the other comparisons and decrement | most of the rest |

**The interpreter's loop and its 20 hottest opcodes in assembly (2026-12-07; `src/engine/vmcore.s`).**
- **What it does:**
  - It runs `executeScript` (C64 builds only; the PC build keeps vm.c's C loop).
  - It runs breakHere, jumpRelative, equalZero, notEqualZero, the six comparisons, move,
    increment and decrement in assembly, about 77% of the opcodes Loom runs. All other opcodes go
    to the C table.
- **The fallback rule:** a handler reads until it knows it can finish. Anything unusual sends the
  opcode to its C handler with nothing written yet, so C does all of it, its errors too. "Unusual"
  is an indexed variable, a 32-bit timer, a number out of range, a local without a script, a
  result outside 16 bits, or the script's end.
- **Where it lives:** in bank 36, executeOpcode's bank, so it costs no resident RAM: the game's
  heap is still 11,641. The dispatch table is indexed by opcode / 2, since all handled opcodes are
  even. Bank 36 is 1,087 bytes (it was 112).
- **The struct offsets** are checked at compile time in vm.c (`vmcore_offsets`).
- **Checked:** equal on the four C64 stretches; `p4-host-check` through 7,100; `game-check` at 300.
- **Gain: about 3% of the engine.**
  - The engine before 6421 went from 3,458 to 3,356 s; before 2916 from 1,723 to 1,676 s.
  - Bank loads fell from 541,511 to 401,321.
  - The gain is small because bank 36 is now larger and is still loaded 43,553 times: whenever a
    script resumes and whenever a C-handled opcode returns. Loading the bank, not the interpreter,
    was the main cost.
- **More opcodes, then one bank for the scheduler and the interpreter (2026-12-07):**
  - **wait:** the message and actor-walk cases in assembly; camera and sentence still go to C. In
    the replay those two were 6,868 of 6,927 waits.
  - **isScriptRunning:** fully in assembly.
  - **isSoundRunning:** decodes its operands in assembly. Its answer still comes from C
    (`sound_is_running`, which feeds the sound and replay hooks), so it runs only when the result
    variable is a plain one, checked before the call: nothing may go to C's handler after it.
  - Together about 93% of the opcodes Loom runs.
  - **One bank:** runAllScripts and its helpers (getScriptBaseAddress, local_get,
    resetScriptPointer) are moved from bank 40 into the interpreter's bank 36 (hand edit of
    `overlays-p4.plan`). Each script resume then needs no bank load. Bank 36 is 2,266 bytes.
  - **Engine time before the stretch (C64 s), and bank loads in the run to 6480:**

    | | before 1561 | before 2916 | before 6421 | bank loads |
    |---|---|---|---|---|
    | C interpreter | 906 | 1,723 | 3,458 | 541,511 |
    | 13 opcodes in assembly | 877 | 1,678 | 3,362 | 401,321 |
    | smaller dispatch table | — | 1,676 | 3,356 | 401,321 |
    | + wait, isScriptRunning, isSoundRunning | 863 | 1,656 | 3,320 | 348,611 |
    | + runAllScripts in the same bank | **854** | **1,644** | **3,290** | 307,213 |

    That is −4.9% of the engine.
  - **Checked:** equal on the C64 stretches 1561, 2916 and 6421; `p4-host-check` through 7,100;
    `game-check` at 1500. The game's heap is 11,646.
- **cc65's stack helpers in the per-tick paths (2026-12-07/08).**
  - **Better attribution:** the sampler (`p3.py --sample`) now records 16 bytes of the 6502 stack,
    and `samples.py` walks them to the first C caller. Each C function is shown with the runtime
    helpers it called. A few "callers" are data labels (stray stack bytes): `_heap_start`,
    `_compose_W`, `_gfx_actor`, `_bHx`.
  - The test build's per-tick trace (p3 main `frame_end`, `next_diff`, `reu_compare`, about 10%) is
    not in the game, so it was left alone.
  - **Changes, each giving exactly the same results:**
    - Divisions by 8 or 2 of signed ints became shifts that round as C divides (`DIV8`, checked
      for all 65,536 values): `markDirty`, `vcells_clear`, `gfx_actor_end`.
    - `vcells_clear` returns at once when no verb cell is set (`vused` counts them); before, each
      clear walked every cell and divided in its loop tests.
    - `actors_sort` sorts on 16-bit keys whenever every key fits, which is always in Loom (32 bits
      otherwise), with the same swaps.
    - `updateObjectStates` has `getState` inlined (the same range check and error).
    - `gfx_actors_done` looks the costume up once per actor, at the place its first cel would have.
    - Parameters and locals became statics (cc65 reaches them without its stack helpers):
      `increaseAnim` (its costume and actor in statics), `gfx_actor_cel` (one pointer argument),
      `gfx_actor_end`, `markDirty`, `dc_cel_info`, `costume_limbs`, `gfx_actors_done`,
      `updateObjectStates`.
    - `dc_in` takes its place in a static, with one argument in registers. (Inlining it overflowed
      bank 62.)
  - **Cost:** 67 bytes of heap for the statics; the game's heap is 11,579.
  - **Engine time before the stretch (C64 s):**

    | | before 1561 | before 2916 | before 6421 |
    |---|---|---|---|
    | the interpreter work above | 854 | 1,644 | 3,290 |
    | divisions, sort, getState, costume once | 798 | 1,493 | 3,093 |
    | + increaseAnim and gfx_actor_cel statics | 776 | 1,434 | 2,908 |
    | + vcells_clear, dc_in, the other statics | 746 | 1,369 | 2,779 |
    | + actor begin/end, costume load/draw, glyph clear, room background | **734** | **1,341** | **2,723** |

    That is −15.5% (−19.6% with the interpreter work). The engine alone over the whole replay was
    0.441 s a tick at the second step (0.525 before any of this).
  - **The ticks that draw the picture also gained:** 1561–1620 went from 116 to 105 s,
    2916–2975 from 81 to 73 s.
  - **Checked:** equal on the stretches 1561, 2916 and 6421; `p4-host-check` and `p3-host-check`
    through 7,100; `game-check` at 1500.
  - **Last step (2026-12-08):**
    - `gfx_actor_begin` reads `gfx_actor` itself (no four arguments); `gfx_actor_end` uses its
      actor pointer.
    - `glyphs_clear` takes only the layer; its callers set the rectangle statics.
    - `costume_load` takes its costume through a static; its locals and `costume_draw`'s are statics.
    - `gfx_room_background`: its locals are statics and the room size `/ 8` is a shift.
    - Engine before 6421: −2.0% (2,779 → 2,723 s), for 43 bytes of heap (game 11,536). The
      room-background statics are most of those bytes and that code runs only at a room change: it
      can be put back if RAM gets tight.
    - Checked as above: all equal.
- **Overlay bank loads (2026-12-08).**
  - **Where the time goes:** `ovl_load` was 12.5% of the engine profile. Nearly all of it is the REU
    copying banks into the window, at about a byte a cycle: through tick 6480, 309,539 loads and
    336 MB, about 52 KB and 53 ms a tick. The copy can't be faster, so the only gain is fewer bytes.
  - **The plan, searched again (`make ovlplan-p4`):**
    - The PC's call sequence runs every opcode through C, but the C64 does most of them in
      `vmcore.s`. So the recording leaves those out: `-DCALLSEQ_QUIET` in `vm.c`, and
      `callseq_quiet` in `tools/ovl/callseq.c`, which still records `sound_is_running`, called from
      the assembly too.
    - The search refuses extras pinned by bank number, so those banks got names
      (`slices`, `ccompose`, `csplits`, `cbitmap`) with their plan functions, and the same contents.
    - Result: 322.7 MB copied; the engine before 6421 went from 2,723 to 2,705 s (−0.7%).
  - **The interpreter's bank, named `interp` in both extras:**
    - The tools to see why it is loaded: `tools/ovl/whyload.py`, a model of `src/lib/ovl.s`
      over the PC call sequence. It counts which call or return loads a bank, and matches the C64's
      count to 3%.
    - Of its ~25,000 loads, 7,100 are the tick's `runAllScripts` call, 4,000 the returns from
      `sound_is_running`, and the rest mostly returns from the C opcode handlers.
    - Moved `sound_is_running` and `inQueue` (43 bytes) into it: 314.2 MB copied, and 2,695 s
      before 6421 (−0.4%).
    - Other moves, weighed with the model (`tools/ovl/ovlcost.py`) before building, don't pay off. Each C
      opcode's handler and helpers are in several banks, so the interpreter's bank is copied back
      either way, and a bigger bank costs on every one of its loads:
      `getRandomNr` +0.6%, `runScriptNested` +0.1%, `findObject` +0.5%. `local_get` resident:
      −0.9% for 288 bytes of heap, not taken.
  - **The game's tick loop (`src/game/main.c` `ticks`):**
    - `run` is split: the setup stays in the harness bank; the loop (`ticks`, `input`, `after`,
      `key_take` and the replay's input) is in a small bank of its own, `tickloop`.
    - Replay build: `R_BUSY` ($02E8) counts the time the ticks worked, not counting the wait, and
      `game-check` prints it as C64 time. Since 2026-12-09 it counts CIA 2's cycles (in 64s). Before
      that it counted frames per part of a tick as a byte, so a part over 255 frames (a long compose)
      lost 256 of them: the earlier game times below are too low, by an amount that depends on the
      change.
    - Ticks 1–1500, C64 time:

      | Variant | Time | Heap |
      |---|---|---|
      | in the harness bank, as before | 1,150.5 s | |
      | in its own small bank (kept) | 1,148.4 s (−0.2%) | 1 byte |
      | slim and resident, a driver | 1,146.5 s (−0.35%) | 117 bytes |
      | all resident, a driver | 1,140.2 s (−0.9%) | 322 bytes |

    - The test build's harness bank (p4's `main_run`, 10% of the bytes) is reloaded after its own
      trace calls, which the game doesn't make: that is why the game gains far less.
  - **Engine time before the stretch (C64 s), p4:**

    | | before 1561 | before 2916 | before 6421 |
    |---|---|---|---|
    | before this work | 734 | 1,341 | 2,723 |
    | new plan | | 1,331 | 2,705 |
    | + `sound_is_running` in the interpreter's bank | **723** | **1,325** | **2,695** |

  - **Checked:** equal on the stretches 1561, 2916 and 6421; `p4-host-check` through 7,100;
    `game-check` at 1500 (0 pixels differ). Heap: game 11,535, p4 11,834.
- **Actor pictures built offline? Measured (2026-12-08).**
  - **The tools:** the PC build writes each compose's actor pictures to `PCLOG` (how each was had, its
    size, whether it depends on its place, its key; the colour pair; the sprites packed), and
    `tools/p4/pclog.py LOG [FIRST LAST]` sums it. The C64 code is unchanged.
  - **The whole replay (PC, 7,100 ticks):**
    - 11,502 actor pictures: 4,787 as the last compose's, 3,011 from the cache, 4,704 made. Of
      the made ones, 2,403 don't depend on their place, so a key names them offline.
    - The pictures that don't depend on their place: 458 different ones. Packed as sprites for one
      colour pair they take 115 KB; for the colour pairs seen (757 combinations over 34 pairs), 161 KB.
      As pixels, 282 KB.
    - 18,362 sprites packed; 10,202 of them for pictures from the cache. The cache keeps pixels,
      not packed sprites, so a hit is packed again.
  - **The walking stretch 2916–2975 on the C64 (sampled, real speed, 1.21 s a tick):**
    - Under `compose_sprites`: 36% of all the time. Picture cache and making 15% (`pc_make`), packing
      10.7% (`actor_sprites`, about 24 ms a sprite), keys and copies the rest.
    - Making a picture there costs about 1 ms a pixel byte (bank 52: 7.8 s for 16 pictures), four
      times the 0.25 ms of the older notes.
    - Elsewhere in the stretch: the multiplexer 9.7%, the bitmap 9.1%, costume drawing 7.5%,
      overlay loads 9.7% (self).
  - **What it means:**
    - Packed sprites kept with the cached pictures (per colour pair) would save most of the
      packing: no disk space, exact.
    - A catalog from disk would also save the first making of the 2,403 placeless pictures, at
      0.25–1 ms a byte, about 170–700 s over the replay. It costs 115–161 KB of disk, and it is
      only as complete as the playthroughs it was built from. A picture not in it is made at run
      time.
    - Together that is about 10–25% of the C64 time, more in walking scenes. It is not the 5–10× the
      game needs.
  - **Done: packed sprites kept with the cached pictures (2026-12-08).**
    - A cache entry keeps its pictures' packed sprite records and the colour pair they are packed for
      (one byte at the end of its key slot). On a hit with the same pair, `actor_sprites` reuses them
      as it does for an actor unchanged since the last compose. After packing, `pc_back` (bank
      `apslices`) gives the records back to the entry, unless a later actor in the same compose
      replaced it.
    - PC, the whole replay: sprites packed 18,362 → 8,747; equal through 7,100.
    - C64: ticks 2916–2975 72 → 70 s (−3%); 6421–6480 44 → 44 s; game ticks 1–1500 1,163.7 →
      1,159.0 s (−0.4%). All equal. Heap −34 bytes (game 9,486).
    - Smaller than the packing share suggested: reused records still cost their fetch from big memory,
      the cover check and the copy to sprite memory (`actor_sprites` 10.7% → 7.4% of the walking
      stretch, `spx_pack` 2.7% → 1.2%).
  - **Seen on the way:** a run resumed at 2916 shows a different second shared colour (`mc2` 3, not
    8) in frames 2920–2960 against loomrt, while p3.py's own check says equal. It is probably
    `mc_choose`'s "keep the last pair" state, which a resume doesn't restore. Not checked yet.
- **Where the engine's time goes, and the first fixes (2026-12-08).**
  - **Profile, the engine alone, ticks 1–1560 (sampled):** overlay loads 12%, `fl_read` 4.6%,
    `loop_rng_step` 4.1% (nearly all cc65's 32-bit shift helpers), room set-up under bank 20 15.9%
    (of that, `big_load`'s CRC 10.4%: the 512-byte table rebuilt at each room, then the bytes),
    `gfx_room_object` 3.2% (32-bit multiplies), `rh_find` 3.0%, `unlz` 2.2%, `costume_limbs` 2.4%.
  - **Done, all exact (the PC build keeps the C, so `p4-host-check` tests each against it):**
    - `src/engine/rng.s`: the xorshift's steps in assembly, the shifts as byte moves (about 250
      cycles a step, not 3,400). The dissolve runs its 1,439 steps in one call. Bank `rng`.
    - `big_load`'s CRC table is made once and kept in big memory (`BIG_CRCT`), not rebuilt at each
      room (the replay loads 30 rooms).
    - `gfx_room_object` steps its cells' addresses, without 32-bit multiplies.
    - `gfx_room_background`'s cell reordering (each column's bytes into rows) in inline assembly.
  - **Results (C64 s, p4):** the engine before 1561 723 → 716 (the random steps alone) → 702;
    ticks 1561–1620 105 → 103; 2916–2975 70 → 71 (unchanged, not in the walk).
    Game ticks 1–1500 1,159.0 → 1,144.9 s (−1.2%), 0 pixels differ. Heap +7 bytes (p4 11,792, game 9,493).
  - **Tried and reverted:** statics for `compose_sprites`' and `gfx_room_object`'s locals. No
    measurable gain, 63 bytes of RAM.
- **Partial overlay loads: tried and reverted (2026-12-08).**
  - **The idea:** copy only the part of a bank the called function can run, and on a call into the
    bank already in, only what is missing.
  - **How:**
    - `ovlsplit.py` gave each banked function an end label and each entry a "need". That is the
      end of the last function of its bank that it reaches by direct calls, jumps, branches or by
      running on (16-byte units, kept in the entry table).
    - `ovl.s` read the need (from the window, or from the REU for a bank not in), kept it for each
      active call, and copied only the missing units.
    - Equal on the 1561 stretch.
  - **Result:** the engine before 1561 took 702 → 712 s (slower). Heap −306 bytes (the loader 238
    bytes larger, 68 bytes of state).
  - **Why:** the hot entries sit at or near the end of their banks, so their need is almost the
    whole bank. The interpreter's bank 66: its two big entries need 2,368 of 2,357 bytes. The
    extra REU read of the need at each bank switch costs more than the few bytes saved.
  - **Only a reorder would help:** each bank's functions ordered so that the hot entries' reach
    comes first. That is at most a few percent of the engine (all the loads together are ~87 s of
    DMA in 1–1560, 12%), for the same RAM.
- **What kind of code the time is in, and `-Oirs` (2026-12-08).**
  - **Measured (sampled):**

    | | walking 2916–2975 | engine alone 1–1560 |
    |---|---|---|
    | cc65 runtime helpers | 32.7% | 42.1% |
    | C in banks | 30.1% | 24.2% |
    | bank loading | 10.5% | 14.4% |
    | hand-written assembly | 10.1% | 2.4% |
    | REU copies | 9.2% | 5.4% |

    In the engine alone, the test build's own per-frame comparison (bank 74, `reu_compare`) is about
    a quarter; room changes are 13.7% (about 10 s each, first visits read the disk).
  - **What it means for the three options:**
    - All the C and its helpers in assembly at 3–4×: about 2× at most, spread over many
      functions (none above 6%).
    - More per-room caching: room changes only.
    - A second window: at most half the bank loading (5–7%), for 2.75 KB of RAM.
  - **Done: `-Oirs` instead of `-O -Or`** (cc65 inlines the small stack helpers):
    - Half the helper calls (4,608 → 2,394 in compose, costume, actor, vm, object), code +26%.
    - Some functions grow past a bank, so `#pragma codesize(push, 100)` keeps the old size for
      `actor_sprites`, `compose_sprites`, `actor_band`, `paint_glyph`, `pc_make`, `gfx_actor_draw`,
      the drawing bank's costume functions and `render_draw_actors`, and all of `res.c`.
    - The p4 plan was searched again from scratch, 83 banks: the limit is now 96 (the test build's
      load counters, `ovl_count` 288 bytes).
    - Engine before 1561 702 → 674 s; ticks 1561–1620 103 → 98 s; engine before 2916 1,304 → 1,244
      s; ticks 2916–2975 71 → 67 s. Game ticks 1–1500 1,144.9 → 1,099.9 s (−3.9%).
    - All equal (`p4-host-check` through 7,100; the stretches; `game-check` 1500, 0 pixels
      differ). Heap: game 9,493 → 9,460, p4 11,792 → 11,609.
- **Hand-written assembly, first function: `mux_try` (2026-12-08).**
  - **How:**
    - Inline assembly in `compose.c` under `#ifdef __CC65__`, with the C kept as the PC build's
      reference.
    - It reaches the `W` union's members as `%v+%w` with `offsetof`. `ph`, `pl`, `pu` are macros,
      so they go through an enum.
    - Branch targets are C labels used through `%g`. cc65 drops an inline label that only `jmp`
      reaches, and its optimizer rewrites inline code (branches fused, labels renamed), so the
      function is compiled with `#pragma optimize(off)`. The wrapper is only the argument and the
      return.
  - **Result:** equal on both stretches. Ticks 2916–2975 67 → 66 s; 1561–1620 98 → 98 s. Heap +2
    bytes.
  - **Profile after it (2916–2975):** `mux_try` 4.6% → 3.9%. Its C was already written for cc65
    (byte statics, no stack locals), so assembly saves little. The time is in the algorithm (the
    raster simulation steps one line at a time).
  - **Its algorithm, counted (PC build, the same code, ticks 2916–2975):**
    - A tick: 9.4 calls, 79 merge steps, 55 simulated entries, 152 raster lines stepped.
    - Stepping several lines at once would save part of the 152 steps only, under 1% of a tick.
      Not done: the time is spread over all its small loops.
  - **The walking stretch now:**
    - `compose_sprites` 6.0% (half helpers), `actor_sprites` 4.5% (half helpers), `cel_walk` 3.0%
      (assembly already), `actor_band` 2.5%, `pc_key` 2.2%, `costume_limbs` 2.3%,
      `markDirty` 2.0%.
    - Bank loading 11.9%; the test build's own comparison (`next_diff`, `frame_end`,
      `reu_compare`) about 6.5%.
- **Hand-written assembly: `actor_sprites` and `compose_sprites`' key hash (2026-12-08).**
  - **Timing:** `tools/vice/p3.py` now prints the composed time to 0.1 s (the CIA clock's).
    The engine time before a stretch varies by about 0.3 s from run to run: that is the noise.
  - **`actor_sprites`:**
    - First in C: the actor's fields read once into statics, `pw * ny` once a slice. Walking
      stretch 65.9 → 65.4 s.
    - Then its sprite loops in assembly (`as_actor`, from the C; the PC build keeps the C). The REU
      transfers, `actor_band` and the covered pixels' loop are C wrappers without arguments
      (`as_*`), and the pixel work stays `spx_count` / `spx_pack`.
    - The new functions are pinned to its bank in `overlays-p4.plan`.
    - Result: 65.4 → 64.6 s.
  - **`compose_sprites`' key hash:**
    - The samples showed its loop over the key's bytes as the hot spot: cc65 kept the `register`
      pointer on its stack and loaded it at each byte.
    - Now in assembly (`as_hash`, bank `actorkey`). Walking stretch 64.6 → 63.0 s.
  - **How inline assembly is written here:**
    - A generator from a source with placeholders (`W` members through enums made before their
      macros; constants as `%b`/`%w`; `#<(…)` around an address with an offset).
    - Labels are C labels through `%g`, so no `jsr` to them: subroutines are functions.
    - The functions are compiled with `#pragma optimize(off)`.
  - **Checked:**
    - Equal on 2916–2975, 1561–1620 and the stretches with covered sprites (4700–4710, 5345–5370).
    - `p4-host-check` through 7,100; `game-check` 1500, 0 pixels differ.
    - The sprite-limit path never happens in the replay: it is checked only by reading.
  - **Totals:**
    - Walking stretch 65.9 → 63.0 s (−4.4%), 1561–1620 98 → 97.9 s.
    - Game ticks 1–1500 1,099.9 → 1,058.2 s (−3.8%, with `mux_try`).
    - Heap: game 9,460 → 9,454, p4 11,611 → 11,603.
- **`cell_decode` in assembly, and the hot functions looked at (2026-12-08).**
  - **The profile, mapped by listing line** (120 ticks of 2916–3035; a helper's sample counted at
    the call that made it):
    - The 3.1% `samples.py` gave `fetchScriptWordSigned` was `cell_decode`'s. It is resident, and
      its static name is not in the labels. Called from `compose_bitmap` (and `compose_paint`) for
      each cell made again: 2.6%.
  - **Done: `cell_decode` in inline assembly** (the cell's 4 colours, then each bitmap byte's 4
    pixels through them; the PC build keeps the C).
    - Walking stretch 63.0 → 62.4 s; 1561–1620 97.9 → 95.7 s; covered stretches about 1% less.
    - Equal on all of them; `p4-host-check` through 7,100; `game-check` 1500 0 pixels differ.
    - Heap +111 bytes (game 9,565): the assembly is smaller than cc65's code.
  - **`game-check`'s C64 time is not a speed measure:** 1,058.2 → 1,070.7 s with this change
    (deterministic), while every composed stretch got faster. The same change moved the engine
    time before 4700 by 43 s, where no compose code runs. The timing against the 1581's rotation
    adds or saves whole revolutions. The stretches (`bench.sh`) are the measure.
    (2026-12-09: much of this was `R_BUSY`'s byte count losing 256 frames at long parts of a tick;
    it counts cycles now. A tiny delay per compose now moves it by exactly the delay.)
  - **The rest is flat** (share of the walking stretch, own and helpers):
    - `compose_sprites` 2.5% (spread); `mux_try` 2.0% and `as_actor` 1.6% (already assembly).
    - `paint_glyph` 1.4%, `compose_mux` 1.3%, `actor_band` 1.2%, `costume_limbs` 1.2%,
      `gfx_actor_end`, `glyphs_clear`, `actor_slices` 0.9% each.
    - None has a hot loop: one or two samples at each place, and most no helpers. Rewriting them
      would give a few tenths of a percent each.
- **The compose code regrouped (2026-12-08).**
  - **The model:** `tools/ovl/loadmodel.py` runs `src/lib/ovl.s`'s rules over the PC call sequence
    for a range of ticks. It gives the bytes copied by bank, the calls and returns that cause them,
    and (SHOW=tick) one tick's loads in order.
    - Walking 2916–2975 before: 5.6 s of copying. A composing tick made about 42 loads, many of
      them a call to a small function in another bank and the return.
  - **Done (no change in what is computed):**
    - `key_make` keeps its `cursor_get` result; `compose_sprites` uses it (nothing between them
      changes the cursor). `cursor_get` moved into the compose bank (`ccompose`).
    - `key_make` uses its own copy of `frame_make` (`frame_make_k`, the macro `FRAME_MAKE`) in
      `ccompose`.
    - `compose_sprites`' end (`mc_choose`, the colour bases, `actor_sprites`, `pc_back`) is a
      function of its own, `sprites_end`, called by `gfx_compose`, in `ccompose` with
      `mc_choose`. The 2.4 KB `actorkey` bank is no longer copied in again after each of those
      calls.
    - Model: 5.6 → 5.1 s of copying.
  - **Measured:**
    - Walking stretch 62.4 → 62.0 s; 1561–1620 95.7 → 95.4 s; 4700–4710 20.2 → 20.1 s;
      5345–5370 37.4 → 37.3 s.
    - All equal; `p4-host-check` through 7,100; `game-check` 1500 0 pixels differ.
    - Heap: p4 11,729, game 9,575 (+15 and +10).
  - **What is left can't be removed by regrouping.** Each is a loop in one bank calling a
    function in another, with both banks near the 2,816-byte window:
    - `compose_sprites` → `pc_make` for each actor made again (416 KB over the stretch). The copies
      of the actors that are the same depend on the sizes `pc_make` returns, so the loop can't be
      split.
    - `actor_band` ↔ `cel_read` (256 KB).
    - `actor_slices` → `actor_band` (103 KB).
    - Only smaller code (or a larger window, which costs heap) would let these share a bank.
- **16-bit offsets into big memory, and the 32-bit values looked at (2026-12-08).**
  - **The profile:** cc65's 32-bit helpers were 3.1% of the walking stretch.
    - About 1.1% was compose building REU addresses for `big_get`/`big_put`.
    - About 1% was the p4 harness's own (trace and checks: not in the game).
  - **Done:**
    - `big_getb`/`big_putb` (src/p4/big.s): a 16-bit offset in one 64 KB of big memory, its bank in
      `bigBank`. `BIG_GET16`/`BIG_PUT16` (compose.h) are used for regions that stay in one 64 KB:
      - the actor keys, and the copies of the actors that are the same (`compose_sprites`);
      - the picture buffer (`actor_slices`, `actor_sprites`' helpers, `compose_paint`);
      - `cel_mask`, `compose_same`, and the tick's draw calls (`callAt` 16-bit).
    - The PC build checks every such offset stays in its 64 KB (`big16`): through 7,100 ticks it does.
    - `big_get` now shares `big_getb`'s code (it stores its bank in `bigBank`). Its path for
      addresses above 16 MB is gone: big memory is under 1 MB, checked in compose.h.
  - **Measured:**
    - Walking 62.0 → 61.3 s; 5345–5370 37.3 → 36.9 s; 4700–4710 20.1 → 19.9 s; 1561–1620 95.4 → 95.2 s.
    - All equal; `game-check` 1500 0 pixels differ.
    - Heap −17 bytes (game 9,558; p4 11,712). It was −64 first: `big.s` and cc65's `aslax7`, which
      `ns * 0x8000` linked in (now `ns ? 0x8000 : 0`).
  - **Left 32-bit:**
    - The picture cache (`pc_copy`, `pc_make`): its 128 KB and its keys cross 64 KB lines.
    - `apAt`: 16 bits would need a ceiling, since it can pass 64 KB when actors don't fit. Its uses
      are once an actor.
    - The engine's: box distances, the random generator, timers, `vint` (loomrt's and ScummVM's 32
      bits: narrowing could change results; not hot).
- **Copying the unchanged actors' pictures: measured, not worth changing (2026-12-08).**
  - Counted in the PC build over the walking stretch 2916–2975 (60 ticks):
    - The actors as last time, copied from the last buffer: 84 copies, 52 KB.
    - `pc_copy` (picture cache to buffer and back): 88 copies, 91 KB.
  - Each byte is read and written once, so about 290 KB of REU transfers: about 0.3 s of 61.3 s
    with the call overhead, 0.5% at most.
  - Reading the pictures in place (no copy) would change the buffers' layout for every reader
    (`actor_sprites`' assembly, `compose_paint`, `pc_back`). Not done.
- **The bench's own share (2026-12-08):**
  - `reu_compare` is the p3/p4 harness's: `src/p3/main.c`'s trace writer, finding what changed
    since the last record. The game (`src/game/main.c`) has none of it.
  - Walking 2916–3035, time under each bank (with what it calls):
    - Composing (`gfx_compose`) 53%. Of it: `compose_sprites` 25% (`pc_make` 13.5%,
      `actor_slices` 9.6%, `actor_band` 7.7%); `compose_bitmap` 16%; `compose_mux` 6%;
      `actor_sprites` 4.4%.
    - The engine about 38%: the interpreter's bank 10%, actors, costumes, objects.
    - The harness's trace (`frame_end`, `next_diff`, `reu_compare`) 8.9%.
    - `ui_wait` 1.3%: the harness answering a disk change (in the game: the player).
  - So the game walks about 10% faster than the bench shows: about 0.92 s a tick.
- **Fewer composes while only things move: `gfx_motion` (2026-12-08, the user's choice).**
  - **What:** composing already ran every second tick (`gfx_composes`, as loomrt's C64 mode). Now in
    the game every second of those composes is skipped (`motion_skip`, compose.c) when:
    - the last one was not skipped;
    - nothing but the actors, the camera, the room window's cells, the cursor or the z-plane changed:
      no text, verb cells or rectangles, the same layout and palette, nothing marked all changed,
      no banner.

    So a walk shows every fourth tick, and text and verbs show at once. The marks are kept for the
    next compose. The game logic does not change: the PC's engine trace with it is the same.
  - **Settings:** on in the game; off in the test builds (`GFX_MOTION` defined turns it on, to
    measure). On the PC, `P4_MOTION=1`, and `P4_VIC_COMPOSED=1` keeps only composed frames.
  - **Against loomrt (PC, 7,100 ticks):** composes 3,081 → 1,601 (1,480 skipped).
    - Of the frames composed, 1,306 are loomrt's own.
    - The other 295 differ only in the two shared sprite colours (and the sprites packed for them):
      188 the same pair the other way round (no pixel differs), 107 another pair.
    - The rule keeps the last pair while it is nearly as good, and with skips "the last" is older.
    - No cell of the bitmap ever differs.
  - **Measured on the C64 (with GFX_MOTION; equal to the PC's frames with P4_MOTION):**
    - Walking 2916–2975 61.3 → 52.0 s (−15%, 14 of 30 composes skipped).
    - 5345–5370 36.9 → 26.0 s (−30%).
    - 1561–1620 95.2 → 92.4 s (text on screen: few skips).
    - Game ticks 1–1500 1,053.0 → 842.9 s (−20%).
    - Tick 1500 in VICE: 0 of 64,000 pixels differ from loomrt's picture.
    - Heap −3 bytes (`motion_skip` is in the `ccompose` bank).
  - **`game-check`** compares the VIC-II state with `refmotion.vic`, the PC's run with the skip (`make
    ../build/loom64/p4/refmotion.vic`). Its picture check is still loomrt's: a tick that falls on a
    skipped compose would show the frame before.
- **Text painting looked at (2026-12-08, with `gfx_motion`).**
  - It isn't per tick: it happens when text appears. In 2916–3035 that's tick 2916 (the first
    compose), around 2937, and 2977–2978, when a line of 75 characters appears and the screen is
    composed in full.
  - In those two ticks (15.5 s of C64 time; 67 ms a sample):
    - the disk 2.4 s, `crc_block` 1.1 s, `cell_encode` 1.6 s;
    - storing the characters (`gfx_glyph` → `glyphs_clear`) about 1.5 s;
    - painting them (`paint_glyph`, `paint_band`) about 1.6 s.
  - `glyphs_clear` scans every glyph for each character drawn: 3,387 steps for the line, in C.
  - Bank loads are not the cost here.
- **Text storing and painting in assembly (2026-12-08).**
  - **`glyphs_clear`'s scan:** `as_gclear`, bank 42 in the plan, about 125 cycles a glyph looked at.
    `loom_width` is called only when the other tests pass, as the C's `&&` does.
  - **`paint_glyph`:**
    - its lines (`as_pglines`) and each line's pixels (`as_pgrow`), in `painttext`;
    - the same writes in the same order, the pixel index a byte as the C's `(u8)`.
    - The font rows and the glyph's setup stay C.
  - **Scratch in W, no RAM:**
    - `W.gc`: `glyphs_clear` runs at engine time, when W is free.
    - The line pointers and state at the end of `W.t`: `src/p4/bmg.s`'s places in it stay.
    - x's byte in `PG.off`, free once the lines start.
    - Heap unchanged: p4 11,709, game 9,555.
  - **Measured (test build, exact):**
    - The text events: 2976–2985 22.9 → 22.0 s, 2936–2940 11.9 → 11.5 s, 2916–2920 10.1 → 10.0 s.
    - Walking with `GFX_MOTION` 52.0 → 51.6 s.
    - Game ticks 1–1500 842.9 → 840.7 s.
  - **Checked:**
    - Frames equal on all stretches (`viccmp`; with the skip, to the PC's).
    - `p4-host-check` through 7,100; `game-check` 1500 0 pixels differ.
  - **Less than estimated:** 0.4–0.9 s saved per text event, not the 2.5 s expected; the C was
    faster than the sample count suggested. Most of such an event is now the full compose
    (`cell_encode`, `bm_gather`), the disk and the CRC.
- **The engine profiled (2026-12-08).**
  - **Where its time goes:**
    - Walking (2916–3035, skip on): 43% of the samples are the engine.
    - Engine alone, ticks 1–1500: 653 s, 435 ms a tick.
    - No concentrated hotspot. Bank loading 13.7% (7.4% of walking); the disk (`fl_read` 5.3%,
      `unlz_stream` 2.8%) and the CRC (4.2%) on room loads; `rh_find` 4.2%.
    - The engine's own C is flat: `costume_limbs` 2.5% and every other function under 2%, with no
      single hot line (already statics and zero page).
  - **Tried, not kept:**
    - The plan search rerun from the current plan: model cost −1.4%, measured 0 (walking 61.3 s,
      1561–1620 95.2 s). The plan before it stays.
    - A cache of the 8 blocks `rh_find` last found (pointers in `LOWBSS` $07E8, cleared when a block
      moves or is freed; the PC checked each hit against the walk; no two live blocks of one type and
      id through 7,100). It hits 85%, but measured walking 61.3 → 60.8 s and 1561–1620 95.2 → 95.9 s,
      for 78 bytes of resident code (heap 11,709 → 11,629). Reverted.
  - **Bank loads:** 70.9 KB a tick while walking, 8.8 s of DMA over 120 ticks. Only 44% of the bytes
    loaded are functions that run before the bank leaves the window (counted over
    the call sequence). Loading only part of a bank would need resident per-function data, and returns
    and calls within a bank would have to find their code there: not done.
  - **The CRC:** already checked once per room (`res_checked`): the same bytes from the REU again cost
    nothing.
- **The costume and actor functions in assembly (2026-12-08).** Each keeps the C under `#else`
  (the PC's); scratch in cc65's zero page or the functions' own statics, the code banked.
  - **`as_limbs`** (`costume.c`): `costume_limbs`' limb loop, with `dc_in` and `dc_cel_info` inline.
  - **`as_celext`**: `celExtent` with `markDirty` inline (signed 16-bit tests, `DIV8` towards zero).
  - **`as_ianims`**: `costume_increaseAnims`' limbs with `increaseAnim` inline (i stays 16-bit, the
    0x8000 guard and both counters kept).
  - **`as_sort`** (`actor.c`): `actors_sort` when no actor in the room has a layer (16-bit keys, the
    same swaps); otherwise the C. Pinned `33 _as_sort` in the plan; the others in the extras.
  - **The dissolve's random numbers** (`rng.s`): 1,439 steps (each room change with effect 128) as a
    32x32 bit matrix over GF(2), 128 bytes in the bank: about 1,500 cycles instead of 360,000. The
    table was checked against stepping on 2,000 seeds; other counts still step.
  - **Heap:** p4 11,709 → 11,739, game 9,555 → 9,585 (the statics the C used are gone).
  - **Measured (exact test build):**

    | Stretch | Before | After |
    |---|---|---|
    | Walking 2916–2975 | 61.3 s | 58.1 s |
    | 1561–1620 | 95.2 s | 92.8 s |
    | The engine before 2916 | 1,234 s | 1,144 s |
    | Engine alone, ticks 1–1500 | 653 s | 620 s (before the RNG jump) |
    | Walking with `GFX_MOTION` | 51.6 s | 48.8 s |
    | Game, ticks 1–1500 | 840.7 s | 795.3 s |
    | Ticks 200–220 (two dissolves) | 38.1 s | 37.1 s |

  - **Checked:** frames equal on every stretch, the trace equal, `p4-host-check` through 7,100,
    `game-check` 1500 0 pixels differ.
  - **Found on the way:**
    - **The plain sampler is not uniform in C64 time.** Without `--dense` it samples once per
      wall-clock second in warp, and warp slows while the emulated drive works. Its shares
      over-weight disk-adjacent work and under-weight pure CPU code: these four functions gained 2–3×
      what it showed. Per-function shares need `--dense`.
    - **The bench's own share is about 15% of walking:** `frame_end`'s bank 10.3% (trace compare,
      `next_diff`) and the VIC dump's bank 4.9% (`gfx_vic_dump`: 25 `disp_get` rows a frame). The game
      has neither. In the engine-only run, 8.8% is helpers that the harness calls.
    - **cc65 helpers are 30% of the engine-only run.** Crediting each sample to the `JSR` that called
      it (checked in the program and bank images; `p4.prg.ovl` has $300 pads after banks 22, 45 and
      68), the engine's largest are `gfx_room_background`'s `memset` (room loads), `costume_draw`'s
      palette `memcpy`, and `boxes`' 32-bit multiply and divide (`sqrDist`, `closestPtOnLine`).
- **The cc65 helpers (2026-12-09).** A `--dense` walking profile (2916–2975): helpers 26.1% of the
  samples, 6.2% of it the harness's. The rest is spread over about 25 functions, none above 2%:
  argument passing and stack access about 8.5%, `memcpy`/`memset` 3.8%, multiplies and 32-bit
  arithmetic about 3.5%. Each sample was credited to its calling `JSR`. Changes, each exact:
  - **`pc_key`'s hash** in assembly: `as_hash_p`, `as_hash`'s copy in `pc_key`'s bank (the same
    sum and rotate). Most of `pc_key`'s time was this loop, about 70 cycles a key byte.
  - **`ap_key`**: the actor and its cels (together in `cels`) in two `memcpy`s, not one per cel
    with a `mul8`; its 37-byte static copy is gone.
  - **`gfx_actor_end`'s cels' extent** in assembly (`as_aend`): it was cc65's pushed operands
    (`pushax`, `tossubax`) per compare.
  - **`gfx_actor_cel`**: its cel through a static (`acGc`), not a stack parameter.
  - **`actor_band`'s cel offset** in 16 bits (`cst_16` checks the bound): no `lmul` in compose.
  - **The palette loops** (`actor_band`, `pc_key`, `frame_make`): `C64COL`, `c64col` inline: 16
    calls and a stack-indexed store each time before.
  - **Heap:** p4 11,739 → 11,782, game 9,585 → 9,628.
  - **Measured:** walking 58.1 → 56.2 s, 1561–1620 92.8 → 92.1 s, walking with `GFX_MOTION`
    48.8 → 47.3 s, game ticks 1–1500 795.3 → 778.8 s. Helpers 26.1% → 24.1% of the walking samples.
  - **Checked:** frames equal (with the skip, to the PC's), `p4-host-check` through 7,100,
    `game-check` 1500 0 pixels differ.
  - **Left:** `memcpy`, `memset` and `memcmp` that do real work: the picture's clearing, key
    compares, the 16-byte palette copies. Arguments of resident `res_get` and `rh_len`, called from
    many places. The harness's own (`reu_compare`, `frame_end`, `next_diff`, `ui_wait`: the game
    has none).
- **Next for the engine:**
  - The opcodes left in C are each under 2.5% of those run (putActorInRoom, animateActor,
    actorOps, putActor, getRandomNr, ifClassOfIs, findObject). They call heavy engine code, so
    moving them gives little.
  - The C stack helpers, `rh_find`, and the main loop's per-tick work (bank 75 before this change's
    renumbering) look bigger than any remaining opcode.
- **A second overlay window (2026-12-09): tried, reverted.**
  - **How:** a second 2,816-byte window at `$B500` (`__HIMEM__` lowered from `$C000`). Each bank is
    linked for one window: `ovlsplit.py` numbers window 1's banks first, then window 2's from
    `ovl_b1`. `ovl.s` keeps a current bank per window (`need`: the window from the bank number, the
    entry table from that window). The banks for window 2 came from a search over the PC call
    sequence's bank needs (35 of 82 banks, named in a list by one function each).
  - **Model:** 61% of the bytes copied of one window, the same for the test build and the game. A
    smaller second window gains little: 1 KB 90%, 1.5 KB 86%, 2 KB 75%. The plan's banks are mostly
    near full size.
  - **Measured:**
    - Ticks 1561–1620: 92.1 → 85.1 s, and the engine before them 629 → 595 s.
    - Walking 2916–2975: 56.2 → **80.0 s**, and the engine before it 1,127 → 1,370 s. All frames
      were equal.
    - Heap 11,782 → 8,919 bytes. Bank loads rose to 140,137 (from 130,280): `res_load` 17,669
      times, `res_forget`/`rh_free`'s bank 9,452, and the disk/REU cache bank 6,792. The walking
      rooms' resources no longer fit, so they are dropped and loaded again.
    - The game, at 9,628 → about 6,800 bytes of heap, would be worse.
  - **Reverted:** the heap is the resources' working set, and it is already close to its limit. More
    windows need RAM that is not in the map. A zero-RAM variant would split the present window into
    two halves with banks planned for 1,408 bytes, which needs a new plan search.
- **The actors captured only in ticks that compose (2026-12-09).**
  - **What:**
    - `costume_draw` does two things. The engine's part (`costume_limbs`, the extent: `top`,
      `bottom` and the `usage` strips that `getActorFromPos` reads) still runs every tick.
    - The compose's capture (`gfx_actor_draw` into `BIG_CALLS`, then `gfx_actors_done`: `res_get`,
      `gfx_actor_begin`/`cel`/`end`) now runs only in a tick whose compose will run.
    - Only the compose reads the capture, and each tick's is made again from nothing, so the logic
      and the display are as before.
    - `gfx_actors_begin` decides it: `(G.frame & 1)` before `loop_end` counts the frame, with the
      pause and restart banners (set by the input, before the actors) and `lastPause` (set by the
      compose only).
  - **Cost:** `capSkip` and `lastPause` moved to `PAGE2BSS`, so the heap is one byte larger (p4
    11,783, game 9,629).
  - **Measured:**

    | | Before | After |
    |---|---|---|
    | Walking 2916–2975 | 56.2 s | 54.9 s |
    | Engine before 2916 | 1,127 s | 1,071 s |
    | Ticks 1561–1620 | 92.1 s | 90.4 s |
    | Engine before 1561 | 629 s | 608 s |
    | Game, ticks 1–1500 | 778.8 s | 754.0 s (−3.2%) |

  - **Checks:** all equal (`p4-host-check` through 7,100, both stretches; `game-check` 1500: 0
    pixels differ).
  - **Not done:** skipping the engine's part of the drawing too. `getActorFromPos` (scripts, mouse
    over) reads what it leaves, so that would change the logic.
- **More composes skipped while only things move (2026-12-09).**
  - **What:** `motion_skip` now skips up to `MOTION_RUN` composes in a row (it was 1). The game uses
    2. The other rules are as before: text, verbs, banners and the layout or palette compose at once.
    The engine trace is identical.
  - **Updates (PC, `P4_VIC_COMPOSED`):**

    | | Run 1 | Run 2 | Run 3 |
    |---|---|---|---|
    | Walking 2916–2975 | every 3.75 ticks | every 5.45 | every 7.5 |
    | Ticks 1–1500 | every 3.98 ticks | every 5.95 | every 7.73 |

  - **Measured:**

    | | Run 1 | Run 2 | Run 3 |
    |---|---|---|---|
    | Test build, walking (C64 s) | 46.0 | 42.2 | 40.4 |
    | Test build, 1561–1620 (C64 s) | 87.6 | 86.8 | 86.2 |
    | Game, ticks 1–1500 (C64 s) | 754.0 | **678.4 (−10.0%)** | 650.7 (−13.7%) |

    The test-build rows were built with `-DGFX_MOTION -DMOTION_RUN=N`.
  - **Checks:**
    - Every C64 run equals its PC reference. A mid-game start needs the PC run from the same tick
      (`P4_FROM`, `P4_ROTS`): the skip's phase depends on where composing starts.
    - Run 2's `game-check` at 1500: 0 pixels differ.
    - Run 3 is equal to the PC there. It differs from loomrt's tick-1500 picture by 494 pixels,
      because its last compose was at 1495.
  - **Heap:** unchanged.
  - **Note:** the estimate before this (walking 20–25%) assumed a compose every 2.7 ticks while
    walking. It was 3.75 already, so each further skip saves less.
  - **The game row again, with `R_BUSY` counting cycles** (and the cell cache below): run 1
    863.2 s, run 2 786.8 s (−8.9%), run 3 760.0 s (−12.0%). The row above was from the byte count.
- **A cache of drawn cells' encodings (2026-12-09).**
  - **What:** a drawn cell (text, the box under the verbs) was decoded, merged with the band's
    pixels and encoded again each time its row was composed, though most of the time from the same
    inputs (PC: 68–83% of them). `compose_bitmap` now looks the cell up first (`cc_find`, `cc_put`):
    - The key: the band's pixels (`BM.raw`, 32), the cell under it (10), the background, and a
      generation (`ccGen`) bumped at every full compose (`allDirty`: the frame or palette changed).
      `cdist` is constant.
    - 128 entries of 64 bytes in big memory (`BIG_CCACHE`, 8 KB, after `BIG_CRCT`), at the key's
      byte sum mod 128; read into `BM.px` (free until `cell_decode`).
    - On the C64 in inline assembly (the C stays as the PC's, so `p4-host-check` checks it); its 8
      bytes of state in `LOWBSS`'s spare end, so the heap is unchanged.
    - `frame_make` is gone: `compose_bitmap` copies the frame `key_make` just made (it was the
      bank's room for the cache).
  - **Found (C64, `-DCTIME` `ctr`):** room 2 769–1225 92%, walking 86%, ticks 1–1500 89% (4,963
    lookups, 9 generations).
  - **Measured (cache off → on, same build otherwise):**

    | | Off | On |
    |---|---|---|
    | Test build, 769–1225, bitmap phase (M cycles) | 27.3 | 21.8 (−20%) |
    | Test build, 769–1225 (C64 s) | 239.9 | 234.4 |
    | Test build, walking 2916–2975, bitmap phase (M cycles) | 8.7 | 6.3 (−27%) |
    | Test build, walking (C64 s) | 43.3 | 40.9 (−5.5%) |
    | Test build, ticks 1–1500 (C64 s) | 856.0 | 832.5 |
    | Game, ticks 1–1500 (C64 s, cycle count) | 813.8 | **786.8 (−3.3%)** |

    The test-build rows were built with `-DGFX_MOTION -DCTIME`.
  - **Checks:** `p4-host-check` through 7,100; the exact stretches 1561–1620 and 2916–2975 equal;
    `game-check` 1500, 0 pixels differ. **Heap:** unchanged (p4 11,783, game 9,629).
  - **Found on the way:** the game's `R_BUSY` byte count (above) had made the cache look 18 s
    slower; per-phase cycles in the game showed the compose 26.5 M cycles faster and the engine
    unchanged.
- **The multiplexer's program kept when its inputs are the same (2026-12-09).**
  - **Why:** in an idle scene (Bobbin standing, a star blinking) only a small actor's pixels change,
    yet the whole sprite placement was made again.
  - **What:** `compose_mux`'s output (`dp`, `ndp`, the hardware sprites in `vs`, the counts) depends
    only on the sprites' y in order and the splits. `mux_same` writes those as bytes in `W` (at most
    108) and compares them with the last run's in big memory (`BIG_MUXKEY`, 128 bytes after the cell
    cache); if equal, `mux_again` only counts the frame again. The PC build makes the program again
    each time and aborts if it differs.
    - One entry (`mux_compose`) in the mux bank with `compose_mux`, so no extra stub; the flag and
      `mux_same`'s statics in `LOWBSS` (now to $07F6). Heap unchanged (p4 11,783, game 9,629).
  - **How often:** 104 of the replay's 1,099 composes (9.5%), mostly idle scenes.
  - **Measured (test build, `-DGFX_MOTION -DCTIME`):** room 2 769–1225 234.4 → 234.2 s (mux phase
    3.4 → 3.1 M cycles), walking 40.9 → 41.1 s (the key's cost when it misses), ticks 1–1500
    832.5 → 831.8 s. Game ticks 1–1500 786.8 → 786.1 s. As expected, about 0.1%: kept because it
    costs no heap and makes idle composes cheaper.
  - **Checks:** `p4-host-check` through 7,100; the exact stretches 1561–1620 and 2916–2975 equal;
    `game-check` 1500, 0 pixels differ.
- **The engine's tick timed by part (2026-12-09), before moving its per-tick work to assembly.**
  - **How:** `-DCTIME` marks (`ce(i)`, a resident assembly routine reading CIA 2's 32-bit count,
    about 200 cycles a mark) in `scummLoop`, `processActors` and `costume_draw`; `res_get` and
    `big_load` add their time to `ctLoad`, so each part's loading is split off (`cte`, `cteL`).
    Read with `PEEK=_cte:96,_cteL:96` on `game.py`. Bank bytes copied were counted with a temporary
    counter in `src/lib/ovl.s` (not kept: resident).
  - **Game ticks 1–1500 (the timed build has less heap, so its loading is inflated):** engine
    computation without loading or bank copies is 347 s:

    | Part | s |
    |---|---|
    | Script opcode handlers (`runAllScripts`; 20,605 opcodes, ~4,600 cycles each) | 96 |
    | `render_handle_drawing` (the room rebuilt at camera pans, objects) | 53 |
    | `walkActors` | 40 |
    | `actors_animate` | 26 |
    | `gfx_actors_done` | 24 |
    | `costume_limbs` (already assembly) | 21 |
    | Verbs and sentence | 14 |
    | Object states, input, mouse-over, `costume_draw`'s palette and mask | 10 each |
    | The rest | ~25 |

    Bank copies were at least 104 s in this build (about 86 s with the game's heap); the
    interpreter loop itself is already assembly (`vmcore.s`).
  - **What follows:** the opcode handlers' cost per opcode (which few are heavy), then the actor path
    (`walkActors`, `actors_animate`, `gfx_actors_done`) as one assembly unit, then the pan's object
    drawing.
- **The C opcodes timed, and `getRandomNr` in `vmcore.s` (2026-12-09).**
  - **Per opcode (`-DCTIME`: `executeOpcode` times each C opcode, outermost only, loading apart;
    `PEEK=_cto:512,_ctoL:512,_ctoN:256`):** ticks 1–1500 send 2,551 opcodes to C (`vmcore.s` runs the
    rest), 108 s plus 34 s loading.
    - Rare and heavy (inclusive of the scripts and rooms they start): `loadRoom` 7 × 2.3 M cycles
      (16.1 s), `startScript` 39 (15.6 s), `print` 16 × 625k (10.1 s), `chainScript` 11 (8.2 s),
      `loadRoomWithEgo` 2 (8.1 s).
    - Frequent and light, 8–35k cycles each, mostly bank copies (`getRandomNr`: banks 70, 37, 10,
      37, 63, 37, 4, 70): `getRandomNr` 304 (8.2 s), `findObject` 201 (7.0 s), then `move` with
      variables, `ifClassOfIs`, `putActor`, `actorOps`, `getActorWalkBox`, `faceActor`,
      `animateActor`, `getActorX`/`Y`, `getActorMoving` at 1–3.5 s each.
  - **Done: `getRandomNr` in `vmcore.s` (`h_rand`):** the generator's step, the low 32 bits of
    `randSeed * 0xDEADBF03`, the remainder by max + 1 (17 bits), then `hook_random`. It goes to C only
    before the generator steps: `wrchk` makes `wr`'s checks first (a local or a bit result is
    common; the first version, plain globals only, never ran).
    - Bank loads, ticks 1–1620: 86,063 → 83,445. Engine before 1561 607.6 → 603.9 s, before 2916
      1,071.3 → 1,067.3 s; game ticks 1–1500 786.1 → 782.2 s (−0.5%).
    - Equal: the engine trace (with the random numbers) through 1620 and 2975, frames there,
      `p4-host-check` through 7,100, `game-check` 1500. Heap unchanged.
  - **The interpreter's bank (70) is now full** (2,799 of 2,804 bytes) and is the most loaded bank:
    6,512 loads in ticks 1–1620 (after every C opcode's return, each tick's scripts), about 18 MB
    copied. A byte added to it costs about 6,500 cycles over that run: the first try, with the
    timed build's objects left over, grew it 330 bytes for no gain and was 2.2 s slower. So the
    per-opcode timer (`opcodes.c`) has its own switch now, `-DCTIME_OPS` with `-DCTIME`; it fits
    only without `h_rand`.
- **The actor path (step 2 of the per-tick plan), measured by part** (timed build, game ticks 1–1500;
  the CIA count includes the interrupts):

  | Part | Before | After |
  |---|---|---|
  | walk: a step in a leg (1,350 calls) | 37.4 s, 27,322 cycles each | 23.1 s, 16,891 each |
  | walk: a new leg etc. (113) | 12.9 s | 12.8 s |
  | walk: not moving (4,998) | 1.7 s | 1.5 s |
  | animate: `costume_load` (6,461) | | 16.2 s, ~2,500 each |
  | animate: `as_ianims` | | 6.9 s, ~1,000 each |
  | `gfx_actors_done`: begin, `res_get` / cels / end | 16.0 / 6.1 / 1.9 s | the same |

  - **Done: the walk's step in one bank** (`walkstep` in both `overlays.extra`: `walkActors`,
    `walkActor`, `actorWalkStep`, `updateActorDirection`, `remapDirection`). Each step called
    `getBoxFlags` (bank 32), `getClass` twice and `dir360`/`oldDirToNewDir` (bank 35), and each call
    copied that bank in, then the walk's again. They are inline now: `walk_box_flags` (its fatal error
    still through `getBoxFlags`), the flip classes read from `actorClass` (bits 2 and 1: object.c's
    remap), `dir360` written out. The turn table and `oldDirToNewDir`'s became code: a `static
    const` is resident RODATA (−16 bytes), and a shift by a variable links cc65's `asr`/`shr` helpers
    (+60/+52 resident), so it shifts in a loop. The PC build checks each inline form against the call
    (`abort`). The rest of `walkActor` (a leg's end, the next leg) is `walkActor_leg`, in plan bank 35:
    the step's bank had no room for it.
  - Game 782.2 → **771.4 s**; walking bench 2916–2975: 52.8 s. Engine trace equal through 1620 and
    2975, frames there, `p4-host-check` 7,100, `game-check` 1500. **Heap +11 bytes** (11,794 /
    9,640): RODATA −16, one stub +5.
  - A dense profile of the walking ticks no longer shows the walk's bank; the compose is 59% of them.
  - **Not done: the animation and the replay's begin.** What is left is spread: a costume's
    `res_get` (an `rh_find` walk of the heap's blocks) three times an actor a tick, about 1% of a
    walking tick in the profile; a cache of it would cost resident bytes. `as_ianims` is already
    assembly.
  - What a step in a leg costs now (timed, ticks 1–1500, 1,342 steps): the direction 4.0 s (~2,800
    cycles), the snap to the leg's point 2.1 s, the advance 2.7 s, the box check 3.5 s (198 calls,
    ~17,000 each: `checkXYInBoxBounds` is in another bank), the turns 2.3 s (68). cc65 C spread thin.
  - **Done: the step in assembly** (`actor.c` `ws_dir`, `ws_snap`, `ws_end` and their subroutines
    `ws_pos`, `ws_old`, `ws_snax`, `ws_enax`, all in the `walkstep` bank; the C under `#else` is the PC
    build's). `ws_dir` is `updateActorDirection(a, 1)`: the box's flags, the flips, the box's fixed
    directions, `dir360`, the turn table as compare chains; it leaves to the C (0x7FFF) a box out of
    range (the fatal error) and an angle below −360. The turn's branch and the box check stay C (rare;
    they call other banks). The actor is in `asT` (actors_sort's): no new static. cc65's inline
    assembly cannot `jsr` a label or give `.byte`s, so the subroutines are functions and the table
    code: a table would be resident RODATA.
  - Game 744.6 → **737.9 s**. Engine before 1561: 570.6 → 564.7 s; before 2916: 1,022.1 → 1,014.4 s.
    The engine trace (each actor's x, y, facing, moving) equal through 1620 and 2975, frames there,
    `p4-host-check` 7,100, `game-check` 1500. Heap unchanged (11,814 / 9,660); the walk's bank
    0x989 → 0x87F bytes.
- **The actors' drawing (`costume_draw`), measured by part** (timed build, game ticks 1–1500: 6,461
  drawn; cycles a drawing, a mark's own ~200 in each):

  | Part | Time | A drawing |
  |---|---|---|
  | between (`render_draw_actors`' loop, the call, its bank and `gfx_actors_done`'s each tick) | 15.2 s | 2,325 |
  | the costume's `res_get` (`rh_find`'s walk of the heap) | 11.1 s | 1,692 |
  | the costume's fields (`costume_load_draw` after it) | 5.9 s | 904 |
  | the setup: palette, facing, z-buffer | 9.5 s | 1,450 |
  | `costume_limbs` (already assembly) | 21.1 s | 3,216 |
  | `gfx_actor_draw` | 4.4 s | 678 |
  | `gfx_actors_done`: begin and the costume's `res_get` again / cels / end | 15.9 / 6.1 / 1.9 s | 2,429 / 933 / 287 |
  | `actors_animate` (`costume_load`, its `res_get` the third) | 27.0 s | 4,114 |

  - **Done: the setup in assembly** (`costume.c` `cd_setup`, in the `drawactors` bank: the palette,
    `setFacing`'s `newDirToOldDir(facing) != 0 || mirror`, the z-buffer: `forceClip`, the NeverClip
    class, the walkbox's mask with `b * 18` in shifts; a box out of range goes to `getMaskFromBox` for
    its fatal error). Game 737.9 → **733.2 s**; engine before 1561: 564.7 → 560.6 s, before 2916:
    1,014.4 → 1,005.9 s. All equal (the trace through 1620 and 2975, frames, `p4-host-check`,
    `game-check` 1500). Heap unchanged. (Unpinned, the planner left `cd_setup` resident: −231.)
  - **Tried, not kept: a memo in `rh_find`** (4 slots in LOWBSS, by (type xor id) & 3, each a block's
    start checked by its header; emptied by the banked `rh_alloc`, `rh_free`, `rh_keep_moved`,
    `rh_forget`, `rh_init`). The PC build checked that a type and id is never in two live blocks (the
    whole replay, heaps of 65,000 and 9,660). Game 737.9 → 730.7 s, all equal, but its code is resident:
    **heap −61** (and LOWBSS full), the composed benches 0.3–0.4 s slower. Kept aside
    (scratchpad `memo/`) for a decision. **Decided: not kept.**
- **The compose, measured by phase** (timed build, game ticks 1–1500, 252 composes; the timed build's
  heap is smaller, 6,600 bytes, from its arrays: its loading is more, its computing the same): bitmap
  105 s, sprites 78 s, `sprites_end` 21 s, the multiplexer 15 s, the rest under 5 s each.
  - **The bitmap by part** (873 rows made, 4,963 cells looked at, 89% from the cell cache):

    | Part | Before | After |
    |---|---|---|
    | a row's setup (and the row before's `disp_put`) | 27.3 s | 13.8 s |
    | `paint_band` | 26.7 s | 23.9 s |
    | `text_prepare` (a compose) | 11.2 s | the same |
    | `cc_find` / `bm_gather` / decode, merge, encode | 14.9 / 13.4 / 5.4 s | the same |

  - **Row setup:** the row buffer was cleared (400 bytes) and then wholly read over from the room's
    row; now cleared only with no room row. The room row's and the verb cells' places were 32-bit
    products; now 16-bit offsets (`BIG_GET16`, `vcells_one_bank` asserted), the verb cells found by
    their bits' bytes (a zero byte skips 8). (Their runs in one transfer each did not fit bank 64.)
  - **`paint_band`:** the band's clear (1,280 bytes) as an unrolled fill, `band_clear` (~6,600
    cycles; `memset` ~9,000). Tried first: clearing only the cells the row before drew in (they are
    all its pixels): slower (31.2 s), text rows touch most cells and the C loop costs more.
  - Game 733.2 → **717.1 s**; benches composed 85.3 → 84.4 s (1561–1620), 52.5 → 52.0 s (2916–2975).
    All equal; heap unchanged.
  - **The sprites by part:** `actor_band` (drawing the cels into a slice) 39.7 s, the picture cache's
    key, search and copies ~13 s, the actors' keys and search 8 s, the rest ~10 s. `actor_band` is
    mostly assembly already (`cwalk.s`); its `cel_read` (another bank) is called 35 times in ticks
    2916–2975: not where the time goes. Bank copies in the compose are a few a compose.
- **`actor_band`'s cel read without a bank copy (2026-12-09):** the dense profile of ticks 2916–2975 had
  12% of the C64's time under `actor_band`'s bank (55): the run walk (`cel_walk`) about 40% of it, and
  `cel_read` (bank 62, with the resource lookup) with its two bank copies a call about 30%.
  - `cel_read`'s quick case (the same costume as the cel before, in the REU, its length within the
    largest so far: no change to `maxCelBytes`) is made in `actor_band` itself: one REU transfer, no
    bank copies. Its other cases (a new costume: `res_need`; on the PC about 30% of the calls) still go
    to `cel_read`.
  - Room for it: bank 55 was full (2,799 of 2,816 bytes). `actor_band`'s setup, once a band and slice
    (the picture's clear, the colours, the rows, the mask rows and the column bounds), is now
    `ab_setup` in `actor_slices`' bank (`slices`, with `cl_clamp`): bank 55 2,308 bytes. `as_band`
    (bank 6) reaches it through `actor_slices(asA, 0)`, a null count pointer: a function of its own
    called from bank 6 needs a resident stub (5 bytes of heap; the first version had it).
  - Game 717.1 → **713.7 s**; benches composed 84.4 → 84.2 s (1561–1620), 52.0 → 51.6 s (2916–2975).
    Equal: p4-host-check, the benches' trace and frames, game-check 1500. Heap unchanged (11,814 /
    9,660); LOWBSS 1 byte (`abN`, 8 left).
  - Not done: a second remembered costume for `cel_read` (5 bytes of LOWBSS): misses 30% → 18% of the
    calls (PC count), about 1–2 s of the game.
- **Text and glyph painting (2026-12-09):** the dense profile of ticks 1–600 (title, intro: 394 s
  composed) had `paint_band`'s bank (74) at 3.0% of the time: `band_clear` almost half of it, the bank's
  copies (`compose_bitmap`, bank 64, calls it each row) most of the rest, the glyphs' drawing ~0.3%.
  `text_prepare` 1.6% (the paint lists 0.6%, the layout's sort 0.5%, its own bank copies).
  - **The band cleared only when something reaches it** (a rectangle, a glyph's run, the banner;
    `BAND_CLEAR` at the first): its pixels are looked at only in the cells `tch` marks, which stay 0.
    Game 713.7 → 707.3 s.
  - **`paint_band` called only for the rows text can reach:** `layout_text` (laid out before any row is
    painted) keeps the cell rows its rectangles, runs (y − 1 .. y + 10) and the banner reach, `txLo` ..
    `txHi` (LOWBSS, 2 bytes; 6 left); other rows only clear `tch`, in bank 64. 707.3 → 702.2 s.
  - **The layout's sort compare in assembly** (`glyph_lt`, `glyph_lt_w`; the glyphs' indexes in
    paint_glyph's `pg.yy`/`pg.xx`, free then; placed with `layout_text` in the plan, bank 50 there):
    702.2 → **700.9 s**. (The plan's search, if made again, sees the PC's `glyph_cmp`.)
  - Equal: p4-host-check, the benches 1–300 (30 frames), 1561–1620 and 2916–2975 (trace and frames),
    game-check 1500. Benches composed 84.2 → 83.7 s, 51.6 → 51.3 s. Heap unchanged (11,814 / 9,660).
  - Left: `paint_lists` and `text_prepare`'s own work, about 1% of the text-heavy ticks, spread over
    C code.
- **`sprites_end` (2026-12-09):** 7.6% of ticks 2916–2975, 3.4% of ticks 1–600 (dense profiles):
  `as_actor`, `spx_pack` and `spr_put` (assembly already, ~65%), the bank copies, `mc_choose` and
  the base colours' loop in C (~15%).
  - **`mc_choose` and the base colours' loop in assembly** (one function: the most counted pair from
    `spCount`, the last pair kept in the same room, then `baseB`/`baseD` from `cdist`): bank 58 (the
    compose's, loaded most ticks: `gfx_composes`, `key_make`, `compose_same`) 2,611 → 2,225 bytes.
    Game 700.9 → 694.6 s.
  - **`sprites_end` and `mc_choose` moved to `actor_sprites`' bank** (the plan's 7; not in the extras'
    `ccompose` now): bank 58 2,225 → 1,878 bytes, the same loads a compose. 694.6 → **692.8 s**.
  - Equal: p4-host-check, the benches 1–300, 1561–1620 and 2916–2975 (trace and frames), game-check
    1500. Benches composed 182.7 → 182.3 s (1–300), 83.7 → 83.2 s, 51.3 → 50.8 s. Heap unchanged.
  - A byte out of bank 58 is worth more than its code: it is copied in most ticks.
- **Bank 58's loads (2026-12-09; the simulator, game plan, ticks 1–1500):** about 3,500: each tick's
  end (`loop_end`, 1,500), `compose_same`'s return from `marks_resolve` (bank 73: 749, every compose
  tick), and the five phases' returns to `gfx_compose` (5 a compose, ~1,260).
  - **`marks_resolve` called only with a mark to look at** (`textChg` is `TC_RECTS`, or a row's
    `scrDirty` is 2; else it does nothing): 692.8 → **688.6 s**. Equal: p4-host-check, the benches
    1–300, 1561–1620, 2916–2975 (trace and frames), game-check 1500. Heap unchanged.
  - **Tried, not kept: the phases in a bank of their own** (`compose_run` in bank 42, 396 bytes, 134
    loads: the phases return to it, not to bank 58): 688.6 → 687.8 s, but its call from bank 58 needs a
    stub (5 bytes of heap).
- **The multiplexer (2026-12-09):** about 10% of ticks 2916–2975 (dense profile): `mux_try` 4.3%
  (mostly assembly already), `mux_prepare` 2.1%, `compose_mux` 1.4%.
  - **`av_fill` in assembly:** each raster line's cycles for the handler (`dAv`, 320 lines, in the
    shared W: made again each compose), four byte-indexed fills. Game 688.6 → **685.8 s**; heap +2 (its
    `static int` gone). Equal: p4-host-check, the benches 1–300, 1561–1620, 2916–2975 (trace and
    frames), game-check 1500.
  - Its first version looped for ever: the bad lines' loop stopped at X = 255, which 51 + 8k never is
    (the C's last is 243). The PC check cannot see assembly; game-check stopped at 279 frames.
  - **`mux_prepare`'s loops in assembly** (`mp_scan`: mHw, mY, the least and most y, muxWide, then the
    y bytes and the insertion sort; `mp_end`: pos, lo, hi; the wide case's sort stays C; bank
    `muxprep`): 685.8 → 685.0 s, walking bench composed 50.2 → 49.6 s; heap +5 (its statics).
  - **`compose_mux`'s neighbour scan in assembly** (`mx_busy`: the hardware sprites used within
    SPR_H lines, above and below in y order, as bytes; the sprite in `W.d.hp`, set after; wide: C):
    685.0 → **684.8 s**, walking 49.6 → 49.4 s. Bank 65 (`mux`) is full now: 2,805 of 2,816 bytes.
  - Equal: p4-host-check, the benches 1–300, 1561–1620, 2916–2975 (trace and frames), game-check
    1500. Heap 11,814 → 11,821 (test build), 9,660 → 9,667 (game).
  - Left: `mux_try` (4.3% of the walking stretch), mostly assembly already.
- **The overlay plan searched again with today's code (2026-12-09):**
  - **Its input fixed first:**
    - The call sequence as the game makes it: `P4_PLAN_MOTION` (default 1, every second compose skipped
      while only things move, `P4_MOTION`).
    - The assembly modules split into banks (`P4_ASM`: cwalk, big, paint, cenc, bmg) are in the listings
      the sizes come from. Without them the search thought `cbitmap` had room and put `cell_decode` in it:
      bank 64 overflowed by 78.
    - Code only the C64 runs (the PC's sequence lacks it, so the search may move it anywhere) is pinned
      with its callers in named banks: `asprites` (`actor_sprites`, `as_actor` and its helpers,
      `mc_choose`, `sprites_end`), `glyphclr`, `asort`, `layout` (`layout_text`, `glyph_lt`,
      `glyph_lt_w`); `walkleg` names the walk leg's bank (a numbered bank in the extras is refused).
  - **The model:** copying 54.98 → 53.40 M (−2.9%) in its sample, resident code 916 → 878 bytes.
  - **Measured:** game 684.8 → 685.9 s; the benches composed 180.5 / 83.4 / 49.5 s (before 180.5 /
    83.2 / 49.4); the engine before 2916 1,004.4 → 1,005.5 s. Heap 11,821 → **11,859** (test build),
    9,667 → **9,705** (game). Equal: p4-host-check, the three benches (trace and frames), game-check
    1500. The pins alone, with the old plan: 685.6 s, heap −10 (two more banks).
  - Kept, for the heap: as fast within 0.2%, 38 bytes more. The search's model is the PC's calls:
    the C64's own paths (`vmcore.s`'s opcodes, the assembly) are not in it, so what it saves on paper
    does not show.
- **The scripts' bank copies, measured (2026-12-09; the simulator of src/lib/ovl.s over the PC's call
  sequence, the game's plan, ticks 1–1500, the PC build's checks' calls left out):** 96,000 loads,
  148 MB copied in all (~155 s of the game's 717 s); by part: processActors 37 MB, the compose 31 MB,
  runAllScripts 29 MB, walkActors 25 MB.
  - Inside the C opcodes, by opcode (MB): startScript 4.4, loadRoom 3.3, loadRoomWithEgo 2.7,
    chainScript 2.3, print 2.2, putActor 1.5, then under 1 each. The helpers most entered from an
    opcode's bank: getVar16 (1,525), derefActor (973), setResult (1,050), each a load there and one back.
    Spread thin: no single bank or opcode is more than 3% of the copying.
  - **Tried, not kept: the box queries in one bank** (adjustXYToBeInBox with getBoxFlags,
    getBoxCoordinates, inBoxQuickReject, checkXYInBoxBounds, box_index, getBoxBaseAddr): their copies
    6.4 → 4.4 MB, but the plan around it copied more elsewhere (148.2 → 148.9 MB) and the bank overflowed
    by 99 bytes. With getClosestPtOnBox and closestPtOnLine too it overflowed by 2,416.
  - **Estimated, not made: loading a bank only up to the entry's code** (its function and what it calls
    in the bank directly): 100 → 88 MB (−12%). It needs each entry's extent (in the bank's entry table,
    read from the REU by a second transfer: ~50 cycles a load, ~5 s of the 12 s saved), the extent on the
    trampoline's stack (heap), and a check for direct calls beyond the part loaded. About 1% of the game.
- **The redraw on a pan (step 3 of the per-tick plan), measured by part** (`render.c`,
  `gfx_room_background`; timed build, game ticks 1–1500: 146 redraws, 10 of them a room's load, 35
  objects drawn):

  | Part | Before | After |
  |---|---|---|
  | background: the load and its rows made (10) | 53.9 s, 46.1 of it loading | the same |
  | background: the window's z-plane | 13.8 s | 10.3 s |
  | background: the window's rows | 19.0 s | 8.0 s |
  | the room's objects (20) | 7.3 s | 3.8 s |
  | the draw queue's objects (15) | 9.6 s | 3.7 s |

  - **Rows:** `memset` of the 400-byte row buffer before each of up to 18 rows (~4,000 cycles each);
    only the columns outside the room need zeros and no transfer writes them, so they are cleared
    once.
  - **Z-plane:** 16-bit offsets (`BIG_GET16`/`BIG_PUT16`) for the 40 columns, not 32-bit sums: BIG_BG
    is big memory's first 64 KB and BIG_WMASK is in one (asserted: `wmask_one_bank`).
  - **Objects (`gfx_room_object`):** the mask's transpose steps a pointer (it multiplied `L * mw` a
    byte). The cells: a row's visible cells are one run in the object's row and in the window's, so
    it reads both (two transfers, not two a cell), compares and writes the run back if it differs
    (the same cells written again as they were: the same memory and dirty rows). Asserted
    `win_one_bank`.
  - Game 771.4 → 757.0 s (rows, z-plane) → **744.6 s** (objects). Engine before tick 1561: 592.8 →
    570.6 s; before 2916: 1,052.9 → 1,022.1 s. Engine trace equal through 1620 and 2975, frames there,
    `p4-host-check` 7,100, `game-check` 1500. **Heap +20 bytes** (11,814 / 9,660: the two `Cell`
    statics gone).
  - Left: the room's load (46 s of disk and REU loading, 7.7 s making its rows) and the z-plane's 40
    column copies (~70,000 cycles a redraw).

The plan as written:

The target is 0.2 s a tick at most for nearly all ticks. Now the engine alone takes 0.53 s and the
composed ticks 1.0–1.9 s, so it needs 5–10×. The work, each piece measured with step 7's benchmarks:

1. **Profile the engine alone.** Scripts run only 13 opcodes a tick, so most of its time is elsewhere:
   overlay loads (the model says ~130 KB copied a tick), actor walking and animation in cc65 C, and the
   helpers.
2. **The interpreter core in assembly.** Phase 0's measurements: ~430 cycles an opcode in assembly
   against 1,400–1,900 in cc65 C (`src/bench/engine/vmcore.s` is a start).
3. **The compose's hot parts in assembly,** as profiled: compose_sprites with pc_key, actor_band,
   actor_sprites, actor_slices.
4. **Work per change, not per tick.** Rebuild sprites only when a cel or position changes, and keep the
   repaint skips.
5. **Fewer overlay loads in the per-tick path.** Rerun `make ovlplan-p4` after each change.

### 8b. The road to the C64's limit (written 2026-12-14)

**The limit.**
- The game paces itself at DOS's 10 ticks a second. A PAL C64 has about 98,000 cycles a tick at that
  rate; the display interrupt, badlines and sprite DMA leave roughly 88,000.
- Busy scenes can't reach 10: drawing a few actors' cels alone needs more than that. Quiet scenes can
  get close. With the hot paths fully in assembly, busy scenes are estimated at **0.2–0.3 s a tick
  (3–5 ticks a second)**. These are estimates from the profiles, not measurements.
- Now: about 0.77 s a tick over a whole playthrough, about 1.0 s in the late stretch.

**Where a busy tick goes, and the estimated floor** (late stretch, timed build, 300 ticks: 292.7 s):

| Part | Now | Floor, in assembly |
|---|---|---|
| Compose: sprites 58.2, bitmap 60.4, paint 15.3, sprites_end 15.0, mux 8.8 | 159.5 s | ~30–45 s |
| Engine: walking, animation, helpers | 86.0 s | ~18–30 s |
| Scripts (a third of it is bank loads) | 44.7 s | ~9–15 s |
| Bank copies, inside the rows above (~50 MB) | ~50 s | ~5–15 s |
| **A tick** | **~1.0 s** | **~0.2–0.3 s** |

**Rules for every step** (as before):
- Game logic stays loomrt's/ScummVM's. Every change passes `p4-host-check` (7,100), the stretches
  (room 9, room 34, late) equal to their references, and `game-check` at 1500 before it is kept.
- Report the heap after each change. A speedup that costs heap needs the user's OK; heap is the
  working set (−2.8 KB made walking 42% slower). Judge RAM-freeing changes on capped stretches, not
  whole runs.
- Time each step on the three stretches with the timed build (`-DCTIME`); keep it only if it gains.
- No trade of display exactness for speed without the user's OK.

**The steps, in order** (cheapest and safest gains first; the estimates are for the late stretch):

1. **Bank copies: copy less.** No game code changes.
   - Partial loads: copy a bank only up to the end of the function called (estimated −12% of the
     bytes in every stretch). First check that the function ends can be stored without resident RAM
     (in the REU, or in the bank's own header).
   - Re-plan the banks from the C64's own load counts (`_ovl_count`), not the PC model, which stopped
     predicting C64 gains.
   - Estimate: −5 to −15 s.
2. **The actor drawing in assembly** (the compose's biggest part).
   - `actor_band`'s whole-cel path and the resumed columns (12.0 + 7.8 s), `ab_setup` (6.6 s) and
     `cel_read` (5.7 s), on top of the existing `cwalk.s`.
   - `actor_sprites` and `actor_slices` (the C around `spx.s`), `compose_sprites` with `pc_key`, and
     `sprites_end` and the mux.
   - Written as cc65 modules so `ovlsplit.py` banks them; named labels before calls (an anonymous `:`
     label makes a resident stub).
   - Once the slice path is assembly it may fit one bank, which also ends the 50/52 switching
     (~2% now, not worth it alone).
   - Estimate: compose 159.5 → ~70 s.
3. **The bitmap and text path in assembly.**
   - `compose_bitmap` around `bmg.s`/`cenc.s`, `compose_paint` around `paint.s`, `paint_band`'s rects
     and runs, the glyphs, `marks_resolve` and `layout_text`.
   - Work per change: paint only cells whose inputs changed, as the compose skip does for whole
     frames.
   - Estimate: compose ~70 → ~40 s.
4. **The script interpreter: more of it in assembly.**
   - `vmcore.s` already runs the loop and the most-run opcodes. Add the variable-argument opcodes
     (opcodes with $FF: 29% of the script samples) and their parameter fetch.
   - Keep the opcode handlers small enough to stay in few banks (`_ovl_load` is 36% of the script
     samples).
   - Estimate: 44.7 → ~15–20 s.
5. **The engine's hot C in assembly.** Profile again after steps 1–4 (`--sample --dense`), then take
   the top functions: actor walking and path steps, animation, and the helpers they call.
   - Estimate: 86 → ~30–40 s.
6. **Give freed RAM back.** Assembly is usually smaller than cc65's output. Re-plan the banks
   (step 1) after each big rewrite, and turn freed bytes into heap first, resident hot code second.
7. **Room changes.** The z-plane's 40 column copies (~70,000 cycles a redraw) and the room's rows;
   the disk part is the loader's and is measured apart.
8. **Only with the user's OK: display trades.** For example composing less often in busy scenes.
   The cursor-only skip was tried and rejected (2026-12-07); ask before anything like it.

**Expected path** (late stretch, per tick): ~1.0 s now → ~0.9 after 1 → ~0.6 after 2 → ~0.5 after
3 → ~0.4 after 4 → ~0.25–0.3 after 5–7. Steps 2 and 5 are the large ones: several thousand lines of
assembly between them.

**Work on 8b (2026-12-14/15).**
- **The stretches now:** `tools/p4/stretches.sh P4.PRG OUTDIR` runs the three (Practice ticks 28309,
  49015 and 63647, 300 each) in parallel against the playthrough's references; `tools/p4/freeze.sh DIR`
  copies a build (program, overlays, labels, map, bank list) so runs go on while the tree is rebuilt.
  Baseline (test build, C64 s): **166.8 / 269.8 / 369.4**.
- **The profile again (sampled, dense; 63647 and 28309).** Flat: `_ovl_load` 12.5% / 16.5%, then nothing
  above 7% (`cel_walk`, already assembly). The inner loops the 8b estimates counted as C (actor drawing,
  sprite packing, cell encoding, bitmap gathering, the interpreter's common opcodes) are mostly assembly
  already, so the floor estimated above is optimistic. Under each bank (63647): the compose 65%, of it
  `pc_make` (pictures) 27%, `compose_bitmap` 15%, `compose_paint` 6%, the mux 5%, `paint_band` 4%.
  `_reu_compare`, `main_frame_end` and `next_diff` (4–6% in 28309) are the test harness's (`src/p3/main.c`),
  not the game's.
- **Step 1, the bank copies: tried, not kept.** Each function in a segment of its own, each stub's entry
  with the 16-byte blocks of the bank its code reaches (itself, what it calls or names in the bank, and
  local helpers such as `cwalk.s`'s `colset`), `ovl.s` copying only those (the count read from the REU
  first, more copied when a later call needs it, the caller's count kept for the return), and the
  functions ordered by a model of the PC's call sequence (hottest entry per byte first). Model: 423.5 →
  374.7 MB in the order then, 350.2 MB ordered. C64: 166.8 / 269.8 / 369.4 → 166.2 / 267.1 / 368.2
  (unordered) and – / 267.1 / 367.4 (ordered): under 1%, for 366 bytes of heap (the counts' stack and
  the code). Reverted; the split and loader are kept in the session's scratchpad only.
- **Kept: large pictures in the picture cache (`pc_make`).** The late stretch's log (`PCLOG`,
  `tools/p4/pclog.py`) showed 295 of its 667 actor pictures made and not kept: 143 of them larger than an
  entry's 2 KB (24 x 68 actors, 2.2–3.5 KB), only 31 different, so most were made again and again. Such
  a picture now takes two entries (j, j + 1: entry j + 1 freed, and entry j - 1 if its picture reached
  into j; the compose's earlier actors' records are not given back to freed entries). PC model of the
  late stretch: pictures made 388 → 291 (~81 → 39 s), sprites packed 1,544 → 832 (~34 → 18 s).
  - **C64:** 166.8 / 269.8 / 369.4 → **165.5 / 270.2 / 327.2** (the late stretch −11.4%), all three
    equal to their references; `p4-host-check` equal through 7,100; `game-check` 1500 equal (0
    pixels), 648.7 s (648.3: few large actors early).
  - **Heap: unchanged** (13,357 / game 11,194 / gametest 10,736): its three bytes are in LOWBSS (2
    left). Bank 61 was full: `pc_back` moved to `compose_sprites`' bank with its own copy of `pc_copy`
    (the same loads: sprites_end calls it from another bank either way); `pc_free` is in bank 61.
- **After it (late stretch, sampled):** `pc_make` 27% → 18.8% (the pictures still made are mostly new:
  114 different keys among 139 kept); `compose_bitmap` 17%, the interpreter's bank 15%, `_ovl_load`
  14.1% (self). The bank loads of the stretch (`PEEK_AT`, `_ovl_count`): 24,345 loads, 39.8 MB (~40 s of
  327), spread: the interpreter's bank 72 4.5 MB, `gfx_compose`'s 56 2.7, `pc_make`'s 61 2.3, `main_run`'s
  81 2.2, `compose_sprites`' 57 2.2, then 1.9 and less. No single bank or function is now more than
  about 5% of the stretch.
- **Option 2 (the C in the busiest banks), first pieces (2026-12-15), kept:**
  - `paint_band`'s rectangles: their rows in the band found once in bytes (band0 is at most 192), a row
    pointer stepped by MCW (no int compares or multiply a row); the statics are the banner's `rows` and
    `msg`, which only the banner uses after (heap unchanged).
  - `ab_setup`'s two loops in assembly (the C64 build; the PC build keeps the C): the actor's colours
    (`pcol`: palette, shadow palette, `ega`) and the band rows' places (`rowAt`); `W`'s offsets as
    enum constants (`W_PCOL`, `W_PIC`, `W_ROWAT`) before the names that are macros.
  - C64: 165.5 / 270.2 / 327.2 → **164.5 / 268.4 / 320.0** (−0.6%, −0.7%, −2.2%), all equal;
    `p4-host-check` equal through 7,100; heap 13,357 unchanged.
  - Verb images (`gfx_verb_image`, `vcell_put`) without 32-bit multiplies: `vcell_put`'s places as
    16-bit offsets in BIG_VCELLS and BIG_VSHOWN (each in one 64 KB: `vshown_one_bank`), the image's
    cells read at a place stepped a cell at a time. `tosumuleax` was 11% of the script samples with
    opcode $FF. C64: 164.5 / 268.4 / 320.0 → **164.5 / 268.4 / 317.8**, all equal; the engine-only part
    before each stretch (the whole game up to it) −2.0 to −2.5% (23,666 → 23,073 s before 63647).
  - `pc_key`'s colours in assembly (as `ab_setup`'s): 164.5 / 268.4 / 317.8 → 164.4 / 267.8 / 317.0.
  - Engine, from a profile of the engine alone at tick 20,000: `findVerbAtPos` (5.4% there: every
    tick, the mouse against 55 verb slots) in assembly, the same tests as the C (its int compares signed,
    the centred verbs' left 2x − right); `sqrDist` (box walking) without `tosumuleax`: two 12-bit
    shift-and-add squares (`sq2`, bank 23 with it). A first try returned A's leftover for "no verb"
    instead of 0: the game went its own way at frame 151 (caught by the stretches' compare), fixed.
  - With the three: **160.1 / 264.0 / 315.2**, all equal; the engine before each stretch −1.9 to −2.2%
    (22,635 s before 63647). Heap 13,357 unchanged.
  - `updateObjectStates` (every tick, 55 object slots) in assembly: **159.6 / 263.4 / 314.7**, all equal;
    `make game-check GAME_TICKS=1500` 0 pixels differ; heap 13,357 (game 11,194) unchanged.
- **Option 3, small fixes from fresh profiles (2026-12-15):**
  - `make ovlplan-p4` searched again on the new code: the model's cost −0.015%; not taken.
  - From a profile of the engine alone at tick 45,000: `arena`'s `offset` (2.6%: the items' lengths
    summed) in assembly; `vcells_clear`'s range clipped to bytes once (the same cells in the same order;
    its statics 3 bytes fewer); `vcell_put` with shifts for r × 40 and r × 5 and its mask and shown byte
    static (2 of those bytes); `getObjectIndex` in assembly; `setVerbObject`'s object loop stepped (no
    multiply).
  - **159.3 / 261.9 / 313.6**, all equal; the engine before each stretch −1.5 to −2.0% (22,111 s before
    63647). Heap 13,357 unchanged.
  - `initializeLocals` stepped, `local_value`'s range test as bytes (C64: vint is a little-endian long);
    `getWordVararg`'s clearing one `memset`: **159.1 / 262.1 / 312.9**, all equal; the engine before
    each stretch −0.8 to −1.0% (21,938 s before 63647). Heap unchanged.
  - `CUR_SLOT` (engine.h): the running script's slot as (9 × i) << 1, not cc65's `tosmula0`, in vm.c and
    opcodes.c: **158.7 / 261.5 / 312.0**, all equal (28309's first run stopped on a harness IndexError
    reading the monitor; its rerun is equal); the engine before each stretch about −0.5%
    (21,836 s before 63647). Heap unchanged.
  - `closestPtOnLine`'s products and quotients by a 16-bit int: `bx_mul` (16 × 16 → 32 signed) and
    `bx_div` (32 / 16 signed, truncated towards zero as C), in assembly in bank 23 (modelled bit for bit
    against C on 300,000 cases first): 158.3 / 261.5 / 311.9, all equal; the engine −0.01 to −0.09% (the
    general path is rarer than the profile's share suggested). `findObject`'s parent walk without the
    multiply (`FO_OBJ`: 22 × b as shifts): **158.3 / 261.0 / 312.0**, all equal; the engine before
    63647 21,812 s. Heap unchanged; `game-check` 1500 0 pixels.
  - Left in the profiles: bank copies (15–22%: fewer only with more resident code, which costs heap),
    `rh_find` (already assembly: a walk of the heap's blocks), and the compose's assembly parts. Each C
    function left is under 0.5%.
- **Bank copies (the user's OK for moderate RAM, 2026-12-15):**
  - `tools/ovl/whyall.py`: whyload.py's model for every bank at once, with the copies (`_b<k>`) and
    without the PC-only calls (actor.c's remapDirection checks its inline getClass and getBoxFlags against
    the calls only on the PC: the model's largest item was that).
  - Copies of `getClass`, `class_bit`, `remap_class`, `getBoxFlags`, `box_index` in each bank that calls
    them (`gfx_vic_dump` to bank 49 for room in bank 31): 156.1 / 261.0 / 311.3, all equal; the engine
    −0.2 to −0.3%; heap +25 (their stubs).
  - `gfx_composes` resident, tested in main before `gfx_compose` (whose first act was that test): a tick
    that does not compose (every second) no longer copies in gfx_compose's bank (1.8 KB). **155.6 / 260.3 /
    311.4**, all equal; heap −22 (13,360; the game 11,192, 2 bytes under before both); `game-check` 1500 0 pixels.
  - Tried, not kept: `loop_end` into bank 32 (the tick's bank before it): gfx_compose's call copied its
    bank in each tick anyway.
  - What is left is structural: the compose's banks call each other (compose_sprites, pc_make,
    actor_slices, actor_band: each near the 2,816-byte window), the interpreter's bank comes back after
    each C opcode handler, displayDialog and charset_print_char bounce (their banks together 3.4 KB).
    Fewer of those needs kilobytes of resident code.
- **Other ways (2026-12-15): the REU transfers' setup (`src/p4/big.s`).**
  - `big_get`, `big_getb`, `big_putb` (and `big_put`) set up each transfer in a loop that splits it at
    64 KB boundaries, with 16-bit arithmetic before and after it. Most transfers are a few bytes in one
    64 KB (BIG_GET16's always), so that was most of the time in them (`_big_getb` 4.2% of the late
    stretch). Now a transfer that does not reach the next 64 KB (address + length without a carry) is
    set up at once (`regs`, shared with the loop); one that would, or a length 0, takes the loop as
    before.
  - getb/putb: 154.3 / 258.4 / 307.8; with get/put too: **153.9 / 256.9 / 307.0**, all equal; the engine
    before 63647 21,611 s (−0.6%). Heap −33 (13,327; the game 11,159). `game-check` 1500 0 pixels.
  - Looked at, not done: an REU fill for `band_clear` (already unrolled; not in the profile), REU copies
    for the keys' `memcpy` (tens of bytes), `disp_get`/`disp_put` (cells interleave bitmap, screen and
    colour: no single REU transfer; a faster CPU loop is resident code).
- **The game composes every 3rd tick (the user's choice, 2026-12-15; game logic unchanged).**
  - The pace is `gfx_every` (gfx.h; `src/gfx/compose.c` GFX_EVERY: 3 with GAME, 2 in the test builds, as
    loomrt's C64 mode), counted by `gfx_pace` (LOWBSS: G.frame modulo the pace without its 16-bit wrap,
    stepped in loop_end, cleared in engine_init). A tick composes when it ends with `gfx_pace` 1 (at pace 2:
    an odd G.frame, as before); `gfx_capSkip` and `gfx_composes` read it. The draw queue's deferral
    (render.c) already holds over any number of ticks. A variable, not a macro: the engine's objects are
    shared by the test and game builds. Heap −1.
  - Measured with game-like test builds (`-DGFX_MOTION`, `NOVIC=1`), C64 s for the three stretches:

    | Pace / MOTION_RUN | Room 9 | Room 34 | Late | Longest gap while only things move |
    |---|---|---|---|---|
    | 2 / 2 (the game before) | 121.3 | 191.2 | 242.2 | 6 ticks |
    | 2 / 4 | 113.3 | 177.3 | 226.7 | 10 ticks |
    | **3 / 2 (taken)** | **111.6** | **174.2** | **209.6 (−13%)** | 9 ticks |
    | 3 / 4 | 106.4 | 164.8 | 203.6 | 15 ticks |

    All with the trace equal. The engine alone is ~3% faster too (actors drawn only in a tick that composes).
  - **Pictures:** `tools/p4/vicpix.py` renders two VIC-II state files to pixels and compares them (what a
    viewer sees). The PC at pace 3 (`P4_PACE=3`, `P4_VIC_COMPOSED=1`) against loomrt's at the ticks both
    compose (tick ≡ 1 mod 6, 1,031 in 7,100): 635 identical, 168 the shared pair the other way round (no
    pixel differs), 228 another shared pair (up to ~970 actor pixels coloured otherwise); the bitmap never
    differs. The same kind as gfx_motion's (the pair rule keeps the last pair while nearly as good).
  - `refmotion.vic` is made at pace 3 (`P4_PACE=3`); `game-check` needs a tick that composes in both and
    is not motion-skipped for its pixel check against loomrt: `GAME_TICKS` defaults to 301; 1501 also.
    `make game-check GAME_TICKS=1501`: 0 of 64,000 pixels differ, equal to refmotion; C64 time 558.5 s
    (648.7 s for 1500 before: −14%). Game heap 11,158.
  - **Then `MOTION_RUN` 4 (the user's choice, 2026-12-16):** at pace 3, a compose at least every 15th tick
    while only things move. `refmotion.vic` made again (the trace equal through 7,100); `GAME_TICKS`
    defaults to 355 (301 is now a motion skip; 355 and 1501 compose in both, with loomrt's pixels).
    `make game-check GAME_TICKS=1501`: 0 pixels differ, equal to refmotion; C64 time **526.1 s** (558.5 at
    MOTION_RUN 2, 648.7 at pace 2: −19% in all). Heap unchanged (game 11,158).
  - **The picture cache, measured at the game's settings (2026-12-16; not changed).** `PCLOG` over the whole
    Practice run on the PC (`P4_MOTION=1 P4_PACE=3`, MOTION_RUN 4), `tools/p4/pclog.py`: 5,945 pictures as
    the last compose's, 3,444 from the cache, 3,534 made and kept, 5,932 made and not kept (placed: masked
    or clipped). Made 9,466, about 860 s at the log's (older) rates, ~12 ms a tick. A cache that held every
    placeless picture would make 1,463 instead of 6,221: about 340 s over the game (~1%), and it would need
    hundreds of KB of REU (15 KB free). The late stretch: 59 placeless pictures, 55 made only once (new, no
    cache helps). Not worth it.
  - **Tried, not kept: only the changed cells of a row made again (2026-12-16).** A row is made again when
    its text, verb cells or room window cells changed; then every cell drawn in goes through `bm_gather` and
    `cc_find`, though most come out as they were (PC, game settings, whole Practice run: 316,709 such cells,
    74,736 changed). Built for the rows made again only for verb or window cells (their text the same):
    the changed columns marked in big memory (`col_mark` in vcell_put, vcells_clear, gfx_room_object), the
    rows chosen once a compose (`rows_part`), the unchanged cells taken from the display with their cover
    masks (`row_part`, a bank of its own), only for rows without split fixes, painted sprites or clashes.
    Exact: the PC and C64 pictures equal loomrt's, the trace equal. But no faster: test build 153.9 /
    256.9 / 306.8 → 155.5 / 263.7 / 307.7 s; game-like (pace 3, MOTION_RUN 4) 106.4 / 164.8 / 203.6 →
    106.6 / 169.9 / 204.0; the game's 1,501 ticks 526.1 → 529.8 s. Late it passed 2,172 cells and won
    nothing: a cell drawn in costs far less than the 5.7 ms measured before `bm_gather` and `cc_find` were
    assembly, and the marks cost in the room's drawing (room 34). Reverted (heap 13,326 / 11,158 again).
  - **Small fixes from a fresh profile (2026-12-16; game-like build, sampled, dense, rooms 34 and late):**
    room 34's top was `gfx_room_object` (15.6% with its helpers) and `o_drawObject` (5.4%, 4.1% of it
    `mul8x8`); then `findObject` / `getClass` / `class_bit` (6.5%). Kept:
    - `gfx_room_object`'s z-plane loop: the column's lines copied with a stepped pointer (pointers in zero
      page, its last 4 bytes; the counters in the entry buffer `e`, read out by then: `gro_in_e`), the
      column's place a 16-bit offset in BIG_WMASK's 64 KB (`mask_stride_256`, `wmask_one_bank`): no stack
      or 32-bit helpers. The same reads, compares and writes.
    - `o_drawObject`'s loop over the objects (39 down to 1) with a stepped pointer: no multiply for each.
    - `findObject`'s untouchable test inline (`remap_class` makes class 32 class 24, which `class_bit` keeps
      in classData's bit 4; an object out of range still fatal and then not untouchable, as in getClass);
      the PC build checks it against getClass on every call (both playthroughs: always the same).
    - Checks: `p4-host-check` equal (7,100); both playthroughs' traces equal on the PC (Practice 70,160,
      Expert 70,071); refmotion byte-identical; the C64 stretches equal, trace and pictures; game-check
      1501 0 pixels. Heap −1 (13,325; game 11,157).
    - Gains (C64 s, before → the first two → all three):
      test build 153.9 / 256.9 / 306.8 → 153.8 / 235.4 / 306.8 → **153.1 / 229.6 / 306.7**;
      game-like 106.4 / 164.8 / 203.6 → 106.3 / 143.2 / 203.6 → **105.5 / 137.7 / 203.5**;
      the game's 1,501 ticks 526.1 → 523.5 → 522.7 s. Room 34 −11% (test) and −16% (game-like); the engine
      alone before the late stretch 21,594 → 20,248 s (−6%).
    - Looked at, not done: `rh_find` (2–3%, already assembly: a cache would have to follow compaction),
      `paint_band`'s `memset` fills (real work), `_disp_get` (the harness's picture dumps).
  - `tools/p4/stretches.sh` now also compares each stretch's pictures with loomrt's (every 10th tick;
    `NOVIC=1` for a build that composes otherwise). The earlier changes' C64 pictures were checked so:
    equal in all three.
  - A first run of the first three stopped after 223 s, all three VICEs at the same moment (other
    frames): not the program (the rerun of the same code is equal); the cause was not found.
  - **Bank copies at the game's pace (2026-12-16, user's option 1):**
    - Measured first: the game's own load counts (`gametest` relinked in the scratchpad with `ovl.s -D OVL_COUNT`,
      `PEEK=_ovl_count:288` at tick 1501) and `tools/ovl/whyall.py` over a call sequence recorded at
      `P4_MOTION=1 P4_PACE=3`. Ticks 1–1501: 58,202 loads, 85.3 MB copied (~87 s of 525, 16.5%). The PC model
      does not see `src/game/main.c`'s tick loop (bank `tickloop`), the C64's counts do: every tick
      `engine_frame_delta` copied bank 26 in and `tickloop` back, then `loop_begin` bank 26 again (2.0 loads
      a tick); `loop_end` copied the compose's bank in, and a composing tick copied it again after
      `tickloop` (1.8 a tick); after a compose `gfx_irq_table` (harness bank, 2.4 KB) called `cursor_get`
      in the compose's bank: four copies a compose.
    - A: `loop_end`, `animateCursor`, `setBuiltinCursor` from `ccompose` to bank 32 (handleMouseOver's,
      just before them); `copy _engine_frame_delta` (both extras: tickloop / main_run). 522.7 → **516.6 s**,
      85.3 → 80.5 MB.
    - B: `displayDialog`'s character loop a function of its own, `dialog_chars` (text.c, the same
      statements), in `glyphclr` with `handleNextCharsetCode`: a message copies `charset_print_char`'s bank
      in once, not it and displayDialog's back for each character (PC model, ticks 1–7100: 4,099 such pairs
      in 95 ticks, ~150 KB of copies in a tick that shows text). displayDialog's bank 700 bytes smaller.
    - C (game extras): `gfx_irq_table` in a bank of its own (`irqtab`, 1.4 KB) with a copy of `cursor_get`
      (`copy _cursor_get`, both extras).
    - With all three: game ticks 1–1501 522.7 → **512.8 s (−1.9%)**, 85.3 → 77.2 MB copied (−9.5%); the
      PC model 318 → 301 MB over ticks 1–7100. 0 pixels differ, the VIC-II state equal; `p4-host-check`
      equal (7,100); both playthroughs' traces equal on the PC (70,160 and 70,071). Heap unchanged (13,325;
      game 11,157; the new bank's 5 bytes of table take the 5 that A's stub freed).
    - The test build's stretches (A and B; C is the game's only): 153.1 / 229.6 / 306.7 → **151.6 / 228.3 /
      304.4 s**, trace and pictures equal in all three; the engine alone before the late stretch 20,248 →
      19,875 s (−1.8%).
    - Left: the interpreter's bank (3.1 loads a tick, 15% of the bytes: `runAllScripts` each tick and the
      returns from the C opcode handlers; the bank is full), the per-tick tour of banks the resident
      `scummLoop` calls (each needed: walkActors calls walkActor for every actor, actors_animate
      animateCostume), `cel_read`'s slow path into the resource code (bank 64), disk reads (bank 77).
- **The late stretch by part (timed build, `-DCTIME -DGFX_MOTION`, `tools/p4/ctparts.py`; 267.8 s):**
  `runAllScripts` 43.9 s (37% of the script samples are bank copies, spread over the handlers' banks),
  `bm_gather` 10.3, `actor_band`'s whole cels 7.3, `pc_make`'s own 7.2, `cc_find` 6.5, `walkActors` 6.3,
  `paint_band`'s rectangles 6.3, sentences 6.2, then 5 s and less.
- **Measured, not made (user's option 1, 2026-12-15): placeless actor pictures prepared on the PC.**
  Both playthroughs on the PC build with `PCLOG` (Practice; Expert alike):
  - pictures made 45,054 (12.1 M pixel bytes): placeless 30,631 (6.2 M), placed 14,421; of those kept
    in the cache 8,043 made once, 2,952 again after leaving it; 33,654 under `PC_MIN` (2.8 M, too
    small to look up); 403 over 4 KB (1.8 M; 189 different, the largest 9.6 KB).
  - the catalog of placeless pictures: 2,462 (Expert 2,340); 1.69 MB as pixels, or 0.68 MB as packed
    sprites for one colour pair (1.10 MB for the 4,392 (picture, pair) combinations packed, 90 pairs).
  - the most it saves: pclog.py's estimate 1,560 s of making and about 1,100 s of packing over a
    playthrough of ~53,700 s; the large-picture change measured at ~70% of its estimate, so about
    3–4% of the game (most of it in crowded scenes: ~12% of the late stretch).
  - against it: the 2 MB REU has ~15 KB free, so the catalog would come from disk at 3–7 KB/s: a
    24 x 68 actor's 8 sprites (512 bytes) take ~0.1 s there, about what making them takes, and
    the disk holding them must be in. Not worth it. Pictures over 4 KB in three or more entries: at
    most ~210 made again over a game, under 0.5%.

- **The pacing's 8-bit wrap fixed (2026-12-22, `src/game/main.c` `after`).**
  - **The fault:** a tick's wait compared `irq_frames` (8 bits) with the frame it was due by the sign of
    their difference. A tick of 133–260 frames (2.7–5.2 s; the same again every 256 frames) looked early
    and waited until the count came round: up to 2.5 s more. Both game builds had it.
  - **Why no benchmark showed it:** `R_BUSY` ("C64 time the ticks worked") leaves the waits out. Found from
    the C64 clock at each frame of a run in VICE: 21 waits in ticks 1–1500, each as long as the wrap says.
  - **Now:** the frames since the last tick's end against the tick's own (5; `delta` is 6 or 1 in both
    playthroughs). A tick of 256–260 frames can still wait, at most those 5.
  - **C64 time from tick 1 to 1500, waits included: 550.2 → 516.6 s (−6.1%)**; ticks over 2 s 42 → 33; what
    is waited 42 → 8 s. The work is unchanged (`R_BUSY` 512.9 s). `game-check` 1501: 0 pixels differ, the VIC-II
    state equal. Heap unchanged (game 11,157, gametest 10,699).

- **The CRC faster, every check kept (2026-12-22).**
  - **Where it went:** between `main` and tick 1, 15 of 40 s were CRC, nearly all in the resident `crc16_add` (four
    bits at a time, ~230 cycles a byte) over the sounds and resident data; in ticks 1–1500 another 3.3 s, and
    12.6 s in the room loads' `crc_block`, whose loop took ~57 cycles a byte, not the 30 its comment said.
  - **`crc16_add` (`src/lib/crc16.s`):** a byte at a time without a table, ~76 cycles a byte, 48 bytes smaller
    (its 32-byte table gone). **`crc_block` (`src/p4/plat.c`):** the table's addresses written into the loop,
    the CRC in zero page, ~32 cycles a byte.
  - **C64 time:** `main` to tick 1 **40.5 → 30.5 s**; ticks 1–1500, waits included, 516.6 → **509.6 s**. **Heap +48**
    (game 11,205, gametest 10,747, p4 13,373).
  - **Checks:** the arithmetic for every CRC and byte; the assembled and linked code of both in loomrt's 6502
    simulator against the definition (6,000 and 4,000 cases); `make loader-check` 781 resources fine, 0 failed;
    `game-check` 1501 0 pixels differ, the VIC-II state equal.

- **A click's or a key's tick composes (2026-12-22, `GFX_NOW`: gfx.h, called in `src/game/main.c` `ticks`; the game only).**
  - **Why:** the pace (every 3rd tick) and `MOTION_RUN` (up to 4 composes skipped) held back what a click had
    already done. loomrt run with and without each of the Practice playthrough's 406 clicks: 358 change the picture, 341
    of them in the click's own tick, 5 in the next, 12 later.
  - **Now:** such a tick starts the pace again and is not skipped as motion. Whole Practice playthrough (PC): from a
    click to its response **3.29 → 0.39 ticks** (90th percentile 11 → 0), 5,427 → 5,584 composes (+2.9%); 8 of the 358
    show later than before (the skips start again after the click's compose). Tried, not taken: the next compose
    not skipped either (0.31 ticks, +416 composes), the skips started again at 1 to 3 (0.37–0.34, +199 to +279).
  - **C64, ticks 1–1500** (9 clicks that show): from the start of the click's tick to the picture 4.4 → 3.3 s on average;
    the whole stretch 509.6 → 513.8 s (5 more composes). Heap unchanged (11,205).
  - **Checks:** both playthroughs' traces equal on the PC (70,160 and 70,071); `p4-host-check` equal (7,100). On the C64
    0 pixels differ at 151 (a click's tick), 355 and 1495, the VIC-II states equal; the game build, fire pressed
    five times from the monitor: each drawn in the next tick. `refmotion.vic` is made with `P4_CLICK=1`. **1501 is a
    motion skip now: 1495 takes its place** as the late tick to compare pixels at.
  - **Left:** a click's own tick takes 1.9–3.2 s. About 1 s of a walking click is bank 23 (`boxes.c`: the nearest point in
    the walk boxes, mostly 32-bit products), the rest the compose and bank copies. (Done: the next entry.)

- **The walk boxes' geometry in assembly, in its callers' banks (2026-12-22, `src/engine/boxgeo.s`; the PC build
  keeps `boxes.c`'s C).**
  - **Why:** the nearest walkable point (`adjustXYToBeInBox`) and the corridor between two boxes (`getGates`) took 0.7–1 s of
    a walking click's tick: cc65's 32-bit products and quotients, and bank copies (up to 16 for each box searched, 2 for
    each corner of a corridor).
  - **The sum:** `closestPtOnLine`'s two cases are one with the axes swapped; one of its quotients is only needed as a
    remainder; the point's minor coordinate is only made when the point is not past the line's end (15%); what depends on
    the line alone is made once for `getGates`' 4 points. A point against a box's 4 sides, the playthrough's own `getGates`
    calls: **46,063 → 8,346 cycles** (11,134 for a single point).
  - **Banks:** the search in one (`boxfind`), `getGates` in another (`boxgate`), the arithmetic copied into each, 1,704
    bytes in all. (The C did not fit: "Tried, not kept: the box queries in one bank".) `getClass` stays out of the search's
    bank (`actorIsPlayer`: only locked boxes ask). The distances are 16 bits, at most $FFFF: no caller tells larger ones apart.
  - **C64, ticks 1–1500: 513.8 → 492.5 s.** From the start of a click's tick to the picture 3.30 → 2.51 s on average (9
    clicks); a walking click's own tick 0.7–1.1 s shorter (1.1–2.3 s now). The heap: game 11,205 → 11,161, gametest
    10,747 → 10,703, p4 13,373 → 13,323 (the module's variables).
  - **Checks:** in the simulator against the C64's code before it: 72,000 random boxes with 4 points each, all 6,096 pairs of
    boxes that share a room (`getGates`), `isqrt` for all 65,536 inputs: 0 wrong (5 of 6 deliberate errors were found; the
    sixth was code that did nothing, removed). Exact for points within +-2047 (the rooms: x 0–968, y 0–190). Both
    playthroughs' traces equal on the PC; `p4-host-check` equal (7,100); on the C64 0 pixels differ at 151, 355 and 1495,
    the VIC-II states equal. The late stretches (p4 build, the replay
    from tick 1 on the C64): traces equal through 28,608, 49,314 and 63,946, their pictures equal (30 each): 143.6 / 228.6 /
    302.8 s of C64 time (the engine before 63647: 19,509 s). These runs are also the first of the CRC change that far.
  - **Left in a walking click's tick** (8 of them, 12.4 s): bank copies 3.2 s, cc65's runtime 2.2 s, the compose's C 1.6 s, this
    module 1.2 s, the disk 0.6 s.

- **Fewer and shorter bank copies (2026-12-22, `src/engine/vars.s`, `src/lib/ovl.s`, the banks in both `overlays.extra`).**
  - **Why:** a log of every copy in ticks 1–1500 on the C64 itself: 50,324 copies, 71 MB, 78.6 s of 492.5 s. (The earlier
    rounds used the PC's call sequence, which has no copies of the paths only the C64 has.)
  - **Variables:** the script's bytes and variables are resident assembly (the PC build keeps the C); each operand was a
    call into another bank and back. `setResult` and the operand helpers are copied into the opcodes' banks; the rare cases
    (an indexed variable, the errors) stay C, in one bank.
  - **Copied in only when needed:** the walk's bank when somebody walks, without the C its assembly replaced (about 1,500
    bytes); `checkAndRunSentenceScript` when a sentence waits; the loading bar's bank when the bar changes, not for each
    sector; the sort's C in its rare cases. The hot small opcodes, a script's start and a costume's command have banks of
    their own with what they call.
  - **Copied back in part:** every bank starts at the window's start, so a call spoils only the first bytes of its caller's
    bank: on return `ovl.s` copies as many as the longest bank copied in since (`ovl_ext`).
  - **C64, ticks 1–1500: 492.5 → 466.2 s**; copies 50,324 → 38,605, 71 → 56 MB before the copying in part, which saves 2.7 s
    of the time. From the start of a click's tick to the picture 2.51 → 2.35 s on average (9 clicks). The late stretches
    143.6 / 228.6 / 302.8 → 139.4 / 222.0 / 292.1 s, the engine before 63647 19,509 → 18,132 s. The heap: game 11,161 →
    11,069, gametest 10,703 → 10,616, p4 13,323 → 13,243.
  - **Tried, not kept:** `runAllScripts` outside the interpreter's bank: 4.4 scripts run in a tick, 13.9 s more copying. The
    callers' counts on the 6502 stack, a byte a call: at tick 4855 (7 scripts deep, 33 calls) it left 25 of 256 bytes, so
    they are in a table of 64 (`ovl_exts`), and **58 bytes** stay free, as before (measured through tick 9,400, which has the
    deepest nesting of both playthroughs, 8, at 9353).
  - **`ovlsplit.py`** stops when a resident function of a hand-made module would land in the bank of the function before it.
  - **Checks:** `vars.s` in the simulator against the C before it: every variable number with 5 current scripts, writes with
    the whole Engine compared, about 400,000 cases: 0 wrong (all 8 deliberate errors found). The copying in part: the
    REU's verify command on the whole bank after each of 26,520 copies through tick 9,400: 0 wrong (a copy 16 bytes short
    was found every time). Both playthroughs' traces equal on the PC (70,160 and 70,071); `p4-host-check` equal (7,100). On
    the C64 0 pixels differ at 151, 355 and 1495, the VIC-II states equal; 5 of 5 live presses drawn in the next tick; the
    late stretches' traces equal through 28,608, 49,314 and 63,946, their pictures equal (30 each). The loading bar's
    cells right at each of 237 sectors (19 bars, ticks 1–1500); `game-disk-check` as before (its 7 pixels at tick 200 are older).

- **`moveCamera`: a test each tick, its C only when something changes (2026-12-22, `src/engine/camstill.s`).**
  - **Why:** `moveCamera` and `cameraMoved` were 862 of the 1,593 bytes of a bank copied in every tick, and in 98% of the ticks
    they only made again what was there (68,568 of Practice's 70,160).
  - **How:** 325 bytes of assembly read the camera, the limits and the followed actor, and write nothing: either no byte of the
    Engine would change, or the C (`camera_move`, unchanged, in a rarely used bank) does it all. That includes an actor the
    camera cannot reach at a room's edge (`movingToActor` stays set: 16,000 ticks). Odd values go to the C too.
  - **C64, ticks 1–1500: 466.2 → 464.2 s**; the bank 1,593 → 982 bytes. The late stretches
    139.4 / 222.0 / 292.1 → 138.8 / 221.0 / 291.1 s, the engine before 63647 18,132 → 17,963 s. The heap: game 11,069 → 11,064, gametest 10,616 → 10,611, p4 13,243 → 13,238.
  - **Checks:** in the simulator against the C, 156,000 random states around each limit: 0 wrong (24 of 25 deliberate errors
    found; the other only sends one more case to the C). The C ran in 144 of ticks 1–1501 on the C64, as many as change
    something on the PC. Both playthroughs' traces equal on the PC; `p4-host-check` equal (7,100); on the C64 0 pixels
    differ at 151, 355 and 1495, the VIC-II states equal; 5 of 5 live presses drawn in the next tick; the late stretches'
    traces equal through 28,608, 49,314 and 63,946, their pictures equal (30 each).

- **A room's redraw only when a picture shows it (2026-12-22, `src/engine/render.c` `render_settle`).**
  - **Why:** measured first (ticks 1–1500, each sample's whole call chain): drawing took 213 of 464 s, its bank copies only
    21 s of it, and 52 s went into pictures never shown. 14.5 s of those were the room's background: a pan redraws it each
    tick, and shows one to three pictures in its 14 to 39 ticks.
  - **How:** a redraw is noted (`render_pend`) and made by the compose that shows it, or in the next tick if that one does not
    redraw, before `updateObjectStates` (so with the objects' states it had). If it does, the earlier redraw would be under
    it and is never made. The draw queue waits with it, on top. A full redraw (another room) is made at once.
  - **The first try (step 8) failed on expert tick 50,687:** the tick after a pan's redraw did not repeat it. Such a redraw is
    now made then (equal there too). What else could change is drawn first: an object about to move (`o_drawObject`), a
    full queue (`addObjectToDrawQue`: it was a fatal error, so the queue waited only half full; that limit is gone).
  - **C64, ticks 1–1500: 464.2 → 450.0 s**, the six pans 28–35% shorter (0.35 → 0.23 s a tick), the rest as before. The
    late stretches 138.8 / 221.0 / 291.1 → 136.6 / 221.0 / 290.0 s, the engine before 63647 17,963 → 17,716 s (the test
    build composes every 2nd tick and skips none, so it saves less than the game).
    Backgrounds made in a playthrough (PC count): 1,623 → 403. The heap: game 11,064 → 11,049, gametest 10,611 → 10,596,
    p4 13,238 → 13,223.
  - **Checks:** every picture of both playthroughs equal to the code before it on the PC, at the game's pace with its skips and at
    the test builds' pace (all composes); `p4-host-check` and `full-host-check` equal. Old and new `render.c` with random
    ticks (400 runs of 40,000: pans, rooms, banners, objects moved, the queue full): each compose reads the same as
    with nothing put off; of 13 deliberate errors 9 found, the other 4 only draw more. On the C64 0 pixels differ at 151, 355
    and 1495, and the VIC-II states are equal in each of the nine pan pictures; 5 of 5 live presses drawn in the next
    tick; the 6502 stack 58 bytes free, as before. No playthrough moves an object while something waits: a build that always
    draws first there was equal too (PC: both playthroughs, 10,900 times each; C64: ticks 667, 2621, 2654). The late
    stretches' traces equal through 28,608, 49,314 and 63,946, their pictures equal (30 each).
  - **Still unseen:** the actors' capture and the key, 37 s: made every 3rd tick, before `motion_skip` decides. (Done: the
    next entry.)

- **Whether a picture is shown is decided before its actors are drawn (2026-12-23, `src/gfx/compose.c` `motion_skip`; the
  user's choice: some pictures come a few ticks earlier or later).**
  - **Why:** in ticks 1–1500 the actors were drawn and the key made for 505 composes, of which 113 showed a picture: 37 s for
    nothing.
  - **How:** `gfx_actors_begin` asks `motion_skip` first. A skipped compose sets `gfx_capSkip` (no actors, the draw queue
    waits) and `gfx_pace` to `GFX_PACE_SKIP`, so `gfx_composes` is false and the compose's bank is not copied in. The rules
    are as before: up to `MOTION_RUN` in a row, and text, verbs, layout, palette and banners show at once. New: a full
    redraw to come in the tick is not skipped.
  - **What differs:** without the actors it is not known whether anything moved, so a still picture's composes are skipped
    too. One that finds nothing changed starts the count again, as one shown does; after a click it does not, until
    something shows. The longest gap stays 15 ticks.
  - **Pictures (PC, whole playthroughs):** Practice 5,584 → 5,537, Expert 5,328 → 5,279; the actors drawn for 23,581 → 6,175
    composes (Practice). From a click to its response 0.39 ticks, as before. After 12 or more still ticks a movement shows
    after 1.5 ticks on average (2.4 before); a change of any kind after 7.1 (6.7).
  - **C64, ticks 1–1500: 450.0 → 416.7 s** (113 pictures, as before; 108 of them at the same tick). Ticks at full speed
    (0.1 s): 558 → 721 of 1,499. The bank copied in every tick grew by 250 bytes. The heap is unchanged (game 11,049, gametest
    10,596, p4 13,223).
  - **Late in the game**, test builds at the game's pace and skips, 300 ticks each: 86.7 / 129.7 / 187.6 → 81.2 / 120.6 /
    181.6 s (19 / 20 / 38 → 18 / 20 / 38 pictures). The usual test build skips none, so it gains nothing there: 136.6 /
    221.0 / 290.0 → 136.5 / 221.1 / 290.0 s, the engine before 63647 17,716 → 17,752 s (the larger bank, 0.5 ms a tick).
  - **Tried, not taken:** the count not started again by a compose that finds nothing changed (5,749 pictures, 7,642 composes
    with actors: no sooner after a still picture), or started at 1 to 3 (5,608–5,699 pictures).
  - **A cc65 2.19 bug met:** `x != (a && b && c)` compares with a byte never set (`cmp ptr1+1`). No other function has it
    (the compiled code searched for scratch bytes read and never written); `motion_skip` uses ifs.
  - **Checks:** both playthroughs' traces equal on the PC; every picture (5,537 and 5,279) equal to the old code's
    composing at the same ticks, actors always drawn; `p4-host-check` and `full-host-check` equal. 104 random games of
    70,000 ticks (clicks, keys, pauses; in 12 also the palette and the layout changed alone): no text, verb, layout or
    banner waited, never more than 4 skips in a row, the pictures and traces equal to the old code's; of 17 deliberate
    errors 13 found, the other 4 leave out a check that repeats another or never happened. On the C64 0 pixels differ at
    151, 355 and 1495, and the VIC-II states equal the PC's there and at 325, 1450 and 1480; 5 of 5 live presses drawn in
    the next tick; `game-disk-check`'s VIC-II state equal; the 6502 stack 62 bytes free to tick 4,900. The late stretches'
    traces equal through 28,608, 49,314 and 63,946 and their pictures equal (30 each), in the usual build to loomrt's, at
    the game's pace to the PC's.

- **The actors' pictures painted straight into big memory (2026-12-23, `src/gfx/compose.c` `pics_make`, `src/p4/apic.s`,
  `src/p4/spx.s`).**
  - **Why:** in ticks 1–1500 (416.7 s) the actors' pictures and sprites took 42 s: about 53 ms for each picture not known
    from before (eight bank copies in it) and 0.45 ms a pixel, 20 ms a packed sprite.
  - **The picture is stored by columns now,** as the cels are: `w` columns of `h` pixels (16: transparent), then for each
    sprite its 16 colour counts and its record. A cel's column is unpacked in memory and goes to its place in one transfer;
    under the z-plane, or over another cel, what is there is read first. No slices, no walk states kept between
    them (`cwalk.s`, `BIG_CST`: gone).
  - **Three passes, each in one bank, called by a small resident function (`compose_actors`):** `compose_sprites` finds the
    actors that are as in the last compose, `pics_find` looks in the picture cache, `pics_make` copies or paints. The keys
    are compared where they are, by the REU's verify command.
  - **The sprites:** packed from columns with a table a pixel's place; a kept one goes from big memory straight to its block
    under the I/O area. `spx.s` is in a bank now, not resident.
  - **The picture cache:** its key and search in assembly (21 → about 9 ms a look), and pictures from 100 pixels on (200 before):
    hits in Practice 3,522 → 5,061. The places of the last 16 costumes in the REU are kept: 4 were too few (57 looks at 24 ms
    each in ticks 1–1500, now about 13).
  - **C64, ticks 1–1500: 416.7 → 386.2 s;** the actors' passes 42 → 15.6 s. A picture made: about 15 ms and 0.1 ms a pixel
    (490 pixels: 67 ms).
  - **Late in the game**, 300 ticks each: at the game's pace and skips 81.2 / 120.6 / 181.6 → 77.8 / 115.0 / 161.0 s;
    the usual test build 136.5 / 221.1 / 290.0 → 117.9 / 179.2 / 234.3 s.
  - **The heap grew:** game 11,049 → 11,439, gametest 10,596 → 10,986, p4 13,223 → 13,621.
  - **The engine in the test build is 1 ms a tick slower** (3,000 ticks without composes: 763.0 → 766.1 s) with the same
    banks and loads. Probably because `G` moved within its page, so more indexed reads cross one (not proven). The game's ticks without a picture did not
    get slower (94.5 → 93.6 s over 412 of them). An idea for later: choose `G`'s place.
  - **Checks:** every picture of both playthroughs equal to the code before it on the PC, at the game's pace (5,537 and 5,279)
    and composing each tick (70,160 and 70,071); the traces too; `p4-host-check` and `full-host-check` equal. 40 random
    games of 70,000 ticks (12 with the palette and the layout changed alone, 12 with a cache of 8 pictures): all equal; of 9 deliberate errors
    in the cache 8 found, the other leaves out a case that cannot come (entries are taken in turn). The
    assembly in a 6502 and REU simulator against the C: 32,000 random cases (94,000 cels: mirrored, over others, under the
    z-plane, cut at each edge), 0 wrong, 16 of 16 deliberate errors found. On the C64 0 pixels differ at 151, 355 and 1495, and
    the VIC-II states equal the PC's there and at 325, 1450 and 1480; 5 of 5 live presses drawn in the next tick;
    `game-disk-check` equal; the 6502 stack 60 bytes free to tick 4,900 (62 before), the C stack 319 of 512 used at most. The late
    stretches' traces equal through 28,608, 49,314 and 63,946 and their pictures equal (30 each), in the usual build to
    loomrt's, at the game's pace to the PC's.

- **Faster room entry (2026-12-23, `src/gfx/compose.c` `room_ready`, `frame_rows`, `src/p4/plat.c` `big_load`,
  `src/lib/unlz.s`, `tools/mkdisks`).**
  - **Why:** in ticks 1–1500 (386.2 s) the nine room changes took 108 s, 5 ticks each: the disk 22 s, the first full
    picture 21 s, unpacking 14 s, checksums 8 s, sorting the room's cells by rows 8 s, the rest scripts and loading.
  - **The first picture redraws only what changed.** A room change made all 25 rows again, though the 7 under the room stay
    the same. Now another background colour marks the room's rows, another palette the rows with a box or a letter
    of a changed colour; only another layout marks them all.
  - **The disk has the background as the game keeps it** (cells by rows, then the z-plane by columns): nothing is sorted
    at the entry. **The disks changed: the program and both disks belong together.** Still two, with one swap a
    playthrough; free blocks 469 → 471 and 249 → 412.
  - **The checksum of backgrounds and objects is of the packed bytes** (about a third as many).
  - **The last four rooms stay unpacked in the REU:** of the 177 room entries of Practice 83 are to one of them. No load at
    all then, nor for a verb picture from one of them.
  - **The unpacker copies runs of 6 bytes and more by the REU:** 24.5 → 14.2 cycles a byte for backgrounds. It is in the
    resource loader's bank, with a copy in `big_load`'s; the start-up has one of its own. The disk checks and the browser
    keep plain loops. A block is unpacked in place, without the detour through the scratch buffer.
  - **C64, ticks 1–1500: 386.2 → 342.9 s** (the redraw −16.1, the disk format, checksum and kept rooms −22.5, the unpacker
    −4.7). The nine room changes 107.7 → 66.4 s: back to a room known 8.1–9.0 → 2.5–3.8 s, a new one
    9.7–19.4 → 6.3–15.2 s.
  - **Late in the game**, 300 ticks each without a room change: about as before. At the game's pace and skips 77.8 / 115.0 /
    161.0 → 78.0 / 111.8 / 161.1 s; the usual test build 117.9 / 179.2 / 234.3 → 117.9 / 179.2 / 236.9 s (the last 1% slower:
    not looked into).
  - **The heap grew by 174 bytes:** game 11,439 → 11,613, gametest 10,986 → 11,160, p4 13,621 → 13,795.
  - **What is left of a new room's time:** the disk (22 s over the nine), the scripts (14 s), the bitmap (4 s),
    unpacking (4 s), checksums (3 s).
  - **Checks:** every picture of both playthroughs equal to the code before it on the PC, at the game's pace (5,537 and
    5,279) and composing each tick (70,160 and 70,071); the traces too; `p4-host-check` and `full-host-check` equal. 38
    random games of 70,000 ticks, with the palette or the layout changed alone about 9,000 times each, 32 of them also
    with a banner's colours changed and verb pictures of the last rooms drawn: all equal. Of 20 deliberate errors 15
    found; the other 5 show nothing (the room's rows are marked twice over; four only change which place a room is
    loaded into). The unpacker in a 6502 and REU simulator: 11,124 streams, each packed resource of the disks among
    them, equal in both versions, nothing written outside. `disks-check` and `loader-check`: 764 resources fine; the
    browser's screenshots show the rooms as before (three name the other disk; else only the raster's timing, as between
    two runs of one browser). On the C64 0 pixels differ at 151, 355 and 1495; 458 at 1331, the same ones as before; the
    VIC-II states equal. 5 of 5 live presses drawn in the next tick; `game-disk-check` as before (its 7 pixels are
    older); the 6502 stack 62 bytes free to tick 4,900, the C stack 319 of 512 used at most. The late stretches' traces
    equal through 28,608, 49,314 and 63,946 and their pictures equal (30 each), in the usual build to loomrt's, at the
    game's pace to the PC's.
  - **Found on the way:** the phase 3 test program (`p3.prg`) has not built since the bank copies' change of
    2026-12-22 (its older plan lacks functions, and `vars.s` is there twice). Its PC check passes.
- **The phase 3 test program builds again (2026-12-23, `Makefile`, `src/engine/boxgeo.s`).**
  - **Why it failed:** its own overlay plan was from before the engine's assembly, so functions without a place landed in the bank
    before them (`ovlsplit.py` stops there) or filled banks up; and the engine's `.s` files were linked unsplit, so `vars.s`'s
    functions were there twice.
  - **Now it takes the p4 build's plan and placements,** so what builds p4 builds it too. Its own plan
    (`overlays.plan`, `src/p3/overlays.extra`) and `make ovlplan` are gone. `boxgeo.s` names the segment before each function.
  - **The game, the test build and p4 are byte for byte the same.** The heap of `p3.prg`: 29,187 bytes.
  - **Checks:** `p3-check`: the C64's trace equals loomrt's through frame 7100 (1,744 s of C64 time, the C stack 284 of
    512 used); `p3-heap-check`: equal with that heap and AddressSanitizer; `p3-host-check` equal.

### 9. Real hardware

1. **The machine:** a PAL C64 (or C64C) with:
   - a joystick;
   - a 1581, or a device that emulates one closely enough for the drive-side fast loader (it runs 6502
     code inside the drive);
   - an REU of at least 2 MB: a 1750 XL-type expansion, or the REU of an Ultimate cartridge.
2. **Check:**
   - Boot, play to the first room change, and save and load.
   - Compare the timing with VICE's C64 time.

### 10. Later: a stock C64 without the REU (phase 9)

This is LOOM64PORT.md's original goal: overlays and resources from disk instead of the REU, and the heap
and code budgets of 13.4.

## Order

1. **First:** steps 1 → 2 give something to play by hand in VICE, slowly and without sound.
2. **Then:** 3, 4 and 5, in any order, then step 6, the end-to-end game.
3. **Alongside:** step 7 grows with every step.
4. **After the end-to-end game:** step 8, the speed. Then step 9 (hardware) and step 10 (stock C64).

## Open questions

None for now; the user's answers are under Decisions.
