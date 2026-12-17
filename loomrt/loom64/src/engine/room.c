/* loom64: room changes. Ported by hand from loomrt src/room.c (ScummVM engines/scumm/room.cpp
 * startScene, ScummEngine_v3old::setupRoomSubBlocks / resetRoomSubBlocks) and the room parser of
 * loomrt src/res.c to C89. The room's logic resource is loom64's (l64export RLOG: the room chunk
 * without its images, every offset fixed); it stays in the heap while the room is current.
 * GPLv2+. */
#include <string.h>

#include "engine.h"
#include "fatal.h"
#include "../lib/res.h"

void initScreens(int b, int h) {
	G.screenB = b;
	G.screenH = h;
}

/* loomrt res.c room_parse */
u8 room_parse(u8 room, RoomInfo *ri) {
	const u8 *p, *q, *end;
	u16 size;
	memset(ri, 0, sizeof(*ri));
	p = res_get(RT_ROOM_LOGIC, room);
	if (!p) return 1;
	size = res_size;
	if (size < 29) return 1;
	ri->p = p;
	ri->size = size;
	ri->width = RD16(p + 4);
	ri->height = RD16(p + 6);
	ri->numObjects = p[20];
	ri->objTable = 29;
	/* objects' OBIM and OBCD offsets, sound ids, script ids, then the local scripts */
	if (29u + ri->numObjects * 4u + p[23] + p[24] >= size) return 1;
	ri->localTable = 29 + ri->numObjects * 4 + p[23] + p[24];
	q = p + ri->localTable;
	end = p + size;
	while (q < end && *q) {
		if (q + 3 > end) return 1;
		ri->numLocal++;
		q += 3;
	}
	return 0;
}

void setupRoomSubBlocks(void) {
	const u8 *roomptr, *q;
	u8 i, id;
	G.ENCD_offs = 0;
	G.EXCD_offs = 0;
	if (G.ri.p) res_keep(G.ri.p, 0);
	res_forget(RT_LOCAL_SCRIPT, RT_LOCAL_OLD); /* (the last room's: their numbers are the next one's too) */
	if (room_parse(G.roomResource, &G.ri)) {
		G.ri.p = 0;
		vm_fatal(F_ROOM);
		return;
	}
	G.ri.p = res_keep_moved((u8 *)G.ri.p, 1); /* (moved up: RoomInfo holds no other pointer into it) */
	roomptr = G.ri.p;
	G.roomWidth = RD16(roomptr + 4);
	G.roomHeight = RD16(roomptr + 6);
	G.numObjectsInRoom = roomptr[20];
	G.EXCD_offs = RD16(roomptr + 0x19);
	G.ENCD_offs = RD16(roomptr + 0x1B);

	memset(G.localScriptOffsets, 0, sizeof(G.localScriptOffsets));
	q = roomptr + G.ri.localTable;
	for (i = 0; i < G.ri.numLocal; i++, q += 3) {
		id = q[0];
		if (id >= NUM_GLOBAL_SCRIPTS && id - NUM_GLOBAL_SCRIPTS < NUM_LOCAL_SCRIPTS)
			G.localScriptOffsets[id - NUM_GLOBAL_SCRIPTS] = RD16(q + 1);
	}
}

static void resetRoomSubBlocks(void) {
	const u8 *roomptr = G.ri.p, *ptr;
	u16 boxOffs, size;
	int msize;
	G.boxesSize = 0;
	G.boxMatrix = 0;
	G.boxMatrixSize = 0;

	boxOffs = RD16(roomptr + 0x15);
	if (boxOffs && boxOffs < G.ri.size) {
		ptr = roomptr + boxOffs;
		size = *ptr * 18 + 1;
		if (boxOffs + (u32)size > G.ri.size || *ptr > MAX_BOXES) { vm_fatal(F_BOX); return; }
		G.boxes = ptr;
		for (msize = 0; msize < *ptr; msize++) G.boxFlags[msize] = ptr[1 + msize * 18 + 17];
		G.boxesSize = size;
		ptr += size;
		msize = (int)(RD16(roomptr + 0x0A) - boxOffs) - (int)size;
		if (msize > 0 && boxOffs + (u32)size + (u32)msize <= G.ri.size) {
			G.boxMatrix = ptr;
			G.boxMatrixSize = msize;
		}
	}
}

void startScene(u8 room) {
	u8 i;
	ScriptSlot *ss;
	stopTalk();
	fadeOut(G.switchRoomEffect2);
	G.newEffect = G.switchRoomEffect;

	if (G.currentScript != 0xFF) {
		ss = &G.slot[G.currentScript];
		if (ss->where == WIO_ROOM || ss->where == WIO_FLOBJECT || ss->where == WIO_LOCAL) G.currentScript = 0xFF;
	}

	runExitScript();
	killScriptsAndResources();
	clearDrawObjectQueue();

	for (i = 1; i < NUM_ACTORS; i++) hideActor(&G.actors[i]);

	for (i = 0; i < 16; i++) {
		G.roomPalette[i] = i;
		G.shadowPalette[i] = i;
	}

	VAR(VAR_ROOM) = room;
	G.fullRedraw = 1;
	G.currentRoom = room;
	G.roomResource = room; /* room < 0x80: no resource mapper */
	VAR(VAR_ROOM_RESOURCE) = G.roomResource;

	clearRoomObjects();

	if (G.currentRoom == 0) {
		G.ENCD_offs = G.EXCD_offs = 0;
		G.numObjectsInRoom = 0;
		if (G.ri.p) res_keep(G.ri.p, 0);
		res_forget(RT_LOCAL_SCRIPT, RT_LOCAL_OLD);
		memset(&G.ri, 0, sizeof(G.ri));
		/* (loomrt keeps the last room's boxes here; their matrix was in its resource) */
		G.boxMatrix = 0;
		G.boxMatrixSize = 0;
		return;
	}

	setupRoomSubBlocks();
	if (G.fatal) return;
	resetRoomSubBlocks();
	resetRoomObjects();

	VAR(VAR_CAMERA_MIN_X) = SCREEN_W / 2;
	VAR(VAR_CAMERA_MAX_X) = G.roomWidth - (SCREEN_W / 2);
	G.camera.mode = CAM_NORMAL;
	G.camera.curX = G.camera.destX = SCREEN_W / 2;
	G.camera.curY = G.camera.destY = SCREEN_H / 2;

	if (G.roomResource == 0) return;

	showActors();
	G.egoPositioned = 0;
	runEntryScript();
	G.doEffect = 1;
}
