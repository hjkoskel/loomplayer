/* l64export - write what loom64 (the C64 port, LOOM64PORT.md) needs from the game data, apart from
 * the converted graphics (c64export/c64conv) and sounds (sidexport/sidconv), into one source file
 * for loom64/tools/mkdisks:
 *   INDX  u16 numGlobalObjects, then per object u8 owner | state << 4, u8 class[3] (24 bits, little end)
 *   RLOG  u16 room, u16 width, u16 height, the room chunk without its images (IM00, OBIMs), with
 *         every offset into it fixed: the header's IM00/box/exit/entry offsets, the object and local
 *         script tables; OBIM entries point at where their image was, 0 for an object without an image
 *         of its own (loomrt's test: gfx_room_objects)
 *   MASK  u16 room, u16 strips, u16 height, strips*height bytes: the background's z-plane
 *         (byte = 8 game pixels of a strip, bit 7 leftmost), as loomrt decodes it
 *   OMSK  u16 room, u16 objNr, u16 x0 (strips), y0, w (strips), h (lines), w*h bytes: the z-plane the
 *         object's drawing writes over its rectangle (zeros too; none for an object that has none)
 *   VHSH  u16 room, n x (u16 objNr, u32 hash): every object image's verb image hash (c64_image_hash,
 *         the key of the C64 pack's VIMG sections), for the verb images setVerbObject copies
 *   SCRP  u16 script, the global script chunk
 *   RCUT  u16 room, n x (u32 start, u32 length): the blocks RLOG leaves out (images), in the original
 *         room's offsets (loom64's phase 3 check maps script offsets with them)
 *   COST  u16 costume, u16 structure length L, u16 nrefs, nrefs x (u16 position, u16 cel offset, the cel's
 *         12-byte header: u16 width, height, rel x, rel y, move x, move y), then
 *         L bytes: the costume up to its first cel (header, tables, animation commands; a little more
 *         when a table read reaches past it, see export_costume). Each ref is
 *         a frame-table entry (at position) pointing at a cel; loom64 puts its own cels after L.
 *         (A few entries point into the tables themselves, not at a cel; they are refs all the same.)
 *   CHRW  u8 number of characters n, u8 font height, n widths, n x 8 glyph rows: the game's charset
 *         (99.LFL), which the game's text layout measures with and cursors are made from (loom64 draws
 *         text in its own font, laid out by these widths)
 * Same section framing as c64pack.h: magic "LOOM64S" + version, { tag, u32 length, data }, "END".
 * usage: l64export DATA_DIR OUT.l64src
 * The output is derived from your game data: keep it local. GPLv2+. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/c64pack.h"
#include "../src/gfx.h"
#include "../src/res.h"

static FILE *out;
static long secStart;
static int problems;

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

/* ---- rooms ---- */

static uint32_t starts[ROOM_MAX_OBJ * 2 + ROOM_MAX_LOCAL + 8];
static int nstarts;

static uint32_t next_start(uint32_t o, uint32_t size) {
	uint32_t n = size;
	for (int i = 0; i < nstarts; i++)
		if (starts[i] > o && starts[i] < n) n = starts[i];
	return n;
}

/* whether an object has an image of its own, as loomrt decides it (gfx_room_objects): objects without
 * one reuse another block's offset as their OBIM (room 7: the next object's OBCD) */
static int has_image(const RoomInfo *ri, int i) {
	uint32_t obim = ri->obim[i], obcd = ri->obcd[i];
	if (!obim || obim + 4u > ri->size || !obcd || obcd + 18u > ri->size) return 0;
	int width = ri->p[obcd + 9] * 8; /* obj_parse: objp[9] */
	if (!width) return 0;
	uint32_t first = rd16(ri->p + obim + 2);
	return first == 2u + 2u * (uint32_t)(width / 8) && rd16(ri->p + obim) > first;
}

