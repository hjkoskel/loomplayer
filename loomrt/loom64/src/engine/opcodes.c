/* loom64: opcode handlers. Ported by hand from loomrt src/opcodes.c (ScummVM
 * engines/scumm/script_v5.cpp with the v4 and v3 overrides, v3old / GF_SMALL_HEADER / GF_OLD_BUNDLE
 * paths) to C89. loomrt's "LOOM FIX" ScummVM fixes are kept; copy protection is skipped. Script
 * values are 32 bits (vint), as in loomrt. Saving is the platform's (P8): its
 * opcodes read their operands and keep the logic's state. GPLv2+. */
#include <string.h>

#include "arena.h"
#include "charset.h"
#include "engine.h"
#include "fatal.h"
#include "hooks.h"

#define PARAM_1 0x80
#define PARAM_2 0x40
#define PARAM_3 0x20

static vint data[NUM_SCRIPT_LOCAL]; /* parameter lists (loomrt: on the stack; none nest) */

static u8 currentScriptSlotIs(u16 n) {
	return G.currentScript != 0xFF && CUR_SLOT->number == n;
}

/* ---- operand helpers (ScummEngine_v5) ---- */

static vint getVar(void) { return vm_read_var(fetchScriptWord()); }

static vint getVarOrDirectByte(u8 mask) {
	if (G.opcode & mask) return getVar();
	return fetchScriptByte();
}

static vint getVarOrDirectWord(u8 mask) {
	if (G.opcode & mask) return getVar();
	return fetchScriptWordSigned();
}

/* most operands are object and actor numbers, coordinates, bytes: 16 bits, as cc65's int (a variable
 * holding more than that would be a bug in loomrt too); values scripts compute with stay vint */
static int getVar16(void) { return (int)vm_read_var(fetchScriptWord()); }

static int BYTE(u8 mask) {
	if (G.opcode & mask) return getVar16();
	return fetchScriptByte();
}

static int WORD(u8 mask) {
	if (G.opcode & mask) return getVar16();
	return fetchScriptWordSigned();
}

static void getResultPos(void) {
	u16 a;
	G.resultVarNumber = fetchScriptWord();
	if (G.resultVarNumber & 0x2000) {
		a = fetchScriptWord();
		if (a & 0x2000)
			G.resultVarNumber += (u16)vm_read_var(a & ~0x2000);
		else
			G.resultVarNumber += a & 0xFFF;
		G.resultVarNumber &= ~0x2000;
	}
}

#ifdef __CC65__
void setResult(vint value); /* src/engine/vars.s: a plain variable's and a local's case, the others vm_write_var */
#else
static void setResult(vint value) { vm_write_var(G.resultVarNumber, value); }
#endif

static void jumpRelative(u8 cond) {
	int offset = fetchScriptWordSigned();
	if (!cond) G.pc += offset;
}

static u8 getWordVararg(vint *ptr) {
	u8 i;
	vint v;
	memset(ptr, 0, NUM_SCRIPT_LOCAL * sizeof(vint));
	i = 0;
	while ((G.opcode = fetchScriptByte()) != 0xFF && !G.fatal) {
		v = getVarOrDirectWord(PARAM_1);
		if (i < NUM_SCRIPT_LOCAL) ptr[i++] = v;
	}
	return i;
}

static void breakHere(void) {
	updateScriptPtr();
	G.currentScript = 0xFF;
}

static void push(vint a) {
	if (G.stackPos >= VM_STACK) { vm_fatal(F_STACK); return; }
	G.vmStack[G.stackPos++] = a;
}

static vint pop(void) {
	if (G.stackPos < 1) { vm_fatal(F_STACK); return 0; }
	return G.vmStack[--G.stackPos];
}

static u16 getRandomNr(u16 max) {
	u16 v = rng_next(max);
	hook_random(max, v);
	return v;
}

/* ---- opcode bodies ---- */

static void o_stopObjectCode(void) { stopObjectCode(); }

static void o_breakHere(void) { breakHere(); }

static void o_putActor(void) {
	int act = BYTE(PARAM_1);
	int x = WORD(PARAM_2);
	int y = WORD(PARAM_3);
	Actor *a = derefActor(act);
	if (a) putActor(a, x, y, a->room);
}

static void o_getActorRoom(void) {
	int act;
	getResultPos();
	act = BYTE(PARAM_1);
	if (!isValidActor(act)) { setResult(0); return; }
	setResult(G.actors[act].room);
}

static void o_drawObject(void) {
	u8 state = 1;
	int obj = WORD(PARAM_1);
	int xpos = WORD(PARAM_2); /* GF_SMALL_HEADER: always W W W */
	int ypos = WORD(PARAM_3);
	int idx, x, y, w, h;
	ObjectData *od;

	/* LOOM FIX (kEnhMinorBugFixes): room 32 ENCD, object 540/541 */
	if (G.roomResource == 32 && currentScriptSlotIs(SCRIPT_ENCD) && obj == 540 && state == 1 && xpos == 255 &&
	    ypos == 255) {
		if (getState(541) == 1) {
			putState(obj, state);
			obj = 541;
			state = 0;
		}
	}

	idx = getObjectIndex(obj);
	if (idx == -1) return;
	od = &G.objs[idx];
	if (xpos != 0xFF) {
		/* (what waits to be drawn, drawn with the object where it is: render.c) */
		if ((render_pend || render_deferN) && (od->x != xpos * 8 || od->y != ypos * 8)) render_settle(1);
		od->walkX += (xpos * 8) - od->x;
		od->x = xpos * 8;
		od->walkY += (ypos * 8) - od->y;
		od->y = ypos * 8;
	}
	addObjectToDrawQue((u8)idx);

	x = od->x, y = od->y, w = od->width, h = od->height;
	/* (the objects NUM_LOCAL_OBJECTS - 1 down to 1, a pointer stepped: no multiply for each) */
	od = &G.objs[NUM_LOCAL_OBJECTS - 1];
	do {
		if (od->objNr && od->x == x && od->y == y && od->width == w && od->height == h) putState(od->objNr, 0);
	} while (--od != &G.objs[0]);
	putState(obj, state);
}

