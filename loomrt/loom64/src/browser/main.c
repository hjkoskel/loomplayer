/* loom64 room browser (phase 2, LOOM64PORT.md 13): every room of the game from disk, through the
 * fast loader and the resource manager (src/lib/res.c), drawn from its background blocks and
 * scrolled column by column from one end to the other. It shows the rooms of the disk in the drive,
 * then asks for the other disks; a wrong disk, or none, is refused. For each room it also loads its
 * logic and cel list into the heap (CRC checked), which exercises the heap's eviction.
 *
 * Screen: text rows 0-1 (title, room, disk requests; row 1 also the progress bar), the room in rows
 * 2-19 (144 lines), as in loomrt's C64 mode.
 *
 * Test hooks (tools/vice/browser.py): $02F7: 1 when finished, 2 at a checkpoint (the screen shows
 * room $02F0 at camera column $02F1); the browser goes on when $02F9 is set (or, with no test
 * running, after 2 seconds; a test sets $02FA to $54 before the program starts, and then it waits).
 * $02F8: the disk it asks for. Results: $02E0 u16 rooms shown, $02E2 u16
 * resources that failed (heap loads, CRC or reads), $02E4 disks used, $02E5 the first failure's
 * reason (1 room logic, 2 cel list, 3 background header, 4 a background block) and $02E6 its room,
 * $02E7 u16 at a checkpoint: the room area's CRC, $02F2 u16 the REU's banks,
 * $02F4 u16 sectors read in the second pass, $02FB/$02FD u16 the sum of the room area's CRCs over
 * every checkpoint of the first and second pass (with an REU they must be equal: the passes show the
 * rooms in different orders, so it is a sum), $02E9 disks refused, $02EA u16
 * sectors read, $02EC u16 frames spent loading and drawing, $02EE u16 the heap's size.
 * GPLv2+. */
#include <string.h>
#include "../lib/fastload.h"
#include "../lib/res.h"
#include "../lib/reu.h"

extern unsigned char *lz_src, *lz_dst;
extern unsigned char *crc16_ptr;
#pragma zpsym("crc16_ptr")
extern unsigned crc16;
void __fastcall__ crc16_add(unsigned len);
#pragma zpsym("lz_src")
#pragma zpsym("lz_dst")
void __fastcall__ unlz(unsigned len);

void display_init(void);
extern unsigned char display_bg, display_lines;
extern volatile unsigned display_frames;

#define SCREEN ((unsigned char *)0xc000)
#define BITMAP ((unsigned char *)0xe000)
#define COLRAM ((unsigned char *)0xd800)
#define ROW0 2 /* the room's first text row */

/* memory (cfg/loom64.cfg): the index, the stored bytes of a heap load and the font in BSS; the heap
 * is the rest (src/lib/heap.s) */
#define IDX_MAX 0x0c00u     /* the index: 2,449 bytes now */
#define SCRATCH_MAX 0x1300u /* the largest stored resource loaded whole: 4,714 bytes */
#define FONT_MAX 0x500u     /* the font: 1,154 bytes */
static unsigned char IDX[IDX_MAX], SCRATCH[SCRATCH_MAX], FONT[FONT_MAX];
extern unsigned char heap_start[];
extern const unsigned heap_size;

#define R_ROOMS (*(unsigned *)0x02e0)
#define R_BAD (*(unsigned *)0x02e2)
#define R_DISKS (*(unsigned char *)0x02e4)
#define R_REFUSED (*(unsigned char *)0x02e9)
#define R_WHY (*(unsigned char *)0x02e5)
#define R_WHERE (*(unsigned char *)0x02e6)
#define R_SECTORS (*(unsigned *)0x02ea)
#define R_FRAMES (*(unsigned *)0x02ec)
#define R_HEAP (*(unsigned *)0x02ee)
#define R_REU (*(unsigned *)0x02f2)    /* the REU's size in 64 KB banks (0: none) */
#define R_PASS2 (*(unsigned *)0x02f4)  /* sectors read in the second pass (with an REU: 0) */
#define R_CRC1 (*(unsigned *)0x02fb)   /* CRC of the room area at every checkpoint: first pass */
#define R_CRC2 (*(unsigned *)0x02fd)   /* ... second pass (must equal the first) */
#define T_CRC (*(unsigned *)0x02e7) /* at a checkpoint: the room area's CRC */
#define T_ROOM (*(unsigned char *)0x02f0)
#define T_CAM (*(unsigned char *)0x02f1)
#define STATE (*(volatile unsigned char *)0x02f7)
#define WANT (*(volatile unsigned char *)0x02f8)
#define ACK (*(volatile unsigned char *)0x02f9)
#define TESTING (*(unsigned char *)0x02fa == 0x54)

