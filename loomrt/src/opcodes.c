/* loomrt - opcode handlers for Loom DOS/EGA.
 * Port of ScummVM engines/scumm/script_v5.cpp with the v4 (script_v4.cpp) and
 * v3 (script_v3.cpp) overrides, only for the v3old / GF_SMALL_HEADER /
 * GF_OLD_BUNDLE paths. Default-on ScummVM fixes for Loom (game-breaking, minor
 * bug fixes) are kept and marked "LOOM FIX". GPLv2+. */
#include "disasm.h"
#include "ophandlers.h"
#include "render.h"
#include "save.h"
#include "vm_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PARAM_1 0x80
#define PARAM_2 0x40
#define PARAM_3 0x20

static int currentScriptSlotIs(int n) {
	return G.currentScript != 0xFF && G.slot[G.currentScript].number == n;
}

/* ---- operand helpers (ScummEngine_v5) ---- */

static int getVar(void) { return vm_read_var(fetchScriptWord()); }

static int getVarOrDirectByte(uint8_t mask) {
	if (G.opcode & mask) return getVar();
	return fetchScriptByte();
}

static int getVarOrDirectWord(uint8_t mask) {
	if (G.opcode & mask) return getVar();
	return fetchScriptWordSigned();
}

static void getResultPos(void) {
	G.resultVarNumber = fetchScriptWord();
	if (G.resultVarNumber & 0x2000) {
		int a = fetchScriptWord();
		if (a & 0x2000)
			G.resultVarNumber += vm_read_var(a & ~0x2000);
		else
			G.resultVarNumber += a & 0xFFF;
		G.resultVarNumber &= ~0x2000;
	}
}

static void setResult(int value) { vm_write_var(G.resultVarNumber, value); }

static void jumpRelative(int cond) {
	int16_t offset = (int16_t)fetchScriptWord();
	if (!cond) G.pc += offset;
}

static int getWordVararg(int *ptr) {
	int i;
	for (i = 0; i < NUM_SCRIPT_LOCAL; i++) ptr[i] = 0;
	i = 0;
	while ((G.opcode = fetchScriptByte()) != 0xFF && !G.fatal) {
		int v = getVarOrDirectWord(PARAM_1);
		if (i < NUM_SCRIPT_LOCAL) ptr[i++] = v;
	}
	return i;
}

static void breakHere(void) {
	updateScriptPtr();
	G.currentScript = 0xFF;
}

static void push(int a) {
	if (G.stackPos >= (int)(sizeof(G.vmStack) / sizeof(G.vmStack[0]))) { vm_fatal("stack overflow"); return; }
	G.vmStack[G.stackPos++] = a;
}

static int pop(void) {
	if (G.stackPos < 1) { vm_fatal("stack underflow"); return 0; }
	return G.vmStack[--G.stackPos];
}

static int getRandomNr(int max) {
	int v;
	if (G.randomHook)
		v = G.randomHook(max, G.randomUser);
	else
		v = (int)rng_next((unsigned)max);
	if (G.randHook) G.randHook(max, v);
	return v;
}

/* ---- opcode bodies ---- */

static void o_putActor(void) {
	int act = getVarOrDirectByte(PARAM_1);
	int x = getVarOrDirectWord(PARAM_2);
	int y = getVarOrDirectWord(PARAM_3);
	Actor *a = derefActor(act, "o5_putActor");
	if (a) putActor(a, x, y, a->room);
}

static void o_getActorRoom(void) {
	getResultPos();
	int act = getVarOrDirectByte(PARAM_1);
	if (!isValidActor(act)) { setResult(0); return; }
	setResult(G.actors[act].room);
}

static void o_drawObject(void) {
	int state = 1;
	int obj = getVarOrDirectWord(PARAM_1);
	int xpos = getVarOrDirectWord(PARAM_2);   /* GF_SMALL_HEADER: always W W W */
	int ypos = getVarOrDirectWord(PARAM_3);

	/* LOOM FIX (kEnhMinorBugFixes): room 32 ENCD, object 540/541 */
	if (G.roomResource == 32 && currentScriptSlotIs(SCRIPT_ENCD) && obj == 540 && state == 1 && xpos == 255 &&
	    ypos == 255) {
		if (getState(541) == 1) {
			putState(obj, state);
			obj = 541;
			state = 0;
		}
	}

	int idx = getObjectIndex(obj);
	if (idx == -1) return;
	ObjectData *od = &G.objs[idx];
	if (xpos != 0xFF) {
		od->walkX += (xpos * 8) - od->x;
		od->x = xpos * 8;
		od->walkY += (ypos * 8) - od->y;
		od->y = ypos * 8;
	}
	addObjectToDrawQue(idx);

	int x = od->x, y = od->y, w = od->width, h = od->height;
	int i = NUM_LOCAL_OBJECTS - 1;
	do {
		if (G.objs[i].objNr && G.objs[i].x == x && G.objs[i].y == y && G.objs[i].width == w && G.objs[i].height == h)
			putState(G.objs[i].objNr, 0);
	} while (--i);
	putState(obj, state);
}

static void o_getActorElevation(void) {
	getResultPos();
	Actor *a = derefActor(getVarOrDirectByte(PARAM_1), "o5_getActorElevation");
	setResult(a ? a->elevation : 0);
}

static void o_setState(void) {
	int obj = getVarOrDirectWord(PARAM_1);
	int state = getVarOrDirectByte(PARAM_2);
	putState(obj, state);
	markObjectRectAsDirty(obj);
	if (G.bgNeedsRedraw) clearDrawObjectQueue();
}

static void o_faceActor(void) {
	int act = getVarOrDirectByte(PARAM_1);
	int obj = getVarOrDirectWord(PARAM_2);
	Actor *a = derefActorSafe(act, "o5_faceActor");
	if (a) faceToObject(a, obj);
}

static void o_startScript(void) {
	int op = G.opcode;
	int data[NUM_SCRIPT_LOCAL];
	int script = getVarOrDirectByte(PARAM_1);
	getWordVararg(data);
	/* Decision #2: copy protection is always skipped (ScummVM !_copyProtection path) */
	if (!G.copyProtection && G.currentRoom == 69 && script == 201) script = 205;
	runScript(script, (op & 0x20) != 0, (op & 0x40) != 0, data);
}

