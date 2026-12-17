/* loomrt - C64 mode (see c64.h). The frame is built as VIC-II state, a multicolour bitmap (40x25
 * cells) plus 8 hardware sprites, and then drawn from that state only, so nothing on screen can
 * break the hardware's rules. GPLv2+. */
#include "c64.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "c64pack.h"
#include "charset.h"
#include "costume.h"
#include "render.h"
#include "vm_internal.h"

#define COLS 40
#define ROWS 25
#define MCW 160 /* multicolour pixels per line */
#define TRANSP 0xFF
#define SPR_W 12 /* multicolour sprite: 12x21 (24x21 game pixels) */
#define SPR_H 21
#define MAX_VSPRITES 128

typedef struct {
	uint8_t bm[8], scr, col;
} Cell;

typedef struct {
	uint16_t room, nr, xc, yc, wc, hc;
	const uint8_t *cells;
} ObjEnt;

typedef struct {
	uint32_t hash;
	uint16_t wc, hc;
	const uint8_t *cells;
} VimgEnt;

typedef struct {
	uint16_t cost;
	uint32_t off;
	uint16_t w, h;
	const uint8_t *px;
	uint8_t *owned; /* converted here (not in the pack) */
} CelEnt;

static struct {
	int active;
	uint8_t *data;
	uint8_t pal[16][3], ega[16];
	const uint8_t *room[256];
	ObjEnt *objs;
	int nobjs;
	VimgEnt *vimgs;
	int nvimgs;
	CelEnt *cels;
	int ncels, capcels;
	int haveFont, fontN;
	uint8_t fw[256], frows[256][8];
} P;

/* the room as the C64 holds it: cells for the whole room width */
static Cell *rc;
static int rcW, rcH, rcBg, rcRoom = -1;
/* the screen (0) and text (1) layers at multicolour resolution: EGA colours, TRANSP = see-through */
static uint8_t lay[2][SCREEN_H][MCW];
/* verb images: whole cells over the screen layer */
static Cell vcell[ROWS][COLS];
static uint8_t vvalid[ROWS][COLS];

static int nglyphs; /* text, see c64_layer_glyph */
static void glyphs_clear(int layer, int x1, int y1, int x2, int y2);

typedef struct {
	int ox, oy, w, h; /* game pixel x of column 0 (multicolour pixel i covers ox+2i, ox+2i+1), screen y */
	uint8_t *px;      /* C64 colours, TRANSP */
	uint8_t *pxs;     /* the same, each cel reduced by the per-scene rule (only with it on) */
} ActorImg;
static ActorImg actors[NUM_ACTORS];
static int nactors;

static struct {
	int sprites, dropped, missing, clashes, frames;
	int maxSprites, maxWanted, dropFrames, clashFrames; /* over the whole run */
	int splitBad;                                       /* cells a background split could not fix */
	/* the per-scene rule (with it on): frames and actor pixels unlike the usual rule; frames in rooms
	 * the table lacks (the usual rule's colours there); the cels shown: distinct cels and the bytes of
	 * their 4-bit RLE (loom64's form now), distinct reduced variants and the bytes of their 2-bit RLE */
	long sceneFrames, sceneDiffFrames, scenePixels, sceneDiffPixels, sceneFallback;
	long cels, celBytes4, variants, varBytes2;
	double errUsual, errScene;  /* summed colour distance of each shown actor pixel to its true colour */
	long errFarUsual, errFarScene; /* pixels shown as a clearly different colour (distance > FAR) */
	char line[800];
} st;

/* --- the per-scene colour rule (c64.h) --- */
static int sceneMode, sceneCollect;
static int sceneMc[256][2];
static double sceneCount[256][16];

/* a set of 64-bit keys (open addressing; 0 is never a key) */
typedef struct {
	uint64_t *k;
	size_t cap, n;
} KeySet;
static KeySet seenCels, seenVariants;

static int keyset_add(KeySet *ks, uint64_t key) {
	if (!key) key = 1;
	if (ks->n * 2 >= ks->cap) {
		KeySet o = *ks;
		ks->cap = o.cap ? o.cap * 2 : 1 << 14;
		ks->k = calloc(ks->cap, sizeof(uint64_t));
		ks->n = 0;
		for (size_t i = 0; i < o.cap; i++)
			if (o.k[i]) keyset_add(ks, o.k[i]);
		free(o.k);
	}
	size_t i = (size_t)(key * 0x9E3779B97F4A7C15ull >> 20) & (ks->cap - 1);
	while (ks->k[i]) {
		if (ks->k[i] == key) return 0;
		i = (i + 1) & (ks->cap - 1);
	}
	ks->k[i] = key;
	ks->n++;
	return 1;
}

static uint64_t fnv(uint64_t h, const void *p, size_t n) {
	const uint8_t *b = p;
	for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 0x100000001B3ull;
	return h;
}

/* --- pack --- */

static uint32_t rd32le(const uint8_t *p) { return (uint32_t)(p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24); }

int c64_load(const char *path, char *err, int errLen) {
	FILE *f = fopen(path, "rb");
	if (!f) {
		snprintf(err, (size_t)errLen, "%s: cannot open (make the pack with tools/c64conv, see README)", path);
		return -1;
	}
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	uint8_t *d = malloc((size_t)(n > 0 ? n : 1));
	if (!d || n < 16 || fread(d, 1, (size_t)n, f) != (size_t)n || memcmp(d, C64_PACK_MAGIC, 8) != 0 ||
	    rd32le(d + 8) != C64_FORMAT_VERSION) {
		fclose(f);
		free(d);
		snprintf(err, (size_t)errLen, "%s: not a C64 pack of format %d", path, C64_FORMAT_VERSION);
		return -1;
	}
	fclose(f);
	memset(&P, 0, sizeof(P));
	P.data = d;
	for (int i = 0; i < 16; i++) P.ega[i] = (uint8_t)i;
	int haveP = 0;
	for (long p = 12; p + 8 <= n;) {
		const uint8_t *s = d + p;
		if (!memcmp(s, "END", 4)) break;
		uint32_t len = rd32le(s + 4);
		const uint8_t *b = s + 8;
		if (p + 8 + (long)len > n) break;
		if (!memcmp(s, "PAL ", 4) && len >= 48) {
			memcpy(P.pal, b, 48);
			haveP = 1;
		} else if (!memcmp(s, "EGA ", 4) && len >= 16) {
			for (int i = 0; i < 16; i++) P.ega[i] = b[i] & 15;
		} else if (!memcmp(s, "ROOM", 4) && len >= 7) {
			P.room[rd16(b) & 255] = b;
		} else if (!memcmp(s, "OBJ ", 4) && len >= 12) {
			P.objs = realloc(P.objs, (size_t)(P.nobjs + 1) * sizeof(ObjEnt));
			ObjEnt *o = &P.objs[P.nobjs++];
			o->room = rd16(b), o->nr = rd16(b + 2), o->xc = rd16(b + 4), o->yc = rd16(b + 6);
			o->wc = rd16(b + 8), o->hc = rd16(b + 10), o->cells = b + 12;
		} else if (!memcmp(s, "VIMG", 4) && len >= 8) {
			P.vimgs = realloc(P.vimgs, (size_t)(P.nvimgs + 1) * sizeof(VimgEnt));
			VimgEnt *v = &P.vimgs[P.nvimgs++];
			v->hash = rd32le(b), v->wc = rd16(b + 4), v->hc = rd16(b + 6), v->cells = b + 8;
		} else if (!memcmp(s, "FONT", 4) && len >= 2) {
			P.fontN = b[0];
			for (int c = 0; c < P.fontN && 2 + c * 9 + 9 <= (int)len; c++) {
				P.fw[c] = b[2 + c * 9];
				memcpy(P.frows[c], b + 2 + c * 9 + 1, 8);
			}
			P.haveFont = 1;
		} else if (!memcmp(s, "CEL ", 4) && len >= 10) {
			if (P.ncels == P.capcels) {
				P.capcels = P.capcels ? P.capcels * 2 : 4096;
				P.cels = realloc(P.cels, (size_t)P.capcels * sizeof(CelEnt));
			}
			CelEnt *c = &P.cels[P.ncels++];
			c->cost = rd16(b), c->off = rd32le(b + 2), c->w = rd16(b + 6), c->h = rd16(b + 8), c->px = b + 10;
			c->owned = NULL;
		}
		p += 8 + (long)len;
	}
	if (!haveP) {
		snprintf(err, (size_t)errLen, "%s: no palette", path);
		free(d);
		memset(&P, 0, sizeof(P));
		return -1;
	}
	P.active = 1;
	c64_reset();
	return 0;
}