/* --- text: the C64 font (resident 0: u8 chars, u8 height, per char u8 width + 8 rows, bit 7
 * leftmost, one bit per multicolour pixel), drawn in colour %01 (screen RAM high nibble) --- */
static const unsigned char *font;

static unsigned char ascii(unsigned char c) {
	/* cc65 turned the string literals into PETSCII */
	if (c >= 0x41 && c <= 0x5a) return c + 0x20;
	if (c >= 0xc1 && c <= 0xda) return c - 0x80;
	return c;
}

static void clear_row(unsigned char row) {
	memset(BITMAP + row * 320, 0, 320);
	memset(SCREEN + row * 40, 0x10, 40); /* %01: white */
}

static void text(unsigned char row, const char *s) {
	unsigned x = 0; /* multicolour pixel */
	unsigned char c, w, y, bits, i;
	const unsigned char *g;
	clear_row(row);
	if (!font) return;
	for (; *s; ++s) {
		c = ascii((unsigned char)*s);
		if (c >= font[0]) continue;
		g = font + 2 + c * 9u;
		w = g[0];
		for (y = 0; y < 8; ++y) {
			bits = g[1 + y];
			for (i = 0; i < w && x + i < 160; ++i)
				if (bits & (0x80 >> i)) {
					unsigned px = x + i;
					BITMAP[row * 320 + (px >> 2) * 8 + y] |= 0x40 >> ((px & 3) * 2);
				}
		}
		x += w;
	}
}

static char *num(char *p, unsigned v) {
	char b[6];
	unsigned char n = 0;
	do b[n++] = (char)('0' + v % 10), v /= 10; while (v);
	while (n) *p++ = b[--n];
	*p = 0;
	return p;
}

/* --- what the resource manager asks of the user interface --- */
static unsigned char loading; /* the progress bar's cells so far (row 1; 40: no bar) */

void ui_progress(void) {
	unsigned char *c;
	if (loading >= 40) return;
	c = BITMAP + 320 + loading * 8 + 3;
	c[0] = c[1] = 0xaa; /* %10: the screen RAM low nibble */
	SCREEN[40 + loading] = 0x17; /* low nibble: yellow */
	++loading;
}

void ui_ask(unsigned char want, unsigned char found) {
	static char m[40];
	char *p = m;
	strcpy(p, found ? "This is disk " : "No LOOM disk in the drive");
	p += strlen(p);
	if (found) p = num(p, found);
	text(0, m);
	strcpy(m, "Please insert LOOM disk ");
	num(m + strlen(m), want);
	text(1, m);
	R_REFUSED = res_refused; /* (the test watches it) */
	WANT = want;
}

static unsigned char key_down(void) {
	*(unsigned char *)0xdc00 = 0;
	return *(unsigned char *)0xdc01 != 0xff;
}

void ui_wait(void) {
	/* the player: any key; the test: $02F9 */
	ACK = 0;
	while (!ACK && !key_down()) ;
	while (key_down()) ;
	ACK = 0;
	WANT = 0;
	clear_row(0);
	clear_row(1);
}

/* --- the room --- */
#define BLOCK 1280u /* (tools/mkdisks blocked) */
#define CELL 10
#define BLOCK_CELLS (BLOCK / CELL)
static unsigned char hdr[3];              /* wc, hc, bg */
static unsigned char nblocks;
static unsigned char offs[2 * 41];        /* block offsets */
static unsigned char packed[BLOCK + 16];  /* a block as stored (at worst a little longer than unpacked) */
static unsigned char block[BLOCK];        /* a block unpacked: BLOCK_CELLS cells, the first one of all the header */
static int curBlock;
static unsigned bgSize; /* the background unpacked */
static const unsigned char *bgEntry;

