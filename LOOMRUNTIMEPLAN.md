# LOOM RUNTIME PLAN — a minimal C + raylib runtime for Loom (DOS / EGA)

Goal: a small, portable runtime written in C with raylib. It runs the **original, user-supplied** Loom
DOS/EGA data files (`00.LFL … 99.LFL`). The runtime ships **no game assets**. It is built by
taking only the parts of ScummVM's SCUMM engine that this one game variant uses.

### Decisions (settled 2026-12-02)

| # | Question | Decision |
|---|---|---|
| 1 | License | **GPLv2-or-later.** Porting from ScummVM is allowed and preferred over a clean-room rewrite. |
| 2 | Copy protection | **Skip.** Always redirect room 69 script 201 → 205; no option needed. |
| 3 | Sound | **PC speaker first** (`Player_V2` port, WA blocks). AdLib (`Player_AD` + OPL) is a later, optional phase. |
| 4 | Behaviour | **Keep ScummVM's minor bug fixes** (`kEnhMinorBugFixes`, and timing fixes that correct real bugs). Drop UI/UX and visual "enhancements". |

---

## 1. Target identification (verified)

| Item | Value | Source |
|---|---|---|
| Game | Loom, English, DOS, EGA (Lucasfilm Games, 1990) | `00.LFL` md5 `28ef68ee3ed76d7e2ee8ee13c15fbd5b`, size 5748 → `scumm-md5.h:161` |
| ScummVM entry | `{"loom","EGA","ega",GID_LOOM, version 3, …}` | `detection_tables.h:187` |
| Engine class | `ScummEngine_v3old` (because not `GF_OLD256`) | `metaengine.cpp:488-493` |
| Class chain | `ScummEngine → _v5 → _v4 → _v3 → _v3old` | `scumm_v3.h`, `scumm_v4.h`, `scumm_v5.h` |
| Feature flags in effect | `GF_SMALL_HEADER`, `GF_OLD_BUNDLE`, `GF_16COLOR`, `GF_USE_KEY` | `scumm.cpp:575-635` |
| File naming | `%02d.LFL`, room N = file N | `detection_tables.h:467` |
| Encryption | every LFL is XOR `0xFF`, **except** `99.LFL` (charset, read with plain `File`) | `file.cpp:367`, `resource_v3.cpp loadCharset` |
| Sound (ScummVM, AdLib selected) | `Player_AD` (original AdLib driver port), OPL2 | `scumm.cpp:2560-2568` |
| Sound (ScummVM, PC speaker selected) | `Player_V2` (PC speaker, WA block) — **first target here** | `scumm.cpp:2552-2553` |
| Data size | 75 files, ~2.2 MB in total | `originalLoom/` |

Checked against the actual files: after XOR, `00.LFL` starts with magic `0x0100` and 1000 global objects.
`01.LFL` room header gives width 320, height 144, IM offset `0x135`, 53 objects. The XOR'ed `01.LFL` is
byte-identical to `extracted/lfl_decoded/01.LFL`.

---

## 2. Feasibility evaluation

**Verdict: feasible, and a good fit. Expect a medium-sized project (~10–15 k lines of C), not a weekend hack.**

Reasons it is feasible:

1. **One variant, one code path.** ScummVM's 46 k-line SCUMM core (only the files Loom touches) is mostly
   branches for other games, versions and platforms. Loom EGA takes one branch at each fork: v3old resources,
   EGA strip decoder, classic costumes, v3 boxes, CharsetRendererV3, and Player_V2 (PC speaker) or Player_AD (AdLib).
2. **Small data.** 2.2 MB fits in memory. The whole ScummVM resource manager (LRU expiry, locking, heap
   accounting) can be replaced by "load every file at startup, XOR once, keep pointers".
3. **Fixed screen model.** 320×200, 16 EGA colors, no scaling, no true color, no CJK, no Mac/Towns/PCE paths.
4. **The bytecode is the game.** Loom's unusual UI is mostly implemented *in SCUMM scripts*, not in the
   interpreter: the distaff, the notes, the drafts, practice/expert text and the object-image "verbs". The
   runtime only has to run the v3 opcode set faithfully.
5. **Good references exist:** ScummVM source (authoritative), your earlier analysis (partly), and ScummVM
   itself as a **differential test oracle** (see §8).

Main risks:

| Risk | Severity | Mitigation |
|---|---|---|
| **License.** A port that copies or translates ScummVM code is a derivative work of GPLv2+ code. | Resolved | **Decided:** release the runtime under **GPLv2-or-later**. Keep the ScummVM copyright headers in the ported files. raylib (zlib) is compatible. Choose an OPL core with a compatible license (§6.8). |
| Timing fidelity: cutscenes are synced to the music via `VAR_MUSIC_TIMER`; walk and animation speed come from the 60 Hz jiffy clock | Medium | Port `scummLoop` timing and the sound player's music timer (`Player_V2Base`, later `Player_AD`) exactly; compare traces against ScummVM. |
| Hidden engine behaviour: workarounds, script bug fixes, "enhancements" scattered across files | Medium | Inventory every `GID_LOOM` branch (≈190 hits, §5) and decide per item. |
| OPL emulation accuracy | Low (deferred) | PC speaker ships first; AdLib comes later with a proven OPL core. |
| PC-speaker music timer drives cutscene sync | Medium | Port `Player_V2Base` timing exactly (`_isV3Game` → `_music_timer`, `player_v2base.cpp:386`), then compare against ScummVM run with `music_driver=pcspk`. |
| Opcode semantics differ subtly between v3/v4/v5 | Medium | Run the opcode-coverage scan first (§8, Phase 0). Port only the opcodes the game uses, straight from ScummVM. |
| Save/load UI is script driven (room 70) | Low | Port `o4_saveLoadGame` semantics with your own file format. |

What makes Loom "run differently" from other SCUMM games (and what the runtime must handle):

- **No verb bar or inventory UI.** Interaction is clicking objects and playing 4-note *drafts* on the distaff.
  The verbs are **object images drawn as verbs** (`verbs.cpp drawVerbBitmap`, `GF_OLD_BUNDLE` path in
  `findVerbAtPos`/`checkExecVerbs`).
