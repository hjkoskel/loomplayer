/* loom64 phase 1 check: boots from disk 1 and verifies every resource on every disk. For each
 * disk it reads the index (the chain from 17/0, format: tools/mkdisks/write.go), then each resource
 * chain: its length must match, it must unpack (src/lib/unlz.s) to exactly the bytes the index says
 * and their CRC-16 must match (src/lib/crc16.s). Backgrounds are unpacked block by block.
 *
 * Works with a 1581 (D81) or a 1541 (D64): both read sectors with U1.
 * Disk changes: it shows "insert disk N" and waits for space; for tests (tools/vice/p1check.py) $02F8
 * holds the disk it wants and a non-zero $02F9 says it is in; $02F7 becomes 1 when it has finished.
 * Results: $02E0 u16 resources fine, $02E2 u16 failed, $02E4 disks checked, $02E5 the first failure
 * (u8 disk, type, id, why: 1 read, 2 length, 3 unpack, 4 CRC, 5 index), $02EA u32 bytes unpacked.
 * GPLv2+. */
#include <cbm.h>
#include <stdio.h>
#include <string.h>

extern unsigned char *lz_src, *lz_dst;
#pragma zpsym("lz_src")
#pragma zpsym("lz_dst")
void __fastcall__ unlz(unsigned len);
extern unsigned char *crc16_ptr;
#pragma zpsym("crc16_ptr")
extern unsigned crc16;
void crc16_init(void);
void __fastcall__ crc16_add(unsigned len);

/* buffers above the program: the index (up to 3.75 KB), a resource's chain (its 6-byte header, then
 * the stored form, up to 18 KB), and the unpacked one (up to 31 KB, to $FFFF: unpacking and the CRC run with the ROMs
 * and I/O switched out and interrupts off) */
#define IDX ((unsigned char *)0x2c00)
#define IDX_MAX 0x0ffau /* (expanded from the version 3 index, read into OUT first: src/lib/idxexpand.h) */
#define IDX3 OUT
#define IDX3_MAX 0x0800u
#define CHAIN ((unsigned char *)0x3bfa) /* a chain: the 6-byte header, then the stored form */
#define STORED (CHAIN + 6)
#define STORED_MAX 0x4800u
#define OUT ((unsigned char *)0x8400)
#define OUT_MAX 0x7c00u

#define R_OK (*(unsigned *)0x02e0)
#define R_BAD (*(unsigned *)0x02e2)
#define R_DISKS (*(unsigned char *)0x02e4)
#define R_FIRST ((unsigned char *)0x02e5)
#define R_BYTES (*(unsigned long *)0x02ea)
#define WANT (*(volatile unsigned char *)0x02f8)
#define READY (*(volatile unsigned char *)0x02f9)

enum { RT_ROOM_BG = 2, RT_ROOM_OBJ = 3, RT_COSTUME = 4, RT_ROOM_LOCALS = 10 };

static unsigned char sec[256];
static char cmd[20];

static unsigned char read_sector(unsigned char t, unsigned char s) {
	unsigned char n;
	n = (unsigned char)sprintf(cmd, "u1 2 0 %u %u", t, s);
	if (cbm_write(15, cmd, n) != n) return 1;
	return cbm_read(2, sec, 256) != 256;
}

/* follows a chain into dst (at most max bytes); returns its length, 0xFFFF on errors. With clip,
 * a longer chain is read to its end but only its first max bytes are kept. */
static unsigned load_chain(unsigned char t, unsigned char s, unsigned char *dst, unsigned max, unsigned char clip) {
	unsigned len = 0;
	unsigned char n;
	for (;;) {
		*(unsigned char *)0xd020 = t; /* border: where the drive is */
		if (read_sector(t, s)) return 0xFFFF;
		n = sec[0] ? 254 : sec[1] - 1;
		if (len + n > max) {
			if (!clip) return 0xFFFF;
			if (len < max) memcpy(dst + len, sec + 2, max - len);
		} else
			memcpy(dst + len, sec + 2, n);
		len += n;
		if (!sec[0]) return len;
		t = sec[0], s = sec[1];
	}
}