static void export_room(const LoomRes *r, int room) {
	RoomInfo ri;
	if (room_parse(r, room, &ri) != 0) return;
	const uint8_t *p = ri.p;
	uint32_t size = ri.size;
	uint16_t box = rd16(p + 0x15);

	/* the blocks the room is made of, by where they start */
	nstarts = 0;
	starts[nstarts++] = ri.im00;
	if (box) starts[nstarts++] = box;
	if (ri.excd) starts[nstarts++] = ri.excd;
	if (ri.encd) starts[nstarts++] = ri.encd;
	for (int i = 0; i < ri.numObjects; i++) {
		if (has_image(&ri, i)) starts[nstarts++] = ri.obim[i];
		if (ri.obcd[i]) starts[nstarts++] = ri.obcd[i];
	}
	for (int i = 0; i < ri.numLocal; i++) starts[nstarts++] = ri.localOffs[i];

	/* the image blocks: IM00 and every OBIM, up to the next block */
	uint8_t *cut = calloc(size, 1);
	uint32_t a = ri.im00, b = next_start(a, size);
	memset(cut + a, 1, b - a);
	for (int i = 0; i < ri.numObjects; i++)
		if (has_image(&ri, i)) {
			a = ri.obim[i], b = next_start(a, size);
			memset(cut + a, 1, b - a);
		}
	/* nothing else may start inside an image block */
	for (int i = 0; i < nstarts; i++) {
		int isImage = starts[i] == ri.im00;
		for (int k = 0; k < ri.numObjects; k++) isImage |= has_image(&ri, k) && starts[i] == ri.obim[k];
		if (!isImage && starts[i] < size && cut[starts[i]]) {
			fprintf(stderr, "room %d: a block at %u starts inside an image\n", room, starts[i]);
			problems++;
		}
	}
	/* old offset -> new offset (an offset inside a cut block maps to where the block was) */
	uint32_t *map = malloc((size + 1) * sizeof(uint32_t));
	uint32_t n = 0;
	for (uint32_t o = 0; o <= size; o++) {
		map[o] = n;
		if (o < size && !cut[o]) n++;
	}
	uint8_t *q = malloc(n);
	n = 0;
	for (uint32_t o = 0; o < size; o++)
		if (!cut[o]) q[n++] = p[o];
#define PUT16(at, v) (q[at] = (uint8_t)(v), q[(at) + 1] = (uint8_t)((v) >> 8))
	PUT16(0, n); /* the chunk's own size */
	PUT16(0x0A, map[ri.im00]);
	if (box) PUT16(0x15, map[box]);
	if (ri.excd) PUT16(0x19, map[ri.excd]);
	if (ri.encd) PUT16(0x1B, map[ri.encd]);
	uint32_t t = 29;
	for (int i = 0; i < ri.numObjects; i++) {
		PUT16(t + 2 * i, has_image(&ri, i) ? (map[ri.obim[i]] ? map[ri.obim[i]] : 1) : 0);
		if (ri.obcd[i]) PUT16(t + 2 * ri.numObjects + 2 * i, map[ri.obcd[i]]);
	}
	t += ri.numObjects * 4u + ri.numSounds + ri.numScripts;
	for (int i = 0; i < ri.numLocal; i++, t += 3) PUT16(t + 1, map[ri.localOffs[i]]);
	/* the box matrix runs up to IM00: its length must not change */
	if (box) {
		uint32_t bsize = p[box] * 18u + 1;
		if (ri.im00 - box != (int)(map[ri.im00] - map[box]) || ri.im00 < box + bsize) {
			fprintf(stderr, "room %d: the box matrix does not end at IM00\n", room);
			problems++;
		}
	}
	begin("RLOG");
	w16(room);
	w16(ri.width);
	w16(ri.height);
	fwrite(q, 1, n, out);
	end();
	/* where the cut blocks were (for comparing script offsets with loomrt: loom64's phase 3 check) */
	begin("RCUT");
	w16(room);
	for (uint32_t o = 0; o < size;) {
		if (!cut[o]) { o++; continue; }
		uint32_t e = o;
		while (e < size && cut[e]) e++;
		w32(o);
		w32(e - o);
		o = e;
	}
	end();
	free(q);
	free(map);
	free(cut);

	/* verb image hashes, computed as tools/c64export.c does */
	begin("VHSH");
	w16(room);
	for (int i = 0; i < ri.numObjects; i++) {
		if (!ri.obim[i] || !ri.obcd[i] || ri.obim[i] + 2u > size || ri.obcd[i] + 16u > size) continue;
		const uint8_t *obim = p + ri.obim[i], *obcd = p + ri.obcd[i];
		uint32_t isize = rd16(obim);
		int ws = obcd[9], h = obcd[15] / 8 * 8;
		if (!ws || !h || ri.obim[i] + isize > size) continue;
		w16(rd16(obcd + 4));
		w32(c64_image_hash(obim, isize, ws, h));
	}
	end();

	/* z-planes: the background's, then each object's own over its rectangle */
	uint8_t pal[16];
	for (int i = 0; i < 16; i++) pal[i] = (uint8_t)i;
	RoomCanvas c;
	if (canvas_init(&c, ri.width, ri.height) != 0) return;
	gfx_draw_room_background(&c, &ri, pal);
	begin("MASK");
	w16(room);
	w16(c.numStrips);
	w16(ri.height);
	fwrite(c.mask, 1, (size_t)c.numStrips * ri.height, out);
	end();
	static LocalObject objs[ROOM_MAX_OBJ + 1];
	uint8_t *m1 = malloc((size_t)c.numStrips * c.height);
	if (!m1) return;
	int no = gfx_room_objects(&ri, r->objState, r->numGlobalObjects, objs, ROOM_MAX_OBJ);
	for (int i = 1; i <= no; i++) {
		LocalObject *o = &objs[i];
		if (!o->hasImage || !o->width || !o->height || !o->obim) continue;
		/* drawn as the game draws it (render.c: height & ~7), twice, over masks of 0x00 and of 0xFF:
		 * the bytes that come out the same are the ones it writes (zeros too: an object's z-plane
		 * replaces the room's under it; an object without one leaves the room's) */
		LocalObject lo = *o;
		lo.height &= ~7;
		if (!lo.height) continue;
		memset(c.mask, 0xFF, (size_t)c.numStrips * c.height);
		if (gfx_draw_object(&c, &ri, &lo, pal) != 0) continue;
		memcpy(m1, c.mask, (size_t)c.numStrips * c.height);
		memset(c.mask, 0, (size_t)c.numStrips * c.height);
		gfx_draw_object(&c, &ri, &lo, pal);
		int x0 = lo.x / 8, y0 = lo.y, x1 = lo.x / 8 + lo.width / 8, y1 = lo.y + lo.height;
		if (x0 < 0) x0 = 0;
		if (y0 < 0) y0 = 0;
		if (x1 > c.numStrips) x1 = c.numStrips;
		if (y1 > ri.height) y1 = ri.height;
		if (x1 <= x0 || y1 <= y0) continue;
		int written = 0, all = 1;
		for (int y = y0; y < y1; y++)
			for (int x = x0; x < x1; x++) {
				int k = y * c.numStrips + x;
				if (c.mask[k] == m1[k]) written = 1;
				else all = 0;
			}
		if (!written) continue;
		if (!all) {
			fprintf(stderr, "room %d object %d: its z-plane covers part of its rectangle\n", room, o->objNr);
			problems++;
		}
		begin("OMSK");
		w16(room);
		w16(o->objNr);
		w16(x0);
		w16(y0);
		w16(x1 - x0);
		w16(y1 - y0);
		for (int y = y0; y < y1; y++) fwrite(c.mask + y * c.numStrips + x0, 1, (size_t)(x1 - x0), out);
		end();
	}
	free(m1);
	canvas_free(&c);
}