- **Mouse cursor built from charset glyphs.** `redefineBuiltinCursorFromChar` / `…Hotspot`
  (`cursor.cpp:862-935`) is Loom-only.
- **Note glyphs and special text shadows.** Charset chars 16–23 are notes. Loom v3 has its own shadow mode:
  `(_color & 0x40) ? outline : (_color & 0x80) ? normal : none` (`charset.cpp:890-892`).
- **Music-synced script timing.** `VAR_MUSIC_TIMER` (var 14: v3old uses `ScummEngine_v5::setupScummVars` → `ScummEngine::setupScummVars`, `vars.cpp:50`) is
  driven by the active player's `getMusicTimer()` (`Player_V2Base` for PC speaker, `Player_AD` for AdLib), scaled by `getTimerFrequency()/240` (`sound.cpp:2206-2228`).
- **Bit variables share word-variable memory** in v3: bit `var & 0xF` of `_scummVars[(var>>4)&0xFF]`
  (`script.cpp:633-647`, `776-790`).
- **Copy protection** (draft-identification screen): ScummVM skips it by redirecting room 69 script 201 → 205
  (`script_v5.cpp:2958-2961`). The LucasArts Classic re-release did the same.
- **Save/load lives in room 70**, driven by `o4_saveLoadGame` (`script_v4.cpp:410-545`), with save names
  taken from `STRINGID_SAVENAME1_LOOM` strings.

---

## 3. What to take vs. what to drop

### Take (Loom EGA DOS path only)

| Subsystem | ScummVM source to port (Loom EGA path only) |
|---|---|
| Index / resources | `resource_v3.cpp` (`ScummEngine_v3old::readIndexFile`, `readResTypeList`, `ScummEngine_v3::loadCharset`); the `GF_OLD_BUNDLE` branches of `resource.cpp loadResource`; `readSoundResourceSmallHeader` (`sound.cpp:2054`, OLD_BUNDLE branch); `file.cpp` XOR |
| Room setup | `room.cpp` `ScummEngine_v3old::setupRoomSubBlocks` / `resetRoomSubBlocks`, `startScene` |
| Objects | `object.cpp` (`ScummEngine_v3old::resetRoomObjects`, `getObjectIndex`, states, owners, classes, `drawObject`, `findObject`) |
| Scripts / VM | `script.cpp` (slots, `runScript`, `runObjectScript`, `readVar`/`writeVar`, `getVerbEntrypoint` OLD_BUNDLE path `objptr+17`, cutscenes, freeze, sentence), `script_v5.cpp` table, `script_v4.cpp` overrides, `script_v3.cpp` overrides |
| Main loop | `scumm.cpp` `scummLoop`, timers, `VAR_TIMER_NEXT`, `processInput`, room-change logic; `vars.cpp` `setupScummVars` (v3/v4/v5 indices) + `resetScummVars` Loom bits |
| Graphics | `gfx.cpp`: virtual screens, `drawStripEGA`, z-plane mask decode (`GF_SMALL_HEADER && GF_16COLOR`), `redrawBGStrip`, dirty-strip tracking, `drawBox`, `dissolveEffect`/`transitionEffect`, `fadeIn`/`fadeOut`; `camera.cpp` (v3/v4 camera); `palette.cpp` (EGA 16, `setPalColor`, shadow palette, `_roomPalette`) |
| Actors | `actor.cpp` (`Actor`, `Actor_v3` walking: `walkActor`, `findPathTowardsOld`, `setDirection`, `animateActor`, talk), `boxes.cpp` (old 8-byte boxes, box matrix, `getNextBox`, `checkXYInBoxBounds`, `adjustXYToBeInBox`, `o3_setBoxFlags`) |
| Costumes | `costume.cpp` + `base-costume.cpp` (`ClassicCostumeRenderer`, `ClassicCostumeLoader` for format `0x58`/`0x59` 16-color, `byleRLEDecode`, `procC64`/`procPCE`/AMIGA **excluded**) |
| Text | `charset.cpp` `CharsetRendererV3`, `string.cpp` (`CHARSET_1`, `convertMessageToString`, `printString`, `drawString`, the `0xFF`/`0xFE` escape codes, `_haveMsg`, `VAR_HAVE_MSG`, talk delay) |
| Verbs & input | `verbs.cpp` (`verbOps`, `drawVerb`, `drawVerbBitmap`, `findVerbAtPos`, `checkExecVerbs`, `runInputScript`), `input.cpp` (mouse, keys, Esc → cutscene override, space → pause), `cursor.cpp` (Loom char cursors) |
| Sound | **1.0:** `players/player_v2base.cpp` + `player_v2.cpp` (PC-speaker part); `sound.cpp` queue, `isSoundRunning`, `updateMusicTimer`. **Phase 8:** `players/player_ad.cpp` (≈1200 lines) + an OPL2 emulator |
| Save/load | `o4_saveLoadGame`, `o4_saveLoadVars`. Write **your own** compact binary format; do not port `saveload.cpp`/`Serializer`. |

### Drop entirely

- All other versions and games: v0–v2, v6–v8, HE (`he/`), `akos`, `bomp`, `nut_renderer`, `smush/`, `insane/`, `imuse_digi/`.
- **iMUSE** (`imuse/`), MT-32/GM MIDI, `midiparser_ro.cpp`: Roland Loom needs `82–85.LFL`, which are not present.
  Also drop CMS, PCjr, Tandy, the CD-audio (`soundcd.cpp`) replacement Overture, and Mac sound.
- Platforms: Mac (`macgui/`, `gfx_mac.cpp`, `CharsetRendererMac`), FM-Towns, PC-Engine, Amiga, NES, C64, Apple II GS.
- Render modes: CGA, Hercules, Amiga-palette, Mac B/W, EGA dithering for 256-color games.
- ScummVM framework: `OSystem`, `Engine`, `MetaEngine`/detection, GMM, `ConfMan`, debugger, ScummVM GUI dialogs,
  `gfx_gui.cpp` original-menu recreation (re-implement a tiny pause/text-speed banner instead), TTS, keymapper,
  `Common::` containers, the resource manager's expiry/locking, mutexes (use the raylib audio-callback lock only).
