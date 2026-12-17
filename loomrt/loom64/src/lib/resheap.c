/* loom64: the resource heap (resheap.h): blocks of whole resources, first fit, least recently used
 * evicted. Used by res.c on the C64 and, the same code, by the engine's PC build (tools/p3/host.c),
 * where AddressSanitizer marks free bytes so a stale pointer into an evicted block is caught.
 *
 * A block: u16 size (with this header), u8 type, u8 id, u16 last use (0: free, KEPT: never evicted),
 * u16 the resource's length. GPLv2+. */
#include <string.h>
#include "resheap.h"

#if defined(__SANITIZE_ADDRESS__)
#include <sanitizer/asan_interface.h>
#define POISON(p, n) ASAN_POISON_MEMORY_REGION((p), (n))
#define UNPOISON(p, n) ASAN_UNPOISON_MEMORY_REGION((p), (n))
#else
#define POISON(p, n)
#define UNPOISON(p, n)
#endif

#ifdef RH_TRACE
/* (debug: each allocation, eviction and keep, to the test build's trace: tools/p3/host.c, src/p3/main.c) */
void rh_trace(unsigned char kind, const unsigned char *b, unsigned off);
#define TRACE(kind, b) rh_trace((kind), (b), (unsigned)((b) - heap))
#else
#define TRACE(kind, b)
#endif

#define HDR 8
#define KEPT 0xFFFF
#define U16(p) ((unsigned)(p)[0] | (unsigned)(p)[1] << 8)
#define PUT16(p, v) ((p)[0] = (unsigned char)(v), (p)[1] = (unsigned char)((v) >> 8))

/* (rh_heap, rh_heapSize, rh_stamp: also src/lib/rhfind.s's) */
#define heap rh_heap
#define heapSize rh_heapSize
#define stamp rh_stamp
unsigned char *heap;
unsigned heapSize;
unsigned stamp = 1;

void rh_init(unsigned char *h, unsigned size) {
	heap = h, heapSize = size;
	PUT16(heap, size);
	heap[4] = heap[5] = 0;
	POISON(heap + HDR, size - HDR);
}

/* a new use: blocks used since are younger */
static void tick(void) {
	if (++stamp == KEPT) stamp = 1; /* (wraps: ages are then briefly wrong, never contents) */
}

#ifndef RH_FIND_ASM /* (src/lib/rhfind.s) */
unsigned char *rh_find(unsigned char type, unsigned char id) {
	unsigned char *b = heap, *end = heap + heapSize;
	tick();
	for (; b < end; b += U16(b))
		if (U16(b + 4) && b[2] == type && b[3] == id) {
			if (U16(b + 4) != KEPT) PUT16(b + 4, stamp);
			return b + HDR;
		}
	return 0;
}
#endif

/* merge's, compact's and rh_alloc's variables: statics (cc65 reaches them faster than its stack), on the
 * C64 in zero page (free there, where the heap would pay for them) */
#ifdef __CC65__
#pragma bss-name(push, "ZEROPAGE")
#endif
static unsigned char *mb_, *mend_, *mn_, *cb_, *cn_, *cend_, *cprev_, *ab_, *aend_, *aold_, *afit_;
static unsigned msize_, asize_, aoldest_, aneed_, afree_;
unsigned rh_frame; /* (the stamp when the engine's tick began: resheap.h) */
static unsigned char cmoved_, crb_, crn_;
#ifdef __CC65__
#pragma bss-name(pop)
#endif

/* merges every run of free blocks (statics: cc65 reaches them faster than its stack) */
#define MERGE_BODY \
	for (b = heap, end = heap + heapSize; b < end; b += U16(b)) { \
		if (b[4] | b[5]) continue; \
		for (;;) { \
			n = b + U16(b); \
			if (n >= end || (n[4] | n[5])) break; \
			UNPOISON(n, HDR); \
			size = U16(b) + U16(n); \
			PUT16(b, size); \
			POISON(n, HDR); \
		} \
	}
#define b mb_
#define end mend_
#define n mn_
#define size msize_
static void merge(void) {
	MERGE_BODY
}
/* (the same, in compaction's overlay bank on the C64: compaction merges after each swap) */
static void cmerge(void) {
	MERGE_BODY
}
#undef b
#undef end
#undef n
#undef size


/* A room's logic (res.h type 1) is placed as high as it fits, everything else as low: what a room keeps
 * stays at the top, the running global script at the bottom, and the rest come and go between them. */
#define HIGH(type) ((type) == 1)
/* (res.h: a global script, a local one, a local one of the room left: the VM follows them, rh_moved) */
#define MOVABLE_KEPT(type) ((type) == 5 || (type) == 11 || (type) == 12)

void (*rh_moved)(const unsigned char *from, unsigned char *to);

