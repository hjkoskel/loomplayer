/* loom64 resource manager (res.h). GPLv2+.
 *
 * The index (tools/mkdisks/write.go), from the chain at 17/0 of every disk:
 *   "L64I", u8 version 3, u8 disk, u8 disks, u8 types, per type (ascending) u8 type, u8 first id,
 *   u8 ids, then an entry for each id of each type in that order: u8 track, u8 sector of the chain on
 *   this disk; track 0: sector = the disk it is on; 0, 0: no such resource. Every disk's index lists
 *   the same ids, so an entry's position names a resource on any disk. Each chain starts with a 6-byte
 *   header (stored and unpacked lengths, CRC).
 *
 * Whole resources are kept in the heap (resheap.c): first fit, the least recently used evicted.
 *
 * With an REU (res_use_reu; LOOM64PORT.md 14) every chain is copied whole into the REU the first time
 * it is read, and read from there afterwards. Bank 0 holds the cache table: 3 bytes per index entry
 * (the chain's REU address, 0: not cached; the index lists every resource in the same order on every
 * disk, so an entry's position names the resource on any disk); the chains follow from bank 1. A
 * resource unpacked once is also kept unpacked in the REU (a second table after the first: 3 bytes
 * its address, 2 its length), so loading it again is one DMA. A resource whose stored form is bigger
 * than the scratch buffer is unpacked from the REU through it, refilled as the decoder goes.
 *
 * The resources (1.1 MB stored) are more than the game's cache (960 KB). When a chain does not fit, the
 * cache is cleared and starts again (res_flushes counts it; LOOM64PLAYABLE.md step 8): the game goes
 * through its regions in order, so the chains it reads after are the ones it needs. A REU address from
 * before a clear (res_reu_at) is no longer the chain's. Only a chain bigger than the cache's room (none
 * is) goes to the spill area (res_spill, RES_SPILL_MAX bytes; 0: none), not kept in the cache table and
 * copied again from the disk when another chain has been there since; res_reu_at answers 0 for it. */
#ifdef __CC65__
#pragma codesize(push, 100) /* (all of it as -O: much of it resident, RAM) */
#endif
#include <string.h>
#include "fastload.h"
#include "res.h"
#include "resheap.h"
#include "reu.h"

extern unsigned char *lz_src, *lz_dst, *lz_limit;
extern void (*lz_refill)(void);
#pragma zpsym("lz_src")
#pragma zpsym("lz_dst")
#pragma zpsym("lz_limit")
#pragma zpsym("lz_refill")
void __fastcall__ unlz(unsigned len);
void __fastcall__ unlz_stream(unsigned len);
extern unsigned char *crc16_ptr;
#pragma zpsym("crc16_ptr")
extern unsigned crc16;
void crc16_init(void);
void __fastcall__ crc16_add(unsigned len);

void ui_ask(unsigned char want, unsigned char found);
void ui_wait(void);
void ui_progress(void);

unsigned char res_disk, res_disks, res_refused, res_crc_failed;
unsigned res_sectors, res_size, res_load_total, res_load_done;
unsigned long res_spill;
unsigned char res_flushes;
static const unsigned char *spillE; /* the chain in the spill area (0: none) */

static unsigned char *idx, *scratch, *ent0; /* ent0: the first entry */
static unsigned idxMax, scratchSize;

#define U16(p) ((unsigned)(p)[0] | (unsigned)(p)[1] << 8)

static unsigned long reu_slot(const unsigned char *e);
static unsigned reuBanks;
#define REU_TABLE_MAX 2048u /* index entries the cache table holds (6 KB) */
#define UNP_TABLE (REU_TABLE_MAX * 3ul) /* the unpacked copies' table (10 KB) */
/* the parts' unpacked copies (res_get_part: a room's local scripts, by room and number 200-255; 5 bytes
 * each, as UNP_TABLE's), from $4000 in the cache's first bank, below its chains at $10000 */
