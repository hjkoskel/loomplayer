# Global variables and bits

Var[n]: the game's 16-bit variables (0–49 the engine's, src/engine.h; the rest the game's). Bit[v.b]: bit flags. Counts are instructions in the scripts, not runs. Names: those the pseudocode uses.

| Variable | Name | Written | Read | Written by (most) | Read by (most) |
|---|---|---|---|---|---|
| Var[0] | result | 160 | 162 | room 35 local 204 (10), room 20 local 207 (6), room 22 local 204 (6), room 22 local 205 (6), … (92 places) | room 35 local 204 (10), room 20 local 207 (6), room 22 local 204 (6), room 22 local 205 (6), … (93 places) |
| Var[1] | ego | 2 | 24 | global 1, global 115 | global 6 (6), global 4 (3), global 35 (3), room 63 local 200 (3), … (12 places) |
| Var[2] | camera_pos_x | 0 | 7 |  | global 44, room 2 object 153, room 4 local 201, room 4 object 169, … (7 places) |
| Var[3] | have_msg | 0 | 66 |  | global 90 (9), global 91 (9), global 47 (4), global 68 (4), … (26 places) |
| Var[4] | room | 0 | 39 |  | global 14 (3), global 31 (2), global 105 (2), global 15, … (35 places) |
| Var[5] | override | 3 | 50 | global 44 (2), global 2 | room 35 local 204 (8), global 44 (2), global 46, global 47, … (42 places) |
| Var[7] | me | 1 | 3 | room 69 local 200 | room 69 local 200 (3) |
| Var[8] | num_actor | 1 | 0 | global 1 |  |
| Var[11] | tmr_1 | 2 | 3 | global 20 (2) | global 20 (2), room 69 local 201 |
| Var[12] | tmr_2 | 1 | 1 | global 6 | global 6 |
| Var[14] | music_timer | 0 | 4 |  | global 44 (4) |
| Var[19] | timer_next | 5 | 0 | global 44 (4), global 1 |  |
| Var[20] | virt_mouse_x | 0 | 8 |  | global 6 (5), room 69 local 200, room 69 local 201, room 70 local 200 |
| Var[21] | virt_mouse_y | 0 | 9 |  | global 6 (5), room 69 local 200, room 69 local 201, room 70 local 200, … (5 places) |
| Var[24] | cutsceneexit_key | 4 | 0 | global 1, global 4, global 106, room 70 exit |  |
| Var[25] | talk_actor | 0 | 1 |  | room 30 local 200 |
| Var[29] | entry_script2 | 1 | 0 | global 1 |  |
| Var[30] | exit_script | 1 | 0 | global 1 |  |
| Var[32] | verb_script | 7 | 1 | global 4 (2), global 1, global 106, global 115, … (6 places) | global 4 |
| Var[35] | cutscene_start_script | 1 | 0 | global 1 |  |
| Var[36] | cutscene_end_script | 1 | 0 | global 1 |  |
| Var[37] | charinc | 4 | 1 | global 5 (2), global 1, room 2 local 203 | global 5 |
| Var[42] | restart_key | 1 | 0 | global 1 |  |
| Var[43] | pause_key | 3 | 0 | global 1, global 4, room 70 exit |  |
| Var[44] | mouse_x | 0 | 1 |  | global 5 |
| Var[48] | soundcard | 0 | 23 |  | global 44 (5), room 2 local 209 (3), global 46 (2), room 69 entry (2), … (15 places) |
| Var[49] | videomode | 0 | 97 |  | global 46 (5), room 20 entry (5), room 34 entry (4), global 44 (3), … (65 places) |
| Var[82] |  | 2 | 0 | room 69 exit, room 69 entry |  |
| Var[90] |  | 3 | 0 | global 18, global 19, global 28 |  |
| Var[94] |  | 3 | 0 | global 46, room 9 local 209, room 9 local 211 |  |
| Var[98] | notesSpun | 8 | 15 | global 18, global 19, global 21, global 95, … (8 places) | room 69 local 203 (6), global 9 (4), global 10 (4), global 20 |
| Var[99] |  | 5 | 10 | global 10, global 18, global 19, global 28, … (5 places) | global 27 (5), room 69 local 203 (3), global 9 (2) |
| Var[100] |  | 3 | 22 | global 4, global 18, global 19 | global 31 (9), global 17 (2), global 9, global 10, … (13 places) |
| Var[101] | spunVerbs | 1 | 1 | global 23 | global 26 |
| Var[102] | iconObj | 1 | 13 | global 8 | global 6 (2), global 2, global 5, global 7, … (12 places) |
| Var[103] | selectedObj | 71 | 11 | global 6 (2), global 2, global 4, global 5, … (70 places) | global 26 (3), global 6 (2), global 9 (2), global 10 (2), … (6 places) |
| Var[104] | iconImage | 130 | 2 | room 6 object 206 "wool" (2), room 6 object 207 "wool" (2), room 6 object 210 "heap" (2), room 6 object 211 "cloth rack" (2), … (114 places) | global 8 (2) |
| Var[105] | clickCount | 2 | 2 | global 1, global 6 | global 6 (2) |
| Var[106] | walkX | 8 | 10 | global 6 (3), room 36 local 200 (3), room 24 local 200, room 24 object 433 "sheep" | room 36 local 200 (7), room 24 local 200 (2), global 6 |
| Var[107] | walkY | 7 | 9 | global 6 (3), room 36 local 200 (2), room 24 local 200, room 24 object 433 "sheep" | room 36 local 200 (6), room 24 local 200 (2), global 6 |
| Var[108] | clickX | 1 | 3 | global 6 | global 6 (2), room 24 object 433 "sheep" |
| Var[109] | clickY | 1 | 4 | global 6 | global 6 (3), room 24 object 433 "sheep" |
| Var[110] | lastClickX | 1 | 3 | global 6 | global 6 (3) |
| Var[111] | lastClickY | 1 | 3 | global 6 | global 6 (3) |
| Var[112] | lastRoom | 5 | 21 | global 4, global 15, global 44, global 80, … (5 places) | room 4 entry (3), room 15 entry (2), room 23 entry (2), room 24 entry (2), … (15 places) |
| Var[113] |  | 12 | 6 | global 6 (2), global 59, global 61, global 65, … (11 places) | room 22 entry (3), room 16 entry, room 17 entry, room 18 entry |
| Var[114] |  | 3 | 1 | global 17 (2), room 10 local 203 | global 17 |
| Var[115] |  | 3 | 1 | global 17 (2), room 10 local 203 | global 17 |
| Var[116] |  | 3 | 6 | global 17 (2), room 10 local 203 | global 17 (2), global 21, global 31, room 20 local 206, … (5 places) |
| Var[117] |  | 3 | 1 | global 17 (2), room 10 local 203 | global 17 |
| Var[118] |  | 3 | 1 | global 17 (2), room 10 local 203 | global 17 |
| Var[119] |  | 9 | 1 | global 87 (2), global 97 (2), global 110 (2), room 34 local 202 (2), … (5 places) | global 17 |
| Var[120] |  | 5 | 1 | global 87 (2), room 34 local 202 (2), global 1 | global 17 |
| Var[121] |  | 1 | 1 | global 1 | global 17 |
| Var[122] | notesKnown | 3 | 17 | global 29 (2), room 1 local 211 | global 18 (8), global 51 (2), global 52 (2), global 10, … (8 places) |
| Var[123] | difficulty | 6 | 17 | room 43 local 213 (2), global 1, room 69 object 877, room 69 object 878, … (5 places) | global 18 (3), global 27 (3), global 19 (2), global 28 (2), … (10 places) |
| Var[124] |  | 27 | 9 | global 49 (2), global 17, global 44, global 59, … (26 places) | global 29, room 2 entry, room 15 entry, room 17 entry, … (9 places) |
| Var[125] |  | 5 | 3 | room 34 local 202 (2), global 17, room 10 local 203, room 34 object 558 | room 10 entry, room 34 local 202, room 34 object 558 |
| Var[126] |  | 1 | 0 | room 1 local 211 |  |
| Var[142] |  | 10 | 0 | global 31 (8), global 44 (2) |  |
| Var[152] |  | 10 | 0 | global 31 (8), global 44 (2) |  |
| Var[162] | soundMode | 4 | 7 | global 5 (3), global 1 | global 5 (3), global 39, global 40, room 36 local 203, … (5 places) |
| Var[163] | sfx | 11 | 15 | global 39 (3), global 40 (2), global 4, global 37, … (8 places) | global 37 (4), global 38 (2), global 39 (2), global 40 (2), … (8 places) |
| Var[164] | music | 28 | 34 | global 39 (3), global 40 (3), global 5 (2), global 31 (2), … (20 places) | global 5 (4), global 4 (2), global 38 (2), global 39 (2), … (23 places) |
| Var[165] | textSpeed | 0 | 5 |  | global 5 (5) |
| Var[166] | msgY | 5 | 103 | room 10 local 200 (2), room 30 local 200 (2), global 16 | room 20 local 210 (16), global 5 (5), room 47 local 207 (3), global 22 (2), … (70 places) |
| Var[167] |  | 13 | 15 | global 4 (5), room 70 local 201 (5), room 70 local 204 (3) | room 70 local 201 (6), global 4 (5), room 70 local 204 (4) |
| Var[168] |  | 4 | 6 | global 5 (2), room 70 local 200, room 70 local 201 | room 70 local 201 (4), global 5, room 70 local 200 |
| Var[169] |  | 3 | 4 | global 4 (2), room 70 local 205 | global 4 (4) |
| Var[170] |  | 2 | 10 | global 1, room 70 local 201 | global 4 (5), room 70 local 201 (5) |
| Var[171] |  | 1 | 13 | global 4 | room 17 entry (2), room 22 entry (2), room 23 entry (2), room 10 entry, … (10 places) |
| Var[172] |  | 1 | 3 | global 4 | room 4 entry, room 22 entry, room 33 entry |
| Var[173] |  | 1 | 2 | global 4 | room 22 entry, room 33 entry |
| Var[174] |  | 9 | 0 | global 15, room 9 entry, room 18 entry, room 28 entry, … (9 places) |  |
| Var[179] |  | 10 | 0 | global 44, room 2 entry, room 3 entry, room 4 entry, … (10 places) |  |
| Var[187] |  | 10 | 0 | global 44, room 2 entry, room 3 entry, room 4 entry, … (10 places) |  |
| Var[195] |  | 0 | 6 |  | room 4 local 200 (6) |
| Var[196] |  | 1 | 4 | global 69 | room 24 entry, room 24 local 202, room 24 local 203, room 24 object 433 "sheep" |
| Var[197] |  | 3 | 5 | global 1, room 24 local 211, room 24 local 212 | room 24 local 201, room 24 local 207, room 24 local 211, room 24 local 212, … (5 places) |
| Var[198] |  | 6 | 15 | global 90 (2), global 65, global 82, global 94, … (5 places) | global 65 (5), global 94 (5), global 111 (5) |
| Var[199] |  | 0 | 3 |  | room 8 object 256 "tapestry", room 8 object 257 "tapestry", room 8 object 258 "tapestry" |
| Var[200] |  | 0 | 6 |  | room 18 local 202 (4), room 20 local 207 (2) |
| Var[201] |  | 0 | 17 |  | room 20 local 210 (17) |
| Var[202] |  | 3 | 6 | global 76, room 28 local 200, room 28 local 201 | room 28 entry (2), room 28 local 215 (2), room 28 local 209, room 28 local 212 |
| Var[203] |  | 0 | 10 |  | room 35 local 204 (10) |
| Var[204] |  | 0 | 10 |  | room 35 local 204 (10) |
| Var[205] |  | 3 | 9 | room 35 local 204, room 35 local 210, room 35 object 588 | room 35 local 204 (9) |
| Var[206] |  | 1 | 9 | room 35 local 211 | room 35 local 211 (9) |
| Var[207] |  | 0 | 29 |  | room 41 local 200 (20), room 41 entry (9) |
| Var[208] |  | 1 | 8 | room 41 local 210 | room 41 local 210 (8) |
| Var[209] |  | 2 | 7 | global 85, room 34 local 201 | room 34 object 562 "boy@@" (3), room 34 entry (2), room 34 local 201 (2) |
| Var[210] |  | 2 | 3 | global 47, room 9 local 213 | room 9 local 214 (3) |
| Var[211] |  | 0 | 3 |  | room 47 local 205 (2), room 47 entry |
| Var[213] |  | 5 | 8 | room 10 local 212 (2), global 1, room 10 local 213, room 10 local 214 | room 10 object 296 "clam" (5), room 10 entry (2), room 10 local 214 |
| Bit[214.0] |  | 1 | 1 | room 1 local 211 | room 1 entry |
| Bit[214.1] |  | 20 | 22 | global 86 (2), global 91 (2), global 53, global 93, … (18 places) | room 10 local 200 (3), global 17 (2), global 31 (2), global 3, … (18 places) |
| Bit[214.2] | walkingToObj | 4 | 0 | global 6 (4) |  |
| Bit[214.3] | clickHandled | 10 | 2 | global 6 (2), room 9 local 214 (2), room 4 object 169, room 4 object 170, … (8 places) | global 6 (2) |
| Bit[214.4] | draftReady | 90 | 3 | global 22 (2), global 26 (2), global 4, global 18, … (88 places) | global 9, global 10, global 20 |
| Bit[214.5] | spinning | 5 | 95 | global 65 (2), global 1, global 20, global 21 | global 22 (2), global 26 (2), global 31 (2), room 41 local 200 (2), … (91 places) |
| Bit[214.6] | notePlaying | 3 | 144 | global 31 (3) | global 46 (4), room 9 local 207 (4), room 19 local 201 (4), room 25 local 206 (4), … (122 places) |
| Bit[214.7] | draftHandled | 98 | 3 | room 2 object 156 "sky" (2), room 6 object 207 "wool" (2), room 6 object 209 "book" (2), room 6 object 210 "heap" (2), … (92 places) | global 26 (3) |
| Bit[214.8] | draftKnown | 3 | 1 | global 23, global 24, global 25 | global 26 |
| Bit[214.9] | draftReversible | 1 | 1 | global 23 | global 22 |
| Bit[214.10] |  | 4 | 24 | global 23, global 34, room 69 entry, room 69 local 205 | global 49 (3), room 6 local 200 (3), room 8 local 217 (3), room 9 object 270 "egg" (3), … (12 places) |
| Bit[214.11] |  | 2 | 3 | global 30, global 31 | global 31 (2), global 27 |
| Bit[214.12] |  | 2 | 2 | global 11, global 31 | global 12, global 13 |
| Bit[214.13] | inCutscene | 6 | 17 | global 1 (2), global 2, global 3, global 4, … (5 places) | room 2 entry (2), room 3 entry (2), room 10 entry (2), global 5, … (14 places) |
| Bit[214.14] |  | 8 | 9 | room 69 local 203 (7), room 69 entry | global 5, global 29, global 49, room 1 local 211, … (9 places) |
| Bit[214.15] | noSpinningHere | 5 | 3 | room 36 exit, room 36 entry, room 41 exit, room 41 local 206, … (5 places) | global 11, global 22, global 31 |
| Bit[215.0] |  | 3 | 2 | room 9 local 231 (2), room 9 local 224 | global 31 (2) |
| Bit[215.1] |  | 1 | 3 | global 106 | room 2 entry, room 23 entry, room 34 entry |
| Bit[215.2] |  | 3 | 1 | room 70 local 200 (2), global 4 | room 70 local 200 |
| Bit[215.3] |  | 5 | 1 | room 70 local 201 (4), global 4 | room 70 object 900 |
| Bit[215.4] |  | 3 | 2 | room 2 local 203 (2), room 2 local 204 | room 2 local 203 (2) |
| Bit[215.5] |  | 1 | 1 | room 28 local 200 | room 28 local 200 |
| Bit[215.6] |  | 4 | 2 | room 41 local 210 (2), room 41 exit, room 41 local 204 | room 41 exit, room 41 object 632 "conversation" |
| Bit[215.7] |  | 6 | 2 | room 41 local 200 (2), room 41 exit, room 41 local 204, room 41 local 207, … (5 places) | room 41 entry (2) |
| Bit[215.9] |  | 13 | 14 | room 54 local 200 (5), global 42 (2), room 9 local 207 (2), room 11 local 201 (2), … (6 places) | global 46 (5), global 49, global 87, room 3 local 200, … (10 places) |
| Bit[215.10] |  | 9 | 12 | global 95, room 9 local 211, room 26 entry, room 45 entry, … (9 places) | room 34 entry (2), room 34 object 558 (2), room 7 object 251, room 7 object 252, … (10 places) |
| Bit[215.11] |  | 2 | 1 | global 46 (2) | room 8 entry |
| Bit[215.12] |  | 2 | 4 | room 8 local 211, room 8 local 212 | room 8 entry, room 8 local 211, room 8 local 212, room 8 object 256 "tapestry" |
| Bit[215.13] |  | 2 | 4 | room 8 local 213, room 8 local 214 | room 8 entry, room 8 local 213, room 8 local 214, room 8 object 257 "tapestry" |
| Bit[215.14] |  | 2 | 4 | room 8 local 215, room 8 local 216 | room 8 entry, room 8 local 215, room 8 local 216, room 8 object 258 "tapestry" |
| Bit[215.15] |  | 1 | 2 | room 10 local 200 | room 10 local 200 (2) |
| Bit[216.0] |  | 2 | 5 | room 33 local 201, room 33 local 203 | room 33 object 544 "steps" (4), room 33 entry |
| Bit[216.1] |  | 2 | 9 | room 35 local 201, room 35 local 203 | room 35 local 204 (8), room 35 entry |
| Bit[216.2] |  | 4 | 6 | global 1, global 86, room 38 local 200, room 38 local 201 | room 38 local 202 (2), room 38 local 203 (2), room 38 entry, room 38 object 610 |
| Bit[216.3] |  | 1 | 1 | global 47 | room 9 local 203 |
| Bit[216.4] |  | 1 | 3 | room 4 local 202 | room 4 entry, room 4 object 176 "thorns", room 4 object 177 "grave" |
| Bit[216.5] |  | 3 | 5 | global 1, room 6 local 203, room 6 local 204 | room 6 object 206 "wool" (4), room 6 entry |
| Bit[216.6] |  | 2 | 5 | room 6 local 205, room 6 local 206 | room 6 object 207 "wool" (4), room 6 entry |
| Bit[216.7] |  | 2 | 5 | room 6 local 207, room 6 local 208 | room 6 object 210 "heap" (4), room 6 entry |
| Bit[216.8] |  | 3 | 5 | global 1, room 6 local 209, room 6 local 210 | room 6 object 211 "cloth rack" (4), room 6 entry |
| Bit[216.9] |  | 5 | 7 | global 1, room 62 local 201, room 62 local 202, room 62 local 203, … (5 places) | room 62 object 809 "gold@" (4), room 62 entry, room 62 local 203, room 62 local 204 |
| Bit[216.10] |  | 4 | 9 | room 62 local 201, room 62 local 202, room 62 local 203, room 62 local 204 | room 62 object 810 "straw" (5), room 62 entry, room 62 local 201, room 62 local 202, … (5 places) |
| Bit[216.11] |  | 1 | 1 | global 48 | room 5 object 203 |
| Bit[216.12] |  | 3 | 1 | room 24 local 201, room 24 local 204, room 24 local 208 | room 24 local 204 |
| Bit[216.13] |  | 1 | 4 | room 6 local 215 | room 6 object 214 "flask" (2), room 6 entry, room 6 local 215 |
| Bit[216.14] |  | 2 | 3 | room 16 local 204, room 20 local 206 | room 16 local 204, room 20 entry, room 20 local 207 |
| Bit[216.15] |  | 4 | 1 | global 55, global 56, global 62, room 20 local 207 | room 20 entry |
| Bit[217.0] |  | 1 | 1 | room 20 local 210 | room 20 local 207 |
| Bit[217.1] |  | 1 | 6 | room 25 local 200 | room 25 local 200 (3), room 25 entry, room 25 object 446, room 25 object 447 "lamb" |
| Bit[217.2] |  | 1 | 5 | global 69 | room 25 local 200 (2), room 25 entry, room 25 object 446, room 25 object 447 "lamb" |
| Bit[217.3] |  | 4 | 11 | global 76, room 28 local 209, room 28 local 210, room 28 local 212 | room 28 entry (4), room 28 local 200 (2), room 28 local 201 (2), global 109, … (6 places) |
| Bit[217.4] |  | 4 | 6 | global 87 (2), room 37 local 205 (2) | room 37 object 605 "woodbin" (4), room 37 entry, room 37 local 205 |
| Bit[217.5] |  | 4 | 2 | global 91, global 95, room 43 local 200, room 43 local 201 | global 91, room 43 entry |
| Bit[217.6] |  | 3 | 1 | global 95, room 43 local 200, room 43 local 201 | room 43 entry |
| Bit[217.7] |  | 5 | 14 | global 87 (2), room 34 local 202 (2), room 34 local 209 | room 34 local 202 (3), room 34 local 216 (2), room 34 local 217 (2), global 85, … (10 places) |
| Bit[217.8] |  | 2 | 1 | room 37 local 203 (2) | global 86 |
| Bit[217.9] |  | 1 | 1 | global 86 | room 37 entry |
| Bit[217.10] |  | 3 | 1 | global 87 (3) | room 37 entry |
| Bit[217.11] |  | 2 | 8 | room 38 local 202 (2) | room 38 object 611 "straw" (4), room 38 entry, room 38 local 200, room 38 local 201, … (5 places) |
| Bit[217.12] |  | 3 | 5 | global 87 (2), room 34 local 209 | room 34 object 560 (2), room 34 entry, room 38 object 611 "straw", room 68 local 201 |
| Bit[217.13] |  | 3 | 1 | global 87 (3) | room 38 entry |
| Bit[217.15] |  | 5 | 3 | room 41 local 206 (5) | room 41 local 200 (2), room 41 local 210 |
| Bit[218.1] |  | 4 | 4 | global 90 (2), room 43 local 202, room 43 local 203 | room 43 entry (3), global 91 |
| Bit[218.2] |  | 1 | 3 | global 95 | room 43 entry, room 43 local 202, room 43 object 640 |
| Bit[218.4] |  | 1 | 6 | global 49 | room 2 object 156 "sky" (2), global 49, room 2 entry, room 11 entry, … (5 places) |
| Bit[218.5] |  | 1 | 3 | room 25 local 204 | room 25 local 200, room 25 object 446, room 25 object 447 "lamb" |
| Bit[218.6] |  | 1 | 1 | room 25 local 205 | room 25 object 447 "lamb" |
| Bit[218.7] |  | 1 | 1 | room 25 local 206 | room 25 object 447 "lamb" |
| Bit[218.8] |  | 0 | 1 |  | room 25 entry |
| Bit[218.9] |  | 0 | 1 |  | room 25 entry |
| Bit[218.11] |  | 3 | 4 | global 101, room 9 local 211, room 9 local 217 | room 9 entry, room 9 local 209, room 9 local 214, room 9 object 268 |
| Bit[218.12] |  | 5 | 4 | room 9 local 218, room 9 local 219, room 9 local 220, room 9 local 223, … (5 places) | room 9 object 273 "Hetchel" (3), room 9 entry |
| Bit[218.13] |  | 5 | 4 | room 9 local 218, room 9 local 219, room 9 local 220, room 9 local 223, … (5 places) | room 9 object 273 "Hetchel" (3), room 9 entry |
| Bit[218.14] |  | 5 | 1 | room 9 local 218, room 9 local 219, room 9 local 220, room 9 local 223, … (5 places) | room 9 entry |
| Bit[219.0] |  | 2 | 1 | room 34 object 560, room 46 entry | room 46 entry |
| Bit[219.1] |  | 2 | 3 | room 31 local 201, room 31 local 202 | room 31 local 203 (2), room 31 entry |
| Bit[219.2] |  | 2 | 1 | room 34 local 212 (2) | global 88 |
| Bit[219.3] |  | 3 | 4 | room 41 local 207 (2), room 41 exit | room 41 local 200 (2), room 41 local 204, room 41 local 210 |
| Bit[219.4] |  | 2 | 7 | room 22 local 214 (2) | room 22 object 405 "chalice" (4), global 108, room 22 entry, room 22 local 214 |
| Bit[219.5] |  | 2 | 2 | global 93 (2) | room 43 entry, room 43 local 202 |
| Bit[219.6] |  | 3 | 1 | global 91, global 93, room 43 local 212 | room 43 entry |
| Bit[219.7] |  | 1 | 1 | global 91 | room 44 entry |
| Bit[219.8] |  | 2 | 5 | global 66, global 67 | room 17 entry, room 17 local 200, room 22 entry, room 22 local 200, … (5 places) |
| Bit[219.9] |  | 1 | 1 | global 108 | room 22 object 405 "chalice" |
| Bit[219.10] |  | 1 | 3 | room 25 local 208 | room 25 entry, room 25 object 446, room 25 object 447 "lamb" |
| Bit[219.11] |  | 1 | 1 | global 109 | global 109 |
| Bit[219.12] |  | 1 | 9 | room 13 entry | global 51 (2), global 52 (2), global 107, room 10 entry, … (7 places) |
| Bit[219.13] |  | 2 | 1 | global 4, room 16 entry | room 16 entry |
| Bit[219.14] |  | 2 | 2 | global 4, room 36 entry | room 36 entry, room 36 local 203 |
| Bit[219.15] |  | 4 | 2 | global 90 (2), global 91 (2) | room 43 entry (2) |
| Bit[220.0] |  | 2 | 1 | global 4, room 3 entry | room 3 entry |
| Bit[220.1] |  | 1 | 1 | global 99 | room 49 entry |
| Bit[220.2] |  | 1 | 2 | global 89 | room 11 entry, room 50 object 722 |
| Bit[220.3] |  | 1 | 1 | room 34 local 207 | room 34 local 207 |
| Bit[220.4] |  | 1 | 5 | room 46 local 204 | global 100 (2), room 47 entry (2), room 47 local 205 |
| Bit[220.5] |  | 1 | 1 | room 47 local 205 | room 47 local 205 |
| Bit[220.6] |  | 1 | 8 | global 98 | room 34 entry (2), room 34 object 558 (2), room 34 object 561 (2), room 34 object 560, … (5 places) |
| Bit[220.7] |  | 1 | 1 | room 34 local 209 | room 34 entry |
| Bit[220.8] |  | 1 | 1 | room 26 local 211 | room 26 object 464 "shepherds" |
| Bit[220.9] |  | 2 | 5 | global 49, global 50 | room 3 entry, room 10 entry, room 10 local 200, room 10 local 203, … (5 places) |
| Bit[220.10] |  | 1 | 2 | global 105 | room 9 object 274 "feather", room 51 object 744 "feather" |
| Bit[220.11] |  | 1 | 1 | room 34 local 201 | room 34 local 201 |
| Bit[220.12] |  | 1 | 1 | global 112 | global 112 |
| Bit[220.13] |  | 2 | 1 | global 4, room 24 entry | room 24 entry |
| Bit[220.14] |  | 2 | 1 | global 4, room 30 entry | room 30 entry |
| Bit[220.15] |  | 2 | 1 | global 85, room 34 local 200 | room 34 entry |
| Bit[221.0] |  | 1 | 1 | global 104 | room 51 entry |
| Bit[221.1] |  | 1 | 2 | room 10 local 214 | room 10 local 212, room 10 local 213 |
| Bit[221.2] |  | 2 | 5 | room 10 local 212, room 10 local 214 | room 10 entry, room 10 local 204, room 10 local 206, room 10 local 214, … (5 places) |
| Bit[221.3] |  | 2 | 1 | room 34 local 207, room 34 local 208 | room 34 entry |
