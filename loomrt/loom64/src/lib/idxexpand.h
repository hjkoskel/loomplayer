/* loom64: the disk index, version 3 (tools/mkdisks/write.go, src/lib/res.c), expanded into the
 * version 2 form the phase 1 and 2 checks walk: "L64I", u8 2, u8 disk, u8 disks, u16 n, n entries of
 * u8 type, u8 id, u8 track, u8 sector (the ids with no resource left out). Included by one program
 * each (IDX: the version 2 table, IDX_MAX its room; IDX3: where the index is read). GPLv2+. */

/* len: what was read at IDX3 (0xFFFF: a failure); returns 0xFFFF if it is not a version 3 index or
 * does not fit, else the expanded length */
static unsigned idx_expand(unsigned len) {
	const unsigned char *t = IDX3 + 8, *e;
	unsigned char k, i;
	unsigned n = 0, at;
	if (len == 0xFFFF || len < 8 || IDX3[0] != 0x4c || IDX3[1] != 0x36 || IDX3[2] != 0x34 || IDX3[3] != 0x49 ||
	    IDX3[4] != 3)
		return 0xFFFF;
	memcpy(IDX, IDX3, 4);
	IDX[4] = 2, IDX[5] = IDX3[5], IDX[6] = IDX3[6];
	e = IDX3 + 8 + IDX3[7] * 3u;
	for (k = 0; k < IDX3[7]; k++, t += 3)
		for (i = 0; i < t[2]; i++, e += 2) {
			if (e + 2 > IDX3 + len) return 0xFFFF;
			if (!e[0] && !e[1]) continue;
			at = 9 + n * 4u;
			if (at + 4 > IDX_MAX) return 0xFFFF;
			IDX[at] = t[0], IDX[at + 1] = (unsigned char)(t[1] + i), IDX[at + 2] = e[0], IDX[at + 3] = e[1];
			++n;
		}
	IDX[7] = (unsigned char)n, IDX[8] = (unsigned char)(n >> 8);
	return 9 + n * 4u;
}
