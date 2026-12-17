# Where the game logic's time goes

One playthrough (loomrun --profile, the input of `make check-c64`: Practice, the whole game):
**70,160 ticks, 902,028 script instructions run**, 12.9 a tick on average, at most
764 in one tick. The pseudocode files show each line's count in front (`-`: never ran in this
playthrough, which is one path through the game: not dead code).

## The scripts that ran the most instructions

| Script | Instructions | Share | A tick |
|---|---|---|---|
| global 6 | 308,109 | 34.2% | 4.39 |
| global 39 | 40,039 | 4.4% | 0.57 |
| global 8 | 39,999 | 4.4% | 0.57 |
| room 9 local 202 | 25,425 | 2.8% | 0.36 |
| global 31 | 24,661 | 2.7% | 0.35 |
| global 42 | 24,312 | 2.7% | 0.35 |
| room 9 local 201 | 24,190 | 2.7% | 0.34 |
| global 40 | 19,416 | 2.2% | 0.28 |
| room 43 local 206 | 12,725 | 1.4% | 0.18 |
| room 43 local 207 | 12,725 | 1.4% | 0.18 |
| room 43 local 208 | 12,725 | 1.4% | 0.18 |
| room 43 local 209 | 12,725 | 1.4% | 0.18 |
| room 30 local 200 | 11,782 | 1.3% | 0.17 |
| global 36 | 9,279 | 1.0% | 0.13 |
| global 114 | 9,245 | 1.0% | 0.13 |
| global 113 | 9,221 | 1.0% | 0.13 |
| global 23 | 8,712 | 1.0% | 0.12 |
| room 34 local 204 | 7,496 | 0.8% | 0.11 |
| room 7 local 200 | 7,060 | 0.8% | 0.10 |
| room 46 local 200 | 6,622 | 0.7% | 0.09 |
| room 26 local 201 | 6,316 | 0.7% | 0.09 |
| room 47 local 202 | 6,261 | 0.7% | 0.09 |
| room 47 local 204 | 6,157 | 0.7% | 0.09 |
| room 47 local 201 | 6,126 | 0.7% | 0.09 |
| room 47 local 203 | 6,123 | 0.7% | 0.09 |
| room 45 local 200 | 5,773 | 0.6% | 0.08 |
| room 43 local 204 | 5,331 | 0.6% | 0.08 |
| room 18 local 201 | 5,207 | 0.6% | 0.07 |
| global 20 | 5,110 | 0.6% | 0.07 |
| room 23 local 206 | 4,882 | 0.5% | 0.07 |

## The lines that ran the most

| Script | Offset | Runs | Instruction |
|---|---|---|---|
| global 6 | 007E | 28,352 | `unless (spinning) goto 0086` |
| global 6 | 01BE | 28,297 | `breakHere()` |
| global 6 | 01BF | 28,071 | `L0 = 0` |
| global 6 | 01C4 | 28,071 | `jump goto 007E` |
| global 6 | 0086 | 26,523 | `clickY = virt_mouse_y` |
| global 6 | 008B | 26,523 | `unless (clickY < 0) goto 0095` |
| global 6 | 0095 | 19,300 | `clickX = virt_mouse_x` |
| global 6 | 009A | 19,300 | `L2 = findObject(clickX, clickY)` |
| global 6 | 00A1 | 19,300 | `unless (ifClassOfIs(L2, [129])) goto 0128` |
| global 6 | 0128 | 14,085 | `unless (L0) goto 01AE` |
| global 6 | 01AE | 13,941 | `unless (!selectedObj) goto 01BE` |
| global 6 | 01B3 | 13,934 | `unless (iconObj) goto 01BE` |
| global 39 | 0040 | 13,285 | `breakHere()` |
| global 39 | 0041 | 13,283 | `result = isSoundRunning(L0)` |
| global 39 | 0046 | 13,283 | `unless (!result) goto 0040` |
| global 6 | 0092 | 7,223 | `jump goto 01BE` |
| global 40 | 0040 | 5,425 | `breakHere()` |
| global 40 | 0041 | 5,339 | `result = isSoundRunning(L0)` |
| global 40 | 0046 | 5,339 | `unless (!result) goto 0040` |
| global 6 | 00AA | 5,215 | `unless (L0) goto 011A` |
| global 6 | 0125 | 5,172 | `jump goto 01BE` |
| global 6 | 011A | 5,079 | `unless (!selectedObj) goto 0125` |
| global 8 | 0004 | 3,884 | `unless (iconObj) goto 001D` |
| global 8 | 001D | 3,884 | `iconObj = L0` |
| global 8 | 0022 | 3,884 | `unless (L0) goto 0062` |
| global 8 | 0062 | 3,884 | `stopObjectCode()` |
| global 8 | 0009 | 3,491 | `iconImage = 0` |
| global 8 | 000E | 3,491 | `verbOps(54) off` |
| global 8 | 0012 | 3,491 | `drawBox(232, 152, 312, 192, 0)` |
| global 8 | 0027 | 3,491 | `startObject(L0, 57, [])` |
| global 8 | 002C | 3,491 | `unless (iconImage) goto 0062` |
| global 8 | 0031 | 3,491 | `verbOps(54) at(248, 152) image(iconImage) on` |
| global 8 | 003D | 3,491 | `unless (L0 == selectedObj) goto 0062` |
| global 6 | 011F | 3,480 | `startScript(8, [L2])` |
| global 6 | 01A7 | 3,447 | `wait.forActor(ego)` |
| global 42 | 0088 | 3,396 | `breakHere()` |
| global 42 | 0089 | 3,393 | `L5--` |
| global 42 | 008C | 3,393 | `unless (!L5) goto 0088` |
| global 6 | 016E | 2,726 | `wait.forActor(ego)` |
| global 113 | 006B | 2,383 | `breakHere()` |