#define PART_TABLE (UNP_TABLE + REU_TABLE_MAX * 5ul)
#define PART_IDS 128u
#define PART_KEYS 56u
typedef char part_table_fits[PART_TABLE + PART_IDS * PART_KEYS * 5ul <= 0x10000ul ? 1 : -1];
#define ENTRY(e) ((unsigned)((e) - ent0) / 2)
#ifdef IDX_REU
/* The index in the REU at IDX_REU (its RAM: the heap's), only its header and type table in RAM (the
 * buffer res_init gets, IDX_HDR bytes at least). An entry is then a number: ent0 + 2 x its position,
 * never read through; EB(e) fetches its two bytes. Below the cache's chains at $10000, past the parts'
 * table (PART_TABLE). */
#define IDX_REU_MAX 0x0640u
static unsigned long entAt; /* the entries' REU address */
static unsigned char eb[2];
static const unsigned char *eb_get(const unsigned char *e) {
	reu_fetch(eb, entAt + (unsigned)(e - ent0), 2);
	return eb;
}
#define EB(e) eb_get(e)
#define LAST(e) ((void)(e), eb) /* (the entry's bytes lookup fetched last) */
typedef char idx_reu_fits[IDX_REU >= PART_TABLE + PART_IDS * PART_KEYS * 5ul && IDX_REU + IDX_REU_MAX <= 0x10000ul ? 1 : -1];
#else
#define EB(e) (e)
#define LAST(e) (e)
#endif

void res_init(unsigned char *i, unsigned max, unsigned char *h, unsigned hs, unsigned char *s, unsigned ss) {
	idx = i, idxMax = max, scratch = s, scratchSize = ss;
	rh_init(h, hs);
	crc16_init();
}

/* --- sectors --- */

static unsigned char curT, curS; /* the sector in fl_buf (curT 0: none; t may carry FL_FRESH) */

static unsigned char sector(unsigned char t, unsigned char s) {
	if (t == curT && s == curS) return 1;
	fl_t = t, fl_s = s;
	if (fl_read() != 1) {
		curT = 0;
		return 0;
	}
	curT = t, curS = s;
	++res_sectors;
	ui_progress();
	return 1;
}

/* k sectors after t/s in a D81's chain order: tracks 1-39, then 41-80, 40 sectors each */
static void advance(unsigned char *t, unsigned char *s, unsigned k) {
	unsigned char tt = *t, ss = *s;
	ss += (unsigned char)(k % 40);
	tt += (unsigned char)(k / 40);
	if (*t < 40 && tt >= 40) ++tt;
	while (ss >= 40) {
		ss -= 40;
		if (++tt == 40) ++tt;
	}
	*t = tt, *s = ss;
}

/* bytes of a chain on the disk in the drive, header included */
static unsigned char disk_read(const unsigned char *e, unsigned off, unsigned len, unsigned char *dst) {
	unsigned char t, s;
	unsigned n;
	e = EB(e);
	t = e[0], s = e[1];
	advance(&t, &s, off / 254);
	off %= 254;
	while (len) {
		if (!sector(t, s)) return 0;
		n = 254 - off;
		if (n > len) n = len;
		if (!fl_buf[0] && off + n > (unsigned)fl_buf[1] - 1) return 0; /* past the chain's end */
		memcpy(dst, fl_buf + 2 + off, n);
		dst += n, len -= n, off = 0;
		if (len) {
			if (!fl_buf[0]) return 0;
			t = fl_buf[0], s = fl_buf[1];
		}
	}
	return 1;
}

/* --- the index and disks --- */