/* Compaction, when an allocation finds no room. Between kept blocks (pointers to them are held: they
 * stay) the others are put in order: a kept global script lowest (the VM holds only its base, which
 * rh_moved updates, and offsets), the rest low, free space in the middle, HIGH ones high, so the room
 * logic loaded next finds the space in one piece. The engine holds no pointer to a block that is not
 * kept across an allocation, which the PC build's AddressSanitizer checks: a moved block's old place is
 * poisoned. Blocks are swapped with their neighbour, so a pass moves each a step. */
/* the order wanted: 0 a kept global script, 1 the rest, 2 free, 3 HIGH; 4 kept (stays) */
static unsigned char rank(const unsigned char *b) {
	unsigned u = U16(b + 4);
	if (!u) return 2;
	if (u == KEPT) return MOVABLE_KEPT(b[2]) ? 0 : 4;
	return HIGH(b[2]) ? 3 : 1;
}

/* a kept block moved from `from` to `to` (block starts): the engine is told */
static void moved(unsigned char *from, unsigned char *to) {
	if (U16(to + 4) == KEPT && rh_moved) rh_moved(from + HDR, to + HDR);
}

static void reverse(unsigned char *p, unsigned n) {
	unsigned char *q = p + n - 1, t;
	while (p < q) t = *p, *p++ = *q, *q-- = t;
}

/* marks a block's unused bytes (all but a free block's header, the slack after a used one's length) */
static void poison_block(unsigned char *b) {
	POISON(b + (U16(b + 4) ? HDR + U16(b + 6) : HDR), U16(b) - (U16(b + 4) ? HDR + U16(b + 6) : HDR));
	(void)b;
}

void (*rh_stash)(const unsigned char *p, unsigned off, unsigned n);
void (*rh_fetch)(unsigned char *p, unsigned off, unsigned n);
unsigned rh_stageSize;

/* n bytes from src to dst (they may overlap) */
static void move(unsigned char *dst, const unsigned char *src, unsigned n) {
	if (n <= rh_stageSize) {
		rh_stash(src, 0, n);
		rh_fetch(dst, 0, n);
	} else memmove(dst, src, n);
}

/* swaps block b and the one after it (whole blocks, sizes with them) */
static void swap_next(unsigned char *b) {
	unsigned sb = U16(b), sn = U16(b + sb);
	unsigned char *n = b + sb;
	UNPOISON(b, sb + sn);
	if (!U16(b + 4)) { /* free, then a block: the block down */
		move(b, n, HDR + U16(n + 6));
		PUT16(b + sn, sb);
		b[sn + 4] = b[sn + 5] = 0;
		moved(n, b);
	} else if (!U16(n + 4)) { /* a block, then free: the block up */
		move(b + sn, b, HDR + U16(b + 6));
		PUT16(b, sn);
		b[4] = b[5] = 0;
		moved(b, b + sn);
	} else if (sb + sn <= rh_stageSize) { /* two blocks: n's bytes first, then b's */
		rh_stash(b, 0, sb + sn);
		rh_fetch(b, sb, sn);
		rh_fetch(b + sn, 0, sb);
		moved(b, b + sn);
		moved(n, b);
	} else { /* two blocks: rotated */
		reverse(b, sb);
		reverse(n, sn);
		reverse(b, sb + sn);
		moved(b, b + sn);
		moved(n, b);
	}
	poison_block(b);
	poison_block(b + sn);
}

/* (Only neighbours strictly out of order are swapped, never two of a rank: whatever the order of the
 * swaps, the blocks end in the one order sorted by rank, a rank's in their order, between the kept
 * ones. After a swap the scan goes on from the block before it, not from the start.) */
#define b cb_
#define n cn_
#define end cend_
#define prev cprev_
#define moved cmoved_
#define rb crb_
#define rn crn_
static unsigned char compact(void) {
	end = heap + heapSize, moved = 0, prev = 0, b = heap;
	for (;;) {
		n = b + U16(b);
		if (n >= end) break;
		rb = rank(b), rn = rank(n);
		if (rb == 4 || rn == 4 || rb <= rn) {
			prev = b, b = n;
			continue;
		}
		swap_next(b);
		cmerge();
		moved = 1;
		b = prev ? prev : heap; /* (the block now at b may belong lower still) */
		prev = 0;
	}
	return moved;
}
#undef b
#undef n
#undef end
#undef prev
#undef moved
#undef rb
#undef rn

/* First fit, from the top for a HIGH block (a room's logic), from the bottom for the rest. */

