/* loomrt - SCUMM v3 (Loom DOS/EGA) bytecode decoder.
 * Operand encodings mirror ScummVM engines/scumm/script_v5.cpp (+ v4/v3
 * overrides) exactly as executed for GID_LOOM, version 3, GF_SMALL_HEADER,
 * GF_OLD_BUNDLE. GPLv2+. */
#include "disasm.h"
#include "ophandlers.h"

#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define P1 0x80
#define P2 0x40
#define P3 0x20

/* ---- handler table (v5 -> v4 overrides -> v3 overrides) ---- */

/* handler ids: ophandlers.h */

static const char *hname[H_COUNT] = {
	NULL,
	"stopObjectCode", "putActor", "startMusic", "getActorRoom", "isGreaterEqual",
	"drawObject", "getActorElevation", "setState", "isNotEqual", "faceActor",
	"startScript", "getVerbEntrypoint", "resourceRoutines", "walkActorToActor",
	"putActorAtObject", "ifState", "getObjectOwner", "animateActor", "panCameraTo",
	"actorOps", "print", "actorFromPos", "getRandomNr", "and", "jumpRelative",
	"doSentence", "move", "multiply", "startSound", "ifClassOfIs", "walkActorTo",
	"isActorInBox", "stopMusic", "saveLoadGame", "getActorY", "loadRoomWithEgo",
	"setVarRange", "stringOps", "equalZero", "setOwnerOf", "delayVariable",
	"cursorCommand", "putActorInRoom", "delay", "ifNotState", "setBoxFlags",
	"getInventoryCount", "setCameraAt", "roomOps", "getDist", "findObject",
	"walkActorToObject", "startObject", "isLessEqual", "subtract", "waitForActor",
	"stopSound", "findInventory", "drawBox", "cutscene", "chainScript", "getActorX",
	"isLess", "increment", "isEqual", "waitForSentence", "pickupObject",
	"actorFollowCamera", "setObjectName", "getActorMoving", "or", "beginOverride",
	"add", "divide", "oldRoomEffect", "setClass", "freezeScripts", "stopScript",
	"getActorFacing", "getClosestObjActor", "getStringWidth", "isScriptRunning",
	"debug", "getActorWidth", "stopObjectScript", "lights", "getActorCostume",
	"loadRoom", "isGreater", "verbOps", "getActorWalkBox", "isSoundRunning",
	"breakHere", "systemOps", "saveLoadVars", "notEqualZero", "expression",
	"wait", "endCutscene", "decrement", "pseudoRoom", "printEgo",
};

static uint8_t table[256];
static int tableReady;

static void set(int h, int n, ...) {
	va_list ap;
	va_start(ap, n);
	for (int i = 0; i < n; i++) table[va_arg(ap, int)] = (uint8_t)h;
	va_end(ap);
}