static void o_getActorElevation(void) {
	Actor *a;
	getResultPos();
	a = derefActor(BYTE(PARAM_1));
	setResult(a ? a->elevation : 0);
}

static void o_setState(void) {
	int obj = WORD(PARAM_1);
	int state = BYTE(PARAM_2);
	putState(obj, (u8)state);
	markObjectRectAsDirty(obj);
	if (G.bgNeedsRedraw) clearDrawObjectQueue();
}

static void o_faceActor(void) {
	int act = BYTE(PARAM_1);
	int obj = WORD(PARAM_2);
	Actor *a = derefActorSafe(act);
	if (a) faceToObject(a, obj);
}

static void o_startScript(void) {
	u8 op = G.opcode;
	int script = BYTE(PARAM_1);
	getWordVararg(data);
	/* decision 2: copy protection is always skipped (ScummVM !_copyProtection path) */
	if (G.currentRoom == 69 && script == 201) script = 205;
	runScript(script, (op & 0x20) != 0, (op & 0x40) != 0, data);
}

static void o_resourceRoutines(void) {
	u8 op;
	G.opcode = fetchScriptByte();
	if (G.opcode != 17) getVarOrDirectByte(PARAM_1);
	op = G.opcode & 0x3F;
	switch (op) {
	case 1: case 2: case 3: case 4:     /* load: the resource manager loads when used */
	case 5: case 6: case 7: case 8:     /* nuke */
	case 9: case 10: case 11: case 12:  /* lock */
	case 13: case 14: case 15: case 16: /* unlock */
	case 17:                            /* clear heap */
	case 18: case 19:                   /* load charset: only charset 0 exists in this release */
		break;
	case 20:
		getVarOrDirectWord(PARAM_2);
		vm_fatal(F_OPCODE); /* loadFlObject is not used by Loom */
		break;
	default:
		vm_fatal(F_OPCODE);
	}
}

static void o_walkActorToActor(void) {
	int nr = BYTE(PARAM_1);
	int nr2 = BYTE(PARAM_2);
	u8 dist = fetchScriptByte();
	if (!isValidActor(nr) || !isInCurrentRoom(&G.actors[nr])) return;
	if (!isValidActor(nr2) || !isInCurrentRoom(&G.actors[nr2])) return;
	walkActorToActor(nr, nr2, dist);
}

static void o_putActorAtObject(void) {
	int x, y, dir, obj;
	Actor *a = derefActor(BYTE(PARAM_1));
	obj = WORD(PARAM_2);
	if (whereIsObject(obj) != WIO_NOT_FOUND) {
		getObjectXYPos(obj, &x, &y, &dir);
	} else {
		x = 240;
		y = 120;
	}
	if (a) putActor(a, x, y, a->room);
}

static void o_ifState(void) {
	int a = WORD(PARAM_1);
	int b = BYTE(PARAM_2);
	jumpRelative(getState(a) == b);
}

static void o_ifNotState(void) {
	int a = WORD(PARAM_1);
	int b = BYTE(PARAM_2);
	jumpRelative(getState(a) != b);
}

static void o_getObjectOwner(void) {
	getResultPos();
	setResult(getOwner(WORD(PARAM_1)));
}

static void o_animateActor(void) {
	int act = BYTE(PARAM_1);
	int anim = BYTE(PARAM_2);
	if (!isValidActor(act)) return;
	animateActor(&G.actors[act], (u8)anim);
}

static void o_panCameraTo(void) { panCameraTo(WORD(PARAM_1), 0); }

static void o_actorOps(void) {
	static const u8 convertTable[20] = { 1, 0, 0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 20 };
	int act = BYTE(PARAM_1), i, j, len;
	u8 sub;
	Actor *a = derefActor(act);
	if (!a) return;
	while ((G.opcode = fetchScriptByte()) != 0xFF && !G.fatal) {
		sub = G.opcode & 0x1F;
		if (sub < 1 || sub > 20) { vm_fatal(F_OPCODE); return; }
		G.opcode = (G.opcode & 0xE0) | convertTable[sub - 1];
		switch (G.opcode & 0x1F) {
		case 0: getVarOrDirectByte(PARAM_1); break;
		case 1: setActorCostume(a, (u8)BYTE(PARAM_1)); break;
		case 2:
			i = BYTE(PARAM_1);
			j = BYTE(PARAM_2);
			setActorWalkSpeed(a, i, j);
			break;
		case 3: a->sound[0] = (u8)BYTE(PARAM_1); break;
		case 4: a->walkFrame = (u8)BYTE(PARAM_1); break;
		case 5:
			a->talkStartFrame = (u8)BYTE(PARAM_1);
			a->talkStopFrame = (u8)BYTE(PARAM_2);
			break;
		case 6: a->standFrame = (u8)BYTE(PARAM_1); break;
		case 7:
			getVarOrDirectByte(PARAM_1);
			getVarOrDirectByte(PARAM_2);
			getVarOrDirectByte(PARAM_3);
			break;
		case 8: initActor(a, 0); break;
		case 9: setElevation(a, WORD(PARAM_1)); break;
		case 10:
			a->initFrame = 1;
			a->walkFrame = 2;
			a->standFrame = 3;
			a->talkStartFrame = 4;
			a->talkStopFrame = 5;
			break;
		case 11:
			i = BYTE(PARAM_1);
			j = BYTE(PARAM_2);
			if (i < 0 || i > 31) { vm_fatal(F_OPCODE); return; }
			setActorPalette(a, (u8)i, (u8)j);
			break;
		case 12: a->talkColor = (u8)BYTE(PARAM_1); break;
		case 13:
			/* SO_ACTOR_NAME: the string follows in the script */
			len = resStrLen(G.scriptOrg + G.pc) + 1;
			if (len > (int)sizeof(a->name)) { vm_fatal(F_ACTOR); return; }
			memcpy(a->name, G.scriptOrg + G.pc, len);
			a->hasName = 1;
			G.pc += resStrLen(G.scriptOrg + G.pc) + 1;
			break;
		case 14: a->initFrame = (u8)BYTE(PARAM_1); break;
		case 16: a->width = BYTE(PARAM_1); break;
		case 17:
			i = BYTE(PARAM_1);
			j = BYTE(PARAM_2);
			a->scalex = (u8)i;
			a->scaley = (u8)j;
			break;
		case 18: a->forceClip = 0; break;
		case 19: a->forceClip = (u8)BYTE(PARAM_1); break;
		case 20: case 21:
			a->ignoreBoxes = !(G.opcode & 1);
			a->forceClip = 0;
			if (isInCurrentRoom(a)) putActorHere(a);
			break;
		default:
			vm_fatal(F_OPCODE);
		}
	}
	workaroundLoomHetchelDoubleHead(a, act);
}

