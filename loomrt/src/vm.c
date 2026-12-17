/* loomrt - script VM core: slots, variables, scheduler, cutscenes.
 * Port of ScummVM engines/scumm/script.cpp for the Loom DOS/EGA (v3old) path.
 * GPLv2+. */
#include "vm_internal.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

Engine G;

void vm_fatal(const char *fmt, ...) {
	if (G.fatal) return;
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(G.fatalMsg, sizeof(G.fatalMsg), fmt, ap);
	va_end(ap);
	G.fatal = 1;
	fprintf(stderr, "loomrt: fatal: %s (script slot %d, number %d, pc 0x%X, room %d)\n", G.fatalMsg,
	        G.currentScript, G.currentScript != 0xFF ? G.slot[G.currentScript].number : -1, G.pc, G.currentRoom);
	/* stop everything that is executing */
	G.currentScript = 0xFF;
}

/* ---- fetch ---- */

uint8_t fetchScriptByte(void) {
	if (G.fatal || !G.scriptOrg || G.pc >= G.scriptOrgSize) {
		vm_fatal("script read out of bounds");
		return 0xFF;
	}
	return G.scriptOrg[G.pc++];
}

unsigned fetchScriptWord(void) {
	unsigned a = fetchScriptByte();
	return a | (fetchScriptByte() << 8);
}

int fetchScriptWordSigned(void) {
	return (int16_t)fetchScriptWord();
}

/* ---- variables (readVar / writeVar, v3 bit variables) ---- */

/* the highest variable and local variable used (loomrun --maxima) */
unsigned vm_maxVar, vm_maxLocal;

int vm_read_var(unsigned var) {
	if (var & 0x2000) {
		unsigned a = fetchScriptWord();
		if (a & 0x2000)
			var += vm_read_var(a & ~0x2000);
		else
			var += a & 0xFFF;
		var &= ~0x2000;
	}
	if (!(var & 0xF000)) {
		if (var >= NUM_VARS) { vm_fatal("variable %u out of range (read)", var); return 0; }
		if (var > vm_maxVar) vm_maxVar = var;
		return G.vars[var];
	}
	if (var & 0x8000) {
		int bit = var & 0xF;
		var = (var >> 4) & 0xFF;
		if (var >= NUM_VARS) { vm_fatal("bit variable out of range"); return 0; }
		if (var > vm_maxVar) vm_maxVar = var;
		return (G.vars[var] & (1 << bit)) ? 1 : 0;
	}
	if (var & 0x4000) {
		var &= 0xFFF;
		if (var > 20 || G.currentScript == 0xFF) { vm_fatal("local variable %u out of range (read)", var); return 0; }
		if (var > vm_maxLocal) vm_maxLocal = var;
		return G.localvar[G.currentScript][var];
	}
	vm_fatal("illegal varbits (r) %u", var);
	return -1;
}

void vm_write_var(unsigned var, int value) {
	if (!(var & 0xF000)) {
		if (var >= NUM_VARS) { vm_fatal("variable %u out of range (write)", var); return; }
		/* ScummVM maps VAR_CHARINC writes to its talk-speed setting; the value itself is kept. */
		if (var > vm_maxVar) vm_maxVar = var;
		G.vars[var] = value;
		return;
	}
	if (var & 0x8000) {
		int bit = var & 0xF;
		var = (var >> 4) & 0xFF;
		if (var > vm_maxVar) vm_maxVar = var;
		if (value)
			G.vars[var] |= (1 << bit);
		else
			G.vars[var] &= ~(1 << bit);
		return;
	}
	if (var & 0x4000) {
		var &= 0xFFF;
		if (var > 20 || G.currentScript == 0xFF) { vm_fatal("local variable %u out of range (write)", var); return; }
		if (var > vm_maxLocal) vm_maxLocal = var;
		G.localvar[G.currentScript][var] = value;
		return;
	}
	vm_fatal("illegal varbits (w) %u", var);
}

/* ---- script base addresses ---- */

static void initializeLocals(int slot, const int *vars) {
	for (int i = 0; i < NUM_SCRIPT_LOCAL; i++)
		G.localvar[slot][i] = vars ? vars[i] : 0;
}

