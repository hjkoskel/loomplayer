/* loom64: objects: global state/owner/class tables, room objects, lookups. Ported by hand from
 * loomrt src/object.c (ScummVM engines/scumm/object.cpp, v3old / GF_OLD_BUNDLE paths) to C89.
 * GPLv2+. */
#include <stdlib.h>
#include <stddef.h>
#include <string.h>

#include "arena.h"
#include "engine.h"
#include "fatal.h"

#define OBJ_OK(obj) ((obj) < G.numGlobalObjects)

/* (one byte per object, as the original keeps them: the owner in the low nibble, the state in the
 * high one; Loom's states are 0 and 1) */
u8 getState(u16 obj) {
	if (!OBJ_OK(obj)) { vm_fatal(F_OBJECT); return 0; }
	return G.objOwnerState[obj] >> 4;
}

void putState(u16 obj, u8 state) {
	if (!OBJ_OK(obj) || state > 15) { vm_fatal(F_OBJECT); return; }
	G.objOwnerState[obj] = (G.objOwnerState[obj] & 0x0F) | state << 4;
}

u8 getOwner(u16 obj) {
	if (!OBJ_OK(obj)) { vm_fatal(F_OBJECT); return 0; }
	return G.objOwnerState[obj] & 0x0F;
}

void putOwner(u16 obj, u8 owner) {
	if (!OBJ_OK(obj) || owner > 15) { vm_fatal(F_OBJECT); return; }
	G.objOwnerState[obj] = (G.objOwnerState[obj] & 0xF0) | owner;
}

static u8 remap_class(u8 cls) {
	switch (cls) { /* GF_SMALL_HEADER */
	case kObjectClassUntouchable: return 24;
	case kObjectClassPlayer: return 23;
	case kObjectClassXFlip: return 19;
	case kObjectClassYFlip: return 18;
	default: return cls;
	}
}

static const u8 bit[8] = { 1, 2, 4, 8, 16, 32, 64, 128 };

/* where class cls (1-32, remapped) of obj is kept: *p's bit *b; 0 if loom64 keeps no such bit */
static u8 class_bit(u16 obj, u8 cls, u8 **p, u8 *b) {
	if (cls <= 4 || cls == 8) {
		*p = &G.classData[obj];
		*b = cls - 1;
	} else if (cls == 24) {
		*p = &G.classData[obj];
		*b = 4;
	} else if (cls >= 17 && cls <= 23 && obj < NUM_ACTORS) {
		*p = &G.actorClass[obj];
		*b = cls - 17;
	} else {
		return 0;
	}
	return 1;
}

u8 getClass(u16 obj, u8 cls) {
	u8 *p, b;
	if (!OBJ_OK(obj)) { vm_fatal(F_OBJECT); return 0; }
	cls &= 0x7F;
	if (cls < 1 || cls > 32) { vm_fatal(F_OBJECT); return 0; }
	if (!class_bit(obj, remap_class(cls), &p, &b)) return 0; /* (never set: putClass) */
	return (*p & bit[b]) != 0;
}

void putClass(u16 obj, u8 cls, u8 set) {
	u8 *p, b;
	if (!OBJ_OK(obj)) { vm_fatal(F_OBJECT); return; }
	cls &= 0x7F;
	if (cls < 1 || cls > 32) { vm_fatal(F_OBJECT); return; }
	cls = remap_class(cls);
	if (!class_bit(obj, cls, &p, &b)) { vm_fatal(F_OBJECT); return; } /* (loomrt: 32 bits; engine.h) */
	if (set)
		*p |= bit[b];
	else
		*p &= ~bit[b];
	if (obj >= 1 && obj < NUM_ACTORS) classChanged(&G.actors[obj], cls, set);
}

u32 getClassData(u16 obj) {
	u8 c = G.classData[obj];
	u32 r = (c & 0x8F) | (u32)(c & 0x10) << 19; /* classes 1-4, 8; 24 */
	if (obj < NUM_ACTORS) r |= (u32)G.actorClass[obj] << 16;
	return r;
}

void clearClassData(u16 obj) {
	G.classData[obj] = 0;
	if (obj < NUM_ACTORS) G.actorClass[obj] = 0;
}