static void o_actorFromPos(void) {
	int x, y;
	getResultPos();
	x = WORD(PARAM_1);
	y = WORD(PARAM_2);
	setResult(getActorFromPos(x, y));
}

static void o_getRandomNr(void) {
	int max;
	getResultPos();
	max = BYTE(PARAM_1);
	setResult(getRandomNr(max));
}

static void o_and(void) { vint a; getResultPos(); a = getVarOrDirectWord(PARAM_1); setResult(vm_read_var(G.resultVarNumber) & a); }
static void o_or(void) { vint a; getResultPos(); a = getVarOrDirectWord(PARAM_1); setResult(vm_read_var(G.resultVarNumber) | a); }
static void o_add(void) { vint a; getResultPos(); a = getVarOrDirectWord(PARAM_1); setResult(vm_read_var(G.resultVarNumber) + a); }
static void o_subtract(void) { vint a; getResultPos(); a = getVarOrDirectWord(PARAM_1); setResult(vm_read_var(G.resultVarNumber) - a); }
static void o_multiply(void) { vint a; getResultPos(); a = getVarOrDirectWord(PARAM_1); setResult(vm_read_var(G.resultVarNumber) * a); }
static void o_divide(void) {
	vint a;
	getResultPos();
	a = getVarOrDirectWord(PARAM_1);
	if (a == 0) { vm_fatal(F_DIVIDE); return; }
	setResult(vm_read_var(G.resultVarNumber) / a);
}
static void o_increment(void) { getResultPos(); setResult(vm_read_var(G.resultVarNumber) + 1); }
static void o_decrement(void) { getResultPos(); setResult(vm_read_var(G.resultVarNumber) - 1); }
static void o_move(void) { getResultPos(); setResult(getVarOrDirectWord(PARAM_1)); }

static void o_jumpRelative(void) { jumpRelative(0); }

static void o_doSentence(void) {
	int verb = BYTE(PARAM_1), a, b;
	if (verb == 0xFE) {
		G.sentenceNum = 0;
		stopScript((u16)VAR(VAR_SENTENCE_SCRIPT));
		G.leftBtnPressed = G.rightBtnPressed = 0; /* clearClickedStatus */
		G.mouseAndKeyboardStat = 0;
		return;
	}
	a = WORD(PARAM_2);
	b = WORD(PARAM_3);
	doSentence((u8)verb, a, b);
}

static void o_startSound(void) {
	int sound = BYTE(PARAM_1);
	VAR(VAR_MUSIC_TIMER) = 0;
	sound_start((u8)sound);
}

static void o_startMusic(void) { sound_start((u8)BYTE(PARAM_1)); }
static void o_stopMusic(void) { sound_stop_all(); }
static void o_stopSound(void) { sound_stop((u8)BYTE(PARAM_1)); }

static void o_isSoundRunning(void) {
	int snd;
	getResultPos();
	snd = BYTE(PARAM_1);
	if (snd) snd = sound_is_running((u8)snd);
	setResult(snd);
}

static void o_ifClassOfIs(void) {
	u8 cond = 1, b;
	int obj = WORD(PARAM_1), cls;
	while ((G.opcode = fetchScriptByte()) != 0xFF && !G.fatal) {
		cls = WORD(PARAM_1);
		b = getClass(obj, (u8)cls);
		if (((cls & 0x80) && !b) || (!(cls & 0x80) && b)) cond = 0;
	}
	jumpRelative(cond);
}

static void o_walkActorTo(void) {
	Actor *a = derefActor(BYTE(PARAM_1));
	int x = WORD(PARAM_2);
	int y = WORD(PARAM_3);
	if (a) startWalkActor(a, x, y, -1);
}

static void o_isActorInBox(void) {
	int act = BYTE(PARAM_1);
	int box = BYTE(PARAM_2);
	Actor *a = derefActor(act);
	jumpRelative(a ? checkXYInBoxBounds((u8)box, a->x, a->y) : 0);
}

static void o_getActorY(void) {
	getResultPos();
	setResult(getObjY(WORD(PARAM_1)));
}

static void o_getActorX(void) {
	getResultPos();
	setResult(getObjX(WORD(PARAM_1)));
}