static void build_table(void) {
	/* ScummEngine_v5::setupOpcodes (o5_* names mapped to handler ids) */
	static const uint8_t v5[256] = {
		/*00*/ H_stopObjectCode, H_putActor, H_startMusic, H_getActorRoom, H_isGreaterEqual, H_drawObject, H_getActorElevation, H_setState,
		/*08*/ H_isNotEqual, H_faceActor, H_startScript, H_getVerbEntrypoint, H_resourceRoutines, H_walkActorToActor, H_putActorAtObject, 0 /*getObjectState*/,
		/*10*/ H_getObjectOwner, H_animateActor, H_panCameraTo, H_actorOps, H_print, H_actorFromPos, H_getRandomNr, H_and,
		/*18*/ H_jumpRelative, H_doSentence, H_move, H_multiply, H_startSound, H_ifClassOfIs, H_walkActorTo, H_isActorInBox,
		/*20*/ H_stopMusic, H_putActor, 0 /*getAnimCounter*/, H_getActorY, H_loadRoomWithEgo, 0 /*pickupObject v5*/, H_setVarRange, H_stringOps,
		/*28*/ H_equalZero, H_setOwnerOf, H_startScript, H_delayVariable, H_cursorCommand, H_putActorInRoom, H_delay, H_ifNotState,
		/*30*/ 0 /*matrixOps*/, H_getInventoryCount, H_setCameraAt, H_roomOps, H_getDist, H_findObject, H_walkActorToObject, H_startObject,
		/*38*/ H_isLessEqual, H_doSentence, H_subtract, 0 /*getActorScale*/, H_stopSound, H_findInventory, H_walkActorTo, H_drawBox,
		/*40*/ H_cutscene, H_putActor, H_chainScript, H_getActorX, H_isLess, H_drawObject, H_increment, H_setState,
		/*48*/ H_isEqual, H_faceActor, H_startScript, H_getVerbEntrypoint, 0 /*soundKludge*/, H_walkActorToActor, H_putActorAtObject, H_ifState,
		/*50*/ 0 /*pickupObjectOld*/, H_animateActor, H_actorFollowCamera, H_actorOps, H_setObjectName, H_actorFromPos, H_getActorMoving, H_or,
		/*58*/ H_beginOverride, H_doSentence, H_add, H_divide, H_oldRoomEffect, H_setClass, H_walkActorTo, H_isActorInBox,
		/*60*/ H_freezeScripts, H_putActor, H_stopScript, H_getActorFacing, H_loadRoomWithEgo, 0, H_getClosestObjActor, H_getStringWidth,
		/*68*/ H_isScriptRunning, H_setOwnerOf, H_startScript, H_debug, H_getActorWidth, H_putActorInRoom, H_stopObjectScript, H_ifNotState,
		/*70*/ H_lights, H_getActorCostume, H_loadRoom, H_roomOps, H_getDist, H_findObject, H_walkActorToObject, H_startObject,
		/*78*/ H_isGreater, H_doSentence, H_verbOps, H_getActorWalkBox, H_isSoundRunning, H_findInventory, H_walkActorTo, H_drawBox,
		/*80*/ H_breakHere, H_putActor, H_startMusic, H_getActorRoom, H_isGreaterEqual, H_drawObject, H_getActorElevation, H_setState,
		/*88*/ H_isNotEqual, H_faceActor, H_startScript, H_getVerbEntrypoint, H_resourceRoutines, H_walkActorToActor, H_putActorAtObject, 0,
		/*90*/ H_getObjectOwner, H_animateActor, H_panCameraTo, H_actorOps, H_print, H_actorFromPos, H_getRandomNr, H_and,
		/*98*/ H_systemOps, H_doSentence, H_move, H_multiply, H_startSound, H_ifClassOfIs, H_walkActorTo, H_isActorInBox,
		/*a0*/ H_stopObjectCode, H_putActor, 0, H_getActorY, H_loadRoomWithEgo, 0, H_setVarRange, 0 /*dummy*/,
		/*a8*/ H_notEqualZero, H_setOwnerOf, H_startScript, 0 /*saveRestoreVerbs*/, H_expression, H_putActorInRoom, H_wait, H_ifNotState,
		/*b0*/ 0, H_getInventoryCount, H_setCameraAt, H_roomOps, H_getDist, H_findObject, H_walkActorToObject, H_startObject,
		/*b8*/ H_isLessEqual, H_doSentence, H_subtract, 0, H_stopSound, H_findInventory, H_walkActorTo, H_drawBox,
		/*c0*/ H_endCutscene, H_putActor, H_chainScript, H_getActorX, H_isLess, H_drawObject, H_decrement, H_setState,
		/*c8*/ H_isEqual, H_faceActor, H_startScript, H_getVerbEntrypoint, H_pseudoRoom, H_walkActorToActor, H_putActorAtObject, H_ifState,
		/*d0*/ 0, H_animateActor, H_actorFollowCamera, H_actorOps, H_setObjectName, H_actorFromPos, H_getActorMoving, H_or,
		/*d8*/ H_printEgo, H_doSentence, H_add, H_divide, H_oldRoomEffect, H_setClass, H_walkActorTo, H_isActorInBox,
		/*e0*/ H_freezeScripts, H_putActor, H_stopScript, H_getActorFacing, H_loadRoomWithEgo, 0, H_getClosestObjActor, H_getStringWidth,
		/*e8*/ H_isScriptRunning, H_setOwnerOf, H_startScript, H_debug, H_getActorWidth, H_putActorInRoom, H_stopObjectScript, H_ifNotState,
		/*f0*/ H_lights, H_getActorCostume, H_loadRoom, H_roomOps, H_getDist, H_findObject, H_walkActorToObject, H_startObject,
		/*f8*/ H_isGreater, H_doSentence, H_verbOps, H_getActorWalkBox, H_isSoundRunning, H_findInventory, H_walkActorTo, H_drawBox,
	};
	memcpy(table, v5, sizeof(table));
	/* v5 handlers that v4 replaces but which we never decode as v5:
	 * 0x0f/0x8f getObjectState, 0x22/0xa2 getAnimCounter, 0x25.. pickupObject,
	 * 0x3b/0xbb getActorScale, 0x4c soundKludge, 0x50/0xd0 pickupObjectOld,
	 * 0xa7 dummy, 0x30/0xb0 matrixOps, 0xab saveRestoreVerbs (unchanged!). */
	table[0xab] = H_NONE; /* placeholder, restored below */

	/* ScummEngine_v4::setupOpcodes */
	set(H_drawObject, 6, 0x25, 0x45, 0x65, 0xa5, 0xc5, 0xe5);
	set(H_pickupObject, 2, 0x50, 0xd0);
	set(H_oldRoomEffect, 2, 0x5c, 0xdc);
	set(H_ifState, 4, 0x0f, 0x4f, 0x8f, 0xcf);
	set(H_ifNotState, 4, 0x2f, 0x6f, 0xaf, 0xef);
	set(H_saveLoadVars, 1, 0xa7);
	set(H_saveLoadGame, 2, 0x22, 0xa2);
	table[0x3b] = table[0x4c] = table[0xbb] = H_NONE;

	/* ScummEngine_v3::setupOpcodes (non-PCE) */
	set(H_setBoxFlags, 2, 0x30, 0xb0);
	set(H_waitForActor, 2, 0x3b, 0xbb);
	set(H_waitForSentence, 1, 0x4c);
	tableReady = 1;
}

int dis_handler(uint8_t op) {
	if (!tableReady) build_table();
	return op == 0xab ? H_COUNT : table[op];
}

/* saveRestoreVerbs (0xab) is kept from v5; it has its own handler below. */
static const char *name_of(int h) { return h == H_saveRestoreVerbs ? "saveRestoreVerbs" : hname[h]; }