- "Enhancements" (`enhancementEnabled(kEnh…)`): **decided — keep `kEnhMinorBugFixes`** (and timing bug fixes);
  drop `kEnhUIUX`, `kEnhVisualChanges` and the other extras, such as the Ctrl-D drafts menu. In the C code these
  fixes are unconditional (no enhancement flags).
- For the first release, also drop `Player_AD`, the OPL emulator, `audio/` and the mixer. Only the PC speaker is
  built (decision 3).

---

## 4. Proposed runtime architecture (C99 + raylib)

```
loomrt/
  src/
    main.c          raylib window, 60 Hz jiffy clock, frame pacing, scaling (320x200 → window)
    platform.c/.h   thin layer: input events, audio stream, file open (user data dir), save dir
    res.c/.h        load + XOR all LFLs, parse 00.LFL index, lookup (room/costume/script/sound/charset)
    vm.c/.h         script slots, vars (word/bit/local/room), fetch/decode, scheduler, cutscene/freeze stacks
    opcodes.c       v5 table + v4/v3 overrides, ONLY opcodes used by Loom (generated list, §8)
    room.c          startScene, room sub-blocks, entry/exit/local scripts, objects of the room
    object.c        object table (global state/owner/class), OC parsing, drawObject, hit-testing
    gfx.c           virtual screens (main/text/verb), EGA strip decoder, z-planes, dirty strips, transitions
    camera.c        scrolling, camera follow
    actor.c         actors, walking, directions, talk anim, sorting, draw
    boxes.c         walk boxes, box matrix, path finding
    costume.c       classic costume loader + renderer (16-color EGA)
    charset.c       V3 charset renderer, shadows/outline, message escape decoding, string resources
    verbs.c         verb slots, object-image verbs, click → input script
    cursor.c        charset-glyph cursors, hotspots, cursor state
    sound.c         sound queue, music timer, start/stop/isRunning
    player_spk.c    port of Player_V2Base + Player_V2 (PC speaker only)  — release 1.0
    player_ad.c     port of Player_AD                                   — Phase 8, optional
    opl/            Nuked-OPL3 (LGPL-2.1+)                              — Phase 8, optional
    save.c          own save format
    loom_fixes.c    Loom-specific script workarounds, always on (copy-protection skip, room 32/38 fixes…)
  tools/
    lfl_dump.c      index/resource lister (replaces python tools; also the test oracle feed)
    opscan.c        static opcode coverage over all scripts (global, local, entry/exit, object verbs)
    disasm.c        v3 disassembler built from the same opcode table
```

Design rules:
- **No dynamic resource management.** After XOR, keep the resources as `const uint8_t *` slices into
  per-file buffers. ScummVM's `getResourceAddress` becomes an array lookup.
- **State is one struct** (`LoomState`): vars, bit vars, slots, actors, objects, verbs, camera, palette,
  string resources, sound state. Saving writes this struct versioned field by field; it also serves as the
  trace oracle.
- **Platform isolation.** Only `main.c`/`platform.c` include raylib. The core is pure C99 and testable
  headless, so it can run with no window in the trace tests.
- **Rendering:** the core produces an 8-bit indexed 320×200 framebuffer. The platform layer converts it via
  the EGA palette to an RGBA `Texture2D` (`UpdateTexture`) and draws it scaled (integer or aspect-correct
  320×240).
- **Audio:** a raylib `AudioStream` with a callback (`SetAudioStreamCallback`) pulls samples from the PC-speaker
  generator (later optionally the OPL emulator). The player's tick runs inside the callback at its native rate. `getMusicTimer()` is read on
  the game thread under a small lock (or atomically).
- **Timing:** the engine counts in 60 Hz "jiffies". Port `scummLoop`'s delta handling and `VAR_TIMER_NEXT`
  waiting exactly (`scumm.cpp` `waitForTimer`, `getTimerFrequency`). Drive it with a fixed-step accumulator
  from `GetTime()`.

---

## 5. Inventory of Loom-specific engine branches

`grep -n GID_LOOM engines/scumm` gives ≈190 hits. Only these apply to **DOS EGA v3**:

| Location | What | Decision |
|---|---|---|
| `script_v5.cpp:2958` | copy protection: room 69 script 201 → 205 | Keep, always on (decision 2) |
| `script_v5.cpp:1094` | room 32 object 540/541 state bug (EGA v3) | Keep (minor bug fix) |
| `script_v5.cpp:1234` | room 38 obj 623 → 609 (DOS/Amiga/ST v3) | Keep |
| `script.cpp:751` | script 44 fire-anim speed via `VAR_TIMER_NEXT` | Keep (timing fix) |
| `script_v3.cpp` `o3_waitForActor` | is a NOP in Loom | Keep as NOP |
| `script_v4.cpp:416,466,504` | save room 70, `STRINGID_SAVENAME1_LOOM` | Keep |
| `vars.cpp:793-799` | `VAR(39)=80` sound count, `VAR_HEAPSPACE=1400` | Keep (scripts read these) |
| `vars.cpp:860-908` `setSoundCardVarToCurrentConfig` | `VAR_SOUNDCARD`: 0 = PC speaker, 3 = AdLib (4 is the MIDI/Roland default) | Set **0** while only the PC speaker exists; 3 once AdLib lands. Scripts branch on it. |
| `charset.cpp:890` | Loom v3 shadow/outline modes | Keep |
| `string.cpp:1137` | no talk anim when message buffer empty | Keep |
| `string.cpp:209` | copyright glyph replacement (text-to-speech only) | Drop |
| `cursor.cpp:862-935` | cursor from charset | Keep |
| `gfx.cpp:1878` | flashlight offset (+4,−12) | Keep if the flashlight is used (check the opcode scan) |
| `gfx.cpp:4965` | dissolve effect: EGA uses the default branch | Keep the default branch only |
| `input.cpp:442` | right button is *not* Esc in Loom | Keep |
| `input.cpp:1246` | Ctrl-D drafts menu (enhancement) | Drop (UI/UX enhancement, decision 4) |
| `scumm.cpp:2908` | room 70 loop delta = 3 (UI/UX enhancement) | Drop (decision 4) |
| everything else | PCE, FM-Towns, Mac, CD/v4, Hebrew, Chinese | Drop |