static unsigned char load_block(unsigned char b) {
	unsigned from, to, n;
	if (curBlock == b) return 1;
	curBlock = -1;
	from = offs[2 * b] | offs[2 * b + 1] << 8;
	to = offs[2 * b + 2] | offs[2 * b + 3] << 8;
	if (b >= nblocks || to - from > sizeof(packed) || !res_read(bgEntry, from, to - from, packed)) return 0;
	n = bgSize - b * BLOCK;
	if (n > BLOCK) n = BLOCK;
	lz_src = packed;
	lz_dst = block;
	unlz(n);
	if (lz_src != packed + (to - from)) return 0;
	curBlock = b;
	return 1;
}

/* n of the room's columns from c on, to screen column x: bitmap, screen RAM and colour RAM of their cells
 * (row by row, as they are stored: every block once) */
static unsigned char draw_columns(unsigned char c, unsigned char n, unsigned char x) {
	unsigned char r, k;
	unsigned at, s; /* the cell's place in the background, on the screen */
	const unsigned char *p;
	for (r = 0; r < hdr[1]; ++r) {
		at = (unsigned)r * hdr[0] + c + 1;
		s = (ROW0 + r) * 40 + x;
		for (k = 0; k < n; ++k, ++at, ++s) {
			if (!load_block(at / BLOCK_CELLS)) return 0;
			p = block + at % BLOCK_CELLS * CELL;
			memcpy(BITMAP + s * 8, p, 8);
			SCREEN[s] = p[8];
			COLRAM[s] = p[9];
		}
	}
	return 1;
}

static void shift_left(void) {
	unsigned char r;
	for (r = ROW0; r < ROW0 + hdr[1]; ++r) {
		memmove(BITMAP + r * 320u, BITMAP + r * 320u + 8, 312);
		memmove(SCREEN + r * 40, SCREEN + r * 40 + 1, 39);
		memmove(COLRAM + r * 40, COLRAM + r * 40 + 1, 39);
	}
}

/* a CRC of what the room area shows (bitmap, screen RAM, colour RAM) at each checkpoint, summed over a
 * pass: the passes must agree */
static unsigned char pass;
static unsigned passCrc[2];

static void room_crc(void) {
	static unsigned char col[40];
	unsigned char r, x;
	unsigned acc = passCrc[pass];
	crc16 = 0xffff;
	crc16_ptr = BITMAP + ROW0 * 320;
	crc16_add(hdr[1] * 320u);
	crc16_ptr = SCREEN + ROW0 * 40;
	crc16_add(hdr[1] * 40u);
	for (r = ROW0; r < ROW0 + hdr[1]; ++r) {
		for (x = 0; x < 40; ++x) col[x] = COLRAM[r * 40 + x] & 15; /* (colour RAM's high nibble is open) */
		crc16_ptr = col;
		crc16_add(40);
	}
	T_CRC = crc16;
	passCrc[pass] = acc + crc16;
}

static void checkpoint(unsigned char room, unsigned char cam) {
	unsigned t;
	room_crc();
	T_ROOM = room, T_CAM = cam;
	ACK = 0;
	STATE = 2;
	t = display_frames;
	while (!ACK && (TESTING || display_frames - t < 100) && !key_down()) ;
	ACK = 0;
	STATE = 0;
}

static char line[40];

/* a failure: counted, and the first one's reason and room kept ($02E5, $02E6) */
static void fail(unsigned char why, unsigned char room) {
	if (!R_BAD++) R_WHY = why, R_WHERE = room;
}