const char *dis_opcode_name(uint8_t op) {
	if (!tableReady) build_table();
	if (op == 0xab) return "saveRestoreVerbs";
	return hname[table[op]];
}

/* ---- decoder state ---- */

typedef struct {
	const uint8_t *code;
	uint32_t len, pc, start;
	char *out;
	size_t outLen, outPos;
	DisInsn *ins;
	jmp_buf fail;
	char *err;
	size_t errLen;
} D;

static void emit(D *d, const char *fmt, ...) {
	if (!d->out || d->outPos >= d->outLen) return;
	va_list ap;
	va_start(ap, fmt);
	int n = vsnprintf(d->out + d->outPos, d->outLen - d->outPos, fmt, ap);
	va_end(ap);
	if (n > 0) d->outPos += (size_t)n;
	if (d->outPos >= d->outLen) d->outPos = d->outLen - 1;
}

static void fail(D *d, const char *fmt, ...) {
	if (d->err && d->errLen) {
		va_list ap;
		va_start(ap, fmt);
		vsnprintf(d->err, d->errLen, fmt, ap);
		va_end(ap);
	}
	longjmp(d->fail, 1);
}

static void key(D *d, const char *fmt, ...) {
	DisInsn *in = d->ins;
	char k[40];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(k, sizeof(k), fmt, ap);
	va_end(ap);
	for (int i = 0; i < in->numKeys; i++)
		if (!strcmp(in->keys[i], k)) return;
	if (in->numKeys < (int)(sizeof(in->keys) / sizeof(in->keys[0])))
		strcpy(in->keys[in->numKeys++], k);
}

static void ref(D *d, char type, int id) {
	if (id < 0) return;   /* came from a variable */
	DisInsn *in = d->ins;
	if (in->numRefs < 8) { in->refs[in->numRefs].type = type; in->refs[in->numRefs].id = id; in->numRefs++; }
}

static void warn(D *d, const char *fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(d->ins->warnText, sizeof(d->ins->warnText), fmt, ap);
	va_end(ap);
	d->ins->warn = 1;
}

static int u8(D *d) {
	if (d->pc >= d->len) fail(d, "read past end at 0x%04x", d->pc);
	return d->code[d->pc++];
}
static int u16(D *d) { int a = u8(d); return a | (u8(d) << 8); }
static int s16(D *d) { return (int16_t)u16(d); }

/* readVar() encoding for version <= 5, v3 bit-variable packing */
static void varname(D *d, int var) {
	if (var & 0x2000) {
		int a = u16(d);
		var &= ~0x2000;
		if (var & 0x8000) emit(d, "Bit[%d.%d", (var >> 4) & 0xFF, var & 0xF);
		else if (var & 0x4000) emit(d, "Local[%d", var & 0xFFF);
		else emit(d, "Var[%d", var & 0xFFF);
		if (a & 0x2000) {
			emit(d, " + ");
			varname(d, a & ~0x2000);
		} else {
			emit(d, " + %d", a & 0xFFF);
		}
		emit(d, "]");
		return;
	}
	if (var & 0x8000) emit(d, "Bit[%d.%d]", (var >> 4) & 0xFF, var & 0xF);
	else if (var & 0x4000) emit(d, "Local[%d]", var & 0xFFF);
	else emit(d, "Var[%d]", var & 0xFFF);
}
static void V(D *d) { varname(d, u16(d)); }           /* getVar / getResultPos */
static int B(D *d, int op, int mask) {                /* getVarOrDirectByte */
	if (op & mask) { V(d); return -1; }
	int v = u8(d); emit(d, "%d", v); return v;
}
static int W(D *d, int op, int mask) {                /* getVarOrDirectWord */
	if (op & mask) { V(d); return -0x10000; }
	int v = s16(d); emit(d, "%d", v); return v;
}
static void C(D *d) { emit(d, ", "); }
static void RES(D *d) { V(d); emit(d, " = "); }

/* resStrLen() for v3: 0xFF escape + code; codes other than 1,2,3,8 take 2 more bytes */
static void STR(D *d, int escapes) {
	emit(d, "\"");
	for (;;) {
		int c = u8(d);
		if (c == 0) break;
		if (escapes && c == 0xFF) {
			int code = u8(d);
			if (code != 1 && code != 2 && code != 3 && code != 8) {
				int a = u8(d), b = u8(d);
				emit(d, "\\xFF<%d:%d>", code, a | (b << 8));
			} else {
				emit(d, "\\xFF<%d>", code);
			}
			continue;
		}
		if (c >= 32 && c < 127 && c != '"' && c != '\\') emit(d, "%c", c);
		else emit(d, "\\x%02X", c);
	}
	emit(d, "\"");
}

static void VARARGS(D *d) {                            /* getWordVararg */
	emit(d, "[");
	int first = 1;
	int sub;
	while ((sub = u8(d)) != 0xFF) {
		if (!first) C(d);
		first = 0;
		W(d, sub, P1);
	}
	emit(d, "]");
}

static void JUMP(D *d) {
	int off = s16(d);
	d->ins->hasJump = 1;
	d->ins->jumpTarget = (uint32_t)((int32_t)d->pc + off);
	emit(d, " goto %04X", d->ins->jumpTarget);
}

static void decode_one(D *d);