void getScriptBaseAddress(void) {
	if (G.currentScript == 0xFF) return;
	ScriptSlot *ss = &G.slot[G.currentScript];
	uint32_t size = 0;
	switch (ss->where) {
	case WIO_LOCAL:
	case WIO_ROOM:
		G.scriptOrg = G.ri.p;
		G.scriptOrgSize = G.ri.size;
		break;
	case WIO_GLOBAL:
		G.scriptOrg = res_get(&G.res, RT_SCRIPT, ss->number, &size);
		G.scriptOrgSize = size;
		if (!G.scriptOrg) vm_fatal("global script %d not available", ss->number);
		break;
	default:
		vm_fatal("bad script type %d (inventory/flobject scripts are not used by Loom)", ss->where);
		break;
	}
}

static void resetScriptPointer(void) {
	if (G.currentScript == 0xFF) return;
	G.pc = G.slot[G.currentScript].offs;
}

void updateScriptPtr(void) {
	if (G.currentScript == 0xFF) return;
	G.slot[G.currentScript].offs = G.pc;
}

/* ---- running scripts ---- */

int getScriptSlot(void) {
	for (int i = 1; i < NUM_SCRIPT_SLOT; i++)
		if (G.slot[i].status == ssDead) return i;
	vm_fatal("too many scripts running");
	return 1;
}

void executeScript(void) {
	while (G.currentScript != 0xFF && !G.fatal) {
		G.opcode = fetchScriptByte();
		G.slot[G.currentScript].didexec = 1;
		if (G.opHook) G.opHook(G.currentScript, G.slot[G.currentScript].number, G.pc - 1, G.opcode);
		executeOpcode(G.opcode);
	}
}

void runScriptNested(int script) {
	updateScriptPtr();
	if (G.numNestedScripts >= MAX_NEST) { vm_fatal("too many nested scripts"); return; }
	NestedScript *nest = &G.nest[G.numNestedScripts];
	if (G.currentScript == 0xFF) {
		nest->number = 0;
		nest->where = 0xFF;
	} else {
		ScriptSlot *s = &G.slot[G.currentScript];
		nest->number = s->number;
		nest->where = s->where;
		nest->slot = (uint8_t)G.currentScript;
	}
	G.numNestedScripts++;

	G.currentScript = script;
	getScriptBaseAddress();
	resetScriptPointer();
	executeScript();

	if (G.numNestedScripts != 0) G.numNestedScripts--;

	if (nest->number) {
		ScriptSlot *s = &G.slot[nest->slot];
		if (s->number == nest->number && s->where == nest->where && s->status != ssDead && s->freezeCount == 0) {
			G.currentScript = nest->slot;
			getScriptBaseAddress();
			resetScriptPointer();
			return;
		}
	}
	G.currentScript = 0xFF;
}

void runScript(int script, int freezeResistant, int recursive, const int *lvarptr) {
	uint32_t scriptOffs;
	int scriptType;
	if (!script) return;
	if (!recursive) stopScript(script);

	if (script < NUM_GLOBAL_SCRIPTS) {
		if (!res_get(&G.res, RT_SCRIPT, script, NULL)) { vm_fatal("global script %d missing", script); return; }
		scriptOffs = 4; /* _resourceHeaderSize */
		scriptType = WIO_GLOBAL;
	} else {
		scriptOffs = G.localScriptOffsets[script - NUM_GLOBAL_SCRIPTS];
		if (scriptOffs == 0) { vm_fatal("local script %d is not in room %d", script, G.roomResource); return; }
		scriptType = WIO_LOCAL;
	}

	int slot = getScriptSlot();
	ScriptSlot *s = &G.slot[slot];
	s->number = (uint16_t)script;
	s->offs = scriptOffs;
	s->status = ssRunning;
	s->where = (uint8_t)scriptType;
	s->freezeResistant = (uint8_t)freezeResistant;
	s->recursive = (uint8_t)recursive;
	s->freezeCount = 0;
	s->delayFrameCount = 0;
	s->cycle = 1;
	initializeLocals(slot, lvarptr);
	runScriptNested(slot);
}

int getVerbEntrypoint(int obj, int entry) {
	if (whereIsObject(obj) == WIO_NOT_FOUND) return 0;
	const uint8_t *objptr = getOBCDFromObject(obj);
	if (!objptr) return 0;
	const uint8_t *verbptr = objptr + 17; /* GF_OLD_BUNDLE */
	const uint8_t *end = G.ri.p + G.ri.size;
	for (;;) {
		if (verbptr + 3 > end) return 0;
		if (!*verbptr) return 0;
		if (*verbptr == entry || *verbptr == 0xFF) break;
		verbptr += 3;
	}
	return rd16(verbptr + 1);
}