#include "../lib/idxexpand.h"

static void fail(unsigned char disk, const unsigned char *e, unsigned char why) {
	if (!R_BAD) {
		R_FIRST[0] = disk;
		R_FIRST[1] = e ? e[0] : 0;
		R_FIRST[2] = e ? e[1] : 0;
		R_FIRST[3] = why;
	}
	++R_BAD;
	printf("  %u %u: error %u\n", e ? e[0] : 0, e ? e[1] : 0, why);
}

#define U16(p) ((unsigned)(p)[0] | (unsigned)(p)[1] << 8)

static unsigned char unpack(const unsigned char *e, unsigned stored, unsigned unpacked);

/* one resource; returns 0 or why it failed */
static unsigned char check(const unsigned char *e) {
	unsigned stored, unpacked, len;
	unsigned char ent[10]; /* type, id, track, sector, then the chain's header */
	unsigned char why;
	len = load_chain(e[2], e[3], CHAIN, STORED_MAX + 6, 0);
	if (len == 0xFFFF) return 1;
	memcpy(ent, e, 4);
	memcpy(ent + 4, CHAIN, 6);
	e = ent;
	stored = U16(e + 4), unpacked = U16(e + 6);
	if (len != stored + 6) return 2;
	crc16 = 0xFFFF;
	__asm__("sei");
	*(unsigned char *)0x01 = 0x30; /* all RAM */
	why = unpack(e, stored, unpacked);
	*(unsigned char *)0x01 = 0x36;
	__asm__("cli");
	if (why) return why;
	R_BYTES += unpacked;
	return crc16 == U16(e + 8) ? 0 : 4;
}

/* unpacks the resource in STORED into OUT and adds it to the CRC; returns 0 or 3 (runs with no ROM or
 * I/O: it must not call the KERNAL) */
static unsigned char unpack(const unsigned char *e, unsigned stored, unsigned unpacked) {
	unsigned total, n;
	unsigned char b, nb, cols, wc;
	if (e[0] == RT_ROOM_BG) {
		/* u8 wc, hc, bg, columns per block, blocks, u16 offsets[blocks+1], the blocks */
		wc = STORED[0], cols = STORED[3], nb = STORED[4];
		total = 0;
		for (b = 0; b < nb; b++) {
			n = (wc - b * cols < cols ? wc - b * cols : cols) * STORED[1] * 18u;
			lz_src = STORED + U16(STORED + 5 + 2 * b);
			lz_dst = OUT;
			unlz(n);
			if (lz_src != STORED + U16(STORED + 7 + 2 * b)) return 3;
			crc16_ptr = OUT;
			crc16_add(n);
			total += n;
		}
		if (total != unpacked) return 3;
	} else if (e[0] == RT_COSTUME) {
		/* u16 tables length, u16 packed length, the packed tables, then the cel area as it is */
		total = U16(STORED);
		n = U16(STORED + 2);
		if (unpacked > OUT_MAX || total > unpacked || 4 + n + (unpacked - total) != stored) return 3;
		lz_src = STORED + 4;
		lz_dst = OUT;
		unlz(total);
		if (lz_src != STORED + 4 + n) return 3;
		memcpy(OUT + total, STORED + 4 + n, unpacked - total);
		crc16_ptr = OUT;
		crc16_add(unpacked);
	} else if (e[0] == RT_ROOM_OBJ) {
		/* u8 blocks, u16 offsets[blocks+1], each block 1,024 bytes packed (the last one the rest) */
		nb = STORED[0];
		total = 0;
		for (b = 0; b < nb; b++) {
			n = unpacked - total < 1024 ? unpacked - total : 1024;
			lz_src = STORED + U16(STORED + 1 + 2 * b);
			lz_dst = OUT;
			unlz(n);
			if (lz_src != STORED + U16(STORED + 3 + 2 * b)) return 3;
			crc16_ptr = OUT;
			crc16_add(n);
			total += n;
		}
		if (total != unpacked || U16(STORED + 1 + 2 * nb) != stored) return 3;
	} else if (e[0] == RT_ROOM_LOCALS) {
		/* per script: u16 length, u16 packed length, u16 CRC-16, packed (the chain's CRC: all of them) */
		total = 0;
		for (n = 0; n < stored; n += 6 + U16(STORED + n + 2)) {
			if (n + 6 > stored || U16(STORED + n) > OUT_MAX) return 3;
			lz_src = STORED + n + 6;
			lz_dst = OUT;
			unlz(U16(STORED + n));
			if (lz_src != STORED + n + 6 + U16(STORED + n + 2)) return 3;
			crc16_ptr = OUT;
			crc16_add(U16(STORED + n));
			total += U16(STORED + n);
		}
		if (n != stored || total != unpacked) return 3;
	} else {
		if (unpacked > OUT_MAX) return 3;
		lz_src = STORED;
		lz_dst = OUT;
		unlz(unpacked);
		if (lz_src != STORED + stored) return 3;
		crc16_ptr = OUT;
		crc16_add(unpacked);
	}
	return 0;
}