static void o_resourceRoutines(void) {
	int resid = 0;
	G.opcode = fetchScriptByte();
	if (G.opcode != 17) resid = getVarOrDirectByte(PARAM_1);
	(void)resid;
	int op = G.opcode & 0x3F;
	switch (op) {
	case 1: case 2: case 3: case 4:   /* load: everything is resident */
	case 5: case 6: case 7: case 8:   /* nuke */
	case 9: case 10: case 11: case 12: /* lock */
	case 13: case 14: case 15: case 16: /* unlock */
	case 17:                          /* clear heap */
		break;
	case 18: /* load charset: only charset 0 exists in this release */
	case 19:
		break;
	case 20:
		getVarOrDirectWord(PARAM_2);
		vm_fatal("o5_resourceRoutines: loadFlObject is not used by Loom");
		break;
	default:
		vm_fatal("o5_resourceRoutines: default case %d", op);
	}
}

static void o_walkActorToActor(void) {
	int nr = getVarOrDirectByte(PARAM_1);
	int nr2 = getVarOrDirectByte(PARAM_2);
	int dist = fetchScriptByte();
	if (!isValidActor(nr) || !isInCurrentRoom(&G.actors[nr])) return;
	if (!isValidActor(nr2) || !isInCurrentRoom(&G.actors[nr2])) return;
	walkActorToActor(nr, nr2, dist);
}

static void o_putActorAtObject(void) {
	int x, y, dir;
	Actor *a = derefActor(getVarOrDirectByte(PARAM_1), "o5_putActorAtObject");
	int obj = getVarOrDirectWord(PARAM_2);
	if (whereIsObject(obj) != WIO_NOT_FOUND) {
		getObjectXYPos(obj, &x, &y, &dir);
	} else {
		x = 240;
		y = 120;
	}
	if (a) putActor(a, x, y, a->room);
}

static void o_ifState(void) {
	int a = getVarOrDirectWord(PARAM_1);
	int b = getVarOrDirectByte(PARAM_2);
	jumpRelative(getState(a) == b);
}

static void o_ifNotState(void) {
	int a = getVarOrDirectWord(PARAM_1);
	int b = getVarOrDirectByte(PARAM_2);
	jumpRelative(getState(a) != b);
}

static void o_getObjectOwner(void) {
	getResultPos();
	setResult(getOwner(getVarOrDirectWord(PARAM_1)));
}

static void o_animateActor(void) {
	int act = getVarOrDirectByte(PARAM_1);
	int anim = getVarOrDirectByte(PARAM_2);
	if (!isValidActor(act)) return;
	animateActor(&G.actors[act], anim);
}

static void o_panCameraTo(void) { panCameraTo(getVarOrDirectWord(PARAM_1), 0); }

static void o_actorOps(void) {
	static const uint8_t convertTable[20] = { 1, 0, 0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 20 };
	int act = getVarOrDirectByte(PARAM_1);
	Actor *a = derefActor(act, "o5_actorOps");
	int i, j;
	if (!a) return;
	while ((G.opcode = fetchScriptByte()) != 0xFF && !G.fatal) {
		int sub = (G.opcode & 0x1F);
		if (sub < 1 || sub > 20) { vm_fatal("o5_actorOps: bad small-header subop %d", sub); return; }
		G.opcode = (G.opcode & 0xE0) | convertTable[sub - 1];
		switch (G.opcode & 0x1F) {
		case 0: getVarOrDirectByte(PARAM_1); break;
		case 1: setActorCostume(a, getVarOrDirectByte(PARAM_1)); break;
		case 2:
			i = getVarOrDirectByte(PARAM_1);
			j = getVarOrDirectByte(PARAM_2);
			setActorWalkSpeed(a, i, j);
			break;
		case 3: a->sound[0] = (uint8_t)getVarOrDirectByte(PARAM_1); break;
		case 4: a->walkFrame = getVarOrDirectByte(PARAM_1); break;
		case 5:
			a->talkStartFrame = getVarOrDirectByte(PARAM_1);
			a->talkStopFrame = getVarOrDirectByte(PARAM_2);
			break;
		case 6: a->standFrame = getVarOrDirectByte(PARAM_1); break;
		case 7:
			getVarOrDirectByte(PARAM_1);
			getVarOrDirectByte(PARAM_2);
			getVarOrDirectByte(PARAM_3);
			break;
		case 8: initActor(a, 0); break;
		case 9: setElevation(a, getVarOrDirectWord(PARAM_1)); break;
		case 10:
			a->initFrame = 1;
			a->walkFrame = 2;
			a->standFrame = 3;
			a->talkStartFrame = 4;
			a->talkStopFrame = 5;
			break;
		case 11:
			i = getVarOrDirectByte(PARAM_1);
			j = getVarOrDirectByte(PARAM_2);
			if (i < 0 || i > 31) { vm_fatal("o5_actorOps: palette slot %d", i); return; }
			setActorPalette(a, i, j);
			break;
		case 12: a->talkColor = getVarOrDirectByte(PARAM_1); break;
		case 13: {
			/* SO_ACTOR_NAME: string follows in the script */
			int len = resStrLen(G.scriptOrg + G.pc) + 1;
			if (len > (int)sizeof(a->name)) len = sizeof(a->name);
			memcpy(a->name, G.scriptOrg + G.pc, (size_t)len);
			a->name[sizeof(a->name) - 1] = 0;
			a->hasName = 1;
			G.pc += resStrLen(G.scriptOrg + G.pc) + 1;
			break;
		}
		case 14: a->initFrame = getVarOrDirectByte(PARAM_1); break;
		case 16: a->width = getVarOrDirectByte(PARAM_1); break;
		case 17:
			i = getVarOrDirectByte(PARAM_1);
			j = getVarOrDirectByte(PARAM_2);
			a->boxscale = i;
			a->scalex = i;
			a->scaley = j;
			break;
		case 18: a->forceClip = 0; break;
		case 19: a->forceClip = getVarOrDirectByte(PARAM_1); break;
		case 20: case 21:
			a->ignoreBoxes = !(G.opcode & 1);
			a->forceClip = 0;
			if (isInCurrentRoom(a)) putActorHere(a);
			break;
		default:
			vm_fatal("o5_actorOps: default case %d", G.opcode & 0x1F);
		}
	}
	workaroundLoomHetchelDoubleHead(a, act);
}

static void o_print(void);
static void o_printEgo(void);

static void o_actorFromPos(void) {
	getResultPos();
	int x = getVarOrDirectWord(PARAM_1);
	int y = getVarOrDirectWord(PARAM_2);
	setResult(getActorFromPos(x, y));
}

