/* loomrt - objects: global state/owner/class tables, room objects, lookups.
 * Port of ScummVM engines/scumm/object.cpp (v3old / GF_OLD_BUNDLE paths). GPLv2+. */
#include "vm_internal.h"

#include <stdlib.h>
#include <string.h>

int getState(int obj) {
	if (obj < 0 || obj >= G.numGlobalObjects) { vm_fatal("getState: object %d out of range", obj); return 0; }
	return G.objState[obj];
}

void putState(int obj, int state) {
	if (obj < 0 || obj >= G.numGlobalObjects) { vm_fatal("putState: object %d out of range", obj); return; }
	if (state < 0 || state > 0xFF) { vm_fatal("putState: state %d out of range", state); return; }
	G.objState[obj] = (uint8_t)state;
}

int getOwner(int obj) {
	if (obj < 0 || obj >= G.numGlobalObjects) { vm_fatal("getOwner: object %d out of range", obj); return 0; }
	return G.objOwner[obj];
}

void putOwner(int obj, int owner) {
	if (obj < 0 || obj >= G.numGlobalObjects) { vm_fatal("putOwner: object %d out of range", obj); return; }
	if (owner < 0 || owner > 0xFF) { vm_fatal("putOwner: owner %d out of range", owner); return; }
	G.objOwner[obj] = (uint8_t)owner;
}

static int remap_class(int cls) {
	switch (cls) { /* GF_SMALL_HEADER */
	case kObjectClassUntouchable: return 24;
	case kObjectClassPlayer: return 23;
	case kObjectClassXFlip: return 19;
	case kObjectClassYFlip: return 18;
	default: return cls;
	}
}

int getClass(int obj, int cls) {
	if (obj < 0 || obj >= G.numGlobalObjects) { vm_fatal("getClass: object %d out of range", obj); return 0; }
	cls &= 0x7F;
	if (cls < 1 || cls > 32) { vm_fatal("getClass: class %d out of range", cls); return 0; }
	cls = remap_class(cls);
	return (G.classData[obj] & (1u << (cls - 1))) != 0;
}

void putClass(int obj, int cls, int set) {
	if (obj < 0 || obj >= G.numGlobalObjects) { vm_fatal("putClass: object %d out of range", obj); return; }
	cls &= 0x7F;
	if (cls < 1 || cls > 32) { vm_fatal("putClass: class %d out of range", cls); return; }
	cls = remap_class(cls);
	if (set)
		G.classData[obj] |= (1u << (cls - 1));
	else
		G.classData[obj] &= ~(1u << (cls - 1));
	if (obj >= 1 && obj < NUM_ACTORS) classChanged(&G.actors[obj], cls, set);
}

int whereIsObject(int object) {
	if (object >= G.numGlobalObjects || object < 1) return WIO_NOT_FOUND;
	if (G.objOwner[object] != OF_OWNER_ROOM) {
		for (int i = 0; i < NUM_INVENTORY; i++)
			if (G.inventory[i] == object) return WIO_INVENTORY;
		return WIO_NOT_FOUND;
	}
	for (int i = NUM_LOCAL_OBJECTS - 1; i > 0; i--)
		if (G.objs[i].objNr == object) return WIO_ROOM;
	return WIO_NOT_FOUND;
}

int getObjectIndex(int object) {
	if (object < 1) return -1;
	for (int i = NUM_LOCAL_OBJECTS - 1; i > 0; i--)
		if (G.objs[i].objNr == object) return i;
	return -1;
}

const uint8_t *getOBCDFromObject(int obj) {
	/* GF_SMALL_HEADER: only room objects (inventory is unused in Loom) */
	int idx = getObjectIndex(obj);
	if (idx < 0 || !G.ri.p) return NULL;
	return G.ri.p + G.objs[idx].obcd;
}

void getObjectXYPos(int object, int *x, int *y, int *dir) {
	int idx = getObjectIndex(object);
	if (idx < 0) { vm_fatal("getObjectXYPos: object %d not in room", object); *x = *y = 0; *dir = 0; return; }
	ObjectData *od = &G.objs[idx];
	*x = od->walkX;
	*y = od->walkY;
	*dir = oldDirToNewDir(od->actorDir & 3);
}

