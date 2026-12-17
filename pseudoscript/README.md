# Loom's scripts as pseudocode

All 983 script pieces of Loom (DOS/EGA, SCUMM v3), 25,226 instructions, turned into readable pseudocode,
with how often each line ran in one whole-game playthrough.

Made by `make pseudoscript` in `loomrt/`. It runs the playthrough with `loomrun --profile` (the input of
`make check-c64`: Practice, opening to credits), then `tools/pseudoscript.py`, which reads `loomdis all`
(every script, decoded by loomrt's `src/disasm.c`). Everything here except this README and hotspots.md is generated.

The structure (if / else if / while / do .. until / loop with break and continue) is recovered from the
jumps, and two checks run on every regeneration:
- **Shown once:** every instruction appears exactly once (except jumps that became structure).
- **Flow:** for every instruction, where control goes next (for a condition, both when true and when false)
  is the same in the pseudocode structure as in the original jumps.

Where the original code jumps across branches, a plain `goto L_xxxx` is left: 80 of them in the whole game.

## Files

| File | What |
|---|---|
| `globals/NNN.txt` | The 115 global scripts. Each starts with what it is (where known), who starts it, and what it starts. |
| `rooms/RRR.txt` | Each room: its entry script, exit script, local scripts (numbered 200 and up), and each object's verb code. |
| `scripts.md` | All global scripts: size, title, callers, callees. |
| `variables.md` | Every global variable and bit flag: name (where known), how often written and read, and by which scripts. |
| `profile.md` | Where the playthrough's 902,028 script instructions went. |
| `hotspots.md` | Hand-written from the profile: the code that runs all the time or very often, and what that means for the engine. |

## Reading a line

```
     766 4407      L0 = getRandomNr(2)
       - 4428      L0 = 248
```

- **First column:** how many times the line ran in the playthrough. `-` means never; the playthrough is one
  path, so that is not dead code.
- **Second column:** the instruction's offset, the same one loomdis and loomrt's traces use.
- **The code:**
  - `L0`, `L1`, … are the script's local variables. Arguments arrive in them: `startScript(7, [obj, 54])`
    starts script 7 with L0 = obj and L1 = 54.
  - Engine variables have names: `ego`, `room`, `mouse_x`, `have_msg`, … (from src/engine.h).
  - So do the game variables and flags whose job is plain from the code, such as `selectedObj`, `notePlaying`,
    `drafts[]` and `spun[]`. variables.md lists them all.
  - Other variables stay as `Var[n]` (16-bit) and `Bit[v.b]` (one-bit flags).
- **After `//`:** comments with object names and script titles.

Object verb code is split by verb:

```
             on verb 57 icon (sets iconImage):
             on verb 54 examine (double-click, or the icon):
             on verb 58 draft opening:
```

## How the script machine works

**Scripts are cooperative threads.**
- There are 80 slots. Each tick, the engine resumes every running slot in slot order.
- A script runs until it gives up the tick: `breakHere()`, `delay(n)` (asleep for n jiffies, costing nothing
  meanwhile), a `wait.forActor` / `wait.forMessage` / `wait.forCamera` that isn't satisfied yet (it re-runs
  itself next tick), or its end (`stopObjectCode()`).
- Nothing preempts a script. A `loop { … breakHere() }` is a background task that runs once a tick.

**`startScript(n, [args])`** takes a new slot, and the new script runs at once, nested, until it first gives up
the tick. Then the caller goes on.
- `chainScript` replaces the current script with another.
- `startScript[freezeRes]` makes a script that cutscenes don't freeze: the music (40) and the note player (31).

**Kinds of script:**
- **Global scripts (1–115):** loaded from disk when needed.
- **Room scripts:**
  - The entry script runs when Bobbin enters the room, and the exit script when he leaves. Global 14 and 15
    run after them in every room.
  - The local scripts (200 and up) belong to the room and stop when he leaves it.
- **Object code:** an object's entry points, one per verb. They are run by `startObject(obj, verb)`, or by
  script 7.

**Cutscenes.**
- `cutscene([…])` runs global 2: the cursor goes off, input stops, and the other scripts freeze
  (`freezeScripts(127)`) except the freeze-resistant ones.
- `endCutscene()` runs global 3, which undoes that.
- `inCutscene` (Bit[214.13]) tells the room scripts that a cutscene is on.

**Variables.**
- Var[0..49] are the engine's (Var[0] is the scripts' scratch result, `result`).
- The rest are the game's: 800 in all, plus the bit flags.