unsigned char res_mount(void) {
	unsigned char t = 17 | FL_FRESH, s = 0, n; /* (the disk may have changed: not what was read ahead) */
	unsigned len = 0;
	curT = 0; /* a new disk: no sector is known */
	res_disk = 0;
	for (;;) {
		if (!sector(t, s)) return 0;
		n = fl_buf[0] ? 254 : fl_buf[1] - 1;
#ifdef IDX_REU
		if (len + n > IDX_REU_MAX) return 0;
		reu_stash(fl_buf + 2, IDX_REU + len, n);
		if (len < idxMax) memcpy(idx + len, fl_buf + 2, idxMax - len < n ? idxMax - len : n);
#else
		if (len + n > idxMax) return 0;
		memcpy(idx + len, fl_buf + 2, n);
#endif
		len += n;
		if (!fl_buf[0]) break;
		t = fl_buf[0], s = fl_buf[1];
	}
	/* "L64I" in ASCII (cc65 would turn a string literal into PETSCII) */
	if (len < 8 || idx[0] != 0x4c || idx[1] != 0x36 || idx[2] != 0x34 || idx[3] != 0x49 || idx[4] != 3) return 0;
#ifdef IDX_REU
	if (8 + idx[7] * 3u > idxMax) return 0;
	ent0 = (unsigned char *)2; /* (an entry is never 0) */
	entAt = IDX_REU + 8 + idx[7] * 3u;
#else
	ent0 = idx + 8 + idx[7] * 3u;
#endif
	{
		unsigned k = 0;
		unsigned char i;
		for (i = 0; i < idx[7]; i++) k += idx[8 + i * 3 + 2];
		if (8 + idx[7] * 3u + k * 2u > len) return 0;
	}
	res_disks = idx[6];
	return res_disk = idx[5];
}

void res_insert(unsigned char want) {
	unsigned char found;
	if (res_disk == want) return;
	for (;;) {
		found = res_mount();
		if (found == want) return;
		++res_refused;
		ui_ask(want, found);
		ui_wait();
	}
}

/* the entry of a resource, wherever it is */
static const unsigned char *lookup(unsigned char type, unsigned char id) {
	const unsigned char *t = idx + 8, *e;
	unsigned at = 0;
	unsigned char i;
	if (!res_disk) return 0;
	for (i = 0; i < idx[7]; i++, t += 3) {
		if (t[0] == type) {
			if (id < t[1] || id - t[1] >= t[2]) return 0;
			e = ent0 + (at + id - t[1]) * 2u;
			t = EB(e);
			return t[0] || t[1] ? e : 0;
		}
		at += t[2];
	}
	return 0;
}

const unsigned char *res_entry(unsigned char type, unsigned char id) {
	const unsigned char *e = lookup(type, id);
	return e && LAST(e)[0] ? e : 0;
}

/* the disk of the entry lookup just gave (its bytes still in LAST: reu_slot has its own) */
static unsigned char where(const unsigned char *e) {
	if (!e) return 0;
	if (LAST(e)[0]) return res_disk;
	if (reuBanks && ENTRY(e) < REU_TABLE_MAX && reu_slot(e)) return res_disk;
	return LAST(e)[1];
}

unsigned char res_where(unsigned char type, unsigned char id) {
	return where(lookup(type, id));
}

unsigned char res_want_type, res_want_id;

/* (the test build: why res_get last failed, at RES_LOG + 25: 1 no entry, 2 no heap, 3/4 read, 5 unpack,
 * 6 CRC) */
#ifdef RES_LOG
#define RES_FAIL(c) (((unsigned char *)RES_LOG)[25] = (c))
#else
#define RES_FAIL(c) ((void)0)
#endif

const unsigned char *res_need(unsigned char type, unsigned char id) {
	const unsigned char *e = lookup(type, id);
	unsigned char d = where(e);
	res_want_type = type, res_want_id = id;
#ifdef RES_LOG
	{ /* the last 8 asked for (type, id, disk) at RES_LOG, the next slot's index after them */
		unsigned char *l = (unsigned char *)RES_LOG, i = l[24];
		if (i > 21) i = 0;
		l[i] = type, l[i + 1] = id, l[i + 2] = d;
		if (i == 21) l[24] = 0;
		else l[24] = i + 3;
	}
#endif
	if (!d) return 0;
	if (d == res_disk) return e; /* on the disk in the drive, or in the REU: no disk needed */
	res_insert(d);
	return res_entry(type, id);
}

/* --- the REU tier --- */

static unsigned long reuNext;
unsigned res_reu_hits, res_reu_misses;

void res_use_reu(unsigned banks) {
	reuBanks = banks;
	reuNext = 0x10000ul;
	if (banks) {
		reu_clear(0, REU_TABLE_MAX * 3);
		reu_clear(UNP_TABLE, REU_TABLE_MAX * 5);
		reu_clear(PART_TABLE, PART_IDS * PART_KEYS * 5);
	}
}