int c64_active(void) { return P.active; }

void c64_reset(void) {
	memset(lay, TRANSP, sizeof(lay));
	nglyphs = 0;
	memset(vvalid, 0, sizeof(vvalid));
	rcRoom = -1;
}

static int col_dist(int a, int b) {
	int dr = P.pal[a][0] - P.pal[b][0], dg = P.pal[a][1] - P.pal[b][1], db = P.pal[a][2] - P.pal[b][2];
	return 3 * dr * dr + 4 * dg * dg + 2 * db * db;
}

/* an EGA colour as the game shows it (shadow palette), in C64 colours */
static uint8_t c64col(int ega) { return P.ega[G.shadowPalette[ega & 15] & 15]; }

/* --- cells --- */

static void cell_decode(const Cell *c, int bg, uint8_t px[32]) {
	const uint8_t cols[4] = { (uint8_t)bg, (uint8_t)(c->scr >> 4), (uint8_t)(c->scr & 15), (uint8_t)(c->col & 15) };
	for (int y = 0; y < 8; y++)
		for (int x = 0; x < 4; x++) px[y * 4 + x] = cols[(c->bm[y] >> (6 - 2 * x)) & 3];
}

/* the best cell for 32 pixels: background + the 3 colours that matter most; `keep` pixels (drawn over
 * the cell: text, boxes) win their colours first, the rest go to the nearest remaining colour */
static int cell_encode(Cell *c, int bg, const uint8_t px[32], const uint8_t *keep) {
	int count[16] = { 0 }, kcount[16] = { 0 };
	for (int i = 0; i < 32; i++) {
		count[px[i]]++;
		if (keep && keep[i]) kcount[px[i]]++;
	}
	int slot[3] = { -1, -1, -1 }, ns = 0, clash = 0;
	for (int pass = 0; pass < 2; pass++)
		while (ns < 3) {
			int best = -1;
			for (int k = 0; k < 16; k++) {
				if (k == bg || k == slot[0] || k == slot[1] || k == slot[2]) continue;
				int v = pass == 0 ? kcount[k] : count[k];
				if (v > 0 && (best < 0 || v > (pass == 0 ? kcount[best] : count[best]))) best = k;
			}
			if (best < 0) break;
			slot[ns++] = best;
		}
	uint8_t map[16];
	for (int k = 0; k < 16; k++) {
		int code = -1;
		if (k == bg) code = 0;
		for (int s = 0; s < 3; s++)
			if (slot[s] == k) code = s + 1;
		if (code < 0) { /* no room for this colour: the nearest that has one */
			int bd = col_dist(k, bg);
			code = 0;
			for (int s = 0; s < ns; s++) {
				int dd = col_dist(k, slot[s]);
				if (dd < bd) bd = dd, code = s + 1;
			}
			if (count[k]) clash = 1;
		}
		map[k] = (uint8_t)code;
	}
	for (int y = 0; y < 8; y++) {
		uint8_t b = 0;
		for (int x = 0; x < 4; x++) b |= (uint8_t)(map[px[y * 4 + x]] << (6 - 2 * x));
		c->bm[y] = b;
	}
	c->scr = (uint8_t)(((slot[0] < 0 ? 0 : slot[0]) << 4) | (slot[1] < 0 ? 0 : slot[1]));
	c->col = (uint8_t)(slot[2] < 0 ? 0 : slot[2]);
	return clash;
}

/* fallback when the pack lacks an image: fit 320-wide EGA pixels into cells (left pixel of each pair) */
static void fit_region(Cell *dst, int dstPitch, const uint8_t *pix, int pitch, int wc, int hc, int bg) {
	for (int cy = 0; cy < hc; cy++)
		for (int cx = 0; cx < wc; cx++) {
			uint8_t px[32];
			for (int y = 0; y < 8; y++)
				for (int x = 0; x < 4; x++) px[y * 4 + x] = P.ega[pix[(cy * 8 + y) * pitch + cx * 8 + 2 * x] & 15];
			cell_encode(&dst[cy * dstPitch + cx], bg, px, NULL);
		}
	st.missing++;
}

/* --- room canvas --- */

void c64_room_background(const RoomCanvas *c, int room) {
	int wc = c->width / 8, hc = c->height / 8;
	if (rcRoom != room || rcW != wc || rcH != hc) {
		free(rc);
		rc = calloc((size_t)wc * hc + 1, sizeof(Cell));
		rcW = wc, rcH = hc, rcRoom = room;
	}
	const uint8_t *r = P.room[room & 255];
	if (r && rd16(r + 2) == wc && rd16(r + 4) == hc) {
		rcBg = r[6] & 15;
		memcpy(rc, r + 7, (size_t)wc * hc * sizeof(Cell));
	} else {
		rcBg = 0;
		fit_region(rc, wc, c->pix, c->width, wc, hc, rcBg);
	}
}

void c64_room_object(const RoomCanvas *c, int room, int objNr, int x, int y, int w, int h) {
	if (!rc || rcRoom != room) return;
	for (int i = 0; i < P.nobjs; i++) {
		const ObjEnt *o = &P.objs[i];
		if (o->room != room || o->nr != objNr) continue;
		for (int cy = 0; cy < o->hc; cy++)
			for (int cx = 0; cx < o->wc; cx++) {
				int rx = o->xc + cx, ry = o->yc + cy;
				if (rx < rcW && ry < rcH) memcpy(&rc[ry * rcW + rx], o->cells + (cy * o->wc + cx) * C64_CELL_BYTES, sizeof(Cell));
			}
		return;
	}
	int x0 = x / 8, y0 = y / 8, x1 = (x + w + 7) / 8, y1 = (y + h + 7) / 8;
	if (x0 < 0) x0 = 0;
	if (y0 < 0) y0 = 0;
	if (x1 > rcW) x1 = rcW;
	if (y1 > rcH) y1 = rcH;
	if (x1 > x0 && y1 > y0) fit_region(&rc[y0 * rcW + x0], rcW, c->pix + y0 * 8 * c->width + x0 * 8, c->width, x1 - x0, y1 - y0, rcBg);
}

/* --- layers --- */

static void vcells_clear(int x1, int y1, int x2, int y2) {
	for (int cy = y1 / 8; cy <= y2 / 8 && cy < ROWS; cy++)
		for (int cx = x1 / 8; cx <= x2 / 8 && cx < COLS; cx++)
			if (cy >= 0 && cx >= 0) vvalid[cy][cx] = 0;
}

void c64_layer_clear(int text, int x1, int y1, int x2, int y2) {
	if (x1 < 0) x1 = 0;
	if (y1 < 0) y1 = 0;
	if (x2 >= SCREEN_W) x2 = SCREEN_W - 1;
	if (y2 >= SCREEN_H) y2 = SCREEN_H - 1;
	for (int y = y1; y <= y2; y++)
		for (int x = x1 / 2; x <= x2 / 2; x++) lay[text][y][x] = TRANSP;
	glyphs_clear(text, x1, y1, x2, y2);
	if (!text && x2 >= x1 && y2 >= y1) vcells_clear(x1, y1, x2, y2);
}

