# Hot spots: script code that runs all the time or very often

From the whole-game playthrough's profile (70,160 ticks, 902,028 instructions; see profile.md).
- **Resumes:** how many ticks a script was woken up, counted as the breakHere / wait / delay instructions it ran.
- **Overall:** about **2.8 script resumes a tick**.

## 1. Always on while the player has control

### Global 6, the click loop

| Resumes | Instructions | Share of all |
|---|---|---|
| 36,422 | 308,109 | 34% |

- **When it runs:** every tick the player has control (52% of all ticks). Cutscenes freeze it.
- **The idle pass, about 9 instructions every tick:**
  ```
  007E  if (!spinning) {                       28,352
  0086      clickY = virt_mouse_y                26,523
  0095      clickX = virt_mouse_x                19,300
  009A      L2 = findObject(clickX, clickY)      19,300   <- a hit test over the room's objects
  00A1      if (ifClassOfIs(L2, [129])) …        19,300
  01AE      … if (!selectedObj && iconObj) …     13,941
  01BE  breakHere(); L0 = 0                     28,297
  ```
  `findObject` runs every tick the mouse is in the play area: 19,300 times.

### Global 8, the icon box

| Runs | Instructions | Share of all |
|---|---|---|
| 3,884 | 39,999 | 4.4% |

- **Called by:** global 6 at 011F, every tick the mouse rests on a selectable object while nothing is
  selected. It is not called only when the hovered object changes.
- **What each run does:**
  1. Clears the icon box: `verbOps(54) off`, then `drawBox(232,152,312,192,0)`.
  2. Asks the object for its picture: `startObject(L0, 57)`.
  3. Draws the box again: `verbOps(54) … on`.
- So the lower-right icon is erased and redrawn every such tick, 3,491 times. The script does nothing to the
  screen when the result is the same, but the engine still draws it.

## 2. Waiting for sound or other scripts (polling)

| Script | Resumes | Loop | Instructions |
|---|---|---|---|
| global 39 (music, started by room entries and cutscenes) | 13,317 | `do { breakHere(); result = isSoundRunning(L0) } until (!result)` | 40,039 |
| global 40 (music L0) | 6,051 | the same | 19,416 |
| global 87 | 678 | `do { breakHere(); result = isScriptRunning(88) } until (!result)` | 4,058 |
| global 20 and others | | `wait until (!notePlaying)` while a note sounds (283 such loops in the game) | 6,406 all told |
| room 2 local 203 | 1,440 | `until (!have_msg)`: waits for a message to finish | 4,484 |

## 3. Room ambience: forever loops in local scripts

These live as long as Bobbin is in the room. Most are random animation with **counting delays**,
`L = 1; do { breakHere() L++ } until (L > n)`: three instructions a tick where `delay(n)` would cost nothing.

| Script | Resumes | What it does |
|---|---|---|
| room 9 local 202 (egg, loom, Hetchel) | 6,070 | Actor 7: a random costume and animation, then waits 6–9 ticks counting. |
| room 9 local 201 | 6,070 | Actor 6: the same kind, waits 4–7 ticks counting. |
| global 42 (rooms 2, 3, 4, 10, 34, 49, 51, 66) | 6,469 | Actor 2 pops up at random places (Var[179..], Var[187..]), animates, and counts down 5–11 ticks. Each tick also: `if (have_msg) continue`. |
| room 43 locals 206–209 (Cob, beast, cage) | 3,721 each | Four actors flip between frames 248 and 249 every 6 ticks (counting): four scripts doing the same thing. |
| room 47 locals 201–204 (swan) | 1,306 each | Random animation, counting delays. |
| room 18 local 201, room 23 local 206 | ~1,100 | Counting-delay animation. |
| globals 113/114 ("The End") | 2,383 each | Random animation, counting delays. |
| room 7 local 200 | 708 | Every tick: reads Bobbin's X, Y and moving state, and moves actor 2 with him (`putActor(2, x, y-1)`: a follower). |

## 4. Object animation by redrawing objects

`drawObject` ran 30,972 times. The background objects are cycled through their frames by redrawing
them each tick or every second tick.

| Script | Resumes | Pattern |
|---|---|---|
| room 34 local 204 (Rusty, grave) | 3,462 | 6 objects (568–573) in turn, one `drawObject` each tick |
| room 46 local 200 (holes) | 2,946 | 4 objects (688–691), one each tick |
| room 26 local 201 (shepherds) | 1,895 | 6 objects (456–461), two each tick |
| room 26 local 200 | 1,895 | 6 objects (450–455), one each tick |
| room 45 local 200 (distaff) | 1,100 | 16 objects (665–680) in 4 groups of 3–5 a tick |

## 5. Watching where Bobbin walks

| Script | Checks | What it does |
|---|---|---|
| room 30 local 200 | 1,172 | Every tick: `L1 = getActorWalkBox(1)`, compared with several boxes. |
| global 45 (room 2) | | The same: reacts when Bobbin steps into boxes 4, 5, 10 or 11. |

## 6. Bursts: rare, but heavy in a single tick

| Script | Instructions | Runs | When |
|---|---|---|---|
| global 22 + 23 | ~700 | 31 | Once per draft spun: 22 unpacks all 16 drafts (23: 33 instructions each). Probably the heaviest tick of the game (764 at most). |
| global 36 | ~50 | 182 | Practice mode: redraws the 4 notes spun (Var[90..93]) with `print`. |
| global 31 | ~10 per resume | 247 | Plays one note of a draft. |

## What this means for the engine (loom64)

Done 2026-12-07 (LOOM64PORT.md has the details):
- **1, the handlers:** not done. The overlay model says one bank for them saves under 1% of the copying
  and costs heap.
- **2, `findObject`:** tried and reverted. Keeping its last answer saved at most 0.2% of engine time; it filled zero page and added a rule for every change to the objects.
- **3, the icon box:** a redraw of the picture already shown no longer remakes the screen rows. Composing
  while Bobbin points at things is 33% faster.

The analysis as written before:

Making the hot spots cheaper inside the engine keeps the game identical. Changing the scripts would not.

1. **Script resumes are the steady cost** (about 2.8 a tick, mostly counting delays and pollers). A cheap
   resume path matters: the slot scan, finding the script's base address, and the opcode dispatch for
   `breakHere`, `++`, `unless` and `jump`. Keeping those handlers resident avoids an overlay load on almost
   every tick.
2. **`findObject` in global 6** runs every tick the mouse is in the room. Remembering its last answer would
   save it, as long as the mouse, the room's objects and their states are all unchanged.
3. **The icon box redraw (global 8)** happens every hovering tick, with the same picture each time. Skipping
   the screen work when the box ends up identical would save it.
4. **`drawObject` animation loops** redraw strips of background. Their cost on the C64 is the bitmap work
   (compose), not the script.
5. **`isSoundRunning` and `isScriptRunning` polling** are cheap queries. Only the resume around them costs.