static void o_loadRoomWithEgo(void) {
	int x2, y2, dir, oldDir, x, y;
	int obj = WORD(PARAM_1);
	int room = BYTE(PARAM_2);
	Actor *a = derefActor((int)VAR(VAR_EGO));
	if (!a) return;
	putActor(a, a->x, a->y, (u8)room);
	oldDir = a->facing;
	G.egoPositioned = 0;
	x = fetchScriptWordSigned();
	y = fetchScriptWordSigned();

	VAR(VAR_WALKTO_OBJ) = obj;
	startScene(a->room);
	VAR(VAR_WALKTO_OBJ) = 0;

	if (whereIsObject(obj) != WIO_ROOM) { vm_fatal(F_OBJECT); return; }
	if (!G.egoPositioned) {
		getObjectXYPos(obj, &x2, &y2, &dir);
		putActor(a, x2, y2, G.currentRoom);
		if (a->facing == oldDir) setDirection(a, dir + 180);
	}
	a->moving = 0;

	G.camera.curX = G.camera.destX = a->x;
	setCameraFollows(a);
	G.fullRedraw = 1;
	if (x != -1) startWalkActor(a, x, y, -1);
}

static void o_pickupObject(void) {
	getVarOrDirectWord(PARAM_1);
	vm_fatal(F_OPCODE); /* inventory is not used by Loom */
}

static void o_setVarRange(void) {
	u8 a;
	vint b;
	getResultPos();
	a = fetchScriptByte();
	do {
		b = (G.opcode & 0x80) ? fetchScriptWordSigned() : fetchScriptByte();
		setResult(b);
		G.resultVarNumber++;
	} while (--a && !G.fatal);
}

static void o_stringOps(void) {
	int a, b, c, len;
	u8 *ptr, *copy;
	G.opcode = fetchScriptByte();
	switch (G.opcode & 0x1F) {
	case 1: /* loadstring */
		loadPtrToString((u8)BYTE(PARAM_1), 0);
		break;
	case 2: /* copystring */
		a = BYTE(PARAM_1);
		b = BYTE(PARAM_2);
		if (a >= 0 && a < NUM_STRINGS) {
			ptr = string_ptr(b);
			if (ptr && a == b) {
				G.stringSize[a] = resStrLen(ptr) + 1; /* (loomrt copies it onto itself) */
			} else if (ptr) {
				len = resStrLen(ptr) + 1;
				copy = arena_alloc(AR_STRING + a, len);
				if (!copy) return;
				ptr = string_ptr(b); /* (the arena moved) */
				memcpy(copy, ptr, len);
				G.stringSize[a] = len;
			} else {
				arena_free(AR_STRING + a);
				G.stringSize[a] = 0;
			}
		}
		break;
	case 3: /* set string char */
		a = BYTE(PARAM_1);
		b = BYTE(PARAM_2);
		c = BYTE(PARAM_3);
		ptr = string_ptr(a);
		if (!ptr) { vm_fatal(F_STRING); return; }
		if (b >= 0 && b < (int)G.stringSize[a]) ptr[b] = (u8)c;
		break;
	case 4: /* get string char */
		getResultPos();
		a = BYTE(PARAM_1);
		b = BYTE(PARAM_2);
		ptr = string_ptr(a);
		if (!ptr) { vm_fatal(F_STRING); return; }
		setResult((b >= 0 && b < (int)G.stringSize[a]) ? ptr[b] : 0);
		break;
	case 5: /* create empty string */
		a = BYTE(PARAM_1);
		b = BYTE(PARAM_2);
		if (a >= 0 && a < NUM_STRINGS) {
			arena_free(AR_STRING + a);
			G.stringSize[a] = 0;
			if (b) {
				/* ScummVM allows reads/writes up to SAFETY_AREA past the end */
				if (!arena_alloc(AR_STRING + a, b + 2)) return;
				G.stringSize[a] = b;
			}
		}
		break;
	default:
		break;
	}
}

static void o_equalZero(void) { vint a = getVar(); jumpRelative(a == 0); }
static void o_notEqualZero(void) { vint a = getVar(); jumpRelative(a != 0); }

static void o_setOwnerOf(void) {
	int obj = WORD(PARAM_1);
	int owner = BYTE(PARAM_2);
	/* ScummEngine::setOwnerOf. clearOwnerOf only stops the object's scripts here: Loom has no
	 * inventory and no flobjects. */
	if (obj <= 0) { vm_fatal(F_OBJECT); return; }
	if (owner == 0) stopObjectScript(obj);
	putOwner(obj, (u8)owner);
	runInventoryScript(0);
}

static void o_delayVariable(void) {
	CUR_SLOT->delay = getVar();
	CUR_SLOT->status = ssPaused;
	breakHere();
}

static void o_cursorCommand(void) {
	int i, j, k;
	switch ((G.opcode = fetchScriptByte()) & 0x1F) {
	case 1: G.cursorState = 1; verbMouseOver(0); break;
	case 2: G.cursorState = 0; verbMouseOver(0); break;
	case 3: G.userPut = 1; break;
	case 4: G.userPut = 0; break;
	case 5: G.cursorState++; verbMouseOver(0); break;
	case 6: G.cursorState--; verbMouseOver(0); break;
	case 7: G.userPut++; break;
	case 8: G.userPut--; break;
	case 10:
		i = BYTE(PARAM_1);
		j = BYTE(PARAM_2);
		cursor_define_from_char((u8)i, (u8)j);
		break;
	case 11:
		i = BYTE(PARAM_1);
		j = BYTE(PARAM_2);
		k = BYTE(PARAM_3);
		cursor_set_hotspot((u8)i, (u8)j, (u8)k);
		break;
	case 12:
		i = BYTE(PARAM_1);
		if (i >= 0 && i <= 3)
			G.currentCursor = (u8)i;
		else
			vm_fatal(F_OPCODE);
		break;
	case 13:
		G.charsetCurId = (u8)BYTE(PARAM_1); /* initCharset */
		G.string[0].def.charset = G.string[1].def.charset = G.charsetCurId;
		break;
	case 14:
		getVarOrDirectByte(PARAM_1);
		getVarOrDirectByte(PARAM_2);
		break;
	default:
		break;
	}
}

static void o_putActorInRoom(void) {
	int act = BYTE(PARAM_1);
	int room = BYTE(PARAM_2);
	Actor *a = derefActor(act);
	if (!a) return;
	if (a->visible && G.currentRoom != room && getTalkingActor() == a->number) stopTalk();
	a->room = (u8)room;
	if (!room) putActor(a, 0, 0, 0);
}