static void decodeParseString(D *d) {
	int sub;
	while ((sub = u8(d)) != 0xFF) {
		switch (sub & 0xF) {
		case 0: key(d, "print/SO_AT"); emit(d, " at("); W(d, sub, P1); C(d); W(d, sub, P2); emit(d, ")"); break;
		case 1: key(d, "print/SO_COLOR"); emit(d, " color("); B(d, sub, P1); emit(d, ")"); break;
		case 2: key(d, "print/SO_CLIPPED"); emit(d, " clipped("); W(d, sub, P1); emit(d, ")"); break;
		case 3: key(d, "print/SO_ERASE"); emit(d, " erase("); W(d, sub, P1); C(d); W(d, sub, P2); emit(d, ")"); break;
		case 4: key(d, "print/SO_CENTER"); emit(d, " center"); break;
		case 6: key(d, "print/SO_HEIGHT_v3"); emit(d, " height("); W(d, sub, P1); emit(d, ")"); break;
		case 7: key(d, "print/SO_OVERHEAD"); emit(d, " overhead"); break;
		case 8: key(d, "print/SO_SAY_VOICE"); emit(d, " voice("); W(d, sub, P1); C(d); W(d, sub, P2); emit(d, ")"); break;
		case 15: key(d, "print/SO_TEXTSTRING"); emit(d, " text("); STR(d, 1); emit(d, ")"); return;
		default: fail(d, "print: unknown subop %d", sub & 0xF);
		}
	}
}

static void actorOps(D *d, int op) {
	static const uint8_t conv[20] = { 1, 0, 0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 20 };
	static const char *names[24] = {
		"dummy", "SO_COSTUME", "SO_STEP_DIST", "SO_SOUND", "SO_WALK_ANIMATION",
		"SO_TALK_ANIMATION", "SO_STAND_ANIMATION", "SO_ANIMATION", "SO_DEFAULT",
		"SO_ELEVATION", "SO_ANIMATION_DEFAULT", "SO_PALETTE", "SO_TALK_COLOR",
		"SO_ACTOR_NAME", "SO_INIT_ANIMATION", "?15", "SO_ACTOR_WIDTH", "SO_ACTOR_SCALE",
		"SO_NEVER_ZCLIP", "SO_ALWAYS_ZCLIP", "SO_IGNORE_BOXES", "SO_FOLLOW_BOXES",
		"SO_ANIMATION_SPEED", "SO_SHADOW" };
	emit(d, "actorOps("); B(d, op, P1); emit(d, ")");
	int raw;
	while ((raw = u8(d)) != 0xFF) {
		int lo = raw & 0x1F;
		if (lo < 1 || lo > 20) fail(d, "actorOps: raw subop %d outside GF_SMALL_HEADER convert table", lo);
		int sub = (raw & 0xE0) | conv[lo - 1];   /* GF_SMALL_HEADER conversion */
		int s = sub & 0x1F;
		if (s > 23) fail(d, "actorOps: subop %d", s);
		key(d, "actorOps/%s", names[s]);
		emit(d, " %s(", names[s]);
		switch (s) {
		case 1: ref(d, 'c', B(d, sub, P1)); break;
		case 0: case 3: case 4: case 6: case 12: case 14: case 16: case 19: case 22: case 23:
			B(d, sub, P1); break;
		case 2: case 5: case 11: case 17:   /* 17: v3 reads two (version != 4) */
			B(d, sub, P1); C(d); B(d, sub, P2); break;
		case 7: B(d, sub, P1); C(d); B(d, sub, P2); C(d); B(d, sub, P3); break;
		case 9: W(d, sub, P1); break;
		case 13: STR(d, 1); break;
		case 8: case 10: case 18: case 20: case 21: break;
		default: fail(d, "actorOps: unhandled subop %d", s);
		}
		emit(d, ")");
	}
}

static void roomOps(D *d, int op) {
	static const char *names[17] = { "?0", "SO_ROOM_SCROLL", "SO_ROOM_COLOR", "SO_ROOM_SCREEN",
		"SO_ROOM_PALETTE", "SO_ROOM_SHAKE_ON", "SO_ROOM_SHAKE_OFF", "SO_ROOM_SCALE",
		"SO_ROOM_INTENSITY", "SO_ROOM_SAVEGAME", "SO_ROOM_FADE", "SO_RGB_ROOM_INTENSITY",
		"SO_ROOM_SHADOW", "SO_SAVE_STRING", "SO_LOAD_STRING", "SO_ROOM_TRANSFORM", "SO_CYCLE_SPEED" };
	/* v3 (non-PCE): two word params precede the sub-opcode */
	emit(d, "roomOps(");
	W(d, op, P1); C(d); W(d, op, P2);
	int sub = u8(d);
	int s = sub & 0x1F;
	if (s < 1 || s > 16) fail(d, "roomOps: subop %d", s);
	key(d, "roomOps/%s", names[s]);
	emit(d, ") %s(", names[s]);
	switch (s) {
	case 1: case 2: case 3: case 4: case 5: case 6: break;
	case 7: B(d, sub, P1); C(d); B(d, sub, P2);
		sub = u8(d); C(d); B(d, sub, P1); C(d); B(d, sub, P2);
		sub = u8(d); C(d); B(d, sub, P2); break;
	case 8: B(d, sub, P1); C(d); B(d, sub, P2); C(d); B(d, sub, P3); break;
	case 9: B(d, sub, P1); C(d); B(d, sub, P2); break;
	case 10: W(d, sub, P1); break;
	case 11: case 12:
		W(d, sub, P1); C(d); W(d, sub, P2); C(d); W(d, sub, P3);
		sub = u8(d); C(d); B(d, sub, P1); C(d); B(d, sub, P2); break;
	case 13: case 14: B(d, sub, P1); C(d); STR(d, 0); break;
	case 15: B(d, sub, P1);
		sub = u8(d); C(d); B(d, sub, P1); C(d); B(d, sub, P2);
		sub = u8(d); C(d); B(d, sub, P1); break;
	case 16: B(d, sub, P1); C(d); B(d, sub, P2); break;
	}
	emit(d, ")");
}