static unsigned char show(unsigned char room) {
	static unsigned char h[6];
	unsigned char cam, max, r;
	unsigned t0 = display_frames;
	char *p;
	bgEntry = res_need(RT_ROOM_BG, room);
	if (!bgEntry) return 0;
	p = line;
	strcpy(p, "Room ");
	p = num(p + 5, room);
	strcpy(p, ", disk ");
	num(p + 7, res_disk);
	text(0, line);
	clear_row(1);
	loading = 0;
	/* its logic and cel list into the heap (checked; this browser does not use them) */
	if (!res_get(RT_ROOM_LOGIC, room)) fail(1, room);
	if (!res_get(RT_CEL_LIST, room)) fail(2, room);
	curBlock = -1;
	if (res_head(bgEntry, h)) bgSize = h[2] | h[3] << 8;
	else bgSize = 0;
	if (!bgSize || !res_read(bgEntry, 0, 1, &nblocks) || nblocks > sizeof(offs) / 2 - 1 ||
	    !res_read(bgEntry, 1, 2 * (nblocks + 1u), offs) || !load_block(0) || block[1] > 18) {
		fail(3, room);
		return 0;
	}
	memcpy(hdr, block, 3);
	display_lines = 0; /* the old room's colour must not show over the new one */
	for (r = ROW0; r < ROW0 + 18; ++r) {
		memset(BITMAP + r * 320u, 0, 320);
		memset(SCREEN + r * 40, 0, 40);
		memset(COLRAM + r * 40, 0, 40);
	}
	display_bg = hdr[2];
	display_lines = hdr[1] * 8;
	if (!draw_columns(0, 40, 0)) {
		fail(4, room);
		return 0;
	}
	R_FRAMES += display_frames - t0;
	clear_row(1);
	loading = 40; /* no bar while scrolling */
	checkpoint(room, 0);
	max = hdr[0] - 40;
	for (cam = 1; cam <= max; ++cam) {
		t0 = display_frames;
		shift_left();
		if (!draw_columns(cam + 39, 1, 39)) {
			fail(4, room);
			return 0;
		}
		R_FRAMES += display_frames - t0;
		if (cam == max / 2 || cam == max) checkpoint(room, cam);
	}
	++R_ROOMS;
	return 1;
}

/* every room: those of the disk in the drive first, then the next disk's (one change per disk) */
static void show_all(unsigned char *done) {
	unsigned char room, d, any;
	for (;;) {
		++R_DISKS;
		for (room = 1; room < 100; ++room)
			if (!done[room] && res_where(RT_ROOM_BG, room) == res_disk) {
				done[room] = 1;
				show(room);
			}
		any = 0; /* the lowest-numbered disk with a room not yet shown */
		for (room = 1; room < 100; ++room)
			if (!done[room] && (d = res_where(RT_ROOM_BG, room)) && (!any || d < any)) any = d;
		if (!any) break;
		res_insert(any);
	}
}

int main(void) {
	static unsigned char done[100];
	memset((void *)0x02e0, 0, 26); /* (not $02FA) */
	STATE = 0;
	if (fl_install()) return 1; /* (needs the KERNAL; afterwards nothing does) */
	__asm__("sei");
	*(unsigned char *)0x01 = 0x35; /* KERNAL and BASIC out, I/O in */
	display_init();
	fl_init(); /* the VIC bank bits of $DD00 changed */
	memset(BITMAP, 0, 8000);
	memset(SCREEN, 0, 1000);
	memset(COLRAM, 0, 1000);
	res_init(IDX, IDX_MAX, heap_start, heap_size, SCRATCH, SCRATCH_MAX);
	R_REU = reu_detect();
	res_use_reu(R_REU);
	R_HEAP = heap_size;
	res_insert(1);
	{ /* a copy of its own: the heap may evict it */
		const unsigned char *f = res_get(RT_RESIDENT, 0);
		if (f && res_size <= FONT_MAX) font = memcpy(FONT, f, res_size);
	}
	text(0, "loom64 room browser");
	show_all(done);
	/* with an REU, every room again: all of it comes from the REU, no disk is read or asked for */
	if (R_REU) {
		unsigned before = res_sectors;
		text(0, "Again, from the REU");
		memset(done, 0, sizeof done);
		pass = 1;
		show_all(done);
		R_PASS2 = res_sectors - before;
	}
	R_REFUSED = res_refused;
	R_SECTORS = res_sectors;
	R_CRC1 = passCrc[0], R_CRC2 = passCrc[1];
	R_BAD += res_crc_failed;
	display_lines = 0;
	text(0, "All rooms shown");
	STATE = 1;
	for (;;) ;
	return 0;
}