void runObjectScript(int object, int entry, int freezeResistant, int recursive, const int *vars) {
	if (!object) return;
	if (!recursive) stopObjectScript(object);
	int where = whereIsObject(object);
	if (where == WIO_NOT_FOUND) {
		fprintf(stderr, "loomrt: warning: code for object %d not in room %d\n", object, G.roomResource);
		return;
	}
	int idx = getObjectIndex(object);
	uint32_t obcd = G.objs[idx].obcd;
	int slot = getScriptSlot();
	int offs = getVerbEntrypoint(object, entry);
	if (offs == 0) return;

	ScriptSlot *s = &G.slot[slot];
	s->number = (uint16_t)object;
	s->offs = obcd + offs;
	s->status = ssRunning;
	s->where = (uint8_t)where;
	s->freezeResistant = (uint8_t)freezeResistant;
	s->recursive = (uint8_t)recursive;
	s->freezeCount = 0;
	s->delayFrameCount = 0;
	s->cycle = 1;
	initializeLocals(slot, vars);
	runScriptNested(slot);
}

static void stop_matching(int script, int objectKind) {
	if (script == 0) return;
	for (int i = 0; i < NUM_SCRIPT_SLOT; i++) {
		ScriptSlot *ss = &G.slot[i];
		int isObj = ss->where == WIO_ROOM || ss->where == WIO_INVENTORY || ss->where == WIO_FLOBJECT;
		int isScr = ss->where == WIO_GLOBAL || ss->where == WIO_LOCAL;
		if (script == ss->number && ss->status != ssDead && (objectKind ? isObj : isScr)) {
			ss->number = 0;
			ss->status = ssDead;
			if (G.currentScript == i) G.currentScript = 0xFF;
		}
	}
	for (int i = 0; i < G.numNestedScripts; i++) {
		NestedScript *n = &G.nest[i];
		int isObj = n->where == WIO_ROOM || n->where == WIO_INVENTORY || n->where == WIO_FLOBJECT;
		int isScr = n->where == WIO_GLOBAL || n->where == WIO_LOCAL;
		if (n->number == script && (objectKind ? isObj : isScr)) {
			n->number = 0;
			n->slot = 0xFF;
			n->where = 0xFF;
		}
	}
}

void stopScript(int script) { stop_matching(script, 0); }
void stopObjectScript(int script) { stop_matching(script, 1); }

void stopObjectCode(void) {
	if (G.currentScript == 0xFF) return;
	ScriptSlot *ss = &G.slot[G.currentScript];
	if (ss->where != WIO_GLOBAL && ss->where != WIO_LOCAL) {
		stopObjectScript(ss->number);
	} else {
		ss->number = 0;
		ss->status = ssDead;
	}
	G.currentScript = 0xFF;
}

void freezeScripts(int flag) {
	for (int i = 0; i < NUM_SCRIPT_SLOT; i++) {
		if (G.currentScript != i && G.slot[i].status != ssDead && (!G.slot[i].freezeResistant || flag >= 0x80)) {
			G.slot[i].status |= 0x80;
			G.slot[i].freezeCount++;
		}
	}
	for (int i = 0; i < NUM_SENTENCE; i++) G.sentence[i].freezeCount++;
	if (G.cutSceneScriptIndex != 0xFF) {
		G.slot[G.cutSceneScriptIndex].status &= 0x7F;
		G.slot[G.cutSceneScriptIndex].freezeCount = 0;
	}
}

void unfreezeScripts(void) {
	for (int i = 0; i < NUM_SCRIPT_SLOT; i++) {
		if (G.slot[i].status & 0x80) {
			if (!--G.slot[i].freezeCount) G.slot[i].status &= 0x7F;
		}
	}
	for (int i = 0; i < NUM_SENTENCE; i++)
		if (G.sentence[i].freezeCount > 0) G.sentence[i].freezeCount--;
}

void runAllScripts(void) {
	for (int i = 0; i < NUM_SCRIPT_SLOT; i++) G.slot[i].didexec = 0;
	G.currentScript = 0xFF;
	for (int i = 0; i < NUM_SCRIPT_SLOT && !G.fatal; i++) {
		if (G.slot[i].cycle == 1 && G.slot[i].status == ssRunning && !G.slot[i].didexec) {
			G.currentScript = i;
			getScriptBaseAddress();
			resetScriptPointer();
			executeScript();
		}
	}
}