void c64_layer_box(int x1, int y1, int x2, int y2, int color) {
	if (x1 < 0) x1 = 0;
	if (y1 < 0) y1 = 0;
	if (x2 >= SCREEN_W) x2 = SCREEN_W - 1;
	if (y2 >= SCREEN_H) y2 = SCREEN_H - 1;
	for (int y = y1; y <= y2; y++)
		for (int x = x1 / 2; x <= x2 / 2; x++) lay[0][y][x] = (uint8_t)(color & 15);
	glyphs_clear(0, x1, y1, x2, y2);
}

/* Text: the glyphs are remembered, not painted. At compose time each line (glyphs the game placed
 * one after another) is laid out with the C64 font's own widths and kept centred where the game put it,
 * so the spacing is even even though the game measured the line in its 320-wide font. */
typedef struct {
	uint8_t layer, chr, color, shadow;
	int16_t x, y, drawTop;
} Glyph;
#define MAX_GLYPHS 4096
static Glyph glyphs[MAX_GLYPHS];

static int loom_width(int chr) { return charset_char_width(chr); }

/* drop the glyphs of a layer that overlap a rectangle (cleared or drawn over) */
static void glyphs_clear(int layer, int x1, int y1, int x2, int y2) {
	int k = 0;
	for (int i = 0; i < nglyphs; i++) {
		const Glyph *g = &glyphs[i];
		int gx2 = g->x + loom_width(g->chr) - 1, gy2 = g->y + 7;
		if (g->layer == layer && g->x <= x2 && gx2 >= x1 && g->y <= y2 && gy2 >= y1) continue;
		glyphs[k++] = *g;
	}
	nglyphs = k;
}

void c64_layer_glyph(int text, int chr, int x, int y, int drawTop, int color, int shadowType) {
	if (!P.haveFont || chr < 0 || chr >= P.fontN) return;
	glyphs_clear(text, x, y, x, y); /* drawn again in the same place */
	if (nglyphs >= MAX_GLYPHS) return;
	Glyph *g = &glyphs[nglyphs++];
	g->layer = (uint8_t)text, g->chr = (uint8_t)chr, g->color = (uint8_t)color, g->shadow = (uint8_t)shadowType;
	g->x = (int16_t)x, g->y = (int16_t)y, g->drawTop = (int16_t)drawTop;
}

/* drawBits1 with the C64 font, at multicolour pixel x */
static void paint_glyph(uint8_t *layer, const Glyph *gl, int x) {
	int y = gl->y, shadowType = gl->shadow, color = gl->color, drawTop = gl->drawTop;
	if (shadowType == 2) { /* SHADOW_OUTLINE */
		x++;
		y++;
	}
	const uint8_t *src = P.frows[gl->chr];
	int width = P.fw[gl->chr];
	uint8_t bits = 0, prevBits = 0;
	int leftShadePixel = 0;
#define PUT(px, py, c) do { int px_ = (px), py_ = (py); \
		if (px_ >= 0 && px_ < MCW && py_ >= 0 && py_ < SCREEN_H) layer[py_ * MCW + px_] = (uint8_t)(c); } while (0)
	for (int yy = 0; yy < 8 && yy + drawTop < SCREEN_H; yy++) {
		prevBits = (uint8_t)~bits;
		bits = src[yy];
		leftShadePixel = 1;
		for (int xx = 0; xx < width; xx++) {
			int dx = x + xx, dy = y + yy, on = (bits & (0x80 >> xx)) != 0;
			if (on && yy + drawTop >= 0) {
				if (shadowType == 1) { /* SHADOW_NORMAL */
					PUT(dx + 1, dy, 0);
					PUT(dx + 1, dy + 1, 0);
					PUT(dx, dy + 1, 0);
				} else if (shadowType == 2) {
					PUT(dx + 1, dy, 0);
					PUT(dx, dy + 1, 0);
					PUT(dx + 1, dy + 1, 0);
					if (leftShadePixel) {
						PUT(dx - 1, dy, 0);
						leftShadePixel = 0;
					}
					if (prevBits & (0x80 >> xx)) PUT(dx, dy - 1, 0);
				}
				PUT(dx, dy, color);
			} else if (!on) {
				leftShadePixel = 1;
			}
		}
	}
#undef PUT
}

static int glyph_order(const void *a, const void *b) {
	const Glyph *p = a, *q = b;
	if (p->layer != q->layer) return p->layer - q->layer;
	if (p->y != q->y) return p->y - q->y;
	return p->x - q->x;
}

/* paint every line of glyphs into the layers (copies of lay[]). A line that starts where a line just
 * above or below it starts is left-aligned (a paragraph); any other line stays centred where it was. */
static void paint_text(uint8_t out[2][SCREEN_H][MCW]) {
	static Glyph sorted[MAX_GLYPHS];
	static struct { int i, j, x0, x1, w; } runs[MAX_GLYPHS];
	int nruns = 0;
	memcpy(sorted, glyphs, (size_t)nglyphs * sizeof(Glyph));
	qsort(sorted, (size_t)nglyphs, sizeof(Glyph), glyph_order);
	for (int i = 0; i < nglyphs;) {
		int j = i + 1;
		while (j < nglyphs && sorted[j].layer == sorted[i].layer && sorted[j].y == sorted[i].y &&
		       sorted[j].x == sorted[j - 1].x + loom_width(sorted[j - 1].chr))
			j++;
		runs[nruns].i = i, runs[nruns].j = j;
		runs[nruns].x0 = sorted[i].x;
		runs[nruns].x1 = sorted[j - 1].x + loom_width(sorted[j - 1].chr);
		runs[nruns].w = 0;
		for (int k = i; k < j; k++) runs[nruns].w += P.fw[sorted[k].chr];
		nruns++;
		i = j;
	}
	for (int r = 0; r < nruns; r++) {
		const Glyph *g = &sorted[runs[r].i];
		int left = 0;
		for (int q = 0; q < nruns && !left; q++) {
			const Glyph *h = &sorted[runs[q].i];
			int dy = h->y - g->y;
			left = q != r && h->layer == g->layer && runs[q].x0 == runs[r].x0 && dy != 0 && dy >= -16 && dy <= 16;
		}
		int w = runs[r].w;
		int start = left ? runs[r].x0 / 2 : (runs[r].x0 + runs[r].x1) / 4 - w / 2;
		if (start + w > MCW) start = MCW - w;
		if (start < 0) start = 0;
		for (int k = runs[r].i; k < runs[r].j; k++) {
			paint_glyph(&out[sorted[k].layer][0][0], &sorted[k], start);
			start += P.fw[sorted[k].chr];
		}
	}
}

void c64_verb_image(int x, int y, const uint8_t *img, int size, int widthStrips, int height, const RoomCanvas *drawn) {
	int wc = widthStrips, hc = height / 8, x0 = x / 8, y0 = y / 8;
	c64_layer_clear(0, x, y, x + wc * 8 - 1, y + height - 1);
	uint32_t hash = c64_image_hash(img, (size_t)size, widthStrips, height);
	const VimgEnt *v = NULL;
	for (int i = 0; i < P.nvimgs && !v; i++)
		if (P.vimgs[i].hash == hash && P.vimgs[i].wc == wc && P.vimgs[i].hc == hc) v = &P.vimgs[i];
	static Cell tmp[ROWS * COLS];
	if (!v && drawn && wc <= COLS && hc <= ROWS) fit_region(tmp, wc, drawn->pix, drawn->width, wc, hc, 0);
	for (int cy = 0; cy < hc; cy++)
		for (int cx = 0; cx < wc; cx++) {
			int sx = x0 + cx, sy = y0 + cy;
			if (sx < 0 || sx >= COLS || sy < 0 || sy >= ROWS) continue;
			if (v) memcpy(&vcell[sy][sx], v->cells + (cy * wc + cx) * C64_CELL_BYTES, sizeof(Cell));
			else if (drawn && wc <= COLS && hc <= ROWS) vcell[sy][sx] = tmp[cy * wc + cx];
			else continue;
			vvalid[sy][sx] = 1;
		}
}