static void o_delay(void) {
	vint delay = fetchScriptByte();
	delay |= (vint)fetchScriptByte() << 8;
	delay |= (vint)fetchScriptByte() << 16;
	CUR_SLOT->delay = delay;
	CUR_SLOT->status = ssPaused;
	breakHere();
}

static void o_setBoxFlags(void) {
	int a = BYTE(PARAM_1);
	u8 b = fetchScriptByte();
	setBoxFlags((u8)a, b);
}

static void o_getInventoryCount(void) {
	getResultPos();
	getVarOrDirectByte(PARAM_1);
	setResult(0);
}

static void o_setCameraAt(void) { setCameraAtEx(WORD(PARAM_1)); }

static void o_roomOps(void) {
	int a = WORD(PARAM_1); /* v3: the parameters come before the sub-opcode */
	int b = WORD(PARAM_2);
	G.opcode = fetchScriptByte();
	switch (G.opcode & 0x1F) {
	case 1: /* SO_ROOM_SCROLL */
		if (a < SCREEN_W / 2) a = SCREEN_W / 2;
		if (b < SCREEN_W / 2) b = SCREEN_W / 2;
		if (a > G.roomWidth - SCREEN_W / 2) a = G.roomWidth - SCREEN_W / 2;
		if (b > G.roomWidth - SCREEN_W / 2) b = G.roomWidth - SCREEN_W / 2;
		VAR(VAR_CAMERA_MIN_X) = a;
		VAR(VAR_CAMERA_MAX_X) = b;
		break;
	case 2: /* SO_ROOM_COLOR */
		if (a < 0 || a > 256 || b < 0 || b > 15) { vm_fatal(F_OPCODE); return; }
		G.roomPalette[b] = (u8)a;
		G.fullRedraw = 1;
		break;
	case 3: /* SO_ROOM_SCREEN */
		initScreens(a, b);
		break;
	case 4: /* SO_ROOM_PALETTE */
		if (a < 0 || a > 256 || b < 0 || b > 15) { vm_fatal(F_OPCODE); return; }
		G.shadowPalette[b] = (u8)a;
		break;
	case 5: G.shakeEnabled = 1; break;
	case 6: G.shakeEnabled = 0; break;
	case 10: /* SO_ROOM_FADE */
		if (a) {
			G.switchRoomEffect = a & 0xFF;
			G.switchRoomEffect2 = (u8)((unsigned)a >> 8);
		} else {
			fadeIn(G.newEffect);
		}
		break;
	default:
		vm_fatal(F_OPCODE);
	}
}

static void o_getDist(void) {
	int o1, o2;
	getResultPos();
	o1 = WORD(PARAM_1);
	o2 = WORD(PARAM_2);
	setResult(getObjActToObjActDist(o1, o2));
}

static void o_findObject(void) {
	int x, y;
	u16 obj;
	getResultPos();
	x = BYTE(PARAM_1);
	y = BYTE(PARAM_2);
	obj = findObject(x, y);
	/* LOOM FIX (kEnhMinorBugFixes): room 38 hotspot 623 -> 609 */
	if (G.currentRoom == 38 && obj == 623) obj = 609;
	setResult(obj);
}

static void o_walkActorToObject(void) {
	int x, y, dir, obj;
	Actor *a = derefActor(BYTE(PARAM_1));
	obj = WORD(PARAM_2);
	if (a && whereIsObject(obj) != WIO_NOT_FOUND) {
		getObjectXYPos(obj, &x, &y, &dir);
		startWalkActor(a, x, y, dir);
	}
}

static void o_startObject(void) {
	int obj = WORD(PARAM_1);
	int script = BYTE(PARAM_2);
	getWordVararg(data);
	runObjectScript(obj, (u8)script, 0, 0, data);
}

/* the comparisons are 16 bits wide (loomrt casts to int16_t) */
static void o_isEqual(void) {
	u16 var = fetchScriptWord();
	s16 a = (s16)vm_read_var(var);
	s16 b = (s16)getVarOrDirectWord(PARAM_1);
	jumpRelative(b == a);
}
static void o_isNotEqual(void) { s16 a = (s16)getVar(); s16 b = (s16)getVarOrDirectWord(PARAM_1); jumpRelative(b != a); }
static void o_isGreater(void) { s16 a = (s16)getVar(); s16 b = (s16)getVarOrDirectWord(PARAM_1); jumpRelative(b > a); }
static void o_isGreaterEqual(void) { s16 a = (s16)getVar(); s16 b = (s16)getVarOrDirectWord(PARAM_1); jumpRelative(b >= a); }
static void o_isLess(void) { s16 a = (s16)getVar(); s16 b = (s16)getVarOrDirectWord(PARAM_1); jumpRelative(b < a); }
static void o_isLessEqual(void) {
	u16 var = fetchScriptWord();
	s16 a = (s16)vm_read_var(var);
	s16 b = (s16)getVarOrDirectWord(PARAM_1);
	jumpRelative(b <= a);
}

static void o_drawBox(void) {
	int x, y, x2, y2;
	x = (int)getVarOrDirectWord(PARAM_1);
	y = (int)getVarOrDirectWord(PARAM_2);
	G.opcode = fetchScriptByte();
	x2 = (int)getVarOrDirectWord(PARAM_1);
	y2 = (int)getVarOrDirectWord(PARAM_2);
	render_draw_box(x, y, x2, y2, (u8)getVarOrDirectByte(PARAM_3));
}

static void o_cutscene(void) {
	getWordVararg(data);
	beginCutscene(data);
}

static void o_endCutscene(void) { endCutscene(); }

