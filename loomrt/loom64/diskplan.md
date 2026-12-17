# loom64 disk plan

Written by `make disks` (`tools/mkdisks -plan`) with the disk images; do not edit by hand.
How the layout is made: [LOOM64PORT.md](../LOOM64PORT.md) section 5. A block is one sector, 254 bytes
of data. Resource numbers are the game's own (rooms, costumes, scripts, sounds).

## Resources

| Type | Count | Unpacked | On disk (blocks) |
|---|---|---|---|
| room logic | 73 | 62 KB | 220 (55 KB) |
| room background | 73 | 1157 KB | 1289 (320 KB) |
| room objects | 73 | 503 KB | 1083 (269 KB) |
| costume | 159 | 365 KB | 1485 (368 KB) |
| script | 115 | 59 KB | 254 (63 KB) |
| sound | 31 | 39 KB | 106 (26 KB) |
| verb image | 9 | 2 KB | 9 (2 KB) |
| resident | 6 | 9 KB | 17 (4 KB) |
| cel list | 73 | 11 KB | 94 (23 KB) |
| local scripts | 54 | 64 KB | 248 (62 KB) |
| **total** | 666 | | **4805 (1192 KB)** |

## Formats compared

| | D81 | D64 |
|---|---|---|
| drive | 1581, 80 tracks, 800 KB | 1541, 35 tracks, 170 KB a side |
| blocks for resources per disk | 3072 (disk 1: 2652) | 592 (disk 1: 172) |
| disks | 2 | 19 |
| blocks used | 5556 | 10569 |
| of which copies | 751 | 5764 |
| disk swaps, practice | 1 | 18 |
| disk swaps, expert | 1 | 18 |

Every disk also keeps 48 blocks free for code overlays and some for its index (D81: 40, D64: 24);
disk 1 keeps 420 more for the engine. The first column is the format written (D81, `make disks`);
the others are layouts for comparison (`DISK_FORMAT=` chooses).

## D81: 2 disks

| Disk | Used | Rooms | Rooms copied here | Costumes | Scripts | Sounds |
|---|---|---|---|---|---|---|
| 1 | 2652 of 2652 | 1-13, 15-16, 18-25, 27-28, 30-32, 53-56, 62-65, 67, 69, 79, 81 | - | 97 | 69 | 31 |
| 2 | 2904 of 3072 | 14, 17, 26, 29, 33-47, 49-52, 57-61, 66, 68, 70, 86-87 | 2, 7, 9, 11, 19-20, 23, 30-31 | 90 | 83 | 0 |

A room is listed under the first disk that has it; later disks have copies, for later visits.

### D81 disk 1

2652 of 2652 blocks (658 KB): room logic 134, room background 749, room objects 532, costume 773, script 120, sound 106, verb image 9, resident 17, cel list 52, local scripts 160.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 1-13, 15-16, 18-25, 27-28, 30-32, 53-56, 62-65, 67, 69, 79, 81 | - |
| costumes | 1-15, 17, 19, 22-35, 37-41, 43-56, 58-59, 62-65, 67-69, 71-73, 76-77, 79-83, 85-86, 88, 92-93, 95-96, 98-101, 137, 141-144, 150-151, 154-155, 159, 163-164, 166-170 | - |
| scripts | 1-3, 5-8, 10, 14-23, 25-34, 36, 39-40, 42, 44-50, 52, 54, 56-65, 69-76, 78-79, 81-83, 89, 94, 111, 113-114 | - |
| sounds | 1-23, 25-32 | - |
| shared verb images | 0-8 | - |
| resident data | 0-5 | - |

### D81 disk 2