static void run_room_code(int number, uint16_t offs) {
	int slot = getScriptSlot();
	ScriptSlot *s = &G.slot[slot];
	s->status = ssRunning;
	s->number = (uint16_t)number;
	s->where = WIO_ROOM;
	s->offs = offs;
	s->freezeResistant = 0;
	s->recursive = 0;
	s->freezeCount = 0;
	s->delayFrameCount = 0;
	s->cycle = 1;
	initializeLocals(slot, NULL);
	runScriptNested(slot);
}

void runExitScript(void) {
	if (VAR(VAR_EXIT_SCRIPT)) runScript(VAR(VAR_EXIT_SCRIPT), 0, 0, NULL);
	if (G.EXCD_offs) run_room_code(SCRIPT_EXCD, G.EXCD_offs);
	if (VAR(VAR_EXIT_SCRIPT2)) runScript(VAR(VAR_EXIT_SCRIPT2), 0, 0, NULL);
}

void runEntryScript(void) {
	if (VAR(VAR_ENTRY_SCRIPT)) runScript(VAR(VAR_ENTRY_SCRIPT), 0, 0, NULL);
	if (G.ENCD_offs) run_room_code(SCRIPT_ENCD, G.ENCD_offs);
	if (VAR(VAR_ENTRY_SCRIPT2)) runScript(VAR(VAR_ENTRY_SCRIPT2), 0, 0, NULL);
}

void killScriptsAndResources(void) {
	for (int i = 0; i < NUM_SCRIPT_SLOT; i++) {
		ScriptSlot *ss = &G.slot[i];
		if (ss->where == WIO_ROOM || ss->where == WIO_FLOBJECT || ss->where == WIO_LOCAL) {
			ss->cutsceneOverride = 0;
			ss->status = ssDead;
		}
	}
	/* nuke local object names: owner 0 or OF_OWNER_ROOM */
	for (int i = 0; i < NUM_NEWNAMES; i++) {
		int obj = G.newNames[i];
		if (obj) {
			int owner = getOwner(obj);
			if (owner == 0 || owner == OF_OWNER_ROOM) {
				G.newNames[i] = 0;
				free(G.newNameData[i]);
				G.newNameData[i] = NULL;
			}
		}
	}
}

void decreaseScriptDelay(int amount) {
	for (int i = 0; i < NUM_SCRIPT_SLOT; i++) {
		ScriptSlot *ss = &G.slot[i];
		if (ss->status == ssPaused) {
			ss->delay -= amount;
			if (ss->delay < 0) {
				ss->status = ssRunning;
				ss->delay = 0;
			}
		}
	}
}

int isScriptInUse(int script) {
	for (int i = 0; i < NUM_SCRIPT_SLOT; i++)
		if (G.slot[i].number == script) return 1;
	return 0;
}

int isScriptRunning(int script) {
	for (int i = 0; i < NUM_SCRIPT_SLOT; i++) {
		const ScriptSlot *ss = &G.slot[i];
		if (ss->number == script && (ss->where == WIO_GLOBAL || ss->where == WIO_LOCAL) && ss->status != ssDead)
			return 1;
	}
	return 0;
}

int resStrLen(const uint8_t *src) {
	int num = 0;
	uint8_t chr;
	while ((chr = *src++) != 0) {
		num++;
		if (chr == 0xFF) {
			chr = *src++;
			num++;
			if (chr != 1 && chr != 2 && chr != 3 && chr != 8) {
				src += 2;
				num += 2;
			}
		}
	}
	return num;
}

/* ---- cutscenes ---- */

void beginCutscene(const int *args) {
	int scr = G.currentScript;
	G.slot[scr].cutsceneOverride++;
	++G.cutSceneStackPointer;
	if (G.cutSceneStackPointer >= MAX_CUTSCENE) { vm_fatal("cutscene stack overflow"); return; }
	G.cutSceneData[G.cutSceneStackPointer] = args[0];
	G.cutSceneScript[G.cutSceneStackPointer] = 0;
	G.cutScenePtr[G.cutSceneStackPointer] = 0;
	G.cutSceneScriptIndex = scr;
	if (VAR(VAR_CUTSCENE_START_SCRIPT)) runScript(VAR(VAR_CUTSCENE_START_SCRIPT), 0, 0, args);
	G.cutSceneScriptIndex = 0xFF;
}