static void o_chainScript(void) {
	int script = BYTE(PARAM_1);
	u8 cur;
	getWordVararg(data);
	cur = G.currentScript;
	G.slot[cur].number = 0;
	G.slot[cur].status = ssDead;
	G.currentScript = 0xFF;
	runScript(script, G.slot[cur].freezeResistant, G.slot[cur].recursive, data);
}

static void o_waitForActor(void) {
	/* o3_waitForActor only blocks in Indy3; Loom reads the operand and continues */
	getVarOrDirectByte(PARAM_1);
}

static void o_waitForSentence(void) {
	if (G.sentenceNum) {
		if (G.sentence[G.sentenceNum - 1].freezeCount && !isScriptInUse((u16)VAR(VAR_SENTENCE_SCRIPT))) return;
	} else if (!isScriptInUse((u16)VAR(VAR_SENTENCE_SCRIPT))) {
		return;
	}
	G.pc--;
	breakHere();
}

static void o_actorFollowCamera(void) { actorFollowCamera((u8)BYTE(0x80)); }

static void o_setObjectName(void) { setObjectName(WORD(PARAM_1)); }

static void o_getActorMoving(void) {
	Actor *a;
	getResultPos();
	a = derefActor(BYTE(PARAM_1));
	setResult(a ? a->moving : 0);
}

static void o_beginOverride(void) {
	if (fetchScriptByte() != 0)
		beginOverride();
	else
		endOverride();
}

static void o_oldRoomEffect(void) {
	int a;
	G.opcode = fetchScriptByte();
	if ((G.opcode & 0x1F) == 3) {
		a = WORD(PARAM_1);
		if (a) {
			G.switchRoomEffect = a & 0xFF;
			G.switchRoomEffect2 = (u8)((unsigned)a >> 8);
		} else {
			fadeIn(G.newEffect);
		}
	}
}

static void o_setClass(void) {
	int obj = WORD(PARAM_1), cls;
	Actor *a;
	while ((G.opcode = fetchScriptByte()) != 0xFF && !G.fatal) {
		cls = WORD(PARAM_1);
		if (cls == 0) {
			if (obj >= 0 && obj < (int)G.numGlobalObjects) clearClassData(obj);
			if (objIsActor(obj)) {
				a = derefActor(obj);
				if (a) {
					a->ignoreBoxes = 0;
					a->forceClip = 0;
				}
			}
		} else {
			putClass(obj, (u8)cls, (cls & 0x80) ? 1 : 0);
		}
	}
}

static void o_freezeScripts(void) {
	int scr = BYTE(PARAM_1);
	if (scr != 0)
		freezeScripts((u8)scr);
	else
		unfreezeScripts();
}

static void o_stopScript(void) {
	int script = BYTE(PARAM_1);
	if (!script)
		stopObjectCode();
	else
		stopScript(script);
}

static void o_getActorFacing(void) {
	Actor *a;
	getResultPos();
	a = derefActor(BYTE(PARAM_1));
	setResult(a ? newDirToOldDir(a->facing) : 0);
}

static void o_getStringWidth(void) {
	int s;
	u8 *ptr;
	getResultPos();
	s = BYTE(PARAM_1);
	ptr = string_ptr(s);
	if (!ptr) { vm_fatal(F_STRING); return; }
	setResult(charset_get_string_width(0, ptr));
}

static void o_isScriptRunning(void) {
	getResultPos();
	setResult(isScriptRunning(BYTE(PARAM_1)));
}

static void o_debug(void) { getVarOrDirectWord(PARAM_1); }

static void o_getActorWidth(void) {
	Actor *a;
	getResultPos();
	a = derefActor(BYTE(PARAM_1));
	setResult(a ? a->width : 0);
}

static void o_stopObjectScript(void) { stopObjectScript(WORD(PARAM_1)); }

static void o_lights(void) {
	int a = BYTE(PARAM_1);
	u8 c;
	fetchScriptByte();
	c = fetchScriptByte();
	if (c == 0) VAR(VAR_CURRENT_LIGHTS) = a;
	G.fullRedraw = 1;
}

static void o_getActorCostume(void) {
	Actor *a;
	getResultPos();
	a = derefActor(BYTE(PARAM_1));
	setResult(a ? a->costume : 0);
}

static void o_loadRoom(void) {
	int room = BYTE(PARAM_1);
	if (room != G.currentRoom) startScene((u8)room);
	G.fullRedraw = 1;
}

