# Global scripts

Each global script: its size, its title (where plain from the code), who starts it, what it starts.

| Script | Instructions | Title | Started by | Starts |
|---|---|---|---|---|
| [1](globals/001.txt) | 79 | boot: messages, keys, costumes, sounds; then the title room |  | 6, 44 |
| [2](globals/002.txt) | 11 | cutscene start (VAR_CUTSCENE_START_SCRIPT): no cursor, no input, other scripts frozen |  | 8, 19 |
| [3](globals/003.txt) | 9 | cutscene end (VAR_CUTSCENE_END_SCRIPT) |  | 18 |
| [4](globals/004.txt) | 116 |  | global 5, global 115 | 6, 8, 19, 28, 201, 202, 203, 204, 206, 208, 209 |
| [5](globals/005.txt) | 152 | verb script: every click and key (VAR_VERB_SCRIPT) |  | 4, 6, 7, 8, 9, 10, 21, 28, 43 |
| [6](globals/006.txt) | 87 | clicks in the room: runs for ever, one pass a tick; select, walk to, double-click | global 1, global 4, global 5 | 7, 8 |
| [7](globals/007.txt) | 12 | run object L0's verb L1 (if near enough) | global 5, global 6, global 26 | 8 |
| [8](globals/008.txt) | 14 | show object L0's icon (0: none) | global 2, global 4, global 5, global 6, global 7, global 15, … (79 in all) |  |
| [9](globals/009.txt) | 26 | spin the last draft again (Practice's button, verb 53) | global 5 | 12, 13, 20, 27 |
| [10](globals/010.txt) | 17 | a note clicked on the distaff | global 5 | 11, 12, 13, 20, 27 |
| [11](globals/011.txt) | 13 | "That thread is too high for me!" | global 10, global 31 | 21, 28, 40 |
| [12](globals/012.txt) | 13 | "Maybe I ought to stand a bit closer." | global 9, global 10 | 21, 28 |
| [13](globals/013.txt) | 12 | "I suppose I ought to point at something first." | global 9, global 10 | 21, 28 |
| [14](globals/014.txt) | 11 | room entry, after the room's own (VAR_ENTRY_SCRIPT2) |  | 18 |
| [15](globals/015.txt) | 8 | room exit, after the room's own (VAR_EXIT_SCRIPT2) |  | 8, 28 |
| [16](globals/016.txt) | 3 |  | room 2 entry, room 3 entry, room 4 entry, room 5 entry, room 6 entry, room 7 entry, … (46 in all) |  |
| [17](globals/017.txt) | 43 |  | global 44, global 45, global 46, global 54, global 65, global 87, … (69 in all) | 18, 19 |
| [18](globals/018.txt) | 95 |  | global 3, global 14, global 17, global 29, global 48, global 59, … (25 in all) |  |
| [19](globals/019.txt) | 16 |  | global 2, global 4, global 17, global 29, global 48, global 53, … (24 in all) |  |
| [20](globals/020.txt) | 32 | spin the notes clicked (spun[0..3]) | global 9, global 10 | 21, 22, 28, 31 |
| [21](globals/021.txt) | 16 | spinning ends | global 5, global 11, global 12, global 13, global 20, room 35 local 204 |  |
| [22](globals/022.txt) | 54 | which draft was spun: then cast it (26) | global 20 | 23, 26, 28 |
| [23](globals/023.txt) | 33 | unpack draft L0: draftNotes[0..3] (1..8), spunVerbs, draftKnown, draftReversible | global 22, global 29, global 46, global 49, global 65, global 95, … (33 in all) |  |
| [24](globals/024.txt) | 7 |  |  |  |
| [25](globals/025.txt) | 7 |  | global 65, global 101, room 4 local 200, room 6 local 201, room 6 local 215, room 9 local 200, … (16 in all) |  |
| [26](globals/026.txt) | 31 | cast the spun draft on selectedObj: verbs 85, its own, 86 | global 22 | 7, 28, 36 |
| [27](globals/027.txt) | 63 | show a note spun (Practice) | global 9, global 10, global 30 | 28 |
| [28](globals/028.txt) | 8 | forget the notes spun | global 4, global 5, global 11, global 12, global 13, global 15, … (38 in all) | 36 |
| [29](globals/029.txt) | 52 |  | global 49, global 54, global 104, room 6 local 200, room 8 local 217, room 9 object 270 "egg", … (10 in all) | 18, 19, 23, 30, 40 |
| [30](globals/030.txt) | 5 |  | global 29, global 46, global 65, global 95, room 4 local 201, room 6 local 201, … (33 in all) | 27, 31 |
| [31](globals/031.txt) | 120 | play one note (notePlaying while it sounds) | global 20, global 30 | 11, 40 |
| [32](globals/032.txt) | 5 |  | global 46, global 91, global 92, room 41 entry, room 41 local 212, room 43 local 204, … (9 in all) |  |
| [33](globals/033.txt) | 5 |  | global 46, global 78, global 91, room 15 local 200, room 23 local 200, room 41 exit, … (13 in all) |  |
| [34](globals/034.txt) | 7 |  | global 48, global 49, global 91, room 1 local 211, room 6 local 200, room 8 local 217, … (24 in all) |  |
| [35](globals/035.txt) | 14 |  | room 6 local 211, room 6 local 212, room 62 local 207, room 62 local 208 |  |
| [36](globals/036.txt) | 32 |  | global 26, global 28 |  |
| [37](globals/037.txt) | 11 |  | room 70 exit |  |
| [38](globals/038.txt) | 10 |  |  |  |
| [39](globals/039.txt) | 20 |  | global 44, global 46, global 51, global 52, global 70, global 90, … (17 in all) |  |
| [40](globals/040.txt) | 19 | music L0 (unless off) | global 11, global 29, global 31, global 41, global 46, global 47, … (78 in all) |  |
| [41](globals/041.txt) | 34 | a draft that does nothing here: the puff over the object | room 2 object 154 "leaf", room 2 object 156 "sky", room 4 object 171 "hole", room 4 object 172 "hole", room 4 object 173 "hole", room 4 object 174 "hole", … (62 in all) | 40 |
| [42](globals/042.txt) | 36 |  | global 44, room 2 entry, room 3 entry, room 4 entry, room 10 entry, room 34 entry, … (10 in all) |  |
| [43](globals/043.txt) | 2 |  | global 5 |  |
| [44](globals/044.txt) | 303 |  | global 1 | 17, 39, 42, 45, 113, 114, 200, 201, 202, 210 |
| [45](globals/045.txt) | 46 |  | global 44, global 49, room 2 entry | 17 |
| [46](globals/046.txt) | 833 |  | room 8 object 255 | 17, 23, 30, 32, 33, 39, 40, 201, 202, 203, 204, 205, 206, 207, 208, 209 |
| [47](globals/047.txt) | 374 |  | room 9 local 214, room 9 object 270 "egg" | 40, 210, 233 |
| [48](globals/048.txt) | 50 |  | room 63 object 822 "darkness", room 63 object 823 "darkness" | 8, 18, 19, 34, 40 |
| [49](globals/049.txt) | 163 |  | room 2 object 156 "sky" | 23, 29, 34, 40, 45, 50 |
| [50](globals/050.txt) | 21 |  | global 49 | 202 |
| [51](globals/051.txt) | 81 |  |  | 8, 39, 210, 211, 212, 213 |
| [52](globals/052.txt) | 81 |  | room 10 object 295 | 8, 39, 210, 211, 212, 213 |
| [53](globals/053.txt) | 126 |  | room 13 local 201 | 8, 19 |
| [54](globals/054.txt) | 44 |  | room 13 object 323 | 17, 29, 200 |
| [55](globals/055.txt) | 15 |  |  | 57, 64, 202 |
| [56](globals/056.txt) | 15 |  | room 18 object 371 "crystal" | 57, 64, 202 |
| [57](globals/057.txt) | 13 |  | global 55, global 56 | 71, 200, 207 |
| [58](globals/058.txt) | 8 |  | room 20 local 207, room 20 object 389 "bell" | 59, 200 |
| [59](globals/059.txt) | 17 |  | global 58 | 18, 202 |
| [60](globals/060.txt) | 8 |  | room 20 object 388 "bell" | 61, 201 |
| [61](globals/061.txt) | 13 |  | global 60 | 203 |
| [62](globals/062.txt) | 11 |  | room 18 object 369 "bell" | 63, 203 |
| [63](globals/063.txt) | 9 |  | global 62 | 201, 207 |
| [64](globals/064.txt) | 9 |  | global 55, global 56, room 22 local 204, room 22 local 205 |  |
| [65](globals/065.txt) | 187 |  | room 18 object 370 "sphere" | 8, 17, 23, 25, 28, 30, 40, 200, 201 |
| [66](globals/066.txt) | 68 |  | room 17 local 200 | 68, 200 |
| [67](globals/067.txt) | 61 |  | room 22 local 200, room 22 local 204 | 68, 200, 213 |
| [68](globals/068.txt) | 170 |  | global 66, global 67 |  |
| [69](globals/069.txt) | 227 |  | room 25 local 200, room 25 object 447 "lamb" | 8, 18, 19, 40, 73, 201, 203 |
| [70](globals/070.txt) | 82 |  | room 24 object 433 "sheep" | 39, 74 |
| [71](globals/071.txt) | 7 |  | global 57, room 22 local 204, room 22 local 205 |  |
| [72](globals/072.txt) | 28 |  | room 28 object 465 |  |
| [73](globals/073.txt) | 12 |  | global 69 |  |
| [74](globals/074.txt) | 17 |  | global 70 | 18 |
| [75](globals/075.txt) | 84 |  | room 28 object 466 "dragon", room 28 object 467 "dragon" |  |
| [76](globals/076.txt) | 33 |  | room 28 local 212, room 28 local 215 |  |
| [77](globals/077.txt) | 18 |  | room 30 object 507, room 65 object 828 |  |
| [78](globals/078.txt) | 47 |  | room 65 object 829 "darkness" | 33, 40 |
| [79](globals/079.txt) | 33 |  | room 30 object 509 | 8, 18, 19 |
| [80](globals/080.txt) | 23 |  | room 30 object 510 | 8, 18, 19 |
| [81](globals/081.txt) | 22 |  | room 32 object 538 | 8, 18, 19 |
| [82](globals/082.txt) | 28 |  | room 30 object 508 |  |
| [83](globals/083.txt) | 17 |  | room 31 object 521 | 8, 18, 19 |
| [84](globals/084.txt) | 18 |  | room 30 object 517, room 30 object 518 | 8, 18, 19 |
| [85](globals/085.txt) | 191 |  | room 34 local 201, room 34 object 562 "boy@@" | 210, 211, 216, 217 |
| [86](globals/086.txt) | 182 |  | room 37 local 200 | 201, 202, 204 |
| [87](globals/087.txt) | 428 |  | room 38 object 611 "straw" | 8, 17, 19, 88 |
| [88](globals/088.txt) | 218 |  | global 87 | 40, 212, 214, 215 |
| [89](globals/089.txt) | 43 |  | room 50 object 722 |  |
| [90](globals/090.txt) | 234 |  | room 41 local 204 | 39, 210 |
| [91](globals/091.txt) | 478 |  | room 43 object 644 "cage" | 8, 17, 19, 28, 32, 33, 34, 40, 202, 204, 212, 214, 215, 216 |
| [92](globals/092.txt) | 14 |  | room 44 object 653, room 45 object 656 | 32 |
| [93](globals/093.txt) | 176 |  | room 43 object 651 "orb" | 17 |
| [94](globals/094.txt) | 71 |  | room 43 object 641 "sphere" | 8, 40, 200, 201 |
| [95](globals/095.txt) | 293 |  | room 44 object 654 "Mandible" | 8, 23, 28, 30, 40, 203 |
| [96](globals/096.txt) | 57 |  | room 43 object 640 | 201, 202 |
| [97](globals/097.txt) | 18 |  | room 46 object 685 "hole" | 17 |
| [98](globals/098.txt) | 201 |  | room 34 object 558, room 34 object 560, room 34 object 561, room 34 object 587 "Rusty" | 206, 211, 213 |
| [99](globals/099.txt) | 147 |  | room 49 object 708 "Goodmold" |  |
| [100](globals/100.txt) | 249 |  | room 47 object 698 "swan" | 206 |
| [101](globals/101.txt) | 300 |  | room 9 local 209, room 9 local 214 | 8, 18, 19, 23, 25, 28, 39, 40, 212, 215, 216, 217, 218, 230 |
| [102](globals/102.txt) | 45 |  | room 51 object 742 | 201, 204 |
| [103](globals/103.txt) | 11 |  | room 51 object 743 "Dead One" |  |
| [104](globals/104.txt) | 241 |  | room 9 object 272 "loom" | 29, 39, 40, 202, 203, 205 |
| [105](globals/105.txt) | 102 |  | room 9 object 274 "feather", room 51 object 744 "feather" | 40 |
| [106](globals/106.txt) | 244 |  | room 66 object 834 "myself" | 8, 19, 39, 40, 113, 114, 203, 206, 207 |
| [107](globals/107.txt) | 41 |  | room 13 object 324 | 17, 200 |
| [108](globals/108.txt) | 98 |  | room 22 object 405 "chalice" | 213 |
| [109](globals/109.txt) | 68 |  | room 28 object 470 "gold", room 28 object 471 "gold", room 28 object 472 "gold" | 8, 18, 19 |
| [110](globals/110.txt) | 20 |  | room 46 object 683 "hole" | 17 |
| [111](globals/111.txt) | 62 |  | room 31 object 525 "sphere" | 8, 40, 200, 201, 202 |
| [112](globals/112.txt) | 25 |  | room 34 object 562 "boy@@" |  |
| [113](globals/113.txt) | 21 |  | global 44, global 106, room 2 entry |  |
| [114](globals/114.txt) | 25 |  | global 44, global 106, room 2 entry |  |
| [115](globals/115.txt) | 10 |  |  | 4 |
