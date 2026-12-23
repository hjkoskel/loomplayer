# loom64 disk plan

Written by `make disks` (`tools/mkdisks -plan`) with the disk images; do not edit by hand.
How the layout is made: [LOOM64PORT.md](../LOOM64PORT.md) section 5. A block is one sector, 254 bytes
of data. Resource numbers are the game's own (rooms, costumes, scripts, sounds).

## Resources

| Type | Count | Unpacked | On disk (blocks) |
|---|---|---|---|
| room logic | 73 | 62 KB | 220 (55 KB) |
| room background | 73 | 1157 KB | 1274 (316 KB) |
| room objects | 73 | 503 KB | 1069 (265 KB) |
| costume | 159 | 365 KB | 1485 (368 KB) |
| script | 115 | 59 KB | 254 (63 KB) |
| sound | 31 | 39 KB | 106 (26 KB) |
| verb image | 9 | 2 KB | 9 (2 KB) |
| resident | 6 | 9 KB | 17 (4 KB) |
| cel list | 73 | 11 KB | 94 (23 KB) |
| local scripts | 54 | 64 KB | 248 (62 KB) |
| **total** | 666 | | **4776 (1185 KB)** |

## Formats compared

| | D81 | D64 |
|---|---|---|
| drive | 1581, 80 tracks, 800 KB | 1541, 35 tracks, 170 KB a side |
| blocks for resources per disk | 3072 (disk 1: 2652) | 592 (disk 1: 172) |
| disks | 2 | 18 |
| blocks used | 5393 | 9966 |
| of which copies | 617 | 5190 |
| disk swaps, practice | 1 | 17 |
| disk swaps, expert | 1 | 17 |

Every disk also keeps 48 blocks free for code overlays and some for its index (D81: 40, D64: 24);
disk 1 keeps 420 more for the engine. The first column is the format written (D81, `make disks`);
the others are layouts for comparison (`DISK_FORMAT=` chooses).

## D81: 2 disks

| Disk | Used | Rooms | Rooms copied here | Costumes | Scripts | Sounds |
|---|---|---|---|---|---|---|
| 1 | 2652 of 2652 | 1-11, 13, 15-16, 18-25, 27-28, 30-32, 53-55, 62-65, 67, 69, 79, 81, 86 | - | 95 | 68 | 31 |
| 2 | 2741 of 3072 | 12, 14, 17, 26, 29, 33-47, 49-52, 56-61, 66, 68, 70, 87 | 2, 7, 9, 11, 19-20, 23 | 88 | 81 | 0 |

A room is listed under the first disk that has it; later disks have copies, for later visits.

### D81 disk 1

2652 of 2652 blocks (658 KB): room logic 132, room background 739, room objects 555, costume 765, script 118, sound 106, verb image 9, resident 17, cel list 51, local scripts 160.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 1-11, 13, 15-16, 18-25, 27-28, 30-32, 53-55, 62-65, 67, 69, 79, 81, 86 | - |
| costumes | 1-15, 17, 19, 22-35, 37-41, 43-56, 58-59, 62-65, 67-69, 71-73, 76-77, 79-83, 85-86, 88, 92-93, 95-96, 98-101, 137, 141-144, 150-151, 154-155, 163-164, 166-167, 169-170 | - |
| scripts | 1-3, 5-8, 10, 14-23, 25-34, 36, 39-40, 42, 44-50, 52, 54, 56-65, 69-76, 78-79, 81-83, 89, 111, 113-114 | - |
| sounds | 1-23, 25-32 | - |
| shared verb images | 0-8 | - |
| resident data | 0-5 | - |

### D81 disk 2

2741 of 3072 blocks (680 KB): room logic 112, room background 686, room objects 607, costume 951, script 177, verb image 5, cel list 56, local scripts 147.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 12, 14, 17, 26, 29, 33-47, 49-52, 56-61, 66, 68, 70, 87 | 2, 7, 9, 11, 19-20, 23 |
| costumes | 16, 18, 36, 57, 60-61, 78, 84, 87, 94, 97, 102-135, 138-140, 145-149, 152-153, 156-162, 165, 168 | 1-2, 4-5, 11, 37-41, 43-44, 51-54, 56, 67-68, 79, 141, 143, 155, 166 |
| scripts | 4, 9, 11-13, 24, 35, 37-38, 41, 43, 51, 53, 55, 66-68, 77, 80, 84-88, 90-110, 112, 115 | 2-3, 5-8, 10, 14-23, 25-34, 36, 39-40, 42, 89, 113-114 |
| shared verb images | - | 0, 5-8 |

### Disk changes in the practice playthrough (1)

| Room visit | Entering room | Disk |
|---|---|---|
| 100 of 180 | 33 | 1 -> 2 |

### Disk changes in the expert playthrough (1)