static void o_getRandomNr(void) {
	getResultPos();
	int max = getVarOrDirectByte(PARAM_1);
	setResult(getRandomNr(max));
}

static void o_and(void) { getResultPos(); int a = getVarOrDirectWord(PARAM_1); setResult(vm_read_var(G.resultVarNumber) & a); }
static void o_or(void) { getResultPos(); int a = getVarOrDirectWord(PARAM_1); setResult(vm_read_var(G.resultVarNumber) | a); }
static void o_add(void) { getResultPos(); int a = getVarOrDirectWord(PARAM_1); setResult(vm_read_var(G.resultVarNumber) + a); }
static void o_subtract(void) { getResultPos(); int a = getVarOrDirectWord(PARAM_1); setResult(vm_read_var(G.resultVarNumber) - a); }
static void o_multiply(void) { getResultPos(); int a = getVarOrDirectWord(PARAM_1); setResult(vm_read_var(G.resultVarNumber) * a); }
static void o_divide(void) {
	getResultPos();
	int a = getVarOrDirectWord(PARAM_1);
	if (a == 0) { vm_fatal("divide by zero"); return; }
	setResult(vm_read_var(G.resultVarNumber) / a);
}
static void o_increment(void) { getResultPos(); setResult(vm_read_var(G.resultVarNumber) + 1); }
static void o_decrement(void) { getResultPos(); setResult(vm_read_var(G.resultVarNumber) - 1); }
static void o_move(void) { getResultPos(); setResult(getVarOrDirectWord(PARAM_1)); }

static void o_jumpRelative(void) { jumpRelative(0); }

static void o_doSentence(void) {
	int verb = getVarOrDirectByte(PARAM_1);
	if (verb == 0xFE) {
		G.sentenceNum = 0;
		stopScript(VAR(VAR_SENTENCE_SCRIPT));
		G.leftBtnPressed = G.rightBtnPressed = 0; /* clearClickedStatus */
		G.mouseAndKeyboardStat = 0;
		return;
	}
	int a = getVarOrDirectWord(PARAM_2);
	int b = getVarOrDirectWord(PARAM_3);
	doSentence(verb, a, b);
}

static void o_startSound(void) {
	int sound = getVarOrDirectByte(PARAM_1);
	VAR(VAR_MUSIC_TIMER) = 0;
	sound_start(sound);
}

static void o_startMusic(void) { sound_start(getVarOrDirectByte(PARAM_1)); }
static void o_stopMusic(void) { sound_stop_all(); }
static void o_stopSound(void) { sound_stop(getVarOrDirectByte(PARAM_1)); }

static void o_isSoundRunning(void) {
	getResultPos();
	int snd = getVarOrDirectByte(PARAM_1);
	if (snd) {
		int id = snd;
		snd = sound_is_running(snd);
		if (G.soundRunningHook) snd = G.soundRunningHook(id, snd, G.soundRunningUser);
		if (G.soundHook) G.soundHook(id, snd);
	}
	setResult(snd);
}

static void o_ifClassOfIs(void) {
	int cond = 1;
	int obj = getVarOrDirectWord(PARAM_1);
	while ((G.opcode = fetchScriptByte()) != 0xFF && !G.fatal) {
		int cls = getVarOrDirectWord(PARAM_1);
		int b = getClass(obj, cls);
		if (((cls & 0x80) && !b) || (!(cls & 0x80) && b)) cond = 0;
	}
	jumpRelative(cond);
}

static void o_walkActorTo(void) {
	Actor *a = derefActor(getVarOrDirectByte(PARAM_1), "o5_walkActorTo");
	int x = getVarOrDirectWord(PARAM_2);
	int y = getVarOrDirectWord(PARAM_3);
	if (a) startWalkActor(a, x, y, -1);
}

static void o_isActorInBox(void) {
	int act = getVarOrDirectByte(PARAM_1);
	int box = getVarOrDirectByte(PARAM_2);
	Actor *a = derefActor(act, "o5_isActorInBox");
	jumpRelative(a ? checkXYInBoxBounds(box, a->x, a->y) : 0);
}

static void o_getActorY(void) {
	getResultPos();
	setResult(getObjY(getVarOrDirectWord(PARAM_1)));
}

static void o_getActorX(void) {
	getResultPos();
	setResult(getObjX(getVarOrDirectWord(PARAM_1)));
}

static void o_loadRoomWithEgo(void) {
	int x2, y2, dir;
	int obj = getVarOrDirectWord(PARAM_1);
	int room = getVarOrDirectByte(PARAM_2);
	Actor *a = derefActor(VAR(VAR_EGO), "o5_loadRoomWithEgo");
	if (!a) return;
	putActor(a, a->x, a->y, room);
	int oldDir = a->facing;
	G.egoPositioned = 0;
	int x = fetchScriptWordSigned();
	int y = fetchScriptWordSigned();

	VAR(VAR_WALKTO_OBJ) = obj;
	startScene(a->room);
	VAR(VAR_WALKTO_OBJ) = 0;

	if (whereIsObject(obj) != WIO_ROOM) { vm_fatal("o5_loadRoomWithEgo: object %d is not in room %d", obj, G.currentRoom); return; }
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
	int obj = getVarOrDirectWord(PARAM_1);
	(void)obj;
	vm_fatal("o4_pickupObject: inventory is not used by Loom");
}

static void o_setVarRange(void) {
	getResultPos();
	int a = fetchScriptByte();
	do {
		int b = (G.opcode & 0x80) ? fetchScriptWordSigned() : fetchScriptByte();
		setResult(b);
		G.resultVarNumber++;
	} while (--a && !G.fatal);
}

static uint8_t *string_ptr(int idx) {
	if (idx < 0 || idx >= NUM_STRINGS) return NULL;
	return G.strings[idx];
}

