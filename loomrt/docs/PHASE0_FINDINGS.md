# Phase 0 findings (2026-12-02)

Data: English DOS/EGA Loom, `00.LFL` md5 `28ef68ee3ed76d7e2ee8ee13c15fbd5b`.
Tools: `build/lfl_dump`, `build/opscan`, `build/loomdis` (run `make check`).

## Resources (`lfl_dump`)

- 73 data LFLs. Every file's `[u16 size][payload]` chunk chain tiles the file exactly.
- `00.LFL`: magic `0x0100`, 1000 global objects stored as **4 bytes each**: 24-bit class bits (LE), then
  owner (low nibble) / state (high nibble). This is `ScummEngine_v4::readGlobalObjects`, not the generic
  5-byte layout.
- `99.LFL` (charset) is not XOR'd. All other files are XOR `0xFF`.
- Directory status:

  | type | slots | present | unused | in missing files | stale |
  |---|---:|---:|---:|---:|---:|
  | room | 100 | 73 | 13 | 14 (48, 71–78, 80, 82–85) | 0 |
  | costume | 200 | 159 | 24 | 0 | 17 |
  | script | 200 | 115 | 83 | 0 | 2 (0, 116) |
  | sound | 80 | 31 | 16 | 32 (in 82–85) | 1 (24) |

- **Stale index entries**: the offset is not a chunk start (it is mid-chunk or past EOF), so they are
  leftovers in the shipped index. The loader treats them as absent. No script references them with an
  immediate value.
- **`82–85.LFL` are the Roland/MT-32 music files** and are not present. Sounds 33–64 live only there.

## Scripts (`opscan`)

- 983 script regions decoded: 115 global, and per room the entry/exit/local scripts and object verb code.
  25,226 instructions, 151,411 bytes.
- **0 decode errors, 0 bad jump targets, 0 bad verb entry points, 0 data-dependent decodes.** Every
  linear sweep ends exactly at its region boundary. This validates the operand table in `src/disasm.c`.
- **133 opcode bytes / ≈85 handlers are used.** Never used, so they don't need implementing: `doSentence`,
  `waitForSentence`, `waitForActor`, all inventory ops (`pickupObject`, `findInventory`, `getInventoryCount`),
  `ifState`/`ifNotState`, `getObjectOwner`/`setOwnerOf`, `getVerbEntrypoint`, `startMusic`/`stopMusic`,
  `actorFromPos`, `getClosestObjActor`, `isActorInBox`, `getActorWidth`, `saveRestoreVerbs`, `pseudoRoom`.
  See `build/opcoverage.md` for the full list with counts.
- Sub-operations actually used:
  - `actorOps`: costume, elevation, init/stand/walk/talk animation, palette, step dist, talk color.
  - `roomOps`: color, palette (shadow), screen, scroll, shake on/off.
  - `verbOps`: new, at, image, on, off. Only **image verbs** are used; there are no text verbs.
  - `cursorCommand`: on/off, userput, soft variants, cursorImage, cursorHotspot, cursorSet, charsetSet.
  - `print`: at, center, color, height (v3), text.
  - `wait`: forActor, forMessage, forCamera.
  - `resourceRoutines`: load/lock only, plus clearHeap. These are no-ops when everything is preloaded.
  - `saveLoadVars` (save + load, string ranges, open/close), `saveLoadGame` 5×, `systemOps` restart.
- **Sound card guard confirmed:** every reference to Roland-only sounds (41, 42, 48, 49, 53, 63) is inside
  `if (Var[48] == 4)`, and Var[48] is `VAR_SOUNDCARD`. With `VAR_SOUNDCARD = 0` (PC speaker) the
  scripts load the PC-speaker/AdLib variants instead.

## Consequences for the runtime

- No sentence queue, no inventory, no text verbs: the verbs and input paths are much smaller than in
  ScummVM's v5.
- `resourceRoutines` can be accepted and ignored, apart from bookkeeping for "is loaded" queries,
  which Loom does not make.
- Stale index entries must not crash: treat them as missing resources.