u8 whereIsObject(u16 object) {
	u8 i;
	const ObjectData *od;
	if (object >= G.numGlobalObjects || object < 1) return WIO_NOT_FOUND;
	if ((G.objOwnerState[object] & 0x0F) != OF_OWNER_ROOM) return WIO_NOT_FOUND; /* (Loom has no inventory) */
	for (i = NUM_LOCAL_OBJECTS - 1, od = &G.objs[NUM_LOCAL_OBJECTS - 1]; i > 0; i--, od--) /* (stepped: no multiply) */
		if (od->objNr == object) return WIO_ROOM;
	return WIO_NOT_FOUND;
}

#ifdef __CC65__
/* (on the C64 in assembly: the C below's; the object at ptr1, the number sought at ptr2, i in tmp1) */
#pragma optimize(push, off)
int getObjectIndex(u16 object) {
	(void)object;
	__asm__("ldy #0");
	__asm__("lda (c_sp),y");
	__asm__("sta ptr2");
	__asm__("iny");
	__asm__("lda (c_sp),y");
	__asm__("sta ptr2+1");
	__asm__("ora ptr2");
	__asm__("beq %g", gi_none); /* (object < 1) */
	__asm__("lda #<(%v+%w)", G, (unsigned)(offsetof(Engine, objs) + (NUM_LOCAL_OBJECTS - 1) * sizeof(ObjectData)));
	__asm__("sta ptr1");
	__asm__("lda #>(%v+%w)", G, (unsigned)(offsetof(Engine, objs) + (NUM_LOCAL_OBJECTS - 1) * sizeof(ObjectData)));
	__asm__("sta ptr1+1");
	__asm__("lda #%b", (u8)(NUM_LOCAL_OBJECTS - 1));
	__asm__("sta tmp1");
gi_obj:
	__asm__("ldy #%b", (u8)offsetof(ObjectData, objNr));
	__asm__("lda (ptr1),y");
	__asm__("cmp ptr2");
	__asm__("bne %g", gi_next);
	__asm__("iny");
	__asm__("lda (ptr1),y");
	__asm__("cmp ptr2+1");
	__asm__("bne %g", gi_next);
	__asm__("lda tmp1");
	__asm__("ldx #0");
	__asm__("jmp %g", gi_done);
gi_next:
	__asm__("sec");
	__asm__("lda ptr1");
	__asm__("sbc #%b", (u8)sizeof(ObjectData));
	__asm__("sta ptr1");
	__asm__("bcs %g", gi_nc);
	__asm__("dec ptr1+1");
gi_nc:
	__asm__("dec tmp1");
	__asm__("bne %g", gi_obj);
gi_none:
	__asm__("lda #$FF"); /* (-1) */
	__asm__("tax");
gi_done:
	return __AX__;
}
#pragma optimize(pop)
#else
int getObjectIndex(u16 object) {
	u8 i;
	const ObjectData *od;
	if (object < 1) return -1;
	for (i = NUM_LOCAL_OBJECTS - 1, od = &G.objs[NUM_LOCAL_OBJECTS - 1]; i > 0; i--, od--) /* (stepped: no multiply) */
		if (od->objNr == object) return i;
	return -1;
}
#endif

const u8 *getOBCDFromObject(u16 obj) {
	/* GF_SMALL_HEADER: only room objects (inventory is unused in Loom) */
	int idx = getObjectIndex(obj);
	if (idx < 0 || !G.ri.p) return 0;
	return G.ri.p + G.objs[idx].obcd;
}

void getObjectXYPos(u16 object, int *x, int *y, int *dir) {
	int idx = getObjectIndex(object);
	ObjectData *od;
	if (idx < 0) { vm_fatal(F_OBJECT); *x = *y = 0; *dir = 0; return; }
	od = &G.objs[idx];
	*x = od->walkX;
	*y = od->walkY;
	*dir = oldDirToNewDir(od->actorDir & 3);
}