static void o_stringOps(void) {
	int a, b, c;
	uint8_t *ptr;
	G.opcode = fetchScriptByte();
	switch (G.opcode & 0x1F) {
	case 1: /* loadstring */
		loadPtrToString(getVarOrDirectByte(PARAM_1), NULL);
		break;
	case 2: /* copystring */
		a = getVarOrDirectByte(PARAM_1);
		b = getVarOrDirectByte(PARAM_2);
		ptr = string_ptr(b);
		if (a >= 0 && a < NUM_STRINGS) {
			uint8_t *copy = NULL;
			if (ptr) {
				int len = resStrLen(ptr) + 1;
				copy = malloc((size_t)len);
				memcpy(copy, ptr, (size_t)len);
			}
			free(G.strings[a]);
			G.strings[a] = NULL;
			G.stringSize[a] = 0;
			if (copy) {
				G.strings[a] = copy;
				G.stringSize[a] = resStrLen(copy) + 1;
			}
		}
		break;
	case 3: /* set string char */
		a = getVarOrDirectByte(PARAM_1);
		b = getVarOrDirectByte(PARAM_2);
		c = getVarOrDirectByte(PARAM_3);
		ptr = string_ptr(a);
		if (!ptr) { vm_fatal("string %d does not exist", a); return; }
		if (b >= 0 && b < G.stringSize[a]) ptr[b] = (uint8_t)c;
		break;
	case 4: /* get string char */
		getResultPos();
		a = getVarOrDirectByte(PARAM_1);
		b = getVarOrDirectByte(PARAM_2);
		ptr = string_ptr(a);
		if (!ptr) { vm_fatal("string %d does not exist", a); return; }
		setResult((b >= 0 && b < G.stringSize[a]) ? ptr[b] : 0);
		break;
	case 5: /* create empty string */
		a = getVarOrDirectByte(PARAM_1);
		b = getVarOrDirectByte(PARAM_2);
		if (a >= 0 && a < NUM_STRINGS) {
			free(G.strings[a]);
			G.strings[a] = NULL;
			G.stringSize[a] = 0;
			if (b) {
				/* ScummVM allows reads/writes up to SAFETY_AREA past the end */
				G.strings[a] = calloc((size_t)b + 2, 1);
				G.stringSize[a] = b;
			}
		}
		break;
	default:
		break;
	}
}

static void o_equalZero(void) { int a = getVar(); jumpRelative(a == 0); }
static void o_notEqualZero(void) { int a = getVar(); jumpRelative(a != 0); }

static void o_setOwnerOf(void) {
	int obj = getVarOrDirectWord(PARAM_1);
	int owner = getVarOrDirectByte(PARAM_2);
	/* ScummEngine::setOwnerOf. clearOwnerOf only stops the object's scripts here:
	 * Loom has no inventory and no flobjects. */
	if (obj <= 0) { vm_fatal("setOwnerOf: bad object %d", obj); return; }
	if (owner == 0) stopObjectScript(obj);
	putOwner(obj, owner);
	runInventoryScript(0);
}

static void o_delayVariable(void) {
	G.slot[G.currentScript].delay = getVar();
	G.slot[G.currentScript].status = ssPaused;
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
		i = getVarOrDirectByte(PARAM_1);
		j = getVarOrDirectByte(PARAM_2);
		cursor_define_from_char(i, j);
		break;
	case 11:
		i = getVarOrDirectByte(PARAM_1);
		j = getVarOrDirectByte(PARAM_2);
		k = getVarOrDirectByte(PARAM_3);
		cursor_set_hotspot(i, j, k);
		break;
	case 12:
		i = getVarOrDirectByte(PARAM_1);
		if (i >= 0 && i <= 3)
			G.currentCursor = i;
		else
			vm_fatal("SO_CURSOR_SET: unsupported cursor id %d", i);
		break;
	case 13:
		G.charsetCurId = getVarOrDirectByte(PARAM_1); /* initCharset */
		G.string[0].def.charset = G.string[1].def.charset = (uint8_t)G.charsetCurId;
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
	int act = getVarOrDirectByte(PARAM_1);
	int room = getVarOrDirectByte(PARAM_2);
	Actor *a = derefActor(act, "o5_putActorInRoom");
	if (!a) return;
	if (a->visible && G.currentRoom != room && getTalkingActor() == a->number) stopTalk();
	a->room = room;
	if (!room) putActor(a, 0, 0, 0);
}

static void o_delay(void) {
	int delay = fetchScriptByte();
	delay |= fetchScriptByte() << 8;
	delay |= fetchScriptByte() << 16;
	G.slot[G.currentScript].delay = delay;
	G.slot[G.currentScript].status = ssPaused;
	breakHere();
}

static void o_setBoxFlags(void) {
	int a = getVarOrDirectByte(PARAM_1);
	int b = fetchScriptByte();
	setBoxFlags(a, b);
}

static void o_getInventoryCount(void) {
	getResultPos();
	getVarOrDirectByte(PARAM_1);
	setResult(0);
}

static void o_setCameraAt(void) { setCameraAtEx(getVarOrDirectWord(PARAM_1)); }

static void o_roomOps(void) {
	int a = getVarOrDirectWord(PARAM_1); /* v3: params before the sub-opcode */
	int b = getVarOrDirectWord(PARAM_2);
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
		if (a < 0 || a > 256 || b < 0 || b > 15) { vm_fatal("o5_roomOps: room color %d/%d", a, b); return; }
		G.roomPalette[b] = (uint8_t)a;
		G.fullRedraw = 1;
		break;
	case 3: /* SO_ROOM_SCREEN */
		initScreens(a, b);
		break;
	case 4: /* SO_ROOM_PALETTE */
		if (a < 0 || a > 256 || b < 0 || b > 15) { vm_fatal("o5_roomOps: shadow palette %d/%d", a, b); return; }
		G.shadowPalette[b] = (uint8_t)a;
		break;
	case 5: G.shakeEnabled = 1; break;
	case 6: G.shakeEnabled = 0; break;
	case 10: /* SO_ROOM_FADE */
		if (a) {
			G.switchRoomEffect = a & 0xFF;
			G.switchRoomEffect2 = a >> 8;
		} else {
			fadeIn(G.newEffect);
		}
		break;
	default:
		vm_fatal("o5_roomOps: unsupported subopcode %d", G.opcode & 0x1F);
	}
}

static void o_getDist(void) {
	getResultPos();
	int o1 = getVarOrDirectWord(PARAM_1);
	int o2 = getVarOrDirectWord(PARAM_2);
	setResult(getObjActToObjActDist(o1, o2));
}

static void o_findObject(void) {
	getResultPos();
	int x = getVarOrDirectByte(PARAM_1);
	int y = getVarOrDirectByte(PARAM_2);
	int obj = findObject(x, y);
	/* LOOM FIX (kEnhMinorBugFixes): room 38 hotspot 623 -> 609 */
	if (G.currentRoom == 38 && obj == 623) obj = 609;
	setResult(obj);
}