2904 of 3072 blocks (720 KB): room logic 122, room background 755, room objects 670, costume 963, script 179, verb image 5, cel list 58, local scripts 152.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 14, 17, 26, 29, 33-47, 49-52, 57-61, 66, 68, 70, 86-87 | 2, 7, 9, 11, 19-20, 23, 30-31 |
| costumes | 16, 18, 36, 57, 60-61, 78, 84, 87, 94, 97, 102-135, 138-140, 145-149, 152-153, 156-158, 160-162, 165 | 1-2, 4-5, 11, 37-41, 43-44, 51-54, 56, 67-68, 79, 98, 141, 143, 151, 155, 159, 166, 168 |
| scripts | 4, 9, 11-13, 24, 35, 37-38, 41, 43, 51, 53, 55, 66-68, 77, 80, 84-88, 90-93, 95-110, 112, 115 | 2-3, 5-8, 10, 14-23, 25-34, 36, 39-40, 42, 83, 89, 94, 111, 113-114 |
| shared verb images | - | 0, 5-8 |

### Disk changes in the practice playthrough (1)

| Room visit | Entering room | Disk |
|---|---|---|
| 93 of 180 | 86 | 1 -> 2 |

### Disk changes in the expert playthrough (1)

| Room visit | Entering room | Disk |
|---|---|---|
| 93 of 178 | 86 | 1 -> 2 |

## D64: 19 disks

| Disk | Used | Rooms | Rooms copied here | Costumes | Scripts | Sounds |
|---|---|---|---|---|---|---|
| 1 | 172 of 172 | 69 | - | 2 | 7 | 31 |
| 2 | 592 of 592 | 1-3, 5, 7-8, 17, 53, 56, 70 | - | 23 | 24 | 0 |
| 3 | 592 of 592 | 9, 11-12, 54, 67 | 3, 8 | 34 | 15 | 0 |
| 4 | 592 of 592 | 6, 81 | 3, 5, 7-9 | 30 | 31 | 0 |
| 5 | 592 of 592 | 4, 62-64 | 2-3, 5, 11 | 23 | 35 | 0 |
| 6 | 592 of 592 | 10, 13, 15 | 2-3, 11 | 30 | 41 | 0 |
| 7 | 592 of 592 | 16, 18-21, 23 | 15 | 21 | 38 | 0 |
| 8 | 592 of 592 | 22, 24-25, 55 | 15-16, 23 | 21 | 31 | 0 |
| 9 | 592 of 592 | 27-28, 30, 32, 65, 79 | 24 | 15 | 39 | 0 |
| 10 | 592 of 592 | 31, 33-34, 86 | 30 | 15 | 30 | 0 |
| 11 | 592 of 592 | 29, 35-37, 52, 58 | 34 | 24 | 30 | 0 |
| 12 | 592 of 592 | 38-40, 68 | 34, 37 | 24 | 28 | 0 |
| 13 | 592 of 592 | 41-44, 60, 87 | 19 | 19 | 35 | 0 |
| 14 | 592 of 592 | 45-46 | 19, 43 | 18 | 35 | 0 |
| 15 | 592 of 592 | 26, 49, 57 | 34, 46 | 18 | 29 | 0 |
| 16 | 592 of 592 | 47, 50, 61 | 11, 20, 46, 49 | 17 | 30 | 0 |
| 17 | 592 of 592 | 14, 51, 59 | 7, 9, 61 | 29 | 34 | 0 |
| 18 | 557 of 592 | 66 | 2, 23 | 19 | 50 | 0 |
| 19 | 368 of 592 | - | 2, 34 | 13 | 38 | 0 |

A room is listed under the first disk that has it; later disks have copies, for later visits.

### D64 disk 1

172 of 172 blocks (43 KB): room logic 3, room background 3, room objects 20, costume 3, script 13, sound 106, resident 17, cel list 1, local scripts 6.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 69 | - |
| costumes | 56, 166 | - |
| scripts | 1, 8, 15, 28, 39-40, 44 | - |
| sounds | 1-23, 25-32 | - |
| resident data | 0-5 | - |

### D64 disk 2