/* ---- costumes (layout: src/costume.c, tools/c64export.c) ---- */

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
	static uint32_t refPos[4096], refCel[4096];
	int nrefs = 0;
	uint32_t structEnd = 41 + 2u * (numAnim + 1), firstCel = size;
	if (ac + 1u > structEnd) structEnd = ac + 1u;
	for (int anim = 0; anim <= numAnim; anim++) {
		if (41u + anim * 2 + 2 > size) break;
		uint16_t ro = rd16(dataOffsets + anim * 2);
		if (!ro || ro + 2u > size) continue;
		const uint8_t *q = res + ro;
		unsigned mask = rd16(q);
		q += 2;
		for (int limb = 0; limb < 16 && (mask & 0xFFFF); limb++, mask <<= 1) {
			if (!(mask & 0x8000)) continue;
			unsigned j = *q++;
			if (j == 0xFF) continue;
			unsigned extra = *q++;
			uint16_t fo = rd16(frameOffsets + limb * 2);
			if (fo >= size) continue;
			for (unsigned k = j; k <= j + (extra & 0x7F); k++) {
				if (ac + k >= size) break;
				if (ac + k + 1 > structEnd) structEnd = ac + k + 1;
				int code = animCmds[k] & 0x7F;
				if (code >= 0x78) continue;
				uint32_t pos = fo + code * 2u;
				if (pos + 2 > size) continue;
				if (pos + 2 > structEnd) structEnd = pos + 2;
				uint16_t cel = rd16(res + pos);
				if (cel + 12u > size) continue;
				/* a cel starts after the animation commands; an entry pointing into the tables
				 * (costume 52, limbs 4-15) is no real cel: kept as a ref, mkdisks resolves it
				 * through the C64 pack like any other */
				if (cel >= ac && cel < firstCel) firstCel = cel;
				int dup = 0;
				for (int i = 0; i < nrefs; i++) dup |= refPos[i] == pos;
				if (!dup && nrefs < 4096) refPos[nrefs] = pos, refCel[nrefs] = cel, nrefs++;
			}
		}
		if ((uint32_t)(q - res) > structEnd) structEnd = (uint32_t)(q - res);
		if (ro + 2u > structEnd) structEnd = ro + 2u;
	}
	/* L: every byte the engine reads as structure. Usually that ends before the first cel; costume 52's
	 * unused limbs 4-15 have their frame table at its first cel, so the cel's first bytes are kept as
	 * structure too (loom64's cels are reached through the refs, never by these offsets). */
	uint32_t L = structEnd > firstCel ? structEnd : firstCel;
	if (L > size) L = size;
	begin("COST");
	w16(id);
	w16((int)L);
	w16(nrefs);
	for (int i = 0; i < nrefs; i++) {
		w16((int)refPos[i]);
		w16((int)refCel[i]);
		fwrite(res + refCel[i], 1, 12, out);
	}
	fwrite(res, 1, L, out);
	end();
}