static void o_walkActorToObject(void) {
	Actor *a = derefActor(getVarOrDirectByte(PARAM_1), "o5_walkActorToObject");
	int obj = getVarOrDirectWord(PARAM_2);
	if (a && whereIsObject(obj) != WIO_NOT_FOUND) {
		int x, y, dir;
		getObjectXYPos(obj, &x, &y, &dir);
		startWalkActor(a, x, y, dir);
	}
}

static void o_startObject(void) {
	int data[NUM_SCRIPT_LOCAL];
	int obj = getVarOrDirectWord(PARAM_1);
	int script = getVarOrDirectByte(PARAM_2);
	getWordVararg(data);
	runObjectScript(obj, script, 0, 0, data);
}

static void o_isEqual(void) {
	int var = fetchScriptWord();
	int16_t a = (int16_t)vm_read_var(var);
	int16_t b = (int16_t)getVarOrDirectWord(PARAM_1);
	jumpRelative(b == a);
}
static void o_isNotEqual(void) { int16_t a = (int16_t)getVar(); int16_t b = (int16_t)getVarOrDirectWord(PARAM_1); jumpRelative(b != a); }
static void o_isGreater(void) { int16_t a = (int16_t)getVar(); int16_t b = (int16_t)getVarOrDirectWord(PARAM_1); jumpRelative(b > a); }
static void o_isGreaterEqual(void) { int16_t a = (int16_t)getVar(); int16_t b = (int16_t)getVarOrDirectWord(PARAM_1); jumpRelative(b >= a); }
static void o_isLess(void) { int16_t a = (int16_t)getVar(); int16_t b = (int16_t)getVarOrDirectWord(PARAM_1); jumpRelative(b < a); }
static void o_isLessEqual(void) {
	int var = fetchScriptWord();
	int16_t a = (int16_t)vm_read_var(var);
	int16_t b = (int16_t)getVarOrDirectWord(PARAM_1);
	jumpRelative(b <= a);
}

static void o_drawBox(void) {
	int x = getVarOrDirectWord(PARAM_1);
	int y = getVarOrDirectWord(PARAM_2);
	G.opcode = fetchScriptByte();
	int x2 = getVarOrDirectWord(PARAM_1);
	int y2 = getVarOrDirectWord(PARAM_2);
	int color = getVarOrDirectByte(PARAM_3);
	render_draw_box(x, y, x2, y2, color);
}

static void o_cutscene(void) {
	int args[NUM_SCRIPT_LOCAL];
	getWordVararg(args);
	beginCutscene(args);
}

static void o_endCutscene(void) { endCutscene(); }

static void o_chainScript(void) {
	int vars[NUM_SCRIPT_LOCAL];
	int script = getVarOrDirectByte(PARAM_1);
	getWordVararg(vars);
	int cur = G.currentScript;
	G.slot[cur].number = 0;
	G.slot[cur].status = ssDead;
	G.currentScript = 0xFF;
	runScript(script, G.slot[cur].freezeResistant, G.slot[cur].recursive, vars);
}

static void o_waitForActor(void) {
	/* o3_waitForActor only blocks in Indy3; Loom reads the operand and continues */
	getVarOrDirectByte(PARAM_1);
}

static void o_waitForSentence(void) {
	if (G.sentenceNum) {
		if (G.sentence[G.sentenceNum - 1].freezeCount && !isScriptInUse(VAR(VAR_SENTENCE_SCRIPT))) return;
	} else if (!isScriptInUse(VAR(VAR_SENTENCE_SCRIPT))) {
		return;
	}
	G.pc--;
	breakHere();
}

static void o_actorFollowCamera(void) { actorFollowCamera(getVarOrDirectByte(0x80)); }

static void o_setObjectName(void) { setObjectName(getVarOrDirectWord(PARAM_1)); }

static void o_getActorMoving(void) {
	getResultPos();
	Actor *a = derefActor(getVarOrDirectByte(PARAM_1), "o5_getActorMoving");
	setResult(a ? a->moving : 0);
}

static void o_beginOverride(void) {
	if (fetchScriptByte() != 0)
		beginOverride();
	else
		endOverride();
}

static void o_oldRoomEffect(void) {
	G.opcode = fetchScriptByte();
	if ((G.opcode & 0x1F) == 3) {
		int a = getVarOrDirectWord(PARAM_1);
		if (a) {
			G.switchRoomEffect = a & 0xFF;
			G.switchRoomEffect2 = a >> 8;
		} else {
			fadeIn(G.newEffect);
		}
	}
}

static void o_setClass(void) {
	int obj = getVarOrDirectWord(PARAM_1);
	while ((G.opcode = fetchScriptByte()) != 0xFF && !G.fatal) {
		int cls = getVarOrDirectWord(PARAM_1);
		if (cls == 0) {
			if (obj >= 0 && obj < G.numGlobalObjects) G.classData[obj] = 0;
			if (objIsActor(obj)) {
				Actor *a = derefActor(obj, "o5_setClass");
				if (a) {
					a->ignoreBoxes = 0;
					a->forceClip = 0;
				}
			}
		} else {
			putClass(obj, cls, (cls & 0x80) ? 1 : 0);
		}
	}
}

static void o_freezeScripts(void) {
	int scr = getVarOrDirectByte(PARAM_1);
	if (scr != 0)
		freezeScripts(scr);
	else
		unfreezeScripts();
}

static void o_stopScript(void) {
	int script = getVarOrDirectByte(PARAM_1);
	if (!script)
		stopObjectCode();
	else
		stopScript(script);
}

static void o_getActorFacing(void) {
	getResultPos();
	Actor *a = derefActor(getVarOrDirectByte(PARAM_1), "o5_getActorFacing");
	setResult(a ? newDirToOldDir(a->facing) : 0);
}

static void o_getStringWidth(void) {
	getResultPos();
	int s = getVarOrDirectByte(PARAM_1);
	uint8_t *ptr = string_ptr(s);
	if (!ptr) { vm_fatal("getStringWidth: string %d missing", s); return; }
	setResult(charset_string_width(ptr));
}

static void o_isScriptRunning(void) {
	getResultPos();
	setResult(isScriptRunning(getVarOrDirectByte(PARAM_1)));
}

static void o_debug(void) { getVarOrDirectWord(PARAM_1); }