static unsigned long reu_slot(const unsigned char *e) {
	static unsigned char a[3];
	reu_fetch(a, ENTRY(e) * 3ul, 3);
	return a[0] | (unsigned)a[1] << 8 | (unsigned long)a[2] << 16;
}

/* the chain into the REU from the disk in the drive; returns its REU address, 0 if it cannot */
static unsigned long reu_cache(const unsigned char *e) {
	static unsigned char h[6];
	unsigned long at = reuNext;
	unsigned total, pos, n;
	unsigned char t, s;
	if (!(t = EB(e)[0]) || !disk_read(e, 0, 6, h)) return 0;
	s = EB(e)[1];
	total = (h[0] | (unsigned)h[1] << 8) + 6;
	if (at + total > (unsigned long)reuBanks << 16 && 0x10000ul + total <= (unsigned long)reuBanks << 16) {
		res_use_reu(reuBanks); /* full: cleared, from the start again */
		++res_flushes;
		at = reuNext;
	}
	if (at + total > (unsigned long)reuBanks << 16) { /* bigger than the cache: into the spill area */
		if (!res_spill || total > RES_SPILL_MAX) return 0;
		if (spillE == e) return res_spill;
		at = res_spill;
		spillE = 0;
	}
	res_load_total = total, res_load_done = 0;
	ui_progress();
	for (pos = 0; pos < total; pos += n) {
		if (!sector(t, s)) break;
		n = total - pos > 254 ? 254 : total - pos;
		reu_stash(fl_buf + 2, at + pos, n);
		res_load_done = pos + n;
		if (pos + n < total) {
			if (!fl_buf[0]) break;
			t = fl_buf[0], s = fl_buf[1];
		}
	}
	res_load_total = 0;
	ui_progress();
	if (res_load_done != total) return 0;
	if (at == res_spill) {
		spillE = e;
		return at;
	}
	h[0] = (unsigned char)at, h[1] = (unsigned char)(at >> 8), h[2] = (unsigned char)(at >> 16);
	reu_stash(h, ENTRY(e) * 3ul, 3);
	reuNext = at + total;
	return at;
}

/* the chain's REU address (copied there now if it is not yet); 0 if it cannot be in the REU */
static unsigned long chain_reu(const unsigned char *e) {
	unsigned long a;
	if (!reuBanks || ENTRY(e) >= REU_TABLE_MAX) return 0;
	a = reu_slot(e);
	if (a) ++res_reu_hits;
	else if ((a = reu_cache(e)) != 0) ++res_reu_misses;
	return a;
}

/* bytes of a chain, header included: from the REU when there is one */
static unsigned char chain_read(const unsigned char *e, unsigned off, unsigned len, unsigned char *dst) {
	unsigned long a = chain_reu(e);
	if (a) {
		reu_fetch(dst, a + off, len);
		return 1;
	}
	return disk_read(e, off, len, dst);
}

unsigned char res_read(const unsigned char *e, unsigned off, unsigned len, unsigned char *dst) {
	return chain_read(e, off + 6, len, dst);
}

unsigned long res_reu_at(const unsigned char *e) {
	unsigned long a = chain_reu(e);
	return a && a != res_spill ? a + 6 : 0;
}

/* --- unpacking --- */

static unsigned long srcAt; /* the stream: the REU address of the stored bytes not yet in scratch */
static unsigned srcLeft;
static unsigned char *bufEnd; /* the end of what scratch holds */

/* the decoder is near the end of what scratch holds: what it has not read to the front, then more */
static void refill(void) {
	unsigned keep = bufEnd - lz_src, n;
	memmove(scratch, lz_src, keep);
	n = scratchSize - keep;
	if (n > srcLeft) n = srcLeft;
	if (n) reu_fetch(scratch + keep, srcAt, n);
	srcAt += n, srcLeft -= n;
	lz_src = scratch;
	bufEnd = scratch + keep + n;
	lz_limit = srcLeft ? bufEnd - 129 : (unsigned char *)0xFFFF;
}

/* `stored` bytes from off in the resource's stored form, unpacked into dst; 1 = they were exactly
 * the packed stream */