int main(int argc, char **argv) {
	if (argc != 3) {
		fprintf(stderr, "usage: %s DATA_DIR OUT.l64src\n", argv[0]);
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
	fwrite("LOOM64S", 1, 8, out);
	w32(1);
	begin("INDX");
	w16(r.numGlobalObjects);
	for (int i = 0; i < r.numGlobalObjects; i++) {
		w8(r.objOwner[i] | r.objState[i] << 4);
		w8((int)(r.objClass[i] & 0xFF));
		w8((int)(r.objClass[i] >> 8 & 0xFF));
		w8((int)(r.objClass[i] >> 16 & 0xFF));
	}
	end();
	if (r.charset && r.charsetSize > 8 && r.charsetSize >= 8u + 9u * r.charset[2 + 4]) {
		const uint8_t *f = r.charset + 2; /* (after its u16 size, as loomrt's charset_init) */
		begin("CHRW");
		w8(f[4]);
		w8(f[5]);
		fwrite(f + 6, 1, 9u * f[4], out); /* widths, then the glyphs (charset_set_cur) */
		end();
	} else {
		fprintf(stderr, "no charset\n");
		problems++;
	}
	int counts[4] = { 0 };
	for (int room = 0; room < r.num[RT_ROOM]; room++)
		if (res_get(&r, RT_ROOM, room, NULL)) export_room(&r, room), counts[0]++;
	for (int s = 0; s < r.num[RT_SCRIPT]; s++) {
		uint32_t size;
		const uint8_t *p = res_get(&r, RT_SCRIPT, s, &size);
		if (!p) continue;
		begin("SCRP");
		w16(s);
		fwrite(p, 1, size, out);
		end();
		counts[1]++;
	}
	for (int id = 0; id < r.num[RT_COSTUME]; id++)
		if (res_get(&r, RT_COSTUME, id, NULL)) export_costume(&r, id), counts[2]++;
	fwrite("END", 1, 4, out);
	if (fclose(out) != 0) {
		perror(argv[2]);
		return 1;
	}
	printf("%s: %d objects, %d rooms, %d scripts, %d costumes%s\n", argv[2], r.numGlobalObjects, counts[0], counts[1],
	       counts[2], problems ? " (with problems, see above)" : "");
	res_free(&r);
	return problems ? 1 : 0;
}