/* --- actors --- */

static const CelEnt *find_cel(int cost, uint32_t off) {
	for (int i = 0; i < P.ncels; i++)
		if (P.cels[i].cost == cost && P.cels[i].off == off) return &P.cels[i];
	/* not in the pack: narrow it here (as tools/c64conv does) and keep it */
	uint32_t size;
	const uint8_t *base = res_get(&G.res, RT_COSTUME, cost, &size);
	if (!base || off + 12 > size) return NULL;
	const uint8_t *p = base + off;
	int w = rd16(p), h = rd16(p + 2);
	if (w <= 0 || h <= 0 || w > 320 || h > 200) return NULL;
	uint8_t *full = calloc((size_t)w * h, 1), *nar = calloc((size_t)((w + 1) / 2) * h, 1);
	const uint8_t *s = p + 12, *e = base + size;
	int x = 0, y = 0, count[16] = { 0 };
	while (x < w && s < e) {
		int len = *s++, color = len >> 4;
		len &= 15;
		if (!len) {
			if (s >= e) break;
			len = *s++;
		}
		while (len-- > 0 && x < w) {
			full[y * w + x] = (uint8_t)color;
			count[color]++;
			if (++y == h) y = 0, x++;
		}
	}
	int w2 = (w + 1) / 2;
	for (y = 0; y < h; y++)
		for (x = 0; x < w2; x++) {
			int a = full[y * w + 2 * x], b = 2 * x + 1 < w ? full[y * w + 2 * x + 1] : 0;
			nar[y * w2 + x] = (uint8_t)(a == 0 ? b : (b == 0 || a == b) ? a : (count[b] < count[a] ? b : a));
		}
	free(full);
	if (P.ncels == P.capcels) {
		P.capcels = P.capcels ? P.capcels * 2 : 4096;
		P.cels = realloc(P.cels, (size_t)P.capcels * sizeof(CelEnt));
	}
	CelEnt *c = &P.cels[P.ncels++];
	c->cost = (uint16_t)cost, c->off = off, c->w = (uint16_t)w2, c->h = (uint16_t)h, c->px = nar, c->owned = nar;
	st.missing++;
	return c;
}

typedef struct {
	CelPlacement cp[16];
	uint8_t pal[16][16];
	int n;
} Placements;

static void collect(const CelPlacement *cp, void *ud) {
	Placements *pl = ud;
	if (pl->n >= 16) return;
	pl->cp[pl->n] = *cp;
	memcpy(pl->pal[pl->n], cp->palette, 16);
	pl->cp[pl->n].palette = pl->pal[pl->n];
	pl->n++;
}

/* game pixel x of the left half of multicolour pixel i of a placed cel */
static int cel_left(const CelPlacement *cp, int i) { return cp->dir > 0 ? cp->x0 + 2 * i : cp->x0 - 2 * i - 1; }

void c64_actors_begin(void) {
	for (int i = 0; i < nactors; i++) free(actors[i].px), free(actors[i].pxs);
	nactors = 0;
}

void c64_actor(Actor *a, const RoomCanvas *mask, int xstartStrip, int mainHeight) {
	if (nactors >= NUM_ACTORS) return;
	Placements pl;
	pl.n = 0;
	costume_visit_cels(a, xstartStrip, collect, &pl);
	if (!pl.n) return;
	int minx = 1 << 30, maxx = -(1 << 30), miny = 1 << 30, maxy = -(1 << 30);
	const CelEnt *cel[16];
	for (int k = 0; k < pl.n; k++) {
		const CelPlacement *cp = &pl.cp[k];
		cel[k] = find_cel(cp->costume, cp->celOffset);
		if (!cel[k]) continue;
		int l = cel_left(cp, 0), r = cel_left(cp, cel[k]->w - 1);
		if (l > r) { int t = l; l = r; r = t; }
		if (l < minx) minx = l;
		if (r > maxx) maxx = r;
		if (cp->y0 < miny) miny = cp->y0;
		if (cp->y0 + cel[k]->h - 1 > maxy) maxy = cp->y0 + cel[k]->h - 1;
	}
	if (minx > maxx || miny > maxy) return;
	if (miny < 0) miny = 0;
	if (maxy >= mainHeight) maxy = mainHeight - 1;
	if (maxx >= SCREEN_W) maxx = SCREEN_W - 1;
	if (maxy < miny || maxx < minx) return;
	ActorImg *ai = &actors[nactors];
	ai->ox = minx;
	ai->oy = miny + G.screenB;
	ai->w = (maxx - minx) / 2 + 1;
	ai->h = maxy - miny + 1;
	ai->px = malloc((size_t)ai->w * ai->h);
	memset(ai->px, TRANSP, (size_t)ai->w * ai->h);
	ai->pxs = NULL;
	int room = G.currentRoom & 255, known = sceneMode && sceneMc[room][0] >= 0;
	if (sceneMode) {
		ai->pxs = malloc((size_t)ai->w * ai->h);
		memset(ai->pxs, TRANSP, (size_t)ai->w * ai->h);
	}
	for (int k = 0; k < pl.n; k++) {
		const CelPlacement *cp = &pl.cp[k];
		const CelEnt *ce = cel[k];
		if (!ce) continue;
		uint8_t map[16]; /* the per-scene rule: slot -> reduced colour */
		if (sceneMode) {
			int mc1 = known ? sceneMc[room][0] : -1, mc2 = known ? sceneMc[room][1] : -1;
			int cnt[16] = { 0 }, own = -1;
			for (int i = 0; i < ce->w * ce->h; i++)
				if (ce->px[i]) cnt[c64col(cp->palette[ce->px[i]])]++;
			for (int c = 0; c < 16; c++)
				if (c != mc1 && c != mc2 && cnt[c] && (own < 0 || cnt[c] > cnt[own])) own = c;
			if (own < 0) own = mc1 >= 0 ? mc1 : 0;
			for (int v = 1; v < 16; v++) {
				int c = c64col(cp->palette[v]);
				if (!known) {
					map[v] = (uint8_t)c;
					continue;
				}
				const int p3[3] = { mc1, mc2, own };
				int best = 0;
				for (int q = 1; q < 3; q++)
					if (col_dist(c, p3[q]) < col_dist(c, p3[best])) best = q;
				map[v] = (uint8_t)p3[best];
			}
			/* sizes: the cel in loom64's 4-bit RLE (once), and this reduction in 2-bit RLE (once per
			 * room pair and colours) */
			uint64_t ck = (uint64_t)ce->cost << 32 | ce->off;
			if (keyset_add(&seenCels, ck)) {
				st.cels++;
				for (int x = 0; x < ce->w; x++)
					for (int y = 0; y < ce->h;) {
						int v = ce->px[y * ce->w + x], n = 1;
						while (y + n < ce->h && ce->px[(y + n) * ce->w + x] == v && n < 255) n++;
						st.celBytes4 += n < 16 ? 1 : 2;
						y += n;
					}
			}
			uint64_t vk = fnv(fnv(0xCBF29CE484222325ull, &ck, 8), map, 16) ^ (uint64_t)(known ? mc1 * 16 + mc2 + 1 : 0) << 56;
			if (keyset_add(&seenVariants, vk)) {
				st.variants++;
				st.varBytes2++; /* its own colour */
				for (int x = 0; x < ce->w; x++)
					for (int y = 0; y < ce->h;) {
						int v = ce->px[y * ce->w + x];
						int idx = !v ? 0 : map[v] == mc1 ? 1 : map[v] == mc2 ? 2 : 3, n = 1;
						while (y + n < ce->h && n < 64) {
							int w2 = ce->px[(y + n) * ce->w + x];
							int i2 = !w2 ? 0 : map[w2] == mc1 ? 1 : map[w2] == mc2 ? 2 : 3;
							if (i2 != idx) break;
							n++;
						}
						st.varBytes2++;
						y += n;
					}
			}
		}
		for (int r = 0; r < ce->h; r++) {
			int y = cp->y0 + r;
			if (y < miny || y > maxy) continue;
			for (int i = 0; i < ce->w; i++) {
				int v = ce->px[r * ce->w + i];
				if (!v) continue;
				int hx = cel_left(cp, i);
				if (hx < 0 || hx >= SCREEN_W) continue;
				if (cp->zbuf && mask && mask->mask) { /* software masking: the room z-plane */
					int strip = xstartStrip + hx / 8;
					if (y < mask->height && strip >= 0 && strip < mask->numStrips &&
					    (mask->mask[y * mask->numStrips + strip] & (0x80 >> (hx & 7))))
						continue;
				}
				ai->px[(y - miny) * ai->w + (hx - minx) / 2] = c64col(cp->palette[v]);
				if (ai->pxs) ai->pxs[(y - miny) * ai->w + (hx - minx) / 2] = map[v];
			}
		}
	}
	nactors++;
}