static unsigned char unpack(const unsigned char *e, unsigned off, unsigned stored, unsigned char *dst,
                            unsigned unpacked) {
	lz_dst = dst;
	if (stored <= scratchSize) {
		if (!res_read(e, off, stored, scratch)) return 0;
		lz_src = scratch;
		unlz(unpacked);
		return lz_src == scratch + stored;
	}
	if (scratchSize < 2 * 129 || (srcAt = chain_reu(e)) == 0) return 0; /* (streams only from the REU) */
	srcAt += 6 + off;
	srcLeft = stored;
	lz_src = bufEnd = scratch;
	lz_refill = refill;
	refill();
	unlz_stream(unpacked);
	return !srcLeft && lz_src == bufEnd;
}

/* the chain's 6-byte header: u16 stored length, u16 unpacked length, u16 CRC-16 */
unsigned char res_head(const unsigned char *e, unsigned char *h) {
	return chain_read(e, 0, 6, h);
}

unsigned char res_unpack(const unsigned char *e, unsigned off, unsigned stored, unsigned char *dst, unsigned unpacked) {
	return unpack(e, off, stored, dst, unpacked);
}

/* (the mark: the unpacked copies' table entry with no address and the length $C5C5, which res_load,
 * looking at the address only, takes for none) */
unsigned char res_checked(const unsigned char *e, unsigned char set) {
	static unsigned char h[5];
	if (!reuBanks || ENTRY(e) >= REU_TABLE_MAX || !reu_slot(e)) return 0;
	if (set) {
		h[0] = h[1] = h[2] = 0, h[3] = h[4] = 0xC5;
		reu_stash(h, UNP_TABLE + ENTRY(e) * 5ul, 5);
		return 1;
	}
	reu_fetch(h, UNP_TABLE + ENTRY(e) * 5ul, 5);
	return !(h[0] | h[1] | h[2]) && h[3] == 0xC5 && h[4] == 0xC5;
}

/* --- whole resources --- */

void res_keep(const unsigned char *p, unsigned char on) {
	rh_keep(p, on);
}

unsigned char *res_keep_moved(unsigned char *p, unsigned char up) {
	return rh_keep_moved(p, up);
}

void res_forget(unsigned char type, unsigned char dead) {
	rh_forget(type, dead);
}

unsigned char *res_get_part(unsigned char type, unsigned char id, unsigned off, unsigned char key,
                            unsigned char keyId) {
	static unsigned char h[6];
	unsigned long u, at; /* (on the C stack: no heap) */
	unsigned char *p = rh_find(key, keyId);
	const unsigned char *e;
	unsigned unpacked;
	if (p) {
		res_size = rh_len(p);
		return p;
	}
	/* unpacked before (and its CRC checked then): a copy in the REU */
	at = 0;
	if (reuBanks && id < PART_IDS && (unsigned char)(keyId - 200) < PART_KEYS) {
		at = PART_TABLE + ((unsigned)id * PART_KEYS + (unsigned char)(keyId - 200)) * 5ul;
		reu_fetch(h, at, 5);
		u = h[0] | (unsigned)h[1] << 8 | (unsigned long)h[2] << 16;
		if (u) {
			unpacked = U16(h + 3);
			p = rh_alloc(key, keyId, unpacked);
			if (!p) { RES_FAIL(2); return 0; }
			reu_fetch(p, u, unpacked);
			res_size = unpacked;
			return p;
		}
	}
	e = res_need(type, id);
	if (!e) { RES_FAIL(1); return 0; }
	if (!res_read(e, off, 6, h)) { RES_FAIL(4); return 0; }
	unpacked = U16(h);
	p = rh_alloc(key, keyId, unpacked);
	if (!p) { RES_FAIL(2); return 0; }
	if (!unpack(e, off + 6, U16(h + 2), p, unpacked)) { RES_FAIL(5); goto fail; }
	crc16 = 0xFFFF;
	crc16_ptr = p;
	crc16_add(unpacked);
	if (crc16 != U16(h + 4)) {
		++res_crc_failed;
		RES_FAIL(6);
		goto fail;
	}
	if (at && unpacked && reuNext + unpacked <= (unsigned long)reuBanks << 16) { /* (as res_load's copies) */
		reu_stash(p, reuNext, unpacked);
		h[0] = (unsigned char)reuNext, h[1] = (unsigned char)(reuNext >> 8), h[2] = (unsigned char)(reuNext >> 16);
		h[3] = (unsigned char)unpacked, h[4] = (unsigned char)(unpacked >> 8);
		reu_stash(h, at, 5);
		reuNext += unpacked;
	}
	res_size = unpacked;
	return p;
fail:
	rh_free(p);
	return 0;
}