Also review the `applyWorkaroundIfNeeded` resource patches (`resource.cpp`) for Loom EGA entries.

---

## 6. Component notes and data formats

### 6.1 Resource files
- Every `NN.LFL` (N ≠ 99): XOR `0xFF` the whole file. It is then a chain of `[u16LE size incl. header][payload]`
  chunks; the first chunk is the room. Note: ScummVM's v3old `_resourceHeaderSize = 4`.
- `00.LFL` (after XOR): `u16 magic 0x0100`, `u16 numGlobalObjects (1000)`, `numGlobalObjects × 4` bytes of
  object owner/state/class data (`readGlobalObjects`). Then 4 directories, each
  `[u8 n][n × u8 file][n × u16LE offset]`, for rooms (100), costumes (200), scripts (200) and sounds (80).
  `0xFFFF` = absent. In the room directory the file bytes are skipped; room N is file N.
- `99.LFL`: charset 0, **not XOR'd**. `u16 size` then data (`loadCharset`).
- `86.LFL`, `87.LFL` and other high numbers are ordinary room files of the game.

### 6.2 Room header (v3, relative to chunk start incl. size word)
- `+4` u16 width, `+6` u16 height (144), `+0x0A` u16 IM00 (background SMAP) offset, `+20` u8 numObjects,
  `+21` box offset, `+23` numSounds, `+24` numScripts, `+0x19` u16 exit script offset, `+0x1B` u16 entry
  script offset. Object image/code offset tables start at `+29`.
  ⚠ The v1/NES layout in `loomanalysis/roomResources.md` uses `+0x18/+0x1A`. That is **not** v3.
- Background: SMAP of `width/8` strips, decoded by `drawStripEGA`. The z-plane offset is `ptr + READ_LE_UINT16(ptr)`
  in the 16-color small-header path (`gfx.cpp:2268`).

### 6.3 Objects (OC blocks, v3)
- See `loomanalysis/scriptResources.md` "V3 and V4 Object Scripts" (consistent with ScummVM). The verb table
  starts at `objptr + 17` for `GF_OLD_BUNDLE` (`script.cpp:207`). Entries are `(u8 verb, u16 offset)`, ending
  with 0; verb `0xFF` = default.

### 6.4 Scripts / VM
- Opcode table = `ScummEngine_v5::setupOpcodes`, then the v4 overrides (`drawObject`, `pickupObject`,
  `oldRoomEffect`, `ifState`/`ifNotState`, `saveLoadVars`, `saveLoadGame`), then the v3 overrides
  (`setBoxFlags` 0x30/0xB0, `waitForActor` 0x3B/0xBB, `waitForSentence` 0x4C).
- Variable encoding: `0x8000` bit-var (v3: packed into word vars), `0x4000` local, `0x2000` indirection, else global word.
- Script types: global (`rtScript`), local (room, id ≥ 200), entry/exit (`kScriptNumENCD/EXCD`), object verb
  scripts. Cutscene stack, override (Esc), freeze counts, pended (nested) slots.

### 6.5 Graphics
- Screen 320×200. Main virtual screen: 144 rows of the room plus the verb/text area below (Loom's distaff).
  Text is drawn through a separate text surface. Port ScummVM's virtual-screen split (`initScreens`) as it is
  used for v3.
- Dirty-strip redraw (`gdi.updateDirtyScreen`) can be replaced with a full redraw every frame. The
  framebuffer is tiny, but **draw order must stay the same**: background → objects → actors (by y) → masks → text.
- Palette: fixed 16 EGA colors plus room palette remaps / shadow palette (`setPalColor`, `roomOps`).

### 6.6 Costumes
- Classic costume format `0x58`/`0x59` (16 colors), mirror bit, limbs, anim commands, `byleRLEDecode`.
  The renderer handles z-plane masking against the room z-buffer and actor palette (`setActorColor`).

### 6.7 Text
- `CharsetRendererV3`: 8-pixel-tall glyph bitmaps, per-char width table. Message escapes (`0xFF xx`: newline,
  keepText, wait, int/verb/name/string insertion, color, sound) come from `string.cpp`. Talk delay is driven by
  `VAR_CHARINC`/`_talkDelay`.

### 6.8 Sound
- With `GF_OLD_BUNDLE`, a sound resource is a **WA** block (PC speaker, `u16 size` + data) followed by an
  **AD** block (AdLib) (`sound.cpp:2078-2088`). With the PC speaker selected, ScummVM keeps **only the WA
  block** as the sound resource (`sound.cpp:2127-2130`). Do the same at load time.

**First target: PC speaker (`player_v2.cpp` + `player_v2base.cpp`, ≈ 600 relevant lines)**
- Port `Player_V2Base`: channel state machine (`execute_cmd`, `next_freqs`, `nextTick`), sound chaining
  (`chainSound`/`chainNextSound`), and the v3 music timer (`_music_timer` when `_isV3Game`).
- Port `Player_V2`'s PC-speaker part only: `startSound` priority/restart logic (priority byte at
  `data + _header_len`), `stopSound`, `getSoundStatus`, `squareGenerator`, `generateSpkSamples`,
  `lowPassFilter`. Drop the PCjr/Tandy generator (`generatePCjrSamples`).
- Run `readBuffer` from the raylib `AudioStream` callback, protected by a mutex or a lock-free command queue.
- Music timer: `VAR(VAR_MUSIC_TIMER) = getMusicTimer() * getTimerFrequency() / 240` once per frame
  (`sound.cpp:2223`).
- `VAR_SOUNDCARD = 0`.