/* --- the frame --- */

typedef struct {
	int x, y;           /* game pixel x, screen y */
	int mc, own;        /* multicolour sprite, its own colour */
	uint8_t px[SPR_H][24]; /* C64 colours / TRANSP: 12 multicolour or 24 hires pixels per line */
	int hw;
	int actor, ax, ay;  /* an actor sprite's actor and its first pixel there (multicolour), for painting it */
} VSprite;

static VSprite vs[MAX_VSPRITES];
static int lastNvs, lastMc1, lastMc2; /* the last composed frame, for c64_vic_dump */
static Cell lastCells[ROWS][COLS];

/* --- the display program: the raster interrupt loom64 runs each frame (loom64/src/spike/display.s),
 * as a list of timed register writes. The sprite multiplexer may reuse a hardware sprite only where
 * the handler can rewrite it in time; that is decided here with a (conservative) model of its cost,
 * so what loomrt shows is what the C64 can show. --- */
#define RASTER0 51    /* raster line of screen line 0 */
#define SPRY0 50      /* sprite Y register of screen line 0: a sprite at Y shows on lines Y+1..Y+21 */
#define SPRX0 24      /* sprite X register of screen pixel 0 */
#define FRAME_END 252 /* the end-of-frame writes (first uses, the top background, the music) */
#define T_IRQ 36      /* 6510 cycles from the interrupt to the handler's first entry */
#define T_SPRITE 90   /* one sprite entry */
#define T_BG 30       /* one background entry */
#define T_DMA 19      /* cycles sprite DMA takes per line (all 8 sprites) */
#define T_BAD 43      /* cycles a bad line takes */

enum { DP_SPRITE, DP_BG = 2, DP_END };
typedef struct {
	int line, kind, hw, vs, value; /* vs: the virtual sprite; value: the background colour */
	int deadline;                  /* the raster line by whose middle it must be done, -1 none */
} DEntry;
static DEntry dp[MAX_VSPRITES + 8];
static int ndp;
static DEntry splits[3]; /* the background splits, and at the end of the frame the top one again */
static int nsplits;

static int cpu_avail(int r) {
	int a = 63;
	if (r >= RASTER0 - 3 && r < RASTER0 + SCREEN_H) a -= T_DMA;
	if (r >= 48 && r <= 247 && (r & 7) == 3) a -= T_BAD;
	return a < 1 ? 1 : a;
}

static int dentry_order(const void *a, const void *b) {
	const DEntry *x = a, *y = b;
	if (x->line != y->line) return x->line - y->line;
	if (x->kind == DP_END || y->kind == DP_END) return (x->kind == DP_END) - (y->kind == DP_END);
	int dx = x->deadline < 0 ? 1 << 20 : x->deadline, dy = y->deadline < 0 ? 1 << 20 : y->deadline;
	if (dx != dy) return dx - dy;
	return x->vs - y->vs;
}

/* builds the frame's program from the sprites' hardware assignment (hw < 0: not shown); 1 if the
 * handler meets every deadline */
static int dp_build(const VSprite *v, int n) {
	ndp = 0;
	for (int k = 0; k < nsplits; k++) dp[ndp++] = splits[k];
	for (int i = 0; i < n; i++) {
		if (v[i].hw < 0) continue;
		int prev = -1; /* the use of the same hardware sprite just above */
		for (int j = 0; j < n; j++)
			if (j != i && v[j].hw == v[i].hw && (v[j].y < v[i].y || (v[j].y == v[i].y && j < i)) && (prev < 0 || v[j].y > v[prev].y))
				prev = j;
		DEntry *e = &dp[ndp++];
		e->kind = DP_SPRITE, e->hw = v[i].hw, e->vs = i, e->value = 0;
		if (prev < 0) e->line = FRAME_END, e->deadline = -1;
		else e->line = SPRY0 + v[prev].y + 22, e->deadline = SPRY0 + v[i].y;
	}
	qsort(dp, (size_t)ndp, sizeof(dp[0]), dentry_order);
	dp[ndp].line = FRAME_END, dp[ndp].kind = DP_END, dp[ndp].deadline = -1, dp[ndp].hw = dp[ndp].vs = -1;
	dp[ndp].value = 0; /* (it was left as an earlier frame's entry there had it) */
	ndp++;
	/* the handler: an interrupt at an entry's line (unless still busy), then the entries in order */
	int tl = -1, tu = 0;
	for (int k = 0; k < ndp; k++) {
		const DEntry *e = &dp[k];
		if (e->kind == DP_END) break;
		int cost = e->kind == DP_BG ? T_BG : T_SPRITE;
		if (tl < e->line) tl = e->line, tu = 0, cost += T_IRQ;
		while (cost > 0) {
			int a = cpu_avail(tl) - tu;
			if (cost <= a) tu += cost, cost = 0;
			else cost -= a, tl++, tu = 0;
		}
		if (e->deadline >= 0 && (tl > e->deadline || (tl == e->deadline && 2 * tu > cpu_avail(tl)))) return 0;
	}
	return 1;
}

/* one pixel line of a cell shows no background (%00) pixels: they take a cell colour equal to bg,
 * or a colour the cell does not use; then $D021 may change while that line is drawn */
static int fix_line(Cell *c, int line, int bg, int apply) {
	int slot = -1;
	const int cols[4] = { -1, c->scr >> 4, c->scr & 15, c->col & 15 };
	for (int k = 1; k <= 3; k++)
		if (cols[k] == bg) slot = k;
	if (slot < 0) {
		int used[4] = { 0 };
		for (int y = 0; y < 8; y++)
			for (int x = 0; x < 4; x++) used[(c->bm[y] >> (6 - 2 * x)) & 3] = 1;
		for (int k = 3; k >= 1 && slot < 0; k--)
			if (!used[k]) slot = k;
		if (slot < 0) return 0;
		if (apply) {
			if (slot == 1) c->scr = (uint8_t)((c->scr & 0x0F) | bg << 4);
			else if (slot == 2) c->scr = (uint8_t)((c->scr & 0xF0) | bg);
			else c->col = (uint8_t)bg;
		}
	}
	if (apply)
		for (int x = 0; x < 4; x++)
			if (((c->bm[line] >> (6 - 2 * x)) & 3) == 0) c->bm[line] |= (uint8_t)(slot << (6 - 2 * x));
	return 1;
}

static int fix_lines(Cell (*cells)[COLS], int y0, int bg, int apply) {
	int bad = 0;
	for (int y = y0; y < y0 + 2; y++)
		if (y >= 0 && y < SCREEN_H)
			for (int c = 0; c < COLS; c++) bad += !fix_line(&cells[y / 8][c], y & 7, bg, apply);
	return bad;
}

static int area_bg(int y) { return (y >= G.screenB && y < G.screenH && G.currentRoom != 0 && rc) ? rcBg : 0; }

/* the actors' multicolour sprites, front to back, into out from n on; returns the new count. mapped:
 * the cels as the per-scene rule reduced them; ownMasked: a sprite's own colour counts only the pixels
 * that text does not cover (the usual rule) */
