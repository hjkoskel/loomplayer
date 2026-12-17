/* loomrt - resource loading for Loom DOS/EGA (SCUMM v3old).
 * Derived from ScummVM engines/scumm (GPLv2+). See res.h for license. */
#include "res.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void seterr(char *err, size_t n, const char *fmt, ...) {
	if (!err || !n) return;
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(err, n, fmt, ap);
	va_end(ap);
}

static uint8_t *read_file(const char *dir, const char *name, uint32_t *size) {
	char path[1024];
	snprintf(path, sizeof(path), "%s/%s", dir, name);
	FILE *f = fopen(path, "rb");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (n < 0) { fclose(f); return NULL; }
	uint8_t *buf = malloc((size_t)n + 1);
	if (!buf) { fclose(f); return NULL; }
	if (fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return NULL; }
	fclose(f);
	*size = (uint32_t)n;
	return buf;
}

const char *res_type_name(int type) {
	static const char *names[RT_COUNT] = { "room", "costume", "script", "sound" };
	return (type >= 0 && type < RT_COUNT) ? names[type] : "?";
}

int res_load(LoomRes *r, const char *dir, char *err, size_t errlen) {
	memset(r, 0, sizeof(*r));

	for (int i = 0; i < RES_MAX_FILES; i++) {
		if (i == 99) continue;  /* charset, handled below */
		char name[16];
		snprintf(name, sizeof(name), "%02d.LFL", i);
		uint32_t size;
		uint8_t *d = read_file(dir, name, &size);
		if (!d) continue;
		for (uint32_t k = 0; k < size; k++) d[k] ^= 0xFF;   /* GF_USE_KEY, key 0xFF */
		r->files[i].data = d;
		r->files[i].size = size;
		if (i == 0) continue;
		/* walk the [u16 size][payload] chunk chain */
		uint8_t *cs = calloc(size + 1, 1);
		uint32_t pos = 0;
		while (pos + 2 <= size) {
			uint32_t sz = rd16(d + pos);
			if (sz < 2 || pos + sz > size) break;
			cs[pos] = 1;
			pos += sz;
		}
		r->files[i].chunkStart = cs;
		r->files[i].chainOk = (pos == size);
	}
	if (!r->files[0].data) {
		seterr(err, errlen, "00.LFL not found in '%s'", dir);
		return -1;
	}

	/* 99.LFL: charset 0, read without the XOR key (ScummEngine_v3::loadCharset). */
	{
		uint32_t size;
		uint8_t *d = read_file(dir, "99.LFL", &size);
		if (!d) { seterr(err, errlen, "99.LFL (charset) not found"); return -1; }
		r->charset = d;
		r->charsetSize = size;
	}

	/* 00.LFL index (ScummEngine_v3old::readIndexFile + ScummEngine_v4::readGlobalObjects) */
	const uint8_t *p = r->files[0].data;
	const uint8_t *end = p + r->files[0].size;
	if (end - p < 4 || rd16(p) != 0x0100) {
		seterr(err, errlen, "00.LFL: bad magic");
		return -1;
	}
	r->numGlobalObjects = rd16(p + 2);
	p += 4;
	if ((size_t)(end - p) < (size_t)r->numGlobalObjects * 4) {
		seterr(err, errlen, "00.LFL: truncated object table");
		return -1;
	}
	r->objClass = calloc(r->numGlobalObjects, sizeof(uint32_t));
	r->objOwner = calloc(r->numGlobalObjects, 1);
	r->objState = calloc(r->numGlobalObjects, 1);
	for (int i = 0; i < r->numGlobalObjects; i++, p += 4) {
		r->objClass[i] = p[0] | (p[1] << 8) | ((uint32_t)p[2] << 16);
		r->objOwner[i] = p[3] & 0x0F;   /* OF_OWNER_MASK */
		r->objState[i] = p[3] >> 4;     /* OF_STATE_SHL */
	}

	for (int t = 0; t < RT_COUNT; t++) {
		if (p >= end) { seterr(err, errlen, "00.LFL: truncated directory %d", t); return -1; }
		int n = *p++;
		if ((size_t)(end - p) < (size_t)n * 3) {
			seterr(err, errlen, "00.LFL: truncated directory %s", res_type_name(t));
			return -1;
		}
		r->num[t] = n;
		for (int i = 0; i < n; i++)
			r->dir[t][i].file = (t == RT_ROOM) ? (uint8_t)i : p[i];
		p += n;
		for (int i = 0; i < n; i++, p += 2)
			r->dir[t][i].offs = rd16(p);
	}
	return 0;
}