592 of 592 blocks (147 KB): room logic 28, room background 200, room objects 144, costume 129, script 47, verb image 1, cel list 11, local scripts 32.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 1-3, 5, 7-8, 17, 53, 56, 70 | - |
| costumes | 1-3, 5-10, 12, 27-33, 57, 141, 143, 164 | 56, 166 |
| scripts | 2-3, 5-7, 9, 14, 16-17, 19, 32, 36, 42, 45-46, 89, 113-114 | 1, 8, 15, 28, 39, 44 |
| shared verb images | 0 | - |

### D64 disk 3

592 of 592 blocks (147 KB): room logic 20, room background 120, room objects 52, costume 327, script 31, verb image 1, cel list 10, local scripts 31.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 9, 11-12, 54, 67 | 3, 8 |
| costumes | 4, 11, 16, 23, 34-35, 37-40, 43-51, 53, 80 | 1-2, 5, 9-10, 27-32, 56, 166 |
| scripts | 23, 30-31, 33 | 8-9, 14-17, 28, 32, 39-40, 46 |
| shared verb images | - | 0 |

### D64 disk 4

592 of 592 blocks (147 KB): room logic 27, room background 147, room objects 76, costume 238, script 61, verb image 1, cel list 10, local scripts 32.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 6, 81 | 3, 5, 7-9 |
| costumes | 18, 24-25, 41, 52, 54, 144 | 1-5, 9-10, 12, 16, 27-29, 37-40, 43-44, 49-50, 56, 143, 166 |
| scripts | 10, 18, 20-22, 25-27, 34, 47 | 2-3, 5-9, 14-17, 19, 23, 28, 30-31, 36, 39-40, 42, 46 |
| shared verb images | - | 0 |

### D64 disk 5

592 of 592 blocks (147 KB): room logic 28, room background 199, room objects 59, costume 226, script 44, verb image 4, cel list 9, local scripts 23.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 4, 62-64 | 2-3, 5, 11 |
| costumes | 13-14, 22, 26, 60, 84, 150, 160 | 1-5, 8-10, 12, 16, 18, 56-57, 141, 166 |
| scripts | 48-50 | 2-3, 5-10, 14-23, 25-28, 30-34, 36, 39-40, 42, 45 |
| shared verb images | 1-3 | 0 |

### D64 disk 6

592 of 592 blocks (147 KB): room logic 22, room background 129, room objects 88, costume 270, script 52, verb image 1, cel list 8, local scripts 22.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 10, 13, 15 | 2-3, 11 |
| costumes | 15, 17, 19, 55, 58-59, 62-63, 81-82, 167, 169-170 | 1-5, 9-10, 16, 18, 22, 56-57, 60, 84, 141, 160, 166 |
| scripts | 4, 11-13, 24, 29, 52, 54 | 2-3, 5-10, 14-23, 25-28, 30-31, 33-34, 36, 39-40, 42, 45, 49-50 |
| shared verb images | - | 0 |

### D64 disk 7

592 of 592 blocks (147 KB): room logic 22, room background 158, room objects 73, costume 235, script 48, verb image 5, cel list 10, local scripts 41.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 16, 18-21, 23 | 15 |
| costumes | 64, 71-73, 79, 86, 88, 92, 95, 154-155, 159, 163 | 1-4, 16, 56, 63, 166 |
| scripts | 56-65, 71, 94 | 2-3, 5-8, 10, 14-23, 25-28, 30-31, 36, 39-40 |
| shared verb images | 4-8 | - |

### D64 disk 8

592 of 592 blocks (147 KB): room logic 28, room background 193, room objects 68, costume 205, script 43, verb image 2, cel list 10, local scripts 43.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 22, 24-25, 55 | 15-16, 23 |
| costumes | 65, 67-69, 76, 85, 93, 137, 142 | 1-4, 16, 56, 63-64, 86, 92, 95, 166 |
| scripts | 69, 73 | 2-3, 5-10, 14-23, 25-28, 30-31, 33-34, 36, 39-40 |
| shared verb images | - | 4-5 |

### D64 disk 9