| Room visit | Entering room | Disk |
|---|---|---|
| 100 of 178 | 33 | 1 -> 2 |

## D64: 18 disks

| Disk | Used | Rooms | Rooms copied here | Costumes | Scripts | Sounds |
|---|---|---|---|---|---|---|
| 1 | 172 of 172 | 69 | - | 2 | 8 | 31 |
| 2 | 592 of 592 | 1-3, 5, 7-8, 17, 53, 56, 70 | - | 23 | 24 | 0 |
| 3 | 592 of 592 | 9, 11-12, 54, 67 | 3, 8 | 33 | 14 | 0 |
| 4 | 592 of 592 | 6, 81 | 3, 5, 7-9 | 31 | 30 | 0 |
| 5 | 592 of 592 | 4, 62-64 | 2-3, 5, 11 | 23 | 40 | 0 |
| 6 | 592 of 592 | 10, 13, 15 | 2-3, 11 | 30 | 50 | 0 |
| 7 | 592 of 592 | 16, 18-21, 23 | 15 | 22 | 39 | 0 |
| 8 | 592 of 592 | 22, 24-25, 55 | 15-16, 23 | 22 | 31 | 0 |
| 9 | 592 of 592 | 27-28, 30-32, 65, 79, 86 | - | 16 | 41 | 0 |
| 10 | 592 of 592 | 29, 33-36, 52 | - | 23 | 28 | 0 |
| 11 | 592 of 592 | 37-40, 58, 68 | 34 | 22 | 28 | 0 |
| 12 | 592 of 592 | 41-44, 60, 87 | 19 | 20 | 35 | 0 |
| 13 | 592 of 592 | 45-46 | 19, 43 | 18 | 35 | 0 |
| 14 | 592 of 592 | 26, 49, 57 | 34, 46 | 20 | 30 | 0 |
| 15 | 592 of 592 | 47, 50, 61 | 11, 20, 46, 49 | 18 | 32 | 0 |
| 16 | 592 of 592 | 14, 51, 59 | 7, 9, 61 | 28 | 34 | 0 |
| 17 | 554 of 592 | 66 | 2, 23 | 19 | 50 | 0 |
| 18 | 360 of 592 | - | 2, 34 | 13 | 38 | 0 |

A room is listed under the first disk that has it; later disks have copies, for later visits.

### D64 disk 1

172 of 172 blocks (43 KB): room logic 3, room background 2, room objects 20, costume 3, script 14, sound 106, resident 17, cel list 1, local scripts 6.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 69 | - |
| costumes | 56, 166 | - |
| scripts | 1, 8-9, 15, 28, 39-40, 44 | - |
| sounds | 1-23, 25-32 | - |
| resident data | 0-5 | - |

### D64 disk 2

592 of 592 blocks (147 KB): room logic 28, room background 200, room objects 143, costume 129, script 48, verb image 1, cel list 11, local scripts 32.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 1-3, 5, 7-8, 17, 53, 56, 70 | - |
| costumes | 1-3, 5-10, 12, 27-33, 57, 141, 143, 164 | 56, 166 |
| scripts | 2-7, 14, 16-17, 19, 32, 36, 42, 45-46, 89, 113-114 | 1, 8, 15, 28, 39, 44 |
| shared verb images | 0 | - |

### D64 disk 3

592 of 592 blocks (147 KB): room logic 20, room background 122, room objects 52, costume 326, script 30, verb image 1, cel list 10, local scripts 31.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 9, 11-12, 54, 67 | 3, 8 |
| costumes | 4, 11, 16, 23, 34-35, 37-40, 43-51, 53, 80 | 1-2, 5, 9-10, 27-32, 56 |
| scripts | 23, 30-31, 33 | 8, 14-17, 28, 32, 39-40, 46 |
| shared verb images | - | 0 |

### D64 disk 4

592 of 592 blocks (147 KB): room logic 27, room background 153, room objects 75, costume 234, script 60, verb image 1, cel list 10, local scripts 32.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 6, 81 | 3, 5, 7-9 |
| costumes | 24-25, 41, 52, 54, 144, 160 | 1-5, 9-10, 12, 16, 27-29, 37-40, 43-44, 49-50, 56-57, 143, 166 |
| scripts | 10, 18, 20-22, 25-27, 34, 47 | 2-3, 5-8, 14-17, 19, 23, 28, 30-31, 36, 39-40, 42, 46 |
| shared verb images | - | 0 |

### D64 disk 5

592 of 592 blocks (147 KB): room logic 28, room background 194, room objects 58, costume 226, script 50, verb image 4, cel list 9, local scripts 23.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 4, 62-64 | 2-3, 5, 11 |
| costumes | 13-14, 18, 22, 26, 60, 84, 150 | 1-5, 8-10, 12, 16, 56-57, 141, 160, 166 |
| scripts | 11-13, 24, 48-50 | 2-10, 14-23, 25-28, 30-34, 36, 39-40, 42, 45 |
| shared verb images | 1-3 | 0 |