**Later (optional): AdLib.** Port `Player_AD` (music + up to 3 SFX channels, its own timer, `getMusicTimer`).
Keep the AD block at load time, set `VAR_SOUNDCARD = 3`, and make the choice of player a runtime option.
- OPL2 emulator options:
  - **Nuked-OPL3**: LGPL-2.1+, C, very accurate, slightly heavier.
  - ScummVM's DOSBox `dbopl`/`mame`: GPL, C++, would need translating to C.
  - **ymfm**: BSD-3, C++.

  Recommendation: **Nuked-OPL3** (plain C, drop-in, license OK with GPLv2+).

---

## 7. Status of the earlier material (`loomanalysis/`, `extracted/`)

| Item | Status |
|---|---|
| XOR 0xFF on all LFLs | ✅ Verified (decoded `01.LFL` byte-identical; index magic correct) |
| `99.LFL` not XOR'd | ✅ Consistent with ScummVM `loadCharset` |
| Index layout (README "LFL structure") | ✅ Matches `ScummEngine_v3old::readIndexFile` |
| Room header fields in README (+4 width, +6 height, +0x0A IM00, +20 numObjects) | ✅ Matches `setupRoomSubBlocks` |
| `rooms/*.png` via `drawStripEGA` port | 🟡 Plausible; useful as a visual check for `gfx.c` |
| `charset.md` V3 section | ✅ Consistent |
| `scriptResources.md` V3/V4 OC block | ✅ Consistent (verb table at +17 in OLD_BUNDLE) |
| `roomResources.md`, `LFL_Files.md` | ⚠ Describe **v1 / NES**; offsets differ from v3 (exit/entry at `0x19`/`0x1B`) |
| `costume.md` | ⚠ Describes the later "CO"/32-bit header format. Use ScummVM `ClassicCostumeLoader::loadCostume` instead. |
| `music.md`, `sounds/*.note` ("iMUSE/Roland stream") | ❌ Wrong for this target. The default DOS path is WA + AD blocks played by `Player_AD`; Roland applies only with MT-32 and the missing `82–85.LFL`. |
| `scripts/*.dis` | 🟡 Unverified opcode table; regenerate with `tools/disasm.c` |
| `virtualmachine.md` | 🟡 Generic v5/v6 description; v3 bit-var packing is not covered |
| README "Interplay DOS 1993" | ❌ The game is Lucasfilm Games, 1990 |

---

## 8. Implementation phases

Each phase ends with something runnable.

**Phase 0: tooling and ground truth (≈1 week)**
1. `res.c` + `tools/lfl_dump.c`: load and XOR everything, list all resources, check that the chunk chains tile each file.
2. `tools/opscan.c`: walk **every** script (global, local, ENCD/EXCD, every object-verb entry) with a
   length-decoding disassembler built from the ScummVM table. Output the exact set of opcodes and sub-opcodes
   (actorOps, roomOps, verbOps, stringOps, cursorCommand, …) Loom uses. **This defines the minimal VM.**
3. Build stock ScummVM with a **trace patch**: per frame, log the script slot, its PC, opcodes executed, and
   writes to vars, actor positions and the room. This is the differential-test oracle.

> **Status: DONE (2026-12-02).** Code in `loomrt/`; details in `loomrt/docs/PHASE0_FINDINGS.md`.
> - `lfl_dump`: all 73 data files tile exactly into chunks. The index has stale entries (17 costumes,
>   2 scripts, 1 sound) that point mid-chunk; the loader treats them as absent. No script references them.
> - `opscan`: 983 regions / 25,226 instructions decode with **0 errors, 0 bad jumps, 0 bad entries**.
>   Only **133 opcode bytes (≈85 handlers)** are used. There is **no sentence queue, no inventory, and no
>   text verbs** (only image verbs), so the VM and verb layer are smaller than §3 assumed.
> - Roland-only sounds (in the missing `82–85.LFL`) are always guarded by `VAR_SOUNDCARD == 4`,
>   which confirms that `VAR_SOUNDCARD = 0` is required.
> - Trace oracle: `loomrt/tools/scummvm-trace.patch` (format `loomrt/docs/TRACE_FORMAT.md`), built in a
>   detached worktree `../scummvm-trace` (SCUMM-only, with the event recorder). Traces are deterministic
>   with `--random-seed`. Headless boot reaches the proficiency menu with the copy protection skipped.
>   Record inputs with `--record-mode=record` and replay them with `playback` for deeper traces.

**Phase 1: static rendering (≈1 week)**
Room background + z-planes + object images in raylib, with a room viewer (arrow keys change rooms). Compare
against `extracted/rooms/*.png` and ScummVM screenshots.

> **Status: DONE (backgrounds, masks, object images).**
> - `src/gfx.c`: ports of `drawStripEGA`, `decompressMaskImg`, `drawStrip`/`decodeMask` (16-color, old bundle),
>   `drawObject` and `drawRoomObjects`/`drawRoomObject` (state and parent chain). Pure C, no raylib.
> - Facts confirmed in ScummVM: v3 always has `_numZBuffer = 2`, so there is one z-plane, at `smap + u16(smap)`.
>   An object image is a SMAP-format block (with its own z-plane) at `room + OBIM offset`. The state does not pick
>   an image (`getObjectImage`: old bundle → `ptr += 0`). The palette is the fixed 16-color EGA table, and
>   `_roomPalette` is the identity.
> - Objects with no image of their own (214 of 833, hotspots) repeat the next object's OBIM offset. They are
>   detected by checking that the strip table length matches the width (`LocalObject.hasImage`).
> - `build/roomcheck` (part of `make check`): all 73 rooms decode with 0 errors. 47 rooms have z-plane data.
>   All 619 object images decode with 0 errors. All 73 backgrounds match `extracted/rooms/room_NNN.png`
>   pixel-for-pixel (`--ref ../extracted/rooms`).
> - `build/roomview <data> [room]`: raylib viewer. ←/→ change room, A/D/wheel/right-drag scroll, O cycles
>   objects (off / engine rules / all), M toggles the mask overlay, B toggles object boxes, F fits the whole
>   room, click an object to print its details, S takes a screenshot. `--shot file.png` renders headless.
> - Not done yet: comparing with ScummVM screenshots. Every object's state is 0 at boot, so the engine rules
>   draw nothing until scripts set states. Real comparisons need ScummVM frame dumps of live scenes, which
>   belong in Phase 2 once the VM runs.