#define FAR 20000 /* col_dist above which a pixel counts as shown in a clearly different colour (a threshold for the statistics) */
static double *errSum;
static long *errFar;
static int actor_sprites(VSprite *out, int n, int mapped, int mc1, int mc2, int ownMasked, uint8_t over[SCREEN_H][MCW]) {
	for (int k = nactors - 1; k >= 0; k--) {
		const ActorImg *ai = &actors[k];
		const uint8_t *src = mapped && ai->pxs ? ai->pxs : ai->px;
		for (int gr = 0; gr * SPR_H < ai->h; gr++)
			for (int gc = 0; gc * SPR_W < ai->w; gc++) {
				int cnt[16] = { 0 }, any = 0;
				for (int y = 0; y < SPR_H; y++)
					for (int x = 0; x < SPR_W; x++) {
						int ay = gr * SPR_H + y, ax = gc * SPR_W + x;
						if (ay >= ai->h || ax >= ai->w) continue;
						uint8_t v = src[ay * ai->w + ax];
						if (v == TRANSP) continue;
						/* software masking: text and boxes drawn over the actors */
						int sy = ai->oy + ay, mx = (ai->ox + 2 * ax) >> 1;
						if (sy < SCREEN_H && mx >= 0 && mx < MCW && over[sy][mx] != TRANSP) {
							if (!ownMasked) cnt[v]++; /* the per-scene rule counts it anyway */
							continue;
						}
						cnt[v]++;
						any = 1;
					}
				if (!any || n >= MAX_VSPRITES) continue;
				int own = -1;
				for (int c = 0; c < 16; c++)
					if (c != mc1 && c != mc2 && cnt[c] && (own < 0 || cnt[c] > cnt[own])) own = c;
				if (own < 0) own = mc1;
				VSprite *s = &out[n++];
				memset(s->px, TRANSP, sizeof(s->px));
				s->x = ai->ox + gc * SPR_W * 2, s->y = ai->oy + gr * SPR_H, s->mc = 1, s->own = own;
				s->actor = k, s->ax = gc * SPR_W, s->ay = gr * SPR_H;
				const int pal3[3] = { mc1, mc2, own };
				for (int y = 0; y < SPR_H; y++)
					for (int x = 0; x < SPR_W; x++) {
						int ay = gr * SPR_H + y, ax = gc * SPR_W + x;
						if (ay >= ai->h || ax >= ai->w) continue;
						uint8_t v = src[ay * ai->w + ax];
						if (v == TRANSP) continue;
						int sy = ai->oy + ay, mx = (ai->ox + 2 * ax) >> 1;
						if (sy < SCREEN_H && mx >= 0 && mx < MCW && over[sy][mx] != TRANSP) continue;
						int best = 0;
						for (int q = 1; q < 3; q++)
							if (col_dist(v, pal3[q]) < col_dist(v, pal3[best])) best = q;
						s->px[y][x] = (uint8_t)pal3[best];
						if (errSum) {
							int d = col_dist(ai->px[ay * ai->w + ax], pal3[best]);
							*errSum += d;
							*errFar += d > FAR;
						}
					}
			}
	}

	return n;
}

/* an actor sprite the multiplexer has no hardware sprite for, into the bitmap: its actor's own colours
 * (not the sprite's three) where nothing is drawn over it, under the text; the cells it paints in
 * are made again from what they show, its pixels and the text's winning their colours
 * first (cell_encode).
 * (The text's colours as the cell shows them: loom64 has only those.) */
static void paint_sprite(Cell (*cells)[COLS], const VSprite *s, uint8_t over[SCREEN_H][MCW]) {
	const ActorImg *ai = &actors[s->actor];
	static uint8_t act[SCREEN_H][MCW];
	static int used;
	int y0 = SCREEN_H, y1 = -1, x0 = MCW, x1 = -1;
	if (!used) memset(act, TRANSP, sizeof(act)), used = 1;
	for (int y = 0; y < SPR_H; y++)
		for (int x = 0; x < SPR_W; x++) {
			int ay = s->ay + y, ax = s->ax + x;
			if (ay >= ai->h || ax >= ai->w) continue;
			uint8_t v = ai->px[ay * ai->w + ax];
			int sy = ai->oy + ay, mx = (ai->ox + 2 * ax) >> 1;
			if (v == TRANSP || sy < 0 || sy >= SCREEN_H || mx < 0 || mx >= MCW || over[sy][mx] != TRANSP) continue;
			act[sy][mx] = v;
			if (sy < y0) y0 = sy;
			if (sy > y1) y1 = sy;
			if (mx < x0) x0 = mx;
			if (mx > x1) x1 = mx;
		}
	if (y1 < 0) return;
	for (int r = y0 / 8; r <= y1 / 8; r++)
		for (int c = x0 / 4; c <= x1 / 4; c++) {
			uint8_t px[32], keep[32];
			int bg = area_bg(r * 8), any = 0;
			cell_decode(&cells[r][c], bg, px);
			for (int i = 0; i < 32; i++) {
				int y = r * 8 + i / 4, x = c * 4 + i % 4;
				keep[i] = act[y][x] != TRANSP || over[y][x] != TRANSP;
				if (act[y][x] != TRANSP) px[i] = act[y][x], act[y][x] = TRANSP, any = 1;
			}
			if (any) st.clashes += cell_encode(&cells[r][c], bg, px, keep); /* (a cell it paints nothing in stays) */
		}
}