### A click

Global **5** is the verb script: the engine calls it for every click and key (L0 is where, L1 is what).
- **Keys:** handled here, such as text speed, sound on/off, the version line, and the note keys.
- **Clicks on the distaff's notes:** go to **10**.
- **Clicks in the room:** go to **6**, which then never ends: it is the `loop` that watches the mouse every tick.

When the player clicks an object of class 129 (one that can be selected), global 6:
1. Makes it `selectedObj` and shows its icon (script **8**, which asks the object's **verb 57** for the
   picture to show in the box at the lower right).
2. Runs the object's **verb 55**, "clicked". An exit uses this to start its own walk-off and sets
   `clickHandled` so that 6 doesn't walk Bobbin there.
3. Otherwise walks Bobbin to the object and runs **verb 56**, "reached".

A double-click, or a click on the icon, runs **verb 54**, "examine".

### A draft

- Each note clicked on the distaff goes to global **10**, then into `spun[0..3]`.
- At the first note, **20** starts spinning: Bobbin's animation, then each note played by **31**
  (`notePlaying` while it sounds).
- After 4 notes, **22** compares them with all 16 drafts:
  - **23** unpacks each draft word: 3 bits a note, 0x1000 reversible, 0x2000 known, 0x4000 used.
  - Each draft is checked forwards, and backwards if it is reversible.
- On a match, **26** casts it on `selectedObj`. It runs the object's verbs in turn, until one sets
  `draftHandled`:
  1. Verb **85**, any draft.
  2. The draft's own verb: 58 opening, 59 closing, …, 84 transcendence. The pseudocode's verb headings
     name each one.
  3. Verb **86**, any other draft. That one usually starts **41** (the little puff over the object) and says
     "That draft won't work on …".
- If no verb handles it: "That didn't do anything useful."
- If the notes match no draft: "Hmm. I guess that isn't a draft."

## What the profile says (for optimising)

The numbers are from profile.md. They count instructions, not time.

1. **The script logic is light.** It runs 12.9 instructions a tick on average, and at most 764 in one tick.
   (A spun draft is likely the heaviest: global 22 unpacks all 16 drafts through 23, about 700 instructions in one tick.)
   On the C64 the cost per instruction matters more than the count. That means:
   - the opcode dispatch;
   - an overlay bank load whenever a handler isn't resident;
   - resuming a script each tick (scanning the 80 slots, finding the script's base address).
2. **73% of all instructions run in loops that come back once a tick.**
   - **Global 6, the click loop: 34% of all instructions** (308,109 of 902,028). While the player has control,
     it runs about 9 instructions every tick, even with no click:
     ```
     unless (spinning) …; clickY = virt_mouse_y; findObject(clickX, clickY); ifClassOfIs(…, [129]); …; breakHere()
     ```
     `findObject` runs 19,300 times: a hit test against the room's objects, every tick the mouse is in the room.
   - **Counting delays.** Many room animations are written as
     `L = 1; do { breakHere() L++ } until (L > 6)`: three instructions a tick, where `delay(6)` would cost nothing.
     Examples: room 9 locals 201/202, room 43 locals 206–209, global 42.
   - **Sound polling.** Globals 39 and 40 wait for their music to end with
     `do { breakHere() result = isSoundRunning(L0) } until (!result)`: 18,700 rounds, 56,000 instructions.
3. **By kind:**

   | Kind | Share |
   |---|---|
   | `unless … goto` | 31% |
   | assignment and arithmetic | 28% |
   | `breakHere` | 17% |
   | `jump` | 6.5% |
   | `wait.*` | 4.8% |
   | `drawObject` | 3.4% |

   - The interpreter's fast path is conditions, assignments and `breakHere`. Keeping those handlers resident
     (or in one bank) does more than optimising any single big opcode.
   - `breakHere` ran 152,214 times, about 2.2 script resumes a tick.
4. **`drawObject` runs 31,000 times.** These are object animations made by redrawing objects every few ticks:
   rooms 46, 26 and others. On the C64 each one is a bitmap redraw. That is one of the expensive opcodes
   behind the instruction counts.
5. **Changing the scripts' behaviour would break the golden-reference rule** (the game must match ScummVM).
   Two kinds of speed-up are safe:
   - making these patterns cheap in the engine, without changing what they do;
   - natively implementing a pattern with exactly the same effect, for example a counting delay.