/* an actor's position, if the actor is in the current room */
static int actor_xy(u16 n, int *x, int *y) {
	Actor *a = derefActorSafe(n);
	if (a && isInCurrentRoom(a)) {
		*x = a->x;
		*y = a->y;
		return 0;
	}
	return -1;
}

int getObjectOrActorXY(u16 object, int *x, int *y) {
	int dir;
	if (objIsActor(object)) return actor_xy(object, x, y);
	switch (whereIsObject(object)) {
	case WIO_NOT_FOUND: return -1;
	case WIO_INVENTORY:
		if (objIsActor(G.objOwnerState[object] & 0x0F)) return actor_xy(G.objOwnerState[object] & 0x0F, x, y);
		return -1;
	default: break;
	}
	getObjectXYPos(object, x, y, &dir);
	return 0;
}

int getObjectOrActorWidth(u16 object, int *width) {
	Actor *a;
	int idx;
	if (objIsActor(object)) {
		a = derefActorSafe(object);
		if (a && isInCurrentRoom(a)) {
			*width = a->width;
			return 0;
		}
		return -1;
	}
	switch (whereIsObject(object)) {
	case WIO_NOT_FOUND: return -1;
	case WIO_INVENTORY:
		if (objIsActor(G.objOwnerState[object] & 0x0F)) {
			a = derefActor(G.objOwnerState[object] & 0x0F);
			if (a && isInCurrentRoom(a)) {
				*width = a->width;
				return 0;
			}
		}
		return -1;
	default: break;
	}
	idx = getObjectIndex(object); /* getObjectWidth */
	*width = 0;
	if (idx >= 0) *width = G.objs[idx].width;
	return 0;
}

int getDist(int x, int y, int x2, int y2) {
	int a = y > y2 ? y - y2 : y2 - y;
	int b = x > x2 ? x - x2 : x2 - x;
	return a > b ? a : b;
}

int getObjActToObjActDist(u16 a, u16 b) {
	int x, y, x2, y2;
	u8 box;
	Actor *acta = 0, *actb = 0;
	if (objIsActor(a)) acta = derefActorSafe(a);
	if (objIsActor(b)) actb = derefActorSafe(b);
	if (acta && actb && acta->room == actb->room && acta->room && !isInCurrentRoom(acta)) return 0;
	if (getObjectOrActorXY(a, &x, &y) == -1) return 0xFF;
	if (getObjectOrActorXY(b, &x2, &y2) == -1) return 0xFF;
	if (acta && !actb) adjustXYToBeInBox(acta, x2, y2, &x2, &y2, &box);
	return getDist(x, y, x2, y2);
}

#ifdef __CC65__
/* G.objs[b] without cc65's multiply: 22 * b as shifts (b a u8) */
typedef char objdata_22[sizeof(ObjectData) == 22 ? 1 : -1];
#define FO_OBJ(b) ((ObjectData *)((u8 *)G.objs + (((u16)(b) << 4) + ((u16)(b) << 2) + ((u16)(b) << 1))))
#else
#define FO_OBJ(b) (&G.objs[b])
#endif
u16 findObject(int x, int y) {
	u8 i, b, a;
	ObjectData *o;
	for (i = 1, o = &G.objs[1]; i < NUM_LOCAL_OBJECTS; i++, o++) { /* (stepped: no multiply) */
		/* (getClass(o->objNr, kObjectClassUntouchable) inline: remap_class makes it 24, class_bit keeps that in
		 * classData's bit 4; an object out of range is fatal and then not untouchable, as there) */
		if (o->objNr < 1) continue;
		if (!OBJ_OK(o->objNr)) vm_fatal(F_OBJECT);
#ifndef __CC65__
		else if (((G.classData[o->objNr] & 0x10) != 0) != getClass(o->objNr, kObjectClassUntouchable)) abort();
#endif
		else if (G.classData[o->objNr] & 0x10) continue;
		b = i;
		do {
			a = FO_OBJ(b)->parentState;
			b = FO_OBJ(b)->parent;
			if (b == 0) {
				if (o->x <= x && o->width + o->x > x && o->y <= y && o->height + o->y > y) return o->objNr;
				break;
			}
		} while ((FO_OBJ(b)->state & 0xF) == a);
	}
	return 0;
}

