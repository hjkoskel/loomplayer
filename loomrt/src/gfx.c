/* loomrt - EGA background/object/mask decoding.
 * Derived from ScummVM engines/scumm/gfx.cpp (Gdi::drawBitmap, drawStrip,
 * drawStripEGA, getZPlanes, decodeMask, decompressMaskImg) and object.cpp
 * (drawRoomObjects, drawRoomObject, drawObject). GPLv2+. */
#include "gfx.h"

#include <stdlib.h>
#include <string.h>

const uint8_t kEgaPalette[16][3] = {
	{ 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0xAA }, { 0x00, 0xAA, 0x00 }, { 0x00, 0xAA, 0xAA },
	{ 0xAA, 0x00, 0x00 }, { 0xAA, 0x00, 0xAA }, { 0xAA, 0x55, 0x00 }, { 0xAA, 0xAA, 0xAA },
	{ 0x55, 0x55, 0x55 }, { 0x55, 0x55, 0xFF }, { 0x55, 0xFF, 0x55 }, { 0x55, 0xFF, 0xFF },
	{ 0xFF, 0x55, 0x55 }, { 0xFF, 0x55, 0xFF }, { 0xFF, 0xFF, 0x55 }, { 0xFF, 0xFF, 0xFF },
};

int canvas_init(RoomCanvas *c, int width, int height) {
	memset(c, 0, sizeof(*c));
	if (width <= 0 || height <= 0 || width > ROOM_MAX_W || (width & 7)) return -1;
	c->width = width;
	c->height = height;
	c->numStrips = width / 8;
	c->pix = calloc((size_t)width * height, 1);
	c->mask = calloc((size_t)c->numStrips * height, 1);
	return (c->pix && c->mask) ? 0 : -1;
}

void canvas_free(RoomCanvas *c) {
	free(c->pix);
	free(c->mask);
	memset(c, 0, sizeof(*c));
}

int gfx_stat_copyleft_col0;   /* diagnostics: copy-from-left reads at strip column 0 */
int gfx_stat_overrun;         /* diagnostics: runs that continue past the 8th column */

/* Gdi::drawStripEGA. dst points at (strip x, row y) of a buffer with `pitch`;
 * `base` is the start of that buffer (copy-from-left must not read before it). */
static int strip_ega(uint8_t *dst, const uint8_t *base, const uint8_t *limit, int pitch, const uint8_t *src,
                     const uint8_t *srcEnd, int height, const uint8_t *pal) {
	int run, x = 0, y = 0, z;
	uint8_t color;
#define NEXT() do { if (src >= srcEnd) return -1; } while (0)
#define ADVANCE() do { y++; if (y >= height) { y = 0; x++; if (x == 8 && z + 1 < run) gfx_stat_overrun++; } } while (0)
#define PUT(v) do { uint8_t *q_ = dst + y * pitch + x; if (q_ < limit) *q_ = (v); } while (0)
	while (x < 8) {
		NEXT();
		color = *src++;
		if (color & 0x80) {
			run = color & 0x3f;
			if (color & 0x40) {
				NEXT();
				color = *src++;
				if (run == 0) { NEXT(); run = *src++; }
				for (z = 0; z < run; z++) {
					PUT((z & 1) ? pal[color & 0xf] : pal[color >> 4]);
					ADVANCE();
				}
			} else {
				if (run == 0) { NEXT(); run = *src++; }
				for (z = 0; z < run; z++) {
					uint8_t *p = dst + y * pitch + x;
					if (x == 0) gfx_stat_copyleft_col0++;
					PUT((p - 1 >= base && p - 1 < limit) ? p[-1] : 0);
					ADVANCE();
				}
			}
		} else {
			run = color >> 4;
			if (run == 0) { NEXT(); run = *src++; }
			for (z = 0; z < run; z++) {
				PUT(pal[color & 0xf]);
				ADVANCE();
			}
		}
	}
#undef NEXT
#undef ADVANCE
#undef PUT
	return 0;
}

/* Gdi::decompressMaskImg: column of `height` mask bytes, stride numStrips. */
static int mask_strip(uint8_t *dst, int stride, const uint8_t *src, const uint8_t *srcEnd, int height) {
	while (height) {
		if (src >= srcEnd) return -1;
		uint8_t b = *src++;
		if (b & 0x80) {
			b &= 0x7F;
			if (src >= srcEnd) return -1;
			uint8_t c = *src++;
			do {
				*dst = c;
				dst += stride;
				--height;
			} while (--b && height);
		} else {
			do {
				if (src >= srcEnd) return -1;
				*dst = *src++;
				dst += stride;
				--height;
			} while (--b && height);
		}
	}
	return 0;
}