592 of 592 blocks (147 KB): room logic 26, room background 163, room objects 112, costume 206, script 50, verb image 2, cel list 9, local scripts 24.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 27-28, 30, 32, 65, 79 | 24 |
| costumes | 77, 83, 96, 98, 100 | 1-4, 16, 64-65, 67, 76, 142 |
| scripts | 70, 72, 74-76, 78-79, 81-83 | 2-3, 5-8, 10, 14-23, 26-34, 36, 39-40 |
| shared verb images | - | 1-2 |

### D64 disk 10

592 of 592 blocks (147 KB): room logic 27, room background 120, room objects 161, costume 216, script 37, verb image 3, cel list 8, local scripts 20.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 31, 33-34, 86 | 30 |
| costumes | 78, 94, 99, 101, 112, 118, 151 | 1-2, 4, 16, 56, 67, 98, 155 |
| scripts | 111-112 | 2-3, 5-8, 10, 14-23, 25-28, 30-31, 36, 39-40, 82-83 |
| shared verb images | - | 6-8 |

### D64 disk 11

592 of 592 blocks (147 KB): room logic 22, room background 125, room objects 112, costume 245, script 53, cel list 9, local scripts 26.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 29, 35-37, 52, 58 | 34 |
| costumes | 97, 103-110, 114-115, 135, 147 | 1, 4, 16, 18, 56-57, 94, 112, 118, 160, 166 |
| scripts | 85-87 | 2-8, 10, 14-23, 26-28, 31, 34, 36, 39-40, 112 |

### D64 disk 12

592 of 592 blocks (147 KB): room logic 21, room background 104, room objects 106, costume 283, script 49, cel list 9, local scripts 20.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 38-40, 68 | 34, 37 |
| costumes | 117, 120-121, 146, 152-153 | 1, 4-5, 16, 18, 52, 56-57, 60, 67, 94, 103, 110, 112, 114-115, 118, 166 |
| scripts | 88 | 2-3, 5-10, 14-23, 26-28, 31, 36, 40, 42, 86-87 |

### D64 disk 13

592 of 592 blocks (147 KB): room logic 16, room background 124, room objects 83, costume 268, script 67, verb image 3, cel list 10, local scripts 21.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 41-44, 60, 87 | 19 |
| costumes | 111, 113, 116, 126, 132, 134, 145, 156-157 | 1-2, 4, 16, 18, 56, 79, 105-106, 155 |
| scripts | 90-93, 95-96 | 2-3, 5-8, 10, 14-23, 26-28, 30-34, 36, 39-40, 94 |
| shared verb images | - | 6-8 |

### D64 disk 14

592 of 592 blocks (147 KB): room logic 13, room background 86, room objects 102, costume 324, script 48, verb image 3, cel list 7, local scripts 9.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 45-46 | 19, 43 |
| costumes | 102, 122-123, 130, 133, 158 | 1-2, 4, 16, 18, 56-57, 79, 116, 132, 159, 166 |
| scripts | 97, 110 | 2-3, 5-10, 14-23, 26-34, 36, 40, 92, 94-96 |
| shared verb images | - | 6-8 |

### D64 disk 15

592 of 592 blocks (147 KB): room logic 20, room background 111, room objects 137, costume 250, script 44, cel list 7, local scripts 23.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 26, 49, 57 | 34, 46 |
| costumes | 119, 124, 127-128, 165 | 1-2, 4-5, 16, 18, 56, 94, 103, 120, 122-123, 166 |
| scripts | 98-99 | 2-3, 5-8, 10, 14-23, 26-28, 31, 34, 36, 40, 42, 97, 110 |

### D64 disk 16

592 of 592 blocks (147 KB): room logic 19, room background 138, room objects 102, costume 249, script 48, verb image 1, cel list 8, local scripts 27.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 47, 50, 61 | 11, 20, 46, 49 |
| costumes | 129, 131, 148-149, 161-162, 168 | 1, 4-5, 56-57, 122-124, 128, 130 |
| scripts | 100 | 2-3, 5-8, 10, 14-23, 26-31, 34, 36, 40, 42, 89, 99 |
| shared verb images | - | 5 |

### D64 disk 17