void endCutscene(void) {
	ScriptSlot *ss = &G.slot[G.currentScript];
	int args[NUM_SCRIPT_LOCAL];
	if (ss->cutsceneOverride > 0) ss->cutsceneOverride--;
	memset(args, 0, sizeof(args));
	args[0] = G.cutSceneData[G.cutSceneStackPointer];
	VAR(VAR_OVERRIDE) = 0;
	if (G.cutScenePtr[G.cutSceneStackPointer] && ss->cutsceneOverride > 0) ss->cutsceneOverride--;
	G.cutSceneScript[G.cutSceneStackPointer] = 0;
	G.cutScenePtr[G.cutSceneStackPointer] = 0;
	if (G.cutSceneStackPointer == 0) { vm_fatal("cutscene stack underflow"); return; }
	G.cutSceneStackPointer--;
	if (VAR(VAR_CUTSCENE_END_SCRIPT)) runScript(VAR(VAR_CUTSCENE_END_SCRIPT), 0, 0, args);
}

void abortCutscene(void) {
	int idx = G.cutSceneStackPointer;
	uint32_t offs = G.cutScenePtr[idx];
	if (offs) {
		ScriptSlot *ss = &G.slot[G.cutSceneScript[idx]];
		ss->offs = offs;
		ss->status = ssRunning;
		ss->freezeCount = 0;
		if (ss->cutsceneOverride > 0) ss->cutsceneOverride--;
		VAR(VAR_OVERRIDE) = 1;
		G.cutScenePtr[idx] = 0;
	}
}

void beginOverride(void) {
	int idx = G.cutSceneStackPointer;
	G.cutScenePtr[idx] = G.pc;
	G.cutSceneScript[idx] = (uint8_t)G.currentScript;
	fetchScriptByte();
	fetchScriptWord();
}

void endOverride(void) {
	int idx = G.cutSceneStackPointer;
	G.cutScenePtr[idx] = 0;
	G.cutSceneScript[idx] = 0;
	/* VAR_OVERRIDE is only reset from v4 on: Loom's scripts read it after the override */
}

/* ---- sentences and input ---- */

void doSentence(int verb, int objectA, int objectB) {
	if (G.sentenceNum >= NUM_SENTENCE) { vm_fatal("sentence overflow"); return; }
	SentenceTab *st = &G.sentence[G.sentenceNum++];
	st->verb = (uint8_t)verb;
	st->objectA = (uint16_t)objectA;
	st->objectB = (uint16_t)objectB;
	st->preposition = objectB != 0;
	st->freezeCount = 0;
}

void checkAndRunSentenceScript(void) {
	int localParamList[NUM_SCRIPT_LOCAL];
	int sentenceScript = VAR(VAR_SENTENCE_SCRIPT);
	memset(localParamList, 0, sizeof(localParamList));
	if (isScriptInUse(sentenceScript)) {
		for (int i = 0; i < NUM_SCRIPT_SLOT; i++) {
			const ScriptSlot *ss = &G.slot[i];
			if (ss->number == sentenceScript && ss->status != ssDead && ss->freezeCount == 0) return;
		}
	}
	if (!G.sentenceNum || G.sentence[G.sentenceNum - 1].freezeCount) return;
	G.sentenceNum--;
	SentenceTab *st = &G.sentence[G.sentenceNum];
	if (st->preposition && st->objectB == st->objectA) return;
	localParamList[0] = st->verb;
	localParamList[1] = st->objectA;
	localParamList[2] = st->objectB;
	G.currentScript = 0xFF;
	if (sentenceScript) runScript(sentenceScript, 0, 0, localParamList);
}

void runInputScript(int clickArea, int val, int mode) {
	int args[NUM_SCRIPT_LOCAL];
	int verbScript = VAR(VAR_VERB_SCRIPT);
	memset(args, 0, sizeof(args));
	args[0] = clickArea;
	args[1] = val;
	args[2] = mode;
	if (verbScript) runScript(verbScript, 0, 0, args);
}

void runInventoryScript(int i) {
	if (VAR(VAR_INVENTORY_SCRIPT)) {
		int args[NUM_SCRIPT_LOCAL];
		memset(args, 0, sizeof(args));
		args[0] = i;
		runScript(VAR(VAR_INVENTORY_SCRIPT), 0, 0, args);
	}
}