static void o_verbOps(void) {
	int verb = BYTE(PARAM_1), a, b, len;
	u8 slot = getVerbSlot((u8)verb, 0);
	VerbSlot *vs = &G.verbs[slot];
	u8 *p;
	const u8 *src;
	vs->verbid = (u8)verb;
	while ((G.opcode = fetchScriptByte()) != 0xFF && !G.fatal) {
		switch (G.opcode & 0x1F) {
		case 1: /* SO_VERB_IMAGE */
			a = WORD(PARAM_1);
			if (slot) {
				setVerbObject(G.roomResource, a, slot);
				vs->type = 1;
			}
			break;
		case 2: /* SO_VERB_NAME */
			len = resStrLen(G.scriptOrg + G.pc) + 1;
			arena_free(AR_VERB + slot);
			if (slot) {
				p = arena_alloc(AR_VERB + slot, len);
				if (!p) return;
				memcpy(p, G.scriptOrg + G.pc, len);
			}
			G.pc += len;
			vs->type = 0;
			vs->imgindex = 0;
			break;
		case 3: vs->color = (u8)BYTE(PARAM_1); break;
		case 4: vs->hicolor = (u8)BYTE(PARAM_1); break;
		case 5:
			vs->x = WORD(PARAM_1);
			vs->y = WORD(PARAM_2);
			break;
		case 6: vs->curmode = 1; break;
		case 7: vs->curmode = 0; break;
		case 8: killVerb(slot); break;
		case 9: /* SO_VERB_NEW */
			slot = getVerbSlot((u8)verb, 0);
			if (slot == 0) {
				for (slot = 1; slot < NUM_VERBS; slot++)
					if (G.verbs[slot].verbid == 0) break;
				if (slot == NUM_VERBS) { vm_fatal(F_VERB); return; }
			}
			vs = &G.verbs[slot];
			vs->verbid = (u8)verb;
			vs->color = 2;
			vs->hicolor = 14; /* v3 */
			vs->dimcolor = 8;
			vs->type = 0;
			vs->charsetNr = G.string[0].def.charset;
			vs->curmode = 0;
			vs->saveid = 0;
			vs->key = 0;
			vs->center = 0;
			vs->imgindex = 0;
			break;
		case 16: vs->dimcolor = (u8)BYTE(PARAM_1); break;
		case 17: vs->curmode = 2; break;
		case 18: vs->key = (u8)BYTE(PARAM_1); break;
		case 19: vs->center = 1; break;
		case 20:
			a = WORD(PARAM_1);
			arena_free(AR_VERB + slot);
			if (string_ptr(a) && slot) {
				len = resStrLen(string_ptr(a)) + 1;
				p = arena_alloc(AR_VERB + slot, len);
				if (!p) return;
				src = string_ptr(a); /* (the arena moved) */
				memcpy(p, src, len);
			}
			vs->type = 0;
			vs->imgindex = 0;
			break;
		case 22:
			a = WORD(PARAM_1);
			b = BYTE(PARAM_2);
			if (slot && vs->imgindex != (u16)a) {
				setVerbObject((u8)b, a, slot);
				vs->type = 1;
				vs->imgindex = a;
			}
			break;
		case 23: vs->bkcolor = (u8)BYTE(PARAM_1); break;
		default:
			vm_fatal(F_OPCODE);
			return;
		}
	}
	drawVerb(slot, 0);
	verbMouseOver(0);
}

static void o_getActorWalkBox(void) {
	Actor *a;
	getResultPos();
	a = derefActor(BYTE(PARAM_1));
	setResult(a ? a->walkbox : 0);
}

static void o_systemOps(void) {
	u8 sub = fetchScriptByte();
	switch (sub) {
	case 1: G.restartRequested = 1; breakHere(); break;
	case 2: break; /* pause */
	case 3: G.quitRequested = 1; breakHere(); break;
	default: vm_fatal(F_OPCODE);
	}
}

/* (P8: save games. Until then there are none: loading their names gives empty strings.) */
static void o_saveLoadVars(void) {
	u8 load = fetchScriptByte() != 1;
	int a, b, slot;
	u8 *p;
	while ((G.opcode = fetchScriptByte()) != 0 && !G.fatal) {
		switch (G.opcode & 0x1F) {
		case 0x01:
			getResultPos();
			getResultPos();
			break;
		case 0x02:
			a = BYTE(PARAM_1);
			b = BYTE(PARAM_2);
			if (load) {
				/* loadVars: save names into strings a..b */
				for (slot = a; slot <= b; ++slot) {
					p = string_ptr(slot);
					if (!p || !G.stringSize[slot]) continue;
					p[0] = 0;
				}
			}
			break;
		case 0x03:
			G.pc += resStrLen(G.scriptOrg + G.pc) + 1;
			break;
		case 0x04:
		case 0x1F:
			return;
		default:
			break;
		}
	}
}

/* o4_saveLoadGame (v3: one save per slot 1..31, names in strings 9..). (P8: until then no save
 * exists and saving fails.) */
static void o_saveLoadGame(void) {
	int a, result = 0;
	getResultPos();
	a = BYTE(PARAM_1) & 0xFF;
	switch (a & 0xE0) {
	case 0x00: result = 100; break; /* number of slots */
	case 0x20: result = 3; break;   /* drive: hard disk */
	case 0x40: result = 5; break;   /* load: failed */
	case 0x80: result = 2; break;   /* save: failed */
	case 0xC0: result = 7; break;   /* does the save exist: no */
	default: vm_fatal(F_OPCODE); return;
	}
	setResult(result);
}

static void o_expression(void) {
	u16 dst;
	vint i;
	G.stackPos = 0;
	getResultPos();
	dst = G.resultVarNumber;
	while ((G.opcode = fetchScriptByte()) != 0xFF && !G.fatal) {
		switch (G.opcode & 0x1F) {
		case 1: push(getVarOrDirectWord(PARAM_1)); break;
		case 2: i = pop(); push(i + pop()); break;
		case 3: i = pop(); push(pop() - i); break;
		case 4: i = pop(); push(i * pop()); break;
		case 5:
			i = pop();
			if (i == 0) { vm_fatal(F_DIVIDE); return; }
			push(pop() / i);
			break;
		case 6:
			G.opcode = fetchScriptByte();
			executeOpcode(G.opcode);
			push(G.vars[0]);
			break;
		default: break;
		}
	}
	G.resultVarNumber = dst;
	setResult(pop());
}

static void o_wait(void) {
	u16 oldaddr = G.pc - 1;
	Actor *a;
	G.opcode = fetchScriptByte();
	switch (G.opcode & 0x1F) {
	case 1: /* SO_WAIT_FOR_ACTOR */
		a = derefActorSafe(BYTE(PARAM_1));
		if (a && a->moving) break;
		return;
	case 2: /* SO_WAIT_FOR_MESSAGE */
		if (VAR(VAR_HAVE_MSG)) break;
		return;
	case 3: /* SO_WAIT_FOR_CAMERA */
		if (G.camera.curX / 8 != G.camera.destX / 8) break;
		return;
	case 4:
		if (G.sentenceNum) {
			if (G.sentence[G.sentenceNum - 1].freezeCount && !isScriptInUse((u16)VAR(VAR_SENTENCE_SCRIPT))) return;
		} else if (!isScriptInUse((u16)VAR(VAR_SENTENCE_SCRIPT))) {
			return;
		}
		break;
	default:
		vm_fatal(F_OPCODE);
		return;
	}
	G.pc = oldaddr;
	breakHere();
}