static void o_getActorWidth(void) {
	getResultPos();
	Actor *a = derefActor(getVarOrDirectByte(PARAM_1), "o5_getActorWidth");
	setResult(a ? a->width : 0);
}

static void o_stopObjectScript(void) { stopObjectScript(getVarOrDirectWord(PARAM_1)); }

static void o_lights(void) {
	int a = getVarOrDirectByte(PARAM_1);
	int b = fetchScriptByte();
	int c = fetchScriptByte();
	(void)b;
	if (c == 0) VAR(VAR_CURRENT_LIGHTS) = a;
	G.fullRedraw = 1;
}

static void o_getActorCostume(void) {
	getResultPos();
	Actor *a = derefActor(getVarOrDirectByte(PARAM_1), "o5_getActorCostume");
	setResult(a ? a->costume : 0);
}

static void o_loadRoom(void) {
	int room = getVarOrDirectByte(PARAM_1);
	if (room != G.currentRoom) startScene(room);
	G.fullRedraw = 1;
}

static void o_verbOps(void) {
	int verb = getVarOrDirectByte(PARAM_1);
	int slot = getVerbSlot(verb, 0);
	VerbSlot *vs = &G.verbs[slot];
	int a, b;
	vs->verbid = verb;
	while ((G.opcode = fetchScriptByte()) != 0xFF && !G.fatal) {
		switch (G.opcode & 0x1F) {
		case 1: /* SO_VERB_IMAGE */
			a = getVarOrDirectWord(PARAM_1);
			if (slot) {
				setVerbObject(G.roomResource, a, slot);
				vs->type = 1;
			}
			break;
		case 2: { /* SO_VERB_NAME */
			int len = resStrLen(G.scriptOrg + G.pc) + 1;
			free(vs->data);
			vs->data = NULL;
			vs->dataSize = 0;
			if (slot) {
				vs->data = malloc((size_t)len);
				memcpy(vs->data, G.scriptOrg + G.pc, (size_t)len);
				vs->dataSize = len;
			}
			G.pc += len;
			vs->type = 0;
			vs->imgindex = 0;
			break;
		}
		case 3: vs->color = getVarOrDirectByte(PARAM_1); break;
		case 4: vs->hicolor = getVarOrDirectByte(PARAM_1); break;
		case 5:
			vs->x = getVarOrDirectWord(PARAM_1);
			vs->y = getVarOrDirectWord(PARAM_2);
			vs->origLeft = vs->x;
			break;
		case 6: vs->curmode = 1; break;
		case 7: vs->curmode = 0; break;
		case 8: killVerb(slot); break;
		case 9: /* SO_VERB_NEW */
			slot = getVerbSlot(verb, 0);
			if (slot == 0) {
				for (slot = 1; slot < NUM_VERBS; slot++)
					if (G.verbs[slot].verbid == 0) break;
				if (slot == NUM_VERBS) { vm_fatal("too many verbs"); return; }
			}
			vs = &G.verbs[slot];
			vs->verbid = verb;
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
		case 16: vs->dimcolor = getVarOrDirectByte(PARAM_1); break;
		case 17: vs->curmode = 2; break;
		case 18: vs->key = getVarOrDirectByte(PARAM_1); break;
		case 19: vs->center = 1; break;
		case 20: {
			int s = getVarOrDirectWord(PARAM_1);
			uint8_t *ptr = string_ptr(s);
			free(vs->data);
			vs->data = NULL;
			vs->dataSize = 0;
			if (ptr && slot) {
				int len = resStrLen(ptr) + 1;
				vs->data = malloc((size_t)len);
				memcpy(vs->data, ptr, (size_t)len);
				vs->dataSize = len;
			}
			vs->type = 0;
			vs->imgindex = 0;
			break;
		}
		case 22:
			a = getVarOrDirectWord(PARAM_1);
			b = getVarOrDirectByte(PARAM_2);
			if (slot && vs->imgindex != a) {
				setVerbObject(b, a, slot);
				vs->type = 1;
				vs->imgindex = a;
			}
			break;
		case 23: vs->bkcolor = getVarOrDirectByte(PARAM_1); break;
		default:
			vm_fatal("o5_verbOps: unknown subopcode %d", G.opcode & 0x1F);
			return;
		}
	}
	drawVerb(slot, 0);
	verbMouseOver(0);
}

static void o_getActorWalkBox(void) {
	getResultPos();
	Actor *a = derefActor(getVarOrDirectByte(PARAM_1), "o5_getActorWalkBox");
	setResult(a ? a->walkbox : 0);
}

static void o_systemOps(void) {
	uint8_t sub = fetchScriptByte();
	switch (sub) {
	case 1: engine_request_restart(); breakHere(); break;
	case 2: break; /* pause */
	case 3: engine_request_quit(); breakHere(); break;
	default: vm_fatal("o5_systemOps: unknown subopcode %d", sub);
	}
}

static void o_saveLoadVars(void) {
	int load = fetchScriptByte() != 1;
	while ((G.opcode = fetchScriptByte()) != 0 && !G.fatal) {
		switch (G.opcode & 0x1F) {
		case 0x01:
			getResultPos();
			getResultPos();
			break;
		case 0x02: {
			int a = getVarOrDirectByte(PARAM_1);
			int b = getVarOrDirectByte(PARAM_2);
			if (load) {
				/* loadVars: save names into strings a..b (slot = string - a + 1); characters
				 * outside 32..122 and '@' become '_' */
				for (int slot = a; slot <= b; ++slot) {
					uint8_t *p = string_ptr(slot);
					int size = slot >= 0 && slot < NUM_STRINGS ? G.stringSize[slot] : 0;
					if (!p || size <= 0) continue;
					char name[64];
					int pos = 0;
					if (save_get_name(slot - a + 1, name, sizeof(name)) == 0) {
						for (; pos < size - 2 && name[pos]; pos++) {
							uint8_t c = (uint8_t)name[pos];
							p[pos] = (c >= 32 && c <= 122 && c != 64) ? c : '_';
						}
					}
					p[pos] = 0;
				}
			}
			break;
		}
		case 0x03:
			G.pc += resStrLen(G.scriptOrg + G.pc) + 1;
			break;
		case 0x04:
			return;
		case 0x1F:
			return;
		default:
			break;
		}
	}
}

#define STRINGID_SAVENAME1_LOOM 9