### D64 disk 6

592 of 592 blocks (147 KB): room logic 22, room background 119, room objects 86, costume 270, script 64, verb image 1, cel list 8, local scripts 22.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 10, 13, 15 | 2-3, 11 |
| costumes | 15, 17, 19, 55, 58-59, 62-63, 81-82, 167, 169-170 | 1-5, 9-10, 16, 18, 22, 56-57, 60, 84, 141, 160, 166 |
| scripts | 29, 35, 37-38, 41, 43, 51-55, 66 | 2-28, 30-31, 33-34, 36, 39-40, 42, 45, 49-50 |
| shared verb images | - | 0 |

### D64 disk 7

592 of 592 blocks (147 KB): room logic 22, room background 154, room objects 73, costume 238, script 49, verb image 5, cel list 10, local scripts 41.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 16, 18-21, 23 | 15 |
| costumes | 64, 71-73, 79, 86, 88, 92, 95, 154-155, 159, 163 | 1-4, 16, 56-57, 63, 166 |
| scripts | 56-65, 71, 94 | 2-3, 5-10, 14-23, 25-28, 30-31, 36, 39-40 |
| shared verb images | 4-8 | - |

### D64 disk 8

592 of 592 blocks (147 KB): room logic 28, room background 188, room objects 65, costume 212, script 44, verb image 2, cel list 10, local scripts 43.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 22, 24-25, 55 | 15-16, 23 |
| costumes | 65, 67-69, 76, 83, 85, 93, 137, 142 | 1-4, 56-57, 63-64, 86, 92, 95, 166 |
| scripts | 69-70, 73 | 2-3, 5-8, 10, 14-23, 25-28, 30-31, 33-34, 36, 39-40 |
| shared verb images | - | 4-5 |

### D64 disk 9

592 of 592 blocks (147 KB): room logic 25, room background 148, room objects 138, costume 196, script 52, verb image 5, cel list 10, local scripts 18.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 27-28, 30-32, 65, 79, 86 | - |
| costumes | 77, 96, 98-101, 151 | 1-2, 4, 16, 56-57, 67, 76, 155 |
| scripts | 72, 74-76, 78-79, 81-83, 111 | 2-3, 5-8, 10, 14-23, 25-34, 36, 39-40, 70 |
| shared verb images | - | 1-2, 6-8 |

### D64 disk 10

592 of 592 blocks (147 KB): room logic 22, room background 109, room objects 114, costume 274, script 39, cel list 8, local scripts 26.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 29, 33-36, 52 | - |
| costumes | 78, 94, 97, 103-109, 112, 118, 135, 147 | 1-2, 4, 16, 18, 56-57, 67, 166 |
| scripts | 85, 112 | 2-3, 5-10, 14-23, 26-28, 31, 34, 36, 39-40 |

### D64 disk 11

592 of 592 blocks (147 KB): room logic 22, room background 106, room objects 131, costume 254, script 49, cel list 10, local scripts 20.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 37-40, 58, 68 | 34 |
| costumes | 110, 114-115, 117, 120-121, 146, 152-153 | 1, 4-5, 16, 52, 56-57, 67, 94, 103, 112, 118, 166 |
| scripts | 86-88 | 2-3, 5-8, 10, 14-23, 26-28, 31, 36, 39-40, 42 |

### D64 disk 12

592 of 592 blocks (147 KB): room logic 16, room background 124, room objects 82, costume 269, script 67, verb image 3, cel list 10, local scripts 21.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 41-44, 60, 87 | 19 |
| costumes | 111, 113, 116, 126, 132, 134, 145, 156-157 | 1-2, 4, 16, 18, 56, 79, 105-106, 155, 166 |
| scripts | 90-93, 95-96 | 2-3, 5-8, 10, 14-23, 26-28, 30-34, 36, 39-40, 94 |
| shared verb images | - | 6-8 |

### D64 disk 13

592 of 592 blocks (147 KB): room logic 13, room background 86, room objects 102, costume 324, script 48, verb image 3, cel list 7, local scripts 9.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 45-46 | 19, 43 |
| costumes | 102, 122-123, 130, 133, 158 | 1-2, 4, 16, 18, 56-57, 79, 116, 132, 159, 166 |
| scripts | 97, 110 | 2-3, 5-10, 14-23, 26-34, 36, 40, 92, 94-96 |
| shared verb images | - | 6-8 |

### D64 disk 14