int getObjX(u16 obj) {
	int x, y;
	Actor *a;
	if (obj < 1) return 0;
	if (objIsActor(obj)) {
		a = derefActor(obj);
		return a ? a->x : 0;
	}
	if (whereIsObject(obj) == WIO_NOT_FOUND) return -1;
	if (getObjectOrActorXY(obj, &x, &y) == -1) return -1;
	return x;
}

int getObjY(u16 obj) {
	int x, y;
	Actor *a;
	if (obj < 1) return 0;
	if (objIsActor(obj)) {
		a = derefActor(obj);
		return a ? a->y : 0;
	}
	if (whereIsObject(obj) == WIO_NOT_FOUND) return -1;
	if (getObjectOrActorXY(obj, &x, &y) == -1) return -1;
	return y;
}

#ifdef __CC65__
/* (on the C64 in assembly: the C below's; the object at ptr1, its number at ptr2, then its owner and
 * state's byte) */
#pragma optimize(push, off)
void updateObjectStates(void) {
	static u8 i;
	static ObjectData *od;
	od = &G.objs[1];
	i = NUM_LOCAL_OBJECTS - 1;
uo_obj:
	__asm__("lda %v", od);
	__asm__("sta ptr1");
	__asm__("lda %v+1", od);
	__asm__("sta ptr1+1");
	__asm__("ldy #%b", (u8)offsetof(ObjectData, objNr));
	__asm__("lda (ptr1),y");
	__asm__("sta ptr2");
	__asm__("iny");
	__asm__("lda (ptr1),y");
	__asm__("sta ptr2+1");
	__asm__("ora ptr2");
	__asm__("beq %g", uo_next);
	__asm__("lda ptr2"); /* (OBJ_OK: under G.numGlobalObjects) */
	__asm__("cmp %v+%w", G, (unsigned)offsetof(Engine, numGlobalObjects));
	__asm__("lda ptr2+1");
	__asm__("sbc %v+%w+1", G, (unsigned)offsetof(Engine, numGlobalObjects));
	__asm__("bcs %g", uo_bad);
	__asm__("clc");
	__asm__("lda ptr2");
	__asm__("adc #<(%v+%w)", G, (unsigned)offsetof(Engine, objOwnerState));
	__asm__("sta ptr2");
	__asm__("lda ptr2+1");
	__asm__("adc #>(%v+%w)", G, (unsigned)offsetof(Engine, objOwnerState));
	__asm__("sta ptr2+1");
	__asm__("ldy #0");
	__asm__("lda (ptr2),y");
	__asm__("lsr a");
	__asm__("lsr a");
	__asm__("lsr a");
	__asm__("lsr a");
	__asm__("ldy #%b", (u8)offsetof(ObjectData, state));
	__asm__("sta (ptr1),y");
uo_next:
	__asm__("clc");
	__asm__("lda %v", od);
	__asm__("adc #%b", (u8)sizeof(ObjectData));
	__asm__("sta %v", od);
	__asm__("bcc %g", uo_nc);
	__asm__("inc %v+1", od);
uo_nc:
	__asm__("dec %v", i);
	__asm__("bne %g", uo_obj);
	return;
uo_bad:
	vm_fatal(F_OBJECT);
	od->state = 0;
	goto uo_next;
}
#pragma optimize(pop)
#else
void updateObjectStates(void) {
	static u8 i; /* (statics: cc65 reaches them without its stack helpers) */
	static ObjectData *od;
	for (i = 1, od = &G.objs[1]; i < NUM_LOCAL_OBJECTS; i++, od++) /* (stepped: no multiply) */
		if (od->objNr > 0) { /* (getState, here: no call for each object) */
			if (!OBJ_OK(od->objNr)) {
				vm_fatal(F_OBJECT);
				od->state = 0;
			} else {
				od->state = G.objOwnerState[od->objNr] >> 4;
			}
		}
}
#endif

void clearRoomObjects(void) {
	u8 i;
	for (i = 0; i < NUM_LOCAL_OBJECTS; i++) G.objs[i].objNr = 0;
}