/* o4_saveLoadGame (v3: one save per slot 1..31, names in strings 9..) */
static void o_saveLoadGame(void) {
	getResultPos();
	int a = getVarOrDirectByte(PARAM_1) & 0xFF;
	int slot = a & 0x1F, result = 0;
	const uint8_t *name;
	switch (a & 0xE0) {
	case 0x00: result = 100; break; /* number of slots */
	case 0x20: result = 3; break;   /* drive: hard disk */
	case 0x40:                      /* load */
		name = string_ptr(slot + STRINGID_SAVENAME1_LOOM - 1);
		if (name && save_exists(slot)) save_rename(slot, (const char *)name); /* the original let you rename on load */
		result = save_read(slot) == 0 ? 3 : 5;
		if (G.fatal) return;
		if (result == 3) {
			/* "Did the script move?": the loaded slot continues at this opcode */
			updateScriptPtr();
			getScriptBaseAddress();
		}
		break;
	case 0x80: /* save */
		name = string_ptr(slot + STRINGID_SAVENAME1_LOOM - 1);
		result = save_write(slot, name ? (const char *)name : "") == 0 ? 0 : 2;
		break;
	case 0xC0: result = save_exists(slot) ? 6 : 7; break; /* does the save exist */
	default: vm_fatal("o4_saveLoadGame: unknown subopcode %d", a & 0xE0); return;
	}
	setResult(result);
}

static void o_expression(void) {
	int dst, i;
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
			if (i == 0) { vm_fatal("divide by zero"); return; }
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
	uint32_t oldaddr = G.pc - 1;
	G.opcode = fetchScriptByte();
	switch (G.opcode & 0x1F) {
	case 1: { /* SO_WAIT_FOR_ACTOR */
		Actor *a = derefActorSafe(getVarOrDirectByte(PARAM_1), "o5_wait");
		if (a && a->moving) break;
		return;
	}
	case 2: /* SO_WAIT_FOR_MESSAGE */
		if (VAR(VAR_HAVE_MSG)) break;
		return;
	case 3: /* SO_WAIT_FOR_CAMERA */
		if (G.camera.curX / 8 != G.camera.destX / 8) break;
		return;
	case 4:
		if (G.sentenceNum) {
			if (G.sentence[G.sentenceNum - 1].freezeCount && !isScriptInUse(VAR(VAR_SENTENCE_SCRIPT))) return;
		} else if (!isScriptInUse(VAR(VAR_SENTENCE_SCRIPT))) {
			return;
		}
		break;
	default:
		vm_fatal("o5_wait: unknown subopcode %d", G.opcode & 0x1F);
		return;
	}
	G.pc = oldaddr;
	breakHere();
}

static void o_saveRestoreVerbs(void) {
	int slot, slot2;
	G.opcode = fetchScriptByte();
	int a = getVarOrDirectByte(PARAM_1);
	int b = getVarOrDirectByte(PARAM_2);
	int c = getVarOrDirectByte(PARAM_3);
	switch (G.opcode) {
	case 1:
		while (a <= b) {
			slot = getVerbSlot(a, 0);
			if (slot && G.verbs[slot].saveid == 0) {
				G.verbs[slot].saveid = c;
				drawVerb(slot, 0);
				verbMouseOver(0);
			}
			a++;
		}
		break;
	case 2:
		while (a <= b) {
			slot = getVerbSlot(a, c);
			if (slot) {
				slot2 = getVerbSlot(a, 0);
				if (slot2) killVerb(slot2);
				slot = getVerbSlot(a, c);
				G.verbs[slot].saveid = 0;
				drawVerb(slot, 0);
				verbMouseOver(0);
			}
			a++;
		}
		break;
	case 3:
		while (a <= b) {
			slot = getVerbSlot(a, c);
			if (slot) killVerb(slot);
			a++;
		}
		break;
	default:
		vm_fatal("o5_saveRestoreVerbs: unknown subopcode %d", G.opcode);
	}
}

static void o_getVerbEntrypoint(void) {
	getResultPos();
	int a = getVarOrDirectWord(PARAM_1);
	int b = getVarOrDirectWord(PARAM_2);
	setResult(getVerbEntrypoint(a, b));
}

