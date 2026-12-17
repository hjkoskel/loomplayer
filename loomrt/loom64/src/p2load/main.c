/* loom64 phase 2 loader check: the phase 1 check (src/p1check) with the 1581 fast loader
 * (src/lib/fastload.s, src/drive/d1581.s) instead of KERNAL reads, and disk changes as the game
 * will do them: the disk in the drive is identified by its index (sector 17/0: "L64I", disk number),
 * and any other disk, or none, is refused until the right one is in.
 *
 * Test hooks (tools/vice/p2load.py): $02F8 = the disk it wants, a non-zero $02F9 = "it is in",
 * $02F7 = 1 when finished. Results: $02E0 u16 fine, $02E2 u16 failed, $02E4 disks checked, $02E5 first
 * failure (u8 disk, type, id, why: 1 read, 2 length, 3 unpack, 4 CRC, 5 index, 6 the chain's last
 * sector, found by computing its place (tracks 1-39, 41-80, consecutive), differs), $02E9 u8 disks
 * refused, $02EA u32 bytes unpacked, $02EE u32 bytes read (stored), $02F2 u24 jiffies spent reading.
 * GPLv2+. */
#include <stdio.h>
#include <string.h>
#include "../lib/fastload.h"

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
#define IDX ((unsigned char *)0x3100)
#define IDX_MAX 0x0c10u /* (expanded from the version 3 index, read into OUT first: src/lib/idxexpand.h) */
#define IDX3 OUT
#define IDX3_MAX 0x0800u
#define CHAIN ((unsigned char *)0x3d10) /* a chain: the 6-byte header, then the stored form */
#define STORED (CHAIN + 6)
#define STORED_MAX 0x46e0u
#define OUT ((unsigned char *)0x8400)
#define OUT_MAX 0x7c00u

#define R_OK (*(unsigned *)0x02e0)
#define R_BAD (*(unsigned *)0x02e2)
#define R_DISKS (*(unsigned char *)0x02e4)
#define R_FIRST ((unsigned char *)0x02e5)
#define R_REFUSED (*(unsigned char *)0x02e9)
#define R_BYTES (*(unsigned long *)0x02ea)
#define R_READ (*(unsigned long *)0x02ee)
#define R_JIFFIES ((unsigned char *)0x02f2)
#define DONE (*(volatile unsigned char *)0x02f7)
#define WANT (*(volatile unsigned char *)0x02f8)
#define READY (*(volatile unsigned char *)0x02f9)

enum { RT_ROOM_BG = 2, RT_ROOM_OBJ = 3, RT_COSTUME = 4, RT_ROOM_LOCALS = 10 };

static unsigned long jiffies(void) {
	unsigned long t;
	__asm__("sei");
	t = (unsigned long)*(unsigned char *)0xa0 << 16 | (unsigned)*(unsigned char *)0xa1 << 8 | *(unsigned char *)0xa2;
	__asm__("cli");
	return t;
}

static unsigned long reading;

/* follows a chain into dst (at most max bytes); returns its length, 0xFFFF on errors. With clip,
 * a longer chain is read to its end but only its first max bytes are kept. */