void c64_compose(uint8_t *rgb, const uint8_t *banner, int bannerColor, int bannerCut) {
	static Cell cells[ROWS][COLS];
	static uint8_t over[SCREEN_H][MCW]; /* everything drawn over the bitmap this frame: layers, banner */
	/* every second tick (an odd G.frame) only, as loom64 composes for speed: the last picture stays in
	 * between; but a banner, and the frame after one, always */
	static uint8_t lastRgb[SCREEN_W * SCREEN_H * 3];
	static int haveRgb, lastBanner;
	if (!(G.frame & 1) && !banner && !lastBanner && haveRgb) {
		memcpy(rgb, lastRgb, sizeof(lastRgb));
		return;
	}
	lastBanner = banner != NULL;
	st.frames++;
	st.clashes = 0;

	/* the bitmap: room cells under the camera, then verb images */
	memset(cells, 0, sizeof(cells));
	int roomShown = G.currentRoom != 0 && rc && rcRoom == G.roomResource;
	for (int r = 0; r < ROWS; r++)
		for (int c = 0; c < COLS; c++) {
			int y = r * 8;
			if (roomShown && y >= G.screenB && y < G.screenH) {
				int ry = (y - G.screenB) / 8, rx = G.screenStartStrip + c;
				if (ry < rcH && rx >= 0 && rx < rcW) cells[r][c] = rc[ry * rcW + rx];
			}
			if (vvalid[r][c]) cells[r][c] = vcell[r][c];
		}

	/* text, boxes and the banner over it */
	static uint8_t wl[2][SCREEN_H][MCW];
	memcpy(wl, lay, sizeof(wl));
	paint_text(wl);
	for (int y = 0; y < SCREEN_H; y++)
		for (int x = 0; x < MCW; x++) {
			uint8_t v = wl[1][y][x] != TRANSP ? wl[1][y][x] : wl[0][y][x];
			over[y][x] = v == TRANSP ? TRANSP : c64col(v);
		}
	if (banner) { /* showOldStyleBannerAndPause: rows 80..91, centred text */
		const int top = 80, h = 12;
		for (int y = top; y < top + h; y++)
			for (int x = 0; x < MCW; x++) over[y][x] = (y == top || y == top + h - 1) ? c64col(bannerColor) : c64col(0);
		int len = (int)strlen((const char *)banner) - bannerCut, w = 0;
		for (int i = 0; i < len; i++) w += banner[i] < P.fontN ? P.fw[banner[i]] : 0;
		int x = MCW / 2 - w / 2;
		for (int i = 0; i < len && P.haveFont; i++) {
			int ch = banner[i];
			if (ch >= P.fontN) continue;
			for (int r = 0; r < 8; r++)
				for (int b = 0; b < P.fw[ch]; b++)
					if (P.frows[ch][r] & (0x80 >> b) && x + b >= 0 && x + b < MCW) over[top + 2 + r][x + b] = c64col(bannerColor);
			x += P.fw[ch];
		}
	}
	for (int r = 0; r < ROWS; r++)
		for (int c = 0; c < COLS; c++) {
			uint8_t px[32], keep[32];
			int any = 0;
			for (int y = 0; y < 8; y++)
				for (int x = 0; x < 4; x++) {
					uint8_t v = over[r * 8 + y][c * 4 + x];
					keep[y * 4 + x] = v != TRANSP;
					any |= v != TRANSP;
				}
			if (!any) continue;
			int bg = area_bg(r * 8);
			cell_decode(&cells[r][c], bg, px);
			for (int i = 0; i < 32; i++)
				if (keep[i]) px[i] = over[r * 8 + i / 4][c * 4 + i % 4];
			st.clashes += cell_encode(&cells[r][c], bg, px, keep);
		}

	/* the background splits: two lines on one side of each are fixed to show no background pixels,
	 * so the interrupt's $D021 write may land anywhere in them */
	nsplits = 0;
	int fixY[2], fixBg[2], nfix = 0; /* (the lines fixed, to fix again after painting sprites) */
	{
		const int at[2] = { G.screenB, G.screenH };
		for (int k = 0; k < 2; k++) {
			int L = at[k], a = area_bg(L - 1), b = area_bg(L);
			if (L <= 0 || L >= SCREEN_H || a == b) continue;
			DEntry *e = &splits[nsplits++];
			e->kind = DP_BG, e->value = b, e->hw = -1, e->vs = -1;
			if (fix_lines(cells, L - 2, a, 0) <= fix_lines(cells, L, b, 0)) {
				fixY[nfix] = L - 2, fixBg[nfix++] = a;
				st.splitBad += fix_lines(cells, L - 2, a, 1);
				e->line = RASTER0 + L - 2, e->deadline = RASTER0 + L - 1;
			} else {
				fixY[nfix] = L, fixBg[nfix++] = b;
				st.splitBad += fix_lines(cells, L, b, 1);
				e->line = RASTER0 + L, e->deadline = RASTER0 + L + 1;
			}
		}
		if (nsplits) {
			DEntry *e = &splits[nsplits++];
			e->kind = DP_BG, e->value = area_bg(0), e->hw = e->vs = -1, e->line = FRAME_END, e->deadline = -1;
		}
	}

	/* sprites: the cursor (hires), then the actors front to back (multicolour, 2 shared colours) */
	int nvs = 0;
	{
		uint16_t rows[16];
		int hx, hy, color;
		if (cursor_get(rows, &hx, &hy, &color)) {
			VSprite *s = &vs[nvs++];
			memset(s->px, TRANSP, sizeof(s->px));
			s->x = G.mouseX - hx, s->y = G.mouseY - hy, s->mc = 0, s->own = c64col(color);
			for (int y = 0; y < 16; y++)
				for (int x = 0; x < 16; x++)
					if (rows[y] & (1 << (15 - x))) s->px[y][x] = (uint8_t)s->own;
		}
	}
	int count[16] = { 0 };
	for (int k = 0; k < nactors; k++)
		for (int i = 0; i < actors[k].w * actors[k].h; i++)
			if (actors[k].px[i] != TRANSP) count[actors[k].px[i]]++;
	int mc1 = 0, mc2 = 0;
	for (int k = 1; k < 16; k++)
		if (count[k] > count[mc1]) mc1 = k;
	mc2 = mc1 == 0 ? 1 : 0;
	for (int k = 0; k < 16; k++)
		if (k != mc1 && count[k] > count[mc2]) mc2 = k;
	/* the shared colours stay while they serve nearly as well: the last frame's pair is kept, in its
	 * order, in the same room while it covers at least the best pair's pixels less a quarter (the
	 * original shows a still actor still, so a small change elsewhere must not recolour every sprite;
	 * loom64 computes it the same way, in 16 bits) */
	{
		static int keepRoom = -1, keep1, keep2;
		int best = count[mc1] + count[mc2];
		if (G.currentRoom == keepRoom && count[keep1] + count[keep2] >= best - (best >> 2))
			mc1 = keep1, mc2 = keep2;
		keepRoom = G.currentRoom, keep1 = mc1, keep2 = mc2;
	}
	int firstActorSprite = nvs;
	if (sceneCollect)
		for (int k = 0; k < 16; k++) sceneCount[G.currentRoom & 255][k] += count[k];
	if (sceneMode) {
		/* the usual rule's sprites, to compare; then the variant's, which are shown */
		static VSprite ref[MAX_VSPRITES];
		errSum = &st.errUsual, errFar = &st.errFarUsual;
		int nref = actor_sprites(ref, 0, 0, mc1, mc2, 1, over);
		int room = G.currentRoom & 255;
		if (sceneMc[room][0] >= 0) mc1 = sceneMc[room][0], mc2 = sceneMc[room][1];
		else st.sceneFallback++;
		errSum = &st.errScene, errFar = &st.errFarScene;
		nvs = actor_sprites(vs, nvs, 1, mc1, mc2, 0, over);
		errSum = NULL;
		long diff = 0;
		for (int n = 0; n < nref && firstActorSprite + n < nvs; n++)
			for (int y = 0; y < SPR_H; y++)
				for (int x = 0; x < SPR_W; x++) {
					int a = ref[n].px[y][x], b = vs[firstActorSprite + n].px[y][x];
					if (a != TRANSP) st.scenePixels++;
					if (a != b) diff++;
				}
		st.sceneFrames++;
		st.sceneDiffPixels += diff;
		st.sceneDiffFrames += diff > 0;
	} else
		nvs = actor_sprites(vs, nvs, 0, mc1, mc2, 1, over);

	/* the multiplexer: 8 hardware sprites, lower numbers in front; one is reused only after its
	 * previous use has ended (a raster line between them) and only where the interrupt handler can
	 * rewrite it in time (dp_build). The actor sprites are given hardware sprites front to back; those
	 * left over when the screen is crowded are painted into the bitmap (paint_sprite), the same ones
	 * while the scene is the same: the original shows a still actor still, so no sprite may blink. */
	int busyTop[8][MAX_VSPRITES], busyBot[8][MAX_VSPRITES], nbusy[8] = { 0 };
	int dropped = 0;
	for (int n = 0; n < nvs; n++) vs[n].hw = -1;
	for (int n = 0; n < nvs; n++) {
		VSprite *s = &vs[n];
		int top = s->y - 1, bot = s->y + SPR_H;
		for (int h = 0; h < 8 && s->hw < 0; h++) {
			int ok = 1;
			for (int b = 0; b < nbusy[h] && ok; b++) ok = bot < busyTop[h][b] || top > busyBot[h][b];
			if (!ok) continue;
			s->hw = h;
			if (nbusy[h] && !dp_build(vs, nvs)) {
				s->hw = -1;
				continue;
			}
			busyTop[h][nbusy[h]] = s->y;
			busyBot[h][nbusy[h]] = s->y + SPR_H - 1;
			nbusy[h]++;
		}
		if (s->hw < 0) dropped++;
	}
	dp_build(vs, nvs);
	if (dropped) {
		for (int n = nvs - 1; n >= firstActorSprite; n--) /* (back to front) */
			if (vs[n].hw < 0) paint_sprite(cells, &vs[n], over);
		for (int k = 0; k < nfix; k++) fix_lines(cells, fixY[k], fixBg[k], 1);
	}
	st.sprites = nvs - dropped;
	st.dropped = dropped;
	if (st.sprites > st.maxSprites) st.maxSprites = st.sprites;
	if (nvs > st.maxWanted) st.maxWanted = nvs;
	st.dropFrames += dropped > 0;
	st.clashFrames += st.clashes > 0;

	memcpy(lastCells, cells, sizeof(cells));
	lastNvs = nvs, lastMc1 = mc1, lastMc2 = mc2;

	/* the VIC-II draws it: bitmap, then sprites 7..0 */
	for (int y = 0; y < SCREEN_H; y++) {
		int bg = area_bg(y);
		for (int c = 0; c < COLS; c++) {
			const Cell *ce = &cells[y / 8][c];
			const uint8_t cols[4] = { (uint8_t)bg, (uint8_t)(ce->scr >> 4), (uint8_t)(ce->scr & 15), (uint8_t)(ce->col & 15) };
			for (int x = 0; x < 4; x++) {
				const uint8_t *p = P.pal[cols[(ce->bm[y & 7] >> (6 - 2 * x)) & 3]];
				uint8_t *o = rgb + ((size_t)y * SCREEN_W + c * 8 + 2 * x) * 3;
				memcpy(o, p, 3);
				memcpy(o + 3, p, 3);
			}
		}
	}
	for (int h = 7; h >= 0; h--)
		for (int n = 0; n < nvs; n++) {
			const VSprite *s = &vs[n];
			if (s->hw != h) continue;
			for (int y = 0; y < SPR_H; y++) {
				int sy = s->y + y;
				if (sy < 0 || sy >= SCREEN_H) continue;
				for (int x = 0; x < (s->mc ? SPR_W : 24); x++) {
					uint8_t v = s->px[y][x];
					if (v == TRANSP) continue;
					for (int k = 0; k < (s->mc ? 2 : 1); k++) {
						int sx = s->x + (s->mc ? 2 * x + k : x);
						if (sx >= 0 && sx < SCREEN_W) memcpy(rgb + ((size_t)sy * SCREEN_W + sx) * 3, P.pal[v], 3);
					}
				}
			}
		}
	memcpy(lastRgb, rgb, sizeof(lastRgb));
	haveRgb = 1;
}