static void verbOps(D *d, int op) {
	emit(d, "verbOps("); B(d, op, P1); emit(d, ")");
	int sub;
	while ((sub = u8(d)) != 0xFF) {
		int s = sub & 0x1F;
		switch (s) {
		case 1: key(d, "verbOps/SO_VERB_IMAGE"); emit(d, " image("); W(d, sub, P1); emit(d, ")"); break;
		case 2: key(d, "verbOps/SO_VERB_NAME"); emit(d, " name("); STR(d, 1); emit(d, ")"); break;
		case 3: key(d, "verbOps/SO_VERB_COLOR"); emit(d, " color("); B(d, sub, P1); emit(d, ")"); break;
		case 4: key(d, "verbOps/SO_VERB_HICOLOR"); emit(d, " hicolor("); B(d, sub, P1); emit(d, ")"); break;
		case 5: key(d, "verbOps/SO_VERB_AT"); emit(d, " at("); W(d, sub, P1); C(d); W(d, sub, P2); emit(d, ")"); break;
		case 6: key(d, "verbOps/SO_VERB_ON"); emit(d, " on"); break;
		case 7: key(d, "verbOps/SO_VERB_OFF"); emit(d, " off"); break;
		case 8: key(d, "verbOps/SO_VERB_DELETE"); emit(d, " delete"); break;
		case 9: key(d, "verbOps/SO_VERB_NEW"); emit(d, " new"); break;
		case 16: key(d, "verbOps/SO_VERB_DIMCOLOR"); emit(d, " dimcolor("); B(d, sub, P1); emit(d, ")"); break;
		case 17: key(d, "verbOps/SO_VERB_DIM"); emit(d, " dim"); break;
		case 18: key(d, "verbOps/SO_VERB_KEY"); emit(d, " key("); B(d, sub, P1); emit(d, ")"); break;
		case 19: key(d, "verbOps/SO_VERB_CENTER"); emit(d, " center"); break;
		case 20: key(d, "verbOps/SO_VERB_NAME_STR"); emit(d, " namestr("); W(d, sub, P1); emit(d, ")"); break;
		case 22: key(d, "verbOps/SO_VERB_ASSIGN_OBJECT"); emit(d, " assignObject("); W(d, sub, P1); C(d); B(d, sub, P2); emit(d, ")"); break;
		case 23: key(d, "verbOps/SO_VERB_BACKCOLOR"); emit(d, " bkcolor("); B(d, sub, P1); emit(d, ")"); break;
		default: fail(d, "verbOps: subop %d", s);
		}
	}
}