static void o_saveRestoreVerbs(void) {
	u8 slot, slot2;
	int a, b, c;
	G.opcode = fetchScriptByte();
	a = BYTE(PARAM_1);
	b = BYTE(PARAM_2);
	c = BYTE(PARAM_3);
	switch (G.opcode) {
	case 1:
		while (a <= b) {
			slot = getVerbSlot((u8)a, 0);
			if (slot && G.verbs[slot].saveid == 0) {
				G.verbs[slot].saveid = (u8)c;
				drawVerb(slot, 0);
				verbMouseOver(0);
			}
			a++;
		}
		break;
	case 2:
		while (a <= b) {
			slot = getVerbSlot((u8)a, (u8)c);
			if (slot) {
				slot2 = getVerbSlot((u8)a, 0);
				if (slot2) killVerb(slot2);
				slot = getVerbSlot((u8)a, (u8)c);
				G.verbs[slot].saveid = 0;
				drawVerb(slot, 0);
				verbMouseOver(0);
			}
			a++;
		}
		break;
	case 3:
		while (a <= b) {
			slot = getVerbSlot((u8)a, (u8)c);
			if (slot) killVerb(slot);
			a++;
		}
		break;
	default:
		vm_fatal(F_OPCODE);
	}
}

static void o_getVerbEntrypoint(void) {
	int a, b;
	getResultPos();
	a = WORD(PARAM_1);
	b = WORD(PARAM_2);
	setResult(getVerbEntrypoint(a, (u8)b));
}

static void o_getClosestObjActor(void) {
	int closest_obj = 0xFF, closest_dist = 0xFF, act, obj, dist;
	getResultPos();
	act = WORD(PARAM_1);
	obj = (int)VAR(VAR_ACTOR_RANGE_MAX);
	do {
		dist = getObjActToObjActDist(act, obj);
		if (dist < closest_dist) {
			closest_dist = dist;
			closest_obj = obj;
		}
	} while (--obj >= VAR(VAR_ACTOR_RANGE_MIN));
	setResult(closest_obj);
}

static void o_findInventory(void) {
	getResultPos();
	getVarOrDirectByte(PARAM_1);
	getVarOrDirectByte(PARAM_2);
	setResult(0);
}

static void o_pseudoRoom(void) {
	fetchScriptByte();
	while (fetchScriptByte() != 0 && !G.fatal) {}
	vm_fatal(F_OPCODE); /* not used by Loom */
}

/* ---- print / decodeParseString (v3) ---- */

static void decodeParseString(void) {
	u8 textSlot;
	StringTab *st;
	const u8 *msg;
	int len;
	switch (G.actorToPrintStrFor) {
	case 252: textSlot = 3; break;
	case 253: textSlot = 2; break;
	case 254: textSlot = 1; break;
	default: textSlot = 0;
	}
	st = &G.string[textSlot];
	st->cur = st->def; /* loadDefault */
	while ((G.opcode = fetchScriptByte()) != 0xFF && !G.fatal) {
		switch (G.opcode & 0xF) {
		case 0:
			st->cur.xpos = (s16)getVarOrDirectWord(PARAM_1);
			st->cur.ypos = (s16)getVarOrDirectWord(PARAM_2);
			st->cur.overhead = 0;
			break;
		case 1: st->cur.color = (u8)BYTE(PARAM_1); break;
		case 2: st->cur.right = (s16)getVarOrDirectWord(PARAM_1); break;
		case 3:
			getVarOrDirectWord(PARAM_1);
			getVarOrDirectWord(PARAM_2);
			vm_fatal(F_OPCODE);
			return;
		case 4:
			st->cur.center = 1;
			st->cur.overhead = 0;
			break;
		case 6: st->cur.height = (s16)getVarOrDirectWord(PARAM_1); break; /* v3: SO_HEIGHT */
		case 7: st->cur.overhead = 1; break;
		case 15: /* SO_TEXTSTRING */
			msg = G.scriptOrg + G.pc;
			len = resStrLen(msg);
			if (G.pc + (u32)len >= G.scriptOrgSize) { vm_fatal(F_STRING); return; }
			hook_text(textSlot, msg);
			printString(textSlot, msg);
			G.pc += len + 1;
			/* v3: the defaults follow the last printed string */
			st->def.xpos = st->cur.xpos;
			st->def.ypos = st->cur.ypos;
			st->def.height = st->cur.height;
			st->def.color = st->cur.color;
			return;
		default:
			vm_fatal(F_OPCODE);
			return;
		}
	}
	st->def = st->cur; /* saveDefault */
}

static void o_print(void) {
	G.actorToPrintStrFor = (u8)BYTE(PARAM_1);
	decodeParseString();
}

static void o_printEgo(void) {
	G.actorToPrintStrFor = (u8)VAR(VAR_EGO);
	decodeParseString();
}

/* ---- dispatch ---- */

#include "optab.h"

#if defined(CTIME_OPS) && defined(CTIME) && defined(__CC65__) /* (a measurement: each C opcode's cycles, its
     * loading apart; the outermost only: an opcode that runs a script counts its opcodes. Its own switch:
     * the interpreter's bank has no room for it with h_rand, so build it without that to use it) */
extern u32 ctLoad;
u32 __fastcall__ ct_now(void);
u32 cto[128], ctoL[128];
u16 ctoN[128];
static u8 ctoDepth;
void executeOpcode(u8 op) {
	static u32 t, l;
	u8 k = op & 0x7F;
	if (ctoDepth++) {
		optab[op]();
		ctoDepth--;
		return;
	}
	t = ct_now(), l = ctLoad;
	optab[op]();
	cto[k] += ct_now() - t, ctoL[k] += ctLoad - l, ctoN[k]++;
	ctoDepth--;
}
#else
void executeOpcode(u8 op) {
	optab[op]();
}
#endif