## Waiting: `wait until (c)` loops

A `wait until` is `do breakHere() until (c)`: two instructions a tick while it waits (the script is resumed,
gives up the tick, is resumed again next tick to test c). 283 such loops in the scripts; in this
playthrough they ran **6,406 instructions (0.7% of all)**. The busiest:

| Script | Offset | Instructions | Waits for |
|---|---|---|---|
| global 20 | 002B | 2,480 | `!notePlaying` |
| room 24 local 204 | A28B | 496 | `!Bit[216.12]` |
| global 1 | 0161 | 316 | `Bit[214.10]` |
| room 9 local 212 | 48BA | 258 | `!notePlaying` |
| room 13 object 325 "waterspout" | 0085 | 170 | `!notePlaying` |
| room 4 local 200 | 6FF7 | 132 | `!notePlaying` |
| global 29 | 00D1 | 106 | `!notePlaying` |
| global 46 | 1045 | 90 | `!Bit[215.9]` |
| global 95 | 01F9 | 88 | `!notePlaying` |
| global 95 | 0593 | 88 | `!notePlaying` |
| room 4 local 200 | 6FC7 | 88 | `!notePlaying` |
| room 6 local 201 | 5B05 | 88 | `!notePlaying` |
| room 9 local 209 | 4664 | 88 | `!notePlaying` |
| room 25 local 204 | 2C91 | 88 | `!notePlaying` |
| room 62 local 200 | 329E | 88 | `!notePlaying` |
| global 65 | 0161 | 80 | `!notePlaying` |
| room 6 local 215 | 5D77 | 80 | `!notePlaying` |
| room 4 object 169 | 0043 | 78 | `camera_pos_x >= 480` |
| room 4 object 170 | 0043 | 78 | `camera_pos_x <= 160` |
| room 9 local 207 | 456F | 66 | `!notePlaying` |
| room 9 local 207 | 4582 | 66 | `!notePlaying` |
| room 9 local 207 | 4595 | 66 | `!notePlaying` |
| room 9 local 207 | 45A8 | 66 | `!notePlaying` |
| room 24 local 215 | A972 | 64 | `!music` |
| room 68 local 201 | 22C1 | 64 | `Bit[217.12]` |

## Loops that run once a tick

All loops that give up the tick inside (breakHere, wait.*, delay): the script comes back each tick to go
round once more. 1111 such loops; they ran **656,541 instructions (72.8% of all)**.
Besides, `wait.forActor`/`wait.forMessage`/… re-run themselves each tick until done: 43,346 runs. The
busiest (outermost) loops:

| Script | Offset | Instructions |
|---|---|---|
| global 6 | 007E | 248,888 |
| global 39 | 0040 | 39,851 |
| room 9 local 202 | 4407 | 24,090 |
| room 9 local 201 | 42D5 | 23,769 |
| global 42 | 0024 | 23,501 |
| global 40 | 0040 | 16,103 |
| global 31 | 02A7 | 14,490 |
| room 30 local 200 | 5DD6 | 7,324 |
| global 113 | 006B | 7,145 |
| global 114 | 007B | 7,109 |
| room 34 local 204 | A54C | 6,921 |
| room 7 local 200 | 1B68 | 5,948 |
| room 47 local 202 | 4B82 | 5,924 |
| room 46 local 200 | 3CF0 | 5,888 |
| room 47 local 204 | 4C7B | 5,835 |
| room 47 local 201 | 4B07 | 5,817 |
| room 47 local 203 | 4BFE | 5,809 |
| room 26 local 201 | 4AF3 | 5,685 |
| room 43 local 206 | 4B55 | 5,617 |
| room 43 local 207 | 4B8E | 5,617 |
| room 43 local 208 | 4BC7 | 5,617 |
| room 43 local 209 | 4C00 | 5,617 |
| room 43 local 206 | 4B68 | 5,528 |
| room 43 local 207 | 4BA1 | 5,528 |
| room 43 local 208 | 4BDA | 5,528 |

## Instructions by kind

| Kind | Runs | Share |
|---|---|---|
| unless (…) goto | 282,775 | 31.3% |
| assignment, arithmetic | 255,455 | 28.3% |
| breakHere | 152,214 | 16.9% |
| jump | 58,792 | 6.5% |
| wait | 43,346 | 4.8% |
| drawObject | 30,972 | 3.4% |
| stopObjectCode | 11,195 | 1.2% |
| verbOps | 10,277 | 1.1% |
| animateActor | 10,144 | 1.1% |
| putActorInRoom | 7,848 | 0.9% |
| actorOps | 6,870 | 0.8% |
| startScript | 6,192 | 0.7% |
| putActor | 5,061 | 0.6% |
| startObject | 3,975 | 0.4% |
| drawBox | 3,493 | 0.4% |
| print | 2,528 | 0.3% |
| setClass | 1,525 | 0.2% |
| delayVariable | 1,100 | 0.1% |
| resourceRoutines | 800 | 0.1% |
| startScript[freezeRes] | 646 | 0.1% |
| walkActorTo | 633 | 0.1% |
| chainScript | 628 | 0.1% |
| cursorCommand | 583 | 0.1% |
| setState | 421 | 0.0% |
| startSound | 410 | 0.0% |
| faceActor | 378 | 0.0% |
| setBoxFlags | 313 | 0.0% |
| freezeScripts | 287 | 0.0% |
| stopScript | 270 | 0.0% |
| draftNotes[0] | 264 | 0.0% |

8,435 of 25,226 instructions never ran in this playthrough.
