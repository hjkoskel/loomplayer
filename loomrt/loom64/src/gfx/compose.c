/* loom64: the frame as the VIC-II shows it. Ported by hand from loomrt src/c64.c (its C64 mode) to
 * C89, with structures that fit beside the engine (LOOM64PORT.md 16.1) and the same results: a
 * multicolour bitmap (40x25 cells: the room under the camera, verb images, text and boxes encoded into
 * the cells they cover, background splits) and the sprites (the cursor, the actors as 12x21
 * multicolour blocks with 2 shared colours) with the multiplexer's raster program. GPLv2+. */
#include <string.h>
#include <stddef.h>
#ifndef __CC65__
#include <stdio.h>
#include <stdlib.h>
#endif

#include "compose.h"
#include "../engine/celrec.h"
#include "../engine/charset.h"
#include "../engine/gfx.h"
#include "../lib/res.h"

#define COLS 40
#define ROWS 25
#define MCW 160 /* multicolour pixels per line */
#define TRANSP 0xFF
#define SPR_W 12 /* multicolour sprite: 12x21 (24x21 game pixels) */
#define SPR_H 21
#define MASK_STRIDE 256 /* lines per z-plane column in big memory */

/* limits loomrt does not have (gfx_st.overflow counts when one is met) */
#define MAX_RECTS 32
#define MAX_GLYPHS 255
#define MAX_RUNS 64 /* text runs (lines) at once: the game has up to 27 */
#define MAX_COV 254
#define MAX_VS 41 /* sprite blocks $D000-$DA3F (cfg/loom64.cfg): the most either playthrough wants */
#define MAX_CELS 40   /* the cels of all actors in a frame (the game has up to 21) */
#define CEL_BUF 1320  /* one cel's data: the pack's largest is 1306 bytes (mkdisks -sizes) */
#define FONT_MAX 128  /* the C64 font's characters */
#define AV_LINES 320 /* (compose_mux: past these, a line has all 63 cycles: no DMA, no bad line) */
typedef char av_lines_fit[AV_LINES > 256 && AV_LINES <= 512 ? 1 : -1]; /* (dp_build reads dAv by a line's two bytes) */
#define AP_KEY 256 /* (compose_sprites: an actor's key, its counts and overflows) */
#define PIC_W 24      /* an actor's picture is built in slices this many multicolour pixels wide (one sprite: its buffer, with a cel's, then fits the bitmap pass's) */

GfxStats gfx_st;

/* ---- resident data: the C64 font, the colours ---- */

/* Some of the data is placed outside $0801-$BFFF on the C64 (cfg/loom64.cfg, LOOM64PORT.md 16.3.4); cc65's
 * startup clears only BSS, so gfx_load clears them. The font's rows are under the I/O area: read and
 * written only through font_rows / font_rows_put (src/gfx/iofont.s). */
u8 fontN; /* (and fw: the game's disk request, src/game/main.c, writes with the font) */
#ifdef __CC65__
#pragma bss-name(push, "PAGE2BSS")
#endif
u8 fw[FONT_MAX];
static u8 ega[16];
static u8 pcOk; /* (compose_sprites' picture cache: its index is made: pc_make) */
#ifdef __CC65__
#pragma bss-name(pop)
void __fastcall__ font_rows(u8 chr, u8 *dst);       /* dst: 8 bytes */
void __fastcall__ font_rows_put(u8 chr, const u8 *src);
#else
static u8 frows[FONT_MAX][8];
static void font_rows(u8 chr, u8 *dst) { memcpy(dst, frows[chr], 8); }
static void font_rows_put(u8 chr, const u8 *src) { memcpy(frows[chr], src, 8); }
#endif
#ifdef __CC65__
#pragma bss-name(push, "WINBSS")
#endif
#ifdef __CC65__
u8 cdist[16][16]; /* (src/p4/cenc.s reads it) */
#else
static u8 cdist[16][16]; /* loomrt's col_dist, as ranks (tools/mkdisks colourRanks): only compared (all written by gfx_load) */
#endif
#ifdef __CC65__
#pragma bss-name(pop)
#endif

static void placed_clear(void);
static void dirty_all(void);
#ifdef __CC65__
#pragma bss-name(push, "LOWBSS") /* (not from the heap) */
#endif
static u8 muxOk; /* (mux_same: BIG_MUXKEY holds compose_mux's last inputs) */
#ifdef __CC65__
#pragma bss-name(pop)
#endif
static void paint_restore(void);

u8 gfx_load(void) {
	const u8 *p = res_get(RT_RESIDENT, 0);
	u8 c;
	if (!p || res_size < 2) return 0;
	placed_clear();
	dirty_all();
	fontN = p[0];
	if (fontN > FONT_MAX || res_size < 2 + fontN * 9u) return 0;
	for (c = 0; c < fontN; c++) {
		fw[c] = p[2 + c * 9];
		font_rows_put(c, p + 2 + c * 9 + 1);
	}
	p = res_get(RT_RESIDENT, 1);
	if (!p || res_size < 16 + 48 + 256) return 0;
	memcpy(ega, p, 16);
	memcpy(cdist, p + 64, 256);
	return 1;
}

/* an EGA colour as the game shows it (shadow palette), in C64 colours */
static u8 c64col(u8 e) { return ega[G.shadowPalette[e & 15] & 15]; }
#define C64COL(e) ega[G.shadowPalette[(e) & 15] & 15] /* (the same inline: the loops over a palette) */

static void over_limit(void) { gfx_st.overflow++; }

/* ---- cells ---- */

/* (the hot functions keep their locals static: cc65 reaches them much faster than the C stack; none is
 * reentered) */
#ifdef __CC65__
/* (in assembly: its C is the PC build's, below) */
static const Cell *cdC;
static u8 *cdPx, cdBg, cdCols[4], cdB, cdY, cdO;
#pragma optimize(push, off) /* (the optimizer rewrites inline assembly) */
static void cell_decode(const Cell *c, u8 bg, u8 px[32]) {
	cdC = c, cdBg = bg, cdPx = px;
	__asm__("lda %v", cdC);
	__asm__("sta ptr1");
	__asm__("lda %v+1", cdC);
	__asm__("sta ptr1+1");
	__asm__("lda %v", cdPx);
	__asm__("sta ptr2");
	__asm__("lda %v+1", cdPx);
	__asm__("sta ptr2+1");
	/* cols: bg, scr >> 4, scr & 15, col & 15 */
	__asm__("lda %v", cdBg);
	__asm__("sta %v", cdCols);
	__asm__("ldy #%b", (u8)offsetof(Cell, scr));
	__asm__("lda (ptr1),y");
	__asm__("tax");
	__asm__("lsr a");
	__asm__("lsr a");
	__asm__("lsr a");
	__asm__("lsr a");
	__asm__("sta %v+1", cdCols);
	__asm__("txa");
	__asm__("and #15");
	__asm__("sta %v+2", cdCols);
	__asm__("ldy #%b", (u8)offsetof(Cell, col));
	__asm__("lda (ptr1),y");
	__asm__("and #15");
	__asm__("sta %v+3", cdCols);
	__asm__("lda #0");
	__asm__("sta %v", cdY);
	__asm__("sta %v", cdO);
	/* each bitmap byte: its 4 pixels, the first in the top bits */
cd_byte:
	__asm__("ldy %v", cdY);
	__asm__("lda (ptr1),y");
	__asm__("sta %v", cdB);
	__asm__("ldy %v", cdO);
	__asm__("rol a");
	__asm__("rol a");
	__asm__("rol a");
	__asm__("and #3");
	__asm__("tax");
	__asm__("lda %v,x", cdCols);
	__asm__("sta (ptr2),y");
	__asm__("iny");
	__asm__("lda %v", cdB);
	__asm__("lsr a");
	__asm__("lsr a");
	__asm__("lsr a");
	__asm__("lsr a");
	__asm__("and #3");
	__asm__("tax");
	__asm__("lda %v,x", cdCols);
	__asm__("sta (ptr2),y");
	__asm__("iny");
	__asm__("lda %v", cdB);
	__asm__("lsr a");
	__asm__("lsr a");
	__asm__("and #3");
	__asm__("tax");
	__asm__("lda %v,x", cdCols);
	__asm__("sta (ptr2),y");
	__asm__("iny");
	__asm__("lda %v", cdB);
	__asm__("and #3");
	__asm__("tax");
	__asm__("lda %v,x", cdCols);
	__asm__("sta (ptr2),y");
	__asm__("iny");
	__asm__("sty %v", cdO);
	__asm__("inc %v", cdY);
	__asm__("lda %v", cdY);
	__asm__("cmp #8");
	__asm__("bne %g", cd_byte);
}
#pragma optimize(pop)
#else
static void cell_decode(const Cell *c, u8 bg, u8 px[32]) {
	static u8 cols[4], y, b;
	static u8 *p;
	cols[0] = bg, cols[1] = c->scr >> 4, cols[2] = c->scr & 15, cols[3] = c->col & 15;
	p = px;
	for (y = 0; y < 8; y++, p += 4) {
		b = c->bm[y];
		p[0] = cols[b >> 6], p[1] = cols[(b >> 4) & 3], p[2] = cols[(b >> 2) & 3], p[3] = cols[b & 3];
	}
}
#endif

/* the best cell for 32 pixels: background + the 3 colours that matter most; `keep` pixels (drawn over
 * the cell: text, boxes) win their colours first, the rest go to the nearest remaining colour */
#define NONE 0xFF
#ifdef __CC65__
/* (src/p4/cenc.s: cell_encode, and its copy in compose_paint's bank, cell_encode_p) */
u8 cell_encode(Cell *c, u8 bg, const u8 px[32], const u8 *keep);
u8 cell_encode_p(Cell *c, u8 bg, const u8 px[32], const u8 *keep);
#else
/* (cell_encode's; also its copy's, cell_encode_p: never at the same time) */
static u8 ceCount[16], ceKcount[16], ceMap[16], ceSlot[3]; /* map: the code of each colour, NONE until it has one */
static u8 ceI, ceK, ceNs, ceClash, ceS, ceY, ceV, ceBv, ceBest, ceBd, ceDd;
static const u8 *ceCnt, *ceD, *ceP;
static u8 cell_encode(Cell *c, u8 bg, const u8 px[32], const u8 *keep) {
	memset(ceCount, 0, sizeof(ceCount));
	memset(ceKcount, 0, sizeof(ceKcount));
	for (ceI = 0; ceI < 32; ceI++) ceCount[px[ceI]]++;
	if (keep)
		for (ceI = 0; ceI < 32; ceI++)
			if (keep[ceI]) ceKcount[px[ceI]]++;
	memset(ceMap, NONE, sizeof(ceMap));
	ceMap[bg] = 0;
	ceNs = ceClash = 0;
	/* the slots: the most-kept colours first, then the most-used; ties to the lower colour */
	ceCnt = ceKcount;
	while (ceNs < 3) {
		ceBest = NONE, ceBv = 0;
		for (ceK = 0; ceK < 16; ceK++)
			if (ceMap[ceK] == NONE && (ceV = ceCnt[ceK]) > ceBv) ceBest = ceK, ceBv = ceV;
		if (ceBest != NONE) {
			ceSlot[ceNs++] = ceBest;
			ceMap[ceBest] = ceNs;
		} else if (ceCnt == ceKcount) {
			ceCnt = ceCount;
		} else {
			break;
		}
	}
	for (ceK = 0; ceK < 16; ceK++) {
		if (ceMap[ceK] != NONE) continue;
		/* no room for this colour: the nearest that has one */
		ceD = cdist[ceK];
		ceBd = ceD[bg];
		ceMap[ceK] = 0;
		for (ceS = 0; ceS < ceNs; ceS++)
			if ((ceDd = ceD[ceSlot[ceS]]) < ceBd) ceBd = ceDd, ceMap[ceK] = ceS + 1;
		if (ceCount[ceK]) ceClash = 1;
	}
	for (ceY = 0, ceP = px; ceY < 8; ceY++, ceP += 4)
		c->bm[ceY] = ceMap[ceP[0]] << 6 | ceMap[ceP[1]] << 4 | ceMap[ceP[2]] << 2 | ceMap[ceP[3]];
	for (ceS = ceNs; ceS < 3; ceS++) ceSlot[ceS] = 0;
	c->scr = ceSlot[0] << 4 | ceSlot[1];
	c->col = ceSlot[2];
	return ceClash;
}
#define cell_encode_p cell_encode
#endif

/* ---- what changed since the last compose: only the rows whose input changed are composed again ----
 * A row's cells come from the room window row over it (or zero) and its verb cells; then its band (the
 * rectangles, glyph runs and banner painted in it) is encoded into them with the background and the
 * palette. Whatever writes those marks the row; the band is compared as a list (paint_list); the
 * background splits' fixes mark their rows, so the display holds unfixed cells when they are made. */
static u8 winDirty[ROWS]; /* room window rows written since the last compose */
static u8 paintAny;       /* a row has painted sprites in it (fx FX_P) */
static u8 paintN;         /* the leftover sprites it painted (their records in BIG_PAINTSIG) */
static u8 scrDirty[ROWS]; /* screen rows: verb cells (1 changed; 2 cells cleared: changed if the row's cells
                           * are not those shown, BIG_VSHOWN; text_prepare decides) */
static u8 allDirty;       /* everything (gfx_load, gfx_reset, a change in the frame's layout or palette) */

/* ---- the room under the camera ---- */

static int rcRoom = -1, winX0, maskH;
static u8 apN[2]; /* (compose_sprites: the actors kept in each buffer) */
static u16 maskGen; /* goes up with each change to the z-plane under the camera (BIG_WMASK, winX0, maskH) */
static u8 rcW, rcH, rcBg, haveRc;
static u32 objLen;


/* Work memory, shared by what is never in use at the same time:
 *  - the bitmap pass of gfx_compose: the 8 lines of text and boxes being painted (band), the glyphs'
 *    paint order and their runs (layout_text), a row of cells (rowbuf: also the background splits'
 *    fixes after it, and gfx_vic_dump);
 *  - the sprite pass after it: one cel's data (celBuf) and a slice of an actor's picture (pic);
 *  - outside gfx_compose, while the engine draws the room: one column of the room (25 x 18 bytes at
 *    most) and a line of zeros, in celBuf and pic. */
typedef struct {
	u8 i, j;
	int start;
} Run;
/* the layout of the frame: a change means every row is composed again */
typedef struct {
	int screenB, screenH;
	u8 roomShown, room0, haveRc, rcBg, rcH, pal[16];
} Frame;
/* an actor's cel and the actor (gfx_actor_cel, gfx_actor_end) */
typedef struct {
	u8 cost, w, h, zbuf;
	u16 off, len;
	int x0, y0;
	s8 dir;
} CelRef;

typedef struct {
	u8 pal[16], masked, cel0, ncels; /* its cels: cels[cel0 ..] */
	int xstart, mainH, screenB;
	int ox, oy, w, h, miny, maxy; /* game pixel x of column 0, screen y; the picture's size */
} ActorRef;
/* (compose_W: src/p4/spx.s finds its tables, W.a.spxt, at its start) */
#define W compose_W
union compose_w {
	struct {
		u8 band[8][MCW];
		u8 order[MAX_GLYPHS];
		Run runs[MAX_RUNS];
		Cell rowbuf[COLS];
		u8 tch[COLS]; /* the band's cells that paint_band drew in (only they are looked at) */
		struct { /* (paint_glyph's) */
			int by, off; /* the glyph line's place in the band: its line, line * MCW */
			u8 yy, xx, px, w, mask, bits, prev, lsp, st, col;
			u8 src[8];
		} pg;
		struct { /* (compose_bitmap's) */
			Frame fr;
			u8 px[32], keep[32], raw[32], mb[4]; /* a cell's pixels: C64 colours; drawn over; as drawn; mask */
			u8 y, x, k, b, m, any, all;
			const u8 *bp;
		} bm;
		u8 *pgr[3]; /* (paint_glyph's on the C64: the band's lines dy, dy + 1, dy - 1; last: src/p4/bmg.s's places stay) */
		int pgdt; /* (yy + drawTop) */
		u8 *pgcur; /* (the band at line by) */
	} t;
	struct {
		union {
			u8 spxt[4 * 32]; /* (src/p4/spx.s: actor_sprites' pixel tables; first in W) */
			struct { /* (compose_sprites' picture cache: pc_make, pc_key, pc_copy) */
				u32 at, dst, src;
				u16 size, ov, n, i, m;
				ActorRef a;
				CelRef c;
				u8 kl, j, q, k, b, h0, h1;
			} pc;
		} sx;
		u8 celBuf[CEL_BUF];
		u8 pic[SPR_H * PIC_W];
		u8 kbuf[AP_KEY], kold[34], mbuf[SPR_H], mxs[SPR_W]; /* (compose_sprites, actor_band, actor_sprites) */
		u8 pcol[16]; /* (actor_band: the actor's colours as C64 ones, each band row's place in pic) */
		u8 *rowAt[SPR_H]; /* (each band row's start in pic) */
		u8 baseB[16], baseD[16]; /* (actor_sprites) */
		u8 hc[2 * 16]; /* (a slice's halves' colour counts: actor_slices, actor_sprites) */
	} a;
	struct { /* (glyphs_clear's, on the C64: engine time, when W is free) */
		u8 l, w;
		int t;
		void *g, *d; /* (Glyph: defined after) */
	} gc;
	struct { /* (compose_mux, the program's entries) */
		u8 gy[MAX_VS];
		int y[MAX_VS];
		s8 hw[MAX_VS]; /* (compose_mux) */
		u8 av[AV_LINES]; /* each raster line's cycles for the handler (cpu_avail) */
		u8 yo[MAX_VS]; /* (compose_mux: y less the least y, when all fit a byte) */
		u8 busy[8]; /* (compose_mux: the hardware sprites used within SPR_H lines of the one placed) */
		u8 hp, hq; /* (compose_mux, mux_try: the hardware sprite's uses just above and below the one placed) */
		u8 pos[MAX_VS], gu, gd; /* (each sprite's place in gy; the places just past those within SPR_H lines above and below) */
		u8 lo[8], hi[8]; /* (each hardware sprite's first and last use's place in gy; lo 0xFF: none yet) */
		u8 ph, pl, pu, al; /* (mux_try: the kept order's state before the place before, the trial's first aligned place) */
		/* the entries' keys (line, deadline + 256 as bytes; the virtual sprite + 1), two orders of
		 * them (the kept one and a trial's), the handler's state before each place */
		u8 elh[MAX_VS + 8], ell[MAX_VS + 8], edh[MAX_VS + 8], edl[MAX_VS + 8], ev[MAX_VS + 8];
		u8 oa[MAX_VS + 8], ob[MAX_VS + 8];
		u8 sth[MAX_VS + 9], stl[MAX_VS + 9], stu[MAX_VS + 9];
#ifndef __CC65__ /* (the PC build's check: dp_build_ref, the whole program made again) */
		u8 ord[MAX_VS + 8], nx[MAX_VS], first[MAX_VS];
		int ln[MAX_VS + 8], dl[MAX_VS + 8];
		u8 lh[MAX_VS + 8], ll[MAX_VS + 8], dh[MAX_VS + 8], dlo[MAX_VS + 8];
		s8 vsv[MAX_VS + 8];
#endif
	} d;
	struct { /* (compose_paint: after the bitmap pass, so over band only, never rowbuf) */
		u8 hdr[10];           /* the sprite's record (paint_same): painted, x, y, ax0, ny, nx, pw, */
		u8 sl[SPR_H * PIC_W]; /* then its slice of its actor's picture */
		u8 old[10 + SPR_H * PIC_W]; /* (the last compose's record) */
		u8 j, same;
		u16 len;
		u8 px[32], keep[32];  /* a cell's pixels, and those painted or drawn over */
		u32 pm;               /* (paint_px: the cell's cover mask, */
		const u8 *rp;         /* the slice's pixel at line cy0, the cell's column 0, */
		u8 cy0, cy1, cx0, cx1, rpw; /* the cell's lines and columns the sprite is in, a slice line) */
		s8 n;
		u8 k, ny, nx, pw, r, r0, r1, c, c0, c1, any, i, cr, e, fi;
		int ax0, gy0, px0, g, x0, lo, sy, mx, y0, fy0, fy;
		u16 at, sat;
		u8 *col;
		const ActorRef *a;
		const void *vp; /* (the sprite: VSprite comes later) */
		u32 m;
	} p;
} W;
enum { W_PCOL = offsetof(union compose_w, a.pcol), W_PIC = offsetof(union compose_w, a.pic),
       W_ROWAT = offsetof(union compose_w, a.rowAt), W_PCAPAL = offsetof(union compose_w, a.sx.pc.a.pal) };
/* (ab_setup's and pc_key's assembly: before the names below) */
#define PAINT_REC (10 + SPR_H * PIC_W)
#ifdef __CC65__
/* (src/p4/paint.s: its places in W) */
typedef char pp_places[offsetof(union compose_w, p.px) == 1032 && offsetof(union compose_w, p.pm) == 1096 &&
                       offsetof(union compose_w, p.rp) == 1100 && offsetof(union compose_w, p.cy0) == 1102 &&
                       offsetof(union compose_w, p.rpw) == 1106 ? 1 : -1];
#endif
typedef char paint_sig_fits[MAX_VS * (u32)PAINT_REC <= 0x5300 ? 1 : -1];
typedef char paint_below_rowbuf[offsetof(union compose_w, t.rowbuf) >= sizeof(W.p) ? 1 : -1];
typedef char spxt_first[offsetof(union compose_w, a.sx.spxt) == 0 && sizeof(W.a.sx) == 4 * 32 ? 1 : -1];
#define PC W.a.sx.pc
#ifdef __CC65__
/* (src/p4/cwalk.s: its places in W and gfx_st) */
typedef char cw_places[offsetof(union compose_w, a.kbuf) == 1952 && offsetof(union compose_w, a.kold) == 2208 &&
                       offsetof(union compose_w, a.celBuf) == 128 && offsetof(union compose_w, a.mbuf) == 2242 && offsetof(union compose_w, a.pcol) == 2275 &&
                       offsetof(union compose_w, a.rowAt) == 2291 && offsetof(GfxStats, overflow) == 34 ? 1 : -1];
#endif
#ifdef __CC65__
/* (as_actor's places in W: before their names are macros) */
enum { AS_PIC = offsetof(union compose_w, a.pic), AS_HC = offsetof(union compose_w, a.hc),
       AS_MXS = offsetof(union compose_w, a.mxs), AS_BASEB = offsetof(union compose_w, a.baseB),
       AS_BASED = offsetof(union compose_w, a.baseD), AS_KBUF = offsetof(union compose_w, a.kbuf) };
/* (W members the inline assembly reaches: glyphs_clear's, paint_glyph's, the band's cells drawn in) */
enum { GC_L = offsetof(union compose_w, gc.l), GC_W = offsetof(union compose_w, gc.w), GC_T = offsetof(union compose_w, gc.t),
       GC_G = offsetof(union compose_w, gc.g), GC_D = offsetof(union compose_w, gc.d) };
#define PGO(m) offsetof(union compose_w, t.pg.m)
enum { PG_RC = offsetof(union compose_w, t.pgr), PG_RD = offsetof(union compose_w, t.pgr) + 2, PG_RU = offsetof(union compose_w, t.pgr) + 4, PG_PX = PGO(px), PG_W = PGO(w), PG_XX = PGO(xx),
       PG_MASK = PGO(mask), PG_BITS = PGO(bits), PG_PREV = PGO(prev), PG_LSP = PGO(lsp), PG_ST = PGO(st), PG_COL = PGO(col),
       PG_YY = PGO(yy), PG_SRC = PGO(src), PG_BY = PGO(by), PG_DT = offsetof(union compose_w, t.pgdt),
       PG_CUR = offsetof(union compose_w, t.pgcur), PG_PXX = PGO(off) /* (x's byte, in off: free once the lines start) */, T_TCH = offsetof(union compose_w, t.tch), T_BAND = offsetof(union compose_w, t.band) };
#undef PGO
#endif
#define band W.t.band
#define order W.t.order
#define runs W.t.runs
#define rowbuf W.t.rowbuf
#define tch W.t.tch
#define celBuf W.a.celBuf
#define pic W.a.pic
#define kbuf W.a.kbuf
#define kold W.a.kold
#define mbuf W.a.mbuf
#define mxs W.a.mxs
#define pcol W.a.pcol
#define rowAt W.a.rowAt
#define baseB W.a.baseB
#define baseD W.a.baseD
#define sHc W.a.hc
typedef char cell_is_10_bytes[sizeof(Cell) == 10 ? 1 : -1]; /* (gfx_room_background: bm, scr, col) */
typedef char crc_tables_fit[SPR_H * PIC_W >= 256 && AP_KEY >= 256 ? 1 : -1]; /* (big_load's: pic, kbuf) */
#define cst kbuf /* (actor_band: columns' places; compose_sprites keeps no key in kbuf meanwhile) */
#define dOrd W.d.ord
#define dNx W.d.nx
#define dLn W.d.ln
#define dDl W.d.dl
#define dGy W.d.gy
#define mY W.d.y
#define mHw W.d.hw
#define mHwB ((u8 *)W.d.hw) /* (as bytes: none, -1, is 0xFF; cc65 compares them without widening) */
#define dAv W.d.av
#define mYo W.d.yo
#define dLnH W.d.lh
#define dLnL W.d.ll
#define dDlH W.d.dh
#define dDlL W.d.dlo
#define dFirst W.d.first
#define dVs W.d.vsv
#define eLH W.d.elh
#define eLL W.d.ell
#define eDH W.d.edh
#define eDL W.d.edl
#define eV W.d.ev
#define sTh W.d.sth
#define sTl W.d.stl
#define sTu W.d.stu

/* x / 8 as C divides (towards zero), in shifts: cc65 divides through its runtime (its helpers) */
#define DIV8(x) ((x) >= 0 ? (int)((unsigned)(x) >> 3) : -(int)((0u - (unsigned)(x)) >> 3))

#ifndef __CC65__
/* PCLOG (the PC build only, a measurement): each actor picture of each compose, how it was had (S as
 * the last compose's, H from the cache, M made and kept, U made and not kept), its size and slices,
 * whether it depends on its place (b 0) and its key; each compose's shared colours (C); each actor's
 * sprites packed and of those covered (P); the packed records given back to the cache (W: size, the
 * pair they had, the pair now); each room background loaded (R: room, columns, rows, tick).
 * tools/p4/pclog.py reads it. */
extern int pclTick; /* (tools/p3/host.c) */
static FILE *pcl;
static int pclInit, pclPath, pclB, pclKl, pclN;
static u8 pclKey[AP_KEY];
static FILE *pclog(void) {
	if (!pclInit) {
		const char *f = getenv("PCLOG");
		pclInit = 1;
		if (f) pcl = fopen(f, "w");
	}
	return pcl;
}
#endif

#if defined(CTIME) && defined(__CC65__)
void __fastcall__ ce(u8 i);
u16 rbN; /* (a measurement: the backgrounds loaded) */
#define TCE(i) ce(i); /* (the timed build's finer marks: 26-29 the text, 38/39/46 ab_setup) */
#else
#define TCE(i)
#endif
void gfx_room_background(void) {
	static u8 hdr[5];
	static u8 k, kn, *cs, *o, *out;
#ifdef __CC65__
	static u8 *tSo, *tCo;
#else
	static u8 j;
#endif
	static u16 so, co;
	static u8 *col, *zero; /* (statics: cc65 reaches them without its stack helpers) */
	static u8 wc, hc, c, ry;
	static u16 colBytes, rowBytes;
	static u32 src, dst;
	static int rx, lo, hi;
	col = celBuf, zero = pic;
	wc = (u8)DIV8(G.roomWidth), hc = (u8)DIV8(G.roomHeight);
	if (rcRoom != G.roomResource || rcW != wc || rcH != hc) {
		rcW = wc, rcH = hc, rcRoom = G.roomResource;
#ifndef __CC65__
		if (pclog()) fprintf(pcl, "R %d %u %u %d\n", rcRoom, wc, hc, pclTick);
#endif
		haveRc = 1;
#if defined(CTIME) && defined(__CC65__)
		rbN++;
#endif
		rcBg = 0;
		maskH = G.roomHeight;
		if (big_load(RT_ROOM_BG, (u8)rcRoom, BIG_BG, celBuf, CEL_BUF, pic, kbuf)) {
			big_get(BIG_BG, hdr, 5);
			if (hdr[0] == wc && hdr[1] == hc) rcBg = hdr[2] & 15;
			else gfx_st.missing++;
		} else {
			gfx_st.missing++;
		}
		objLen = big_load(RT_ROOM_OBJ, (u8)rcRoom, BIG_OBJ, celBuf, CEL_BUF, pic, kbuf);
		/* its cells by rows (BIG_BGR): a window row is then one transfer. kn columns at a time in the
		 * scratch union (all free now: one transfer), each row's part of them made after them (one) */
		colBytes = hc * 18;
		rowBytes = (u16)wc * sizeof(Cell);
		if (hc <= 25 && (u32)wc * hc * sizeof(Cell) <= 0x10000UL) {
			kn = (u8)(sizeof(W) / (colBytes + sizeof(Cell)));
			for (rx = 0, src = BIG_BG + 5; rx < wc; rx += k, src += (u16)k * colBytes) {
				k = wc - rx < kn ? (u8)(wc - rx) : kn;
				big_get(src, (u8 *)&W, (u16)k * colBytes);
				out = (u8 *)&W + (u16)k * colBytes;
				for (ry = 0, dst = BIG_BGR + (u32)rx * sizeof(Cell); ry < hc; ry++, dst += rowBytes) {
					so = hc * 8 - ry * 7, co = so + hc; /* (a column's screen and colour byte of row ry, from its bitmap's) */
					cs = (u8 *)&W + ry * 8, o = out;
#ifdef __CC65__
					/* (each of the k cells: its 8 bitmap bytes, then cs[so] and cs[co]; the three
					 * pointers step a column, colBytes, and o a cell) */
					tSo = cs + so, tCo = cs + co;
					__asm__("lda %v", cs);
					__asm__("sta ptr1");
					__asm__("lda %v+1", cs);
					__asm__("sta ptr1+1");
					__asm__("lda %v", o);
					__asm__("sta ptr2");
					__asm__("lda %v+1", o);
					__asm__("sta ptr2+1");
					__asm__("lda %v", tSo);
					__asm__("sta ptr3");
					__asm__("lda %v+1", tSo);
					__asm__("sta ptr3+1");
					__asm__("lda %v", tCo);
					__asm__("sta ptr4");
					__asm__("lda %v+1", tCo);
					__asm__("sta ptr4+1");
					__asm__("lda %v", k);
					__asm__("sta tmp1");
					__asm__("@cell: ldy #7");
					__asm__("@b: lda (ptr1),y");
					__asm__("sta (ptr2),y");
					__asm__("dey");
					__asm__("bpl @b");
					__asm__("iny");
					__asm__("lda (ptr3),y");
					__asm__("ldy #8");
					__asm__("sta (ptr2),y");
					__asm__("ldy #0");
					__asm__("lda (ptr4),y");
					__asm__("ldy #9");
					__asm__("sta (ptr2),y");
					__asm__("clc");
					__asm__("lda ptr1");
					__asm__("adc %v", colBytes);
					__asm__("sta ptr1");
					__asm__("lda ptr1+1");
					__asm__("adc %v+1", colBytes);
					__asm__("sta ptr1+1");
					__asm__("clc");
					__asm__("lda ptr3");
					__asm__("adc %v", colBytes);
					__asm__("sta ptr3");
					__asm__("lda ptr3+1");
					__asm__("adc %v+1", colBytes);
					__asm__("sta ptr3+1");
					__asm__("clc");
					__asm__("lda ptr4");
					__asm__("adc %v", colBytes);
					__asm__("sta ptr4");
					__asm__("lda ptr4+1");
					__asm__("adc %v+1", colBytes);
					__asm__("sta ptr4+1");
					__asm__("clc");
					__asm__("lda ptr2");
					__asm__("adc #10");
					__asm__("sta ptr2");
					__asm__("bcc @n");
					__asm__("inc ptr2+1");
					__asm__("@n: dec tmp1");
					__asm__("bne @cell");
#else
					for (j = 0; j < k; j++, cs += colBytes, o += sizeof(Cell)) {
						memcpy(o, cs, 8);
						o[8] = cs[so];
						o[9] = cs[co];
					}
#endif
					big_put(dst, out, (u16)k * sizeof(Cell));
				}
			}
		}
	}
#if defined(CTIME) && defined(__CC65__)
	ce(24);
#endif
	winX0 = G.screenStartStrip;
	if (!++maskGen) pcOk = 0; /* (the cache's keys of masked pictures have it) */
	memset(winDirty, 1, sizeof(winDirty));
	colBytes = hc * 18;
	rowBytes = (u16)wc * sizeof(Cell);
	if (hc > 25) return;
	if ((u32)wc * hc * sizeof(Cell) > 0x10000UL) { /* (cannot be: BIG_BG holds 18 bytes a cell) */
		over_limit();
		return;
	}
	/* the z-plane: each column's (column after column in BIG_BG, after its cells) */
	memset(zero, 0, 200);
	lo = winX0 < 0 ? 0 : winX0;
	hi = winX0 + COLS > wc ? wc : winX0 + COLS;
	/* (16-bit offsets: BIG_BG is big memory's first 64 KB, BIG_WMASK in one 64 KB: no 32-bit sums) */
	so = 5 + hc * 10 + (u16)lo * colBytes; /* (column lo's) */
	for (c = 0, co = 0; c < COLS; c++, co += MASK_STRIDE) {
		rx = winX0 + c;
		if (rx >= 0 && rx < wc) {
			BIG_GET16(BIG_BG, so, col, hc * 8);
			BIG_PUT16(BIG_WMASK, co, col, hc * 8);
			so += colBytes;
		} else {
			BIG_PUT16(BIG_WMASK, co, zero, hc * 8);
		}
	}
#if defined(CTIME) && defined(__CC65__)
	ce(25);
#endif
	/* the cells: the window's part of each row (columns outside the room: zeros) */
	/* (the columns outside the room cleared once: the transfers write only the room's, lo to hi) */
	if (lo < hi) {
		if (lo > winX0) memset(rowbuf, 0, (u16)(lo - winX0) * sizeof(Cell));
		if (hi < winX0 + COLS) memset(rowbuf + (hi - winX0), 0, (u16)(winX0 + COLS - hi) * sizeof(Cell));
	} else {
		memset(rowbuf, 0, sizeof(rowbuf));
	}
	src = BIG_BGR + (u32)lo * sizeof(Cell);
	for (ry = 0, dst = BIG_WIN; ry < hc; ry++, src += rowBytes, dst += COLS * sizeof(Cell)) {
		if (lo < hi) big_get(src, rowbuf + (lo - winX0), (u16)(hi - lo) * sizeof(Cell));
		big_put(dst, rowbuf, sizeof(rowbuf));
	}
}

/* the objects resource (tools/mkdisks roomObjects): u8 n, n x 14-byte entries */
/* (gfx_room_object's z-plane loop: its pointers in zero page (free there, where the heap would pay for them);
 * its counters in e, the object's entry, read out by then) */
#ifdef __CC65__
#pragma bss-name(push, "ZEROPAGE")
#endif
static const u8 *groQ;
static u8 *groP;
#ifdef __CC65__
#pragma bss-name(pop)
#endif
struct gro {
	u16 nL, bl, L0, nb, mo, mL, n;
};
typedef char gro_in_e[sizeof(struct gro) <= 14 ? 1 : -1]; /* (gfx_room_object's e[14]) */
void gfx_room_object(u16 objNr, int x, int y, int w, int h) {
	static u8 e[14], was8[32];
	u8 n, k, cy, xc, yc, wc, hc, mx, mw, my, mh, s;
	u16 cellsOff, maskOff, L, ro, wo; /* (ro, wo: a row's run in BIG_OBJ's and BIG_WIN's 64 KB) */
	int c, cx0, cx1;
	(void)x, (void)y, (void)w, (void)h;
	if (rcRoom != G.roomResource || !objLen) {
		gfx_st.missing++;
		return;
	}
	big_get(BIG_OBJ, &n, 1);
	for (k = 0; k < n; k++) {
		big_get(BIG_OBJ + 1 + k * 14, e, 14);
		if (RD16(e) == objNr) break;
	}
	if (k == n) {
		gfx_st.missing++;
		return;
	}
	xc = e[2], yc = e[3], wc = e[4], hc = e[5], cellsOff = RD16(e + 6);
	mx = e[8], mw = e[9], my = e[10], mh = e[11], maskOff = RD16(e + 12);
	/* its z-plane (gfx_draw_smap writes it as it draws the image) */
	/* (its rows a block at a time into celBuf, one transfer; each column's part of the block out, one) */
	if (maskOff && mw) {
		/* (statics, the column's place a 16-bit offset in BIG_WMASK's 64 KB (wmask_one_bank), its lines
		 * copied with a stepped pointer: cc65 reaches them without its stack and 32-bit helpers) */
#define G_ (*(struct gro *)e)
		static u8 k8;
		G_.nL = mh, G_.bl = CEL_BUF / mw;
		if (G_.bl > sizeof(pic)) G_.bl = sizeof(pic);
		if (my + G_.nL > maskH) G_.nL = maskH > my ? maskH - my : 0;
		for (G_.L0 = 0; G_.L0 < G_.nL; G_.L0 += G_.nb) {
			G_.nb = G_.nL - G_.L0 < G_.bl ? G_.nL - G_.L0 : G_.bl;
			big_get(BIG_OBJ + maskOff + (u32)G_.L0 * mw, celBuf, G_.nb * mw);
			for (s = 0; s < mw; s++) {
				c = mx + s - winX0;
				if (c < 0 || c >= COLS || mx + s >= rcW) continue;
				for (groQ = celBuf + s, groP = pic, G_.n = G_.nb; G_.n; G_.n--, groQ += mw) *groP++ = *groQ;
				G_.mo = ((u16)c << 8) + my + G_.L0; /* (c * MASK_STRIDE + the first line) */
				for (G_.mL = 0; G_.mL < G_.nb; G_.mL += 32) { /* (written only where it changes: maskGen) */
					k8 = G_.nb - G_.mL < 32 ? (u8)(G_.nb - G_.mL) : 32;
					BIG_GET16(BIG_WMASK, G_.mo + G_.mL, was8, k8);
					if (memcmp(was8, pic + G_.mL, k8)) break;
				}
				if (G_.mL >= G_.nb) continue;
				BIG_PUT16(BIG_WMASK, G_.mo, pic, G_.nb);
				if (!++maskGen) pcOk = 0;
			}
		}
#undef G_
	}
	if (!cellsOff) {
		gfx_st.missing++;
		return;
	}
	/* its cells in the window: columns cx0 to cx1 of each row (in the room and under the camera), one
	 * run in the object's row and in the window's: read both, written back if they differ (the cells
	 * the same as before written again as they were), the row then dirty. celBuf and pic are free. */
	c = (int)winX0 - xc;
	cx0 = c > 0 ? c : 0;
	cx1 = wc;
	if ((int)rcW - xc < cx1) cx1 = (int)rcW - xc;
	if (c + COLS < cx1) cx1 = c + COLS;
	if (cx0 >= cx1) return;
	L = (u16)(cx1 - cx0) * sizeof(Cell);
	ro = cellsOff + (u16)cx0 * sizeof(Cell);
	wo = (u16)(xc + cx0 - winX0) * sizeof(Cell) + (u16)yc * (COLS * sizeof(Cell));
	for (cy = 0; cy < hc; cy++, ro += (u16)wc * sizeof(Cell), wo += COLS * sizeof(Cell)) {
		if (yc + cy >= rcH) continue;
		BIG_GET16(BIG_OBJ, ro, celBuf, L);
		BIG_GET16(BIG_WIN, wo, pic, L);
		if (memcmp(pic, celBuf, L) == 0) continue; /* (the same: the row stays as it is) */
		BIG_PUT16(BIG_WIN, wo, celBuf, L);
		if (yc + cy < ROWS) winDirty[yc + cy] = 1;
	}
}

/* ---- the layers ---- */

/* layer 0 (the screen layer) as rectangles in multicolour pixels, the newest on top; TRANSP clears.
 * (Layer 1 only ever gets clears: it stays see-through, its glyphs are kept apart.) */
typedef struct {
	u8 x1, x2, y1, y2, color;
} Rect;
#ifdef __CC65__
#pragma bss-name(push, "TOPBSS")
#endif
static Rect rects[MAX_RECTS];
#ifdef __CC65__
#pragma bss-name(pop)
#endif
static u8 nrects;
/* textChg: the rectangles or the glyphs changed since the last compose's paint lists (a rectangle or a
 * glyph drawn again as it was is no change: compose_bitmap then neither lays out the text nor makes
 * the lists again). TC_RECTS: only the rectangle list changed on the way, which text_prepare compares
 * with the one the lists were made from (BIG_RECTS): the icon box drawn again with its icon ends as it
 * was, after several rectangles in between. */
#define TC_RECTS 2
static u8 textChg = 1;

static void rect_add(int x1, int y1, int x2, int y2, u8 color) {
	static Rect gone;
	u8 i, k = 0, any = 0, n0 = nrects, goneLast = 0;
	Rect *r;
	x1 /= 2, x2 /= 2;
	if (x2 < x1 || y2 < y1) return;
	for (i = 0; i < nrects; i++) {
		r = &rects[i];
		if (r->x1 >= x1 && r->x2 <= x2 && r->y1 >= y1 && r->y2 <= y2) { /* covered */
			gone = *r, goneLast = i == n0 - 1;
			continue;
		}
		if (r->x1 <= x2 && r->x2 >= x1 && r->y1 <= y2 && r->y2 >= y1) any = 1;
		rects[k++] = *r;
	}
	nrects = k;
	if (color == TRANSP && !any) {
		if (k != n0) textChg |= TC_RECTS;
		return;
	}
	if (nrects == MAX_RECTS) {
		over_limit();
		textChg = 1;
		return;
	}
	r = &rects[nrects++];
	r->x1 = (u8)x1, r->x2 = (u8)x2, r->y1 = (u8)y1, r->y2 = (u8)y2, r->color = color;
	/* (the same list only if the one covered was this one, last) */
	if (!(k + 1 == n0 && goneLast && !memcmp(&gone, r, sizeof(Rect)))) textChg |= TC_RECTS;
	if (nrects > gfx_st.maxRects) gfx_st.maxRects = nrects;
}

/* text: the glyphs are remembered, not painted. At compose time each line (glyphs the game placed one
 * after another) is laid out with the C64 font's own widths and kept centred where the game put it. */
typedef struct {
	u8 ls; /* the layer (bit 0), the shadow type (charset.h: 0-2) << 1 */
	u8 chr, color;
	u8 vtop; /* drawTop = y - vtop (the top of the virtual screen it is drawn in) */
	int x, y;
} Glyph;
#define GL_LAYER(g) ((g)->ls & 1)
#define GL_SHADOW(g) ((g)->ls >> 1)
static Glyph glyphs[MAX_GLYPHS];
static u8 nglyphs;

static u8 loom_width(u8 chr) { return charset_char_width(chr); }

/* drop the glyphs of a layer that overlap a rectangle (cleared or drawn over): how many (the last
 * one dropped: glGone) */
static Glyph glGone;
#ifdef __CC65__
#pragma bss-name(push, "PAGE2BSS")
#endif
static int gcX1, gcY1, gcX2, gcY2; /* (glyphs_clear's: the rectangle, gcY1 less 7: a glyph's 8 lines) */
static u8 gcN, gcK;
#ifdef __CC65__
#pragma bss-name(pop)
#endif
/* the glyphs of layer in the rectangle gcX1, gcY1, gcX2, gcY2 (its callers set them: no arguments to
 * push) dropped; how many */
#ifdef __CC65__
/* (the scan in assembly: the glyph at ptr1, the next kept one's place at ptr2; their C is the PC build's) */
#pragma optimize(push, off) /* (the optimizer rewrites inline assembly) */
static void as_gclear(void) {
	/* g (ptr1) and d (ptr2) from glyphs; gcK kept; gcN to look at */
	__asm__("lda #<%v", glyphs);
	__asm__("sta ptr1");
	__asm__("sta ptr2");
	__asm__("lda #>%v", glyphs);
	__asm__("sta ptr1+1");
	__asm__("sta ptr2+1");
	__asm__("lda #0");
	__asm__("sta %v", gcK);
	__asm__("lda %v", nglyphs);
	__asm__("sta %v", gcN);
	__asm__("bne %g", gc_loop);
	__asm__("jmp %g", gc_done);
gc_loop:
	__asm__("ldy #%b", (u8)(offsetof(Glyph, ls)));
	__asm__("lda (ptr1),y");
	__asm__("and #1");
	__asm__("cmp %v+%w", W, (unsigned)(GC_L + 0));
	__asm__("beq %g", gc_l1);
	__asm__("jmp %g", gc_keep);
	/* gcY2 < g->y: kept */
gc_l1:
	__asm__("ldy #%b", (u8)(offsetof(Glyph, y)));
	__asm__("lda %v", gcY2);
	__asm__("cmp (ptr1),y");
	__asm__("iny");
	__asm__("lda %v+1", gcY2);
	__asm__("sbc (ptr1),y");
	__asm__("bvc %g", gc_v1);
	__asm__("eor #$80");
gc_v1:
	__asm__("bpl %g", gc_l2);
	__asm__("jmp %g", gc_keep);
	/* g->y < gcY1: kept */
gc_l2:
	__asm__("ldy #%b", (u8)(offsetof(Glyph, y)));
	__asm__("lda (ptr1),y");
	__asm__("cmp %v", gcY1);
	__asm__("iny");
	__asm__("lda (ptr1),y");
	__asm__("sbc %v+1", gcY1);
	__asm__("bvc %g", gc_v2);
	__asm__("eor #$80");
gc_v2:
	__asm__("bpl %g", gc_l3);
	__asm__("jmp %g", gc_keep);
	/* gcX2 < g->x: kept */
gc_l3:
	__asm__("ldy #%b", (u8)(offsetof(Glyph, x)));
	__asm__("lda %v", gcX2);
	__asm__("cmp (ptr1),y");
	__asm__("iny");
	__asm__("lda %v+1", gcX2);
	__asm__("sbc (ptr1),y");
	__asm__("bvc %g", gc_v3);
	__asm__("eor #$80");
gc_v3:
	__asm__("bpl %g", gc_l4);
	__asm__("jmp %g", gc_keep);
	/* the width (loom_width: C, the pointers kept over it) */
gc_l4:
	__asm__("lda ptr1");
	__asm__("sta %v+%w", W, (unsigned)(GC_G + 0));
	__asm__("lda ptr1+1");
	__asm__("sta %v+%w", W, (unsigned)(GC_G + 1));
	__asm__("lda ptr2");
	__asm__("sta %v+%w", W, (unsigned)(GC_D + 0));
	__asm__("lda ptr2+1");
	__asm__("sta %v+%w", W, (unsigned)(GC_D + 1));
	__asm__("ldy #%b", (u8)(offsetof(Glyph, chr)));
	__asm__("lda (ptr1),y");
	__asm__("jsr %v", loom_width);
	__asm__("sta %v+%w", W, (unsigned)(GC_W + 0));
	__asm__("lda %v+%w", W, (unsigned)(GC_G + 0));
	__asm__("sta ptr1");
	__asm__("lda %v+%w", W, (unsigned)(GC_G + 1));
	__asm__("sta ptr1+1");
	__asm__("lda %v+%w", W, (unsigned)(GC_D + 0));
	__asm__("sta ptr2");
	__asm__("lda %v+%w", W, (unsigned)(GC_D + 1));
	__asm__("sta ptr2+1");
	/* gcX1 < g->x + width: dropped, else kept */
	__asm__("ldy #%b", (u8)(offsetof(Glyph, x)));
	__asm__("clc");
	__asm__("lda (ptr1),y");
	__asm__("adc %v+%w", W, (unsigned)(GC_W + 0));
	__asm__("sta %v+%w", W, (unsigned)(GC_T + 0));
	__asm__("iny");
	__asm__("lda (ptr1),y");
	__asm__("adc #0");
	__asm__("sta %v+%w", W, (unsigned)(GC_T + 1));
	__asm__("lda %v", gcX1);
	__asm__("cmp %v+%w", W, (unsigned)(GC_T + 0));
	__asm__("lda %v+1", gcX1);
	__asm__("sbc %v+%w", W, (unsigned)(GC_T + 1));
	__asm__("bvc %g", gc_v4);
	__asm__("eor #$80");
gc_v4:
	__asm__("bmi %g", gc_drop);
	__asm__("jmp %g", gc_keep);
gc_drop:
	__asm__("ldy #%b", (u8)(sizeof(Glyph) - 1));
gc_dc:
	__asm__("lda (ptr1),y");
	__asm__("sta %v,y", glGone);
	__asm__("dey");
	__asm__("bpl %g", gc_dc);
	__asm__("jmp %g", gc_next);
	/* kept: copied down once one is dropped */
gc_keep:
	__asm__("lda ptr1");
	__asm__("cmp ptr2");
	__asm__("bne %g", gc_kc0);
	__asm__("lda ptr1+1");
	__asm__("cmp ptr2+1");
	__asm__("beq %g", gc_adv);
gc_kc0:
	__asm__("ldy #%b", (u8)(sizeof(Glyph) - 1));
gc_kc:
	__asm__("lda (ptr1),y");
	__asm__("sta (ptr2),y");
	__asm__("dey");
	__asm__("bpl %g", gc_kc);
gc_adv:
	__asm__("clc");
	__asm__("lda ptr2");
	__asm__("adc #%b", (u8)(sizeof(Glyph)));
	__asm__("sta ptr2");
	__asm__("bcc %g", gc_a1);
	__asm__("inc ptr2+1");
gc_a1:
	__asm__("inc %v", gcK);
gc_next:
	__asm__("clc");
	__asm__("lda ptr1");
	__asm__("adc #%b", (u8)(sizeof(Glyph)));
	__asm__("sta ptr1");
	__asm__("bcc %g", gc_n1);
	__asm__("inc ptr1+1");
gc_n1:
	__asm__("dec %v", gcN);
	__asm__("beq %g", gc_done);
	__asm__("jmp %g", gc_loop);
gc_done:

	;
}
#pragma optimize(pop)
static u8 glyphs_clear(u8 layer) {
	gcY1 -= 7; /* (on the static: no helper) */
	W.gc.l = layer;
	as_gclear();
	gcN = nglyphs - gcK;
	nglyphs = gcK;
	return gcN;
}
#else
static u8 glyphs_clear(u8 layer) {
	register Glyph *g, *d; /* (zero page: the glyph looked at, and where the next kept one goes) */
	gcY1 -= 7; /* (on the static: no helper) */
	g = d = glyphs;
	gcK = 0;
	for (gcN = nglyphs; gcN; gcN--, g++) {
		if (GL_LAYER(g) == layer && g->y <= gcY2 && g->y >= gcY1 && g->x <= gcX2 && g->x + loom_width(g->chr) > gcX1) {
			glGone = *g;
			continue;
		}
		if (d != g) *d = *g; /* (only once one is dropped) */
		d++, gcK++;
	}
	gcN = nglyphs - gcK;
	nglyphs = gcK;
	return gcN;
}
#endif

/* verb images: cells over the screen layer, kept in big memory by screen cell; vbits says which. A cell
 * put again as it is shown changes nothing (the icon box: global 8 clears it and draws the same icon
 * again each tick the mouse rests on an object); vchg: vbits changed since BIG_VSHOWN was written */
static u8 vbits[ROWS][COLS / 8];
static u16 vused;
static u8 vchg = 1;
typedef char vshown_fits[MAX_COV * 4 <= BIG_VSHOWN - BIG_COVOLD && ROWS * (COLS / 8) <= BIG_RECTS - BIG_VSHOWN &&
                         1 + MAX_RECTS * sizeof(Rect) <= BIG_PL - BIG_RECTS && sizeof(Rect) <= COLS / 8 ? 1 : -1];

#define VHAS(r, c) (vbits[r][(c) >> 3] & (0x80 >> ((c) & 7)))

static void vcells_clear(int x1, int y1, int x2, int y2) {
	static int t; /* (statics: cc65 reaches them without its stack helpers) */
	static u8 cy, cx, cy1, cy2, cx1, cx2;
	if (!vused) return; /* (no verb cell to clear: vused counts vbits' bits) */
	/* the cells on the screen, as bytes: the range clipped once (the same cells, in the same order) */
	t = DIV8(y2);
	if (t < 0) return;
	cy2 = t >= ROWS ? ROWS - 1 : (u8)t;
	t = DIV8(x2);
	if (t < 0) return;
	cx2 = t >= COLS ? COLS - 1 : (u8)t;
	t = DIV8(y1);
	if (t > cy2) return;
	cy1 = t < 0 ? 0 : (u8)t;
	t = DIV8(x1);
	if (t > cx2) return;
	cx1 = t < 0 ? 0 : (u8)t;
	for (cy = cy1; cy <= cy2; cy++)
		for (cx = cx1; cx <= cx2; cx++)
			if (VHAS(cy, cx)) {
				vbits[cy][cx >> 3] &= ~(0x80 >> (cx & 7));
				vused--;
				if (!scrDirty[cy]) scrDirty[cy] = 2;
				vchg = 1;
			}
}

typedef char vshown_one_bank[(BIG_VSHOWN >> 16) == ((BIG_VSHOWN + ROWS * (COLS / 8) - 1) >> 16) ? 1 : -1];
typedef char vcell_shifts[COLS == 40 && sizeof(vbits[0]) == 5 ? 1 : -1]; /* (r * 40, r * 5: shifts) */
static void vcell_put(u8 r, u8 c, const Cell *cell) {
	static u8 m, shown; /* (statics: cc65 reaches them without its stack helpers) */
	Cell old;
	u8 *vb = &vbits[0][0] + (((u16)r << 2) + r) + (c >> 3);
	u16 at = ((((u16)r << 5) + ((u16)r << 3)) + c) * sizeof(Cell); /* (in BIG_VCELLS: 16 bits, vcells_one_bank) */
	m = 0x80 >> (c & 7);
	if (!(*vb & m)) {
		*vb |= m;
		vused++;
		vchg = 1;
		if (vused > gfx_st.maxVcells) gfx_st.maxVcells = vused;
	}
	/* shown so at the last compose (and its row not changed since: then big memory has what it shows)? */
	BIG_GET16(BIG_VSHOWN, (u16)(vb - &vbits[0][0]), &shown, 1); /* (r * (COLS / 8) + (c >> 3)) */
	if (shown & m) {
		BIG_GET16(BIG_VCELLS, at, &old, sizeof(Cell));
		if (!memcmp(&old, cell, sizeof(Cell))) return;
	}
	BIG_PUT16(BIG_VCELLS, at, cell, sizeof(Cell));
	scrDirty[r] = 1;
}

void gfx_reset(void) {
	allDirty = 1;
	muxOk = 0;
	pcOk = 0;
	apN[0] = apN[1] = 0;
	nrects = 0;
	nglyphs = 0;
	textChg = 1;
	memset(vbits, 0, sizeof(vbits));
	vused = 0;
	vchg = 1;
	rcRoom = -1;
}

void gfx_layer_clear(u8 text, int x1, int y1, int x2, int y2) {
	if (x1 < 0) x1 = 0;
	if (y1 < 0) y1 = 0;
	if (x2 >= SCREEN_W) x2 = SCREEN_W - 1;
	if (y2 >= SCREEN_H) y2 = SCREEN_H - 1;
	if (!text) rect_add(x1, y1, x2, y2, TRANSP);
	gcX1 = x1, gcY1 = y1, gcX2 = x2, gcY2 = y2;
	if (glyphs_clear(text)) textChg = 1;
	if (!text && x2 >= x1 && y2 >= y1) vcells_clear(x1, y1, x2, y2);
}

void gfx_layer_box(int x1, int y1, int x2, int y2, u8 color) {
	if (x1 < 0) x1 = 0;
	if (y1 < 0) y1 = 0;
	if (x2 >= SCREEN_W) x2 = SCREEN_W - 1;
	if (y2 >= SCREEN_H) y2 = SCREEN_H - 1;
	rect_add(x1, y1, x2, y2, color & 15);
	gcX1 = x1, gcY1 = y1, gcX2 = x2, gcY2 = y2;
	if (glyphs_clear(0)) textChg = 1;
}

void gfx_glyph(u8 text, u8 chr, int x, int y, int drawTop, u8 color, u8 shadowType) {
	Glyph *g;
	u8 gone;
	if (chr >= fontN) return;
	if (text > 1 || shadowType > 2) {
		over_limit();
		return;
	}
	if (y - drawTop < 0 || y - drawTop > 255) {
		over_limit();
		return;
	}
	gcX1 = gcX2 = x, gcY1 = gcY2 = y;
	gone = glyphs_clear(text); /* drawn again in the same place */
	if (nglyphs >= MAX_GLYPHS) {
		over_limit();
		textChg = 1;
		return;
	}
	g = &glyphs[nglyphs++];
	g->ls = (u8)((text != 0) | shadowType << 1), g->chr = chr, g->color = color;
	g->x = x, g->y = y, g->vtop = (u8)(y - drawTop);
	/* (no two glyphs of a layer at one place: the lists, made in place order, are as they were if this
	 * one replaced its like) */
	if (!(gone == 1 && !memcmp(&glGone, g, sizeof(Glyph)))) textChg = 1;
	if (nglyphs > gfx_st.maxGlyphs) gfx_st.maxGlyphs = nglyphs;
}

/* the verb image: tools/mkdisks roomObjects' verb list gives it (a shared verb image resource, or the
 * room's own); the objects resource is in big memory (the current room's, or another's read there) */
static int vobjRoom = -1;
static u32 vobjLen;

void gfx_verb_image(int x, int y, u8 room, u16 objNr, u8 widthStrips, int height) {
	static u8 e[5];
	static Cell cell;
	const u8 *v = 0;
	u8 n, nv, k, wc = widthStrips, hc = (u8)(height / 8), cx, cy;
	int sx, sy, x0 = x / 8, y0 = y / 8;
	u32 base, at = 0;
	gfx_layer_clear(0, x, y, x + wc * 8 - 1, y + height - 1);
	if (room == rcRoom && objLen) {
		base = BIG_OBJ;
	} else {
		if (vobjRoom != room) {
			vobjRoom = room;
			vobjLen = big_load(RT_ROOM_OBJ, room, BIG_VOBJ, celBuf, CEL_BUF, pic, kbuf);
		}
		if (!vobjLen) {
			gfx_st.missing++;
			return;
		}
		base = BIG_VOBJ;
	}
	big_get(base, &n, 1);
	big_get(base + 1 + n * 14, &nv, 1);
	for (k = 0; k < nv; k++) {
		big_get(base + 1 + n * 14 + 1 + k * 5, e, 5);
		if (RD16(e) == objNr) break;
	}
	if (k == nv) {
		gfx_st.missing++;
		return;
	}
	if (e[2] == 0xFF) at = base + RD16(e + 3);
	else v = res_get(RT_VERB_IMAGE, e[2]);
	if (!at && !v) {
		gfx_st.missing++;
		return;
	}
	/* u8 wc, u8 hc, cells: it must be the image the game drew */
	if (at) big_get(at, e, 2);
	else e[0] = v[0], e[1] = v[1];
	if (e[0] != wc || e[1] != hc) {
		gfx_st.missing++;
		return;
	}
	/* (cell (cx, cy) at 2 + (cy * wc + cx) * sizeof(Cell): the place stepped a cell at a time) */
	if (at) at += 2;
	else v += 2;
	for (cy = 0; cy < hc; cy++)
		for (cx = 0; cx < wc; cx++) {
			sx = x0 + cx, sy = y0 + cy;
			if (sx >= 0 && sx < COLS && sy >= 0 && sy < ROWS) {
				if (at) big_get(at, &cell, sizeof(Cell));
				else memcpy(&cell, v, sizeof(Cell));
				vcell_put((u8)sy, (u8)sx, &cell);
			}
			if (at) at += sizeof(Cell);
			else v += sizeof(Cell);
		}
}

/* ---- text: laid out once a frame, painted one cell row (8 lines) at a time ---- */

static u8 nruns;

#ifdef __CC65__
/* glyph_cmp(a, b) < 0 on the C64, in assembly: a in W.t.pg.yy, b in W.t.pg.xx (paint_glyph's, free
 * while the text is laid out); A 1 if glyph a goes before glyph b */
typedef char glyph_8[sizeof(Glyph) == 8 && offsetof(Glyph, x) == 4 && offsetof(Glyph, y) == 6 ? 1 : -1];
#pragma optimize(push, off)
/* the ints at Y in glyphs ptr1 and ptr2: A 0 the same, 1 ptr1's less, 2 greater */
static void glyph_lt_w(void) {
	__asm__("lda (ptr1),y");
	__asm__("cmp (ptr2),y");
	__asm__("iny");
	__asm__("lda (ptr1),y");
	__asm__("sbc (ptr2),y");
	__asm__("bvc %g", w_nv);
	__asm__("eor #$80");
w_nv:
	__asm__("bmi %g", w_lt);
	__asm__("dey");
	__asm__("lda (ptr1),y");
	__asm__("cmp (ptr2),y");
	__asm__("bne %g", w_gt);
	__asm__("iny");
	__asm__("lda (ptr1),y");
	__asm__("cmp (ptr2),y");
	__asm__("bne %g", w_gt);
	__asm__("lda #0");
	__asm__("rts");
w_gt:
	__asm__("lda #2");
	__asm__("rts");
w_lt:
	__asm__("lda #1");
}
static u8 glyph_lt(void) {
	__asm__("lda #0");
	__asm__("sta ptr1+1");
	__asm__("sta ptr2+1");
	__asm__("lda %v+%w", W, (unsigned)PG_YY);
	__asm__("asl a");
	__asm__("rol ptr1+1");
	__asm__("asl a");
	__asm__("rol ptr1+1");
	__asm__("asl a");
	__asm__("rol ptr1+1");
	__asm__("adc #<%v", glyphs); /* (C clear: the last rol's bit was 0) */
	__asm__("sta ptr1");
	__asm__("lda ptr1+1");
	__asm__("adc #>%v", glyphs);
	__asm__("sta ptr1+1");
	__asm__("lda %v+%w", W, (unsigned)PG_XX);
	__asm__("asl a");
	__asm__("rol ptr2+1");
	__asm__("asl a");
	__asm__("rol ptr2+1");
	__asm__("asl a");
	__asm__("rol ptr2+1");
	__asm__("adc #<%v", glyphs);
	__asm__("sta ptr2");
	__asm__("lda ptr2+1");
	__asm__("adc #>%v", glyphs);
	__asm__("sta ptr2+1");
	/* the layer */
	__asm__("ldy #0");
	__asm__("lda (ptr1),y");
	__asm__("eor (ptr2),y");
	__asm__("lsr a");
	__asm__("bcc %g", gl_y);
	__asm__("lda (ptr1),y"); /* (layers differ: before if a's is 0) */
	__asm__("and #1");
	__asm__("eor #1");
	__asm__("ldx #0");
	__asm__("rts");
gl_y:
	__asm__("ldy #6");
	__asm__("jsr %v", glyph_lt_w);
	__asm__("bne %g", gl_out);
	__asm__("ldy #4");
	__asm__("jsr %v", glyph_lt_w);
	__asm__("bne %g", gl_out);
	/* the same place: a stable sort's order */
	__asm__("lda %v+%w", W, (unsigned)PG_YY);
	__asm__("cmp %v+%w", W, (unsigned)PG_XX);
	__asm__("lda #0");
	__asm__("rol a"); /* (C: a >= b) */
	__asm__("eor #1");
	__asm__("ldx #0");
	__asm__("rts");
gl_out:
	__asm__("and #1"); /* (glyph_lt_w: 1 less, 2 greater) */
	__asm__("ldx #0");
	return __AX__;
}
#pragma optimize(pop)
#else
static int glyph_cmp(u8 a, u8 b) {
	const Glyph *p = &glyphs[a], *q = &glyphs[b];
	if (GL_LAYER(p) != GL_LAYER(q)) return GL_LAYER(p) - GL_LAYER(q);
	if (p->y != q->y) return p->y < q->y ? -1 : 1;
	if (p->x != q->x) return p->x < q->x ? -1 : 1;
	return a - b; /* (a stable sort, as glibc's qsort is on these) */
}
#endif

/* sort the glyphs (layer, y, x), find the runs and where each starts: a run that starts where a run
 * just above or below it starts is left-aligned (a paragraph); any other stays centred */
#ifdef __CC65__
#pragma bss-name(push, "LOWBSS") /* (not from the heap) */
#endif
static u8 txLo, txHi; /* the cell rows text can reach (layout_text): paint_band is called only for them */
#ifdef __CC65__
#pragma bss-name(pop)
#endif
/* lines a .. b reach rows txLo .. txHi (widened; a macro: layout_text's bank is the planner's) */
#define tx_rows(a, b) { \
	txA = (a), txB = (b); \
	if (txB >= 0) { \
		if (txA < 0) txA = 0; \
		if ((u8)(txA >> 3) < txLo) txLo = (u8)(txA >> 3); \
		if (txB >> 3 > txHi) txHi = txB >> 3 < ROWS ? (u8)(txB >> 3) : ROWS - 1; \
	} \
}
/* laid: the text is laid out in this compose (text_prepare's; compose_bitmap lays it out when a row needs
 * it and it is not). */
static u8 laid;
/* The last layout (order, runs, nruns, txLo, txHi) is kept in big memory (BIG_TLAY) with its inputs as
 * they were (the glyphs as stored, the rectangles, the pause's banner, the charset: BIG_TLAY + TL_KEY); a
 * layout whose inputs are those is read back. (The glyphs as stored, not only as drawn: the game drops
 * and draws the same glyphs again in other places of the list, which textChg does not count as a change,
 * but order holds their places.) The PC build lays out again and checks it is the same. */
#define TL_RUNS MAX_GLYPHS
#define TL_KEY (TL_RUNS + MAX_RUNS * sizeof(Run))
#define TL_HDR 7
typedef char tlay_fits[TL_KEY + TL_HDR + MAX_GLYPHS * sizeof(Glyph) + MAX_RECTS * sizeof(Rect) <= TLAY_SIZE ? 1 : -1];
#ifdef __CC65__
#pragma bss-name(push, "LOWBSS") /* (not from the heap) */
#endif
static u8 tlOk;
#ifdef __CC65__
#pragma bss-name(pop)
#endif
#ifdef __CC65__
#pragma codesize(push, 100) /* (-O, not -Oi's inlining: tl_eq through layout_text fit their bank) */
#endif
/* n bytes at p equal to big memory's at a (32 at a time, on the C stack) */
static u8 tl_eq(u32 a, const void *p, u16 n) {
	u8 b[32];
	u16 k;
	const u8 *q = (const u8 *)p;
	for (; n; n -= k, a += k, q += k) {
		k = n < sizeof(b) ? n : sizeof(b);
		big_get(a, b, k);
		if (memcmp(b, q, k)) return 0;
	}
	return 1;
}
#ifndef __CC65__
static u8 o2[MAX_GLYPHS], n2, lo2, hi2; /* (the PC build's check: the layout read back) */
static Run r2[MAX_RUNS];
#endif
/* the inputs as the kept layout's: then it is read back. h: the header made (the counts, the banner, the
 * charset; then, not compared, nruns, txLo, txHi) */
static u8 tl_same(u8 *h) {
	h[0] = nglyphs, h[1] = nrects, h[2] = G.paused || G.restartQuery, h[3] = CS.curId;
	return tlOk && tl_eq(BIG_TLAY + TL_KEY, h, 4) && tl_eq(BIG_TLAY + TL_KEY + TL_HDR, glyphs, nglyphs * sizeof(Glyph)) &&
	       tl_eq(BIG_TLAY + TL_KEY + TL_HDR + nglyphs * sizeof(Glyph), rects, nrects * sizeof(Rect));
}
static void layout_text(void) {
	u8 i, j, k, r, q, t, left;
	int w, start, dy, x1, txA, txB;
	const Glyph *g, *h, *e;
	u8 hd[TL_HDR]; /* (on the C stack: no heap) */
#ifndef __CC65__
	u8 same;
#endif
	if (tl_same(hd)) {
		big_get(BIG_TLAY + TL_KEY + 4, hd + 4, 3);
		nruns = hd[4], txLo = hd[5], txHi = hd[6];
		big_get(BIG_TLAY, order, nglyphs);
		big_get(BIG_TLAY + TL_RUNS, runs, nruns * sizeof(Run));
#ifdef __CC65__
		return;
#else
		same = 1;
		memcpy(o2, order, sizeof(o2)), memcpy(r2, runs, sizeof(r2)), n2 = nruns, lo2 = txLo, hi2 = txHi;
#endif
	}
#ifndef __CC65__
	else
		same = 0;
#endif
	for (i = 0; i < nglyphs; i++) {
		t = i;
#ifdef __CC65__
		for (j = i; j > 0 && (W.t.pg.yy = t, W.t.pg.xx = order[j - 1], glyph_lt()); j--) order[j] = order[j - 1];
#else
		for (j = i; j > 0 && glyph_cmp(t, order[j - 1]) < 0; j--) order[j] = order[j - 1];
#endif
		order[j] = t;
	}
	nruns = 0;
	for (i = 0; i < nglyphs;) {
		j = i + 1;
		while (j < nglyphs && (glyphs[order[j]].ls & 1) == (glyphs[order[i]].ls & 1) && glyphs[order[j]].y == glyphs[order[i]].y &&
		       glyphs[order[j]].x == glyphs[order[j - 1]].x + loom_width(glyphs[order[j - 1]].chr))
			j++;
		if (nruns == MAX_RUNS) {
			over_limit();
			break;
		}
		runs[nruns].i = i, runs[nruns].j = j;
		nruns++;
		i = j;
	}
	if (nruns > gfx_st.maxRuns) gfx_st.maxRuns = nruns;
	for (r = 0; r < nruns; r++) {
		g = &glyphs[order[runs[r].i]];
		e = &glyphs[order[runs[r].j - 1]];
		x1 = e->x + loom_width(e->chr);
		w = 0;
		for (k = runs[r].i; k < runs[r].j; k++) w += fw[glyphs[order[k]].chr];
		left = 0;
		for (q = 0; q < nruns && !left; q++) {
			h = &glyphs[order[runs[q].i]];
			dy = h->y - g->y;
			left = q != r && GL_LAYER(h) == GL_LAYER(g) && h->x == g->x && dy != 0 && dy >= -16 && dy <= 16;
		}
		if (left) start = g->x / 2;
		else start = (g->x + x1) / 4 - w / 2;
		if (start + w > MCW) start = MCW - w;
		if (start < 0) start = 0;
		runs[r].start = start;
	}
	/* (paint_band's tests: a rectangle's lines, a run's first glyph's y - 1 .. y + 10, the banner's) */
	txLo = 255, txHi = 0;
	for (r = 0; r < nrects; r++) tx_rows(rects[r].y1, rects[r].y2);
	for (r = 0; r < nruns; r++) {
		g = &glyphs[order[runs[r].i]];
		tx_rows(g->y - 1, g->y + 10);
	}
	if (G.paused || G.restartQuery) tx_rows(80, 91);
#ifndef __CC65__
	if (same) {
		for (k = 0; k < nruns && r2[k].i == runs[k].i && r2[k].j == runs[k].j && r2[k].start == runs[k].start; k++)
			;
		if (memcmp(o2, order, nglyphs) || n2 != nruns || k < nruns || lo2 != txLo || hi2 != txHi) { /* (fields: the PC's Run has padding) */
			fprintf(stderr, "layout_text: the kept layout differs\n");
			abort();
		}
		return;
	}
#endif
	hd[4] = nruns, hd[5] = txLo, hd[6] = txHi; /* (tl_same made 0-3) */
	big_put(BIG_TLAY + TL_KEY, hd, TL_HDR);
	big_put(BIG_TLAY + TL_KEY + TL_HDR, glyphs, nglyphs * sizeof(Glyph));
	big_put(BIG_TLAY + TL_KEY + TL_HDR + nglyphs * sizeof(Glyph), rects, nrects * sizeof(Rect));
	big_put(BIG_TLAY, order, nglyphs);
	big_put(BIG_TLAY + TL_RUNS, runs, nruns * sizeof(Run));
	tlOk = 1;
}
#ifdef __CC65__
#pragma codesize(pop)
#endif

/* lines [band0, band0 + 8) of what is drawn over the bitmap, EGA colours or TRANSP */
static int band0;
#ifdef __CC65__
typedef char band_pages[sizeof(band) == 5 * 256 ? 1 : -1];
#pragma optimize(push, off)
/* memset(band, TRANSP, sizeof(band)), unrolled a page a store (about 6,600 cycles; memset's ~12,000) */
static void band_clear(void) {
	__asm__("lda #%b", (u8)TRANSP);
	__asm__("ldx #0");
bc_l:
	__asm__("sta %v+%w,x", W, (unsigned)T_BAND);
	__asm__("sta %v+%w,x", W, (unsigned)T_BAND + 256);
	__asm__("sta %v+%w,x", W, (unsigned)T_BAND + 512);
	__asm__("sta %v+%w,x", W, (unsigned)T_BAND + 768);
	__asm__("sta %v+%w,x", W, (unsigned)T_BAND + 1024);
	__asm__("inx");
	__asm__("bne %g", bc_l);
}
#pragma optimize(pop)
#endif

#define PUT(px, py, c)                                                                    \
	do {                                                                                  \
		int px_ = (px), py_ = (py) - band0;                                               \
		if ((unsigned)px_ < MCW && (unsigned)py_ < 8)                                     \
			band[0][py_ * MCW + px_] = (c), tch[(unsigned)px_ >> 2] = 1;                  \
	} while (0)

/* drawBits1 with the C64 font, at multicolour pixel x: its lines in the band only, in the same order
 * of writes (a later one may cover an earlier one); bytes for the x (x is never below 0: layout_text;
 * from MCW + 1 on, x - 1 included, every pixel is past the band's end, so x + 9 fits a byte) */
#define PG W.t.pg
#define GP(r, p, c)                                                     \
	do {                                                                \
		if ((r) && (u8)(p) < MCW) (r)[(u8)(p)] = (c), tch[(u8)(p) >> 2] = 1; \
	} while (0)
#ifdef __CC65__
/* (a glyph line's pixels in assembly: their C is the PC build's, in paint_glyph) */
#pragma optimize(push, off) /* (the optimizer rewrites inline assembly) */
static void as_pgrow(void) {
	__asm__("lda %v+%w", W, (unsigned)(PG_RC + 0));
	__asm__("sta ptr1");
	__asm__("lda %v+%w", W, (unsigned)(PG_RC + 1));
	__asm__("sta ptr1+1");
	__asm__("lda %v+%w", W, (unsigned)(PG_RD + 0));
	__asm__("sta ptr2");
	__asm__("lda %v+%w", W, (unsigned)(PG_RD + 1));
	__asm__("sta ptr2+1");
	__asm__("lda %v+%w", W, (unsigned)(PG_RU + 0));
	__asm__("sta ptr3");
	__asm__("lda %v+%w", W, (unsigned)(PG_RU + 1));
	__asm__("sta ptr3+1");
	__asm__("lda #1");
	__asm__("sta %v+%w", W, (unsigned)(PG_LSP + 0));
	__asm__("lda #$80");
	__asm__("sta %v+%w", W, (unsigned)(PG_MASK + 0));
	__asm__("lda %v+%w", W, (unsigned)(PG_W + 0));
	__asm__("sta %v+%w", W, (unsigned)(PG_XX + 0));
	__asm__("bne %g", pg_px);
	__asm__("jmp %g", pg_done);
pg_px:
	__asm__("lda %v+%w", W, (unsigned)(PG_BITS + 0));
	__asm__("and %v+%w", W, (unsigned)(PG_MASK + 0));
	__asm__("bne %g", pg_lit);
	__asm__("lda #1");
	__asm__("sta %v+%w", W, (unsigned)(PG_LSP + 0));
	__asm__("jmp %g", pg_nx);
pg_lit:
	__asm__("lda %v+%w", W, (unsigned)(PG_ST + 0));
	__asm__("cmp #%b", (u8)(SHADOW_NORMAL));
	__asm__("beq %g", pg_norm);
	__asm__("jmp %g", pg_out);
pg_norm:
	__asm__("lda ptr1+1");
	__asm__("beq %g", pg_gp1);
	__asm__("lda %v+%w", W, (unsigned)(PG_PX + 0));
	__asm__("clc");
	__asm__("adc #1");
	__asm__("cmp #%b", (u8)(MCW));
	__asm__("bcs %g", pg_gp1);
	__asm__("tay");
	__asm__("lda #0");
	__asm__("sta (ptr1),y");
	__asm__("tya");
	__asm__("lsr a");
	__asm__("lsr a");
	__asm__("tax");
	__asm__("lda #1");
	__asm__("sta %v+%w,x", W, (unsigned)(T_TCH + 0));
pg_gp1:
	__asm__("lda ptr2+1");
	__asm__("beq %g", pg_gp2);
	__asm__("lda %v+%w", W, (unsigned)(PG_PX + 0));
	__asm__("clc");
	__asm__("adc #1");
	__asm__("cmp #%b", (u8)(MCW));
	__asm__("bcs %g", pg_gp2);
	__asm__("tay");
	__asm__("lda #0");
	__asm__("sta (ptr2),y");
	__asm__("tya");
	__asm__("lsr a");
	__asm__("lsr a");
	__asm__("tax");
	__asm__("lda #1");
	__asm__("sta %v+%w,x", W, (unsigned)(T_TCH + 0));
pg_gp2:
	__asm__("lda ptr2+1");
	__asm__("beq %g", pg_gp3);
	__asm__("lda %v+%w", W, (unsigned)(PG_PX + 0));
	__asm__("cmp #%b", (u8)(MCW));
	__asm__("bcs %g", pg_gp3);
	__asm__("tay");
	__asm__("lda #0");
	__asm__("sta (ptr2),y");
	__asm__("tya");
	__asm__("lsr a");
	__asm__("lsr a");
	__asm__("tax");
	__asm__("lda #1");
	__asm__("sta %v+%w,x", W, (unsigned)(T_TCH + 0));
pg_gp3:
	__asm__("jmp %g", pg_col);
pg_out:
	__asm__("cmp #%b", (u8)(SHADOW_OUTLINE));
	__asm__("beq %g", pg_out1);
	__asm__("jmp %g", pg_col);
pg_out1:
	__asm__("lda ptr1+1");
	__asm__("beq %g", pg_gp4);
	__asm__("lda %v+%w", W, (unsigned)(PG_PX + 0));
	__asm__("clc");
	__asm__("adc #1");
	__asm__("cmp #%b", (u8)(MCW));
	__asm__("bcs %g", pg_gp4);
	__asm__("tay");
	__asm__("lda #0");
	__asm__("sta (ptr1),y");
	__asm__("tya");
	__asm__("lsr a");
	__asm__("lsr a");
	__asm__("tax");
	__asm__("lda #1");
	__asm__("sta %v+%w,x", W, (unsigned)(T_TCH + 0));
pg_gp4:
	__asm__("lda ptr2+1");
	__asm__("beq %g", pg_gp5);
	__asm__("lda %v+%w", W, (unsigned)(PG_PX + 0));
	__asm__("cmp #%b", (u8)(MCW));
	__asm__("bcs %g", pg_gp5);
	__asm__("tay");
	__asm__("lda #0");
	__asm__("sta (ptr2),y");
	__asm__("tya");
	__asm__("lsr a");
	__asm__("lsr a");
	__asm__("tax");
	__asm__("lda #1");
	__asm__("sta %v+%w,x", W, (unsigned)(T_TCH + 0));
pg_gp5:
	__asm__("lda ptr2+1");
	__asm__("beq %g", pg_gp6);
	__asm__("lda %v+%w", W, (unsigned)(PG_PX + 0));
	__asm__("clc");
	__asm__("adc #1");
	__asm__("cmp #%b", (u8)(MCW));
	__asm__("bcs %g", pg_gp6);
	__asm__("tay");
	__asm__("lda #0");
	__asm__("sta (ptr2),y");
	__asm__("tya");
	__asm__("lsr a");
	__asm__("lsr a");
	__asm__("tax");
	__asm__("lda #1");
	__asm__("sta %v+%w,x", W, (unsigned)(T_TCH + 0));
pg_gp6:
	__asm__("lda %v+%w", W, (unsigned)(PG_LSP + 0));
	__asm__("beq %g", pg_ol);
	__asm__("lda ptr1+1");
	__asm__("beq %g", pg_gp7);
	__asm__("lda %v+%w", W, (unsigned)(PG_PX + 0));
	__asm__("clc");
	__asm__("adc #$FF");
	__asm__("cmp #%b", (u8)(MCW));
	__asm__("bcs %g", pg_gp7);
	__asm__("tay");
	__asm__("lda #0");
	__asm__("sta (ptr1),y");
	__asm__("tya");
	__asm__("lsr a");
	__asm__("lsr a");
	__asm__("tax");
	__asm__("lda #1");
	__asm__("sta %v+%w,x", W, (unsigned)(T_TCH + 0));
pg_gp7:
	__asm__("lda #0");
	__asm__("sta %v+%w", W, (unsigned)(PG_LSP + 0));
pg_ol:
	__asm__("lda %v+%w", W, (unsigned)(PG_PREV + 0));
	__asm__("and %v+%w", W, (unsigned)(PG_MASK + 0));
	__asm__("bne %g", pg_ou);
	__asm__("jmp %g", pg_col);
pg_ou:
	__asm__("lda ptr3+1");
	__asm__("beq %g", pg_gp8);
	__asm__("lda %v+%w", W, (unsigned)(PG_PX + 0));
	__asm__("cmp #%b", (u8)(MCW));
	__asm__("bcs %g", pg_gp8);
	__asm__("tay");
	__asm__("lda #0");
	__asm__("sta (ptr3),y");
	__asm__("tya");
	__asm__("lsr a");
	__asm__("lsr a");
	__asm__("tax");
	__asm__("lda #1");
	__asm__("sta %v+%w,x", W, (unsigned)(T_TCH + 0));
pg_gp8:
pg_col:
	__asm__("lda ptr1+1");
	__asm__("beq %g", pg_gp9);
	__asm__("lda %v+%w", W, (unsigned)(PG_PX + 0));
	__asm__("cmp #%b", (u8)(MCW));
	__asm__("bcs %g", pg_gp9);
	__asm__("tay");
	__asm__("lda %v+%w", W, (unsigned)(PG_COL + 0));
	__asm__("sta (ptr1),y");
	__asm__("tya");
	__asm__("lsr a");
	__asm__("lsr a");
	__asm__("tax");
	__asm__("lda #1");
	__asm__("sta %v+%w,x", W, (unsigned)(T_TCH + 0));
pg_gp9:
pg_nx:
	__asm__("inc %v+%w", W, (unsigned)(PG_PX + 0));
	__asm__("lsr %v+%w", W, (unsigned)(PG_MASK + 0));
	__asm__("dec %v+%w", W, (unsigned)(PG_XX + 0));
	__asm__("beq %g", pg_done);
	__asm__("jmp %g", pg_px);
pg_done:

	;
}
#pragma optimize(pop)
/* (a glyph's lines in assembly, each through as_pgrow) */
#pragma optimize(push, off)
static void as_pglines(void) {
	/* paint_glyph's lines: yy 0..7 while pgdt (yy + drawTop) < SCREEN_H; PG.by the line's place in the band, */
	/* pgcur the band at it (band[0] + by * MCW) */
	__asm__("lda #0");
	__asm__("sta %v+%w", W, (unsigned)(PG_YY + 0));
pl_row:
	__asm__("lda %v+%w", W, (unsigned)(PG_DT + 0));
	__asm__("cmp #<%w", (unsigned)(SCREEN_H));
	__asm__("lda %v+%w", W, (unsigned)(PG_DT + 1));
	__asm__("sbc #>%w", (unsigned)(SCREEN_H));
	__asm__("bvc %g", pl_r0);
	__asm__("eor #$80");
pl_r0:
	__asm__("bmi %g", pl_r1);
	__asm__("jmp %g", pl_done);
	/* prev = ~bits, bits = src[yy] */
pl_r1:
	__asm__("lda %v+%w", W, (unsigned)(PG_BITS + 0));
	__asm__("eor #$FF");
	__asm__("sta %v+%w", W, (unsigned)(PG_PREV + 0));
	__asm__("ldy %v+%w", W, (unsigned)(PG_YY + 0));
	__asm__("lda %v+%w,y", W, (unsigned)(PG_SRC + 0));
	__asm__("sta %v+%w", W, (unsigned)(PG_BITS + 0));
	/* none drawn: by < -1, by > 8, yy + drawTop < 0 */
	__asm__("lda %v+%w", W, (unsigned)(PG_DT + 1));
	__asm__("bpl %g", pl_r2);
	__asm__("jmp %g", pl_skip);
pl_r2:
	__asm__("lda %v+%w", W, (unsigned)(PG_BY + 1));
	__asm__("beq %g", pl_bpos);
	__asm__("cmp #$FF");
	__asm__("beq %g", pl_bneg);
	__asm__("jmp %g", pl_skip);
pl_bneg:
	__asm__("lda %v+%w", W, (unsigned)(PG_BY + 0));
	__asm__("cmp #$FF");
	__asm__("beq %g", pl_rows);
	__asm__("jmp %g", pl_skip);
pl_bpos:
	__asm__("lda %v+%w", W, (unsigned)(PG_BY + 0));
	__asm__("cmp #9");
	__asm__("bcc %g", pl_rows);
	__asm__("jmp %g", pl_skip);
	/* rc: by < 8, rd: by + 1 < 8, ru: by - 1 < 8 (unsigned bytes) */
pl_rows:
	__asm__("lda #0");
	__asm__("sta %v+%w", W, (unsigned)(PG_RC + 1));
	__asm__("sta %v+%w", W, (unsigned)(PG_RD + 1));
	__asm__("sta %v+%w", W, (unsigned)(PG_RU + 1));
	__asm__("lda %v+%w", W, (unsigned)(PG_BY + 0));
	__asm__("cmp #8");
	__asm__("bcs %g", pl_nrc);
	__asm__("lda %v+%w", W, (unsigned)(PG_CUR + 0));
	__asm__("sta %v+%w", W, (unsigned)(PG_RC + 0));
	__asm__("lda %v+%w", W, (unsigned)(PG_CUR + 1));
	__asm__("sta %v+%w", W, (unsigned)(PG_RC + 1));
pl_nrc:
	__asm__("ldx %v+%w", W, (unsigned)(PG_BY + 0));
	__asm__("inx");
	__asm__("cpx #8");
	__asm__("bcs %g", pl_nrd);
	__asm__("clc");
	__asm__("lda %v+%w", W, (unsigned)(PG_CUR + 0));
	__asm__("adc #<%w", (unsigned)(MCW));
	__asm__("sta %v+%w", W, (unsigned)(PG_RD + 0));
	__asm__("lda %v+%w", W, (unsigned)(PG_CUR + 1));
	__asm__("adc #>%w", (unsigned)(MCW));
	__asm__("sta %v+%w", W, (unsigned)(PG_RD + 1));
pl_nrd:
	__asm__("ldx %v+%w", W, (unsigned)(PG_BY + 0));
	__asm__("dex");
	__asm__("cpx #8");
	__asm__("bcs %g", pl_nru);
	__asm__("sec");
	__asm__("lda %v+%w", W, (unsigned)(PG_CUR + 0));
	__asm__("sbc #<%w", (unsigned)(MCW));
	__asm__("sta %v+%w", W, (unsigned)(PG_RU + 0));
	__asm__("lda %v+%w", W, (unsigned)(PG_CUR + 1));
	__asm__("sbc #>%w", (unsigned)(MCW));
	__asm__("sta %v+%w", W, (unsigned)(PG_RU + 1));
pl_nru:
	__asm__("lda %v+%w", W, (unsigned)(PG_PXX + 0));
	__asm__("sta %v+%w", W, (unsigned)(PG_PX + 0));
	__asm__("jsr %v", as_pgrow);
	/* the next line */
pl_skip:
	__asm__("inc %v+%w", W, (unsigned)(PG_BY + 0));
	__asm__("bne %g", pl_s1);
	__asm__("inc %v+%w", W, (unsigned)(PG_BY + 1));
pl_s1:
	__asm__("clc");
	__asm__("lda %v+%w", W, (unsigned)(PG_CUR + 0));
	__asm__("adc #<%w", (unsigned)(MCW));
	__asm__("sta %v+%w", W, (unsigned)(PG_CUR + 0));
	__asm__("lda %v+%w", W, (unsigned)(PG_CUR + 1));
	__asm__("adc #>%w", (unsigned)(MCW));
	__asm__("sta %v+%w", W, (unsigned)(PG_CUR + 1));
	__asm__("inc %v+%w", W, (unsigned)(PG_DT + 0));
	__asm__("bne %g", pl_s2);
	__asm__("inc %v+%w", W, (unsigned)(PG_DT + 1));
pl_s2:
	__asm__("inc %v+%w", W, (unsigned)(PG_YY + 0));
	__asm__("lda %v+%w", W, (unsigned)(PG_YY + 0));
	__asm__("cmp #8");
	__asm__("beq %g", pl_done);
	__asm__("jmp %g", pl_row);
pl_done:

	;
}
#pragma optimize(pop)
#endif
#ifdef __CC65__
#pragma codesize(push, 100) /* (as -O: its bank's functions fit with -Oi) */
#endif
static void paint_glyph(const Glyph *gl, int x) {
#ifndef __CC65__
	register u8 *rc, *rd, *ru; /* (zero page) the band's lines dy, dy + 1, dy - 1; 0: not in it */
#endif
	int y = gl->y, drawTop = gl->y - gl->vtop;
	PG.st = GL_SHADOW(gl), PG.col = gl->color, PG.w = fw[gl->chr], PG.bits = 0;
	font_rows(gl->chr, PG.src);
	if (PG.st == SHADOW_OUTLINE) {
		x++;
		y++;
	}
	if (x < 0) {
		over_limit();
		return;
	}
	if (x > MCW) return;
	PG.by = y - band0, PG.off = PG.by * MCW;
#ifdef __CC65__
	W.t.pgcur = band[0] + PG.off, W.t.pgdt = drawTop, PG.off = (u8)x;
	as_pglines();
#else
	for (PG.yy = 0; PG.yy < 8 && PG.yy + drawTop < SCREEN_H; PG.yy++, PG.by++, PG.off += MCW) {
		PG.prev = ~PG.bits;
		PG.bits = PG.src[PG.yy];
		/* (its pixels touch lines dy - 1 .. dy + 1; above the virtual screen: none drawn) */
		if (PG.by < -1 || PG.by > 8 || PG.yy + drawTop < 0) continue;
		rc = rd = ru = 0;
		if ((unsigned)PG.by < 8) rc = band[0] + PG.off;
		if ((unsigned)(PG.by + 1) < 8) rd = band[0] + PG.off + MCW;
		if ((unsigned)(PG.by - 1) < 8) ru = band[0] + PG.off - MCW;
		PG.lsp = 1;
		for (PG.xx = 0, PG.mask = 0x80, PG.px = (u8)x; PG.xx < PG.w; PG.xx++, PG.mask >>= 1, PG.px++) {
			if (!(PG.bits & PG.mask)) {
				PG.lsp = 1;
				continue;
			}
			if (PG.st == SHADOW_NORMAL) {
				GP(rc, PG.px + 1, 0);
				GP(rd, PG.px + 1, 0);
				GP(rd, PG.px, 0);
			} else if (PG.st == SHADOW_OUTLINE) {
				GP(rc, PG.px + 1, 0);
				GP(rd, PG.px, 0);
				GP(rd, PG.px + 1, 0);
				if (PG.lsp) {
					GP(rc, PG.px - 1, 0);
					PG.lsp = 0;
				}
				if (PG.prev & PG.mask) GP(ru, PG.px, 0);
			}
			GP(rc, PG.px, PG.col);
		}
	}
#endif
}
#ifdef __CC65__
#pragma codesize(pop)
#endif
#undef GP
#undef PG

/* the band: layer 0's rectangles, the glyphs in paint order (layer 0's, then layer 1's over them:
 * as loomrt's text layer over its screen layer), the banner */
static void paint_band(u8 r) {
	static const u8 *msg;
	static u8 rows[8];
	/* (the rectangles' loop's: in the banner's statics, which only the banner uses after it) */
#define pbB0 rows[0]
#define pbB7 rows[1]
#define pbLo rows[2]
#define pbHi rows[3]
#define pbN rows[4]
#define pbP (*(u8 **)&msg)
	u8 i, k, y, top, ch, b, rr, clr = 0;
	int x, w, len;
	const Rect *q;
	const Glyph *g;
	band0 = r * 8;
	memset(tch, 0, sizeof(tch));
	/* the band is cleared when something reaches it (a rectangle, a glyph's run, the banner): its pixels
	 * are looked at only in the cells tch marks */
#ifdef __CC65__
#define BAND_CLEAR if (!clr) clr = 1, band_clear();
#else
#define BAND_CLEAR if (!clr) clr = 1, memset(band, TRANSP, sizeof(band));
#endif
	/* (a rectangle over the whole band paints over the clear and every rectangle before it: the band
	 * is as cleared, and they are skipped) */
	/* (in bytes: band0 is at most 192; a rectangle's rows in the band are lo .. hi) */
	pbB0 = (u8)band0, pbB7 = pbB0 + 7;
	for (i = 0, b = 0; i < nrects; i++) {
		q = &rects[i];
		if (!q->x1 && q->x2 >= MCW - 1 && q->y1 <= pbB0 && q->y2 >= pbB7) b = i + 1;
	}
	if (b) clr = 1, b--;
	for (i = b; i < nrects; i++) {
		q = &rects[i];
		if (q->y2 < pbB0 || q->y1 > pbB7) continue;
		BAND_CLEAR
		memset(&tch[q->x1 >> 2], 1, (u8)((q->x2 >> 2) - (q->x1 >> 2) + 1));
		pbLo = q->y1 > pbB0 ? (u8)(q->y1 - pbB0) : 0;
		pbHi = q->y2 < pbB7 ? (u8)(q->y2 - pbB0) : 7;
		pbN = (u8)(q->x2 - q->x1 + 1);
		for (pbP = &band[pbLo][q->x1], y = pbLo; y <= pbHi; y++, pbP += MCW) memset(pbP, q->color, pbN);
	}
#undef pbB0
#undef pbB7
#undef pbLo
#undef pbHi
#undef pbN
#undef pbP
	TCE(26)
	for (i = 0; i < nruns; i++) {
		g = &glyphs[order[runs[i].i]];
		if (g->y + 10 < band0 || g->y - 1 >= band0 + 8) continue;
		BAND_CLEAR
		x = runs[i].start;
		for (k = runs[i].i; k < runs[i].j; k++) {
			paint_glyph(&glyphs[order[k]], x);
			x += fw[glyphs[order[k]].chr];
		}
	}
	TCE(29)
	/* showOldStyleBannerAndPause: rows 80..91, centred text */
	if ((G.paused || G.restartQuery) && band0 + 8 > 80 && band0 < 92) {
		BAND_CLEAR
		top = 80;
		memset(tch, 1, sizeof(tch));
		if (G.paused) msg = string_ptr(4);
		else msg = string_ptr(5);
		for (y = 0; y < 8; y++) {
			if (band0 + y < top || band0 + y >= top + 12) continue;
			if (band0 + y == top || band0 + y == top + 11) memset(band[y], 12, MCW);
			else memset(band[y], 0, MCW);
		}
		if (msg) {
			len = (int)strlen((const char *)msg) - (G.restartQuery && !G.paused);
			w = 0;
			for (i = 0; (int)i < len; i++) w += msg[i] < fontN ? fw[msg[i]] : 0;
			x = MCW / 2 - w / 2;
			for (i = 0; (int)i < len; i++) {
				ch = msg[i];
				if (ch >= fontN) continue;
				font_rows(ch, rows);
				for (rr = 0; rr < 8; rr++)
					for (b = 0; b < fw[ch]; b++)
						if (rows[rr] & (0x80 >> b) && x + b >= 0 && x + b < MCW) PUT(x + b, top + 2 + rr, 12);
				x += fw[ch];
			}
		}
	}
}

/* what covers each cell (the sprites' software masking): 0 nothing, 0xFF all, else a mask */
#ifdef __CC65__
#pragma bss-name(push, "LOWBSS")
#endif
static u8 cov[ROWS][COLS];
#ifdef __CC65__
#pragma bss-name(pop)
#endif
static u32 covMask[MAX_COV];
static u8 ncov;

static u8 covered(int sy, int mx) {
	u8 v = cov[sy >> 3][mx >> 2];
	if (v == 0 || v == 0xFF) return v != 0;
	return (covMask[v - 1] >> ((sy & 7) * 4 + (mx & 3))) & 1;
}

/* ---- the actors ---- */

static ActorRef actors[NUM_ACTORS];
static CelRef cels[MAX_CELS];
static u8 nactors, inActor, ncels;

/* The actors are captured (gfx_actor_draw, gfx_actors_done) only in a tick that will compose: the
 * compose alone reads them, and each tick's are made again from nothing. In another tick
 * processActors does not draw them at all (gfx.h gfx_capSkip). */
#ifdef __CC65__
#pragma bss-name(push, "PAGE2BSS") /* (not from the heap) */
#endif
u8 gfx_capSkip;
static u8 lastPause; /* (the compose's, below) */
#ifdef __CC65__
#pragma bss-name(pop)
#pragma bss-name(push, "LOWBSS") /* (not from the heap) */
#endif
u8 gfx_pace; /* (gfx.h) */
#ifdef __CC65__
#pragma bss-name(pop)
#endif
static u8 motion_skip(void);
/* (whether gfx_composes will be true at the end of this tick: loop_end has still to count the frame;
 * the banners are set by the input before this, lastPause by the compose only) */
void gfx_actors_begin(void) {
	nactors = 0, ncels = 0;
	gfx_capSkip = 0;
	if (G.paused || G.restartQuery || lastPause) return;
	if (gfx_pace) gfx_capSkip = 1; /* (a tick that composes ends with gfx_pace 1: now 0) */
	else if (motion_skip()) gfx_capSkip = 1, gfx_pace = GFX_PACE_SKIP;
}

static ActorRef *curA; /* (gfx_actor_begin: &actors[nactors], for its cels) */
/* the actor of gfx_actor (its palette, masked, xstartStrip, mainHeight: read there, not pushed) */
static void gfx_actor_begin(void) {
	static ActorRef *a;
	gfx_st.actorBegins++;
	inActor = nactors < NUM_ACTORS;
	if (!inActor) return;
	curA = a = &actors[nactors];
	memcpy(a->pal, gfx_actor.palette, 16);
	a->masked = gfx_actor.masked;
	a->xstart = gfx_actor.xstartStrip;
	a->mainH = gfx_actor.mainHeight;
	a->screenB = G.screenB;
	a->cel0 = ncels, a->ncels = 0;
}

static const u8 *celCost; /* (gfx_actors_done: the actor's costume, res_get's once for its cels) */
static unsigned celCostSize;
/* the cel gc of gfx_actor (its costume, direction, zbuf) for the actor begun (statics: cc65 reaches
 * them without its stack helpers) */
static const GfxCel *acGc; /* (gfx_actors_done's cel: gfx_actor_cel's, not pushed) */
#define gc acGc
static void gfx_actor_cel(void) {
	static const u8 *p, *rec;
	static u8 k;
	static CelRef *c;
	gfx_st.actorCels++;
	if (!inActor) return;
	if (ncels >= MAX_CELS) {
		over_limit();
		return;
	}
	p = celCost;
	if (!p || celCostSize < 6) return;
	res_size = celCostSize; /* (as res_get leaves it) */
	k = CEL_COMPACT(p);
	if (gc->record + CEL_REC_SPAN(k) > res_size) return;
	rec = p + gc->record;
	if (!CEL_W(k, rec) || !CEL_H(k, rec)) { /* a cel the pack lacks: loomrt converts it */
		gfx_st.missing++;
		return;
	}
	c = &cels[ncels++];
	curA->ncels++;
	gfx_st.celsKept++;
	c->cost = gfx_actor.costume, c->w = CEL_W(k, rec), c->h = CEL_H(k, rec), c->zbuf = gfx_actor.zbuf;
	c->off = CEL_OFF(k, rec), c->len = CEL_LEN(k, rec);
	c->x0 = gc->x0, c->y0 = gc->y0, c->dir = gfx_actor.dir;
}
#undef gc

static void gfx_actor_end(void);

/* The tick's actors (gfx_actor at each gfx_actor_draw) are kept in big memory and made by
 * gfx_actors_done: on the C64 the costume's walk (each actor's limbs, then this) stays in its overlay
 * bank for every actor, and these in theirs. */
#define CALL_HEAD offsetof(GfxActor, cel)
typedef char calls_fit[NUM_ACTORS * sizeof(GfxActor) <= BIG_CALLS_SIZE ? 1 : -1];
static u8 ncalls;
static u16 callAt; /* (an offset in BIG_CALLS' 64 KB) */

#ifdef __CC65__
#pragma codesize(push, 100) /* (as -O: its bank's functions fit with -Oi) */
#endif
void gfx_actor_draw(void) {
	if (gfx_capSkip) return;
	if (ncalls == NUM_ACTORS || gfx_actor.n > NUM_LIMBS) { /* (never: an actor at most once a tick; its limbs) */
		gfx_st.overflow++;
		return;
	}
	if (!ncalls) callAt = 0;
	BIG_PUT16(BIG_CALLS, callAt, &gfx_actor, CALL_HEAD + gfx_actor.n * sizeof(GfxCel));
	callAt += sizeof(GfxActor);
	ncalls++;
}
#ifdef __CC65__
#pragma codesize(pop)
#endif

#if defined(CTIME) && defined(__CC65__)
void __fastcall__ ce(u8 i);
#endif
void gfx_actors_done(void) {
	static u16 at; /* (statics: cc65 reaches them without its stack helpers; at: in BIG_CALLS' 64 KB) */
	static u8 i, k;
#if defined(CTIME) && defined(__CC65__)
	ce(12);
#endif
#define c acGc
	for (i = 0, at = 0; i < ncalls; i++, at += sizeof(GfxActor)) {
		BIG_GET16(BIG_CALLS, at, &gfx_actor, sizeof(GfxActor)); /* (the cels not drawn: whatever is there) */
		gfx_actor_begin();
		celCost = 0;
		if (inActor && gfx_actor.n && ncels < MAX_CELS) { /* (once: where its first cel would look it up) */
			celCost = res_get(RT_COSTUME, gfx_actor.costume);
			celCostSize = res_size;
		}
#if defined(CTIME) && defined(__CC65__)
		ce(22);
#endif
		for (k = 0, c = gfx_actor.cel; k < gfx_actor.n; k++, c++)
			gfx_actor_cel();
#if defined(CTIME) && defined(__CC65__)
		ce(23);
#endif
		gfx_actor_end();
	}
	ncalls = 0;
}
#undef c

/* game pixel x of the left half of multicolour pixel i of a placed cel */
static int cel_left(const CelRef *c, int i) {
	if (c->dir > 0) return c->x0 + 2 * i;
	return c->x0 - 2 * i - 1;
}

#ifdef __CC65__
/* (gfx_actor_end's extent and its cels' walk: as_aend's too) */
static int aeMinx, aeMaxx, aeMiny, aeMaxy;
static const CelRef *aeC;
static u8 aeN;
/* gfx_actor_end's walk of the cels in assembly */
#pragma optimize(push, off)
static void as_aend(void) {
	/* gfx_actor_end's cels (the C under #else): aeN cels from aeC; l (ptr3), r (ptr4), t (sreg) as the C's; */
	/* minx .. maxy in aeMinx .. aeMaxy */
	__asm__("lda %v", aeC);
	__asm__("sta ptr1");
	__asm__("lda %v+1", aeC);
	__asm__("sta ptr1+1");
	__asm__("lda %v", aeN);
	__asm__("bne %g", ae_cel);
	__asm__("jmp %g", ae_done);
ae_cel:
	__asm__("ldy #%b", (u8)(offsetof(CelRef, w)));
	__asm__("lda (ptr1),y");
	__asm__("sec");
	__asm__("sbc #1");
	__asm__("sta tmp1");
	__asm__("lda #0");
	__asm__("sbc #0");
	__asm__("sta tmp2");
	__asm__("asl tmp1");
	__asm__("rol tmp2");
	/* (tmp1, tmp2: 2 * (w - 1)) */
	__asm__("ldy #%b", (u8)(offsetof(CelRef, x0)));
	__asm__("lda (ptr1),y");
	__asm__("sta ptr3");
	__asm__("iny");
	__asm__("lda (ptr1),y");
	__asm__("sta ptr3+1");
	__asm__("ldy #%b", (u8)(offsetof(CelRef, dir)));
	__asm__("lda (ptr1),y");
	__asm__("beq %g", ae_neg);
	__asm__("bmi %g", ae_neg);
	/* dir > 0: l = x0, r = x0 + 2 * (w - 1) */
	__asm__("lda ptr3");
	__asm__("clc");
	__asm__("adc tmp1");
	__asm__("sta ptr4");
	__asm__("lda ptr3+1");
	__asm__("adc tmp2");
	__asm__("sta ptr4+1");
	__asm__("jmp %g", ae_lr);
	/* l = x0 - 1, r = x0 - 2 * (w - 1) - 1 (= l - 2 * (w - 1)) */
ae_neg:
	__asm__("lda ptr3");
	__asm__("sec");
	__asm__("sbc #1");
	__asm__("sta ptr3");
	__asm__("bcs %g", ae_n1);
	__asm__("dec ptr3+1");
ae_n1:
	__asm__("lda ptr3");
	__asm__("sec");
	__asm__("sbc tmp1");
	__asm__("sta ptr4");
	__asm__("lda ptr3+1");
	__asm__("sbc tmp2");
	__asm__("sta ptr4+1");
	/* l > r: swapped */
ae_lr:
	__asm__("lda ptr4");
	__asm__("cmp ptr3");
	__asm__("lda ptr4+1");
	__asm__("sbc ptr3+1");
	__asm__("bvc %g", ae_v1);
	__asm__("eor #$80");
ae_v1:
	__asm__("bpl %g", ae_j2);
	__asm__("ldx ptr3");
	__asm__("lda ptr4");
	__asm__("sta ptr3");
	__asm__("stx ptr4");
	__asm__("ldx ptr3+1");
	__asm__("lda ptr4+1");
	__asm__("sta ptr3+1");
	__asm__("stx ptr4+1");
ae_j2:
	__asm__("lda ptr3");
	__asm__("cmp %v", aeMinx);
	__asm__("lda ptr3+1");
	__asm__("sbc %v+1", aeMinx);
	__asm__("bvc %g", ae_v3);
	__asm__("eor #$80");
ae_v3:
	__asm__("bpl %g", ae_j4);
	__asm__("lda ptr3");
	__asm__("sta %v", aeMinx);
	__asm__("lda ptr3+1");
	__asm__("sta %v+1", aeMinx);
ae_j4:
	__asm__("lda %v", aeMaxx);
	__asm__("cmp ptr4");
	__asm__("lda %v+1", aeMaxx);
	__asm__("sbc ptr4+1");
	__asm__("bvc %g", ae_v5);
	__asm__("eor #$80");
ae_v5:
	__asm__("bpl %g", ae_j6);
	__asm__("lda ptr4");
	__asm__("sta %v", aeMaxx);
	__asm__("lda ptr4+1");
	__asm__("sta %v+1", aeMaxx);
ae_j6:
	/* y0 < miny; t = y0 + h - 1 > maxy */
	__asm__("ldy #%b", (u8)(offsetof(CelRef, y0)));
	__asm__("lda (ptr1),y");
	__asm__("sta tmp1");
	__asm__("iny");
	__asm__("lda (ptr1),y");
	__asm__("sta tmp2");
	__asm__("lda tmp1");
	__asm__("cmp %v", aeMiny);
	__asm__("lda tmp1+1");
	__asm__("sbc %v+1", aeMiny);
	__asm__("bvc %g", ae_v7);
	__asm__("eor #$80");
ae_v7:
	__asm__("bpl %g", ae_j8);
	__asm__("lda tmp1");
	__asm__("sta %v", aeMiny);
	__asm__("lda tmp1+1");
	__asm__("sta %v+1", aeMiny);
ae_j8:
	__asm__("ldy #%b", (u8)(offsetof(CelRef, h)));
	__asm__("lda (ptr1),y");
	__asm__("clc");
	__asm__("adc tmp1");
	__asm__("sta sreg");
	__asm__("lda tmp2");
	__asm__("adc #0");
	__asm__("sta sreg+1");
	__asm__("lda sreg");
	__asm__("bne %g", ae_t1);
	__asm__("dec sreg+1");
ae_t1:
	__asm__("dec sreg");
	__asm__("lda %v", aeMaxy);
	__asm__("cmp sreg");
	__asm__("lda %v+1", aeMaxy);
	__asm__("sbc sreg+1");
	__asm__("bvc %g", ae_v9);
	__asm__("eor #$80");
ae_v9:
	__asm__("bpl %g", ae_j10);
	__asm__("lda sreg");
	__asm__("sta %v", aeMaxy);
	__asm__("lda sreg+1");
	__asm__("sta %v+1", aeMaxy);
ae_j10:
	__asm__("lda ptr1");
	__asm__("clc");
	__asm__("adc #%b", (u8)(sizeof(CelRef)));
	__asm__("sta ptr1");
	__asm__("bcc %g", ae_c1);
	__asm__("inc ptr1+1");
ae_c1:
	__asm__("dec %v", aeN);
	__asm__("beq %g", ae_done);
	__asm__("jmp %g", ae_cel);
ae_done:
	;
}
#pragma optimize(pop)
#endif
static void gfx_actor_end(void) {
	static ActorRef *a; /* (statics: cc65 reaches them without its stack helpers) */
#ifdef __CC65__
#define minx aeMinx
#define maxx aeMaxx
#define miny aeMiny
#define maxy aeMaxy
#else
	static const CelRef *c;
	static int minx, maxx, miny, maxy, l, r, t;
	static u8 k;
#endif
	minx = 32767, maxx = -32767, miny = 32767, maxy = -32767;
	if (!inActor) return;
	a = curA; /* (&actors[nactors]: gfx_actor_begin's) */
	inActor = 0;
	if (!a->ncels) return;
#ifdef __CC65__
	aeC = &cels[a->cel0], aeN = a->ncels;
	as_aend();
#else
	for (k = 0, c = &cels[a->cel0]; k < a->ncels; k++, c++) {
		/* (cel_left(c, 0) and cel_left(c, c->w - 1)) */
		if (c->dir > 0) l = c->x0, r = c->x0 + 2 * (c->w - 1);
		else l = c->x0 - 1, r = c->x0 - 2 * (c->w - 1) - 1;
		if (l > r) t = l, l = r, r = t;
		if (l < minx) minx = l;
		if (r > maxx) maxx = r;
		if (c->y0 < miny) miny = c->y0;
		t = c->y0 + (int)c->h - 1; /* (cc65 compares "int + u8 - 1 > int" unsigned: the bottom was lost) */
		if (t > maxy) maxy = t;
	}
#endif
	ncels = a->cel0; /* (kept only if the actor is) */
	if (minx > maxx || miny > maxy) return;
	if (miny < 0) miny = 0;
	if (maxy >= a->mainH) maxy = a->mainH - 1;
	if (maxx >= SCREEN_W) maxx = SCREEN_W - 1;
	if (maxy < miny || maxx < minx) return;
	ncels = a->cel0 + a->ncels;
	a->ox = minx;
	a->oy = miny + a->screenB;
	a->w = (int)((unsigned)(maxx - minx) >> 1) + 1; /* (maxx >= minx: / 2 in a shift) */
	a->h = maxy - miny + 1;
#ifdef __CC65__ /* (the fields' names: not the macros) */
#undef miny
#undef maxy
	a->miny = aeMiny, a->maxy = aeMaxy;
#else
	a->miny = miny, a->maxy = maxy;
#endif
	if (a->w > (int)gfx_st.maxActorW) gfx_st.maxActorW = (u16)a->w;
	if (ncels > gfx_st.maxCels) gfx_st.maxCels = ncels;
	gfx_st.actorsKept++;
	nactors++;
}
#ifdef __CC65__
#undef minx
#undef maxx
#endif

/* one cel's data (the costume's cel area, as stored): celBuf */

/* The last costume read from: where its cels are in the REU (crAt), while its disk (crDisk) is in. Its
 * chain stays where it was copied (src/lib/res.c res_reu_at); crDisk 0: none (dirty_all: page 2 is not
 * cleared at the start). */
#ifdef __CC65__
#pragma bss-name(push, "PAGE2BSS")
#endif
static u8 crCost, crDisk, crFl; /* (crFl: res_flushes when crAt was found) */
static u32 crAt;
#ifdef __CC65__
#pragma bss-name(pop)
#endif
static u8 cel_read(const CelRef *c) {
	static u8 hdr[4];
	const u8 *e;
	if (c->cost != crCost || res_disk != crDisk || !crDisk || crFl != res_flushes) {
		e = res_need(RT_COSTUME, c->cost);
		if (!e || c->len > CEL_BUF || !res_read(e, 0, 4, hdr)) return 0;
		if (c->len > gfx_st.maxCelBytes) gfx_st.maxCelBytes = c->len;
		crAt = res_reu_at(e);
		if (!crAt) { /* (not in the REU) */
			crDisk = 0;
			return res_read(e, 4 + RD16(hdr + 2) + c->off, c->len, celBuf);
		}
		crCost = c->cost, crDisk = res_disk, crFl = res_flushes, crAt += 4 + RD16(hdr + 2);
	} else if (c->len > CEL_BUF) {
		return 0;
	} else if (c->len > gfx_st.maxCelBytes) {
		gfx_st.maxCelBytes = c->len;
	}
	res_fetch(crAt + c->off, c->len, celBuf);
	return 1;
}

/* lines [ay0, ay0 + n) and columns [px0, px0 + pw) of actor a's picture (rows of pw multicolour
 * pixels, C64 colours or TRANSP), the cels painted in order, each masked by the room's z-plane where it
 * says so */
static int px0, pw; /* (pic) */
static u8 celFail; /* a cel actor_band could not read */

/* A cel's runs are walked whole once an actor (its first band and slice); where each column's walk
 * stopped is kept in big memory (BIG_CST: a cel's CST_COLS columns of 5 bytes: the data's place, v,
 * the run's lines left, the line), at the band's end in the slice's columns, at its start in the
 * others'. Each later band and slice walks only its own columns, from there to the band's end. */
#define CST_COLS 160 /* (a wider cel is walked whole each time) */
typedef char cst_16[(MAX_CELS - 1) * (u32)(CST_COLS * 5) < 0x10000ul ? 1 : -1]; /* (actor_band's cel offset) */
typedef char cst_fits[MAX_CELS * CST_COLS * 5 <= BIG_CST_SIZE && PIC_W * 5 <= AP_KEY && PIC_W * 5 <= 255 ? 1 : -1];
static u8 cstOk[(MAX_CELS + 7) / 8]; /* (a bit each cel: its columns' places are kept) */
static const u8 bitOf[8] = { 1, 2, 4, 8, 16, 32, 64, 128 };
/* (actor_band's walk; cel_walk's are global: src/p4/cwalk.s walks on the C64) */
static const CelRef *bC;
static const ActorRef *bA;
const u8 *bS, *bEnd;
u8 bV, bLen, bR, bColOk, bRlo, bRhi, bBoff, bOutWin, bHaveMask, bBit, bMrow, bPwb, bCbad, bI, bInS;
static u8 bCw, bChh;
static int bYlo, bYhi, bStrip;
int bPx, bHx;
/* (actor_band's columns of a slice: on the C64 src/p4/cwalk.s cel_cols walks them, from these, in kold
 * while it is free: the columns, the cel's masked flag, the band's masked rows, hx's step, and the
 * screen cells (hx >> 3) whose z-plane strip is in the room, and in the window; bMcol: the column's
 * strip in the window, for cel_mask) */
#define clN kold[0]
#define clM kold[1]
#define clMrow kold[2]
#define clStep kold[3]
#define clLo kold[4]
#define clHi kold[5]
#define clWlo kold[6]
#define clWhi kold[7]
#define bMcol kold[8]
#define clWb kold[9] /* (winX0 - xstart, a byte: bMcol is c less it) */
#define clX0 (*(int *)(kold + 10)) /* (the cel's: hx of its column i is x0 + 2i, or x0 - 1 - 2i: this and step) */
#define clPx0 (*(int *)(kold + 12)) /* (px of its column 0: px of column i is this + i, or - i) */

/* column i: its pixel in the slice (px; inS: it is in the slice), its z-plane strip, its masked rows
 * (on the C64: src/p4/cwalk.s) */
#ifdef __CC65__
void cel_col(void);
#else
static void cel_col(void) {
	bHx = cel_left(bC, bI);
	bPx = ((bHx - bA->ox) >> 1) - px0; /* (hx >= ox: ox is the least of the cels' columns, gfx_actor_end) */
	bInS = bPx >= 0 && bPx < pw;
	bColOk = bInS && bHx >= 0 && bHx < SCREEN_W;
	bHaveMask = 0, bMrow = 0;
	if (bColOk && bC->zbuf && bA->masked) {
		bStrip = bA->xstart + (bHx >> 3); /* (hx >= 0) */
		if (bStrip >= 0 && bStrip < rcW) {
			bOutWin = bStrip < winX0 || bStrip >= winX0 + COLS;
			bMcol = (u8)(bStrip - winX0);
			bBit = 0x80 >> (bHx & 7);
			if (maskH > bYlo) { /* (masked: band rows below min(maskH, yhi)) */
				bMrow = (u8)(bYhi - bYlo);
				if (maskH < bYhi) bMrow = (u8)(maskH - bYlo);
			}
		}
	}
}
#endif

/* the column's band mask (cel_walk wants it first when a pixel is under it) */
void cel_mask(void) {
	BIG_GET16(BIG_WMASK, (u16)bMcol * MASK_STRIDE + bYlo, mbuf, bMrow);
	bHaveMask = 1;
}

/* column i's runs from line r to line stop (the run: v, len lines left; len 0: the next is read at s),
 * its lines in the band painted (cbad: the data ended) */
#ifdef __CC65__
void cel_walk(u8 stop); /* (src/p4/cwalk.s) */
void cel_cols(void);
u8 __fastcall__ cl_clamp(int v);
void __fastcall__ cst_put(u8 *q);
#else
static void cel_walk(u8 stop) {
	static u8 seg, ra, re, brow, nl, nm, j, col;
	static u8 *d;
	while (bR < stop) {
		if (!bLen) {
			if (bS >= bEnd) break;
			j = *bS++;
			bV = j >> 4, bLen = j & 15;
			if (!bLen) {
				if (bS >= bEnd) break;
				bLen = *bS++;
			}
			continue;
		}
		seg = stop - bR;
		if (seg > bLen) seg = bLen;
		if (bV && bColOk) {
			ra = bR, re = bR + seg;
			if (ra < bRlo) ra = bRlo;
			if (re > bRhi) re = bRhi;
			if (ra < re) {
				col = pcol[bV];
				brow = (u8)(ra + bBoff);
				d = rowAt[brow] + (u8)bPx;
				if (bMrow && !bOutWin && !bHaveMask) cel_mask();
				/* rows brow .. brow + nl - 1, the first nm of them masked */
				nl = re - ra, nm = 0;
				if (bMrow > brow) {
					nm = bMrow - brow;
					if (nm > nl) nm = nl;
				}
				for (j = 0; j < nm; j++, brow++, d += bPwb) {
					if (bOutWin) over_limit(); /* (the z-plane was built for another camera) */
					else if (mbuf[brow] & bBit) continue;
					*d = col;
				}
				for (; j < nl; j++, d += bPwb) *d = col;
			}
		}
		bLen -= seg, bR += seg;
	}
	if (bR < stop) bCbad = 1; /* (the data ended) */
}
#endif

/* column i's walk at q (5 bytes) (on the C64: src/p4/cwalk.s) */
#ifndef __CC65__
static void cst_put(u8 *q) {
	q[0] = (u8)(bS - celBuf), q[1] = (u8)((u16)(bS - celBuf) >> 8), q[2] = bV, q[3] = bLen, q[4] = bR;
}
#endif

#ifdef __CC65__
#pragma codesize(push, 100) /* (as -O: its bank's functions fit with -Oi) */
#endif
#ifdef __CC65__
#pragma bss-name(push, "LOWBSS") /* (not from the heap) */
#endif
static u8 abN; /* (ab_setup's n) */
#ifdef __CC65__
#pragma bss-name(pop)
#endif
/* actor_band's setup (once a band and slice; in actor_slices' bank: actor_band's is full) */
static void ab_setup(const ActorRef *ap, int ay0, u8 n, int x0) {
	abN = n;
	/* Each cel's runs (column after column, v and a length) are walked; a run's part in one column is
	 * a segment of lines, and only its lines in the band are visited. What depends on the column alone
	 * (its pixel in the slice, its z-plane strip, the band's mask bytes there: one transfer) is found
	 * once a column. Pixels are painted as one at a time would paint them. (In bytes: the cel's rows
	 * rlo .. rhi - 1 are in the band, cel row r at band row r + boff (mod 256); the column's band rows
	 * below mrow are under the mask.) */
	bA = ap;
	px0 = x0;
	pw = bA->w - x0;
	if (pw > PIC_W) pw = PIC_W;
	bPwb = (u8)pw;
	memset(pic, TRANSP, (u16)pw * n);
	TCE(38)
#ifdef __CC65__
	/* (the two loops below, in assembly: pcol from bA->pal (at its start), y 15 .. 0; rowAt, n of them) */
	__asm__("lda %v", bA);
	__asm__("sta ptr1");
	__asm__("lda %v+1", bA);
	__asm__("sta ptr1+1");
	__asm__("ldy #15");
ab_pc:
	__asm__("lda (ptr1),y");
	__asm__("and #$0F");
	__asm__("tax");
	__asm__("lda %v+%w,x", G, (unsigned)offsetof(Engine, shadowPalette));
	__asm__("and #$0F");
	__asm__("tax");
	__asm__("lda %v,x", ega);
	__asm__("sta %v+%w,y", W, (unsigned)W_PCOL);
	__asm__("dey");
	__asm__("bpl %g", ab_pc);
	__asm__("lda #16");
	__asm__("sta %v", bI);
	TCE(39)
	__asm__("lda %v", abN);
	__asm__("sta tmp1");
	__asm__("lda #<(%v+%w)", W, (unsigned)W_PIC);
	__asm__("ldx #>(%v+%w)", W, (unsigned)W_PIC);
	__asm__("ldy #0");
ab_ra:
	__asm__("sta %v+%w,y", W, (unsigned)W_ROWAT);
	__asm__("pha");
	__asm__("txa");
	__asm__("sta %v+%w+1,y", W, (unsigned)W_ROWAT);
	__asm__("pla");
	__asm__("dec tmp1");
	__asm__("beq %g", ab_rd);
	__asm__("bmi %g", ab_rd);
	__asm__("iny");
	__asm__("iny");
	__asm__("clc");
	__asm__("adc %v", bPwb);
	__asm__("bcc %g", ab_ra);
	__asm__("inx");
	__asm__("jmp %g", ab_ra);
ab_rd:
	__asm__("lda %v", abN); /* (bI as the C leaves it: n, or 1 if n is 0) */
	__asm__("bne %g", ab_rn);
	__asm__("lda #1");
ab_rn:
	__asm__("sta %v", bI);
#else
	for (bI = 0; bI < 16; bI++) pcol[bI] = C64COL(bA->pal[bI]); /* (the actor's colours as C64 ones) */
	TCE(39)
	rowAt[0] = pic;
	for (bI = 1; bI < n; bI++) rowAt[bI] = rowAt[bI - 1] + bPwb;
#endif
	if (!ay0 && !x0) memset(cstOk, 0, sizeof(cstOk)); /* (the actor's first band and slice) */
	TCE(46)
	bYlo = bA->miny + ay0;
	bYhi = bYlo + n;
	if (bYhi > bA->maxy + 1) bYhi = bA->maxy + 1;
#ifdef __CC65__
	/* (cel_cols': the band's masked rows; strip = xstart + c, c = hx >> 3 in 0 .. COLS - 1, is in the
	 * room if lo <= c < hi, in the window if wlo <= c < whi, the bounds clamped to 0 .. COLS) */
	clMrow = 0;
	if (maskH > bYlo) {
		clMrow = (u8)(bYhi - bYlo);
		if (maskH < bYhi) clMrow = (u8)(maskH - bYlo);
	}
	clLo = cl_clamp(-bA->xstart);
	clHi = cl_clamp(rcW - bA->xstart);
	bStrip = winX0 - bA->xstart;
	clWb = (u8)bStrip;
	clWlo = cl_clamp(bStrip);
	clWhi = cl_clamp(bStrip + COLS);
#endif
}
#if defined(CTIME) && defined(__CC65__)
#define ABE(i) ce(i); /* (actor_band by part: 54 its entry, 53 the cel's read, 55 a slice's columns, 51 a whole cel) */
#else
#define ABE(i)
#endif
static void actor_band(void) {
	static u8 k, j, ia, ib, nb, cel;
	static int off, ilo, ihi;
	static u8 *q;
	static u32 at;
	ABE(54)
	for (k = 0; k < bA->ncels; k++) {
		cel = bA->cel0 + k;
		bC = &cels[cel];
		if (bC->y0 + bC->h <= bYlo || bC->y0 >= bYlo + abN) continue;
#ifdef __CC65__
		if (bC->cost == crCost && res_disk == crDisk && crDisk && crFl == res_flushes && bC->len <= gfx_st.maxCelBytes) /* (cel_read's quick case, not in its bank) */
			res_fetch(crAt + bC->off, bC->len, celBuf);
		else
#endif
		if (!cel_read(bC)) {
			celFail = 1;
			continue;
		}
		ABE(53)
		bCw = bC->w, bChh = bC->h;
		off = bC->y0 - bYlo;
		bRlo = 0;
		if (off < 0) bRlo = (u8)-off; /* (< h: the cel reaches the band) */
		off = bYhi - bC->y0;
		if (off <= bRlo) continue; /* (no row in the band: nothing is painted) */
		bRhi = bChh;
		if (off < bChh) bRhi = (u8)off;
		bBoff = (u8)(bC->y0 - bYlo);
		bEnd = celBuf + bC->len;
#ifdef __CC65__
		clStep = 2, clX0 = bC->x0, clM = bC->zbuf && bA->masked;
		if (bC->dir <= 0) clStep = 0xFE, clX0--;
		clPx0 = ((clX0 - bA->ox) >> 1) - px0;
#endif
		at = BIG_CST + (u16)(cel * (u16)(CST_COLS * 5)); /* (16 bits: cst_16) */
		if (cstOk[cel >> 3] & bitOf[cel & 7]) { /* the slice's columns, from where they were left */
			/* (px of column i: off + i, or off - i if mirrored, less px0) */
			if (bC->dir > 0) {
				off = ((bC->x0 - bA->ox) >> 1) - px0;
				ilo = -off, ihi = pw - 1 - off;
			} else {
				off = ((bC->x0 - 1 - bA->ox) >> 1) - px0;
				ilo = off - pw + 1, ihi = off;
			}
			if (ilo < 0) ilo = 0;
			if (ihi >= bCw) ihi = bCw - 1;
			if (ilo > ihi) continue;
			ia = (u8)ilo, ib = (u8)ihi;
#ifndef __CC65__
			for (off = ia - 1; off <= ib + 1; off += ib - ia + 2) /* (the columns beside: not the slice's) */
				if (off >= 0 && off < bCw) {
					bI = (u8)off;
					cel_col();
					if (bInS) {
						fprintf(stderr, "actor_band: cel %u's column %u is in the slice too\n", cel, bI);
						abort();
					}
				}
#endif
			nb = (u8)(ib - ia + 1) * 5;
			big_get(at + ia * 5, cst, nb);
#ifdef __CC65__
			bI = ia;
			cel_col(); /* (column ia's px and hx: cel_cols steps from them) */
			clN = ib - ia + 1;
			cel_cols();
#else
			for (bI = ia, q = cst; ; bI++, q += 5) {
				bS = celBuf + (q[0] | q[1] << 8), bV = q[2], bLen = q[3], bR = q[4];
				cel_col();
#ifndef __CC65__
				if (!bInS || bR > bRlo) {
					fprintf(stderr, "actor_band: column %u of cel %u is not where it was left\n", bI, cel);
					abort();
				}
#endif
				cel_walk(bRhi);
				cst_put(q);
				if (bI == ib) break;
			}
#endif
			big_put(at + ia * 5, cst, nb);
			ABE(55)
			continue;
		}
		/* the whole cel, each column's place kept (in cst, PIC_W at a time) */
		bS = celBuf, bLen = 0, bCbad = 0;
		for (bI = 0, j = 0, q = cst; bI < bCw; bI++) {
			cel_col();
			bR = 0;
			cel_walk(bInS ? bRhi : bRlo);
			if (bCbad) break;
			if (bCw <= CST_COLS) {
				cst_put(q);
				q += 5;
				if (++j == PIC_W) {
					big_put(at, cst, PIC_W * 5);
					at += PIC_W * 5, j = 0, q = cst;
				}
			}
			cel_walk(bChh);
			if (bCbad) break;
		}
		if (j) big_put(at, cst, j * 5);
		if (!bCbad && bCw <= CST_COLS) cstOk[cel >> 3] |= bitOf[cel & 7];
		ABE(51)
	}
}
#ifdef __CC65__
#pragma codesize(pop)
#endif

/* ---- the frame ---- */

typedef struct {
	int x, y;   /* game pixel x, screen y */
	u8 mc, own; /* multicolour sprite, its own colour */
	s8 hw;      /* (its 63 bytes: spr_put / spr_get, by its index) */
} VSprite;
/* a sprite as actor_sprites keeps it (after its slice, SPR_REC bytes): its state (SR_NONE: not kept,
 * SR_EMPTY: no pixel, SR_PACKED), its own colour, its 63 bytes */
#define SPR_REC 65
enum { SR_NONE, SR_EMPTY, SR_PACKED };
static u8 srec[SPR_REC];
#define sdata (srec + 2)
static VSprite vs[MAX_VS];
/* The actors' slices in big memory (BIG_APIC): this compose's buffer (apBase), where each actor's
 * begin and whether they all fit. An actor whose key (its ActorRef but cel0, its cels, the z-plane's
 * generation) is that of one in the last compose has the same slices, colour counts and overflows:
 * they are copied from the last buffer, not made again. The keys are in big memory (BIG_APKEYS:
 * AP_KEY bytes each: the key, then 16 counts and the overflows, u16 each). A slice: its pixels, its
 * halves' colour counts (32 bytes), each half's sprite (SPR_REC); the sprite, kept if no cover was
 * under it, is the same again while the actor and the shared colours are (actor_sprites). */
static u32 apAt, apBase;
static u16 apBase16; /* (apBase's offset in BIG_APIC's 64 KB) */
typedef char apic_64k[(u16)BIG_APIC == 0 && 2 * BIG_APIC_SIZE <= 0x10000UL ? 1 : -1];
#ifndef __CC65__
u32 big16(u32 region, u32 off) {
	if ((region & 0xFFFF) + off > 0xFFFF) {
		fprintf(stderr, "big16: %lx + %lx leaves its 64 KB\n", (unsigned long)region, (unsigned long)off);
		abort();
	}
	return region + off;
}
#endif
static u16 apOff[NUM_ACTORS];
static u8 apKept[NUM_ACTORS], apSame[NUM_ACTORS]; /* (apSame: its slices and sprites copied from the last buffer;
 * 2: from the last compose's actor of the same index) */
typedef struct {
	u16 off, size, hash;
	u8 len;
} ApRec;
static ApRec apRec[2][NUM_ACTORS];
static u8 apSet;
static u8 nvs, lastMc1, lastMc2;
/* each actor's packed sprite records in this compose's buffer: the colour pair they were packed for
 * (mc1 | mc2 << 4; PAIR_NONE: none, as the two always differ), and the picture cache entry to give
 * them back to (pc_make; 0xFF none) */
#define PAIR_NONE 0xFF
static u8 apPair[NUM_ACTORS];
static u8 apEnt[NUM_ACTORS];
static u8 apVs[NUM_ACTORS]; /* each actor's first sprite in vs (actor_sprites; compose_paint) */
/* The sprite blocks keep their bytes from compose to compose: while this compose's actors and their
 * sprites are, from the first, the last compose's again (the same number of actors, sprites before
 * them, each actor's kept sprites taken as they were from the last compose's actor of the same
 * index), each sprite goes to the block it went to then, which holds its bytes (actor_sprites).
 * sprSyncN 0xFF: the blocks are not known (dirty_all, which gfx_load calls first: page 2 is not
 * cleared at the start). */
#ifdef __CC65__
#pragma bss-name(push, "PAGE2BSS")
#endif
static u8 sprSyncN, sprSyncF, sync; /* (sync: actor_sprites') */
#ifdef __CC65__
#pragma bss-name(pop)
#endif

/* the actors' multicolour sprites, front to back */
typedef char pic_w_is_two_sprites[PIC_W == 2 * SPR_W ? 1 : -1]; /* (actor_sprites) */
#ifdef __CC65__
/* (actor_sprites' pixel loops on the C64: src/p4/spx.s) */
extern u8 *spx_p, *spx_d;
#pragma zpsym("spx_p")
#pragma zpsym("spx_d")
extern u8 spx_stride, spx_nx, spx_ny, spx_cnt[16], spx_bits[16];
u8 spx_count(void);
void spx_pack(void);
void spx_tables(void);
#define cnt spx_cnt
#define bits spx_bits
#endif

#ifndef __CC65__
static unsigned pclPacked[NUM_ACTORS], pclCovered[NUM_ACTORS]; /* (PCLOG: pc_make's) */
#endif

#ifdef __CC65__
/* actor_sprites on the C64: its sprite loops in assembly (as_actor, from its C below), the transfers
 * and the rare paths in C (as_*: no arguments, the state in these statics) */
static const ActorRef *asA;
static int asW, asH, asOx, asOy, asGy0, asAx0, asSy0, asLo, asHi;
static u8 asGc, asNy, asNx, asCv, asSame, asLoaded, asHaveHc, asAny, asOwn, asBitsOwn, asKept, asMc1, asMc2,
          asR0, asR1, asC0, asC1;
static u16 asAt, asSat, asRat, asPwny;
static u16 actor_slices(const ActorRef *a, u16 *acnt);
static void as_band(void) {
	actor_slices(asA, 0); /* (ab_setup) */
	actor_band();
	asHaveHc = 0, asLoaded = 1;
}
static void as_get_srec(void) { BIG_GET16(BIG_APIC, apBase16 + asRat, srec, sync ? 2 : SPR_REC); }
static void as_load(void) {
	BIG_GET16(BIG_APIC, apBase16 + asSat, pic, asPwny);
	BIG_GET16(BIG_APIC, apBase16 + asSat + asPwny, sHc, sizeof(sHc)); /* (its halves' counts) */
	asHaveHc = 1, asLoaded = 1;
}
static void as_put1(void) { BIG_PUT16(BIG_APIC, apBase16 + asRat, srec, 1); }
static void as_putrec(void) { BIG_PUT16(BIG_APIC, apBase16 + asRat, srec, SPR_REC); }
static void as_spr_put(void) { spr_put(nvs, sdata); }
static void as_count_cv(void) { /* (covered: each pixel looked at; those under text or a box made transparent) */
	static u8 *vp, y, x, v;
	static int sy;
	memset(cnt, 0, sizeof(cnt));
	asAny = 0;
	vp = pic + asAx0 - px0;
	for (y = 0; y < asNy; y++, vp += (u8)pw) {
		sy = asSy0 + y;
		for (x = 0; x < asNx; x++) {
			v = vp[x];
			if (v == TRANSP) continue;
			if (sy < SCREEN_H && mxs[x] != 0xFF && covered(sy, (asOx + 2 * (asAx0 + x)) >> 1)) {
				vp[x] = TRANSP;
				continue;
			}
			cnt[v]++;
			asAny = 1;
		}
	}
}
#pragma optimize(push, off) /* (the optimizer rewrites inline assembly) */
static void as_vsp(void) { /* (ptr1 = &vs[nvs], its x, y and mc set) */
	/* ptr1 = &vs[nvs], its x, y and mc set */
	__asm__("lda %v", nvs);
	__asm__("sta tmp1");
	__asm__("lda #0");
	__asm__("sta ptr1+1");
	__asm__("lda tmp1");
	__asm__("asl a");
	__asm__("rol ptr1+1");
	__asm__("asl a");
	__asm__("rol ptr1+1");
	__asm__("asl a");
	__asm__("rol ptr1+1");
	__asm__("sec");
	__asm__("sbc tmp1");
	__asm__("sta ptr1");
	__asm__("lda ptr1+1");
	__asm__("sbc #0");
	__asm__("sta ptr1+1");
	__asm__("clc");
	__asm__("lda ptr1");
	__asm__("adc #<%v", vs);
	__asm__("sta ptr1");
	__asm__("lda ptr1+1");
	__asm__("adc #>%v", vs);
	__asm__("sta ptr1+1");
	__asm__("ldy #%b", (u8)(offsetof(VSprite, x)));
	__asm__("lda %v", asLo);
	__asm__("sta (ptr1),y");
	__asm__("iny");
	__asm__("lda %v+1", asLo);
	__asm__("sta (ptr1),y");
	__asm__("ldy #%b", (u8)(offsetof(VSprite, y)));
	__asm__("lda %v", asSy0);
	__asm__("sta (ptr1),y");
	__asm__("iny");
	__asm__("lda %v+1", asSy0);
	__asm__("sta (ptr1),y");
	__asm__("ldy #%b", (u8)(offsetof(VSprite, mc)));
	__asm__("lda #1");
	__asm__("sta (ptr1),y");
}
static void as_spxp(void) { /* (spx_p = pic + ax0 - px0; spx_stride, spx_nx, spx_ny) */
	/* spx_p = pic + ax0 - px0; spx_stride, spx_nx, spx_ny */
	__asm__("sec");
	__asm__("lda %v", asAx0);
	__asm__("sbc %v", px0);
	__asm__("clc");
	__asm__("adc #<(%v+%w)", W, (unsigned)(AS_PIC + 0));
	__asm__("sta %v", spx_p);
	__asm__("lda #>(%v+%w)", W, (unsigned)(AS_PIC + 0));
	__asm__("adc #0");
	__asm__("sta %v+1", spx_p);
	__asm__("lda %v", pw);
	__asm__("sta %v", spx_stride);
	__asm__("lda %v", asNx);
	__asm__("sta %v", spx_nx);
	__asm__("lda %v", asNy);
	__asm__("sta %v", spx_ny);
}
static void as_actor(void) { /* (one actor's sprites) */
	/* one actor's sprites (actor_sprites' loops; the state in the as* statics) */
	__asm__("lda #0");
	__asm__("sta %v", asGy0);
	__asm__("sta %v+1", asGy0);
	/* while (gy0 < ah) */
as_gy:
	__asm__("lda %v", asGy0);
	__asm__("cmp %v", asH);
	__asm__("lda %v+1", asGy0);
	__asm__("sbc %v+1", asH);
	__asm__("bvc %g", as_gy1);
	__asm__("eor #$80");
as_gy1:
	__asm__("bmi %g", as_gy2);
	__asm__("jmp %g", as_done);
as_gy2:
	__asm__("lda #0");
	__asm__("sta %v", asGc);
	__asm__("sta %v", asAx0);
	__asm__("sta %v+1", asAx0);
	/* while (ax0 < aw) */
as_gc:
	__asm__("lda %v", asAx0);
	__asm__("cmp %v", asW);
	__asm__("lda %v+1", asAx0);
	__asm__("sbc %v+1", asW);
	__asm__("bvc %g", as_gc1);
	__asm__("eor #$80");
as_gc1:
	__asm__("bmi %g", as_gc2);
	__asm__("jmp %g", as_gynext);
as_gc2:
	__asm__("lda %v", asGc);
	__asm__("and #1");
	__asm__("beq %g", as_slice);
	__asm__("clc");
	__asm__("lda %v", asRat);
	__asm__("adc #%b", (u8)(SPR_REC));
	__asm__("sta %v", asRat);
	__asm__("bcc %g", as_rt1);
	__asm__("inc %v+1", asRat);
as_rt1:
	__asm__("jmp %g", as_nx);
	/* a slice: ny = min(ah - gy0, SPR_H) */
as_slice:
	__asm__("sec");
	__asm__("lda %v", asH);
	__asm__("sbc %v", asGy0);
	__asm__("sta tmp1");
	__asm__("lda %v+1", asH);
	__asm__("sbc %v+1", asGy0);
	__asm__("bne %g", as_ny21);
	__asm__("lda tmp1");
	__asm__("cmp #%b", (u8)(SPR_H));
	__asm__("bcc %g", as_ny1);
as_ny21:
	__asm__("lda #%b", (u8)(SPR_H));
as_ny1:
	__asm__("sta %v", asNy);
	__asm__("lda %v", asKept);
	__asm__("bne %g", as_kept);
	__asm__("jsr %v", as_band);
	__asm__("jmp %g", as_nx);
	/* px0 = ax0, pw = min(aw - px0, PIC_W), sat = at, pwny = pw * ny */
as_kept:
	__asm__("lda %v", asAx0);
	__asm__("sta %v", px0);
	__asm__("lda %v+1", asAx0);
	__asm__("sta %v+1", px0);
	__asm__("sec");
	__asm__("lda %v", asW);
	__asm__("sbc %v", asAx0);
	__asm__("sta tmp1");
	__asm__("lda %v+1", asW);
	__asm__("sbc %v+1", asAx0);
	__asm__("bne %g", as_pw24);
	__asm__("lda tmp1");
	__asm__("cmp #%b", (u8)(PIC_W));
	__asm__("bcc %g", as_pw1);
as_pw24:
	__asm__("lda #%b", (u8)(PIC_W));
as_pw1:
	__asm__("sta %v", pw);
	__asm__("lda #0");
	__asm__("sta %v+1", pw);
	__asm__("lda %v", asAt);
	__asm__("sta %v", asSat);
	__asm__("lda %v+1", asAt);
	__asm__("sta %v+1", asSat);
	__asm__("lda #0");
	__asm__("sta %v", asPwny);
	__asm__("sta %v+1", asPwny);
	__asm__("ldx %v", asNy);
	__asm__("beq %g", as_mul2);
as_mul1:
	__asm__("clc");
	__asm__("lda %v", asPwny);
	__asm__("adc %v", pw);
	__asm__("sta %v", asPwny);
	__asm__("bcc %g", as_mul3);
	__asm__("inc %v+1", asPwny);
as_mul3:
	__asm__("dex");
	__asm__("bne %g", as_mul1);
	/* at += pwny + sizeof(sHc); rat = at; at += pw > SPR_W ? 2 SPR_REC : SPR_REC; loaded = 0 */
as_mul2:
	__asm__("clc");
	__asm__("lda %v", asAt);
	__asm__("adc %v", asPwny);
	__asm__("sta %v", asAt);
	__asm__("lda %v+1", asAt);
	__asm__("adc %v+1", asPwny);
	__asm__("sta %v+1", asAt);
	__asm__("clc");
	__asm__("lda %v", asAt);
	__asm__("adc #%b", (u8)(sizeof(W.a.hc)));
	__asm__("sta %v", asAt);
	__asm__("sta %v", asRat);
	__asm__("lda %v+1", asAt);
	__asm__("adc #0");
	__asm__("sta %v+1", asAt);
	__asm__("sta %v+1", asRat);
	__asm__("lda #%b", (u8)(SPR_REC));
	__asm__("ldx %v", pw);
	__asm__("cpx #%b", (u8)(SPR_W + 1));
	__asm__("bcc %g", as_rec1);
	__asm__("lda #%b", (u8)(2 * SPR_REC));
as_rec1:
	__asm__("clc");
	__asm__("adc %v", asAt);
	__asm__("sta %v", asAt);
	__asm__("bcc %g", as_rec2);
	__asm__("inc %v+1", asAt);
as_rec2:
	__asm__("lda #0");
	__asm__("sta %v", asLoaded);
	/* nx = min(aw - ax0, SPR_W) */
as_nx:
	__asm__("sec");
	__asm__("lda %v", asW);
	__asm__("sbc %v", asAx0);
	__asm__("sta tmp1");
	__asm__("lda %v+1", asW);
	__asm__("sbc %v+1", asAx0);
	__asm__("bne %g", as_nx12);
	__asm__("lda tmp1");
	__asm__("cmp #%b", (u8)(SPR_W));
	__asm__("bcc %g", as_nx1);
as_nx12:
	__asm__("lda #%b", (u8)(SPR_W));
as_nx1:
	__asm__("sta %v", asNx);
	/* sy0 = aoy + gy0 */
	__asm__("clc");
	__asm__("lda %v", asOy);
	__asm__("adc %v", asGy0);
	__asm__("sta %v", asSy0);
	__asm__("lda %v+1", asOy);
	__asm__("adc %v+1", asGy0);
	__asm__("sta %v+1", asSy0);
	/* lo = aox + 2 ax0; hi = lo + 2 (nx - 1) */
	__asm__("lda %v", asAx0);
	__asm__("asl a");
	__asm__("sta tmp1");
	__asm__("lda %v+1", asAx0);
	__asm__("rol a");
	__asm__("sta tmp2");
	__asm__("clc");
	__asm__("lda %v", asOx);
	__asm__("adc tmp1");
	__asm__("sta %v", asLo);
	__asm__("lda %v+1", asOx);
	__asm__("adc tmp2");
	__asm__("sta %v+1", asLo);
	__asm__("ldx %v", asNx);
	__asm__("dex");
	__asm__("txa");
	__asm__("asl a");
	__asm__("clc");
	__asm__("adc %v", asLo);
	__asm__("sta %v", asHi);
	__asm__("lda %v+1", asLo);
	__asm__("adc #0");
	__asm__("sta %v+1", asHi);
	/* the cover */
	__asm__("lda #0");
	__asm__("sta %v", asCv);
	__asm__("lda %v+1", asSy0);
	__asm__("bpl %g", as_cv0);
	__asm__("lda #1");
	__asm__("sta %v", asCv);
	__asm__("jmp %g", as_mxs);
	/* sy0 < SCREEN_H (sy0 >= 0 here) */
as_cv0:
	__asm__("bne %g", as_cvno);
	__asm__("lda %v", asSy0);
	__asm__("cmp #%b", (u8)(SCREEN_H));
	__asm__("bcs %g", as_cvno);
	__asm__("lda %v+1", asHi);
	__asm__("bmi %g", as_cvno);
	/* lo < 2 MCW (signed) */
	__asm__("lda %v", asLo);
	__asm__("cmp #<%w", (unsigned)(2 * MCW));
	__asm__("lda %v+1", asLo);
	__asm__("sbc #>%w", (unsigned)(2 * MCW));
	__asm__("bvc %g", as_cv1);
	__asm__("eor #$80");
as_cv1:
	__asm__("bmi %g", as_cv2);
as_cvno:
	__asm__("jmp %g", as_mxs);
	/* r0 = sy0 >> 3; r1 = min(sy0 + ny - 1, SCREEN_H - 1) >> 3 */
as_cv2:
	__asm__("lda %v", asSy0);
	__asm__("lsr a");
	__asm__("lsr a");
	__asm__("lsr a");
	__asm__("sta %v", asR0);
	__asm__("lda %v", asSy0);
	__asm__("clc");
	__asm__("adc %v", asNy);
	__asm__("sec");
	__asm__("sbc #1");
	__asm__("bcs %g", as_cv3);
	__asm__("lda #$FF");
as_cv3:
	__asm__("cmp #%b", (u8)(SCREEN_H));
	__asm__("bcc %g", as_cv4);
	__asm__("lda #%b", (u8)(SCREEN_H - 1));
as_cv4:
	__asm__("lsr a");
	__asm__("lsr a");
	__asm__("lsr a");
	__asm__("sta %v", asR1);
	/* c0 = lo > 0 ? lo >> 3 : 0 */
	__asm__("lda #0");
	__asm__("sta %v", asC0);
	__asm__("lda %v+1", asLo);
	__asm__("bmi %g", as_cv5);
	__asm__("lda %v", asLo);
	__asm__("ora %v+1", asLo);
	__asm__("beq %g", as_cv5);
	__asm__("lda %v+1", asLo);
	__asm__("lsr a");
	__asm__("sta tmp2");
	__asm__("lda %v", asLo);
	__asm__("ror a");
	__asm__("lsr tmp2");
	__asm__("ror a");
	__asm__("lsr tmp2");
	__asm__("ror a");
	__asm__("sta %v", asC0);
	/* c1 = hi < 2 MCW ? hi >> 3 : (2 MCW - 1) >> 3 */
as_cv5:
	__asm__("lda #%b", (u8)((2 * MCW - 1) >> 3));
	__asm__("sta %v", asC1);
	__asm__("lda %v", asHi);
	__asm__("cmp #<%w", (unsigned)(2 * MCW));
	__asm__("lda %v+1", asHi);
	__asm__("sbc #>%w", (unsigned)(2 * MCW));
	__asm__("bcs %g", as_cv6);
	__asm__("lda %v+1", asHi);
	__asm__("lsr a");
	__asm__("sta tmp2");
	__asm__("lda %v", asHi);
	__asm__("ror a");
	__asm__("lsr tmp2");
	__asm__("ror a");
	__asm__("lsr tmp2");
	__asm__("ror a");
	__asm__("sta %v", asC1);
	/* ptr1 = &cov[r0][0] */
as_cv6:
	__asm__("lda #0");
	__asm__("sta ptr1+1");
	__asm__("lda %v", asR0);
	__asm__("asl a");
	__asm__("asl a");
	__asm__("adc %v", asR0);
	__asm__("asl a");
	__asm__("rol ptr1+1");
	__asm__("asl a");
	__asm__("rol ptr1+1");
	__asm__("asl a");
	__asm__("rol ptr1+1");
	__asm__("clc");
	__asm__("adc #<%v", cov);
	__asm__("sta ptr1");
	__asm__("lda ptr1+1");
	__asm__("adc #>%v", cov);
	__asm__("sta ptr1+1");
	__asm__("ldx %v", asR0);
as_cv7:
	__asm__("cpx %v", asR1);
	__asm__("beq %g", as_cv8);
	__asm__("bcs %g", as_mxs);
as_cv8:
	__asm__("ldy %v", asC0);
as_cv9:
	__asm__("lda (ptr1),y");
	__asm__("bne %g", as_cvyes);
	__asm__("cpy %v", asC1);
	__asm__("iny");
	__asm__("bcc %g", as_cv9);
	__asm__("clc");
	__asm__("lda ptr1");
	__asm__("adc #%b", (u8)(COLS));
	__asm__("sta ptr1");
	__asm__("bcc %g", as_cv10);
	__asm__("inc ptr1+1");
as_cv10:
	__asm__("inx");
	__asm__("jmp %g", as_cv7);
as_cvyes:
	__asm__("lda #1");
	__asm__("sta %v", asCv);
	/* cv: each pixel's cell column (sy = lo + 2 x: 0xFF unless 0 <= sy < 2 MCW) */
as_mxs:
	__asm__("lda %v", asCv);
	__asm__("beq %g", as_same);
	__asm__("lda %v", asLo);
	__asm__("sta tmp1");
	__asm__("lda %v+1", asLo);
	__asm__("sta tmp2");
	__asm__("ldx #0");
as_mx1:
	__asm__("cpx %v", asNx);
	__asm__("bcs %g", as_same);
	__asm__("lda #$FF");
	__asm__("ldy tmp2");
	__asm__("bmi %g", as_mx3);
	__asm__("pha");
	__asm__("lda tmp1");
	__asm__("cmp #<%w", (unsigned)(2 * MCW));
	__asm__("lda tmp2");
	__asm__("sbc #>%w", (unsigned)(2 * MCW));
	__asm__("pla");
	__asm__("bcs %g", as_mx3);
	__asm__("lda tmp2");
	__asm__("lsr a");
	__asm__("sta tmp3");
	__asm__("lda tmp1");
	__asm__("ror a");
	__asm__("lsr tmp3");
	__asm__("ror a");
	__asm__("lsr tmp3");
	__asm__("ror a");
as_mx3:
	__asm__("sta %v+%w,x", W, (unsigned)(AS_MXS + 0));
	__asm__("clc");
	__asm__("lda tmp1");
	__asm__("adc #2");
	__asm__("sta tmp1");
	__asm__("bcc %g", as_mx4);
	__asm__("inc tmp2");
as_mx4:
	__asm__("inx");
	__asm__("jmp %g", as_mx1);
	/* not covered and its pair the same: its kept record */
as_same:
	__asm__("lda %v", asCv);
	__asm__("bne %g", as_make);
	__asm__("lda %v", asSame);
	__asm__("beq %g", as_make);
	__asm__("jsr %v", as_get_srec);
	__asm__("lda %v", srec);
	__asm__("cmp #%b", (u8)(SR_EMPTY));
	__asm__("bne %g", as_sm1);
	__asm__("jmp %g", as_next);
as_sm1:
	__asm__("cmp #%b", (u8)(SR_PACKED));
	__asm__("bne %g", as_make);
	__asm__("lda %v", nvs);
	__asm__("cmp #%b", (u8)(MAX_VS));
	__asm__("bcc %g", as_sm2);
	__asm__("jsr %v", over_limit);
	__asm__("lda #0");
	__asm__("sta %v", sync);
	__asm__("jmp %g", as_next);
as_sm2:
	__asm__("jsr %v", as_vsp);
	__asm__("ldy #%b", (u8)(offsetof(VSprite, own)));
	__asm__("lda %v+1", srec);
	__asm__("sta (ptr1),y");
	__asm__("lda %v", sync);
	__asm__("bne %g", as_sm3);
	__asm__("jsr %v", as_spr_put);
as_sm3:
	__asm__("inc %v", nvs);
	__asm__("jmp %g", as_next);
	/* made again (or not shown) */
as_make:
	__asm__("lda #0");
	__asm__("sta %v", sync);
	__asm__("lda %v", asLoaded);
	__asm__("bne %g", as_mk1);
	__asm__("jsr %v", as_load);
as_mk1:
	__asm__("lda %v", asCv);
	__asm__("bne %g", as_mk4);
	__asm__("lda %v", asHaveHc);
	__asm__("beq %g", as_mk3);
	/* the half's counts, as actor_slices made them */
	__asm__("lda %v", asGc);
	__asm__("and #1");
	__asm__("beq %g", as_mk2);
	__asm__("lda #16");
as_mk2:
	__asm__("tax");
	__asm__("ldy #0");
	__asm__("sty tmp1");
as_mk5:
	__asm__("lda %v+%w,x", W, (unsigned)(AS_HC + 0));
	__asm__("sta %v,y", spx_cnt);
	__asm__("ora tmp1");
	__asm__("sta tmp1");
	__asm__("inx");
	__asm__("iny");
	__asm__("cpy #16");
	__asm__("bne %g", as_mk5);
	__asm__("lda tmp1");
	__asm__("sta %v", asAny);
	__asm__("jmp %g", as_any);
as_mk3:
	__asm__("jsr %v", as_spxp);
	__asm__("jsr %v", spx_count);
	__asm__("sta %v", asAny);
	__asm__("jmp %g", as_any);
as_mk4:
	__asm__("jsr %v", as_count_cv);
	/* none: an empty record (kept) */
as_any:
	__asm__("lda %v", asAny);
	__asm__("bne %g", as_lim);
	__asm__("lda %v", asKept);
	__asm__("bne %g", as_an1);
	__asm__("jmp %g", as_next);
as_an1:
	__asm__("ldx #%b", (u8)(SR_EMPTY));
	__asm__("lda %v", asCv);
	__asm__("beq %g", as_an2);
	__asm__("ldx #%b", (u8)(SR_NONE));
as_an2:
	__asm__("stx %v", srec);
	__asm__("jsr %v", as_put1);
	__asm__("jmp %g", as_next);
as_lim:
	__asm__("lda %v", nvs);
	__asm__("cmp #%b", (u8)(MAX_VS));
	__asm__("bcc %g", as_own);
	__asm__("jsr %v", over_limit);
	__asm__("lda %v", asKept);
	__asm__("bne %g", as_li1);
	__asm__("jmp %g", as_next);
as_li1:
	__asm__("lda #%b", (u8)(SR_NONE));
	__asm__("sta %v", srec);
	__asm__("jsr %v", as_put1);
	__asm__("jmp %g", as_next);
	/* its own colour: the most counted of the others (the first of equals), else mc1 */
as_own:
	__asm__("lda #$FF");
	__asm__("sta %v", asOwn);
	__asm__("ldx #0");
as_ow1:
	__asm__("cpx %v", asMc1);
	__asm__("beq %g", as_ow3);
	__asm__("cpx %v", asMc2);
	__asm__("beq %g", as_ow3);
	__asm__("lda %v,x", spx_cnt);
	__asm__("beq %g", as_ow3);
	__asm__("ldy %v", asOwn);
	__asm__("cpy #$FF");
	__asm__("beq %g", as_ow2);
	__asm__("cmp %v,y", spx_cnt);
	__asm__("beq %g", as_ow3);
	__asm__("bcc %g", as_ow3);
as_ow2:
	__asm__("stx %v", asOwn);
as_ow3:
	__asm__("inx");
	__asm__("cpx #16");
	__asm__("bne %g", as_ow1);
	__asm__("lda %v", asOwn);
	__asm__("cmp #$FF");
	__asm__("bne %g", as_ow4);
	__asm__("lda %v", asMc1);
	__asm__("sta %v", asOwn);
	/* s = &vs[nvs]: x, y, mc, own; sdata cleared */
as_ow4:
	__asm__("jsr %v", as_vsp);
	__asm__("ldy #%b", (u8)(offsetof(VSprite, own)));
	__asm__("lda %v", asOwn);
	__asm__("sta (ptr1),y");
	__asm__("ldx #62");
	__asm__("lda #0");
as_clr:
	__asm__("sta %v+2,x", srec);
	__asm__("dex");
	__asm__("bpl %g", as_clr);
	/* the colours' bits for this own colour */
	__asm__("lda %v", asOwn);
	__asm__("cmp %v", asBitsOwn);
	__asm__("beq %g", as_pack);
	__asm__("ldx #0");
	__asm__("lda %v", asOwn);
	__asm__("sta tmp1");
as_bt1:
	__asm__("lda %v+%w,x", W, (unsigned)(AS_BASEB + 0));
	__asm__("sta %v,x", spx_bits);
	__asm__("ldy tmp1");
	__asm__("lda %v,y", cdist);
	__asm__("cmp %v+%w,x", W, (unsigned)(AS_BASED + 0));
	__asm__("bcs %g", as_bt2);
	__asm__("lda #2");
	__asm__("sta %v,x", spx_bits);
as_bt2:
	__asm__("clc");
	__asm__("lda tmp1");
	__asm__("adc #16");
	__asm__("sta tmp1");
	__asm__("inx");
	__asm__("cpx #16");
	__asm__("bne %g", as_bt1);
	__asm__("jsr %v", spx_tables);
as_pack:
	__asm__("lda %v", asOwn);
	__asm__("sta %v", asBitsOwn);
	__asm__("jsr %v", as_spxp);
	__asm__("lda #<(%v+2)", srec);
	__asm__("sta %v", spx_d);
	__asm__("lda #>(%v+2)", srec);
	__asm__("sta %v+1", spx_d);
	__asm__("jsr %v", spx_pack);
	__asm__("lda %v", asKept);
	__asm__("beq %g", as_pk2);
	__asm__("ldx #%b", (u8)(SR_PACKED));
	__asm__("lda %v", asCv);
	__asm__("beq %g", as_pk1);
	__asm__("ldx #%b", (u8)(SR_NONE));
as_pk1:
	__asm__("stx %v", srec);
	__asm__("lda %v", asOwn);
	__asm__("sta %v+1", srec);
	__asm__("jsr %v", as_putrec);
as_pk2:
	__asm__("jsr %v", as_spr_put);
	__asm__("inc %v", nvs);
	/* the next sprite */
as_next:
	__asm__("inc %v", asGc);
	__asm__("clc");
	__asm__("lda %v", asAx0);
	__asm__("adc #%b", (u8)(SPR_W));
	__asm__("sta %v", asAx0);
	__asm__("bcc %g", as_nx2);
	__asm__("inc %v+1", asAx0);
as_nx2:
	__asm__("jmp %g", as_gc);
as_gynext:
	__asm__("clc");
	__asm__("lda %v", asGy0);
	__asm__("adc #%b", (u8)(SPR_H));
	__asm__("sta %v", asGy0);
	__asm__("bcc %g", as_gy3);
	__asm__("inc %v+1", asGy0);
as_gy3:
	__asm__("jmp %g", as_gy);
as_done:

	;
}
#pragma optimize(pop)
#endif
#ifdef __CC65__
#pragma codesize(push, 100) /* (as -O: -Oi makes it larger than a bank) */
#endif
static void actor_sprites(u8 mc1, u8 mc2) {
#ifdef __CC65__
	static s8 k;
	asMc1 = mc1, asMc2 = mc2;
	asBitsOwn = 0xFF; /* (mc1 and mc2 are new) */
	sync = nactors == sprSyncN && nvs == sprSyncF;
	sprSyncN = nactors, sprSyncF = nvs;
	for (k = nactors - 1; k >= 0; k--) {
		asA = &actors[k];
		asW = asA->w, asH = asA->h, asOx = asA->ox, asOy = asA->oy;
		asAt = apOff[k];
		apVs[k] = nvs;
		asSame = apPair[k] == (mc1 | mc2 << 4); /* (its kept sprites are as they were) */
		if (apSame[k] != 2 || !asSame) sync = 0;
		asKept = apKept[k];
		as_actor();
	}
#else
	/* Each sprite's pixels are looked at once: those under text or a box made transparent in the
	 * slice (its columns are this sprite's alone), the visible ones counted; then they are packed. covered() is asked only where the sprite's cells
	 * have some cover. */
#ifndef __CC65__
	static u8 cnt[16], bits[16];
#endif
	static const u8 *dp, *cp;
	static s8 k;
	static int gc, gy0, sy, sy0, ax0, mx2;
#define lo mx2 /* (the sprite's x: mx2 is free outside the cover's columns) */
#define hi sy  /* (its last pixel's x: sy is free outside the covered pixels' loop) */
	static u8 v, any, own, c, ny, nx, y, x, cv, bitsOwn, haveHc;
#ifndef __CC65__
	static u8 xb, xk, pk, *sd;
#endif
	static u16 at, sat, rat;
	static u8 same, loaded;
	static u8 *vp;
	static u8 r0, r1, c0, c1, rr, cc; /* (cover cells: rows and columns on the screen) */
	static const ActorRef *a;
	static VSprite *s;
	static int aw, ah, aox, aoy; /* (a's, read once: cc65 reaches a's fields through its helpers) */
	static u16 pwny; /* (pw * ny, the slice's pixel bytes) */
	bitsOwn = 0xFF; /* (mc1 and mc2 are new) */
	sync = nactors == sprSyncN && nvs == sprSyncF;
	sprSyncN = nactors, sprSyncF = nvs;
	for (k = nactors - 1; k >= 0; k--) {
		a = &actors[k];
		aw = a->w, ah = a->h, aox = a->ox, aoy = a->oy;
		at = apOff[k];
		apVs[k] = nvs;
		same = apPair[k] == (mc1 | mc2 << 4); /* (its kept sprites are as they were) */
		if (apSame[k] != 2 || !same) sync = 0;
		for (gy0 = 0; gy0 < ah; gy0 += SPR_H)
			for (gc = 0, ax0 = 0; ax0 < aw; gc++, ax0 += SPR_W) {
				if (!(gc & 1)) { /* (a slice: PIC_W, two sprites) */
					ny = (u8)(ah - gy0 < SPR_H ? ah - gy0 : SPR_H);
					if (apKept[k]) { /* the slice the colour count made (read when a sprite is made) */
						px0 = ax0;
						pw = aw - px0 < PIC_W ? aw - px0 : PIC_W;
						sat = at;
						pwny = (u16)pw * ny;
						at += pwny + sizeof(sHc);
						rat = at; /* (its halves' sprites) */
						at += pw > SPR_W ? 2 * SPR_REC : SPR_REC;
						loaded = 0;
					} else {
						ab_setup(a, gy0, ny, ax0);
						actor_band();
						haveHc = 0, loaded = 1;
					}
				} else rat += SPR_REC;
				nx = (u8)(aw - ax0 < SPR_W ? aw - ax0 : SPR_W); /* (ny: the slice's) */
				sy0 = aoy + gy0;
				/* the cover: any cell under the sprite's visible part with some? (its pixels' game x:
				 * mx2 = lo, lo + 2 .. hi; those in 0 .. 2 MCW - 1 are seen, in cells mx2 >> 3: from
				 * 0 or lo >> 3, to (2 MCW - 1) >> 3 or hi >> 3, as 2 MCW is even) */
				cv = 0;
				lo = aox + 2 * ax0; /* (the sprite's x) */
				hi = lo + 2 * (nx - 1);
				if (sy0 < 0) cv = 1; /* (not seen: each pixel asked, as before) */
				else if (sy0 < SCREEN_H && hi >= 0 && lo < 2 * MCW) {
					r0 = (u8)(sy0 >> 3);
					r1 = (u8)((sy0 + ny - 1 < SCREEN_H ? sy0 + ny - 1 : SCREEN_H - 1) >> 3);
					c0 = 0;
					if (lo > 0) c0 = (u8)(lo >> 3);
					c1 = (2 * MCW - 1) >> 3;
					if (hi < 2 * MCW) c1 = (u8)(hi >> 3);
					for (rr = r0, cp = &cov[r0][0]; rr <= r1 && !cv; rr++, cp += COLS)
							for (cc = c0; cc <= c1; cc++)
								if (cp[cc]) {
									cv = 1;
									break;
								}
				}
				if (cv) /* (each pixel's cell column, for covered(): its game x in sy) */
					for (x = 0, sy = lo; x < nx; x++, sy += 2) {
						mxs[x] = 0xFF;
						if (sy >= 0 && sy >> 1 < MCW) mxs[x] = (u8)(sy >> 3);
					}
				if (!cv && same) { /* as it was (in sync: its block has its bytes; its state and colour only) */
					BIG_GET16(BIG_APIC, apBase16 + rat, srec, sync ? 2 : SPR_REC);
					if (srec[0] == SR_EMPTY) continue;
					if (srec[0] == SR_PACKED) {
						if (nvs >= MAX_VS) {
							over_limit();
							sync = 0;
							continue;
						}
						s = &vs[nvs];
						s->x = lo, s->y = sy0, s->mc = 1, s->own = srec[1];
						if (!sync) spr_put(nvs, sdata);
						nvs++;
						continue;
					}
				}
				sync = 0; /* (made again, or not shown: the blocks from here may differ) */
				if (!loaded) {
					BIG_GET16(BIG_APIC, apBase16 + sat, pic, pwny);
					BIG_GET16(BIG_APIC, apBase16 + sat + pwny, sHc, sizeof(sHc)); /* (its halves' counts) */
					haveHc = 1, loaded = 1;
				}
				if (!cv && haveHc) { /* (no cover: the half's counts, as actor_slices made them) */
					memcpy(cnt, sHc + (gc & 1) * 16, 16);
					any = 0;
					for (c = 0; c < 16; c++) any |= cnt[c];
				}
#ifdef __CC65__
				else if (!cv) {
					spx_p = pic + ax0 - px0, spx_stride = (u8)pw, spx_nx = nx, spx_ny = ny;
					any = spx_count();
				}
#endif
				else {
				memset(cnt, 0, sizeof(cnt));
				any = 0;
				vp = pic + ax0 - px0;
				for (y = 0; y < ny; y++, vp += (u8)pw) {
					sy = sy0 + y;
					for (x = 0; x < nx; x++) {
						v = vp[x];
						if (v == TRANSP) continue;
						if (cv && sy < SCREEN_H && mxs[x] != 0xFF && covered(sy, (aox + 2 * (ax0 + x)) >> 1)) {
							vp[x] = TRANSP; /* software masking: text and boxes drawn over the actors */
							continue;
						}
						cnt[v]++;
						any = 1;
					}
				}
				}
				if (!any) {
					if (apKept[k]) {
						srec[0] = SR_EMPTY;
						if (cv) srec[0] = SR_NONE;
						BIG_PUT16(BIG_APIC, apBase16 + rat, srec, 1);
					}
					continue;
				}
				if (nvs >= MAX_VS) {
					over_limit();
					if (apKept[k]) {
						srec[0] = SR_NONE;
						BIG_PUT16(BIG_APIC, apBase16 + rat, srec, 1);
					}
					continue;
				}
				own = 0xFF;
				for (c = 0; c < 16; c++)
					if (c != mc1 && c != mc2 && cnt[c] && (own == 0xFF || cnt[c] > cnt[own])) own = c;
				if (own == 0xFF) own = mc1;
				s = &vs[nvs];
				memset(sdata, 0, 63);
				s->x = lo, s->y = sy0, s->mc = 1, s->own = own;
				/* each colour's nearest of the three (mc1, mc2, own: the first of equals), as the
				 * sprite's 2 bits: own's if nearer than the nearer shared one (baseB, baseD); as the
				 * last sprite's if its own colour is the same. (own is mc1 only if it has no other:
				 * never nearer.) */
				if (own != bitsOwn)
					for (c = 0, dp = &cdist[0][own]; c < 16; c++, dp += 16) {
						bits[c] = baseB[c];
						if (*dp < baseD[c]) bits[c] = 2;
					}
#ifdef __CC65__
				if (bitsOwn != own) spx_tables();
#endif
				bitsOwn = own;
#ifdef __CC65__
				spx_p = pic + ax0 - px0, spx_d = sdata, spx_stride = (u8)pw, spx_nx = nx, spx_ny = ny;
				spx_pack();
#else
				pclPacked[k]++;
				if (cv) pclCovered[k]++;
				vp = pic + ax0 - px0, sd = sdata;
				for (y = 0; y < ny; y++, vp += (u8)pw, sd += 3) /* (a byte: 4 pixels, the first highest) */
					for (x = 0, xb = 0; x < SPR_W; xb++) {
						pk = 0;
						for (xk = 0; xk < 4; xk++, x++) {
							pk <<= 2;
							if (x < nx && (v = vp[x]) != TRANSP) pk |= bits[v];
						}
						sd[xb] = pk;
					}
#endif
				if (apKept[k]) {
					srec[0] = SR_PACKED, srec[1] = own;
					if (cv) srec[0] = SR_NONE;
					BIG_PUT16(BIG_APIC, apBase16 + rat, srec, SPR_REC);
				}
				spr_put(nvs++, sdata);
			}
	}
#endif
}
#ifdef __CC65__
#pragma codesize(pop)
#endif
#undef lo
#undef hi

/* --- the display program: the raster interrupt loom64 runs each frame, as a list of timed register
 * writes (loomrt c64.c). The multiplexer may reuse a hardware sprite only where the handler can
 * rewrite it in time; a (conservative) model of its cost decides that. --- */
#define RASTER0 51    /* raster line of screen line 0 */
#define SPRY0 50      /* sprite Y register of screen line 0 */
#define SPRX0 24      /* sprite X register of screen pixel 0 */
#define FRAME_END 252 /* the end-of-frame writes (first uses, the top background, the music) */
#define T_IRQ 36
#define T_SPRITE 90
#define T_BG 30
#define T_DMA 19
#define T_BAD 43
typedef char av_table_as_cpu_avail[RASTER0 - 3 <= 51 && 247 < RASTER0 + SCREEN_H && 63 - T_DMA - T_BAD >= 1 && FRAME_END < AV_LINES ? 1 : -1]; /* (compose_mux dAv) */

enum { DP_SPRITE, DP_BG = 2, DP_END };
typedef struct {
	int line, deadline; /* deadline: the raster line by whose middle it must be done, -1 none */
	u8 kind, value;     /* value: the background colour */
	s8 hw, vs;          /* vs: the virtual sprite */
} DEntry;
static DEntry dp[MAX_VS + 8];
static u8 ndp;
#ifdef __CC65__
#pragma bss-name(push, "TOPBSS")
#endif
static DEntry splits[3];
#ifdef __CC65__
#pragma bss-name(pop)
#endif
static u8 nsplits;

/* (a raster line's cycles for the handler, cpu_avail, are in compose_mux's table dAv: 63, less T_DMA on
 * the lines the sprites' and the screen's DMA may take, less T_BAD too on a bad line) */

/* builds the frame's program from the sprites' hardware assignment (hw < 0: not shown); 1 if the
 * handler meets every deadline. The entries in order: by line, then deadline (none last), then
 * virtual sprite (all keys differ, so any sort gives loomrt's order). Each sprite's entry waits for
 * the use of the same hardware sprite just above it (each hardware sprite's users are listed first,
 * in index order, so only they are looked at). */
#define NDP (MAX_VS + 8)
#ifndef __CC65__
static u8 dN; /* (dp_build's entries, for dp_make) */
static u8 dp_build_ref(void) {
	/* The entries as arrays (dLn, dDl: none 32767, dVs: -1 for the splits, which are entries 0 ..
	 * nsplits - 1), sorted through dOrd; dp itself is made by dp_make, after the last call (a trial of
	 * compose_mux's needs the handler's verdict alone). The sprites are taken in the order of y (dGy, by
	 * compose_mux; equal y by index), so each hardware sprite's next use (dNx) follows its use just
	 * above; the entries are made in the order of that use's y, so that of their lines: the sort has
	 * little to do. */
	static u8 i, j, k, n, h, m, q, tu, cost, av, kh, kl, th, tlo, last[8];
	static u16 v;
	static s8 hw;
	n = 0;
	for (k = 0; k < nsplits; k++, n++) {
		dLn[n] = splits[k].line, dVs[n] = -1;
		dDl[n] = splits[k].deadline;
		if (dDl[n] < 0) dDl[n] = 32767;
	}
	memset(last, 0xFF, sizeof(last));
	for (q = 0; q < nvs; q++) { /* (dFirst: each sprite is its hardware sprite's first use) */
		i = dGy[q];
		dNx[i] = 0xFF;
		dFirst[i] = 0;
		if ((hw = mHw[i]) < 0) continue;
		h = (u8)hw;
		if (last[h] != 0xFF) dNx[last[h]] = i;
		else dFirst[i] = 1;
		last[h] = i;
	}
	for (q = 0; q < nvs; q++) { /* each later use: after the one just above it */
		i = dGy[q];
		if ((j = dNx[i]) == 0xFF) continue;
		dLn[n] = SPRY0 + mY[i] + 22, dDl[n] = SPRY0 + mY[j], dVs[n] = (s8)j;
		n++;
	}
	for (i = 0; i < nvs; i++) /* the first uses: at the frame's end */
		if (dFirst[i]) {
			dLn[n] = FRAME_END, dDl[n] = 32767, dVs[n] = (s8)i;
			n++;
		}
	/* (the lines and deadlines + 256 as bytes, for byte compares: in order as the ints, -256 up) */
	for (i = 0; i < n; i++) {
		v = (u16)dLn[i] + 256;
		dLnH[i] = (u8)(v >> 8), dLnL[i] = (u8)v;
		v = (u16)dDl[i] + 256;
		dDlH[i] = (u8)(v >> 8), dDlL[i] = (u8)v;
	}
	for (i = 0; i < n; i++) { /* (insertion sort of the indices: by line, then the ints) */
		k = i, kh = dLnH[i], kl = dLnL[i];
		for (j = i; j > 0; j--) {
			m = dOrd[j - 1];
			if (kh > dLnH[m]) break;
			if (kh == dLnH[m]) {
				if (kl > dLnL[m]) break;
				if (kl == dLnL[m] && (dDl[k] > dDl[m] || (dDl[k] == dDl[m] && dVs[k] > dVs[m]))) break;
			}
			dOrd[j] = m;
		}
		dOrd[j] = k;
	}
	dN = n;
	/* the handler: an interrupt at an entry's line (unless still busy), then the entries in order
	 * (each line's cycles: dAv, by compose_mux; a line below 0 or past it has 63). Its line tl + 256 in
	 * th, tlo, from -1; the cycles used of it, tu. */
	th = 0, tlo = 255, tu = 0;
	for (k = 0; k < n; k++) {
		m = dOrd[k];
		cost = T_SPRITE;
		if (m < nsplits) cost = T_BG;
		if (th < dLnH[m] || (th == dLnH[m] && tlo < dLnL[m])) th = dLnH[m], tlo = dLnL[m], tu = 0, cost += T_IRQ;
		for (;;) {
			av = 63;
			if (th == 1) av = dAv[tlo];
			else if (th == 2 && tlo < AV_LINES - 256) av = dAv[256 + tlo];
			av -= tu;
			if (cost <= av) {
				tu += cost;
				break;
			}
			cost -= av, tu = 0;
			if (++tlo == 0) th++;
		}
		/* (a deadline: by the middle of its line; none: 32767, dDlH 0x80) */
		if (dDlH[m] < 0x80 && (th > dDlH[m] || (th == dDlH[m] && tlo >= dDlL[m]))) {
			if (th != dDlH[m] || tlo != dDlL[m]) return 0;
			av = 63;
			if (th == 1) av = dAv[tlo];
			else if (th == 2 && tlo < AV_LINES - 256) av = dAv[256 + tlo];
			if (tu > (u8)(av >> 1)) return 0; /* (2 tu > av) */
		}
	}
	return 1;
}
#endif

/* one pixel line of a cell shows no background (%00) pixels: they take a cell colour equal to bg,
 * or a colour the cell does not use; then $D021 may change while that line is drawn */
/* (its cell, line, background and apply: statics, set by fix_lines) */
static Cell *flC;
static u8 flLine, flBg, flApply;
static u8 fix_line(void) {
	/* (the cell's pixel pairs a byte at a time: u1, u2, u3 have the low bit of each pair of value
	 * 1, 2, 3 set; z of each %00 pair on the line) */
	static u8 slot, y, b, u1, u2, u3, z, bg, apply;
	static u8 *bm;
	static Cell *c;
	c = flC, bg = flBg, apply = flApply;
	slot = 0;
	if ((c->col & 15) == bg) slot = 3;
	else if ((c->scr & 15) == bg) slot = 2;
	else if (c->scr >> 4 == bg) slot = 1;
	bm = c->bm;
	if (!slot) {
		u1 = u2 = u3 = 0;
		for (y = 0; y < 8; y++) {
			b = bm[y];
			u3 |= b & b >> 1;
			u2 |= b >> 1 & ~b;
			u1 |= b & ~(b >> 1);
		}
		if (!(u3 & 0x55)) slot = 3;
		else if (!(u2 & 0x55)) slot = 2;
		else if (!(u1 & 0x55)) slot = 1;
		else return 0;
		if (apply) {
			if (slot == 1) c->scr = (c->scr & 0x0F) | bg << 4;
			else if (slot == 2) c->scr = (c->scr & 0xF0) | bg;
			else c->col = bg;
		}
	}
	if (apply) {
		b = bm[flLine];
		z = ~(b | b >> 1) & 0x55;
		if (slot & 1) b |= z;
		if (slot & 2) b |= z << 1;
		bm[flLine] = b;
	}
	return 1;
}

/* The fixes are made to the rows as composed: a display row the last compose's fixes are in (FX_D)
 * is read from its copy as composed (BIG_UNFIX), unless this compose has fixed it already (FX_NOW);
 * a row no longer fixed is put back from its copy (compose_splits). */
static u8 fx[ROWS]; /* (a row's flags: FX_D, FX_NOW, FX_SPLIT a row the splits' fixes read) */
#define FX_D 1
#define FX_NOW 2 /* (FX_D << 1: compose_splits) */
#define FX_SPLIT 4
#define FX_P 8     /* sprites are painted in it (compose_paint): as it was in BIG_UNPAINT */
#define FX_DONE 16 /* the last compose_paint painted in it (compose_splits keeps neither when it runs) */
/* The splits depend on G.screenB, G.screenH, area_bg's colour and the rows they read only: while
 * those are as last time (spB, spH, spBg; spOk: compose_bitmap has made none of those rows again),
 * last time's fixes are still on the display, and compose_splits keeps them (and its splits). */
static int spB, spH;
static u8 spBg, spOk;
static u16 spBad;

static u16 fix_lines(int y0, u8 bg, u8 apply) {
	u16 bad = 0;
	int y;
	u8 c, r;
	for (y = y0; y < y0 + 2; y++)
		if (y >= 0 && y < SCREEN_H) {
			r = (u8)(y >> 3);
			if ((fx[r] & (FX_D | FX_NOW)) == FX_D) big_get(BIG_UNFIX + (u32)r * sizeof(rowbuf), rowbuf, sizeof(rowbuf));
			else {
				disp_get(r, rowbuf);
				if (apply && !(fx[r] & FX_NOW)) big_put(BIG_UNFIX + (u32)r * sizeof(rowbuf), rowbuf, sizeof(rowbuf));
			}
			flLine = (u8)(y & 7), flBg = bg, flApply = apply;
			for (c = 0, flC = rowbuf; c < COLS; c++, flC++)
				if (!fix_line()) bad++;
			if (apply) {
				disp_put(r, rowbuf);
				fx[r] |= FX_NOW;
			}
		}
	return bad;
}

static u8 area_bg(int y) {
	if (y >= G.screenB && y < G.screenH && G.currentRoom != 0 && haveRc) return rcBg;
	return 0;
}

/* gfx_compose's parts (each fits an overlay bank) */
static u8 firstActorSprite; /* vs: the cursor's, then the actors' from here */

/* A row's paint list: what paint_band paints in it, in its order (the rectangles; each run: its start,
 * length and glyphs; the banner's state and text), 6-byte items and a trailer with the counts, so two
 * equal lists paint the same band. Each row's list from the last compose is in big memory; the new one
 * is compared with it as it is made, and written over it where it differs. */
#define PL_SLOT 1280u
#define PL_UNKNOWN 0xFFFFu
static u16 plLen[ROWS];  /* the stored list's length (PL_UNKNOWN: none, or it did not fit) */
static u8 plBuf[48], plOld[48], plN, plSame, plFits;
static u16 plPos;

static void pl_flush(u8 r) {
	u32 at = BIG_PL + (u16)(r * PL_SLOT) + plPos; /* (ROWS * PL_SLOT: 32000) */
	if (plSame && (plPos + plN > plLen[r] || (big_get(at, plOld, plN), memcmp(plOld, plBuf, plN) != 0))) plSame = 0;
	if (plPos + plN > PL_SLOT) plFits = 0;
	if (!plSame && plFits) big_put(at, plBuf, plN);
	plPos += plN;
	plN = 0;
}

static void pl_item(u8 r, u8 a, u8 b, u8 c, u8 d, u8 e, u8 f) {
	u8 *q = plBuf + plN;
	q[0] = a, q[1] = b, q[2] = c, q[3] = d, q[4] = e, q[5] = f;
	plN += 6;
	if (plN == sizeof(plBuf)) pl_flush(r);
}

/* a glyph's item, without pl_item's arguments (the most items are glyphs) */
static void pl_glyph(u8 r, const Glyph *g) {
	static u8 *q;
	static const Glyph *h;
	h = g;
	q = plBuf + plN;
	q[0] = h->chr, q[1] = h->color, q[2] = h->ls, q[3] = h->vtop, q[4] = (u8)h->y, q[5] = (u8)(h->y >> 8);
	plN += 6;
	if (plN == sizeof(plBuf)) pl_flush(r);
}

/* row r's list; 1 if it equals the last compose's */
static u8 paint_list(u8 r) {
	static const u8 *msg;
	u8 i, k, nr = 0, nu = 0, shown, done;
	int b0 = r * 8;
	const Rect *q;
	const Glyph *g;
	plN = 0, plPos = 0, plSame = plLen[r] != PL_UNKNOWN, plFits = 1;
	for (i = 0; i < nrects; i++) { /* (as paint_band) */
		q = &rects[i];
		if (q->y2 < b0 || q->y1 >= b0 + 8) continue;
		pl_item(r, q->x1, q->x2, q->y1, q->y2, q->color, 0);
		nr++;
	}
	for (i = 0; i < nruns; i++) {
		g = &glyphs[order[runs[i].i]];
		if (g->y + 10 < b0 || g->y - 1 >= b0 + 8) continue;
		pl_item(r, (u8)runs[i].start, (u8)(runs[i].start >> 8), runs[i].j - runs[i].i, 0, 0, 0);
		for (k = runs[i].i; k < runs[i].j; k++) pl_glyph(r, &glyphs[order[k]]);
		nu++;
	}
	shown = (G.paused || G.restartQuery) && b0 + 8 > 80 && b0 < 92;
	msg = 0;
	if (shown) {
		if (G.paused) msg = string_ptr(4);
		else msg = string_ptr(5);
	}
	if (msg) /* its text, to the end mark, in items padded with zeros */
		for (k = 0, done = 0; !done;) {
			static u8 t[6];
			for (i = 0; i < 6; i++) {
				if (!done && msg[k] == 0) done = 1;
				t[i] = 0;
				if (!done) t[i] = msg[k++];
			}
			pl_item(r, t[0], t[1], t[2], t[3], t[4], t[5]);
		}
	pl_item(r, nr, nu, shown, G.paused != 0, G.restartQuery != 0, msg != 0);
	if (plN) pl_flush(r);
	if (plPos != plLen[r]) plSame = 0;
	plLen[r] = PL_UNKNOWN;
	if (plFits) plLen[r] = plPos;
	return plSame;
}

/* every row's list (one call: the lists have an overlay bank of their own) */
static u8 rowSame[ROWS];
static void paint_lists(void) {
	u8 r;
	for (r = 0; r < ROWS; r++) rowSame[r] = paint_list(r);
}

static void dirty_all(void) {
	allDirty = 1;
	muxOk = 0;
	paintN = 0; /* (every row is composed again: FX_P goes) */
	crDisk = 0, pcOk = 0;
	sprSyncN = 0xFF;
	memset(plLen, 0xFF, sizeof(plLen));
}

static Frame lastFrame;
static u8 rowClash[ROWS], covStart[ROWS], covN[ROWS], covFull;

/* the bitmap: the rows of cells, and what covers each cell (cov) */
/* the text laid out and the rows' lists made again only if something changed (the pause's message
 * is shown: always); else every row's list is as it was, and the text is laid out only if a row is
 * painted (laid: it is). (A function of its own: compose_bitmap's bank is full.) */
/* the change marks that may be no change: verb rows cleared (scrDirty 2) whose cells are as shown, and
 * rectangles (TC_RECTS) as the paint lists were made from; cleared if so (again: the same answer) */
static void marks_resolve(void) {
	u8 r, row[COLS / 8];
	for (r = 0; r < ROWS; r++) /* (the rows whose verb cells were cleared: changed if not as shown) */
		if (scrDirty[r] == 2) {
			big_get(BIG_VSHOWN + r * (COLS / 8), row, COLS / 8);
			scrDirty[r] = memcmp(row, vbits[r], COLS / 8) != 0;
		}
	if (textChg == TC_RECTS) { /* (only the rectangles: as the lists were made from?) */
		big_get(BIG_RECTS, row, 1);
		if (row[0] == nrects) {
			for (r = 0; r < nrects; r++) {
				big_get(BIG_RECTS + 1 + r * sizeof(Rect), row, sizeof(Rect));
				if (memcmp(row, &rects[r], sizeof(Rect))) break;
			}
			if (r == nrects) textChg = 0;
		}
	}
}
static void text_prepare(void) {
	marks_resolve();
	TCE(27)
	laid = 0;
	if (textChg || allDirty || G.paused || G.restartQuery || lastPause) {
		laid = 1;
		layout_text();
		TCE(28)
		paint_lists();
		textChg = 0;
		big_put(BIG_RECTS, &nrects, 1);
		big_put(BIG_RECTS + 1, rects, nrects * sizeof(Rect));
	} else {
		memset(rowSame, 1, sizeof(rowSame));
	}
	lastPause = G.paused || G.restartQuery;
}

#define BM W.t.bm
/* cell c's pixels of the band: BM.raw as drawn, BM.keep where drawn (not TRANSP), BM.mb that as a mask
 * (pixel y * 4 + x: bit k & 7 of byte k >> 3), BM.any, BM.all; returns BM.any. bm_merge: the drawn
 * pixels over the decoded cell, BM.px (BM.fr.pal: c64col's colours). (On the C64: src/p4/bmg.s) */
#ifdef __CC65__
typedef char bm_places[offsetof(union compose_w, t.bm.fr.pal) == 2262 && offsetof(union compose_w, t.bm.px) == 2278 &&
                       offsetof(union compose_w, t.bm.keep) == 2310 && offsetof(union compose_w, t.bm.raw) == 2342 &&
                       offsetof(union compose_w, t.bm.mb) == 2374 && offsetof(union compose_w, t.bm.any) == 2383 &&
                       offsetof(union compose_w, t.bm.all) == 2384 && MCW == 160 ? 1 : -1];
u8 __fastcall__ bm_gather(u8 c);
void bm_merge(void);
#else
static u8 bm_gather(u8 c) {
	BM.any = 0, BM.all = 1;
	BM.mb[0] = BM.mb[1] = BM.mb[2] = BM.mb[3] = 0;
	BM.bp = &band[0][c * 4];
	for (BM.k = 0, BM.m = 1, BM.y = 0; BM.y < 8; BM.y++, BM.bp += MCW - 4)
		for (BM.x = 0; BM.x < 4; BM.x++, BM.bp++, BM.k++, BM.m = BM.m << 1 | BM.m >> 7) {
			BM.raw[BM.k] = BM.b = *BM.bp;
			BM.keep[BM.k] = 0;
			if (BM.b != TRANSP) BM.keep[BM.k] = 1, BM.any = 1, BM.mb[BM.k >> 3] |= BM.m;
			else BM.all = 0;
		}
	return BM.any;
}
static void bm_merge(void) {
	static u8 k;
	for (k = 0; k < 32; k++)
		if (BM.keep[k]) BM.px[k] = BM.fr.pal[BM.raw[k] & 15];
}
#endif
/* the frame's layout now (FRAME_MAKE: also key_make's copy, frame_make_k, in its bank: no bank copied
 * in for it) */
#define FRAME_MAKE(name) \
static void name(Frame *f) { \
	u8 i; \
	memset(f, 0, sizeof(Frame)); \
	f->screenB = G.screenB, f->screenH = G.screenH, f->room0 = G.currentRoom != 0; \
	f->roomShown = f->room0 && haveRc && rcRoom == G.roomResource; \
	f->haveRc = haveRc, f->rcBg = rcBg, f->rcH = rcH; \
	for (i = 0; i < 16; i++) f->pal[i] = C64COL(i); \
}
FRAME_MAKE(frame_make_k)

/* ---- the cell cache: a drawn cell's encoding, by what it is made from ----
 * A drawn cell (text, a box over it) is decoded, the band's pixels merged in and encoded again each time
 * its row is composed; most of the time from the same inputs as before (the box under the verbs, text
 * that stays). Its inputs: the cell under it (rowbuf), the band's pixels (BM.raw, which also gives
 * BM.keep), the background, the palette (ccGen: changed with it); cdist is constant. An entry (64
 * bytes in big memory, at the inputs' byte sum mod 128): BM.raw, the cell, bg, ccGen (the key, 45 bytes), then
 * the cell made and its clash. It is read into BM.px, free until cell_decode. */
#ifdef __CC65__
#pragma bss-name(push, "LOWBSS") /* (not from the heap) */
#endif
static u16 ccGen, ccOff; /* (ccOff: the entry's, in BIG_CCACHE's 64 KB) */
static const Cell *ccCl; /* (the C64's cc_find and cc_put: the cell; the background; found, or the clash made) */
static u8 ccBg, ccHit;
#if defined(CTIME) && defined(__CC65__)
extern u16 ctr[3];
#endif
#ifdef __CC65__
#pragma bss-name(pop)
#endif
typedef char mask_stride_256[MASK_STRIDE == 256 ? 1 : -1]; /* (gfx_room_object: c * MASK_STRIDE as c << 8) */
typedef char wmask_one_bank[(BIG_WMASK >> 16) == ((BIG_WMASK + COLS * MASK_STRIDE - 1) >> 16) && !(BIG_BG >> 16) &&
                            BIG_OBJ - BIG_BG <= 0x10000UL ? 1 : -1]; /* (gfx_room_background's z-plane) */
typedef char win_one_bank[(BIG_WIN >> 16) == ((BIG_WIN + ROWS * COLS * sizeof(Cell) - 1) >> 16) &&
                          !((u16)BIG_OBJ) && BIG_WIN - BIG_OBJ <= 0x10000UL ? 1 : -1]; /* (gfx_room_object's) */
typedef char vcells_one_bank[(BIG_VCELLS >> 16) == ((BIG_VCELLS + ROWS * COLS * sizeof(Cell) - 1) >> 16) ? 1 : -1];
typedef char cc_one_bank[(BIG_CCACHE >> 16) == ((BIG_CCACHE + 127 * 64 + 63) >> 16) && !(BIG_CCACHE & 63) ? 1 : -1];
#ifdef __CC65__
/* (in assembly: the C under #else is the PC build's; big_getb and big_putb in BIG_CCACHE's 64 KB) */
#define CC_PX ((unsigned)offsetof(union compose_w, t.bm.px))
#define CC_RAW ((unsigned)offsetof(union compose_w, t.bm.raw))
#pragma optimize(push, off) /* (the optimizer rewrites inline assembly) */
/* ccCl, ccBg -> ccHit 1: its encoding found (put in *ccCl; its clash in BM.px[23]); else 0, its entry
 * keyed (cc_put fills it) */
static void cc_find(void) {
	__asm__("lda %v", ccCl);
	__asm__("sta ptr1");
	__asm__("lda %v+1", ccCl);
	__asm__("sta ptr1+1");
	/* the inputs' sum (carries in: any spread does) */
	__asm__("lda %v", ccBg);
	__asm__("clc");
	__asm__("adc %v", ccGen);
	__asm__("adc %v+1", ccGen);
	__asm__("ldy #31");
cf_r:
	__asm__("adc %v+%w,y", W, CC_RAW);
	__asm__("dey");
	__asm__("bpl %g", cf_r);
	__asm__("ldy #%b", (u8)(sizeof(Cell) - 1));
cf_c:
	__asm__("adc (ptr1),y");
	__asm__("dey");
	__asm__("bpl %g", cf_c);
	/* ccOff = (u16)BIG_CCACHE + (sum & 127) * 64 */
	__asm__("and #127");
	__asm__("tax");
	__asm__("lsr a");
	__asm__("lsr a");
	__asm__("clc");
	__asm__("adc #%b", (u8)((u16)BIG_CCACHE >> 8));
	__asm__("sta %v+1", ccOff);
	__asm__("txa");
	__asm__("asl a");
	__asm__("asl a");
	__asm__("asl a");
	__asm__("asl a");
	__asm__("asl a");
	__asm__("asl a");
	__asm__("sta %v", ccOff); /* ((u8)BIG_CCACHE is 0) */
	/* its key's pixels: as these? */
	__asm__("lda #%b", (u8)(BIG_CCACHE >> 16));
	__asm__("sta %v", bigBank);
	__asm__("lda %v", ccOff);
	__asm__("ldx %v+1", ccOff);
	__asm__("jsr pushax");
	__asm__("lda #<(%v+%w)", W, CC_PX);
	__asm__("ldx #>(%v+%w)", W, CC_PX);
	__asm__("jsr pushax");
	__asm__("lda #32");
	__asm__("ldx #0");
	__asm__("jsr %v", big_getb);
	__asm__("ldy #31");
cf_k1:
	__asm__("lda %v+%w,y", W, CC_PX);
	__asm__("cmp %v+%w,y", W, CC_RAW);
	__asm__("bne %g", cf_miss);
	__asm__("dey");
	__asm__("bpl %g", cf_k1);
	/* the rest: the cell, bg, ccGen, then what was made */
	__asm__("lda %v", ccOff);
	__asm__("ora #32");
	__asm__("ldx %v+1", ccOff);
	__asm__("jsr pushax");
	__asm__("lda #<(%v+%w)", W, CC_PX);
	__asm__("ldx #>(%v+%w)", W, CC_PX);
	__asm__("jsr pushax");
	__asm__("lda #24");
	__asm__("ldx #0");
	__asm__("jsr %v", big_getb);
	__asm__("lda %v", ccCl);
	__asm__("sta ptr1");
	__asm__("lda %v+1", ccCl);
	__asm__("sta ptr1+1");
	__asm__("ldy #%b", (u8)(sizeof(Cell) - 1));
cf_k2:
	__asm__("lda %v+%w,y", W, CC_PX);
	__asm__("cmp (ptr1),y");
	__asm__("bne %g", cf_miss);
	__asm__("dey");
	__asm__("bpl %g", cf_k2);
	__asm__("lda %v+%w", W, CC_PX + 10);
	__asm__("cmp %v", ccBg);
	__asm__("bne %g", cf_miss);
	__asm__("lda %v+%w", W, CC_PX + 11);
	__asm__("cmp %v", ccGen);
	__asm__("bne %g", cf_miss);
	__asm__("lda %v+%w", W, CC_PX + 12);
	__asm__("cmp %v+1", ccGen);
	__asm__("bne %g", cf_miss);
	/* found: the cell made */
	__asm__("ldy #%b", (u8)(sizeof(Cell) - 1));
cf_hit:
	__asm__("lda %v+%w,y", W, CC_PX + 13);
	__asm__("sta (ptr1),y");
	__asm__("dey");
	__asm__("bpl %g", cf_hit);
	__asm__("lda #1");
	__asm__("sta %v", ccHit);
	__asm__("rts");
cf_miss:
	/* the key: the pixels, then the cell, bg, ccGen */
	__asm__("lda %v", ccOff);
	__asm__("ldx %v+1", ccOff);
	__asm__("jsr pushax");
	__asm__("lda #<(%v+%w)", W, CC_RAW);
	__asm__("ldx #>(%v+%w)", W, CC_RAW);
	__asm__("jsr pushax");
	__asm__("lda #32");
	__asm__("ldx #0");
	__asm__("jsr %v", big_putb);
	__asm__("lda %v", ccCl);
	__asm__("sta ptr1");
	__asm__("lda %v+1", ccCl);
	__asm__("sta ptr1+1");
	__asm__("ldy #%b", (u8)(sizeof(Cell) - 1));
cf_m:
	__asm__("lda (ptr1),y");
	__asm__("sta %v+%w,y", W, CC_PX);
	__asm__("dey");
	__asm__("bpl %g", cf_m);
	__asm__("lda %v", ccBg);
	__asm__("sta %v+%w", W, CC_PX + 10);
	__asm__("lda %v", ccGen);
	__asm__("sta %v+%w", W, CC_PX + 11);
	__asm__("lda %v+1", ccGen);
	__asm__("sta %v+%w", W, CC_PX + 12);
	__asm__("lda %v", ccOff);
	__asm__("ora #32");
	__asm__("ldx %v+1", ccOff);
	__asm__("jsr pushax");
	__asm__("lda #<(%v+%w)", W, CC_PX);
	__asm__("ldx #>(%v+%w)", W, CC_PX);
	__asm__("jsr pushax");
	__asm__("lda #13");
	__asm__("ldx #0");
	__asm__("jsr %v", big_putb);
	__asm__("lda #0");
	__asm__("sta %v", ccHit);
}
/* the cell made (*ccCl) and its clash (ccHit): kept in the entry cc_find keyed */
static void cc_put(void) {
	__asm__("lda %v", ccCl);
	__asm__("sta ptr1");
	__asm__("lda %v+1", ccCl);
	__asm__("sta ptr1+1");
	__asm__("ldy #%b", (u8)(sizeof(Cell) - 1));
cp_c:
	__asm__("lda (ptr1),y");
	__asm__("sta %v+%w,y", W, CC_PX);
	__asm__("dey");
	__asm__("bpl %g", cp_c);
	__asm__("lda %v", ccHit);
	__asm__("sta %v+%w", W, CC_PX + 10);
	__asm__("lda #%b", (u8)(BIG_CCACHE >> 16));
	__asm__("sta %v", bigBank);
	__asm__("lda %v", ccOff);
	__asm__("ora #45");
	__asm__("ldx %v+1", ccOff);
	__asm__("jsr pushax");
	__asm__("lda #<(%v+%w)", W, CC_PX);
	__asm__("ldx #>(%v+%w)", W, CC_PX);
	__asm__("jsr pushax");
	__asm__("lda #11");
	__asm__("ldx #0");
	__asm__("jsr %v", big_putb);
}
#pragma optimize(pop)
#else
static void cc_find(void) {
	static u8 i, sum;
	sum = ccBg + (u8)ccGen + (u8)(ccGen >> 8);
	for (i = 0; i < 32; i++) sum += BM.raw[i];
	for (i = 0; i < sizeof(Cell); i++) sum += ((const u8 *)ccCl)[i];
	ccOff = (u16)BIG_CCACHE + ((u16)(sum & 127) << 6);
	ccHit = 0;
	BIG_GET16(BIG_CCACHE & 0xFF0000UL, ccOff, BM.px, 32);
	if (!memcmp(BM.px, BM.raw, 32)) {
		BIG_GET16(BIG_CCACHE & 0xFF0000UL, ccOff + 32, BM.px, 24);
		if (!memcmp(BM.px, ccCl, sizeof(Cell)) && BM.px[10] == ccBg && BM.px[11] == (u8)ccGen &&
		    BM.px[12] == (u8)(ccGen >> 8)) {
			memcpy((Cell *)ccCl, BM.px + 13, sizeof(Cell));
			ccHit = 1;
			return;
		}
	}
	BIG_PUT16(BIG_CCACHE & 0xFF0000UL, ccOff, BM.raw, 32);
	memcpy(BM.px, ccCl, sizeof(Cell));
	BM.px[10] = ccBg, BM.px[11] = (u8)ccGen, BM.px[12] = (u8)(ccGen >> 8);
	BIG_PUT16(BIG_CCACHE & 0xFF0000UL, ccOff + 32, BM.px, 13);
}
static void cc_put(void) {
	memcpy(BM.px, ccCl, sizeof(Cell));
	BM.px[10] = ccHit;
	BIG_PUT16(BIG_CCACHE & 0xFF0000UL, ccOff + 45, BM.px, 11);
}
#endif

#if defined(CTIME) && defined(__CC65__)
void __fastcall__ ce(u8 i);
u16 bmN[3]; /* (rows made, cells touched, rows kept) */
#define BCE(i) ce(i);
#define BCN(i) bmN[i]++;
#else
#define BCE(i)
#define BCN(i)
#endif
static u16 compose_bitmap(void) {
	u8 r, c, bg, roomShown, n, d;
	u8 *cr;
	u16 clashes = 0, rc;
	int L, wr;
	/* the bitmap: room cells under the camera, verb images, then what is drawn over them */
	memcpy(&BM.fr, &W, sizeof(Frame)); /* (key_make's frame_make_k: as it is now) */
	roomShown = BM.fr.roomShown;
	if (roomShown && winX0 != G.screenStartStrip) over_limit(); /* (the window was built elsewhere) */
	if (memcmp(&BM.fr, &lastFrame, sizeof(Frame)) != 0 || covFull) allDirty = 1;
	if (allDirty && !++ccGen) ccGen = 1; /* (the cell cache's entries made before: not found again) */
#if defined(CTIME) && defined(__CC65__)
	if (allDirty) ctr[2]++;
#endif
#ifndef __CC65__
	{ /* (the PC build's check of this: P4_FULL=1 composes every row every time) */
		static int full = -1;
		if (full < 0) full = getenv("P4_FULL") != 0;
		if (full) allDirty = 1;
	}
#endif
	lastFrame = BM.fr;
	covFull = 0;
	ncov = 0;
	BCE(0xFF)
	text_prepare();
	BCE(30)
	for (r = 0; r < ROWS; r++) {
		L = r * 8;
		wr = -1;
		if (roomShown && L >= G.screenB && L < G.screenH && (L - G.screenB) / 8 < rcH) wr = (L - G.screenB) / 8;
		if (!allDirty && rowSame[r] && !scrDirty[r] && (wr < 0 || !winDirty[wr]) && ncov + covN[r] <= MAX_COV) {
			/* as it was: its cells stay on the display; its masks move to their new place */
			n = covN[r];
			if (n) {
				big_get(BIG_COVOLD + (u32)covStart[r] * 4, &covMask[ncov], n * 4);
				if (covStart[r] != ncov) {
					d = ncov - covStart[r]; /* (mod 256: v + d is the new index + 1) */
					cr = cov[r];
					for (c = 0; c < COLS; c++)
						if (cr[c] != 0 && cr[c] != 0xFF) cr[c] += d;
				}
				covStart[r] = ncov;
				ncov += n;
				if (ncov > gfx_st.maxCov) gfx_st.maxCov = ncov;
			}
			clashes += rowClash[r];
			BCE(37)
			continue;
		}
		BCN(0)
		covStart[r] = ncov;
		rc = 0;
		/* the room's row (all 40 cells: no clearing then), the verb images' cells over it, by their bits'
		 * bytes (16-bit offsets: win_one_bank, vcells_one_bank) */
		if (wr >= 0) BIG_GET16(BIG_WIN, (u16)wr * (COLS * sizeof(Cell)), rowbuf, sizeof(rowbuf));
		else memset(rowbuf, 0, sizeof(rowbuf));
		for (c = 0; c < COLS; c += 8)
			for (d = c, n = vbits[r][c >> 3]; n; d++, n <<= 1)
				if (n & 0x80) BIG_GET16(BIG_VCELLS, ((u16)r * COLS + d) * sizeof(Cell), &rowbuf[d], sizeof(Cell));
		BCE(31)
		if (!laid) {
			layout_text();
			laid = 1;
		}
		BCE(32)
		if (r >= txLo && r <= txHi) paint_band(r);
		else memset(tch, 0, sizeof(tch)); /* (nothing reaches the row: paint_band would only clear tch) */
		BCE(33)
		bg = area_bg(L);
		cr = cov[r];
		for (c = 0; c < COLS; c++) {
			cr[c] = 0;
			if (!tch[c]) continue; /* (nothing drawn in it: no band pixel to look at) */
			if (!bm_gather(c)) { BCE(34) continue; }
			BCE(34)
			if (BM.all) {
				cr[c] = 0xFF;
			} else if (ncov < MAX_COV) {
				covMask[ncov++] = BM.mb[0] | (u16)BM.mb[1] << 8 | (u32)BM.mb[2] << 16 | (u32)BM.mb[3] << 24;
				cr[c] = ncov;
				if (ncov > gfx_st.maxCov) gfx_st.maxCov = ncov;
			} else {
				over_limit();
				covFull = 1;
			}
			ccCl = &rowbuf[c], ccBg = bg;
			cc_find();
			BCE(35)
#if defined(CTIME) && defined(__CC65__)
			ctr[0]++, ctr[1] += ccHit;
#endif
			if (ccHit) {
				rc += BM.px[23];
				continue;
			}
			cell_decode(&rowbuf[c], bg, BM.px);
			bm_merge();
			rc += ccHit = cell_encode(&rowbuf[c], bg, BM.px, BM.keep);
			cc_put();
			BCE(36)
		}
		disp_put(r, rowbuf);
		if (fx[r] & FX_SPLIT) spOk = 0; /* (a row the splits read made again) */
		fx[r] &= ~(FX_D | FX_P); /* (no sprite painted in it now) */
		covN[r] = ncov - covStart[r];
		rowClash[r] = (u8)rc;
		clashes += rc;
	}
	if (ncov) big_put(BIG_COVOLD, covMask, ncov * 4);
	memset(winDirty, 0, sizeof(winDirty));
	memset(scrDirty, 0, sizeof(scrDirty));
	if (vchg) big_put(BIG_VSHOWN, vbits, sizeof(vbits)), vchg = 0; /* (what this compose shows) */
	allDirty = 0;
	return clashes;
}

#undef BM

/* the background colour's changes in the raster program */
static void compose_splits(void) {
	u8 k, bg;
	int at[2], L, y;
	DEntry *e;
	u16 bad0 = gfx_st.splitBad;
	bg = G.currentRoom != 0 && haveRc ? rcBg : 0; /* (area_bg's colour) */
	if (spOk && G.screenB == spB && G.screenH == spH && bg == spBg) {
		gfx_st.splitBad += spBad;
		return;
	}
	spB = G.screenB, spH = G.screenH, spBg = bg, spOk = 1;
	if (paintAny) paint_restore(); /* (the rows as composed) */
	paintN = 0;
	/* the background splits: two lines on one side of each are fixed to show no background pixels,
	 * so the interrupt's $D021 write may land anywhere in them */
	nsplits = 0;
	for (k = 0; k < ROWS; k++) fx[k] &= FX_D;
	at[0] = G.screenB, at[1] = G.screenH;
	for (k = 0; k < 2; k++) {
		u8 ba, bb;
		L = at[k];
		ba = area_bg(L - 1), bb = area_bg(L);
		if (L <= 0 || L >= SCREEN_H || ba == bb) continue;
		for (y = L - 2; y < L + 2; y++) /* (the rows fix_lines reads) */
			if (y >= 0 && y < SCREEN_H) fx[y >> 3] |= FX_SPLIT;
		e = &splits[nsplits++];
		e->kind = DP_BG, e->value = bb, e->hw = -1, e->vs = -1;
		if (fix_lines(L - 2, ba, 0) <= fix_lines(L, bb, 0)) {
			gfx_st.splitBad += fix_lines(L - 2, ba, 1);
			e->line = RASTER0 + L - 2, e->deadline = RASTER0 + L - 1;
		} else {
			gfx_st.splitBad += fix_lines(L, bb, 1);
			e->line = RASTER0 + L, e->deadline = RASTER0 + L + 1;
		}
	}
	if (nsplits) {
		e = &splits[nsplits++];
		e->kind = DP_BG, e->value = area_bg(0), e->hw = e->vs = -1, e->line = FRAME_END, e->deadline = -1;
	}
	for (k = 0; k < ROWS; k++) {
		if ((fx[k] & (FX_D | FX_NOW)) == FX_D) {
			big_get(BIG_UNFIX + (u32)k * sizeof(rowbuf), rowbuf, sizeof(rowbuf));
			disp_put(k, rowbuf);
		}
		fx[k] = (fx[k] & FX_SPLIT) | (fx[k] & FX_NOW) >> 1; /* (FX_NOW becomes FX_D) */
	}
	spBad = gfx_st.splitBad - bad0;
}

/* the sprites' pictures and colours */
/* actor a's slices into this compose's buffer from apAt on (as far as they fit), its colours counted
 * into acnt: the slices' size (celFail: a cel could not be read) */
static u16 actor_slices(const ActorRef *a, u16 *acnt) {
	static u16 size, pn, lc[16];
	static int L, top;
	static u8 n, v, h, *q;
#ifndef __CC65__
	static u8 x, y;
	static const u8 *pp;
#else
	if (!acnt) { /* as_band's: actor_band's setup (here: a function of its own called from as_band's bank
	              * would need a stub, resident) */
		ab_setup(asA, asGy0, asNy, asAx0);
		return 0;
	}
#endif
	BCE(48)
	memset(lc, 0, sizeof(lc));
	celFail = 0;
	size = 0;
	for (L = 0; L < a->h; L += SPR_H) {
		n = a->h - L < SPR_H ? (u8)(a->h - L) : SPR_H;
		for (top = 0; top < a->w; top += PIC_W) {
			BCE(52)
			ab_setup(a, L, n, top);
			actor_band();
			BCE(49)
			/* each half's (a sprite's width) colour counts, kept after the slice's pixels for
			 * actor_sprites: at most SPR_W * SPR_H, a byte */
			memset(sHc, 0, sizeof(sHc));
			for (h = 0, q = sHc; h < pw; h += SPR_W, q += 16) {
#ifdef __CC65__
				spx_p = pic + h, spx_stride = (u8)pw, spx_ny = n;
				spx_nx = SPR_W;
				if (pw - h < SPR_W) spx_nx = (u8)(pw - h);
				spx_count();
				memcpy(q, spx_cnt, 16);
#else
				for (y = 0, pp = pic + h; y < n; y++, pp += pw)
					for (x = 0; x < SPR_W && h + x < pw; x++)
						if ((v = pp[x]) != TRANSP) q[v]++;
#endif
				for (v = 0; v < 16; v++) lc[v] += q[v];
			}
			pn = (u16)pw * n;
			if (apAt + size + pn + sizeof(sHc) <= BIG_APIC_SIZE) {
				BIG_PUT16(BIG_APIC, apBase16 + (u16)apAt + size, pic, pn);
				BIG_PUT16(BIG_APIC, apBase16 + (u16)apAt + size + pn, sHc, sizeof(sHc));
			}
			size += pn + sizeof(sHc) + (u8)(q - sHc) / 16 * SPR_REC; /* (then its halves' sprites: actor_sprites) */
		}
	}
	memcpy(acnt, lc, sizeof(lc));
	BCE(50)
	return size;
}

#ifdef __CC65__
static u8 hsLen, hsC, hsJ; /* (as_hash's, as_hash_p's: below) */
static void as_hash_p(void);
#endif
/* actor a's key in kbuf: its length (0: too long to keep) */
static u8 ap_key(const ActorRef *a) {
	u8 n;
	if (sizeof(ActorRef) + (u16)a->ncels * sizeof(CelRef) + 2 + 34 > AP_KEY) return 0;
	/* (the actor with cel0 0, then its cels, which are together in cels) */
	memcpy(kbuf, a, sizeof(ActorRef));
	kbuf[offsetof(ActorRef, cel0)] = 0;
	n = (u8)(a->ncels * sizeof(CelRef));
	memcpy(kbuf + sizeof(ActorRef), &cels[a->cel0], n);
	n += sizeof(ActorRef);
	memcpy(kbuf + n, &maskGen, 2);
	return n + 2;
}

/* The picture cache: the last PC_N actor pictures made (their slices as actor_slices leaves them in the
 * buffer, PC_DATA bytes at most, or 2 PC_DATA in two entries: BIG_PCACHE), each with its key, colour counts and overflows (as
 * BIG_APKEYS': BIG_PCKEYS). An actor's cache key is ap_key's with its colours as shown, and its cels'
 * places from the picture's corner when nothing in the picture depends on its place on the screen,
 * else its place and the z-plane's generation as in ap_key. Animations repeat their cels, so an
 * actor's picture is often one it had a few steps before. The index (BIG_PCIDX, in pic while it is
 * looked at): each entry's key length (0: free), hash (2 bytes) and size (2 bytes), then the entry
 * replaced next (in turn); pcOk 0: not made yet (dirty_all, gfx_reset, and maskGen going round). */
#define PC_N 64
#define PC_DATA 0x800u
#define PC_MIN 200 /* (a smaller picture is made again: it costs about what looking for it does) */
#define PC_PAIR (AP_KEY - 1) /* (in an entry's key slot: the colour pair its sprite records are packed for) */
static u8 pcPair, pcEnt, pcK; /* pc_make: the picture's records' colour pair (PAIR_NONE), its entry (0xFF
                               * none); pcK: the actor, set by the caller */
#ifdef __CC65__
#pragma bss-name(push, "LOWBSS") /* (not from the heap) */
#endif
static u8 pcFree[2], pcBig; /* (pc_make: the entries it freed, 0xFF none; the picture takes two) */
#ifdef __CC65__
#pragma bss-name(pop)
#endif
#define PCI_NEXT (5 * PC_N)
#define PCI_SIZE (5 * PC_N + 1)
typedef char pc_fits[PCI_SIZE <= sizeof(pic) && PC_N * (u32)PC_DATA <= BIG_PCKEYS - BIG_PCACHE && !(PC_N & (PC_N - 1)) &&
                     PC_N * AP_KEY <= BIG_PCIDX - BIG_PCKEYS && PCI_SIZE <= BIG_SIZE - BIG_PCIDX ? 1 : -1];

/* actor a's cache key in kbuf: its length (0: too long to keep), its hash in PC.h0, PC.h1 */
static u8 pc_key(const ActorRef *a) {
#ifndef __CC65__
	register u8 *p;
#endif
	if (sizeof(ActorRef) + (u16)a->ncels * sizeof(CelRef) + 2 + 34 + 1 > AP_KEY) return 0; /* (+1: PC_PAIR) */
	/* (PC.b: nothing in the picture depends on its place: no masked cel, none clipped, as gfx_actor_end
	 * clips: its columns from ox (not clipped) on in the screen, its lines in 0 .. mainH - 1) */
	PC.b = a->ox >= 0;
	for (PC.k = 0; PC.k < a->ncels; PC.k++) {
		PC.c = cels[a->cel0 + PC.k];
		if ((PC.c.zbuf && a->masked) || PC.c.y0 < 0 || PC.c.y0 + (int)PC.c.h > a->mainH ||
		    (PC.c.dir > 0 ? PC.c.x0 + 2 * (int)PC.c.w - 2 : PC.c.x0 - 1) >= SCREEN_W)
			PC.b = 0;
	}
	PC.a = *a;
	PC.a.cel0 = 0;
#ifdef __CC65__
	/* (the colours as C64 ones, in place: PC.a is a's copy) */
	__asm__("ldy #15");
pk_pc:
	__asm__("lda %v+%w,y", W, (unsigned)W_PCAPAL);
	__asm__("and #$0F");
	__asm__("tax");
	__asm__("lda %v+%w,x", G, (unsigned)offsetof(Engine, shadowPalette));
	__asm__("and #$0F");
	__asm__("tax");
	__asm__("lda %v,x", ega);
	__asm__("sta %v+%w,y", W, (unsigned)W_PCAPAL);
	__asm__("dey");
	__asm__("bpl %g", pk_pc);
	PC.k = 16;
#else
	for (PC.k = 0; PC.k < 16; PC.k++) PC.a.pal[PC.k] = C64COL(a->pal[PC.k]);
#endif
	PC.a.masked |= PC.b << 1; /* (keys with places and without differ) */
	if (PC.b) PC.a.xstart = PC.a.mainH = PC.a.screenB = PC.a.ox = PC.a.oy = PC.a.miny = PC.a.maxy = 0;
	memcpy(kbuf, &PC.a, sizeof(ActorRef));
	PC.n = sizeof(ActorRef);
	for (PC.k = 0; PC.k < a->ncels; PC.k++, PC.n += sizeof(CelRef)) {
		PC.c = cels[a->cel0 + PC.k];
		if (PC.b) PC.c.x0 -= a->ox, PC.c.y0 -= a->miny;
		memcpy(kbuf + PC.n, &PC.c, sizeof(CelRef));
	}
	kbuf[PC.n] = kbuf[PC.n + 1] = 0;
	if (!PC.b) memcpy(kbuf + PC.n, &maskGen, 2);
	PC.n += 2;
#ifdef __CC65__
	hsLen = (u8)PC.n;
	as_hash_p();
	PC.h0 = hsC, PC.h1 = hsJ;
#else
	for (PC.h0 = PC.h1 = 0, PC.q = (u8)PC.n, p = kbuf; PC.q; PC.q--, p++) PC.h0 += *p, PC.h1 = (PC.h1 << 1 | PC.h1 >> 7) ^ *p;
#endif
	return (u8)PC.n;
}

#ifndef __CC65__
static void pcl_key(const ActorRef *a) { /* (pc_key's, kept for the log) */
	pclKl = pc_key(a);
	pclB = PC.b;
	memcpy(pclKey, kbuf, pclKl);
}
#endif

/* PC.size bytes of big memory from PC.src to PC.dst (through pic) */
static void pc_copy(void) {
	for (PC.i = 0; PC.i < PC.size; PC.i += PC.m) {
		PC.m = PC.size - PC.i;
		if (PC.m > sizeof(pic)) PC.m = sizeof(pic);
		big_get(PC.src + PC.i, pic, PC.m);
		big_put(PC.dst + PC.i, pic, PC.m);
	}
}

/* actor a's picture into this compose's buffer at apAt (actor_slices'): from the cache if it is there
 * and fits, else made and kept there; its colour counts into acnt, its overflows into gfx_st: its size */
typedef char pcidx_one_bank[(BIG_PCIDX & 0xFFFFUL) + PCI_SIZE <= 0x10000UL ? 1 : -1]; /* (BIG_GET16) */
/* (pc_make's) cache entry j freed, as pcFree[i] */
static void pc_free(u8 i, u8 j) {
	pcFree[i] = j;
	pic[0] = 0;
	BIG_PUT16(BIG_PCIDX, j * 5u, pic, 1);
}
#ifdef __CC65__
#pragma codesize(push, 100) /* (as -O: its bank's functions fit with -Oi) */
#endif
static u16 pc_make(const ActorRef *a, u16 *acnt) {
	register u8 *r;
	if (!pcOk) {
		memset(pic, 0, PCI_SIZE);
		big_put(BIG_PCIDX, pic, PCI_SIZE);
		pcOk = 1;
	}
	PC.ov = gfx_st.overflow;
	PC.kl = 0;
	pcPair = PAIR_NONE, pcEnt = 0xFF;
	if ((u16)a->w * (u16)a->h >= PC_MIN) PC.kl = pc_key(a);
	if (PC.kl) {
		big_get(BIG_PCIDX, pic, PCI_SIZE);
		for (PC.j = 0, r = pic; PC.j < PC_N; PC.j++, r += 5) {
			if (r[0] != PC.kl || r[1] != PC.h0 || r[2] != PC.h1) continue;
			PC.size = r[3] | r[4] << 8;
			if (apAt + PC.size > BIG_APIC_SIZE) continue;
			PC.at = BIG_PCKEYS + (u32)PC.j * AP_KEY;
			for (PC.q = 0; PC.q < PC.kl; PC.q += PC.k) { /* (the key, 34 bytes at a time) */
				PC.k = PC.kl - PC.q < 34 ? PC.kl - PC.q : 34;
				big_get(PC.at + PC.q, kold, PC.k);
				if (memcmp(kold, kbuf + PC.q, PC.k)) break;
			}
			if (PC.q < PC.kl) continue;
			big_get(PC.at + PC.kl, kold, 34); /* (its counts and overflows) */
			memcpy(acnt, kold, 32);
			memcpy(&PC.ov, kold + 32, 2);
			gfx_st.overflow += PC.ov;
			gfx_st.picHits++;
			big_get(PC.at + PC_PAIR, &pcPair, 1);
			pcEnt = PC.j;
#ifndef __CC65__
			if (pclog()) pclPath = 'H', pclB = PC.b, pclKl = PC.kl, memcpy(pclKey, kbuf, PC.kl);
#endif
			celFail = 0;
			PC.dst = apBase + apAt, PC.src = BIG_PCACHE + (u32)PC.j * PC_DATA;
					pc_copy();
			return PC.size;
		}
	}
	PC.size = actor_slices(a, acnt); /* (PC, but kl and ov, is not kept: spxt is actor_sprites') */
	if (!PC.kl || celFail || PC.size > 2 * PC_DATA || apAt + PC.size > BIG_APIC_SIZE) {
#ifndef __CC65__
		if (pclog()) {
			u16 sz = PC.size;
			pclPath = celFail ? 'F' : 'U';
			pcl_key(a);
			PC.size = sz;
		}
#endif
		return PC.size;
	}
	PC.ov = gfx_st.overflow - PC.ov;
	pc_key(a); /* (kbuf was actor_band's) */
#ifndef __CC65__
	if (pclog()) pclPath = 'M', pclB = PC.b, pclKl = PC.kl, memcpy(pclKey, kbuf, PC.kl);
#endif
	big_get(BIG_PCIDX + PCI_NEXT, &PC.j, 1); /* (the entries are replaced in turn) */
	/* (a picture over PC_DATA bytes takes entries j and j + 1, its data in both: entry j + 1 is freed, and
	 * entry j - 1 if it was such a picture, whose data reached into entry j; their records are not the
	 * earlier actors' any more) */
	pcBig = PC.size > PC_DATA;
	if (pcBig && PC.j == PC_N - 1) PC.j = 0;
	pcFree[0] = pcFree[1] = 0xFF;
	if (PC.j) {
		BIG_GET16(BIG_PCIDX, (PC.j - 1) * 5u, pic, 5);
		if (pic[0] && pic[4] >= PC_DATA >> 8 && (pic[3] || pic[4] > PC_DATA >> 8)) pc_free(0, PC.j - 1);
	}
	if (pcBig) pc_free(1, PC.j + 1);
	pic[0] = PC.kl, pic[1] = PC.h0, pic[2] = PC.h1, pic[3] = (u8)PC.size, pic[4] = (u8)(PC.size >> 8);
	pic[5] = (PC.j + 1 + pcBig) & (PC_N - 1);
	big_put(BIG_PCIDX + PC.j * 5u, pic, 5);
	big_put(BIG_PCIDX + PCI_NEXT, pic + 5, 1);
	PC.at = BIG_PCKEYS + (u32)PC.j * AP_KEY;
	big_put(PC.at, kbuf, PC.kl);
	memcpy(kold, acnt, 32);
	memcpy(kold + 32, &PC.ov, 2);
	big_put(PC.at + PC.kl, kold, 34);
	big_put(PC.at + PC_PAIR, &pcPair, 1); /* (none yet: actor_sprites packs them) */
	pcEnt = PC.j;
	for (PC.q = 0; PC.q < pcK; PC.q++) /* (an entry replaced: an earlier actor's records are not its any more) */
		if (apEnt[PC.q] == PC.j || apEnt[PC.q] == pcFree[0] || apEnt[PC.q] == pcFree[1]) apEnt[PC.q] = 0xFF;
	PC.dst = BIG_PCACHE + (u32)PC.j * PC_DATA, PC.src = apBase + apAt;
	pc_copy();
	return PC.size;
}
#ifdef __CC65__
#pragma codesize(pop)
#endif

/* the actors' packed sprite records (in this compose's buffer, their sizes in rec) back to the cache
 * entries their pictures came from (or went to), with the colour pair pn they are packed for: a hit
 * with that pair copies them, and they are not packed again (actor_sprites) */
static void pc_back(const ApRec *rec, u8 pn) {
	for (PC.q = 0; PC.q < nactors; PC.q++) {
		if (apEnt[PC.q] == 0xFF || apPair[PC.q] == pn) continue;
		PC.src = apBase + apOff[PC.q], PC.dst = BIG_PCACHE + (u32)apEnt[PC.q] * PC_DATA;
		PC.size = rec[PC.q].size;
#ifndef __CC65__
		if (pclog()) fprintf(pcl, "W %u %u %u\n", PC.size, apPair[PC.q], pn);
#endif
		pc_copy();
		big_put(BIG_PCKEYS + (u32)apEnt[PC.q] * AP_KEY + PC_PAIR, &pn, 1);
	}
}

/* the actors' shared colours from their colours' pixel counts: the two most used; but the last
 * frame's pair stays, in its order, in the same room while it covers at least the best pair's pixels
 * less a quarter (src/c64.c): mc1 | mc2 << 8 */
static u16 spCount[16];
static u8 keepRoom = 0xFF; /* (mc_choose's room) */
#ifdef __CC65__
/* on the C64 in assembly, from spCount, with sprites_end's loop: baseB and baseD (each colour's nearer
 * of mc1 and mc2, mc1 if as near) */
#define SE_CR ((unsigned)offsetof(Engine, currentRoom))
#pragma optimize(push, off)
static u16 mc_choose(void) {
	/* mc1 (tmp1, as an index of words): the first most counted */
	__asm__("ldx #0");
	__asm__("ldy #2");
mc_1:
	__asm__("lda %v+1,y", spCount);
	__asm__("cmp %v+1,x", spCount);
	__asm__("bne %g", mc_1d);
	__asm__("lda %v,y", spCount);
	__asm__("cmp %v,x", spCount);
	__asm__("beq %g", mc_1n);
mc_1d:
	__asm__("bcc %g", mc_1n);
	__asm__("tya");
	__asm__("tax");
mc_1n:
	__asm__("iny");
	__asm__("iny");
	__asm__("cpy #32");
	__asm__("bne %g", mc_1);
	__asm__("stx tmp1");
	/* mc2 (tmp2): the first most counted of the others, from 1 if mc1 is 0, else from 0 */
	__asm__("ldx #0");
	__asm__("lda tmp1");
	__asm__("bne %g", mc_2s);
	__asm__("ldx #2");
mc_2s:
	__asm__("ldy #0");
mc_2:
	__asm__("cpy tmp1");
	__asm__("beq %g", mc_2n);
	__asm__("lda %v+1,y", spCount);
	__asm__("cmp %v+1,x", spCount);
	__asm__("bne %g", mc_2d);
	__asm__("lda %v,y", spCount);
	__asm__("cmp %v,x", spCount);
	__asm__("beq %g", mc_2n);
mc_2d:
	__asm__("bcc %g", mc_2n);
	__asm__("tya");
	__asm__("tax");
mc_2n:
	__asm__("iny");
	__asm__("iny");
	__asm__("cpy #32");
	__asm__("bne %g", mc_2);
	__asm__("stx tmp2");
	/* in the same room, the last pair stays if its count >= best - best / 4 (best: the pair's) */
	__asm__("lda %v+%w", G, SE_CR);
	__asm__("cmp %v", keepRoom);
	__asm__("bne %g", mc_st);
	__asm__("ldx tmp1");
	__asm__("ldy tmp2");
	__asm__("clc");
	__asm__("lda %v,x", spCount);
	__asm__("adc %v,y", spCount);
	__asm__("sta ptr1");
	__asm__("lda %v+1,x", spCount);
	__asm__("adc %v+1,y", spCount);
	__asm__("sta ptr1+1");
	__asm__("lsr a");
	__asm__("sta ptr2+1");
	__asm__("lda ptr1");
	__asm__("ror a");
	__asm__("sta ptr2");
	__asm__("lsr ptr2+1");
	__asm__("ror ptr2");
	__asm__("sec");
	__asm__("lda ptr1");
	__asm__("sbc ptr2");
	__asm__("sta ptr2");
	__asm__("lda ptr1+1");
	__asm__("sbc ptr2+1");
	__asm__("sta ptr2+1");
	__asm__("lda %v", lastMc1);
	__asm__("asl a");
	__asm__("tax");
	__asm__("lda %v", lastMc2);
	__asm__("asl a");
	__asm__("tay");
	__asm__("clc");
	__asm__("lda %v,x", spCount);
	__asm__("adc %v,y", spCount);
	__asm__("sta ptr1");
	__asm__("lda %v+1,x", spCount);
	__asm__("adc %v+1,y", spCount);
	__asm__("cmp ptr2+1");
	__asm__("bne %g", mc_3d);
	__asm__("lda ptr1");
	__asm__("cmp ptr2");
mc_3d:
	__asm__("bcc %g", mc_st);
	__asm__("stx tmp1");
	__asm__("sty tmp2");
mc_st:
	__asm__("lda %v+%w", G, SE_CR);
	__asm__("sta %v", keepRoom);
	__asm__("lsr tmp1");
	__asm__("lsr tmp2");
	/* baseB, baseD: cdist[c][mc1], or [c][mc2] if less (tmp3, tmp4: c * 16 + mc1, + mc2) */
	__asm__("lda tmp1");
	__asm__("sta tmp3");
	__asm__("lda tmp2");
	__asm__("sta tmp4");
	__asm__("ldx #0");
mc_b:
	__asm__("ldy tmp3");
	__asm__("lda %v,y", cdist);
	__asm__("sta %v+%w,x", W, (unsigned)AS_BASED);
	__asm__("lda #1");
	__asm__("sta %v+%w,x", W, (unsigned)AS_BASEB);
	__asm__("ldy tmp4");
	__asm__("lda %v,y", cdist);
	__asm__("cmp %v+%w,x", W, (unsigned)AS_BASED);
	__asm__("bcs %g", mc_bn);
	__asm__("sta %v+%w,x", W, (unsigned)AS_BASED);
	__asm__("lda #3");
	__asm__("sta %v+%w,x", W, (unsigned)AS_BASEB);
mc_bn:
	__asm__("lda tmp3");
	__asm__("clc");
	__asm__("adc #16");
	__asm__("sta tmp3");
	__asm__("lda tmp4");
	__asm__("adc #16");
	__asm__("sta tmp4");
	__asm__("inx");
	__asm__("cpx #16");
	__asm__("bne %g", mc_b);
	__asm__("lda tmp1");
	__asm__("ldx tmp2");
	return __AX__;
}
#pragma optimize(pop)
#else
static u16 mc_choose(const u16 *count) {
	u8 k, mc1 = 0, mc2;
	u16 best;
	for (k = 1; k < 16; k++)
		if (count[k] > count[mc1]) mc1 = k;
	mc2 = mc1 == 0 ? 1 : 0;
	for (k = 0; k < 16; k++)
		if (k != mc1 && count[k] > count[mc2]) mc2 = k;
	best = count[mc1] + count[mc2];
	if (G.currentRoom == keepRoom && count[lastMc1] + count[lastMc2] >= best - (best >> 2)) mc1 = lastMc1, mc2 = lastMc2;
	keepRoom = (u8)G.currentRoom;
	return mc1 | (u16)mc2 << 8;
}
#endif

#ifdef __CC65__
#pragma codesize(push, 100) /* (as -O: -Oi makes it larger than a bank) */
#endif
#ifdef __CC65__
/* (compose_sprites' key hash in assembly: hsLen bytes of kbuf; the sum in hsC, the EOR with a rotation in hsJ) */
#pragma optimize(push, off) /* (the optimizer rewrites inline assembly) */
static void as_hash(void) {
	__asm__("lda #0");
	__asm__("sta %v", hsC);
	__asm__("sta %v", hsJ);
	__asm__("ldx %v", hsLen);
	__asm__("beq %g", hs_done);
	__asm__("ldy #0");
hs_byte:
	__asm__("lda %v+%w,y", W, (unsigned)AS_KBUF);
	__asm__("tax");
	__asm__("clc");
	__asm__("adc %v", hsC);
	__asm__("sta %v", hsC);
	__asm__("lda %v", hsJ);
	__asm__("asl a");
	__asm__("adc #0");
	__asm__("stx %v", hsJ);
	__asm__("eor %v", hsJ);
	__asm__("sta %v", hsJ);
	__asm__("iny");
	__asm__("cpy %v", hsLen);
	__asm__("bne %g", hs_byte);
hs_done:
	;
}
/* (the same in pc_key's bank: pc_make's cache key) */
static void as_hash_p(void) {
	__asm__("lda #0");
	__asm__("sta %v", hsC);
	__asm__("sta %v", hsJ);
	__asm__("ldx %v", hsLen);
	__asm__("beq %g", hp_done);
	__asm__("ldy #0");
hp_byte:
	__asm__("lda %v+%w,y", W, (unsigned)AS_KBUF);
	__asm__("tax");
	__asm__("clc");
	__asm__("adc %v", hsC);
	__asm__("sta %v", hsC);
	__asm__("lda %v", hsJ);
	__asm__("asl a");
	__asm__("adc #0");
	__asm__("stx %v", hsJ);
	__asm__("eor %v", hsJ);
	__asm__("sta %v", hsJ);
	__asm__("iny");
	__asm__("cpy %v", hsLen);
	__asm__("bne %g", hp_byte);
hp_done:
	;
}
#pragma optimize(pop)
#endif
/* the cursor as key_make got it (compose_sprites uses it: nothing between them changes it) */
static const u16 *kcRows;
static u8 kcHx, kcHy, kcCol, kcOn;
/* compose_sprites' counts and set, for sprites_end */
static u8 spNs;
static void compose_sprites(void) {
	static u16 pn, acnt[16], ov, hash, size;
	static u8 ns, os, klen, j, c, q, m;
	static u16 at; /* (an offset in BIG_APKEYS' 64 KB) */
	static ApRec *r;
	u8 y, k;
	const u16 *rows;
	u8 hx, hy, color;
	VSprite *s;
	u16 pi;
	/* sprites: the cursor (hires), then the actors front to back (multicolour, 2 shared colours) */
	nvs = 0;
	rows = kcRows, hx = kcHx, hy = kcHy, color = kcCol; /* (key_make's cursor_get: the same now) */
	if (kcOn) {
		s = &vs[nvs];
		memset(sdata, 0, 63);
		s->x = G.mouseX - hx, s->y = G.mouseY - hy, s->mc = 0, s->own = c64col(color);
		for (y = 0; y < 16; y++) {
			sdata[y * 3] = rows[y] >> 8;
			sdata[y * 3 + 1] = rows[y] & 0xFF;
		}
		spr_put(nvs++, sdata);
	}
	memset(spCount, 0, sizeof(spCount));
	ns = apSet, os = apSet ^ 1;
	apBase = BIG_APIC + ns * BIG_APIC_SIZE;
	apBase16 = ns ? (u16)BIG_APIC_SIZE : 0; /* (ns: 0 or 1) */
	apAt = 0;
	BCE(0xFF)
	for (k = 0; k < nactors; k++) {
		const ActorRef *a = &actors[k];
		apOff[k] = (u16)apAt; /* (its slices are kept for actor_sprites if they all fit) */
		klen = ap_key(a);
		BCE(40)
		{ /* (its hash: the bytes' sum, and their EOR with a rotation) */
#ifdef __CC65__
			hsLen = klen;
			as_hash();
			hash = hsC | (u16)hsJ << 8;
#else
			register const u8 *p;
			for (c = j = 0, q = klen, p = kbuf; q; q--, p++) c += *p, j = (j << 1 | j >> 7) ^ *p;
			hash = c | (u16)j << 8;
#endif
		}
		for (j = 0, r = apRec[os]; j < apN[os]; j++, r++) {
			if (r->len != klen || r->hash != hash || apAt + r->size > BIG_APIC_SIZE) continue;
			at = (u16)(os * NUM_ACTORS + j) * AP_KEY;
			for (q = 0; q < klen; q += m) { /* (the key, 34 bytes at a time) */
				m = klen - q < 34 ? klen - q : 34;
				BIG_GET16(BIG_APKEYS, at + q, kold, m);
				if (memcmp(kold, kbuf + q, m)) break;
			}
			if (q >= klen) {
				BIG_GET16(BIG_APKEYS, at + klen, kold, 34); /* (its counts and overflows) */
				break;
			}
		}
		BCE(41)
		apSame[k] = 0;
		if (klen && j < apN[os]) {
			apSame[k] = 1;
			if (j == k) apSame[k] = 2;
		}
		if (apSame[k]) { /* as last time: its slices and sprites copied, its counts */
			for (pi = 0; pi < r->size; pi += pn) {
				pn = r->size - pi;
				if (pn > sizeof(pic)) pn = sizeof(pic);
				BIG_GET16(BIG_APIC, (os ? (u16)BIG_APIC_SIZE : 0) + r->off + pi, pic, pn);
				BIG_PUT16(BIG_APIC, apBase16 + (u16)apAt + pi, pic, pn);
			}
			memcpy(acnt, kold, 32);
			memcpy(&ov, kold + 32, 2);
			gfx_st.overflow += ov;
			gfx_st.actorsReused++;
			BCE(42)
			size = r->size;
			apPair[k] = lastMc1 | lastMc2 << 4, apEnt[k] = 0xFF;
#ifndef __CC65__
			if (pclog()) fprintf(pcl, "A %d S %u %d %d\n", k, (unsigned)size, a->w, a->h);
#endif
		} else {
			/* (the key stored first: kbuf is actor_band's while the slices are made) */
			if (klen) BIG_PUT16(BIG_APKEYS, (u16)(ns * NUM_ACTORS + k) * AP_KEY, kbuf, klen);
			ov = gfx_st.overflow;
			pcK = k;
			BCE(43)
			size = pc_make(a, acnt);
			BCE(44)
			apPair[k] = pcPair, apEnt[k] = pcEnt;
#ifndef __CC65__
			if (pclog()) {
				int i;
				fprintf(pcl, "A %d %c %u %d %d %d ", k, pclPath, (unsigned)size, a->w, a->h, pclB);
				for (i = 0; i < pclKl; i++) fprintf(pcl, "%02x", pclKey[i]);
				fputc('\n', pcl);
			}
#endif
			ov = gfx_st.overflow - ov;
			if (celFail) klen = 0; /* (not kept: next time it is made again) */
			memcpy(kold, acnt, 32);
			memcpy(kold + 32, &ov, 2);
		}
		for (c = 0; c < 16; c++) spCount[c] += acnt[c];
		apAt += size;
		apKept[k] = apAt <= BIG_APIC_SIZE;
		if (!apKept[k]) apSame[k] = 0, apPair[k] = PAIR_NONE, apEnt[k] = 0xFF;
		r = &apRec[ns][k];
		if (!apKept[k]) klen = 0;
		r->len = klen, r->hash = hash, r->off = apOff[k], r->size = (u16)size;
		if (r->len) { /* (then its counts and overflows: kold) */
			at = (u16)(ns * NUM_ACTORS + k) * AP_KEY;
			if (apSame[k]) BIG_PUT16(BIG_APKEYS, at, kbuf, klen);
			BIG_PUT16(BIG_APKEYS, at + klen, kold, 34);
		}
		BCE(45)
	}
	apN[ns] = nactors;
	apSet = os;
	spNs = ns;
}

/* compose_sprites' end: the shared colours, then the actors' sprites (a function of its own, in
 * gfx_compose's bank with mc_choose: compose_sprites' bank is not copied in again for each call) */
static void sprites_end(void) {
	static u16 pn;
	static u8 c;
	int mc1, mc2;
#ifndef __CC65__
	u8 k;
#endif
#ifdef __CC65__
	pn = mc_choose(); /* (and baseB, baseD) */
	mc1 = (u8)pn, mc2 = pn >> 8;
	firstActorSprite = nvs;
#else
	pn = mc_choose(spCount);
	mc1 = (u8)pn, mc2 = pn >> 8;
	firstActorSprite = nvs;
	for (c = 0; c < 16; c++) { /* (actor_sprites: each colour's nearer of mc1 and mc2, mc1 if as near) */
		baseB[c] = 1, baseD[c] = cdist[c][mc1];
		if (cdist[c][mc2] < baseD[c]) baseB[c] = 3, baseD[c] = cdist[c][mc2];
	}
#endif
#ifndef __CC65__
	memset(pclPacked, 0, sizeof(pclPacked));
	memset(pclCovered, 0, sizeof(pclCovered));
#endif
	actor_sprites((u8)mc1, (u8)mc2);
	pc_back(apRec[spNs], (u8)(mc1 | mc2 << 4));
#ifndef __CC65__
	if (pclog()) {
		fprintf(pcl, "C %d %d %d %d\n", ++pclN, mc1, mc2, pclTick);
		for (k = 0; k < nactors; k++) fprintf(pcl, "P %d %u %u\n", k, pclPacked[k], pclCovered[k]);
	}
#endif
	lastMc1 = (u8)mc1, lastMc2 = (u8)mc2;
}
#ifdef __CC65__
#pragma codesize(pop)
#endif

/* which hardware sprite shows each, and the raster program */
#ifndef __CC65__
/* dp from dp_build's last entries, in their order, then the end (a function of its own: compose_mux's
 * bank is full) */
static void dp_make_ref(void) {
	static u8 k, m;
	static DEntry *e;
	for (k = 0; k < dN; k++) {
		m = dOrd[k];
		e = &dp[k];
		if (m < nsplits) {
			*e = splits[m];
			continue;
		}
		e->kind = DP_SPRITE, e->vs = dVs[m], e->hw = mHw[(u8)dVs[m]], e->value = 0;
		e->line = dLn[m], e->deadline = dDl[m];
		if (e->deadline == 32767) e->deadline = -1;
	}
	e = &dp[dN];
	e->line = FRAME_END, e->kind = DP_END, e->deadline = -1, e->hw = e->vs = -1, e->value = 0;
	ndp = dN + 1;
}

#endif

/* The program, kept from trial to trial (compose_mux). Each sprite shown has one entry, its id nsplits +
 * the sprite: its hardware sprite's first use (at the frame's end) or the use just above (in y order,
 * dGy) handing it over; the splits are entries 0 .. nsplits - 1. A trial (a sprite on a hardware
 * sprite) adds the sprite's entry and changes the next use's: the kept order (cO) with them merged in
 * is the trial's (nO), and the handler is simulated from the first place that differs, from its state
 * kept there (sTh, sTl, sTu: before each place, valid up to cValid; cFail: a place where it is known to
 * fail, at most cValid, or 0xFF). The keys: line, then deadline (none 32767), then virtual sprite, as
 * dp_build_ref's sort; all differ but the splits', which are in its order. */
#define TQ (NDP - 1) /* (the next use's entry while tried) */
static u8 *cO, *nO, cN, tN, cValid, cFail, tq, tK0, tEnd, tFail, tEarly, ka, kb;

static u8 key_gt(void) { /* key ka > key kb */
	if (eLH[ka] != eLH[kb]) return eLH[ka] > eLH[kb];
	if (eLL[ka] != eLL[kb]) return eLL[ka] > eLL[kb];
	if (eDH[ka] != eDH[kb]) return eDH[ka] > eDH[kb];
	if (eDL[ka] != eDL[kb]) return eDL[ka] > eDL[kb];
	return eV[ka] > eV[kb];
}

static void key_set(u8 e, int ln, int dl, u8 v) {
	static u16 w;
	w = (u16)ln + 256;
	eLH[e] = (u8)(w >> 8), eLL[e] = (u8)w;
	w = (u16)dl + 256;
	eDH[e] = (u8)(w >> 8), eDL[e] = (u8)w;
	eV[e] = v;
}

#ifdef __CC65__
enum { MT_PH = offsetof(union compose_w, d.ph), MT_PL = offsetof(union compose_w, d.pl), MT_PU = offsetof(union compose_w, d.pu) };
#endif
#define ph W.d.ph
#define pl W.d.pl
#define pu W.d.pu
#define tAl W.d.al
/* sprite idx on its hardware sprite (mHw[idx] already): 1 if the handler keeps up; the trial is
 * then mux_keep's to take, or mux_drop's to forget */
#ifdef __CC65__
/* (mux_try's, in assembly: the C below is the PC build's, and the reference) */
static u8 mtIdx, mtRet, mtA, mtB, mtQ, mtM, mtK, mtG, mtS, mtCost, mtAv, mtTh, mtTl, mtTu;
#pragma optimize(push, off) /* (the optimizer rewrites inline assembly: its branches and labels) */
#endif
static u8 mux_try(u8 idx) {
#ifdef __CC65__
	mtIdx = idx;
	/* key_set(a, ...): a = nsplits + idx, b = none; q = hq, tq = q */
	__asm__("lda %v", mtIdx);
	__asm__("asl a");
	__asm__("sta tmp1");
	__asm__("lda %v", nsplits);
	__asm__("clc");
	__asm__("adc %v", mtIdx);
	__asm__("sta %v", mtA);
	__asm__("tax");
	__asm__("lda #$FF");
	__asm__("sta %v", mtB);
	__asm__("lda %v+%w", W, (unsigned)(offsetof(union compose_w, d.hq) + 0));
	__asm__("sta %v", mtQ);
	__asm__("lda %v", mtIdx);
	__asm__("clc");
	__asm__("adc #1");
	__asm__("sta %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.ev) + 0));
	__asm__("lda %v+%w", W, (unsigned)(offsetof(union compose_w, d.hp) + 0));
	__asm__("cmp #$FF");
	__asm__("beq %g", mt_nop);
	__asm__("asl a");
	__asm__("tay");
	__asm__("lda %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.y) + 0));
	__asm__("clc");
	__asm__("adc #72");
	__asm__("sta %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.ell) + 0));
	__asm__("lda %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.y) + 1));
	__asm__("adc #1");
	__asm__("sta %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.elh) + 0));
	__asm__("ldy tmp1");
	__asm__("lda %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.y) + 0));
	__asm__("clc");
	__asm__("adc #50");
	__asm__("sta %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.edl) + 0));
	__asm__("lda %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.y) + 1));
	__asm__("adc #1");
	__asm__("sta %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.edh) + 0));
	__asm__("jmp %g", mt_kq);
mt_nop:
	__asm__("lda #$FC");
	__asm__("sta %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.ell) + 0));
	__asm__("lda #$01");
	__asm__("sta %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.elh) + 0));
	__asm__("lda #$FF");
	__asm__("sta %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.edl) + 0));
	__asm__("lda #$80");
	__asm__("sta %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.edh) + 0));
mt_kq:
	__asm__("lda %v", mtQ);
	__asm__("sta %v", tq);
	__asm__("cmp #$FF");
	__asm__("bne %g", mt_kq1);
	__asm__("jmp %g", mt_merge0);
mt_kq1:
	__asm__("ldx #%b", (u8)(TQ));
	__asm__("stx %v", mtB);
	__asm__("asl a");
	__asm__("tay");
	__asm__("lda %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.y) + 0));
	__asm__("clc");
	__asm__("adc #50");
	__asm__("sta %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.edl) + 0));
	__asm__("lda %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.y) + 1));
	__asm__("adc #1");
	__asm__("sta %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.edh) + 0));
	__asm__("ldy tmp1");
	__asm__("lda %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.y) + 0));
	__asm__("clc");
	__asm__("adc #72");
	__asm__("sta %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.ell) + 0));
	__asm__("lda %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.y) + 1));
	__asm__("adc #1");
	__asm__("sta %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.elh) + 0));
	__asm__("ldy %v", mtQ);
	__asm__("iny");
	__asm__("tya");
	__asm__("sta %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.ev) + 0));
	__asm__("ldx %v", mtA);
	__asm__("ldy #%b", (u8)(TQ));
	__asm__("lda %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.elh) + 0));
	__asm__("cmp %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.elh) + 0));
	__asm__("bne %g", mt_kc);
	__asm__("lda %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.ell) + 0));
	__asm__("cmp %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.ell) + 0));
	__asm__("bne %g", mt_kc);
	__asm__("lda %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.edh) + 0));
	__asm__("cmp %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.edh) + 0));
	__asm__("bne %g", mt_kc);
	__asm__("lda %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.edl) + 0));
	__asm__("cmp %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.edl) + 0));
	__asm__("bne %g", mt_kc);
	__asm__("lda %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.ev) + 0));
	__asm__("cmp %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.ev) + 0));
	__asm__("beq %g", mt_kn);
mt_kc:
	__asm__("bcc %g", mt_kn);
	__asm__("lda #%b", (u8)(TQ));
	__asm__("sta %v", mtA);
	__asm__("stx %v", mtB);
mt_kn:
	__asm__("lda %v", mtQ);
	__asm__("clc");
	__asm__("adc %v", nsplits);
	__asm__("sta %v", mtQ);
	/* the merge: the kept order with a and b put in, q taken out */
mt_merge0:
	__asm__("lda %v", cO);
	__asm__("sta ptr1");
	__asm__("lda %v+1", cO);
	__asm__("sta ptr1+1");
	__asm__("lda %v", nO);
	__asm__("sta ptr2");
	__asm__("lda %v+1", nO);
	__asm__("sta ptr2+1");
	__asm__("lda #0");
	__asm__("sta %v", mtK);
	__asm__("sta %v", mtG);
	__asm__("lda #$FF");
	__asm__("sta %v", tK0);
mt_g:
	__asm__("ldy %v", mtG);
	__asm__("cpy %v", cN);
	__asm__("bcc %g", mt_g1);
	__asm__("jmp %g", mt_gend);
mt_g1:
	__asm__("lda (ptr1),y");
	__asm__("sta %v", mtM);
	__asm__("inc %v", mtG);
	__asm__("cmp %v", mtQ);
	__asm__("bne %g", mt_ins);
	__asm__("lda %v", tK0);
	__asm__("cmp #$FF");
	__asm__("bne %g", mt_q1);
	__asm__("lda %v", mtK);
	__asm__("sta %v", tK0);
mt_q1:
	__asm__("lda %v", mtK);
	__asm__("sta %v+%w", W, (unsigned)(offsetof(union compose_w, d.al) + 0));
	__asm__("jmp %g", mt_g);
mt_ins:
	__asm__("ldx %v", mtA);
	__asm__("cpx #$FF");
	__asm__("beq %g", mt_putm);
	__asm__("ldy %v", mtM);
	__asm__("lda %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.elh) + 0));
	__asm__("cmp %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.elh) + 0));
	__asm__("bne %g", mt_c1);
	__asm__("lda %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.ell) + 0));
	__asm__("cmp %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.ell) + 0));
	__asm__("bne %g", mt_c1);
	__asm__("lda %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.edh) + 0));
	__asm__("cmp %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.edh) + 0));
	__asm__("bne %g", mt_c1);
	__asm__("lda %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.edl) + 0));
	__asm__("cmp %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.edl) + 0));
	__asm__("bne %g", mt_c1);
	__asm__("lda %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.ev) + 0));
	__asm__("cmp %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.ev) + 0));
	__asm__("beq %g", mt_putm);
mt_c1:
	__asm__("bcc %g", mt_putm);
	__asm__("lda %v", tK0);
	__asm__("cmp #$FF");
	__asm__("bne %g", mt_i1);
	__asm__("lda %v", mtK);
	__asm__("sta %v", tK0);
mt_i1:
	__asm__("ldy %v", mtK);
	__asm__("txa");
	__asm__("sta (ptr2),y");
	__asm__("iny");
	__asm__("sty %v", mtK);
	__asm__("sty %v+%w", W, (unsigned)(offsetof(union compose_w, d.al) + 0));
	__asm__("lda %v", mtB);
	__asm__("sta %v", mtA);
	__asm__("lda #$FF");
	__asm__("sta %v", mtB);
	__asm__("jmp %g", mt_ins);
mt_putm:
	__asm__("ldy %v", mtK);
	__asm__("lda %v", mtM);
	__asm__("sta (ptr2),y");
	__asm__("iny");
	__asm__("sty %v", mtK);
	__asm__("jmp %g", mt_g);
mt_gend:
	__asm__("ldx %v", mtA);
	__asm__("cpx #$FF");
	__asm__("beq %g", mt_mdone);
	__asm__("lda %v", tK0);
	__asm__("cmp #$FF");
	__asm__("bne %g", mt_e1);
	__asm__("lda %v", mtK);
	__asm__("sta %v", tK0);
mt_e1:
	__asm__("ldy %v", mtK);
	__asm__("txa");
	__asm__("sta (ptr2),y");
	__asm__("iny");
	__asm__("sty %v", mtK);
	__asm__("ldx %v", mtB);
	__asm__("stx %v", mtA);
	__asm__("lda #$FF");
	__asm__("sta %v", mtB);
	__asm__("cpx #$FF");
	__asm__("bne %g", mt_e1);
	__asm__("sty %v+%w", W, (unsigned)(offsetof(union compose_w, d.al) + 0));
mt_mdone:
	__asm__("lda %v", mtK);
	__asm__("sta %v", tN);
	/* the handler simulated from s */
	__asm__("lda %v", tK0);
	__asm__("cmp %v", cValid);
	__asm__("bcc %g", mt_s1);
	__asm__("lda %v", cValid);
mt_s1:
	__asm__("sta %v", mtS);
	__asm__("lda #0");
	__asm__("sta %v", tEarly);
	__asm__("lda %v", cFail);
	__asm__("cmp %v", mtS);
	__asm__("bcs %g", mt_nofail);
	__asm__("lda #1");
	__asm__("sta %v", tEarly);
	__asm__("lda #0");
	__asm__("sta %v", mtRet);
	__asm__("jmp %g", mt_ret);
mt_nofail:
	__asm__("ldx %v", mtS);
	__asm__("lda %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.sth) + 0));
	__asm__("sta %v", mtTh);
	__asm__("lda %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.stl) + 0));
	__asm__("sta %v", mtTl);
	__asm__("lda %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.stu) + 0));
	__asm__("sta %v", mtTu);
	__asm__("lda %v", cValid);
	__asm__("cmp %v", cN);
	__asm__("bne %g", mt_na);
	__asm__("lda %v", cFail);
	__asm__("cmp #$FF");
	__asm__("beq %g", mt_ka);
mt_na:
	__asm__("lda #$FF");
	__asm__("sta %v+%w", W, (unsigned)(offsetof(union compose_w, d.al) + 0));
mt_ka:
	__asm__("stx %v", mtK);
mt_loop:
	__asm__("ldx %v", mtK);
	__asm__("cpx %v", tN);
	__asm__("bcc %g", mt_body);
	__asm__("jmp %g", mt_end);
mt_body:
	__asm__("cpx %v+%w", W, (unsigned)(offsetof(union compose_w, d.al) + 0));
	__asm__("bcc %g", mt_step);
	__asm__("lda %v", mtTh);
	__asm__("cmp %v+%w", W, (unsigned)MT_PH);
	__asm__("bne %g", mt_step);
	__asm__("lda %v", mtTl);
	__asm__("cmp %v+%w", W, (unsigned)MT_PL);
	__asm__("bne %g", mt_step);
	__asm__("lda %v", mtTu);
	__asm__("cmp %v+%w", W, (unsigned)MT_PU);
	__asm__("bne %g", mt_step);
	__asm__("lda %v", cN);
	__asm__("cmp %v", mtK);
	__asm__("bcc %g", mt_mvd);
	__asm__("ldy %v", cN);
mt_mv:
	__asm__("lda %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.sth) + 0));
	__asm__("sta %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.sth) + 1));
	__asm__("lda %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.stl) + 0));
	__asm__("sta %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.stl) + 1));
	__asm__("lda %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.stu) + 0));
	__asm__("sta %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.stu) + 1));
	__asm__("cpy %v", mtK);
	__asm__("beq %g", mt_mvd);
	__asm__("dey");
	__asm__("jmp %g", mt_mv);
mt_mvd:
	__asm__("ldx %v", mtK);
	__asm__("lda %v", mtTh);
	__asm__("sta %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.sth) + 0));
	__asm__("lda %v", mtTl);
	__asm__("sta %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.stl) + 0));
	__asm__("lda %v", mtTu);
	__asm__("sta %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.stu) + 0));
	__asm__("lda %v", tN);
	__asm__("sta %v", tEnd);
	__asm__("lda #0");
	__asm__("sta %v", tFail);
	__asm__("lda #1");
	__asm__("sta %v", mtRet);
	__asm__("jmp %g", mt_ret);
mt_step:
	__asm__("lda %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.sth) + 0));
	__asm__("sta %v+%w", W, (unsigned)MT_PH);
	__asm__("lda %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.stl) + 0));
	__asm__("sta %v+%w", W, (unsigned)MT_PL);
	__asm__("lda %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.stu) + 0));
	__asm__("sta %v+%w", W, (unsigned)MT_PU);
	__asm__("lda %v", mtTh);
	__asm__("sta %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.sth) + 0));
	__asm__("lda %v", mtTl);
	__asm__("sta %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.stl) + 0));
	__asm__("lda %v", mtTu);
	__asm__("sta %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.stu) + 0));
	__asm__("txa");
	__asm__("tay");
	__asm__("lda (ptr2),y");
	__asm__("sta %v", mtM);
	__asm__("tax");
	__asm__("lda #%b", (u8)(T_SPRITE));
	__asm__("cpx %v", nsplits);
	__asm__("bcs %g", mt_c2);
	__asm__("lda #%b", (u8)(T_BG));
mt_c2:
	__asm__("sta %v", mtCost);
	__asm__("lda %v", mtTh);
	__asm__("cmp %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.elh) + 0));
	__asm__("bcc %g", mt_late);
	__asm__("bne %g", mt_cyc);
	__asm__("lda %v", mtTl);
	__asm__("cmp %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.ell) + 0));
	__asm__("bcs %g", mt_cyc);
mt_late:
	__asm__("lda %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.elh) + 0));
	__asm__("sta %v", mtTh);
	__asm__("lda %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.ell) + 0));
	__asm__("sta %v", mtTl);
	__asm__("lda #0");
	__asm__("sta %v", mtTu);
	__asm__("lda %v", mtCost);
	__asm__("clc");
	__asm__("adc #%b", (u8)(T_IRQ));
	__asm__("sta %v", mtCost);
mt_cyc:
	__asm__("lda #63");
	__asm__("ldy %v", mtTh);
	__asm__("cpy #1");
	__asm__("bne %g", mt_a2);
	__asm__("ldy %v", mtTl);
	__asm__("lda %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.av) + 0));
	__asm__("jmp %g", mt_a3);
mt_a2:
	__asm__("cpy #2");
	__asm__("bne %g", mt_a3);
	__asm__("ldy %v", mtTl);
	__asm__("cpy #%b", (u8)(AV_LINES - 256));
	__asm__("bcs %g", mt_a3);
	__asm__("lda %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.av) + 256));
mt_a3:
	__asm__("sec");
	__asm__("sbc %v", mtTu);
	__asm__("sta %v", mtAv);
	__asm__("lda %v", mtCost);
	__asm__("cmp %v", mtAv);
	__asm__("beq %g", mt_fit);
	__asm__("bcc %g", mt_fit);
	__asm__("sec");
	__asm__("sbc %v", mtAv);
	__asm__("sta %v", mtCost);
	__asm__("lda #0");
	__asm__("sta %v", mtTu);
	__asm__("inc %v", mtTl);
	__asm__("bne %g", mt_cyc);
	__asm__("inc %v", mtTh);
	__asm__("jmp %g", mt_cyc);
mt_fit:
	__asm__("clc");
	__asm__("adc %v", mtTu);
	__asm__("sta %v", mtTu);
	__asm__("ldx %v", mtM);
	__asm__("lda %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.edh) + 0));
	__asm__("cmp #$80");
	__asm__("bcs %g", mt_next);
	__asm__("lda %v", mtTh);
	__asm__("cmp %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.edh) + 0));
	__asm__("bcc %g", mt_next);
	__asm__("bne %g", mt_end);
	__asm__("lda %v", mtTl);
	__asm__("cmp %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.edl) + 0));
	__asm__("bcc %g", mt_next);
	__asm__("bne %g", mt_end);
	__asm__("lda #63");
	__asm__("ldy %v", mtTh);
	__asm__("cpy #1");
	__asm__("bne %g", mt_b2);
	__asm__("ldy %v", mtTl);
	__asm__("lda %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.av) + 0));
	__asm__("jmp %g", mt_b3);
mt_b2:
	__asm__("cpy #2");
	__asm__("bne %g", mt_b3);
	__asm__("ldy %v", mtTl);
	__asm__("cpy #%b", (u8)(AV_LINES - 256));
	__asm__("bcs %g", mt_b3);
	__asm__("lda %v+%w,y", W, (unsigned)(offsetof(union compose_w, d.av) + 256));
mt_b3:
	__asm__("lsr a");
	__asm__("cmp %v", mtTu);
	__asm__("bcc %g", mt_end);
mt_next:
	__asm__("inc %v", mtK);
	__asm__("jmp %g", mt_loop);
mt_end:
	__asm__("ldx %v", mtK);
	__asm__("stx %v", tEnd);
	__asm__("lda #0");
	__asm__("cpx %v", tN);
	__asm__("bcs %g", mt_nf);
	__asm__("lda #1");
mt_nf:
	__asm__("sta %v", tFail);
	__asm__("eor #1");
	__asm__("sta %v", mtRet);
	__asm__("beq %g", mt_ret);
	__asm__("lda %v", mtTh);
	__asm__("sta %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.sth) + 0));
	__asm__("lda %v", mtTl);
	__asm__("sta %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.stl) + 0));
	__asm__("lda %v", mtTu);
	__asm__("sta %v+%w,x", W, (unsigned)(offsetof(union compose_w, d.stu) + 0));
mt_ret:

	return mtRet;
#else
	static u8 g, p, q, a, b, m, k, s, cost, av, th, tlo, tu;
	p = W.d.hp, q = W.d.hq; /* (h's uses just above and below: compose_mux) */
	a = nsplits + idx, b = 0xFF;
	if (p != 0xFF) key_set(a, SPRY0 + mY[p] + 22, SPRY0 + mY[idx], idx + 1);
	else key_set(a, FRAME_END, 32767, idx + 1);
	tq = q;
	if (q != 0xFF) {
		b = TQ;
		key_set(TQ, SPRY0 + mY[idx] + 22, SPRY0 + mY[q], q + 1);
		ka = a, kb = b;
		if (key_gt()) a = TQ, b = nsplits + idx;
		q += nsplits; /* (its entry, out of the kept order) */
	}
	/* (the changes: the entries a and b put in, q's taken out; tK0: the first, the orders the same
	 * before it; tAl: just past the last, the trial's places from it on the kept ones' next: nO[k] =
	 * cO[k - 1]) */
	k = 0, tK0 = 0xFF;
	for (g = 0; g < cN; g++) {
		m = cO[g];
		if (m == q) {
			if (tK0 == 0xFF) tK0 = k;
			tAl = k;
			continue;
		}
		while (a != 0xFF) { /* (key m > key a: by the lines, else key_gt) */
			if (eLH[m] != eLH[a]) {
				if (eLH[m] < eLH[a]) break;
			} else if (eLL[m] != eLL[a]) {
				if (eLL[m] < eLL[a]) break;
			} else {
				ka = m, kb = a;
				if (!key_gt()) break;
			}
			if (tK0 == 0xFF) tK0 = k;
			nO[k++] = a, a = b, b = 0xFF;
			tAl = k;
		}
		nO[k++] = m;
	}
	if (a != 0xFF) {
		if (tK0 == 0xFF) tK0 = k;
		do nO[k++] = a, a = b, b = 0xFF;
		while (a != 0xFF);
		tAl = k;
	}
	tN = k;
	s = tK0;
	if (cValid < s) s = cValid;
	tEarly = 0;
	if (cFail < s) { /* (the same places before it: it fails as the kept one does) */
		tEarly = 1;
		return 0;
	}
	th = sTh[s], tlo = sTl[s], tu = sTu[s];
	/* (the kept order known to keep up to its end: once the trial is past its changes and in the
	 * state the kept one was in before the same entry (sTh[k - 1] .. as they were: ph ..), the rest is
	 * the kept one's, a place later; tAl 0xFF: not known) */
	if (cValid != cN || cFail != 0xFF) tAl = 0xFF;
	for (k = s; k < tN; k++) {
		if (k >= tAl && th == ph && tlo == pl && tu == pu) {
			memmove(sTh + k + 1, sTh + k, cN + 1 - k);
			memmove(sTl + k + 1, sTl + k, cN + 1 - k);
			memmove(sTu + k + 1, sTu + k, cN + 1 - k);
			sTh[k] = th, sTl[k] = tlo, sTu[k] = tu;
			tEnd = tN, tFail = 0;
			return 1;
		}
		ph = sTh[k], pl = sTl[k], pu = sTu[k];
		sTh[k] = th, sTl[k] = tlo, sTu[k] = tu;
		m = nO[k];
		cost = T_SPRITE;
		if (m < nsplits) cost = T_BG;
		if (th < eLH[m] || (th == eLH[m] && tlo < eLL[m])) th = eLH[m], tlo = eLL[m], tu = 0, cost += T_IRQ;
		for (;;) {
			av = 63;
			if (th == 1) av = dAv[tlo];
			else if (th == 2 && tlo < AV_LINES - 256) av = dAv[256 + tlo];
			av -= tu;
			if (cost <= av) {
				tu += cost;
				break;
			}
			cost -= av, tu = 0;
			if (++tlo == 0) th++;
		}
		/* (a deadline: by the middle of its line; none: 32767, eDH 0x80) */
		if (eDH[m] < 0x80 && (th > eDH[m] || (th == eDH[m] && tlo >= eDL[m]))) {
			if (th != eDH[m] || tlo != eDL[m]) break;
			av = 63;
			if (th == 1) av = dAv[tlo];
			else if (th == 2 && tlo < AV_LINES - 256) av = dAv[256 + tlo];
			if (tu > (u8)(av >> 1)) break; /* (2 tu > av) */
		}
	}
	tEnd = k, tFail = k < tN;
	if (!tFail) sTh[k] = th, sTl[k] = tlo, sTu[k] = tu;
	return !tFail;
#endif
}
#ifdef __CC65__
#pragma optimize(pop)
#endif

#undef ph
#undef pl
#undef pu
#undef tAl
/* the last trial's program kept */
static void mux_keep(void) {
	static u8 *t, k;
	t = cO, cO = nO, nO = t;
	cN = tN;
	if (tq != 0xFF) { /* (the next use's entry: its id) */
		k = nsplits + tq;
		eLH[k] = eLH[TQ], eLL[k] = eLL[TQ], eDH[k] = eDH[TQ], eDL[k] = eDL[TQ], eV[k] = eV[TQ];
		for (t = cO; *t != TQ; t++)
			;
		*t = k;
	}
	if (tEarly) {
		if (tK0 < cValid) cValid = tK0;
	} else {
		cValid = tEnd, cFail = 0xFF;
		if (tFail) cFail = tEnd;
	}
}

/* the last trial forgotten (the states it wrote past the places it shares with the kept order with it) */
static void mux_drop(void) {
	if (tEarly) return;
	if (tFail && tEnd < tK0) cValid = cFail = tEnd; /* (in the shared places: the kept one fails there too) */
	else {
		cValid = tK0;
		if (cFail != 0xFF && cFail > tK0) cFail = 0xFF;
	}
}

/* the program with no sprite: the splits (mux_prepare's) */
static void mux_reset(void) {
	static u8 i, j, m;
	static u16 ln, dl;
	cO = W.d.oa, nO = W.d.ob;
	for (i = 0; i < nsplits; i++) {
		/* (key_set's and key_gt's work, here: they are in compose_mux's bank) */
		ln = (u16)splits[i].line + 256, dl = 0x80FF; /* (none: 32767 + 256) */
		if (splits[i].deadline >= 0) dl = (u16)splits[i].deadline + 256;
		eLH[i] = (u8)(ln >> 8), eLL[i] = (u8)ln, eDH[i] = (u8)(dl >> 8), eDL[i] = (u8)dl, eV[i] = 0;
		for (j = i; j > 0; j--) { /* (dp_build_ref's insertion sort: before an equal one) */
			m = cO[j - 1];
			if (ln != ((u16)eLH[m] << 8 | eLL[m])) {
				if (ln > ((u16)eLH[m] << 8 | eLL[m])) break;
			} else if (dl > ((u16)eDH[m] << 8 | eDL[m])) break;
			cO[j] = m;
		}
		cO[j] = i;
	}
	cN = nsplits;
	sTh[0] = 0, sTl[0] = 255, sTu[0] = 0; /* (line -1) */
	cValid = 0, cFail = 0xFF;
}

/* dp from the kept order, then the end; the hardware sprites into vs, and the counts
 * (compose_mux's end: its bank is full) */
static void dp_make(u8 dropped) {
	static u8 k, m;
	static DEntry *e;
	for (k = 0; k < nvs; k++) vs[k].hw = mHw[k];
	gfx_st.sprites = nvs - dropped;
	gfx_st.dropped = dropped;
	if (gfx_st.sprites > gfx_st.maxSprites) gfx_st.maxSprites = gfx_st.sprites;
	if (nvs > gfx_st.maxWanted) gfx_st.maxWanted = nvs;
	gfx_st.dropFrames += dropped > 0;
	for (k = 0; k < cN; k++) {
		m = cO[k];
		e = &dp[k];
		if (m < nsplits) {
			*e = splits[m];
			continue;
		}
		e->kind = DP_SPRITE, e->vs = (s8)(eV[m] - 1), e->hw = mHw[eV[m] - 1], e->value = 0;
		e->line = (int)((u16)eLH[m] << 8 | eLL[m]) - 256;
		e->deadline = (int)((u16)eDH[m] << 8 | eDL[m]) - 256;
		if (e->deadline == 32767) e->deadline = -1;
	}
	e = &dp[cN];
	e->line = FRAME_END, e->kind = DP_END, e->deadline = -1, e->hw = e->vs = -1, e->value = 0;
	ndp = cN + 1;
}

/* dAv: cpu_avail's values: 63, less T_DMA on lines RASTER0 - 3 .. RASTER0 + SCREEN_H - 1, less T_BAD too
 * on the bad lines, 48-247 with r & 7 = 3, all among them. (A function of its own: compose_mux's bank
 * is full.) */
#ifdef __CC65__
#define AV_O ((unsigned)offsetof(union compose_w, d.av))
typedef char av_lines[AV_LINES == 320 && RASTER0 - 3 == 48 && RASTER0 + SCREEN_H - 1 == 250 && sizeof(dAv) == AV_LINES ? 1 : -1];
#pragma optimize(push, off)
static void av_fill(void) { /* (in assembly: lines 0-47 and 251-319 63, 48-250 63 - T_DMA, the bad lines 1 less T_BAD) */
	__asm__("lda #63");
	__asm__("ldx #48");
av_a:
	__asm__("sta %v+%w-1,x", W, AV_O);
	__asm__("dex");
	__asm__("bne %g", av_a);
	__asm__("ldx #69");
av_c:
	__asm__("sta %v+%w+250,x", W, AV_O);
	__asm__("dex");
	__asm__("bne %g", av_c);
	__asm__("lda #%b", (u8)(63 - T_DMA));
	__asm__("ldx #203");
av_b:
	__asm__("sta %v+%w+47,x", W, AV_O);
	__asm__("dex");
	__asm__("bne %g", av_b);
	__asm__("ldx #51");
av_d:
	__asm__("lda #%b", (u8)(63 - T_DMA - T_BAD));
	__asm__("sta %v+%w,x", W, AV_O);
	__asm__("txa");
	__asm__("clc");
	__asm__("adc #8");
	__asm__("tax");
	__asm__("cpx #251"); /* (the C's last line is 243: 51 + 8 * 24) */
	__asm__("bne %g", av_d);
}
#pragma optimize(pop)
#else
static void av_fill(void) {
	static int y;
	memset(dAv, 63, AV_LINES);
	for (y = RASTER0 - 3; y < RASTER0 + SCREEN_H; y++) dAv[y] = 63 - T_DMA;
	for (y = 51; y <= 247; y += 8) dAv[y] = 63 - T_DMA - T_BAD;
}
#endif

/* compose_mux's arrays: dAv (av_fill), mHw none, mY; the y as bytes, mYo, if they span less than 256 lines
 * (muxWide: not; the compares are then of ints); dGy: the sprites by y, equal y by index, for dp_build.
 * (A function of its own: compose_mux's bank is full.) */
static u8 muxWide;
#ifdef __CC65__
/* mux_prepare's loops in assembly (the C under #else): mHw, mY, the least and most y (ptr2, ptr3),
 * muxWide; if not wide, mYo and the sort, then pos, lo, hi */
#define MP_O(m) ((unsigned)offsetof(union compose_w, d.m))
typedef char mp_vs[sizeof(VSprite) == 7 && offsetof(VSprite, y) == 2 && MAX_VS * 2 < 256 ? 1 : -1];
#pragma optimize(push, off)
static void mp_scan(void) {
	__asm__("lda #<%v", vs);
	__asm__("sta ptr1");
	__asm__("lda #>%v", vs);
	__asm__("sta ptr1+1");
	__asm__("lda #$FF");
	__asm__("sta ptr2");
	__asm__("lda #$7F");
	__asm__("sta ptr2+1"); /* (ymin 32767) */
	__asm__("lda #$01");
	__asm__("sta ptr3");
	__asm__("lda #$80");
	__asm__("sta ptr3+1"); /* (ymax -32767) */
	__asm__("ldx #0");
mp_s:
	__asm__("cpx %v", nvs);
	__asm__("bne %g", mp_s1);
	__asm__("jmp %g", mp_w);
mp_s1:
	__asm__("lda #$FF");
	__asm__("sta %v+%w,x", W, MP_O(hw));
	__asm__("ldy #2");
	__asm__("lda (ptr1),y");
	__asm__("sta tmp1");
	__asm__("iny");
	__asm__("lda (ptr1),y");
	__asm__("sta tmp2");
	__asm__("txa");
	__asm__("asl a");
	__asm__("tay");
	__asm__("lda tmp1");
	__asm__("sta %v+%w,y", W, MP_O(y));
	__asm__("lda tmp2");
	__asm__("sta %v+%w+1,y", W, MP_O(y));
	/* y < ymin? */
	__asm__("lda tmp1");
	__asm__("cmp ptr2");
	__asm__("lda tmp2");
	__asm__("sbc ptr2+1");
	__asm__("bvc %g", mp_v1);
	__asm__("eor #$80");
mp_v1:
	__asm__("bpl %g", mp_n1);
	__asm__("lda tmp1");
	__asm__("sta ptr2");
	__asm__("lda tmp2");
	__asm__("sta ptr2+1");
mp_n1:
	/* y > ymax? (ymax - y < 0) */
	__asm__("lda ptr3");
	__asm__("cmp tmp1");
	__asm__("lda ptr3+1");
	__asm__("sbc tmp2");
	__asm__("bvc %g", mp_v2);
	__asm__("eor #$80");
mp_v2:
	__asm__("bpl %g", mp_n2);
	__asm__("lda tmp1");
	__asm__("sta ptr3");
	__asm__("lda tmp2");
	__asm__("sta ptr3+1");
mp_n2:
	__asm__("lda ptr1");
	__asm__("clc");
	__asm__("adc #7");
	__asm__("sta ptr1");
	__asm__("bcc %g", mp_n3);
	__asm__("inc ptr1+1");
mp_n3:
	__asm__("inx");
	__asm__("jmp %g", mp_s);
mp_w:
	/* muxWide = ymax - ymin > 255 (as ints, 16 bits) */
	__asm__("lda ptr3");
	__asm__("sec");
	__asm__("sbc ptr2");
	__asm__("lda ptr3+1");
	__asm__("sbc ptr2+1");
	__asm__("beq %g", mp_nw);
	__asm__("bmi %g", mp_nw);
	__asm__("lda #1");
	__asm__("sta %v", muxWide);
	__asm__("rts");
mp_nw:
	__asm__("lda #0");
	__asm__("sta %v", muxWide);
	/* mYo[n] = mY[n] - ymin (a byte), dGy: insertion (before a greater one) */
	__asm__("ldx #0");
mp_t:
	__asm__("cpx %v", nvs);
	__asm__("beq %g", mp_e);
	__asm__("stx tmp4");
	__asm__("txa");
	__asm__("asl a");
	__asm__("tay");
	__asm__("lda %v+%w,y", W, MP_O(y));
	__asm__("sec");
	__asm__("sbc ptr2");
	__asm__("sta %v+%w,x", W, MP_O(yo));
	__asm__("sta tmp3");
	__asm__("ldy tmp4");
mp_i:
	__asm__("beq %g", mp_in); /* (Y is i: 0) */
	__asm__("lda %v+%w-1,y", W, MP_O(gy));
	__asm__("tax");
	__asm__("lda %v+%w,x", W, MP_O(yo));
	__asm__("cmp tmp3");
	__asm__("beq %g", mp_in);
	__asm__("bcc %g", mp_in);
	__asm__("txa");
	__asm__("sta %v+%w,y", W, MP_O(gy));
	__asm__("dey");
	__asm__("jmp %g", mp_i);
mp_in:
	__asm__("lda tmp4");
	__asm__("sta %v+%w,y", W, MP_O(gy));
	__asm__("ldx tmp4");
	__asm__("inx");
	__asm__("jmp %g", mp_t);
mp_e:
	;
}
/* pos (each sprite's place in dGy), lo 0xFF, hi 0 */
static void mp_end(void) {
	__asm__("ldx #0");
mp_p:
	__asm__("cpx %v", nvs);
	__asm__("beq %g", mp_l);
	__asm__("ldy %v+%w,x", W, MP_O(gy));
	__asm__("txa");
	__asm__("sta %v+%w,y", W, MP_O(pos));
	__asm__("inx");
	__asm__("jmp %g", mp_p);
mp_l:
	__asm__("ldx #7");
mp_m:
	__asm__("lda #$FF");
	__asm__("sta %v+%w,x", W, MP_O(lo));
	__asm__("lda #0");
	__asm__("sta %v+%w,x", W, MP_O(hi));
	__asm__("dex");
	__asm__("bpl %g", mp_m);
}
#pragma optimize(pop)
static void mux_prepare(void) {
	static u8 i, n;
	static int y;
	av_fill();
	mux_reset();
	mp_scan();
	if (muxWide)
		for (n = 0; n < nvs; n++) {
			y = mY[n];
			for (i = n; i > 0 && mY[dGy[i - 1]] > y; i--) dGy[i] = dGy[i - 1];
			dGy[i] = n;
		}
	mp_end();
}
#else
static void mux_prepare(void) {
	static u8 i, n, yb;
	static int y, ymin, ymax;
	av_fill();
	mux_reset();
	ymin = 32767, ymax = -32767;
	for (n = 0; n < nvs; n++) {
		mHw[n] = -1;
		mY[n] = y = vs[n].y;
		if (y < ymin) ymin = y;
		if (y > ymax) ymax = y;
	}
	muxWide = ymax - ymin > 255;
	for (n = 0; n < nvs; n++) {
		if (muxWide) {
			y = mY[n];
			for (i = n; i > 0 && mY[dGy[i - 1]] > y; i--) dGy[i] = dGy[i - 1];
		} else {
			mYo[n] = yb = (u8)(mY[n] - ymin);
			for (i = n; i > 0 && mYo[dGy[i - 1]] > yb; i--) dGy[i] = dGy[i - 1];
		}
		dGy[i] = n;
	}
	for (n = 0; n < nvs; n++) W.d.pos[dGy[n]] = n;
	memset(W.d.lo, 0xFF, 8), memset(W.d.hi, 0, 8);
}
#endif

#ifdef __CC65__
/* compose_mux's scan of the sprites around one (W.d.hp: it) in y order, as bytes (not muxWide), in
 * assembly: W.d.busy, gu, gd */
#pragma optimize(push, off)
static void mx_busy(void) {
	__asm__("lda #0");
	__asm__("ldx #7");
mb_c:
	__asm__("sta %v+%w,x", W, MP_O(busy));
	__asm__("dex");
	__asm__("bpl %g", mb_c);
	__asm__("ldx %v+%w", W, MP_O(hp));
	__asm__("lda %v+%w,x", W, MP_O(yo));
	__asm__("sta tmp3");
	__asm__("ldy %v+%w,x", W, MP_O(pos));
mb_u:
	__asm__("beq %g", mb_ud);
	__asm__("lda %v+%w-1,y", W, MP_O(gy));
	__asm__("tax");
	__asm__("lda tmp3");
	__asm__("sec");
	__asm__("sbc %v+%w,x", W, MP_O(yo));
	__asm__("bcc %g", mb_uc); /* (yb - mYo[i] < 0: not farther) */
	__asm__("cmp #%b", (u8)(SPR_H + 1));
	__asm__("bcs %g", mb_ud);
mb_uc:
	__asm__("lda %v+%w,x", W, MP_O(hw));
	__asm__("cmp #$FF");
	__asm__("beq %g", mb_un);
	__asm__("tax");
	__asm__("lda #1");
	__asm__("sta %v+%w,x", W, MP_O(busy));
mb_un:
	__asm__("dey");
	__asm__("jmp %g", mb_u);
mb_ud:
	__asm__("sty %v+%w", W, MP_O(gu));
	__asm__("ldx %v+%w", W, MP_O(hp));
	__asm__("ldy %v+%w,x", W, MP_O(pos));
	__asm__("iny");
mb_d:
	__asm__("cpy %v", nvs);
	__asm__("bcs %g", mb_dd);
	__asm__("lda %v+%w,y", W, MP_O(gy));
	__asm__("tax");
	__asm__("lda %v+%w,x", W, MP_O(yo));
	__asm__("sec");
	__asm__("sbc tmp3");
	__asm__("bcc %g", mb_dc);
	__asm__("cmp #%b", (u8)(SPR_H + 1));
	__asm__("bcs %g", mb_dd);
mb_dc:
	__asm__("lda %v+%w,x", W, MP_O(hw));
	__asm__("cmp #$FF");
	__asm__("beq %g", mb_dn);
	__asm__("tax");
	__asm__("lda #1");
	__asm__("sta %v+%w,x", W, MP_O(busy));
mb_dn:
	__asm__("iny");
	__asm__("jmp %g", mb_d);
mb_dd:
	__asm__("sty %v+%w", W, MP_O(gd));
}
#pragma optimize(pop)
#endif
static void compose_mux(void) {
	static u8 i, g, dropped, h, n, ok, b, idx, yb;
	static int y;
	/* the multiplexer: 8 hardware sprites, lower numbers in front; one is reused only after its
	 * previous use has ended (a raster line between them) and only where the interrupt handler can
	 * rewrite it in time (dp_build). The sprites are given hardware sprites front to back; the actor
	 * sprites left over when the screen is crowded are painted into the bitmap (compose_paint), the
	 * same ones while the scene is the same. (The sprites' y and hardware sprites in arrays while it
	 * works: mY, mHw.) */
	mux_prepare();
	dropped = 0;
	for (n = 0; n < nvs; n++) {
		idx = n;
		y = mY[idx], yb = mYo[idx];
		/* the hardware sprites used within SPR_H lines (one used there would overlap this one, line
		 * gap included): the sprites around it in y order (dGy) up to the first farther */
#ifdef __CC65__
		if (!muxWide) {
			W.d.hp = idx;
			mx_busy();
		} else
#endif
		{
		memset(W.d.busy, 0, 8);
		for (g = W.d.pos[idx]; g; g--) {
			i = dGy[g - 1];
			if (muxWide ? y - mY[i] > SPR_H : yb - mYo[i] > SPR_H) break;
			if ((h = mHwB[i]) != 0xFF) W.d.busy[h] = 1;
		}
		W.d.gu = g;
		for (g = W.d.pos[idx] + 1; g < nvs; g++) {
			i = dGy[g];
			if (muxWide ? mY[i] - y > SPR_H : mYo[i] - yb > SPR_H) break;
			if ((h = mHwB[i]) != 0xFF) W.d.busy[h] = 1;
		}
		W.d.gd = g;
		}
		for (h = 0; h < 8 && mHwB[idx] == 0xFF; h++) {
			if (W.d.busy[h]) continue;
			/* its uses just above and below, farther than those (its uses do not overlap each other) */
			W.d.hp = W.d.hq = 0xFF;
			if (W.d.lo[h] < W.d.gu) { /* (one above those: lo 0xFF is none) */
				for (g = W.d.gu; mHwB[i = dGy[--g]] != h; )
					;
				W.d.hp = i;
			}
			if (W.d.lo[h] != 0xFF && W.d.hi[h] >= W.d.gd) {
				for (g = W.d.gd; mHwB[i = dGy[g]] != h; g++)
					;
				W.d.hq = i;
			}
			b = (W.d.hp & W.d.hq) != 0xFF;
			mHw[idx] = h;
			ok = mux_try(idx);
#ifndef __CC65__
			if (b && ok != dp_build_ref()) {
				fprintf(stderr, "compose_mux: the trial's verdict %u differs\n", ok);
				abort();
			}
#endif
			if (!b || ok) {
				mux_keep();
				g = W.d.pos[idx];
				if (W.d.lo[h] == 0xFF || g < W.d.lo[h]) W.d.lo[h] = g;
				if (g > W.d.hi[h]) W.d.hi[h] = g;
			} else {
				mux_drop();
				mHw[idx] = -1;
			}
		}
		if (mHwB[idx] == 0xFF) dropped++;
	}
	dp_make(dropped);
#ifndef __CC65__
	{
		static DEntry mine[NDP];
		u8 nm = ndp;
		memcpy(mine, dp, sizeof(mine));
		dp_build_ref();
		dp_make_ref();
		if (nm != ndp || memcmp(mine, dp, nm * sizeof(DEntry))) {
			fprintf(stderr, "compose_mux: the program differs\n");
			abort();
		}
	}
#endif
}

/* ---- the multiplexer's program kept ----
 * compose_mux's output (dp, ndp, the sprites' hardware sprites in vs, the counts) depends only on the
 * sprites' y, in order, and the splits. When they are as at its last run (a star blinks, the rest
 * stands), it is kept: only the counts' frame is counted again. The inputs as bytes in W (free here),
 * the last ones in big memory (BIG_MUXKEY). The PC build makes it again and checks it is the same. */
#define MUX_KEY 128
typedef char mux_key_fits[2 + 3 * 8 + MAX_VS * 2 <= MUX_KEY && sizeof(splits) / sizeof(splits[0]) == 3 ? 1 : -1];
#ifdef __CC65__
#pragma bss-name(push, "LOWBSS") /* (its statics: not from the heap) */
#endif
static u8 mux_same(void) {
	static u8 *k, n, i;
	static const DEntry *e;
	k = (u8 *)&W;
	k[0] = nvs, k[1] = nsplits;
	k += 2;
	for (i = 0, e = splits; i < nsplits; i++, e++, k += 8) {
		k[0] = (u8)e->line, k[1] = (u8)(e->line >> 8);
		k[2] = (u8)e->deadline, k[3] = (u8)(e->deadline >> 8);
		k[4] = e->kind, k[5] = e->value, k[6] = (u8)e->hw, k[7] = (u8)e->vs;
	}
	for (i = 0; i < nvs; i++, k += 2) k[0] = (u8)vs[i].y, k[1] = (u8)(vs[i].y >> 8);
	n = (u8)(k - (u8 *)&W);
	k = (u8 *)&W;
	if (muxOk) {
		big_get(BIG_MUXKEY, k + MUX_KEY, n);
		if (!memcmp(k, k + MUX_KEY, n)) return 1;
	}
	big_put(BIG_MUXKEY, k, n);
	muxOk = 1;
	return 0;
}
#ifdef __CC65__
#pragma bss-name(pop)
#endif
/* the kept program's compose: the counts (dp_make's) */
static void mux_again(void) {
#ifndef __CC65__
	static DEntry was[MAX_VS + 8];
	static s8 hw[MAX_VS];
	u8 n = ndp, k, s = gfx_st.sprites, d = gfx_st.dropped;
	memcpy(was, dp, sizeof(was));
	for (k = 0; k < nvs; k++) hw[k] = vs[k].hw;
	compose_mux();
	if (n != ndp || memcmp(was, dp, n * sizeof(DEntry)) || s != gfx_st.sprites || d != gfx_st.dropped) {
		fprintf(stderr, "mux_again: the program differs\n");
		abort();
	}
	for (k = 0; k < nvs; k++)
		if (hw[k] != vs[k].hw) {
			fprintf(stderr, "mux_again: sprite %u's hardware sprite differs\n", k);
			abort();
		}
#else
	gfx_st.dropFrames += gfx_st.dropped > 0;
#endif
}

/* the multiplexer: its program kept, or made again (one entry: compose_mux and these are in one bank) */
static void mux_compose(void) {
	if (mux_same()) mux_again();
	else compose_mux();
}

/* the data cc65's startup does not clear (outside BSS: see the top) */
static void placed_clear(void) {
	memset(fw, 0, sizeof(fw));
	memset(ega, 0, sizeof(ega));
	memset(rects, 0, sizeof(rects));
	memset(cov, 0, sizeof(cov));
	memset(splits, 0, sizeof(splits));
}

u8 gfx_motionSkipped; /* (gfx_motion: the composes skipped in a row, up to MOTION_RUN; gfx.h GFX_NOW) */
void gfx_resume(u32 state) {
	lastMc1 = (u8)(state >> 16) & 15, lastMc2 = (u8)(state >> 20) & 15, keepRoom = (u8)(state >> 24);
	dirty_all();
	gfx_motionSkipped = 0;
}

#ifndef __CC65__
u32 gfx_resume_state(void) {
	return (u32)(lastMc1 | lastMc2 << 4) << 16 | (u32)keepRoom << 24;
}
#endif

/* a cell compose_paint painted in, in row r: the background splits' lines in it fixed again (a fixed
 * line's fix changes nothing more; two lines: L - 2 and L - 1 in L - 1's colour, or L and L + 1 in L's) */
#define i W.p.fi
#define y0 W.p.fy0
#define y W.p.fy
static void paint_refix(u8 r, Cell *cell) {
	for (i = 0; i < nsplits; i++) {
		if (splits[i].line == FRAME_END) continue;
		y0 = splits[i].line - RASTER0;
		flBg = area_bg(y0 == G.screenB || y0 == G.screenH ? y0 : y0 + 1), flApply = 1, flC = cell;
		for (y = y0; y < y0 + 2; y++)
			if (y >= 0 && (y >> 3) == r) flLine = (u8)(y & 7), fix_line();
	}
}
#undef i
#undef y0
#undef y

/* The actor sprites the multiplexer has no hardware sprite for, into the bitmap, back to front
 * (src/c64.c paint_sprite): each one's pixels from its actor's picture as actor_slices kept it, where
 * nothing is drawn over them (cov), into the cells it touches, made again from what they show with its
 * pixels and the cover's winning their colours first; the background splits' lines fixed again there.
 * Each row it paints in is kept as it was (BIG_UNPAINT) and stays painted until composed again; when
 * the leftover sprites are as last time (paint_same), only rows composed again are painted in, else every
 * painted row is put back first (paint_restore). (Each sprite's actor: the last whose first sprite is at most
 * its index, apVs; its slice found as actor_sprites lays them out.) */
typedef char paint_hc[sizeof(W.a.hc) == 2 * 16 ? 1 : -1];
#define P(x) W.p.x
#define n P(n)
#define k P(k)
#define ny P(ny)
#define nx P(nx)
#define pw P(pw)
#define r P(r)
#define r0 P(r0)
#define r1 P(r1)
#define c P(c)
#define c0 P(c0)
#define c1 P(c1)
#define any P(any)
#define i P(i)
#define cr P(cr)
#define e P(e)
#define ax0 P(ax0)
#define gy0 P(gy0)
#define px0 P(px0)
#define g P(g)
#define x0 P(x0)
#define lo P(lo)
#define sy P(sy)
#define mx P(mx)
#define y0 P(y0)
#define at P(at)
#define sat P(sat)
#define col P(col)
#define a P(a)
#define v ((const VSprite *)P(vp))
#define m P(m)
/* sprite v's actor, the slice it is in (read into W.p.sl), its size and place: 0 if its actor's
 * picture was not kept (it is not painted) */
static u8 paint_find(void) {
	for (k = 0; apVs[k] > (u8)n; k++)
		;
	a = &actors[k];
	if (!apKept[k]) return 0;
	lo = v->x, ax0 = (lo - a->ox) >> 1, gy0 = v->y - a->oy;
	px0 = ax0;
	if ((ax0 / SPR_W) & 1) px0 -= SPR_W;
	for (at = apOff[k], g = 0; g < a->h; g += SPR_H) {
		ny = (u8)(a->h - g < SPR_H ? a->h - g : SPR_H);
		for (x0 = 0; x0 < a->w; x0 += PIC_W) {
			pw = (u8)(a->w - x0 < PIC_W ? a->w - x0 : PIC_W);
			if (g == gy0 && x0 == px0) sat = at;
			at += (u16)pw * ny + 2 * 16 + (pw > SPR_W ? 2 * SPR_REC : SPR_REC); /* (2 * 16: sHc) */
		}
	}
	ny = (u8)(a->h - gy0 < SPR_H ? a->h - gy0 : SPR_H);
	pw = (u8)(a->w - px0 < PIC_W ? a->w - px0 : PIC_W);
	nx = (u8)(a->w - ax0 < SPR_W ? a->w - ax0 : SPR_W);
	BIG_GET16(BIG_APIC, apBase16 + sat, W.p.sl, (u16)pw * ny);
	col = W.p.sl + (ax0 - px0) - (lo >> 1); /* (the pixel at mx on a slice line: col[mx]) */
	return 1;
}

/* the leftover sprites as last time (each one's record against its BIG_PAINTSIG one, which it then is)? */
static u8 paint_same(void) {
	P(same) = 1, P(j) = 0;
	for (n = (s8)(nvs - 1); n >= (s8)firstActorSprite; n--) {
		P(vp) = &vs[n];
		if (v->hw >= 0) continue;
		memset(W.p.hdr, 0, sizeof(W.p.hdr));
		P(len) = sizeof(W.p.hdr);
		if (paint_find()) {
			W.p.hdr[0] = 1, W.p.hdr[1] = (u8)lo, W.p.hdr[2] = (u8)(lo >> 8);
			W.p.hdr[3] = (u8)v->y, W.p.hdr[4] = (u8)(v->y >> 8), W.p.hdr[5] = (u8)ax0, W.p.hdr[6] = (u8)(ax0 >> 8);
			W.p.hdr[7] = ny, W.p.hdr[8] = nx, W.p.hdr[9] = pw;
			P(len) += (u16)pw * ny;
		} else over_limit(); /* (its actor's picture was not kept: not painted) */
		at = 0; /* (at: the record differs) */
		if (P(same) && P(j) < paintN) {
			big_get(BIG_PAINTSIG + (u32)P(j) * PAINT_REC, W.p.old, P(len));
			if (memcmp(W.p.old, W.p.hdr, P(len))) at = 1;
		} else at = 1;
		if (at) {
			P(same) = 0;
			big_put(BIG_PAINTSIG + (u32)P(j) * PAINT_REC, W.p.hdr, P(len));
		}
		P(j)++;
	}
	if (P(j) != paintN) P(same) = 0;
	paintN = P(j);
	return P(same);
}

/* a cell's pixels (W.p.px, decoded) painted from the slice: kept where its cover mask's bit is set,
 * else, in lines cy0 .. cy1 and columns cx0 .. cx1, the slice's pixel where it is not TRANSP (W.p.keep:
 * kept or painted); 1 if one was painted (on the C64: src/p4/paint.s) */
#ifdef __CC65__
u8 paint_px(void);
#else
static u8 paint_px(void) {
	static u8 ii, yy, xx, ee;
	static const u8 *q;
	ee = 0;
	for (ii = 0, yy = 0, q = W.p.rp; yy < 8; yy++) {
		for (xx = 0; xx < 4; xx++, ii++, W.p.pm >>= 1) {
			W.p.keep[ii] = (u8)(W.p.pm & 1);
			if (W.p.keep[ii] || yy < W.p.cy0 || yy > W.p.cy1 || xx < W.p.cx0 || xx > W.p.cx1 || q[xx] == TRANSP) continue;
			W.p.px[ii] = q[xx], W.p.keep[ii] = 1, ee = 1;
		}
		if (yy >= W.p.cy0 && yy <= W.p.cy1) q += W.p.rpw;
	}
	return ee;
}
#endif

static void compose_paint(void) {
	if (paint_same()) { /* (only the rows painted in last time and composed again since: FX_DONE now) */
		for (any = 0, r = 0; r < ROWS; r++)
			if (fx[r] & FX_P) fx[r] &= ~FX_DONE;
			else any |= fx[r];
		if (!(any & FX_DONE)) goto done; /* (nothing to paint) */
	} else if (paintAny) paint_restore();
	for (n = (s8)(nvs - 1); n >= (s8)firstActorSprite; n--) {
		P(vp) = &vs[n];
		if (v->hw >= 0) continue;
		if (!paint_find()) continue;
		/* its cells: rows of y .. y + ny - 1, columns of mx = lo >> 1 .. (lo >> 1) + nx - 1 (on the screen) */
		y0 = v->y < 0 ? 0 : v->y;
		if (y0 >= SCREEN_H || v->y + ny <= 0) continue;
		r0 = (u8)(y0 >> 3);
		r1 = (u8)((v->y + ny - 1 < SCREEN_H ? v->y + ny - 1 : SCREEN_H - 1) >> 3);
		mx = lo >> 1;
		if (mx + nx <= 0 || mx >= MCW) continue;
		c0 = (u8)(mx < 0 ? 0 : mx >> 2);
		c1 = (u8)((mx + nx - 1 < MCW ? mx + nx - 1 : MCW - 1) >> 2);
		for (r = r0; r <= r1; r++) {
			if (P(same) && !(fx[r] & FX_DONE)) continue;
			any = 0;
			disp_get(r, rowbuf);
			if (!(fx[r] & FX_P)) { /* (as it was) */
				big_put(BIG_UNPAINT + r * (u16)sizeof(rowbuf), rowbuf, sizeof(rowbuf));
				fx[r] |= FX_P, paintAny = 1;
			}
			g = v->y - r * 8; /* (the sprite's line 0 in the row's cells) */
			W.p.cy0 = (u8)(g > 0 ? g : 0), W.p.cy1 = (u8)(g + ny - 1 < 7 ? g + ny - 1 : 7);
			for (c = c0; c <= c1; c++) {
				cr = cov[r][c];
				if (cr == 0xFF) continue; /* (all drawn over) */
				cell_decode(&rowbuf[c], area_bg(r * 8), W.p.px);
				W.p.pm = cr ? covMask[cr - 1] : 0;
				x0 = (lo >> 1) - c * 4; /* (the sprite's column 0 in the cell) */
				W.p.cx0 = (u8)(x0 > 0 ? x0 : 0), W.p.cx1 = (u8)(x0 + nx - 1 < 3 ? x0 + nx - 1 : 3);
				W.p.rp = col + (W.p.cy0 - g) * pw + c * 4, W.p.rpw = pw;
				if (!paint_px()) continue;
				cell_encode_p(&rowbuf[c], area_bg(r * 8), W.p.px, W.p.keep);
				if (nsplits) paint_refix(r, &rowbuf[c]);
				any = 1;
			}
			if (any) disp_put(r, rowbuf);
		}
	}
done:
	for (r = 0; r < ROWS; r++) fx[r] = (fx[r] & ~FX_DONE) | (fx[r] & FX_P) << 1; /* (FX_P << 1: FX_DONE) */
}
#undef n
#undef k
#undef ny
#undef nx
#undef pw
#undef r
#undef r0
#undef r1
#undef c
#undef c0
#undef c1
#undef any
#undef i
#undef cr
#undef e
#undef ax0
#undef gy0
#undef px0
#undef g
#undef x0
#undef lo
#undef sy
#undef mx
#undef y0
#undef at
#undef sat
#undef col
#undef a
#undef v
#undef m
#undef P

/* the rows sprites are painted in, as they were before (compose_paint) */
static void paint_restore(void) {
	static u8 r;
	for (r = 0; r < ROWS; r++)
		if (fx[r] & FX_P) {
			big_get(BIG_UNPAINT + r * (u16)sizeof(rowbuf), rowbuf, sizeof(rowbuf));
			disp_put(r, rowbuf);
			fx[r] &= ~FX_P;
		}
	paintAny = 0;
}

/* every GFX_EVERY-th tick only (gfx.h gfx_pace; 2: an odd G.frame, src/c64.c alike), for speed: the display
 * stays as last composed in between; but a banner (pause, restart), and the frame after one, always */
u8 gfx_composes(void) {
	return gfx_pace == 1 || G.paused || G.restartQuery || lastPause;
}

/* ---- a compose skipped when nothing it reads has changed since the last one: it would show the same.
 * What it reads: the change marks (rows of the room window and verb cells, the text, everything), the
 * frame's layout and palette, the camera, the cursor and the mouse, the z-plane's generation, and the
 * tick's actors and their cels (made again each tick: compared with the last compose's, BIG_LAST).
 * The key is made in W (free between composes), the last one's read back a piece at a time after it. */
static u8 lastOk; /* BIG_LAST holds the last compose's key */
#define KEY ((u8 *)&W)
#define KEY_PIECE 64
static u16 key_make(void) {
	static u16 n;
	u8 *k = KEY;
	frame_make_k((Frame *)k);
	n = sizeof(Frame);
	memcpy(k + n, &G.screenStartStrip, sizeof(G.screenStartStrip)), n += sizeof(G.screenStartStrip);
	memcpy(k + n, &maskGen, 2), n += 2;
	k[n++] = kcOn = cursor_get(&kcRows, &kcHx, &kcHy, &kcCol);
	if (kcOn) {
		memcpy(k + n, kcRows, 32), n += 32;
		k[n++] = kcHx, k[n++] = kcHy, k[n++] = kcCol;
		memcpy(k + n, &G.mouseX, sizeof(G.mouseX)), n += sizeof(G.mouseX);
		memcpy(k + n, &G.mouseY, sizeof(G.mouseY)), n += sizeof(G.mouseY);
	}
	k[n++] = nactors, k[n++] = ncels;
	memcpy(k + n, actors, nactors * sizeof(ActorRef)), n += nactors * sizeof(ActorRef);
	memcpy(k + n, cels, ncels * sizeof(CelRef)), n += ncels * sizeof(CelRef);
	return n;
}
#define KEY_MAX (sizeof(Frame) + 2 + 2 + 1 + 32 + 3 + 4 + 2 + NUM_ACTORS * sizeof(ActorRef) + MAX_CELS * sizeof(CelRef))
typedef char key_fits[KEY_MAX + KEY_PIECE <= sizeof(W) && KEY_MAX <= BIG_LAST_SIZE ? 1 : -1];

/* 1: this compose would show what the last one did (motion_skip looked at the same marks before the actors
 * were drawn; here again, for a tick without it) */
static u8 compose_same(u16 n) {
	static u16 at, m;
	static u8 r;
	if (!lastOk || allDirty || covFull || lastPause) return 0;
	/* (marks_resolve, another bank, only if it has a mark to look at) */
	if (textChg == TC_RECTS) marks_resolve();
	else
		for (r = 0; r < ROWS; r++)
			if (scrDirty[r] == 2) {
				marks_resolve();
				break;
			}
	if (textChg || render_pend) return 0; /* (a redraw that waits: all of winDirty) */
	for (r = 0; r < ROWS; r++)
		if (scrDirty[r] || winDirty[r]) return 0;
	for (at = 0; at < n; at += m) {
		m = n - at;
		if (m > KEY_PIECE) m = KEY_PIECE;
		BIG_GET16(BIG_LAST, at, KEY + n, m); /* (the last key's length: its frame's place in it) */
		if (memcmp(KEY + at, KEY + n, m)) return 0;
	}
	return 1;
}

#ifndef __CC65__
u32 gfx_skipped; /* (the PC's count of composes skipped) */
#endif

/* gfx_motion: up to MOTION_RUN composes in a row skipped while only things move (LOOM64PLAYABLE.md): when
 * nothing but the actors, the camera, the room window's cells, the cursor or the z-plane changed since the
 * last one: no text, verb cells or rectangles, the frame's layout and palette the same, nothing marked all
 * changed, no banner, no full redraw to come in this tick. The display stays as it is; the next compose
 * shows it all (the marks are kept).
 * Decided before the tick's actors are drawn (gfx_actors_begin), so a skipped one costs neither their drawing
 * nor the key. So it is not known whether anything moved: a still picture's composes are skipped alike,
 * and one that finds nothing changed (compose_same) starts the count again as one shown does. What the
 * tick could still change after this (handleMouseOver, a verb under the mouse: none of Loom's shows it) waits
 * for the next compose that is not skipped: its marks stop that one's skip. */
#ifndef MOTION_RUN
#define MOTION_RUN 4 /* (the composes skipped in a row at most while only things move: 4, at the game's pace 3 a
                      * compose at least every 15th tick; the user's choice, LOOM64PLAYABLE.md 8b) */
#endif
/* the compose's pace (gfx.h gfx_every): the game every 3rd tick (with gfx_motion's skips: at least every 15th
 * while only things move), the test builds every 2nd as loomrt's C64 mode (tools/p3/host.c: P4_PACE) */
#ifndef GFX_EVERY
#ifdef GAME
#define GFX_EVERY 3
#else
#define GFX_EVERY 2
#endif
#endif
u8 gfx_every = GFX_EVERY;
#if defined(GAME) || defined(GFX_MOTION) /* (GFX_MOTION: a test build with it, to measure) */
u8 gfx_motion = 1;
#else
u8 gfx_motion; /* (the test builds compose as loomrt does; tools/p3/host.c: P4_MOTION=1) */
#endif
#ifndef __CC65__
u32 gfx_motion_skips;
#endif
#ifdef __CC65__
#pragma optimize(push, off) /* (the optimizer rewrites inline assembly) */
/* the change marks of the text, the rectangles and the verb cells, together: 0 none, 2 only such that may be no
 * change (marks_resolve) */
static u8 ms_marks(void) {
	__asm__("lda %v", textChg);
	__asm__("ldx #%b", (u8)(ROWS - 1));
mm_r:
	__asm__("ora %v,x", scrDirty);
	__asm__("dex");
	__asm__("bpl %g", mm_r);
	__asm__("ldx #0");
	return __A__;
}
/* 0: the palette is the last compose's */
static u8 ms_pal(void) {
	__asm__("ldx #15");
mp_c:
	__asm__("lda %v+%w,x", G, (unsigned)offsetof(Engine, shadowPalette));
	__asm__("and #15");
	__asm__("tay");
	__asm__("lda %v,y", ega);
	__asm__("eor %v+%w,x", lastFrame, (unsigned)offsetof(Frame, pal));
	__asm__("bne %g", mp_d);
	__asm__("dex");
	__asm__("bpl %g", mp_c);
mp_d:
	__asm__("ldx #0");
	return __A__;
}
#pragma optimize(pop)
#else
static u8 ms_marks(void) {
	u8 r, m = textChg;
	for (r = 0; r < ROWS; r++) m |= scrDirty[r];
	return m;
}
static u8 ms_pal(void) {
	u8 r;
	for (r = 0; r < 16; r++)
		if (lastFrame.pal[r] != C64COL(r)) return 1;
	return 0;
}
#endif
static u8 motion_skip(void) {
	static u8 m;
	if (!gfx_motion || gfx_motionSkipped >= MOTION_RUN || !lastOk || allDirty || covFull || G.fullRedraw) return 0;
	m = ms_marks();
	if (m) {
		if (m & 1) return 0;
		marks_resolve();
		if (ms_marks()) return 0;
	}
	/* the frame's layout and palette as the last compose's (FRAME_MAKE's fields. The ifs: cc65 2.19 makes wrong
	 * code of x != (a && b && c)) */
#define LF lastFrame
	if (LF.screenB != G.screenB || LF.screenH != G.screenH || LF.haveRc != haveRc || LF.rcBg != rcBg || LF.rcH != rcH) return 0;
	m = 0;
	if (G.currentRoom) m = 1;
	if (LF.room0 != m) return 0;
	if (!haveRc) m = 0;
	if (rcRoom != G.roomResource) m = 0;
	if (LF.roomShown != m) return 0;
#undef LF
	if (ms_pal()) return 0;
#ifndef __CC65__
	gfx_motion_skips++;
#endif
	return ++gfx_motionSkipped;
}

/* 1: composed (else the display stays as it is) */
#if defined(CTIME) && defined(__CC65__) /* (a measurement, test build only: each phase's cycles, CIA 2's timers as one
 * 32-bit count; tools/vice/p3.py PEEK=_ctm:80,_ctn:6 reads them at the end) */
u32 ctm[2][10]; /* [all actors as last time][phase] */
u16 ctn[3];     /* composes: not all the same, all the same, entered (skipped ones too) */
u16 ctr[3];     /* (the cell cache: lookups, found, generations) */
static u32 ct0, ctp[10];
static u8 ctOn;
static u32 cyc(void) {
	static u8 a, b, c, d;
	if (!ctOn) {
		*(volatile u8 *)0xdd0d = 0x7f;
		*(volatile u8 *)0xdd04 = 0xff, *(volatile u8 *)0xdd05 = 0xff;
		*(volatile u8 *)0xdd06 = 0xff, *(volatile u8 *)0xdd07 = 0xff;
		*(volatile u8 *)0xdd0f = 0x51;
		*(volatile u8 *)0xdd0e = 0x11;
		ctOn = 1;
	}
	do {
		d = *(volatile u8 *)0xdd07, c = *(volatile u8 *)0xdd06;
		b = *(volatile u8 *)0xdd05, a = *(volatile u8 *)0xdd04;
	} while (d != *(volatile u8 *)0xdd07 || c != *(volatile u8 *)0xdd06);
	return ~((u32)d << 24 | (u32)c << 16 | (u32)b << 8 | a);
}
void __fastcall__ ct(u8 i) { u32 t_ = cyc(); ctp[i] += t_ - ct0; ct0 = t_; }
void ct_begin(void) { memset(ctp, 0, sizeof(ctp)); ct0 = cyc(); ctn[2]++; }
#define CT(i) ct(i);
#define CT_BEGIN ct_begin();
#ifdef CTIME_PAR
u32 cteO[56], cteLO[56]; /* (of them, the ticks that do not compose: src/engine/loop.c ct_fold) */
#endif
u32 cte[56], cteL[56]; /* (the engine's tick, src/engine/loop.c scummLoop and inside: each part's cycles; of them
                        * loading) */
u32 ctLoad; /* (src/lib/res.c res_get, src/p4/plat.c big_load: the cycles loading, ct_load) */
u16 ctLoadN;
static u32 ctL0;
static u8 ceR[4], ceL[4], ceI, ceD[4]; /* (ce: CIA 2's count then, ctLoad then) */
#pragma optimize(push, off)
/* the cycles since the last ce to part i's (0xFF: none) */
void __fastcall__ ce(u8 i) {
	__asm__("asl a");
	__asm__("asl a");
	__asm__("sta %v", ceI); /* (i * 4; 0xFF: 0xFC) */
ce_rd:
	__asm__("ldy $dd07");
	__asm__("ldx $dd06");
	__asm__("lda $dd05");
	__asm__("sta %v+1", ceD);
	__asm__("lda $dd04");
	__asm__("sta %v", ceD);
	__asm__("cpy $dd07");
	__asm__("bne %g", ce_rd);
	__asm__("cpx $dd06");
	__asm__("bne %g", ce_rd);
	__asm__("stx %v+2", ceD);
	__asm__("sty %v+3", ceD);
	__asm__("lda %v", ceI);
	__asm__("cmp #$FC");
	__asm__("bne %g", ce_add);
	__asm__("jmp %g", ce_keep);
ce_add:
	__asm__("tax");
	/* cte[i] += ceR - ceD (a count down) */
	__asm__("sec");
	__asm__("lda %v", ceR);
	__asm__("sbc %v", ceD);
	__asm__("sta tmp1");
	__asm__("lda %v+1", ceR);
	__asm__("sbc %v+1", ceD);
	__asm__("sta tmp2");
	__asm__("lda %v+2", ceR);
	__asm__("sbc %v+2", ceD);
	__asm__("sta tmp3");
	__asm__("lda %v+3", ceR);
	__asm__("sbc %v+3", ceD);
	__asm__("sta tmp4");
	__asm__("clc");
	__asm__("lda %v,x", cte);
	__asm__("adc tmp1");
	__asm__("sta %v,x", cte);
	__asm__("lda %v+1,x", cte);
	__asm__("adc tmp2");
	__asm__("sta %v+1,x", cte);
	__asm__("lda %v+2,x", cte);
	__asm__("adc tmp3");
	__asm__("sta %v+2,x", cte);
	__asm__("lda %v+3,x", cte);
	__asm__("adc tmp4");
	__asm__("sta %v+3,x", cte);
	/* cteL[i] += ctLoad - ceL */
	__asm__("sec");
	__asm__("lda %v", ctLoad);
	__asm__("sbc %v", ceL);
	__asm__("sta tmp1");
	__asm__("lda %v+1", ctLoad);
	__asm__("sbc %v+1", ceL);
	__asm__("sta tmp2");
	__asm__("lda %v+2", ctLoad);
	__asm__("sbc %v+2", ceL);
	__asm__("sta tmp3");
	__asm__("lda %v+3", ctLoad);
	__asm__("sbc %v+3", ceL);
	__asm__("sta tmp4");
	__asm__("clc");
	__asm__("lda %v,x", cteL);
	__asm__("adc tmp1");
	__asm__("sta %v,x", cteL);
	__asm__("lda %v+1,x", cteL);
	__asm__("adc tmp2");
	__asm__("sta %v+1,x", cteL);
	__asm__("lda %v+2,x", cteL);
	__asm__("adc tmp3");
	__asm__("sta %v+2,x", cteL);
	__asm__("lda %v+3,x", cteL);
	__asm__("adc tmp4");
	__asm__("sta %v+3,x", cteL);
ce_keep:
	__asm__("ldx #3");
ce_k:
	__asm__("lda %v,x", ceD);
	__asm__("sta %v,x", ceR);
	__asm__("lda %v,x", ctLoad);
	__asm__("sta %v,x", ceL);
	__asm__("dex");
	__asm__("bpl %g", ce_k);
	/* (the time in here itself: not counted, ceR read again) */
ce_rd2:
	__asm__("ldy $dd07");
	__asm__("ldx $dd06");
	__asm__("lda $dd05");
	__asm__("sta %v+1", ceR);
	__asm__("lda $dd04");
	__asm__("sta %v", ceR);
	__asm__("cpy $dd07");
	__asm__("bne %g", ce_rd2);
	__asm__("cpx $dd06");
	__asm__("bne %g", ce_rd2);
	__asm__("stx %v+2", ceR);
	__asm__("sty %v+3", ceR);
}
#pragma optimize(pop)
u32 __fastcall__ ct_now(void) { return cyc(); }
void __fastcall__ ct_load(u8 end) {
	if (!end) ctL0 = cyc();
	else ctLoad += cyc() - ctL0, ctLoadN++;
}
static void ct_end(void) {
	u8 i, k, all = nactors > 0;
	for (k = 0; k < nactors; k++)
		if (apSame[k] != 2) all = 0;
	ctn[all]++;
	for (i = 0; i < 10; i++) ctm[all][i] += ctp[i];
}
#else
#define CT(i)
#define CT_BEGIN
#define ct_end()
#endif
u8 gfx_compose(void) {
	u16 clashes, n;
	if (!gfx_composes()) return 0;
	CT_BEGIN
	n = key_make();
	CT(0)
	if (compose_same(n)) {
		if (gfx_motionSkipped != 0xFF) gfx_motionSkipped = 0; /* (GFX_NOW's holds until there is something to show) */
#ifndef __CC65__
		gfx_skipped++;
#endif
		return 0;
	}
	gfx_motionSkipped = 0;
	CT(1)
	if (render_pend || render_deferN) { /* (the room's redraw, now that it is shown (or, at a banner, the queue alone);
	                                     * the key again: its scratch, maskGen) */
		render_settle(1);
		n = key_make();
	}
	big_put(BIG_LAST, KEY, n);
	lastOk = 1;
	gfx_st.frames++;
	CT(2)
	clashes = compose_bitmap();
	CT(3)
	compose_splits();
	CT(4)
	compose_sprites();
	CT(5)
	sprites_end();
	CT(6)
	mux_compose();
	CT(7)
	if (gfx_st.dropped) compose_paint();
	else {
		if (paintAny) paint_restore();
		paintN = 0;
	}
	CT(8)
	gfx_st.clashes = clashes;
	gfx_st.clashFrames += clashes > 0;
	ct_end();
	return 1;
}

#ifdef GAME
/* the last composed frame's display program in the game's interrupt's form (src/game/irq.s), made in W
 * (the compose's scratch: the caller copies it before the engine runs again): d015, mc1, mc2, the count,
 * the background at the frame's top (bg0: a frame may have no entry for it), the cursor's entry ($FF: none
 * the interrupt may move) and its hotspot (x, y), then 9 columns NDP bytes apart: line, kind, hardware sprite, x's low byte, $D010 and
 * $D01C as whole values, y, colour, sprite block pointer. The whole values as tools/mkspike makes them
 * from loomrt's dump (gfx_vic_dump): what each entry leaves them at, from the frame's last writes (the
 * first uses at its end: the next frame starts with those). */
const u8 *gfx_irq_table(void) {
	static u8 msb[8], mc[8], n, h, d010, d01c, d015;
	u8 *t = (u8 *)&W;
	const DEntry *e;
	const VSprite *v;
	int x;
	memset(msb, 0, sizeof(msb));
	memset(mc, 0, sizeof(mc));
	d015 = 0;
	for (n = 0; n < ndp; n++) {
		e = &dp[n];
		if (e->kind != DP_SPRITE) continue;
		v = &vs[e->vs];
		h = (u8)e->hw;
		msb[h] = (u8)(((SPRX0 + v->x) & 0x1FF) >> 8), mc[h] = v->mc;
		d015 |= bitOf[h];
	}
	t[0] = d015, t[1] = lastMc1, t[2] = lastMc2, t[3] = ndp, t[4] = area_bg(0);
	{ /* the cursor (vs[0] when shown) for the interrupt to move: its entry, if its hardware sprite is its
	   * own in this frame (then no deadline depends on its place); its hotspot */
		static const u16 *rows;
		static u8 hx, hy, col, ci, k;
		ci = 0xFF;
		if (cursor_get(&rows, &hx, &hy, &col)) {
			for (n = 0; n < ndp; n++)
				if (dp[n].kind == DP_SPRITE && dp[n].vs == 0) ci = n;
			for (n = 0; ci != 0xFF && n < ndp; n++)
				if (n != ci && dp[n].kind == DP_SPRITE && dp[n].hw == dp[ci].hw) ci = 0xFF;
		}
		k = ci;
		t[5] = k, t[6] = hx, t[7] = hy;
	}
	t += 8;
	for (n = 0; n < ndp; n++, t++) {
		e = &dp[n];
		t[0] = (u8)e->line, t[NDP] = e->kind, t[2 * NDP] = (u8)e->hw;
		t[7 * NDP] = e->value;
		if (e->kind == DP_SPRITE) {
			v = &vs[e->vs];
			h = (u8)e->hw;
			x = (SPRX0 + v->x) & 0x1FF;
			msb[h] = (u8)(x >> 8), mc[h] = v->mc;
			t[3 * NDP] = (u8)x, t[6 * NDP] = (u8)(SPRY0 + v->y), t[7 * NDP] = v->own;
			t[8 * NDP] = (u8)(0x40 + e->vs); /* (block n at $D000 + 64 n: bank 3's block 64 + n) */
		}
		d010 = d01c = 0;
		for (h = 0; h < 8; h++)
			if (msb[h]) d010 |= bitOf[h];
		for (h = 0; h < 8; h++)
			if (mc[h]) d01c |= bitOf[h];
		t[4 * NDP] = d010, t[5 * NDP] = d01c;
	}
	return (const u8 *)&W;
}
typedef char irq_tab_fits_w[GFX_IRQ_TAB_SIZE <= sizeof(W) && NDP == 49 ? 1 : -1];
#endif

/* "LOOMVIC2" in ASCII (cc65 makes a string literal PETSCII) */
static const u8 magic[8] = { 0x4c, 0x4f, 0x4f, 0x4d, 0x56, 0x49, 0x43, 0x32 };

void gfx_vic_dump(void (*out)(const void *p, u16 len)) {
	static u8 h[8], idx[MAX_VS], rec[8], zero = 0;
	u8 n, r, nshown = 0;
	const DEntry *e;
	const VSprite *v;
	int x;
	for (n = 0; n < nvs; n++)
		if (vs[n].hw >= 0) idx[n] = nshown++;
		else idx[n] = 0xFF;
	h[0] = area_bg(0), h[1] = lastMc1, h[2] = lastMc2, h[3] = nshown, h[4] = ndp, h[5] = h[6] = h[7] = 0;
	out(magic, 8);
	out(h, 8);
	for (r = 0; r < ROWS; r++) {
		disp_get(r, rowbuf);
		out(rowbuf, sizeof(rowbuf));
	}
	for (n = 0; n < nvs; n++)
		if (vs[n].hw >= 0) {
			spr_get(n, sdata);
			out(sdata, 63);
			out(&zero, 1);
		}
	for (n = 0; n < ndp; n++) {
		e = &dp[n];
		memset(rec, 0, sizeof(rec));
		rec[0] = (u8)e->line, rec[1] = e->kind, rec[6] = e->value;
		if (e->kind == DP_SPRITE) {
			v = &vs[e->vs];
			x = (SPRX0 + v->x) & 0x1FF;
			rec[2] = (u8)e->hw, rec[3] = (u8)x, rec[4] = (u8)((x >> 8) | v->mc << 1);
			rec[5] = (u8)(SPRY0 + v->y), rec[6] = v->own, rec[7] = idx[e->vs];
		}
		out(rec, 8);
	}
}