**Phase 2: VM core (≈2–3 weeks)**
Slots, vars, scheduler, the opcodes from Phase 0, room enter/exit, objects, strings and text. Milestone: the boot
script runs and the intro/Overture text and scene changes play. Without sound, `VAR_MUSIC_TIMER` is
temporarily driven by a fake timer.

> **Status: DONE (milestone reached, 2026-12-02).** About 6.5 k lines of C in `loomrt/src`.
> - Ports of `script.cpp` (slots, nesting, cutscenes/override, sentence, freeze, delays), every opcode Loom uses
>   (`opcodes.c`, a switch on the Phase 0 handler table), objects/classes/owners/states, `startScene` with ENCD/EXCD
>   and local scripts, boxes (coordinates, flags, closest point), actors (state, `adjustActorPos`, facing,
>   `animateActor`, talk scripts), the camera, verbs (text and image), and v3 text (`actorTalk`/`displayDialog`/
>   `stopTalk`/`drawString`, `CharsetRendererV3` with shadow/outline, `restoreCharsetBg` per virtual screen).
> - **Differential test.** `build/loomrun DATA --replay REF.trace` replays ScummVM's per-frame delta, input,
>   random numbers, music timer and `isSoundRunning` results (new `N` record). It then diffs the V/S/A/O/C/T records.
>   Boot plus the proficiency menu: **opcode-for-opcode identical** to ScummVM for every frame checked. With a click
>   on PRACTICE, it is identical up to frame 228. The first difference is at frame 229, where actor 3 walks in ScummVM
>   and is teleported by the Phase 2 walk stub.
> - Even with walking stubbed, the scene and text sequence matches ScummVM exactly: room 69 → 1 → 2 → 1 → 2 → 53 → 2,
>   the messenger's lines and Bobbin's lines. Only the frame timing differs.
> - The ScummVM trace patch gained `LOOM_INPUT` (scripted clicks/keys), `LOOM_FRAMES` and `LOOM_FAST`. Two ScummVM
>   settings matter for references: `--talkspeed=113` (otherwise ScummVM overrides the script's `VAR_CHARINC`) and
>   `--render-mode=ega` (`VAR_VIDEOMODE` = 13).
> - `build/loomplay DATA`: raylib player at the original pace. It shows rooms, objects, verbs, text and a
>   placeholder cursor. `make check` runs 1200 headless frames through the intro (`tests/practice.input`).
> - Stubs left for later phases: walking/pathing and costume decode/draw (Phase 3); real cursor images
>   (Phase 4); sound (done in Phase 5); save/load (Phase 6). Under
>   ScummVM's dummy audio driver, `VAR_MUSIC_TIMER` stays 0, so music-synced sections need a real audio device in
>   the reference run or the Phase 5 player.

**Phase 3: actors and costumes (≈2 weeks)**
Costume decode/render, walk boxes, pathing, talk animations, camera scrolling. Milestone: Bobbin walks and
the camera follows.

> **Status: DONE (milestone reached, 2026-12-03).**
> - `src/costume.c`: ports of `ClassicCostumeLoader` (load, `costumeDecodeData`, `increaseAnim(s)`) and the
>   unscaled `ClassicCostumeRenderer` path (`drawLimb`, `paintCelByleRLECommon`, `byleRLEDecode`, `skipCelLines`),
>   with z-plane masking from the walk box mask. These are GF_OLD_BUNDLE 16-color costumes:
>   `_baseptr` = chunk start, one palette byte, `_xMove/_yMove = -72/-100`.
> - `src/actor.c`: `Actor_v3` walking (`startWalkActor`, `walkActor`, `calcMovementFactor` with v3 `_stepX` and
>   `_facingXYratio = 3`, `actorWalkStep`, `findPathTowardsOld`), turning (`remapDirection`/`updateActorDirection`),
>   `startAnimActor`/`setDirection` costume decoding, `processActors` (y-sorted draw, then `animateCostume`), and
>   `getActorFromPos` (gfx usage bits).
> - `src/boxes.c`: `getNextBox` (v3 compressed matrix), `getGates`, `areBoxesNeighbors`, `createBoxMatrix`.
> - **Differential result:** PRACTICE followed by two clicks on the cliff (`tests/walk.input`). Over 2200 frames
>   the opcode stream and all V/S/A/O/C/T records are **identical** to ScummVM, including Bobbin's walk and the
>   camera scroll. Frames 240, 1400, 1530, 1600, 1800 and 2100 are **pixel-identical** to ScummVM's screen
>   (new `LOOM_SHOT` / `LOOM_SHOT_DIR` in the trace patch; compare with `loomrun --replay REF --ppm FRAME OUT`).
> - Simplifications: every visible actor is redrawn each frame (ScummVM redraws on `_needRedraw` and dirty
>   strips), and invisible actors in the room are not drawn. There is no flashlight mode yet (not reached so far).

**Phase 4: interaction (≈1–2 weeks)**
Verbs from object images, the distaff, input script, charset cursors, Esc override, pause. Milestone: play the
first island and spin drafts.

> **Status: DONE for the interaction layer (2026-12-03); the full first-island playthrough is still open.**
> - Cursors: `resetCursors`, `redefineBuiltinCursorFromChar` (charset 0 glyph), hotspots, `animateCursor`
>   colour cycling; the frontend draws the cursor (`cursor_get`).
> - Keyboard: the v3 original-GUI path of `processKeyboard`. Esc runs `abortCutscene` and returns
>   VAR_CUTSCENEEXIT_KEY, '.' stops the talk delay, the pause key (VAR 43) and restart key (VAR 42) show the
>   game's own banner (strings 4 and 5, banner rows 80–91). Ctrl+letter, F1–F9 and arrows map to ScummVM's codes.
> - Fix found by the Esc test: in v3 `endOverride` does not reset VAR_OVERRIDE (ScummVM only resets it from v4).
> - Verbs were ported in Phase 2. The new tests exercise them: distaff (script 18), note verbs, the selected-object
>   icon (verb 54) and the draft box.
> - **Differential results** (state, opcodes and screenshots all identical to ScummVM):
>   `tests/distaff.input` (select the leaf, play c d e f; 2400 frames), `tests/esc.input` (Esc skips the room-53
>   cutscene; 1600 frames), `tests/village.input` (walk down the cliff path with the camera following, take
>   the exit to room 3; 2800 frames).
> - Test hooks `V<var>=<val>` and `S<script>[,<arg>]` in `LOOM_INPUT` (both engines) set up later game states
>   without playing up to them.
> - Open: an actual playthrough of the first island (Sanctuary, picking up the distaff, the drafts that solve it)
>   is not scripted yet. It is easiest done by hand in `loomplay`, or as input scripts with ScummVM references
>   as Phase 6 save/load makes checkpoints possible.

**Phase 5: PC-speaker sound (≈1 week)**
Port `Player_V2Base` + the speaker part of `Player_V2`, and the real music timer (removes the fake timer).
Milestone: the intro stays in sync with the Overture. Reference: ScummVM run with
`--music-driver=pcspk`. Compare `VAR_MUSIC_TIMER` per frame in the traces.

> **Status: DONE (milestone reached, 2026-12-03).**
> - `src/player_v2.c`: a C port of `Player_V2Base`, with its tables extracted mechanically from ScummVM's
>   source, and the speaker half of `Player_V2` (8253 square wave, low-pass filter). `src/sound.c`: the v3
>   path of `Sound`, i.e. queue (newest first), `triggerSound`, `isSoundRunning`, `stopSound`, `stopAllSounds`,
>   and `updateMusicTimer` (`timer * (1193182/5041) / 240`). `playActorSounds` is in the loop (skipped in fast mode,
>   as in ScummVM). The fake music timer is gone.
> - **Deterministic timing:** each `scummLoop(delta)` first renders exactly `delta * 735` samples (44.1 kHz). The
>   sequencer, `VAR_MUSIC_TIMER` and `isSoundRunning` therefore follow game time. The raylib callback only drains
>   a ring buffer (latency is kept below 0.25 s). The ScummVM patch has the same mode (`LOOM_AUDIO_SYNC`,
>   `LOOM_PCM`), so references are deterministic too.
> - **Differential result:** PRACTICE then 6000 frames (the whole Overture, sound 25 ends at frame 1715) with
>   nothing injected (`--sound-check`). Every state record, M (music timer) and N (sound status) record is
>   identical, the **PCM output is byte-identical** (about 9.5 minutes), and the screenshots at 1000, 2500, 4000
>   and 6000 are pixel-identical. `tests/village.input` (2800 frames) is also PCM-identical.
> - Two pitfalls: the reference needs `--music-volume=255`, because ScummVM's default 192 scales the samples.
>   And the ScummVM player must not also be registered with the mixer in sync mode, or the SDL dummy driver
>   advances it in real time.
> - Shift+S toggles the speaker with the original "Sounds On/Off" banner (1.5 s, game paused).

**Phase 6: save/load and Loom fixes (≈1 week)**
Room 70 save screen, `o4_saveLoadGame`/`Vars`, the always-on copy-protection skip, the minor bug fixes in §5.

> **Status: DONE (2026-12-03).**
> - Loom fixes: the copy-protection skip, the room 32 (540/541) and room 38 (623 → 609) fixes, `o3_waitForActor`
>   as a no-op, `VAR(39)=80`, `VAR_HEAPSPACE=1400` and `VAR_SOUNDCARD=0` were already in. The script-44
>   fire-speed tweak (`script.cpp:751`) is left out on purpose: it is `kEnhTimingChanges` (group 2), which is
>   off in ScummVM's default `kEnhGameBreakingBugFixes | kEnhGrp1`.
> - `src/save.c`: own format `loom.sNN` (12 slots used by room 70), stored in `--savedir`, else
>   `$LOOMRT_SAVEDIR`, else `$XDG_DATA_HOME/loomrt` / `~/.local/share/loomrt` (`%APPDATA%\loomrt` on Windows).
>   - Layout: a header (magic, a layout hash of the struct sizes, the 32-byte name), then tagged sections. The
>     sections hold the state `saveLoadWithSerializer` keeps for v3: scalars, slots, locals, nest, cutscene
>     stack, vars, sentences, objects, new names, inventory, palettes, camera, actors, text styles, charset
>     buffer, cursor images and hotspots, verbs, and blobs for strings, verb resources, new-name data, box data
>     and the box matrix. Saves are written to a temporary file and renamed into place.
>   - A save from a build with a different struct layout is refused rather than misread.
> - `o4_saveLoadGame`: slots, drive, load (renames to the edited name first; after the load, only the running
>   slot's offset comes from the current execution, as in ScummVM), save, exists.
> - `loadVars`: the save names go into strings 9..20, with the same character filtering as ScummVM.
> - After a load: all sounds stop, the room data is re-parsed, the screens are cleared, and on the next frame
>   handleMouseOver runs and everything is redrawn (`_completeScreenRedraw`).
> - **Differential result:** `tests/saveload.input`:
>   1. PRACTICE; F5, SAVE slot 1 named TEST, PLAY.
>   2. Walk down the cliff path.
>   3. F5, LOAD slot 1, OK.
>
>   Over 2700 frames the state, M (music timer) and N (sound status) records are identical to ScummVM with
>   `--sound-check`, the PCM is byte-identical, and screenshots at 1698, 1800, 2380, 2410, 2500 and 2700 are
>   pixel-identical. Each engine writes its own save file. `make check` runs the round trip (no ScummVM needed).
> - Not done: loading a save from the command line or launcher (ScummVM's `_loadFromLauncher` path, which runs
>   the boot script and ends the room-70 script). Saves are only loaded from the game's own save screen.

**Phase 7: full playthrough and differential testing**
Feed scripted input to both ScummVM (PC-speaker driver, copy protection off) and the runtime and diff the
traces. Then do a full playthrough on practice and expert difficulty. **This is release 1.0.**

> **Status: DONE (2026-12-03): release 1.0.**
> - Random numbers: `rng_next` ports ScummVM's `Common::RandomSource` (seed 1 in loomrun, like
>   `--random-seed=1`; the clock in loomplay, `--seed N` to fix it). The dissolve effects draw from it as in
>   ScummVM, and SO_ROOM_FADE / `oldRoomEffect` with 0 fade in at once. A free-running loomrun now follows
>   the same course as ScummVM, so input compiled against loomrun drives ScummVM unchanged.
> - `tools/playscript.py` compiles readable scripts (`tests/play/*.play`: `obj`, `dobj`, `draft NAME [reverse]`,
>   `idle`, `exit`, `bit`, `checkpoint`, ...) into input. Every wait is resolved by running loomrun
>   (`--objects`, `--until`). `tools/checkplay.py` replays a compiled input and checks every checkpoint's room
>   and frame, and the end credits.
> - The whole game is scripted in 14 chapters, from the title screen to "The End", on Practice
>   (70160 frames) and on Expert (70071).
> - **Differential result:** both whole-game inputs were fed to ScummVM (PC speaker, copy protection off).
>   Every trace record matches for all frames, the speaker PCM is byte-identical, and the screenshots (12 + 8
>   + 7 frames across the game) are pixel-identical. This holds after one fix found here: v3 EGA displays a
>   colour index through the shadow palette (`roomOps SO_ROOM_PALETTE`, ScummVM's `_shadowPalRemap`); the end
>   credits fade their text in that way.
> - Regression suite: `make playthrough` (in `make check`, seconds) replays the frozen
>   `tests/play/{practice,expert}.input` strictly; `make playthrough-adaptive` recompiles the scripts against
>   the current build (about 7 minutes per difficulty) to check that the game can still be finished;
>   `make playthrough-update` freezes new inputs after an intended timing change.

**Phase 8 (optional, after 1.0): AdLib** — DONE (2026-12-03)
Port `Player_AD` + Nuked-OPL3, keep the AD block at load, `VAR_SOUNDCARD = 3`, and add a runtime switch.

> Status:
> - `src/opl/`: the Nuked-OPL3 C core exactly as ScummVM ships it (1.8-fast.2, LGPL-2.1+), with the namespaces
>   and ScummVM's wrapper class removed; C99, no warnings.
> - `src/player_ad.c` (≈800 lines): `Player_AD` with Loom's timing (`_timerLimit` 473, `_musicTicks`
>   `data[3]*2`, tempo meta event 81, `_nextEventTimer >>= 2`), volume fixed at 255, and `EmulatedChip::readBuffer`'s
>   472 Hz callback scheduling at 44100 Hz. The AD block is not copied: `triggerSound` passes a pointer into the
>   resource (WA size, then the AD block after its 4-byte header).
> - `sound.c` picks the player before `engine_init`; `VAR_SOUNDCARD` follows it (3 / 0). Switch: `--sound
>   adlib|speaker` on loomplay (default AdLib) and loomrun (default speaker, so the old references stay valid).
> - Save/load: section `SNDA` holds `Player_AD`'s saved state (resources, music timers, offset); load restarts
>   the music and seeks as `musicSeekTo` does. In practice Loom's save screen stops all music before saving
>   (seen in both engines), so the section normally holds nothing playing.
> - loomrun without `--pcm` runs only the player callbacks, not the synthesis: the game state is the same
>   (traces identical) and a whole-game run takes ~1 s instead of ~70 s.
> - Differential testing: the trace patch runs the emulated chip at 44100 Hz off the mixer under
>   `LOOM_AUDIO_SYNC` and pulls it per frame. Results with `--opl-driver=nuked`: the intro (1200 frames), a
>   save/load during music in room 3 (9800 frames), and the whole Practice playthrough (70160 frames): traces
>   match, PCM byte-identical (left channel), screenshots identical. Left and right do differ slightly: Nuked's
>   OPL3 channel-sample-delay quirk delays operator slots 15–35 by one sample on the left but only 33–35 on the
>   right. A real OPL2 is mono and 23 µs is inaudible, so loomrt outputs the left channel.
> - `make playthrough` replays both frozen inputs with both devices (the route needs no change for AdLib);
>   `make check` also runs the save/load round trip with AdLib.

Expected size for 1.0: VM + opcodes 3–4 k LOC; graphics/room/objects 2–3 k; actors/boxes/costume 2.5–3 k;
text/verbs/input/cursor 1.5 k; PC speaker 0.6 k; platform/save 1 k. Total ≈ **10.5–13 k LOC C** with no
third-party audio code. Phase 8 adds ≈ 1.2 k LOC plus the OPL core.

---

## 9. Distribution model

- The repository contains only the runtime source, tools, license (GPLv2+), and docs. **No `.LFL` files and no
  extracted assets** (PNGs, `.bin`, `.dis` derived from game data must not be committed).
- At startup the runtime looks for the user's files: a command-line path, then `./data/`, then the executable
  directory. It verifies the `00.LFL` md5 (`28ef68ee…`) and warns about unknown versions. Other EGA language
  variants with the same layout may work.
- Portable targets: Linux, Windows, macOS, and web (raylib + emscripten; the user loads the files through a file picker).

---

## 10. Decisions log
All four early questions are settled; see "Decisions" at the top. Record new decisions here.

- 2026-12-03, C64 mode (optional look, after Phase 8): strict multicolour bitmap 160x200 for the whole screen;
  actors as multicolour hardware sprites with multiplexing, flicker when more than 8 share a line; text in a
  half-width font drawn into the bitmap; graphics converted ahead of time by a Go tool (tools/c64conv) using
  mc64convert by path (not vendored). Presentation only: the engine is unchanged (make check-c64).
- 2026-12-03, SID mode (optional sound): the AdLib arrangement reduced to the SID's 3 voices (melody,
  bass, arpeggio chords), effects captured from the AdLib player; one PSID .sid with a 6502 driver and
  all sounds (effects take a voice from the music while they play); loomrt's own C99 6502 and SID
  emulation. The logic runs Player_AD for timing; sound only (make check-sid).