void res_free(LoomRes *r) {
	for (int i = 0; i < RES_MAX_FILES; i++) {
		free(r->files[i].data);
		free(r->files[i].chunkStart);
	}
	free(r->charset);
	free(r->objClass);
	free(r->objOwner);
	free(r->objState);
	memset(r, 0, sizeof(*r));
}

int res_status(const LoomRes *r, int type, int idx) {
	if (type < 0 || type >= RT_COUNT || idx < 0 || idx >= r->num[type]) return 1;
	const ResEntry *e = &r->dir[type][idx];
	if (e->offs == RES_INVALID) return 1;
	int fileNo = e->file;
	if (fileNo >= RES_MAX_FILES || fileNo == 0 || fileNo == 99 || !r->files[fileNo].data) return 2;
	uint32_t offs = (type == RT_ROOM) ? 0 : e->offs;
	const LflFile *f = &r->files[fileNo];
	if (offs >= f->size || !f->chunkStart[offs]) return 3;
	return 0;
}

void (*res_use_hook)(int type, int idx);

const uint8_t *res_get(const LoomRes *r, int type, int idx, uint32_t *size) {
	if (res_status(r, type, idx) != 0) return NULL;
	if (res_use_hook) res_use_hook(type, idx);
	const ResEntry *e = &r->dir[type][idx];
	uint32_t offs = (type == RT_ROOM) ? 0 : e->offs;
	const LflFile *f = &r->files[e->file];
	if (size) *size = rd16(f->data + offs);
	return f->data + offs;
}

int room_parse(const LoomRes *r, int room, RoomInfo *ri) {
	memset(ri, 0, sizeof(*ri));
	uint32_t size;
	const uint8_t *p = res_get(r, RT_ROOM, room, &size);
	if (!p || size < 29) return -1;
	ri->p = p;
	ri->size = size;
	ri->width = rd16(p + 4);
	ri->height = rd16(p + 6);
	ri->im00 = rd16(p + 0x0A);
	ri->numObjects = p[20];
	ri->boxOffs = p[21];
	ri->numSounds = p[23];
	ri->numScripts = p[24];
	ri->excd = rd16(p + 0x19);
	ri->encd = rd16(p + 0x1B);
	if (ri->numObjects > ROOM_MAX_OBJ) return -1;

	const uint8_t *q = p + 29;
	if (29u + ri->numObjects * 4u + ri->numSounds + ri->numScripts >= size) return -1;
	for (int i = 0; i < ri->numObjects; i++) {
		ri->obim[i] = rd16(q + 2 * i);
		ri->obcd[i] = rd16(q + 2 * ri->numObjects + 2 * i);
	}
	q += ri->numObjects * 4;
	ri->soundIds = q;
	q += ri->numSounds;
	ri->scriptIds = q;
	q += ri->numScripts;
	/* local scripts: [u8 id][u16 offs]... terminated by 0 (setupRoomSubBlocks) */
	while (q < p + size && *q) {
		if (ri->numLocal >= ROOM_MAX_LOCAL || q + 3 > p + size) return -1;
		ri->localId[ri->numLocal] = q[0];
		ri->localOffs[ri->numLocal] = rd16(q + 1);
		ri->numLocal++;
		q += 3;
	}
	return 0;
}

int obj_parse(const uint8_t *objp, ObjCode *oc) {
	/* ScummEngine_v4::resetRoomObject with GF_OLD_BUNDLE (ptr = objp - 2) */
	memset(oc, 0, sizeof(*oc));
	oc->size = rd16(objp);
	if (oc->size < 18) return -1;
	oc->id = rd16(objp + 4);
	oc->x = objp[7] * 8;
	oc->y = (objp[8] & 0x7F) * 8;
	oc->parentState = (objp[8] & 0x80) ? 1 : 0;
	oc->width = objp[9] * 8;
	oc->parent = objp[10];
	oc->walkX = rd16(objp + 11);
	oc->walkY = rd16(objp + 13);
	oc->actorDir = objp[15] & 7;
	oc->height = objp[15] & 0xF8;
	int nameOffs = objp[16];
	oc->name = (nameOffs > 0 && nameOffs < oc->size) ? (const char *)objp + nameOffs : "";
	const uint8_t *v = objp + 17;  /* getVerbEntrypoint: GF_OLD_BUNDLE -> objptr + 17 */
	while (v + 3 <= objp + oc->size && *v) {
		if (oc->numVerbs >= 64) return -1;
		oc->verb[oc->numVerbs] = v[0];
		oc->verbOffs[oc->numVerbs] = rd16(v + 1);
		oc->numVerbs++;
		v += 3;
	}
	return 0;
}