#define b ab_
#define end aend_
#define old aold_
#define fit afit_
#define size asize_
#define oldest aoldest_
#define need aneed_
#define freeAll afree_
unsigned char *rh_alloc(unsigned char type, unsigned char id, unsigned len) {
	end = heap + heapSize, need = len + HDR;
	tick();
	if (HIGH(type)) { /* (a room's logic is kept: the top for it, not a gap it would split, nor below the last one's) */
		for (b = heap; b < end; b += U16(b))
			if (HIGH(b[2]) && U16(b + 4) && U16(b + 4) != KEPT) {
				b[4] = b[5] = 0;
				POISON(b + HDR, U16(b) - HDR);
			}
		merge();
		compact();
	}
	for (;;) {
		fit = 0;
		for (b = heap; b < end; b += U16(b)) {
			if (U16(b + 4) || U16(b) < need) continue;
			fit = b;
			if (!HIGH(type)) break;
		}
		if (fit) {
			b = fit;
			size = U16(b);
			if (size - need >= HDR + 16) { /* split: the new block at the end of a high one */
				if (HIGH(type)) {
					PUT16(b, size - need);
					b += size - need;
					UNPOISON(b, HDR);
				} else {
					UNPOISON(b + need, HDR);
					PUT16(b + need, size - need);
					b[need + 4] = b[need + 5] = 0;
				}
				PUT16(b, need);
			}
			b[2] = type, b[3] = id;
			PUT16(b + 4, stamp);
			PUT16(b + 6, len);
			UNPOISON(b + HDR, len);
			TRACE(1, b);
			return b + HDR;
		}
		/* evict the least recently used until there is room in all, then close the gaps (compaction
		 * costs copying: not for each eviction) */
		freeAll = 0;
		for (b = heap; b < end; b += U16(b))
			if (!U16(b + 4)) freeAll += U16(b);
		if (freeAll >= need && compact()) continue;
		/* the least recently used of those not used since the tick began; if all were, the most recently
		 * used (each tick uses the same blocks in turn: evicting the least recently used would evict
		 * the next one needed, every time). */
		old = 0, oldest = KEPT;
		for (b = heap; b < end; b += U16(b))
			if (U16(b + 4) && U16(b + 4) < oldest && U16(b + 4) < rh_frame) oldest = U16(b + 4), old = b;
		if (!old) {
			oldest = 0;
			for (b = heap; b < end; b += U16(b))
				if (U16(b + 4) != KEPT && U16(b + 4) > oldest) oldest = U16(b + 4), old = b;
		}
		if (!old) return 0;
		TRACE(2, old);
		rh_free(old + HDR);
	}
}
#undef b
#undef end
#undef old
#undef fit
#undef size
#undef oldest
#undef need
#undef freeAll

void rh_free(unsigned char *p) {
	unsigned char *b = p - HDR;
	b[4] = b[5] = 0;
	POISON(p, U16(b) - HDR);
	merge();
}

void rh_keep(const unsigned char *p, unsigned char on) {
	unsigned char *b = (unsigned char *)p - HDR;
	if (!p) return;
	if (on) b[4] = b[5] = 0xFF;
	else PUT16(b + 4, stamp);
	TRACE(on ? 3 : 4, b);
}

/* keeps a block, first moved up (up = 1: a room's logic) or down (a global script kept when it starts to
 * run) through the free space next to it: one move, no other block moves. (What is left between kept
 * blocks is put in order when an allocation finds no room: compact.) Returns where it is now; the
 * caller holds the only pointer into it. */
unsigned char *rh_keep_moved(unsigned char *p, unsigned char up) {
	unsigned char *b = p - HDR, *f, *prev = 0, *end = heap + heapSize;
	if (up) {
		while ((f = b + U16(b)) < end && !U16(f + 4)) {
			swap_next(b);
			b += U16(b); /* (the free block's size: it is below now) */
			merge();
		}
	} else {
		for (f = heap; f < b; f += U16(f)) prev = f;
		if (prev && !U16(prev + 4)) {
			swap_next(prev);
			b = prev;
			merge();
		}
	}
	p = b + HDR;
	rh_keep(p, 1);
	return p;
}

void rh_forget(unsigned char type, unsigned char dead) {
	unsigned char *b = heap, *end = heap + heapSize;
	for (; b < end; b += U16(b)) {
		if (!U16(b + 4) || b[2] != type) continue;
		if (U16(b + 4) == KEPT) b[2] = dead;
		else {
			b[4] = b[5] = 0;
			POISON(b + HDR, U16(b) - HDR);
		}
	}
	merge();
}

unsigned rh_len(const unsigned char *p) {
	return U16(p - HDR + 6);
}

#ifndef __CC65__
void rh_dump(FILE *f) {
	unsigned char *b = heap, *end = heap + heapSize;
	for (; b < end; b += U16(b)) {
		UNPOISON(b, HDR);
		if (!U16(b + 4)) fprintf(f, "%5u size %5u  free\n", (unsigned)(b - heap), U16(b));
		else fprintf(f, "%5u size %5u  %u/%u len %u %s\n", (unsigned)(b - heap), U16(b), b[2], b[3], U16(b + 6),
		             U16(b + 4) == KEPT ? "KEPT" : "");
	}
}
#endif