int getObjectOrActorXY(int object, int *x, int *y) {
	int dir;
	if (objIsActor(object)) {
		Actor *a = derefActorSafe(object, "getObjectOrActorXY");
		if (a && isInCurrentRoom(a)) {
			*x = a->x;
			*y = a->y;
			return 0;
		}
		return -1;
	}
	switch (whereIsObject(object)) {
	case WIO_NOT_FOUND: return -1;
	case WIO_INVENTORY:
		if (objIsActor(G.objOwner[object])) {
			Actor *a = derefActor(G.objOwner[object], "getObjectOrActorXY(2)");
			if (a && isInCurrentRoom(a)) {
				*x = a->x;
				*y = a->y;
				return 0;
			}
		}
		return -1;
	default: break;
	}
	getObjectXYPos(object, x, y, &dir);
	return 0;
}

int getObjectOrActorWidth(int object, int *width) {
	if (objIsActor(object)) {
		Actor *a = derefActorSafe(object, "getObjectOrActorWidth");
		if (a && isInCurrentRoom(a)) {
			*width = a->width;
			return 0;
		}
		return -1;
	}
	switch (whereIsObject(object)) {
	case WIO_NOT_FOUND: return -1;
	case WIO_INVENTORY:
		if (objIsActor(G.objOwner[object])) {
			Actor *a = derefActor(G.objOwner[object], "getObjectOrActorWidth(2)");
			if (a && isInCurrentRoom(a)) {
				*width = a->width;
				return 0;
			}
		}
		return -1;
	default: break;
	}
	int idx = getObjectIndex(object); /* getObjectWidth */
	*width = idx >= 0 ? G.objs[idx].width : 0;
	return 0;
}

int getDist(int x, int y, int x2, int y2) {
	int a = abs(y - y2);
	int b = abs(x - x2);
	return a > b ? a : b;
}

int getObjActToObjActDist(int a, int b) {
	int x, y, x2, y2;
	Actor *acta = NULL, *actb = NULL;
	if (objIsActor(a)) acta = derefActorSafe(a, "getObjActToObjActDist");
	if (objIsActor(b)) actb = derefActorSafe(b, "getObjActToObjActDist(2)");
	if (acta && actb && acta->room == actb->room && acta->room && !isInCurrentRoom(acta)) return 0;
	if (getObjectOrActorXY(a, &x, &y) == -1) return 0xFF;
	if (getObjectOrActorXY(b, &x2, &y2) == -1) return 0xFF;
	if (acta && !actb) {
		int box;
		adjustXYToBeInBox(acta, x2, y2, &x2, &y2, &box);
	}
	return getDist(x, y, x2, y2);
}

int findObject(int x, int y) {
	for (int i = 1; i < NUM_LOCAL_OBJECTS; i++) {
		if (G.objs[i].objNr < 1 || getClass(G.objs[i].objNr, kObjectClassUntouchable)) continue;
		int b = i;
		uint8_t a;
		do {
			a = (uint8_t)G.objs[b].parentState;
			b = G.objs[b].parent;
			if (b == 0) {
				if (G.objs[i].x <= x && G.objs[i].width + G.objs[i].x > x && G.objs[i].y <= y &&
				    G.objs[i].height + G.objs[i].y > y)
					return G.objs[i].objNr;
				break;
			}
		} while ((G.objs[b].state & 0xF) == a);
	}
	return 0;
}

int getObjX(int obj) {
	if (obj < 1) return 0;
	if (objIsActor(obj)) {
		Actor *a = derefActor(obj, "getObjX");
		return a ? a->x : 0;
	}
	if (whereIsObject(obj) == WIO_NOT_FOUND) return -1;
	int x, y;
	if (getObjectOrActorXY(obj, &x, &y) == -1) return -1;
	return x;
}

int getObjY(int obj) {
	if (obj < 1) return 0;
	if (objIsActor(obj)) {
		Actor *a = derefActor(obj, "getObjY");
		return a ? a->y : 0;
	}
	if (whereIsObject(obj) == WIO_NOT_FOUND) return -1;
	int x, y;
	if (getObjectOrActorXY(obj, &x, &y) == -1) return -1;
	return y;
}

