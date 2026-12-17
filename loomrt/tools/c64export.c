/* c64export - write every graphic the C64 mode needs from the game data into one source file
 * (format: src/c64pack.h) for tools/c64conv, which converts it to a C64 pack:
 * room backgrounds, each object image drawn over its room (with a cell of context around it),
 * object images as verb images, charset 0, and every costume cel an animation can show.
 *
 * usage: c64export DATA_DIR OUT.c64src
 * The output is derived from your game data: keep it local. GPLv2+. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/c64pack.h"
#include "../src/gfx.h"
#include "../src/res.h"

static FILE *out;
static long secStart;
static int counts[5];

static void w8(int v) { fputc(v & 0xFF, out); }
static void w16(int v) { w8(v); w8(v >> 8); }
static void w32(uint32_t v) { w16((int)(v & 0xFFFF)); w16((int)(v >> 16)); }

static void begin(const char tag[4]) {
	fwrite(tag, 1, 4, out);
	secStart = ftell(out);
	w32(0);
}

static void end(void) {
	long here = ftell(out);
	fseek(out, secStart, SEEK_SET);
	w32((uint32_t)(here - secStart - 4));
	fseek(out, here, SEEK_SET);
}

static void pixels(const RoomCanvas *c, int x0, int y0, int w, int h) {
	for (int y = y0; y < y0 + h; y++) fwrite(c->pix + (size_t)y * c->width + x0, 1, (size_t)w, out);
}

static void export_room(const LoomRes *r, int room, const uint8_t pal[16]) {
	RoomInfo ri;
	if (room_parse(r, room, &ri) != 0) return;
	if (ri.width % 8 || ri.height % 8 || ri.width <= 0 || ri.height <= 0) {
		fprintf(stderr, "room %d: size %dx%d is not cell aligned, skipped\n", room, ri.width, ri.height);
		return;
	}
	RoomCanvas bg;
	if (canvas_init(&bg, ri.width, ri.height) != 0) return;
	gfx_draw_room_background(&bg, &ri, pal);
	begin("ROOM");
	w16(room);
	w16(ri.width);
	w16(ri.height);
	pixels(&bg, 0, 0, ri.width, ri.height);
	end();
	counts[0]++;

	static LocalObject objs[ROOM_MAX_OBJ + 1];
	int n = gfx_room_objects(&ri, r->objState, r->numGlobalObjects, objs, ROOM_MAX_OBJ);
	RoomCanvas c;
	if (canvas_init(&c, ri.width, ri.height) != 0) { canvas_free(&bg); return; }
	for (int i = 1; i <= n; i++) {
		LocalObject *o = &objs[i];
		if (!o->hasImage || !o->width || !o->height || !o->obim) continue;
		/* the object drawn over its room */
		memcpy(c.pix, bg.pix, (size_t)c.width * c.height);
		memcpy(c.mask, bg.mask, (size_t)c.numStrips * c.height);
		if (gfx_draw_object(&c, &ri, o, pal) != 0) continue;
		int x0 = o->x / 8, y0 = o->y / 8, x1 = (o->x + o->width + 7) / 8, y1 = (o->y + o->height + 7) / 8;
		if (x0 < 0) x0 = 0;
		if (y0 < 0) y0 = 0;
		if (x1 > ri.width / 8) x1 = ri.width / 8;
		if (y1 > ri.height / 8) y1 = ri.height / 8;
		if (x1 <= x0 || y1 <= y0) continue;
		int cx0 = x0 > 0 ? x0 - 1 : 0, cy0 = y0 > 0 ? y0 - 1 : 0;
		int cx1 = x1 < ri.width / 8 ? x1 + 1 : x1, cy1 = y1 < ri.height / 8 ? y1 + 1 : y1;
		begin("OBJ ");
		w16(room);
		w16(o->objNr);
		w16(x0 * 8); w16(y0 * 8); w16((x1 - x0) * 8); w16((y1 - y0) * 8);
		w16(cx0 * 8); w16(cy0 * 8); w16((cx1 - cx0) * 8); w16((cy1 - cy0) * 8);
		pixels(&c, cx0 * 8, cy0 * 8, (cx1 - cx0) * 8, (cy1 - cy0) * 8);
		end();
		counts[1]++;

		/* the same image as a verb image (setVerbObject + drawVerbBitmap): on its own, background 0 */
		const uint8_t *obim = ri.p + o->obim, *obcd = ri.p + o->obcd;
		if (o->obim + 2u > ri.size || o->obcd + 16u > ri.size) continue;
		uint32_t size = rd16(obim);
		int ws = obcd[9], h = obcd[15] / 8 * 8;
		if (!ws || !h || o->obim + size > ri.size) continue;
		RoomCanvas v;
		if (canvas_init(&v, ws * 8, h) != 0) continue;
		static uint32_t done[4096];
		static int ndone;
		uint32_t hash = c64_image_hash(obim, size, ws, h);
		int dup = 0;
		for (int k = 0; k < ndone; k++) dup |= done[k] == hash;
		if (!dup && ndone < 4096) done[ndone++] = hash;
		if (!dup && gfx_draw_smap(&v, obim, size, 0, 0, h, 0, ws, pal) == 0) {
			begin("VIMG");
			w32(hash);
			w16(ws * 8);
			w16(h);
			pixels(&v, 0, 0, ws * 8, h);
			end();
			counts[2]++;
		}
		canvas_free(&v);
	}
	canvas_free(&c);
	canvas_free(&bg);
}