int c64_vic_dump(const char *path) {
	FILE *f = fopen(path, "wb");
	if (!f) return -1;
	int r = c64_vic_write(f);
	return fclose(f) != 0 ? -1 : r;
}

int c64_vic_write(FILE *f) {
	fwrite("LOOMVIC2", 1, 8, f);
	int k = 0, nshown = 0, index[MAX_VSPRITES];
	for (int n = 0; n < lastNvs; n++) index[n] = vs[n].hw >= 0 ? nshown++ : -1;
	uint8_t h[8] = { (uint8_t)area_bg(0), (uint8_t)lastMc1, (uint8_t)lastMc2, (uint8_t)nshown, (uint8_t)ndp, 0, 0, 0 };
	fwrite(h, 1, sizeof(h), f);
	fwrite(lastCells, 1, sizeof(lastCells), f);
	for (int n = 0; n < lastNvs; n++) {
		const VSprite *v = &vs[n];
		if (v->hw < 0) continue;
		uint8_t r[64] = { 0 };
		for (int y = 0; y < SPR_H; y++)
			for (int x = 0; x < 24; x++) {
				uint8_t c = v->px[y][v->mc ? x / 2 : x];
				if (v->mc) {
					if (x & 1) continue; /* one multicolour pixel = 2 bits */
					int bits = c == TRANSP ? 0 : c == lastMc1 ? 1 : c == lastMc2 ? 3 : 2;
					r[y * 3 + x / 8] |= (uint8_t)(bits << (6 - (x & 7)));
				} else if (c != TRANSP) r[y * 3 + x / 8] |= (uint8_t)(0x80 >> (x & 7));
			}
		fwrite(r, 1, sizeof(r), f);
		k++;
	}
	for (int i = 0; i < ndp; i++) {
		const DEntry *e = &dp[i];
		uint8_t r[8] = { (uint8_t)e->line, (uint8_t)e->kind, 0, 0, 0, 0, (uint8_t)e->value, 0 };
		if (e->kind == DP_SPRITE) {
			const VSprite *v = &vs[e->vs];
			int x = (SPRX0 + v->x) & 0x1FF;
			r[2] = (uint8_t)e->hw, r[3] = (uint8_t)x, r[4] = (uint8_t)((x >> 8) | v->mc << 1);
			r[5] = (uint8_t)(SPRY0 + v->y), r[6] = (uint8_t)v->own, r[7] = (uint8_t)index[e->vs];
		}
		fwrite(r, 1, sizeof(r), f);
	}
	return k == nshown ? 0 : -1;
}

const char *c64_stats(void) {
	snprintf(st.line, sizeof(st.line),
	         "C64 sprites %d dropped %d  clashing cells %d  converted here %d | frames %d: most sprites %d (wanted %d), "
	         "frames dropping %d, frames clashing %d, split cells unfixed %d",
	         st.sprites, st.dropped, st.clashes, st.missing, st.frames, st.maxSprites, st.maxWanted, st.dropFrames, st.clashFrames, st.splitBad);
	if (sceneMode) {
		size_t l = strlen(st.line);
		snprintf(st.line + l, sizeof(st.line) - l,
		         "\nper-scene rule: frames unlike the usual rule %ld of %ld, actor pixels unlike it %ld of %ld (%.2f%%), "
		         "frames without a table entry %ld | colour error per actor pixel: usual %.0f, per-scene %.0f; "
		         "pixels clearly off: usual %ld (%.2f%%), per-scene %ld (%.2f%%) | cels shown %ld: 4-bit RLE %ld bytes; "
		         "reduced variants %ld: 2-bit RLE %ld bytes",
		         st.sceneDiffFrames, st.sceneFrames, st.sceneDiffPixels, st.scenePixels,
		         st.scenePixels ? 100.0 * st.sceneDiffPixels / st.scenePixels : 0.0, st.sceneFallback,
		         st.scenePixels ? st.errUsual / st.scenePixels : 0.0, st.scenePixels ? st.errScene / st.scenePixels : 0.0,
		         st.errFarUsual, st.scenePixels ? 100.0 * st.errFarUsual / st.scenePixels : 0.0,
		         st.errFarScene, st.scenePixels ? 100.0 * st.errFarScene / st.scenePixels : 0.0,
		         st.cels, st.celBytes4, st.variants, st.varBytes2);
	}
	return st.line;
}

int c64_scene_rule(const char *table, char *err, int errLen) {
	FILE *f = fopen(table, "r");
	if (!f) {
		snprintf(err, (size_t)errLen, "%s: cannot open", table);
		return -1;
	}
	for (int r = 0; r < 256; r++) sceneMc[r][0] = sceneMc[r][1] = -1;
	int r, a, b;
	while (fscanf(f, "%d %d %d", &r, &a, &b) == 3)
		if (r >= 0 && r < 256 && a >= 0 && a < 16 && b >= 0 && b < 16) sceneMc[r][0] = a, sceneMc[r][1] = b;
	fclose(f);
	sceneMode = 1;
	return 0;
}

void c64_scene_collect(void) { sceneCollect = 1; }

int c64_scene_write(const char *table) {
	FILE *f = fopen(table, "w");
	if (!f) return -1;
	for (int r = 0; r < 256; r++) {
		const double *c = sceneCount[r];
		double any = 0;
		for (int k = 0; k < 16; k++) any += c[k];
		if (!any) continue;
		/* as the usual rule picks them each frame, over the whole room */
		int mc1 = 0, mc2;
		for (int k = 1; k < 16; k++)
			if (c[k] > c[mc1]) mc1 = k;
		mc2 = mc1 == 0 ? 1 : 0;
		for (int k = 0; k < 16; k++)
			if (k != mc1 && c[k] > c[mc2]) mc2 = k;
		fprintf(f, "%d %d %d\n", r, mc1, mc2);
	}
	return fclose(f);
}
