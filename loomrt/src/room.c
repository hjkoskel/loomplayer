/* loomrt - room changes. Port of ScummVM engines/scumm/room.cpp startScene,
 * ScummEngine_v3old::setupRoomSubBlocks / resetRoomSubBlocks. GPLv2+. */
#include "vm_internal.h"

#include <stdlib.h>
#include <string.h>

void initScreens(int b, int h) {
	G.screenB = b;
	G.screenH = h;
}

void setupRoomSubBlocks(void) {
	G.ENCD_offs = 0;
	G.EXCD_offs = 0;
	if (room_parse(&G.res, G.roomResource, &G.ri) != 0) {
		vm_fatal("room %d: data not found", G.roomResource);
		return;
	}
	const uint8_t *roomptr = G.ri.p;
	G.roomWidth = rd16(roomptr + 4);
	G.roomHeight = rd16(roomptr + 6);
	G.numObjectsInRoom = roomptr[20];
	G.EXCD_offs = rd16(roomptr + 0x19);
	G.ENCD_offs = rd16(roomptr + 0x1B);

	memset(G.localScriptOffsets, 0, sizeof(G.localScriptOffsets));
	for (int i = 0; i < G.ri.numLocal; i++) {
		int id = G.ri.localId[i];
		if (id >= NUM_GLOBAL_SCRIPTS) G.localScriptOffsets[id - NUM_GLOBAL_SCRIPTS] = G.ri.localOffs[i];
	}
}

static void resetRoomSubBlocks(void) {
	const uint8_t *roomptr = G.ri.p;
	free(G.boxes);
	free(G.boxMatrix);
	G.boxes = G.boxMatrix = NULL;
	G.boxesSize = G.boxMatrixSize = 0;

	uint16_t boxOffs = rd16(roomptr + 0x15);
	if (boxOffs && boxOffs < G.ri.size) {
		const uint8_t *ptr = roomptr + boxOffs;
		int numOfBoxes = *ptr;
		int size = numOfBoxes * 18 + 1;
		if (boxOffs + (uint32_t)size > G.ri.size) { vm_fatal("room %d: box data out of range", G.roomResource); return; }
		G.boxes = malloc((size_t)size);
		memcpy(G.boxes, ptr, (size_t)size);
		G.boxesSize = size;
		ptr += size;
		int msize = (rd16(roomptr + 0x0A) - boxOffs) - size;
		if (msize > 0 && boxOffs + (uint32_t)size + (uint32_t)msize <= G.ri.size) {
			G.boxMatrix = malloc((size_t)msize);
			memcpy(G.boxMatrix, ptr, (size_t)msize);
			G.boxMatrixSize = msize;
		}
	}
}

void startScene(int room) {
	stopTalk();
	fadeOut(G.switchRoomEffect2); /* the picture side happens in the renderer */
	G.newEffect = G.switchRoomEffect;

	if (G.currentScript != 0xFF) {
		ScriptSlot *ss = &G.slot[G.currentScript];
		if (ss->where == WIO_ROOM || ss->where == WIO_FLOBJECT || ss->where == WIO_LOCAL) G.currentScript = 0xFF;
	}

	runExitScript();
	killScriptsAndResources();
	clearDrawObjectQueue();

	for (int i = 1; i < NUM_ACTORS; i++) hideActor(&G.actors[i]);

	for (int i = 0; i < 16; i++) {
		G.roomPalette[i] = (uint8_t)i;
		G.shadowPalette[i] = (uint8_t)i;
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
		memset(&G.ri, 0, sizeof(G.ri));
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