static void export_font(const LoomRes *r) {
	if (!r->charset || r->charsetSize < 8) return;
	const uint8_t *f = r->charset + 2; /* [u16 size] then the charset (charset_init) */
	int n = f[4], height = f[5];
	if (r->charsetSize < 2u + 6u + (uint32_t)n * 9u) return;
	begin("FONT");
	w8(n);
	w8(height);
	fwrite(f + 6, 1, (size_t)n, out);
	fwrite(f + 6 + n, 1, (size_t)n * 8, out);
	end();
}

/* ClassicCostumeLoader layout (GF_OLD_BUNDLE), see src/costume.c */
typedef struct { uint32_t cost, off; } CelKey;
static CelKey *seen;
static int nseen, capseen;

static int cel_seen(uint32_t cost, uint32_t off) {
	for (int i = 0; i < nseen; i++)
		if (seen[i].cost == cost && seen[i].off == off) return 1;
	if (nseen == capseen) {
		capseen = capseen ? capseen * 2 : 1024;
		seen = realloc(seen, (size_t)capseen * sizeof(*seen));
	}
	seen[nseen].cost = cost;
	seen[nseen].off = off;
	nseen++;
	return 0;
}

static void export_cel(int id, const uint8_t *base, uint32_t size, uint32_t off) {
	if (off + 12 > size || cel_seen((uint32_t)id, off)) return;
	const uint8_t *p = base + off;
	int w = rd16(p), h = rd16(p + 2);
	if (w <= 0 || h <= 0 || w > 320 || h > 200) return;
	uint8_t *px = calloc((size_t)w * h, 1);
	/* byleRLEDecode, whole cel: columns top to bottom, left to right */
	const uint8_t *s = p + 12, *e = base + size;
	int x = 0, y = 0;
	while (x < w && s < e) {
		int len = *s++, color = len >> 4;
		len &= 15;
		if (!len) {
			if (s >= e) break;
			len = *s++;
		}
		while (len-- > 0 && x < w) {
			px[y * w + x] = (uint8_t)color;
			if (++y == h) { y = 0; x++; }
		}
	}
	begin("CEL ");
	w16(id);
	w32(off);
	w16(w);
	w16(h);
	fwrite(px, 1, (size_t)w * h, out);
	end();
	free(px);
	counts[4]++;
}

static void export_costume(const LoomRes *r, int id) {
	uint32_t size = 0;
	const uint8_t *res = res_get(r, RT_COSTUME, id, &size);
	if (!res || size < 41) return;
	int numAnim = res[4], format = res[5] & 0x7F;
	if (format != 0x58 && format != 0x59) return;
	const uint8_t *frameOffsets = res + 9, *dataOffsets = res + 41;
	uint16_t ac = rd16(res + 7);
	if (ac >= size) return;
	const uint8_t *animCmds = res + ac;
	counts[3]++;
	for (int anim = 0; anim <= numAnim; anim++) {
		if ((uint32_t)(dataOffsets - res) + anim * 2 + 2 > size) break;
		uint16_t ro = rd16(dataOffsets + anim * 2);
		if (!ro || ro + 2u > size) continue;
		const uint8_t *q = res + ro;
		unsigned mask = rd16(q);
		q += 2;
		for (int limb = 0; limb < 16 && (mask & 0xFFFF); limb++, mask <<= 1) {
			if (!(mask & 0x8000)) continue;
			if ((uint32_t)(q - res) + 1 > size) return;
			unsigned j = *q++;
			if (j == 0xFF) continue;
			if ((uint32_t)(q - res) + 1 > size) return;
			unsigned extra = *q++;
			uint16_t fo = rd16(frameOffsets + limb * 2);
			if (fo >= size) continue;
			for (unsigned k = j; k <= j + (extra & 0x7F); k++) {
				if (ac + k >= size) break;
				int code = animCmds[k] & 0x7F;
				if (code >= 0x78) continue; /* commands, not cels */
				if (fo + code * 2u + 2u > size) continue;
				export_cel(id, res, size, rd16(res + fo + code * 2));
			}
		}
	}
}

int main(int argc, char **argv) {
	if (argc != 3) {
		fprintf(stderr, "usage: %s DATA_DIR OUT.c64src\n", argv[0]);
		return 2;
	}
	static LoomRes r;
	char err[256];
	if (res_load(&r, argv[1], err, sizeof(err)) != 0) {
		fprintf(stderr, "load: %s\n", err);
		return 1;
	}
	if (!(out = fopen(argv[2], "wb"))) {
		perror(argv[2]);
		return 1;
	}
	fwrite(C64_SOURCE_MAGIC, 1, 8, out);
	w32(C64_FORMAT_VERSION);
	uint8_t pal[16];
	for (int i = 0; i < 16; i++) pal[i] = (uint8_t)i;
	for (int room = 0; room < r.num[RT_ROOM]; room++)
		if (res_get(&r, RT_ROOM, room, NULL)) export_room(&r, room, pal);
	export_font(&r);
	for (int id = 0; id < r.num[RT_COSTUME]; id++) export_costume(&r, id);
	fwrite("END", 1, 4, out);
	if (fclose(out) != 0) {
		perror(argv[2]);
		return 1;
	}
	printf("%s: %d rooms, %d object images, %d verb images, %d costumes with %d cels\n", argv[2], counts[0], counts[1],
	       counts[2], counts[3], counts[4]);
	free(seen);
	res_free(&r);
	return 0;
}