static void o_getClosestObjActor(void) {
	int closest_obj = 0xFF, closest_dist = 0xFF;
	getResultPos();
	int act = getVarOrDirectWord(PARAM_1);
	int obj = VAR(VAR_ACTOR_RANGE_MAX);
	do {
		int dist = getObjActToObjActDist(act, obj);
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
	vm_fatal("o5_pseudoRoom is not used by Loom");
}

/* ---- print / decodeParseString (v3) ---- */

static void decodeParseString(void) {
	int textSlot;
	switch (G.actorToPrintStrFor) {
	case 252: textSlot = 3; break;
	case 253: textSlot = 2; break;
	case 254: textSlot = 1; break;
	default: textSlot = 0;
	}
	StringTab *st = &G.string[textSlot];
	st->cur = st->def; /* loadDefault */
	while ((G.opcode = fetchScriptByte()) != 0xFF && !G.fatal) {
		switch (G.opcode & 0xF) {
		case 0:
			st->cur.xpos = (int16_t)getVarOrDirectWord(PARAM_1);
			st->cur.ypos = (int16_t)getVarOrDirectWord(PARAM_2);
			st->cur.overhead = 0;
			break;
		case 1: st->cur.color = (uint8_t)getVarOrDirectByte(PARAM_1); break;
		case 2: st->cur.right = (int16_t)getVarOrDirectWord(PARAM_1); break;
		case 3:
			getVarOrDirectWord(PARAM_1);
			getVarOrDirectWord(PARAM_2);
			vm_fatal("decodeParseString: unhandled case 3");
			return;
		case 4:
			st->cur.center = 1;
			st->cur.overhead = 0;
			break;
		case 6: st->cur.height = (int16_t)getVarOrDirectWord(PARAM_1); break; /* v3: SO_HEIGHT */
		case 7: st->cur.overhead = 1; break;
		case 15: { /* SO_TEXTSTRING */
			const uint8_t *msg = G.scriptOrg + G.pc;
			int len = resStrLen(msg);
			if (G.pc + (uint32_t)len >= G.scriptOrgSize) { vm_fatal("text string out of bounds"); return; }
			if (G.textHook) G.textHook(textSlot, msg);
			printString(textSlot, msg);
			G.pc += len + 1;
			/* v3: the defaults follow the last printed string */
			st->def.xpos = st->cur.xpos;
			st->def.ypos = st->cur.ypos;
			st->def.height = st->cur.height;
			st->def.color = st->cur.color;
			return;
		}
		default:
			vm_fatal("decodeParseString: unhandled case %d", G.opcode & 0xF);
			return;
		}
	}
	st->def = st->cur; /* saveDefault */
}

static void o_print(void) {
	G.actorToPrintStrFor = getVarOrDirectByte(PARAM_1);
	decodeParseString();
}

static void o_printEgo(void) {
	G.actorToPrintStrFor = (uint8_t)VAR(VAR_EGO);
	decodeParseString();
}

/* ---- dispatch ---- */

void executeOpcode(uint8_t op) {
	switch (dis_handler(op)) {
	case H_stopObjectCode: stopObjectCode(); break;
	case H_putActor: o_putActor(); break;
	case H_startMusic: o_startMusic(); break;
	case H_getActorRoom: o_getActorRoom(); break;
	case H_isGreaterEqual: o_isGreaterEqual(); break;
	case H_drawObject: o_drawObject(); break;
	case H_getActorElevation: o_getActorElevation(); break;
	case H_setState: o_setState(); break;
	case H_isNotEqual: o_isNotEqual(); break;
	case H_faceActor: o_faceActor(); break;
	case H_startScript: o_startScript(); break;
	case H_getVerbEntrypoint: o_getVerbEntrypoint(); break;
	case H_resourceRoutines: o_resourceRoutines(); break;
	case H_walkActorToActor: o_walkActorToActor(); break;
	case H_putActorAtObject: o_putActorAtObject(); break;
	case H_ifState: o_ifState(); break;
	case H_getObjectOwner: o_getObjectOwner(); break;
	case H_animateActor: o_animateActor(); break;
	case H_panCameraTo: o_panCameraTo(); break;
	case H_actorOps: o_actorOps(); break;
	case H_print: o_print(); break;
	case H_actorFromPos: o_actorFromPos(); break;
	case H_getRandomNr: o_getRandomNr(); break;
	case H_and: o_and(); break;
	case H_jumpRelative: o_jumpRelative(); break;
	case H_doSentence: o_doSentence(); break;
	case H_move: o_move(); break;
	case H_multiply: o_multiply(); break;
	case H_startSound: o_startSound(); break;
	case H_ifClassOfIs: o_ifClassOfIs(); break;
	case H_walkActorTo: o_walkActorTo(); break;
	case H_isActorInBox: o_isActorInBox(); break;
	case H_stopMusic: o_stopMusic(); break;
	case H_saveLoadGame: o_saveLoadGame(); break;
	case H_getActorY: o_getActorY(); break;
	case H_loadRoomWithEgo: o_loadRoomWithEgo(); break;
	case H_setVarRange: o_setVarRange(); break;
	case H_stringOps: o_stringOps(); break;
	case H_equalZero: o_equalZero(); break;
	case H_setOwnerOf: o_setOwnerOf(); break;
	case H_delayVariable: o_delayVariable(); break;
	case H_cursorCommand: o_cursorCommand(); break;
	case H_putActorInRoom: o_putActorInRoom(); break;
	case H_delay: o_delay(); break;
	case H_ifNotState: o_ifNotState(); break;
	case H_setBoxFlags: o_setBoxFlags(); break;
	case H_getInventoryCount: o_getInventoryCount(); break;
	case H_setCameraAt: o_setCameraAt(); break;
	case H_roomOps: o_roomOps(); break;
	case H_getDist: o_getDist(); break;
	case H_findObject: o_findObject(); break;
	case H_walkActorToObject: o_walkActorToObject(); break;
	case H_startObject: o_startObject(); break;
	case H_isLessEqual: o_isLessEqual(); break;
	case H_subtract: o_subtract(); break;
	case H_waitForActor: o_waitForActor(); break;
	case H_stopSound: o_stopSound(); break;
	case H_findInventory: o_findInventory(); break;
	case H_drawBox: o_drawBox(); break;
	case H_cutscene: o_cutscene(); break;
	case H_chainScript: o_chainScript(); break;
	case H_getActorX: o_getActorX(); break;
	case H_isLess: o_isLess(); break;
	case H_increment: o_increment(); break;
	case H_isEqual: o_isEqual(); break;
	case H_waitForSentence: o_waitForSentence(); break;
	case H_pickupObject: o_pickupObject(); break;
	case H_actorFollowCamera: o_actorFollowCamera(); break;
	case H_setObjectName: o_setObjectName(); break;
	case H_getActorMoving: o_getActorMoving(); break;
	case H_or: o_or(); break;
	case H_beginOverride: o_beginOverride(); break;
	case H_add: o_add(); break;
	case H_divide: o_divide(); break;
	case H_oldRoomEffect: o_oldRoomEffect(); break;
	case H_setClass: o_setClass(); break;
	case H_freezeScripts: o_freezeScripts(); break;
	case H_stopScript: o_stopScript(); break;
	case H_getActorFacing: o_getActorFacing(); break;
	case H_getClosestObjActor: o_getClosestObjActor(); break;
	case H_getStringWidth: o_getStringWidth(); break;
	case H_isScriptRunning: o_isScriptRunning(); break;
	case H_debug: o_debug(); break;
	case H_getActorWidth: o_getActorWidth(); break;
	case H_stopObjectScript: o_stopObjectScript(); break;
	case H_lights: o_lights(); break;
	case H_getActorCostume: o_getActorCostume(); break;
	case H_loadRoom: o_loadRoom(); break;
	case H_isGreater: o_isGreater(); break;
	case H_verbOps: o_verbOps(); break;
	case H_getActorWalkBox: o_getActorWalkBox(); break;
	case H_isSoundRunning: o_isSoundRunning(); break;
	case H_breakHere: breakHere(); break;
	case H_systemOps: o_systemOps(); break;
	case H_saveLoadVars: o_saveLoadVars(); break;
	case H_notEqualZero: o_notEqualZero(); break;
	case H_expression: o_expression(); break;
	case H_wait: o_wait(); break;
	case H_endCutscene: o_endCutscene(); break;
	case H_decrement: o_decrement(); break;
	case H_pseudoRoom: o_pseudoRoom(); break;
	case H_printEgo: o_printEgo(); break;
	case H_saveRestoreVerbs: o_saveRestoreVerbs(); break;
	default:
		vm_fatal("invalid opcode 0x%02X at 0x%X", op, G.pc - 1);
	}
}