void updateObjectStates(void) {
	for (int i = 1; i < NUM_LOCAL_OBJECTS; i++) {
		ObjectData *od = &G.objs[i];
		if (od->objNr > 0) od->state = getState(od->objNr);
	}
}

void clearRoomObjects(void) {
	for (int i = 0; i < NUM_LOCAL_OBJECTS; i++) G.objs[i].objNr = 0;
}

static int findLocalObjectSlot(void) {
	for (int i = 1; i < NUM_LOCAL_OBJECTS; i++)
		if (!G.objs[i].objNr) return i;
	return -1;
}

void resetRoomObjects(void) {
	const RoomInfo *ri = &G.ri;
	if (G.numObjectsInRoom == 0) return;
	if (G.numObjectsInRoom > NUM_LOCAL_OBJECTS) { vm_fatal("too many objects in room %d", G.roomResource); return; }
	for (int i = 0; i < G.numObjectsInRoom; i++) {
		int slot = findLocalObjectSlot();
		if (slot < 0) { vm_fatal("no free local object slot"); return; }
		ObjectData *od = &G.objs[slot];
		memset(od, 0, sizeof(*od));
		od->obim = ri->obim[i];
		od->obcd = ri->obcd[i];
		/* ScummEngine_v4::resetRoomObject with GF_OLD_BUNDLE: ptr = room + OBCD - 2 */
		const uint8_t *ptr = ri->p + od->obcd - 2;
		od->objNr = rd16(ptr + 6);
		od->x = ptr[9] * 8;
		od->y = (ptr[10] & 0x7F) * 8;
		od->parentState = (ptr[10] & 0x80) ? 1 : 0;
		od->width = ptr[11] * 8;
		od->parent = ptr[12];
		od->walkX = rd16(ptr + 13);
		od->walkY = rd16(ptr + 15);
		od->actorDir = ptr[17] & 7;
		od->height = ptr[17] & 0xF8;
		/* image presence: images own a strip table that matches their width */
		if (od->obim && od->obim + 4u <= ri->size && od->width) {
			const uint8_t *im = ri->p + od->obim;
			uint32_t first = rd16(im + 2);
			od->hasImage = (first == 2u + 2u * (uint32_t)(od->width / 8)) && rd16(im) > first;
		}
	}
}

void setObjectName(int obj) {
	if (objIsActor(obj)) { vm_fatal("can't set actor %d name with new-name-of", obj); return; }
	for (int i = 0; i < NUM_NEWNAMES; i++) {
		if (G.newNames[i] == obj) {
			free(G.newNameData[i]);
			G.newNameData[i] = NULL;
			G.newNames[i] = 0;
			break;
		}
	}
	for (int i = 0; i < NUM_NEWNAMES; i++) {
		if (G.newNames[i] == 0) {
			int len = resStrLen(G.scriptOrg + G.pc) + 1;
			G.newNameData[i] = malloc((size_t)len);
			memcpy(G.newNameData[i], G.scriptOrg + G.pc, (size_t)len);
			G.pc += len;
			G.newNames[i] = obj;
			runInventoryScript(0);
			return;
		}
	}
	vm_fatal("new name of %d overflows name table", obj);
}

const uint8_t *getObjOrActorName(int obj) {
	if (objIsActor(obj)) {
		Actor *a = derefActor(obj, "getObjOrActorName");
		return (a && a->hasName) ? a->name : NULL;
	}
	for (int i = 0; i < NUM_NEWNAMES; i++)
		if (G.newNames[i] == obj) return G.newNameData[i];
	const uint8_t *objptr = getOBCDFromObject(obj);
	if (!objptr) return NULL;
	return objptr + objptr[16];
}

void addObjectToDrawQue(int idx) {
	if (G.drawObjectQueNr >= (int)(sizeof(G.drawObjectQue) / sizeof(G.drawObjectQue[0]))) {
		vm_fatal("draw object queue overflow");
		return;
	}
	G.drawObjectQue[G.drawObjectQueNr++] = idx;
}

void clearDrawObjectQueue(void) { G.drawObjectQueNr = 0; }

void markObjectRectAsDirty(int obj) {
	(void)obj;
	G.bgNeedsRedraw = 1; /* the renderer redraws the whole room each frame */
}