static unsigned char space_down(void) {
	*(unsigned char *)0xdc00 = 0x7f;
	return !(*(unsigned char *)0xdc01 & 0x10);
}

int main(void) {
	unsigned char want = 1, disk, ndisks, why;
	unsigned n, i, ok;
	const unsigned char *e;
	*(unsigned char *)0x01 = 0x36; /* BASIC ROM out: RAM at $A000-$BFFF */
	memset((void *)0x02e0, 0, 32);
	*(unsigned char *)0x02f7 = 0;
	crc16_init();
	if (cbm_open(15, 8, 15, "") || cbm_open(2, 8, 2, "#")) {
		puts("disk error");
		return 1;
	}
	puts("loom64 phase 1 check");
	for (;;) {
		/* "L64I" in ASCII (cc65 would turn a string literal into PETSCII) */
		if (idx_expand(load_chain(17, 0, IDX3, IDX3_MAX, 1)) == 0xFFFF || IDX[0] != 0x4c || IDX[1] != 0x36 || IDX[2] != 0x34 ||
		    IDX[3] != 0x49 || IDX[4] != 2) {
			fail(want, 0, 5);
			break;
		}
		disk = IDX[5], ndisks = IDX[6];
		if (disk != want) {
			printf("this is disk %u, insert disk %u\n", disk, want);
		} else {
			n = U16(IDX + 7);
			if (9 + n * 4u > IDX_MAX) {
				fail(disk, 0, 5);
				break;
			}
			ok = 0;
			for (i = 0; i < n; i++) {
				e = IDX + 9 + i * 4;
				if (!e[2]) continue; /* on another disk */
				why = check(e);
				if (why) fail(disk, e, why);
				else ++ok, ++R_OK;
			}
			++R_DISKS;
			printf("disk %u of %u: %u fine\n", disk, ndisks, ok);
			if (disk == ndisks) break;
			want = disk + 1;
			printf("insert disk %u, press space\n", want);
		}
		/* the next disk: the drive must see the change, so close and reopen the channels */
		cbm_close(2);
		cbm_close(15);
		READY = 0;
		WANT = want;
		while (!READY && !space_down()) ;
		while (space_down()) ;
		READY = 0;
		if (cbm_open(15, 8, 15, "i0") || cbm_open(2, 8, 2, "#")) {
			fail(want, 0, 1);
			break;
		}
	}
	WANT = 0;
	*(unsigned char *)0x02f7 = 1;
	printf("done: %u fine, %u failed, %lu bytes\n", R_OK, R_BAD, R_BYTES);
	*(unsigned char *)0xd020 = R_BAD ? 2 : 5;
	for (;;) ;
	return 0;
}