static int findLocalObjectSlot(void) {
	u8 i;
	for (i = 1; i < NUM_LOCAL_OBJECTS; i++)
		if (!G.objs[i].objNr) return i;
	return -1;
}

void resetRoomObjects(void) {
	const RoomInfo *ri = &G.ri;
	const u8 *tab, *ptr;
	ObjectData *od;
	u8 i;
	int slot;
	if (G.numObjectsInRoom == 0) return;
	if (G.numObjectsInRoom >= NUM_LOCAL_OBJECTS) { vm_fatal(F_OBJECT); return; }
	tab = ri->p + ri->objTable;
	for (i = 0; i < G.numObjectsInRoom; i++) {
		slot = findLocalObjectSlot();
		if (slot < 0) { vm_fatal(F_OBJECT); return; }
		od = &G.objs[slot];
		memset(od, 0, sizeof(*od));
		od->obim = RD16(tab + 2 * i);
		od->obcd = RD16(tab + 2 * ri->numObjects + 2 * i);
		/* ScummEngine_v4::resetRoomObject with GF_OLD_BUNDLE: ptr = room + OBCD - 2 */
		ptr = ri->p + od->obcd - 2;
		od->objNr = RD16(ptr + 6);
		od->x = ptr[9] * 8;
		od->y = (ptr[10] & 0x7F) * 8;
		od->parentState = (ptr[10] & 0x80) != 0;
		od->width = ptr[11] * 8;
		od->parent = ptr[12];
		od->walkX = (int)RD16(ptr + 13);
		od->walkY = (int)RD16(ptr + 15);
		od->actorDir = ptr[17] & 7;
		od->height = ptr[17] & 0xF8;
		/* loom64's room logic has no images: a non-zero OBIM offset says the object had one
		 * (l64export), and loomrt's further check (a strip table that matches the width) holds
		 * for every image Loom has */
	}
}

void setObjectName(u16 obj) {
	u8 i;
	int len;
	u8 *p;
	if (objIsActor(obj)) { vm_fatal(F_OBJECT); return; }
	for (i = 0; i < NUM_NEWNAMES; i++) {
		if (G.newNames[i] == obj) {
			arena_free(AR_NAME + i);
			G.newNames[i] = 0;
			break;
		}
	}
	for (i = 0; i < NUM_NEWNAMES; i++) {
		if (G.newNames[i] == 0) {
			len = resStrLen(G.scriptOrg + G.pc) + 1;
			p = arena_alloc(AR_NAME + i, len);
			if (!p) return;
			memcpy(p, G.scriptOrg + G.pc, len);
			G.pc += len;
			G.newNames[i] = obj;
			runInventoryScript(0);
			return;
		}
	}
	vm_fatal(F_OBJECT);
}

/* vm.c killScriptsAndResources: a new name goes */
void newname_drop(u8 i) {
	G.newNames[i] = 0;
	arena_free(AR_NAME + i);
}

const u8 *getObjOrActorName(u16 obj) {
	u8 i;
	const u8 *objptr;
	Actor *a;
	if (objIsActor(obj)) {
		a = derefActor(obj);
		return (a && a->hasName) ? a->name : 0;
	}
	for (i = 0; i < NUM_NEWNAMES; i++)
		if (G.newNames[i] == obj) return arena_ptr(AR_NAME + i);
	objptr = getOBCDFromObject(obj);
	if (!objptr) return 0;
	return objptr + objptr[16];
}

void addObjectToDrawQue(u8 idx) {
	if (G.drawObjectQueNr >= DRAW_QUEUE && render_deferN) render_settle(1); /* (full: the earlier ticks' entries drawn) */
	if (G.drawObjectQueNr >= DRAW_QUEUE) { vm_fatal(F_OBJECT); return; }
	G.drawObjectQue[G.drawObjectQueNr++] = idx;
}

/* (each caller redraws the room after it, all of it: a redraw that waits is under that one) */
void clearDrawObjectQueue(void) { G.drawObjectQueNr = 0, render_deferN = 0, render_pend = 0; }

void markObjectRectAsDirty(u16 obj) {
	(void)obj;
	G.bgNeedsRedraw = 1;
}