/* res_get when the resource is not in the heap (in an overlay bank of its own on the C64: res_get's
 * hit stays resident) */
static unsigned char *res_load(unsigned char type, unsigned char id) {
	static unsigned char h[6];
	unsigned char *p;
	const unsigned char *e;
	unsigned stored, unpacked, crc, k;
	unsigned long u;
	e = res_need(type, id);
	if (!e) { RES_FAIL(1); return 0; }
	k = ENTRY(e);
	/* unpacked before: a copy in the REU */
	if (reuBanks && k < REU_TABLE_MAX) {
		reu_fetch(h, UNP_TABLE + k * 5ul, 5);
		u = h[0] | (unsigned)h[1] << 8 | (unsigned long)h[2] << 16;
		if (u) {
			unpacked = h[3] | (unsigned)h[4] << 8;
			p = rh_alloc(type, id, unpacked);
			if (!p) { RES_FAIL(2); return 0; }
			reu_fetch(p, u, unpacked);
			res_size = unpacked;
			return p;
		}
	}
	if (!chain_read(e, 0, 6, h)) { RES_FAIL(3); return 0; }
	stored = h[0] | (unsigned)h[1] << 8, unpacked = h[2] | (unsigned)h[3] << 8, crc = h[4] | (unsigned)h[5] << 8;
	if (type == RT_COSTUME) {
		/* the tables only: u16 their length, u16 packed length, then packed (the cels follow; the
		 * CRC covers everything, so it is not checked here) */
		if (!res_read(e, 0, 4, h)) { RES_FAIL(4); return 0; }
		unpacked = h[0] | (unsigned)h[1] << 8, stored = h[2] | (unsigned)h[3] << 8;
		p = rh_alloc(type, id, unpacked);
		if (!p) { RES_FAIL(2); return 0; }
		if (!unpack(e, 4, stored, p, unpacked)) { RES_FAIL(5); goto fail; }
	} else {
		p = rh_alloc(type, id, unpacked);
		if (!p) { RES_FAIL(2); return 0; }
		if (!unpack(e, 0, stored, p, unpacked)) { RES_FAIL(5); goto fail; }
		crc16 = 0xFFFF;
		crc16_ptr = p;
		crc16_add(unpacked);
		if (crc16 != crc) {
			++res_crc_failed;
			RES_FAIL(6);
			goto fail;
		}
	}
	/* (an unpacked copy while there is room: when chains no longer fit, the cache is cleared. Keeping a quarter
	 * free for chains made the run before the first clear 7% slower: LOOM64PLAYABLE.md step 8) */
	if (reuBanks && k < REU_TABLE_MAX && unpacked && reuNext + unpacked <= (unsigned long)reuBanks << 16) {
		reu_stash(p, reuNext, unpacked);
		h[0] = (unsigned char)reuNext, h[1] = (unsigned char)(reuNext >> 8), h[2] = (unsigned char)(reuNext >> 16);
		h[3] = (unsigned char)unpacked, h[4] = (unsigned char)(unpacked >> 8);
		reu_stash(h, UNP_TABLE + k * 5ul, 5);
		reuNext += unpacked;
	}
	res_size = unpacked;
	return p;
fail:
	rh_free(p);
	return 0;
}

unsigned char *res_get(unsigned char type, unsigned char id) {
	unsigned char *p = rh_find(type, id);
	if (p) {
		res_size = rh_len(p);
		return p;
	}
#if defined(CTIME) && defined(__CC65__) /* (a measurement: src/gfx/compose.c ctLoad) */
	{
		void __fastcall__ ct_load(unsigned char end);
		ct_load(0);
		p = res_load(type, id);
		ct_load(1);
		return p;
	}
#endif
	return res_load(type, id);
}