static unsigned load_chain(unsigned char t, unsigned char s, unsigned char *dst, unsigned max, unsigned char clip) {
	unsigned len = 0;
	unsigned char n;
	unsigned long t0 = jiffies();
	for (;;) {
		*(unsigned char *)0xd020 = t; /* border: where the drive is */
		fl_t = t, fl_s = s;
		if ((n = fl_read()) != 1) {
			/* the failed read: $02FA status, $02FB track, $02FC sector */
			*(unsigned char *)0x02fa = n, *(unsigned char *)0x02fb = t, *(unsigned char *)0x02fc = s;
			return 0xFFFF;
		}
		n = fl_buf[0] ? 254 : fl_buf[1] - 1;
		if (len + n > max) {
			if (!clip) return 0xFFFF;
			if (len < max) memcpy(dst + len, fl_buf + 2, max - len);
		} else
			memcpy(dst + len, fl_buf + 2, n);
		len += n;
		if (!fl_buf[0]) break;
		t = fl_buf[0], s = fl_buf[1];
	}
	reading += jiffies() - t0;
	return len;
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
	R_READ += len;
	/* random access: on a D81 a chain's sectors are consecutive, so its last one is computable */
	{
		unsigned k = (len - 1) / 254, m = len - k * 254;
		unsigned char t = e[2], s = e[3];
		s += k % 40;
		t += k / 40;
		if (e[2] < 40 && t >= 40) ++t; /* the directory track is skipped */
		while (s >= 40) {
			s -= 40;
			if (++t == 40) ++t;
		}
		fl_t = t, fl_s = s;
		if (fl_read() != 1 || memcmp(fl_buf + 2, CHAIN + k * 254, m)) return 6;
	}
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

/* waits until disk `want` is in and its index is in IDX: any other disk, or none, is refused */
static unsigned char insert(unsigned char want) {
	unsigned len;
	for (;;) {
		len = idx_expand(load_chain(17 | FL_FRESH, 0, IDX3, IDX3_MAX, 1)); /* (a disk maybe changed) */
		/* "L64I" in ASCII (cc65 would turn a string literal into PETSCII) */
		if (len != 0xFFFF && IDX[0] == 0x4c && IDX[1] == 0x36 && IDX[2] == 0x34 && IDX[3] == 0x49 && IDX[4] == 2) {
			if (IDX[5] == want) return 1;
			printf("this is disk %u, not %u\n", IDX[5], want);
		} else
			printf("no loom64 disk\n");
		++R_REFUSED;
		printf("insert disk %u, press space\n", want);
		READY = 0;
		WANT = want;
		while (!READY && !space_down()) ;
		while (space_down()) ;
		READY = 0;
	}
}

int main(void) {
	static const unsigned char *on[40]; /* the chains starting on one track */
	unsigned char want = 1, disk, ndisks, why, tr, j, k;
	unsigned n, i, ok;
	unsigned long t;
	const unsigned char *e;
	*(unsigned char *)0x01 = 0x36; /* BASIC ROM out: RAM at $A000-$BFFF */
	memset((void *)0x02e0, 0, 32);
	DONE = 0;
	crc16_init();
	puts("loom64 phase 2 loader check");
	if (fl_install()) {
		puts("no drive");
		return 1;
	}
	for (;;) {
		insert(want);
		disk = IDX[5], ndisks = IDX[6];
		n = U16(IDX + 7);
		if (9 + n * 4u > IDX_MAX) {
			fail(disk, 0, 5);
			break;
		}
		ok = 0;
		/* in disk order, track by track (the index is sorted by type and id; reading in its order
		 * would time the head's seeks, not the loader) */
		for (tr = 1; tr <= 80; ++tr) {
			k = 0;
			for (i = 0; i < n; i++) {
				e = IDX + 9 + i * 4;
				if (e[2] != tr) continue; /* (track 0: on another disk) */
				for (j = k++; j && on[j - 1][3] > e[3]; --j) on[j] = on[j - 1];
				on[j] = e;
			}
			for (j = 0; j < k; ++j) {
				e = on[j];
				why = check(e);
				if (why) fail(disk, e, why);
				else ++ok, ++R_OK;
			}
		}
		++R_DISKS;
		printf("disk %u of %u: %u fine\n", disk, ndisks, ok);
		if (disk == ndisks) break;
		want = disk + 1;
		/* the game asks only when it finds the wrong disk; so does this check */
	}
	fl_quit();
	t = reading;
	R_JIFFIES[0] = (unsigned char)t, R_JIFFIES[1] = (unsigned char)(t >> 8), R_JIFFIES[2] = (unsigned char)(t >> 16);
	WANT = 0;
	DONE = 1;
	printf("done: %u fine, %u failed, %lu bytes\n", R_OK, R_BAD, R_BYTES);
	*(unsigned char *)0xd020 = R_BAD ? 2 : 5;
	for (;;) ;
	return 0;
}