int gfx_draw_smap(RoomCanvas *c, const uint8_t *smap, uint32_t avail, int x, int y, int height,
                  int stripnr, int numstrip, const uint8_t roomPalette[16]) {
	if (avail < 2 || height <= 0 || y < 0 || y + height > c->height) return -1;
	const uint8_t *end = smap + avail;
	uint32_t smapLen = rd16(smap);
	/* z-plane 1 for GF_SMALL_HEADER|GF_16COLOR: ptr + READ_LE_UINT16(ptr) */
	const uint8_t *zp = (smapLen >= 2 && smapLen < avail) ? smap + smapLen : NULL;
	int err = 0;

	for (int k = 0; k < numstrip; k++, stripnr++, x++) {
		if (x < 0 || x >= c->numStrips) continue;
		/* Gdi::drawStrip, GF_16COLOR */
		int offset = -1;
		if ((uint32_t)stripnr * 2 + 2 < smapLen) offset = rd16(smap + stripnr * 2 + 2);
		if (offset < 0 || (uint32_t)offset >= smapLen) { err = -1; continue; }
		uint8_t *dst = c->pix + y * c->width + x * 8;
		if (strip_ega(dst, c->pix, c->pix + (size_t)c->width * c->height, c->width, smap + offset, end, height,
		              roomPalette) != 0)
			err = -1;

		/* Gdi::decodeMask, GF_OLD_BUNDLE: offs = READ_LE_UINT16(zplane + stripnr*2) */
		uint8_t *mdst = c->mask + y * c->numStrips + x;
		if (zp && zp + stripnr * 2 + 2 <= end) {
			uint32_t offs = rd16(zp + stripnr * 2);
			if (offs) {
				if (mask_strip(mdst, c->numStrips, zp + offs, end, height) != 0) err = -1;
			} else {
				for (int h = 0; h < height; h++) mdst[h * c->numStrips] = 0;
			}
		}
	}
	return err;
}

int gfx_draw_room_background(RoomCanvas *c, const RoomInfo *ri, const uint8_t roomPalette[16]) {
	if (!ri->im00 || ri->im00 >= ri->size) return -1;
	return gfx_draw_smap(c, ri->p + ri->im00, ri->size - ri->im00, 0, 0, ri->height, 0, c->numStrips, roomPalette);
}

int gfx_room_objects(const RoomInfo *ri, const uint8_t *globalState, int numGlobal, LocalObject *objs, int maxObjs) {
	int n = 0;
	memset(objs, 0, sizeof(LocalObject) * (size_t)maxObjs);
	for (int i = 0; i < ri->numObjects && n + 1 < maxObjs; i++) {
		ObjCode oc;
		if (ri->obcd[i] + 18u > ri->size || obj_parse(ri->p + ri->obcd[i], &oc) != 0) continue;
		LocalObject *o = &objs[++n];   /* findLocalObjectSlot: first free slot from 1 */
		o->objNr = oc.id;
		o->state = (oc.id < numGlobal) ? globalState[oc.id] : 0;
		o->x = oc.x;
		o->y = oc.y;
		o->width = oc.width;
		o->height = oc.height & ~7;
		o->parent = oc.parent;
		o->parentState = oc.parentState;
		o->obim = ri->obim[i];
		o->obcd = ri->obcd[i];
		/* Objects without an image of their own reuse the next object's OBIM offset.
		 * The engine draws whatever is there if the state is ever set; we only tag it. */
		if (o->obim && o->obim + 4u <= ri->size && o->width) {
			const uint8_t *im = ri->p + o->obim;
			uint32_t first = rd16(im + 2);
			o->hasImage = (first == 2u + 2u * (uint32_t)(o->width / 8)) && rd16(im) > first;
		}
	}
	return n;
}

int gfx_draw_object(RoomCanvas *c, const RoomInfo *ri, const LocalObject *o, const uint8_t roomPalette[16]) {
	if (!o->objNr || !o->width || !o->height || !o->obim || o->obim >= ri->size) return 0;
	/* getObjectImage for GF_OLD_BUNDLE: the image is at room + OBIMoffset, state ignored */
	const uint8_t *ptr = ri->p + o->obim;
	if (o->y + o->height > c->height) return -1;
	return gfx_draw_smap(c, ptr, ri->size - o->obim, o->x / 8, o->y, o->height, 0, o->width / 8, roomPalette);
}

int gfx_draw_room_objects(RoomCanvas *c, const RoomInfo *ri, LocalObject *objs, int n,
                          const uint8_t roomPalette[16], int forceAll) {
	int drawn = 0;
	for (int i = n; i > 0; i--) {
		LocalObject *od = &objs[i];
		if (od->objNr < 1) continue;
		if (forceAll) {
			if (gfx_draw_object(c, ri, od, roomPalette) == 0 && od->obim) drawn++;
			continue;
		}
		if (!(od->state & 0xF)) continue;
		/* drawRoomObject: walk the parent chain while each parent is in the required state */
		const LocalObject *p = od;
		int guard = 0;
		for (;;) {
			int a = p->parentState;
			if (!p->parent) {
				if (gfx_draw_object(c, ri, od, roomPalette) == 0 && od->obim) drawn++;
				break;
			}
			if (p->parent > n || ++guard > n) break;
			p = &objs[p->parent];
			if ((p->state & 0xF) != a) break;
		}
	}
	return drawn;
}