592 of 592 blocks (147 KB): room logic 13, room background 85, room objects 63, costume 346, script 53, cel list 10, local scripts 22.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 14, 51, 59 | 7, 9, 61 |
| costumes | 61, 138-139 | 1, 4-5, 11, 16, 18, 37-41, 43-44, 51-54, 56-57, 60, 84, 124, 130, 143, 148, 166 |
| scripts | 101-102, 104-105 | 2-3, 5-8, 10, 14-23, 25-31, 34, 36, 39-40, 42, 89 |

### D64 disk 18

557 of 592 blocks (138 KB): room logic 14, room background 88, room objects 81, costume 267, script 75, verb image 1, cel list 6, local scripts 25.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 66 | 2, 23 |
| costumes | 36, 87, 125 | 4-5, 16, 18, 53, 56-57, 60, 68, 84, 124, 130, 139, 141, 160, 166 |
| scripts | 35, 37-38, 41, 43, 51, 53, 55, 66-68, 77, 80, 84, 103, 106-109, 115 | 3-17, 19-24, 26-28, 31, 36, 39-40, 42, 102 |
| shared verb images | - | 0 |

### D64 disk 19

368 of 592 blocks (91 KB): room logic 14, room background 74, room objects 64, costume 132, script 58, verb image 1, cel list 5, local scripts 20.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | - | 2, 34 |
| costumes | 140 | 5, 16, 18, 56-57, 60, 84, 87, 103, 141, 160, 166 |
| scripts | - | 4, 6-9, 11-16, 24, 26, 28, 35-39, 41, 43, 51, 53, 55, 66-68, 77, 80, 84, 103, 106-109, 113-115 |
| shared verb images | - | 0 |

### Disk changes in the practice playthrough (18)

| Room visit | Entering room | Disk |
|---|---|---|
| 3 of 180 | 1 | 1 -> 2 |
| 13 of 180 | 9 | 2 -> 3 |
| 23 of 180 | 9 | 3 -> 4 |
| 37 of 180 | 4 | 4 -> 5 |
| 49 of 180 | 10 | 5 -> 6 |
| 57 of 180 | 23 | 6 -> 7 |
| 71 of 180 | 22 | 7 -> 8 |
| 81 of 180 | 24 | 8 -> 9 |
| 92 of 180 | 31 | 9 -> 10 |
| 102 of 180 | 29 | 10 -> 11 |
| 111 of 180 | 38 | 11 -> 12 |
| 122 of 180 | 41 | 12 -> 13 |
| 143 of 180 | 45 | 13 -> 14 |
| 149 of 180 | 34 | 14 -> 15 |
| 156 of 180 | 20 | 15 -> 16 |
| 167 of 180 | 7 | 16 -> 17 |
| 176 of 180 | 66 | 17 -> 18 |
| 179 of 180 | 34 | 18 -> 19 |

### Disk changes in the expert playthrough (18)

| Room visit | Entering room | Disk |
|---|---|---|
| 3 of 178 | 1 | 1 -> 2 |
| 13 of 178 | 9 | 2 -> 3 |
| 23 of 178 | 9 | 3 -> 4 |
| 37 of 178 | 4 | 4 -> 5 |
| 49 of 178 | 10 | 5 -> 6 |
| 57 of 178 | 23 | 6 -> 7 |
| 71 of 178 | 22 | 7 -> 8 |
| 81 of 178 | 24 | 8 -> 9 |
| 92 of 178 | 31 | 9 -> 10 |
| 102 of 178 | 29 | 10 -> 11 |
| 111 of 178 | 38 | 11 -> 12 |
| 122 of 178 | 41 | 12 -> 13 |
| 141 of 178 | 45 | 13 -> 14 |
| 147 of 178 | 34 | 14 -> 15 |
| 154 of 178 | 20 | 15 -> 16 |
| 165 of 178 | 7 | 16 -> 17 |
| 174 of 178 | 66 | 17 -> 18 |
| 177 of 178 | 34 | 18 -> 19 |

