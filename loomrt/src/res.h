/* loomrt - minimal Loom (DOS/EGA) runtime
 * Copyright (C) 2026 loomrt contributors
 * Resource layout knowledge derived from ScummVM (engines/scumm/resource_v3.cpp,
 * resource_v4.cpp, room.cpp, object.cpp), Copyright (C) ScummVM Team.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the Free
 * Software Foundation; either version 2 of the License, or (at your option)
 * any later version.
 */
#ifndef LOOMRT_RES_H
#define LOOMRT_RES_H

#include <stddef.h>
#include <stdint.h>

#define RES_MAX_FILES 100
#define RES_MAX_DIR 256
#define RES_INVALID 0xFFFFu

enum { RT_ROOM = 0, RT_COSTUME, RT_SCRIPT, RT_SOUND, RT_COUNT };

typedef struct {
	uint8_t *data;  /* decoded (XOR 0xFF) file contents, NULL if absent */
	uint32_t size;
	uint8_t *chunkStart; /* chunkStart[o] != 0 if a [u16 size] chunk starts at offset o */
	int chainOk;    /* chunk chain tiles the file exactly */
} LflFile;

typedef struct {
	uint8_t file;   /* LFL file number holding the resource */
	uint16_t offs;  /* offset inside that file, RES_INVALID if absent */
} ResEntry;

typedef struct {
	LflFile files[RES_MAX_FILES];
	uint8_t *charset;       /* 99.LFL, not XOR'd: [u16 size][data] */
	uint32_t charsetSize;

	uint16_t numGlobalObjects;
	uint32_t *objClass;     /* 24-bit class bits per global object */
	uint8_t *objOwner;      /* low nibble */
	uint8_t *objState;      /* high nibble */

	int num[RT_COUNT];
	ResEntry dir[RT_COUNT][RES_MAX_DIR];
} LoomRes;

/* Load every NN.LFL from dir, decode, parse 00.LFL. Returns 0 on success. */
int res_load(LoomRes *r, const char *dir, char *err, size_t errlen);
void res_free(LoomRes *r);

/* Pointer to the start of a resource chunk ([u16 size]...), NULL if absent.
 * Rooms are always at offset 0 of file N. Entries whose offset is not a chunk
 * boundary (stale index entries) are treated as absent. */
const uint8_t *res_get(const LoomRes *r, int type, int idx, uint32_t *size);

const char *res_type_name(int type);

/* Called for every resource res_get hands out (loomrun --resuse: which room uses what, for loom64's
 * disk layout). NULL: no hook. */
extern void (*res_use_hook)(int type, int idx);
/* Called when setVerbObject copies an object's image from a room (defined in verbs.c). */
extern void (*verb_image_hook)(int room, int object);
/* Called for every costume cel an actor draws (defined in costume.c). */
extern void (*cel_use_hook)(int costume, unsigned celOffset);

/* Why res_get failed: 0 ok, 1 not listed, 2 file missing, 3 not on a chunk boundary */
int res_status(const LoomRes *r, int type, int idx);

/* ---- room parsing (v3old layout; offsets relative to the room chunk) ---- */

#define ROOM_MAX_OBJ 200
#define ROOM_MAX_LOCAL 64

typedef struct {
	const uint8_t *p;
	uint32_t size;
	int width, height;
	uint16_t im00;          /* background SMAP offset */
	uint16_t excd, encd;    /* exit/entry script offsets (0 = none) */
	int boxOffs;            /* byte 21 */
	int numObjects;
	uint16_t obim[ROOM_MAX_OBJ];
	uint16_t obcd[ROOM_MAX_OBJ];
	int numSounds, numScripts;
	const uint8_t *soundIds, *scriptIds;
	int numLocal;
	uint8_t localId[ROOM_MAX_LOCAL];
	uint16_t localOffs[ROOM_MAX_LOCAL];
} RoomInfo;

int room_parse(const LoomRes *r, int room, RoomInfo *ri);

/* Object code (OC) block accessors; objp points at the OC chunk start. */
typedef struct {
	uint16_t size;
	uint16_t id;
	int x, y, width, height;
	int parent, parentState;
	int walkX, walkY, actorDir;
	const char *name;
	int numVerbs;
	uint8_t verb[64];
	uint16_t verbOffs[64];  /* relative to objp */
} ObjCode;

int obj_parse(const uint8_t *objp, ObjCode *oc);

static inline uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

#endif