static void decode_one(D *d) {
	DisInsn *in = d->ins;
	int op = u8(d);
	int h = (op == 0xab) ? H_saveRestoreVerbs : table[op];
	if (h == H_NONE) fail(d, "unknown opcode 0x%02X at 0x%04X", op, d->pc - 1);
	if (in->name == NULL) { in->opcode = (uint8_t)op; in->name = name_of(h); }
	key(d, "%s", name_of(h));
	int sub, v;

	switch (h) {
	case H_saveRestoreVerbs:
		sub = u8(d);
		emit(d, "saveRestoreVerbs.%d(", sub); B(d, sub, P1); C(d); B(d, sub, P2); C(d); B(d, sub, P3); emit(d, ")");
		key(d, "saveRestoreVerbs/%d", sub);
		break;
	case H_stopObjectCode: emit(d, "stopObjectCode()"); in->endsFlow = 1; break;
	case H_breakHere: emit(d, "breakHere()"); break;
	case H_stopMusic: emit(d, "stopMusic()"); break;
	case H_endCutscene: emit(d, "endCutscene()"); break;
	case H_waitForSentence: emit(d, "waitForSentence()"); break;

	case H_putActor: case H_walkActorTo:
		emit(d, "%s(", name_of(h)); B(d, op, P1); C(d); W(d, op, P2); C(d); W(d, op, P3); emit(d, ")"); break;
	case H_drawObject:   /* GF_SMALL_HEADER: obj, xpos, ypos */
		emit(d, "drawObject("); W(d, op, P1); C(d); W(d, op, P2); C(d); W(d, op, P3); emit(d, ")"); break;

	case H_startMusic: case H_startSound: case H_stopSound:
		emit(d, "%s(", name_of(h)); ref(d, 'S', B(d, op, P1)); emit(d, ")"); break;
	case H_loadRoom:
		emit(d, "%s(", name_of(h)); ref(d, 'r', B(d, op, P1)); emit(d, ")"); break;
	case H_freezeScripts: case H_stopScript: case H_actorFollowCamera: case H_waitForActor:
		emit(d, "%s(", name_of(h)); B(d, op, P1); emit(d, ")"); break;

	case H_getActorRoom: case H_getActorElevation: case H_getRandomNr: case H_saveLoadGame:
	case H_getInventoryCount: case H_getActorMoving: case H_getActorFacing: case H_getStringWidth:
	case H_isScriptRunning: case H_getActorWidth: case H_getActorCostume: case H_getActorWalkBox:
	case H_isSoundRunning:
		RES(d); emit(d, "%s(", name_of(h)); B(d, op, P1); emit(d, ")"); break;

	case H_getObjectOwner: case H_getActorY: case H_getActorX: case H_getClosestObjActor:
		RES(d); emit(d, "%s(", name_of(h)); W(d, op, P1); emit(d, ")"); break;

	case H_move: RES(d); W(d, op, P1); break;
	case H_and: case H_or: case H_add: case H_subtract: case H_multiply: case H_divide: {
		static const char *sym[] = { "&", "|", "+", "-", "*", "/" };
		int i = h == H_and ? 0 : h == H_or ? 1 : h == H_add ? 2 : h == H_subtract ? 3 : h == H_multiply ? 4 : 5;
		V(d); emit(d, " %s= ", sym[i]); W(d, op, P1); break;
	}
	case H_increment: V(d); emit(d, "++"); break;
	case H_decrement: V(d); emit(d, "--"); break;

	case H_isGreaterEqual: case H_isNotEqual: case H_isLessEqual: case H_isLess:
	case H_isEqual: case H_isGreater: {
		emit(d, "unless ("); V(d);
		const char *s = h == H_isGreaterEqual ? "<=" : h == H_isNotEqual ? "!=" : h == H_isLessEqual ? ">=" :
		                h == H_isLess ? ">" : h == H_isEqual ? "==" : "<";
		/* ScummVM: jumpRelative(b OP a) where a = var, b = operand */
		emit(d, " %s ", s); W(d, op, P1); emit(d, ")"); JUMP(d); break;
	}
	case H_equalZero: emit(d, "unless (!"); V(d); emit(d, ")"); JUMP(d); break;
	case H_notEqualZero: emit(d, "unless ("); V(d); emit(d, ")"); JUMP(d); break;
	case H_jumpRelative: emit(d, "jump"); JUMP(d); in->endsFlow = 1; break;

	case H_setState: case H_setOwnerOf: case H_pickupObject:
		emit(d, "%s(", name_of(h)); W(d, op, P1);
		if (h != H_pickupObject) { C(d); B(d, op, P2); }
		emit(d, ")"); break;
	case H_ifState: case H_ifNotState:
		emit(d, "unless (%s(", name_of(h)); W(d, op, P1); C(d); B(d, op, P2); emit(d, "))"); JUMP(d); break;

	case H_faceActor: case H_putActorAtObject: case H_walkActorToObject:
		emit(d, "%s(", name_of(h)); B(d, op, P1); C(d); W(d, op, P2); emit(d, ")"); break;
	case H_animateActor: case H_putActorInRoom:
		emit(d, "%s(", name_of(h)); B(d, op, P1); C(d); B(d, op, P2); emit(d, ")"); break;
	case H_isActorInBox:
		emit(d, "unless (isActorInBox("); B(d, op, P1); C(d); B(d, op, P2); emit(d, "))"); JUMP(d); break;
	case H_findObject: case H_findInventory:
		RES(d); emit(d, "%s(", name_of(h)); B(d, op, P1); C(d); B(d, op, P2); emit(d, ")"); break;
	case H_getVerbEntrypoint: case H_actorFromPos: case H_getDist:
		RES(d); emit(d, "%s(", name_of(h)); W(d, op, P1); C(d); W(d, op, P2); emit(d, ")"); break;
	case H_panCameraTo: case H_setCameraAt: case H_debug: case H_stopObjectScript:
		emit(d, "%s(", name_of(h)); W(d, op, P1); emit(d, ")"); break;

	case H_startScript:
		emit(d, "startScript%s%s(", (op & 0x20) ? "[freezeRes]" : "", (op & 0x40) ? "[recursive]" : "");
		v = B(d, op, P1); C(d); VARARGS(d); emit(d, ")");
		if (v >= 0 && v < 200) ref(d, 's', v);
		break;
	case H_chainScript:
		emit(d, "chainScript("); v = B(d, op, P1); if (v >= 0 && v < 200) ref(d, 's', v); C(d); VARARGS(d); emit(d, ")"); in->endsFlow = 1; break;
	case H_startObject:
		emit(d, "startObject("); W(d, op, P1); C(d); B(d, op, P2); C(d); VARARGS(d); emit(d, ")"); break;
	case H_cutscene: emit(d, "cutscene("); VARARGS(d); emit(d, ")"); break;
	case H_setClass:
		emit(d, "setClass("); W(d, op, P1); C(d); VARARGS(d); emit(d, ")"); break;
	case H_ifClassOfIs:
		emit(d, "unless (ifClassOfIs("); W(d, op, P1); C(d); VARARGS(d); emit(d, "))"); JUMP(d); break;

	case H_resourceRoutines: {
		static const char *rn[21] = { "?", "loadScript", "loadSound", "loadCostume", "loadRoom",
			"nukeScript", "nukeSound", "nukeCostume", "nukeRoom", "lockScript", "lockSound",
			"lockCostume", "lockRoom", "unlockScript", "unlockSound", "unlockCostume", "unlockRoom",
			"clearHeap", "loadCharset", "nukeCharset", "loadObject" };
		sub = u8(d);
		int s = sub & 0x3F;
		if (s < 1 || (s > 20 && s != 32 && s != 33 && s != 35 && s != 36 && s != 37))
			fail(d, "resourceRoutines: subop %d", s);
		key(d, "resourceRoutines/%s", s <= 20 ? rn[s] : "towns");
		emit(d, "resourceRoutines.%s(", s <= 20 ? rn[s] : "towns");
		if (sub != 17) {
			v = B(d, sub, P1);
			static const char rt[21] = { 0, 's', 'S', 'c', 'r', 0, 0, 0, 0, 's', 'S', 'c', 'r', 's', 'S', 'c', 'r', 0, 0, 0, 0 };
			if (s <= 20 && rt[s] && !(rt[s] == 's' && v >= 200)) ref(d, rt[s], v);
		}
		if (s == 20) { C(d); W(d, sub, P2); }
		else if (s == 35 || s == 37) { C(d); B(d, sub, P2); }
		else if (s == 36) { C(d); B(d, sub, P2); C(d); emit(d, "%d", u8(d)); }
		emit(d, ")");
		break;
	}
	case H_walkActorToActor:
		emit(d, "walkActorToActor("); B(d, op, P1); C(d); B(d, op, P2); C(d); emit(d, "%d)", u8(d)); break;
	case H_actorOps: actorOps(d, op); break;
	case H_print: emit(d, "print("); B(d, op, P1); emit(d, ")"); decodeParseString(d); break;
	case H_printEgo: emit(d, "printEgo()"); decodeParseString(d); break;

	case H_doSentence:
		emit(d, "doSentence(");
		v = B(d, op, P1);
		if (v == 0xFE) { emit(d, ") [stop]"); key(d, "doSentence/stop"); break; }
		if (v == -1) warn(d, "doSentence verb from variable: assumes != 0xFE");
		C(d); W(d, op, P2); C(d); W(d, op, P3); emit(d, ")"); break;

	case H_loadRoomWithEgo:
		emit(d, "loadRoomWithEgo("); W(d, op, P1); C(d); ref(d, 'r', B(d, op, P2));
		emit(d, ", %d", s16(d)); emit(d, ", %d)", s16(d)); break;
	case H_setVarRange: {
		V(d); int n = u8(d);
		emit(d, " = setVarRange[%d](", n);
		for (int i = 0; i < n; i++) {
			if (i) C(d);
			emit(d, "%d", (op & 0x80) ? s16(d) : u8(d));
		}
		emit(d, ")");
		if (n == 0) fail(d, "setVarRange with count 0 (do-while would wrap)");
		break;
	}
	case H_stringOps:
		sub = u8(d);
		switch (sub & 0x1F) {
		case 1: key(d, "stringOps/load"); emit(d, "stringOps.load("); B(d, sub, P1); C(d); STR(d, 1); emit(d, ")"); break;
		case 2: key(d, "stringOps/copy"); emit(d, "stringOps.copy("); B(d, sub, P1); C(d); B(d, sub, P2); emit(d, ")"); break;
		case 3: key(d, "stringOps/setChar"); emit(d, "stringOps.setChar("); B(d, sub, P1); C(d); B(d, sub, P2); C(d); B(d, sub, P3); emit(d, ")"); break;
		case 4: key(d, "stringOps/getChar"); RES(d); emit(d, "stringOps.getChar("); B(d, sub, P1); C(d); B(d, sub, P2); emit(d, ")"); break;
		case 5: key(d, "stringOps/create"); emit(d, "stringOps.create("); B(d, sub, P1); C(d); B(d, sub, P2); emit(d, ")"); break;
		default: key(d, "stringOps/ignored%d", sub & 0x1F); emit(d, "stringOps.%d()", sub & 0x1F); break;
		}
		break;
	case H_delayVariable: emit(d, "delayVariable("); V(d); emit(d, ")"); break;
	case H_delay: { int a = u8(d), b = u8(d), c = u8(d); emit(d, "delay(%d)", a | (b << 8) | (c << 16)); break; }

	case H_cursorCommand:
		sub = u8(d);
		switch (sub & 0x1F) {
		case 1: case 2: case 3: case 4: case 5: case 6: case 7: case 8: {
			static const char *cn[9] = { "", "cursorOn", "cursorOff", "userputOn", "userputOff",
				"cursorSoftOn", "cursorSoftOff", "userputSoftOn", "userputSoftOff" };
			key(d, "cursorCommand/%s", cn[sub & 0x1F]); emit(d, "cursorCommand.%s()", cn[sub & 0x1F]); break;
		}
		case 10: key(d, "cursorCommand/cursorImage"); emit(d, "cursorCommand.cursorImage("); B(d, sub, P1); C(d); B(d, sub, P2); emit(d, ")"); break;
		case 11: key(d, "cursorCommand/cursorHotspot"); emit(d, "cursorCommand.cursorHotspot("); B(d, sub, P1); C(d); B(d, sub, P2); C(d); B(d, sub, P3); emit(d, ")"); break;
		case 12: key(d, "cursorCommand/cursorSet"); emit(d, "cursorCommand.cursorSet("); B(d, sub, P1); emit(d, ")"); break;
		case 13: key(d, "cursorCommand/charsetSet"); emit(d, "cursorCommand.charsetSet("); B(d, sub, P1); emit(d, ")"); break;
		case 14: key(d, "cursorCommand/unk14_v3"); emit(d, "cursorCommand.unk14("); B(d, sub, P1); C(d); B(d, sub, P2); emit(d, ")"); break;
		default: key(d, "cursorCommand/ignored%d", sub & 0x1F); emit(d, "cursorCommand.%d()", sub & 0x1F); break;
		}
		break;
	case H_setBoxFlags: emit(d, "setBoxFlags("); B(d, op, P1); emit(d, ", %d)", u8(d)); break;
	case H_roomOps: roomOps(d, op); break;
	case H_drawBox:
		emit(d, "drawBox("); W(d, op, P1); C(d); W(d, op, P2);
		sub = u8(d); C(d); W(d, sub, P1); C(d); W(d, sub, P2); C(d); B(d, sub, P3); emit(d, ")"); break;
	case H_setObjectName: emit(d, "setObjectName("); W(d, op, P1); C(d); STR(d, 1); emit(d, ")"); break;
	case H_beginOverride: v = u8(d); emit(d, v ? "beginOverride()" : "endOverride()"); key(d, v ? "override/begin" : "override/end"); break;
	case H_oldRoomEffect:
		sub = u8(d); emit(d, "oldRoomEffect.%d(", sub & 0x1F);
		if ((sub & 0x1F) == 3) W(d, sub, P1);
		key(d, "oldRoomEffect/%d", sub & 0x1F);
		emit(d, ")"); break;
	case H_lights:
		emit(d, "lights("); B(d, op, P1); { int b = u8(d), c = u8(d); emit(d, ", %d, %d)", b, c); key(d, "lights/%d", c); } break;
	case H_verbOps: verbOps(d, op); break;
	case H_systemOps: v = u8(d); emit(d, "systemOps(%d)", v); key(d, "systemOps/%d", v); break;
	case H_saveLoadVars: {
		int dir = u8(d);
		emit(d, "saveLoadVars.%s(", dir == 1 ? "save" : "load");
		key(d, "saveLoadVars/%s", dir == 1 ? "save" : "load");
		while ((sub = u8(d)) != 0) {
			int s = sub & 0x1F;
			key(d, "saveLoadVars/sub%d", s);
			if (s == 1) { emit(d, " vars("); V(d); C(d); V(d); emit(d, ")"); }
			else if (s == 2) { emit(d, " strings("); B(d, sub, P1); C(d); B(d, sub, P2); emit(d, ")"); }
			else if (s == 3) { emit(d, " open("); STR(d, 1); emit(d, ")"); }
			else if (s == 4 || s == 0x1F) { emit(d, s == 4 ? " end4" : " close"); break; }
		}
		emit(d, ")");
		break;
	}
	case H_expression:
		RES(d); emit(d, "expr(");
		while ((sub = u8(d)) != 0xFF) {
			switch (sub & 0x1F) {
			case 1: W(d, sub, P1); emit(d, " "); break;
			case 2: emit(d, "+ "); break;
			case 3: emit(d, "- "); break;
			case 4: emit(d, "* "); break;
			case 5: emit(d, "/ "); break;
			case 6: emit(d, "{"); key(d, "expression/nested"); decode_one(d); emit(d, "} "); break;
			default: emit(d, "?%d ", sub & 0x1F); break;
			}
		}
		emit(d, ")");
		break;
	case H_wait:
		sub = u8(d);
		switch (sub & 0x1F) {
		case 1: key(d, "wait/forActor"); emit(d, "wait.forActor("); B(d, sub, P1); emit(d, ")"); break;
		case 2: key(d, "wait/forMessage"); emit(d, "wait.forMessage()"); break;
		case 3: key(d, "wait/forCamera"); emit(d, "wait.forCamera()"); break;
		case 4: key(d, "wait/forSentence"); emit(d, "wait.forSentence()"); break;
		default: fail(d, "wait: subop %d", sub & 0x1F);
		}
		break;
	case H_pseudoRoom: {
		int i = u8(d), j;
		emit(d, "pseudoRoom(%d", i);
		while ((j = u8(d)) != 0) emit(d, ", %d", j);
		emit(d, ")");
		break;
	}
	default:
		fail(d, "no decoder for %s", name_of(h));
	}
}

int dis_decode(const uint8_t *code, uint32_t codeLen, uint32_t pc, DisInsn *ins,
               char *text, size_t textLen, char *errText, size_t errLen) {
	if (!tableReady) build_table();
	D d;
	memset(&d, 0, sizeof(d));
	memset(ins, 0, sizeof(*ins));
	d.code = code;
	d.len = codeLen;
	d.pc = d.start = pc;
	d.out = text;
	d.outLen = textLen;
	d.ins = ins;
	d.err = errText;
	d.errLen = errLen;
	if (text && textLen) text[0] = 0;
	if (errText && errLen) errText[0] = 0;
	if (setjmp(d.fail)) return -1;
	decode_one(&d);
	ins->len = (int)(d.pc - pc);
	return ins->len;
}