592 of 592 blocks (147 KB): room logic 20, room background 104, room objects 136, costume 257, script 45, cel list 7, local scripts 23.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 26, 49, 57 | 34, 46 |
| costumes | 119, 124, 127-128, 165 | 1-2, 4-5, 16, 18, 56-57, 94, 103, 120, 122-123, 160, 166 |
| scripts | 98-99 | 2-3, 5-10, 14-23, 26-28, 31, 34, 36, 40, 42, 97, 110 |

### D64 disk 15

592 of 592 blocks (147 KB): room logic 19, room background 131, room objects 101, costume 250, script 55, verb image 1, cel list 8, local scripts 27.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 47, 50, 61 | 11, 20, 46, 49 |
| costumes | 129, 131, 148-149, 161-162, 168 | 1, 4-5, 56-57, 122-124, 128, 130, 166 |
| scripts | 100, 104 | 2-3, 5-8, 10, 14-23, 26-31, 34, 36, 39-40, 42, 89, 99 |
| shared verb images | - | 5 |

### D64 disk 16

592 of 592 blocks (147 KB): room logic 13, room background 86, room objects 63, costume 345, script 53, cel list 10, local scripts 22.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 14, 51, 59 | 7, 9, 61 |
| costumes | 61, 138-139 | 1, 4-5, 11, 16, 18, 37-41, 43-44, 51-54, 56-57, 60, 84, 124, 130, 143, 148 |
| scripts | 101-102, 105 | 2-3, 5-8, 10, 14-23, 25-31, 34, 36, 39-40, 42, 89, 104 |

### D64 disk 17

554 of 592 blocks (137 KB): room logic 14, room background 85, room objects 81, costume 267, script 75, verb image 1, cel list 6, local scripts 25.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | 66 | 2, 23 |
| costumes | 36, 87, 125 | 4-5, 16, 18, 53, 56-57, 60, 68, 84, 124, 130, 139, 141, 160, 166 |
| scripts | 67-68, 77, 80, 84, 103, 106-109, 115 | 3-17, 19-24, 26-28, 31, 35-43, 51, 53, 55, 66, 102 |
| shared verb images | - | 0 |

### D64 disk 18

360 of 592 blocks (89 KB): room logic 14, room background 67, room objects 63, costume 132, script 58, verb image 1, cel list 5, local scripts 20.

| Contents | First on this disk | Copies (also on an earlier disk) |
|---|---|---|
| rooms (logic, background, objects) | - | 2, 34 |
| costumes | 140 | 5, 16, 18, 56-57, 60, 84, 87, 103, 141, 160, 166 |
| scripts | - | 4, 6-9, 11-16, 24, 26, 28, 35-39, 41, 43, 51, 53, 55, 66-68, 77, 80, 84, 103, 106-109, 113-115 |
| shared verb images | - | 0 |

### Disk changes in the practice playthrough (17)

| Room visit | Entering room | Disk |
|---|---|---|
| 3 of 180 | 1 | 1 -> 2 |
| 13 of 180 | 9 | 2 -> 3 |
| 23 of 180 | 9 | 3 -> 4 |
| 37 of 180 | 4 | 4 -> 5 |
| 49 of 180 | 10 | 5 -> 6 |
| 57 of 180 | 23 | 6 -> 7 |
| 71 of 180 | 22 | 7 -> 8 |
| 82 of 180 | 27 | 8 -> 9 |
| 100 of 180 | 33 | 9 -> 10 |
| 108 of 180 | 37 | 10 -> 11 |
| 122 of 180 | 41 | 11 -> 12 |
| 143 of 180 | 45 | 12 -> 13 |
| 149 of 180 | 34 | 13 -> 14 |
| 156 of 180 | 20 | 14 -> 15 |
| 167 of 180 | 7 | 15 -> 16 |
| 176 of 180 | 66 | 16 -> 17 |
| 179 of 180 | 34 | 17 -> 18 |

### Disk changes in the expert playthrough (17)

| Room visit | Entering room | Disk |
|---|---|---|
| 3 of 178 | 1 | 1 -> 2 |
| 13 of 178 | 9 | 2 -> 3 |
| 23 of 178 | 9 | 3 -> 4 |
| 37 of 178 | 4 | 4 -> 5 |
| 49 of 178 | 10 | 5 -> 6 |
| 57 of 178 | 23 | 6 -> 7 |
| 71 of 178 | 22 | 7 -> 8 |
| 82 of 178 | 27 | 8 -> 9 |
| 100 of 178 | 33 | 9 -> 10 |
| 108 of 178 | 37 | 10 -> 11 |
| 122 of 178 | 41 | 11 -> 12 |
| 141 of 178 | 45 | 12 -> 13 |
| 147 of 178 | 34 | 13 -> 14 |
| 154 of 178 | 20 | 14 -> 15 |
| 165 of 178 | 7 | 15 -> 16 |
| 174 of 178 | 66 | 16 -> 17 |
| 177 of 178 | 34 | 17 -> 18 |

