/* loom64: script VM core: slots, variables, scheduler, cutscenes. Ported by hand from loomrt src/vm.c
 * (itself a port of ScummVM engines/scumm/script.cpp, v3old path) to C89. GPLv2+. */
#include <string.h>

#include "engine.h"
#include "fatal.h"
#include "../lib/res.h"
#include "../lib/resheap.h"

Engine G;

void vm_fatal(u16 code) {
	if (G.fatal) return;
	G.fatal = 1;
	G.fatalCode = code;
	G.fatalScript = G.currentScript != 0xFF ? CUR_SLOT->number : 0xFFFF;
	G.fatalPc = G.pc;
	G.fatalOpcode = G.opcode;
	/* stop everything that is executing */
	G.currentScript = 0xFF;
}

/* ---- fetch ---- */

/* a local script's offset in its room: G.scriptOrg is its block's address less this, so offsets (G.pc,
 * a slot's, a cutscene's) count in the room as they did (0 for others) */
static u16 scriptBias;

#ifndef __CC65__ /* (on the C64 src/engine/vars.s, without the test below scriptBias) */
u8 fetchScriptByte(void) {
	if (G.fatal || !G.scriptOrg || G.pc >= G.scriptOrgSize || G.pc < scriptBias) { /* (the PC build: below it too) */
		vm_fatal(F_SCRIPT_BOUNDS);
		return 0xFF;
	}
	return G.scriptOrg[G.pc++];
}

u16 fetchScriptWord(void) {
	u16 a = fetchScriptByte();
	return a | ((u16)fetchScriptByte() << 8);
}
#endif

int fetchScriptWordSigned(void) {
	return (int)(s16)fetchScriptWord();
}

/* ---- variables (readVar / writeVar, v3 bit variables) ---- */

static const u16 bitmask[16] = { 1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048, 4096, 8192, 16384, 32768u };

/* the timers kept in 32 bits: their index in G.timers, or -1 */
static s8 timer_slot(u8 var) {
	switch (var) {
	case VAR_TMR_1: return 0;
	case VAR_TMR_2: return 1;
	case VAR_TMR_3: return 2;
	case VAR_TIMER_TOTAL: return 3;
	}
	return -1;
}

#ifndef __CC65__ /* (src/engine/vars.s) */
vint var_value(u8 var) {
	s8 t = timer_slot(var);
	if (t < 0) return G.vars[var];
	return G.timers[t];
}
#endif

static void var_store(u8 var, vint value) {
	s8 t = timer_slot(var);
	if (t >= 0) {
		G.timers[t] = value;
	} else if (value < -32768L || value > 32767L) {
		vm_fatal(F_VALUE);
		return;
	}
	G.vars[var] = (s16)value;
}

void timers_advance(int delta) {
	G.timers[0] += delta, G.timers[1] += delta, G.timers[2] += delta, G.timers[3] += delta;
	G.vars[VAR_TMR_1] = (s16)G.timers[0];
	G.vars[VAR_TMR_2] = (s16)G.timers[1];
	G.vars[VAR_TMR_3] = (s16)G.timers[2];
	G.vars[VAR_TIMER_TOTAL] = (s16)G.timers[3];
}

static s16 local_value(vint value) {
	if (value < -32768L || value > 32767L) vm_fatal(F_VALUE);
	return (s16)value;
}

#ifdef __CC65__
/* (vm_read_var is src/engine/vars.s; what it leaves: an indexed variable, the errors) */
vint vm_read_slow(u16 var) {
#else
vint vm_read_var(u16 var) {
#endif
	u16 a;
	if (var & 0x2000) {
		a = fetchScriptWord();
		if (a & 0x2000)
			var += (u16)vm_read_var(a & ~0x2000);
		else
			var += a & 0xFFF;
		var &= ~0x2000;
	}
	if (!(var & 0xF000)) {
		if (var >= NUM_VARS) { vm_fatal(F_VAR_READ); return 0; }
		return var_value((u8)var);
	}
	if (var & 0x8000) {
		u8 bit = var & 0xF;
		var = (var >> 4) & 0xFF;
		return (G.vars[var] & bitmask[bit]) ? 1 : 0;
	}
	if (var & 0x4000) {
		var &= 0xFFF;
		if (var >= NUM_LOCALVARS || G.currentScript == 0xFF) { vm_fatal(F_LOCAL_READ); return 0; }
		return G.localvar[G.currentScript][var];
	}
	vm_fatal(F_VARBITS);
	return -1;
}

void vm_write_var(u16 var, vint value) {
	if (!(var & 0xF000)) {
		if (var >= NUM_VARS) { vm_fatal(F_VAR_WRITE); return; }
		var_store((u8)var, value);
		return;
	}
	if (var & 0x8000) {
		u8 bit = var & 0xF;
		var = (var >> 4) & 0xFF;
		if (timer_slot((u8)var) >= 0) { /* (a timer's bits: in full, as loomrt) */
			if (value)
				var_store((u8)var, var_value((u8)var) | bitmask[bit]);
			else
				var_store((u8)var, var_value((u8)var) & ~(vint)bitmask[bit]);
		} else if (value) {
			G.vars[var] = (s16)((u16)G.vars[var] | bitmask[bit]);
		} else {
			G.vars[var] = (s16)((u16)G.vars[var] & ~bitmask[bit]);
		}
		return;
	}
	if (var & 0x4000) {
		var &= 0xFFF;
		if (var >= NUM_LOCALVARS || G.currentScript == 0xFF) { vm_fatal(F_LOCAL_WRITE); return; }
		G.localvar[G.currentScript][var] = local_value(value);
		return;
	}
	vm_fatal(F_VARBITS);
}

/* ---- script base addresses ---- */

static void initializeLocals(u8 slot, const vint *vars) {
	u8 i;
	s16 *d;
#ifdef __CC65__
	const u8 *b; /* (vint is a little-endian long: an s16 when its top 17 bits are all the same) */
	typedef char vint_long[sizeof(vint) == 4 ? 1 : -1];
#endif
	if (vars)
		for (i = 0, d = G.localvar[slot]; i < NUM_LOCALVARS; i++, d++, vars++) { /* (local_value's, stepped) */
#ifdef __CC65__
			b = (const u8 *)vars;
			if (b[3] != b[2] || b[3] != (b[1] & 0x80 ? 0xFF : 0)) vm_fatal(F_VALUE);
			*d = (s16)(b[0] | b[1] << 8);
#else
			*d = local_value(*vars);
#endif
		}
	else
		memset(G.localvar[slot], 0, sizeof(G.localvar[slot]));
}

/* a global script's base: in the heap, where the resource manager keeps it (it may have been
 * evicted and loaded again since the script last ran: every switch to a script calls this). The heap
 * keeps only the script that runs (and the room, room.c): a script's bytes are read only while it
 * runs, and a nested script's caller calls this again when it goes on. */
static const u8 *keptScript;

/* the heap moved the kept script (resheap.c: compaction when an allocation finds no room) */
static void script_moved(const u8 *from, u8 *to) {
	if (keptScript == from) {
		keptScript = to;
		G.scriptOrg = to - scriptBias;
	}
}

#ifdef __CC65__
#pragma codesize(push, 100) /* (as -O, not -Oi's inlining: the interpreter's bank is full, src/engine/vmcore.s) */
#endif
/* a local script of the room in use, in the heap (its room's logic ends with where each one is in the
 * room's local scripts, in the order of its table: tools/mkdisks roomSplit) */
/* (one not in the heap: its part of the room's locals loaded. Rare, 48 of 995 in ticks 1-1500: on the
 * C64 in another bank than the interpreter's, src/p4/overlays.extra) */
static u8 *local_load(u8 number) {
	const u8 *q = G.ri.p + G.ri.localTable;
	u8 i;
	for (i = 0; i < G.ri.numLocal; i++, q += 3)
		if (q[0] == number)
			return res_get_part(RT_ROOM_LOCALS, G.roomResource, RD16(G.ri.p + G.ri.size - 2 * G.ri.numLocal + 2 * i),
			                    RT_LOCAL_SCRIPT, number);
	return 0;
}
static u8 *local_get(u8 number) {
	u8 *p = rh_find(RT_LOCAL_SCRIPT, number);
	if (p) {
		res_size = rh_len(p);
		return p;
	}
	return local_load(number);
}

void vm_follow_heap(void) {
	rh_moved = script_moved;
}

void getScriptBaseAddress(void) {
	ScriptSlot *ss;
	u16 off;
	u8 *p;
	if (G.currentScript == 0xFF) return;
	ss = CUR_SLOT;
	res_keep(keptScript, 0); /* (before the next is loaded: the heap need not hold both) */
	keptScript = 0;
	scriptBias = 0;
	switch (ss->where) {
	case WIO_LOCAL:
		off = 0;
		if (ss->number >= NUM_GLOBAL_SCRIPTS && ss->number - NUM_GLOBAL_SCRIPTS < NUM_LOCAL_SCRIPTS)
			off = G.localScriptOffsets[ss->number - NUM_GLOBAL_SCRIPTS];
		if (!off || (p = local_get((u8)ss->number)) == 0) {
			G.scriptOrg = 0;
			vm_fatal(F_LOCAL_SCRIPT);
			break;
		}
		G.scriptOrgSize = off + res_size;
		res_keep(p, 1); /* (where it is: compaction moves it if need be, and tells: script_moved) */
		keptScript = p;
		scriptBias = off;
		G.scriptOrg = keptScript - off;
		break;
	case WIO_ROOM:
		G.scriptOrg = G.ri.p;
		G.scriptOrgSize = G.ri.size;
		break;
	case WIO_GLOBAL:
		G.scriptOrg = res_get(RT_SCRIPT, (u8)ss->number);
		G.scriptOrgSize = res_size;
		if (!G.scriptOrg) {
			vm_fatal(F_GLOBAL_SCRIPT);
			break;
		}
		res_keep(G.scriptOrg, 1); /* (where it is: compaction moves it if need be, and tells: script_moved) */
		keptScript = G.scriptOrg;
		break;
	default:
		vm_fatal(F_SCRIPT_WHERE);
		break;
	}
}

static void resetScriptPointer(void) {
	if (G.currentScript == 0xFF) return;
	G.pc = CUR_SLOT->offs;
}
#ifdef __CC65__
#pragma codesize(pop)
#endif

/* (these two in the interpreter's bank: a script starts and goes on with one copy of it, not one a call) */
static void script_open(void) {
	getScriptBaseAddress();
	resetScriptPointer();
}
static void script_run(void) {
	script_open();
	executeScript();
}

void updateScriptPtr(void) {
	if (G.currentScript == 0xFF) return;
	CUR_SLOT->offs = G.pc;
}

/* ---- running scripts ---- */

u8 getScriptSlot(void) {
	u8 i;
	const ScriptSlot *ss;
	for (i = 1, ss = &G.slot[1]; i < NUM_SCRIPT_SLOT; i++, ss++) /* (stepped: cc65 multiplies to index structs) */
		if (ss->status == ssDead) return i;
	vm_fatal(F_SLOTS);
	return 1;
}

#ifdef __CC65__
/* executeScript is src/engine/vmcore.s on the C64: the Engine's layout it was written for */
#include <stddef.h>
typedef char vmcore_offsets[offsetof(Engine, slot) == 0 && sizeof(ScriptSlot) == 18 && offsetof(ScriptSlot, offs) == 0 &&
                           offsetof(ScriptSlot, didexec) == 15 && offsetof(Engine, localvar) == 0x120 &&
                           NUM_SCRIPT_SLOT == 16 && NUM_LOCALVARS == 16 && NUM_VARS == 256 &&
                           offsetof(Engine, currentScript) == 0x382 && offsetof(Engine, scriptOrg) == 0x383 &&
                           offsetof(Engine, scriptOrgSize) == 0x385 && offsetof(Engine, pc) == 0x387 &&
                           offsetof(Engine, opcode) == 0x389 && offsetof(Engine, resultVarNumber) == 0x38A &&
                           offsetof(Engine, vars) == 0x38C && offsetof(Engine, fatal) == 0x264B &&
                           offsetof(Engine, randSeed) == 0x2642 && sizeof(G.randSeed) == 4 &&
                           VAR_TMR_1 == 11 && VAR_TMR_2 == 12 && VAR_TMR_3 == 13 && VAR_TIMER_TOTAL == 47 &&
                           VAR_HAVE_MSG == 3 && offsetof(Engine, actors) == 0x13F7 && sizeof(Actor) == 181 &&
                           offsetof(Actor, moving) == 19 && NUM_ACTORS == 13 && offsetof(ScriptSlot, number) == 6 &&
                           offsetof(ScriptSlot, status) == 10 && offsetof(ScriptSlot, where) == 11 && ssDead == 0 &&
                           WIO_GLOBAL == 2 && WIO_LOCAL == 3 && offsetof(Engine, classData) == 0x9F0 &&
                           offsetof(Engine, actorClass) == 0xDD8 && offsetof(Engine, numGlobalObjects) == 0xDE5 &&
                           sizeof(G.numGlobalObjects) == 2 && offsetof(Actor, walkbox) == 21 &&
                           kObjectClassYFlip == 29 && kObjectClassXFlip == 30 && kObjectClassPlayer == 31 &&
                           kObjectClassUntouchable == 32 && offsetof(Engine, timers) == 0x58C && sizeof(vint) == 4 &&
                           F_SCRIPT_BOUNDS == 1 ? 1 : -1]; /* (and vars.s) */
#else
void executeScript(void) {
	u8 cur = 0xFF;
	ScriptSlot *ss = 0;
	while (G.currentScript != 0xFF && !G.fatal) {
#ifdef CALLSEQ_QUIET /* (the C64 fetches the opcode in vmcore.s) */
		{
			extern int callseq_quiet;
			callseq_quiet = 1;
			G.opcode = fetchScriptByte();
			callseq_quiet = 0;
		}
#else
		G.opcode = fetchScriptByte();
#endif
		if (G.currentScript != cur) cur = G.currentScript, ss = &G.slot[cur]; /* (a multiply only when it changes) */
		ss->didexec = 1;
#ifdef CALLSEQ_QUIET /* (make ovlplan-p4: the opcodes the C64's vmcore.s does without C, left out of the calls) */
		{
			extern int callseq_quiet;
			u8 op = G.opcode;
			callseq_quiet = op == 0x80 || op == 0x18 || (op & 0x7F) == 0x28 || (op & 0x7F) == 0x48 ||
			                (op & 0x7F) == 0x08 || (op & 0x7F) == 0x78 || (op & 0x7F) == 0x04 ||
			                (op & 0x7F) == 0x44 || (op & 0x7F) == 0x38 || (op & 0x7F) == 0x1A ||
			                (op & 0x7F) == 0x46 || (op & 0x7F) == 0x68 || (op & 0x7F) == 0x7C ||
			                (op & 0x7F) == 0x7B || (op & 0x7F) == 0x1D ||
			                (op == 0xAE && G.pc < G.scriptOrgSize &&
			                 ((G.scriptOrg[G.pc] & 0x1F) == 1 || (G.scriptOrg[G.pc] & 0x1F) == 2));
			executeOpcode(G.opcode);
			callseq_quiet = 0;
		}
#else
		executeOpcode(G.opcode);
#endif
	}
}
#endif

void runScriptNested(u8 script) {
	NestedScript *nest;
	ScriptSlot *s;
	updateScriptPtr();
	if (G.numNestedScripts >= MAX_NEST) { vm_fatal(F_NEST); return; }
	nest = &G.nest[G.numNestedScripts];
	if (G.currentScript == 0xFF) {
		nest->number = 0;
		nest->where = 0xFF;
	} else {
		s = CUR_SLOT;
		nest->number = s->number;
		nest->where = s->where;
		nest->slot = G.currentScript;
	}
	G.numNestedScripts++;

	G.currentScript = script;
	script_run();

	if (G.numNestedScripts != 0) G.numNestedScripts--;

	if (nest->number) {
		s = &G.slot[nest->slot];
		if (s->number == nest->number && s->where == nest->where && s->status != ssDead && s->freezeCount == 0) {
			G.currentScript = nest->slot;
			script_open();
			return;
		}
	}
	G.currentScript = 0xFF;
}

static void startSlot(u8 slot, u16 number, u16 offs, u8 where, u8 freezeResistant, u8 recursive, const vint *vars) {
	ScriptSlot *s = &G.slot[slot];
	s->number = number;
	s->offs = offs;
	s->status = ssRunning;
	s->where = where;
	s->freezeResistant = freezeResistant;
	s->recursive = recursive;
	s->freezeCount = 0;
	s->delayFrameCount = 0;
	s->cycle = 1;
	initializeLocals(slot, vars);
	runScriptNested(slot);
}

void runScript(u16 script, u8 freezeResistant, u8 recursive, const vint *lvarptr) {
	u16 scriptOffs;
	u8 scriptType;
	if (!script) return;
	if (!recursive) stopScript(script);

	if (script < NUM_GLOBAL_SCRIPTS) {
		if (!res_get(RT_SCRIPT, (u8)script)) { vm_fatal(F_GLOBAL_SCRIPT); return; }
		scriptOffs = 4; /* _resourceHeaderSize */
		scriptType = WIO_GLOBAL;
	} else {
		scriptOffs = script - NUM_GLOBAL_SCRIPTS < NUM_LOCAL_SCRIPTS ?
		             G.localScriptOffsets[script - NUM_GLOBAL_SCRIPTS] : 0;
		if (scriptOffs == 0) { vm_fatal(F_LOCAL_SCRIPT); return; }
		scriptType = WIO_LOCAL;
	}
	startSlot(getScriptSlot(), script, scriptOffs, scriptType, freezeResistant, recursive, lvarptr);
}

u16 getVerbEntrypoint(u16 obj, u8 entry) {
	const u8 *objptr, *verbptr, *end;
	if (whereIsObject(obj) == WIO_NOT_FOUND) return 0;
	objptr = getOBCDFromObject(obj);
	if (!objptr) return 0;
	verbptr = objptr + 17; /* GF_OLD_BUNDLE */
	end = G.ri.p + G.ri.size;
	for (;;) {
		if (verbptr + 3 > end) return 0;
		if (!*verbptr) return 0;
		if (*verbptr == entry || *verbptr == 0xFF) break;
		verbptr += 3;
	}
	return RD16(verbptr + 1);
}

void runObjectScript(u16 object, u8 entry, u8 freezeResistant, u8 recursive, const vint *vars) {
	u8 where, slot;
	int idx;
	u16 offs;
	if (!object) return;
	if (!recursive) stopObjectScript(object);
	where = whereIsObject(object);
	if (where == WIO_NOT_FOUND) return; /* (loomrt warns: code for the object is not in the room) */
	idx = getObjectIndex(object);
	slot = getScriptSlot();
	offs = getVerbEntrypoint(object, entry);
	if (offs == 0) return;
	startSlot(slot, object, G.objs[idx].obcd + offs, where, freezeResistant, recursive, vars);
}

static u8 isObjWhere(u8 w) { return w == WIO_ROOM || w == WIO_INVENTORY || w == WIO_FLOBJECT; }
static u8 isScrWhere(u8 w) { return w == WIO_GLOBAL || w == WIO_LOCAL; }

static void stop_matching(u16 script, u8 objectKind) {
	u8 i;
	ScriptSlot *ss;
	NestedScript *n;
	if (script == 0) return;
	for (i = 0, ss = G.slot; i < NUM_SCRIPT_SLOT; i++, ss++) {
		if (script == ss->number && ss->status != ssDead && (objectKind ? isObjWhere(ss->where) : isScrWhere(ss->where))) {
			ss->number = 0;
			ss->status = ssDead;
			if (G.currentScript == i) G.currentScript = 0xFF;
		}
	}
	for (i = 0; i < G.numNestedScripts; i++) {
		n = &G.nest[i];
		if (n->number == script && (objectKind ? isObjWhere(n->where) : isScrWhere(n->where))) {
			n->number = 0;
			n->slot = 0xFF;
			n->where = 0xFF;
		}
	}
}

void stopScript(u16 script) { stop_matching(script, 0); }
void stopObjectScript(u16 script) { stop_matching(script, 1); }

void stopObjectCode(void) {
	ScriptSlot *ss;
	if (G.currentScript == 0xFF) return;
	ss = CUR_SLOT;
	if (ss->where != WIO_GLOBAL && ss->where != WIO_LOCAL) {
		stopObjectScript(ss->number);
	} else {
		ss->number = 0;
		ss->status = ssDead;
	}
	G.currentScript = 0xFF;
}

void freezeScripts(u8 flag) {
	u8 i;
	ScriptSlot *ss;
	for (i = 0, ss = G.slot; i < NUM_SCRIPT_SLOT; i++, ss++) {
		if (G.currentScript != i && ss->status != ssDead && (!ss->freezeResistant || flag >= 0x80)) {
			ss->status |= 0x80;
			ss->freezeCount++;
		}
	}
	for (i = 0; i < NUM_SENTENCE; i++) G.sentence[i].freezeCount++;
	if (G.cutSceneScriptIndex != 0xFF) {
		G.slot[G.cutSceneScriptIndex].status &= 0x7F;
		G.slot[G.cutSceneScriptIndex].freezeCount = 0;
	}
}

void unfreezeScripts(void) {
	u8 i;
	ScriptSlot *ss;
	for (i = 0, ss = G.slot; i < NUM_SCRIPT_SLOT; i++, ss++) {
		if (ss->status & 0x80) {
			if (!--ss->freezeCount) ss->status &= 0x7F;
		}
	}
	for (i = 0; i < NUM_SENTENCE; i++)
		if (G.sentence[i].freezeCount > 0) G.sentence[i].freezeCount--;
}

#ifdef __CC65__
#pragma codesize(push, 100) /* (as -O: the interpreter's bank is full) */
#endif
void runAllScripts(void) {
	u8 i;
	ScriptSlot *s; /* (stepped: cc65 multiplies to index an array of structs) */
	for (i = 0, s = G.slot; i < NUM_SCRIPT_SLOT; i++, s++) s->didexec = 0;
	G.currentScript = 0xFF;
	for (i = 0, s = G.slot; i < NUM_SCRIPT_SLOT && !G.fatal; i++, s++) {
		if (s->cycle == 1 && s->status == ssRunning && !s->didexec) {
			G.currentScript = i;
			script_run();
		}
	}
}
#ifdef __CC65__
#pragma codesize(pop)
#endif

static void run_room_code(u16 number, u16 offs) {
	startSlot(getScriptSlot(), number, offs, WIO_ROOM, 0, 0, 0);
}

void runExitScript(void) {
	if (VAR(VAR_EXIT_SCRIPT)) runScript((u16)VAR(VAR_EXIT_SCRIPT), 0, 0, 0);
	if (G.EXCD_offs) run_room_code(SCRIPT_EXCD, G.EXCD_offs);
	if (VAR(VAR_EXIT_SCRIPT2)) runScript((u16)VAR(VAR_EXIT_SCRIPT2), 0, 0, 0);
}

void runEntryScript(void) {
	if (VAR(VAR_ENTRY_SCRIPT)) runScript((u16)VAR(VAR_ENTRY_SCRIPT), 0, 0, 0);
	if (G.ENCD_offs) run_room_code(SCRIPT_ENCD, G.ENCD_offs);
	if (VAR(VAR_ENTRY_SCRIPT2)) runScript((u16)VAR(VAR_ENTRY_SCRIPT2), 0, 0, 0);
}

void newname_drop(u8 i); /* object.c: frees a new name's text */

void killScriptsAndResources(void) {
	u8 i, owner;
	ScriptSlot *ss;
	u16 obj;
	for (i = 0, ss = G.slot; i < NUM_SCRIPT_SLOT; i++, ss++) {
		if (ss->where == WIO_ROOM || ss->where == WIO_FLOBJECT || ss->where == WIO_LOCAL) {
			ss->cutsceneOverride = 0;
			ss->status = ssDead;
		}
	}
	/* nuke local object names: owner 0 or OF_OWNER_ROOM */
	for (i = 0; i < NUM_NEWNAMES; i++) {
		obj = G.newNames[i];
		if (obj) {
			owner = getOwner(obj);
			if (owner == 0 || owner == OF_OWNER_ROOM) newname_drop(i);
		}
	}
}

void decreaseScriptDelay(int amount) {
	u8 i;
	ScriptSlot *ss;
	for (i = 0, ss = G.slot; i < NUM_SCRIPT_SLOT; i++, ss++) {
		if (ss->status == ssPaused) {
			ss->delay -= amount;
			if (ss->delay < 0) {
				ss->status = ssRunning;
				ss->delay = 0;
			}
		}
	}
}

u8 isScriptInUse(u16 script) {
	u8 i;
	const ScriptSlot *ss;
	for (i = 0, ss = G.slot; i < NUM_SCRIPT_SLOT; i++, ss++)
		if (ss->number == script) return 1;
	return 0;
}

u8 isScriptRunning(u16 script) {
	u8 i;
	const ScriptSlot *ss;
	for (i = 0, ss = G.slot; i < NUM_SCRIPT_SLOT; i++, ss++) {
		if (ss->number == script && isScrWhere(ss->where) && ss->status != ssDead) return 1;
	}
	return 0;
}

int resStrLen(const u8 *src) {
	int num = 0;
	u8 chr;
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

void beginCutscene(const vint *args) {
	u8 scr = G.currentScript;
	G.slot[scr].cutsceneOverride++;
	++G.cutSceneStackPointer;
	if (G.cutSceneStackPointer >= MAX_CUTSCENE) { vm_fatal(F_CUTSCENE); return; }
	G.cutSceneData[G.cutSceneStackPointer] = args[0];
	G.cutSceneScript[G.cutSceneStackPointer] = 0;
	G.cutScenePtr[G.cutSceneStackPointer] = 0;
	G.cutSceneScriptIndex = scr;
	if (VAR(VAR_CUTSCENE_START_SCRIPT)) runScript((u16)VAR(VAR_CUTSCENE_START_SCRIPT), 0, 0, args);
	G.cutSceneScriptIndex = 0xFF;
}

void endCutscene(void) {
	ScriptSlot *ss = CUR_SLOT;
	static vint args[NUM_SCRIPT_LOCAL];
	if (ss->cutsceneOverride > 0) ss->cutsceneOverride--;
	memset(args, 0, sizeof(args));
	args[0] = G.cutSceneData[G.cutSceneStackPointer];
	VAR(VAR_OVERRIDE) = 0;
	if (G.cutScenePtr[G.cutSceneStackPointer] && ss->cutsceneOverride > 0) ss->cutsceneOverride--;
	G.cutSceneScript[G.cutSceneStackPointer] = 0;
	G.cutScenePtr[G.cutSceneStackPointer] = 0;
	if (G.cutSceneStackPointer == 0) { vm_fatal(F_CUTSCENE); return; }
	G.cutSceneStackPointer--;
	if (VAR(VAR_CUTSCENE_END_SCRIPT)) runScript((u16)VAR(VAR_CUTSCENE_END_SCRIPT), 0, 0, args);
}

void abortCutscene(void) {
	u8 idx = G.cutSceneStackPointer;
	u16 offs = G.cutScenePtr[idx];
	ScriptSlot *ss;
	if (offs) {
		ss = &G.slot[G.cutSceneScript[idx]];
		ss->offs = offs;
		ss->status = ssRunning;
		ss->freezeCount = 0;
		if (ss->cutsceneOverride > 0) ss->cutsceneOverride--;
		VAR(VAR_OVERRIDE) = 1;
		G.cutScenePtr[idx] = 0;
	}
}

void beginOverride(void) {
	u8 idx = G.cutSceneStackPointer;
	G.cutScenePtr[idx] = G.pc;
	G.cutSceneScript[idx] = G.currentScript;
	fetchScriptByte();
	fetchScriptWord();
}

void endOverride(void) {
	u8 idx = G.cutSceneStackPointer;
	G.cutScenePtr[idx] = 0;
	G.cutSceneScript[idx] = 0;
	/* VAR_OVERRIDE is only reset from v4 on: Loom's scripts read it after the override */
}

/* ---- sentences and input ---- */

void doSentence(u8 verb, u16 objectA, u16 objectB) {
	SentenceTab *st;
	if (G.sentenceNum >= NUM_SENTENCE) { vm_fatal(F_SENTENCE); return; }
	st = &G.sentence[G.sentenceNum++];
	st->verb = verb;
	st->objectA = objectA;
	st->objectB = objectB;
	st->preposition = objectB != 0;
	st->freezeCount = 0;
}

static vint args[NUM_SCRIPT_LOCAL]; /* parameter lists built here (loomrt: on the stack) */

void checkAndRunSentenceScript(void) {
	u8 i;
	const ScriptSlot *ss;
	SentenceTab *st;
	u16 sentenceScript = (u16)VAR(VAR_SENTENCE_SCRIPT);
	memset(args, 0, sizeof(args));
	if (isScriptInUse(sentenceScript)) {
		for (i = 0, ss = G.slot; i < NUM_SCRIPT_SLOT; i++, ss++) {
			if (ss->number == sentenceScript && ss->status != ssDead && ss->freezeCount == 0) return;
		}
	}
	if (!G.sentenceNum || G.sentence[G.sentenceNum - 1].freezeCount) return;
	G.sentenceNum--;
	st = &G.sentence[G.sentenceNum];
	if (st->preposition && st->objectB == st->objectA) return;
	args[0] = st->verb;
	args[1] = st->objectA;
	args[2] = st->objectB;
	G.currentScript = 0xFF;
	if (sentenceScript) runScript(sentenceScript, 0, 0, args);
}

void runInputScript(int clickArea, int val, int mode) {
	u16 verbScript = (u16)VAR(VAR_VERB_SCRIPT);
	memset(args, 0, sizeof(args));
	args[0] = clickArea;
	args[1] = val;
	args[2] = mode;
	if (verbScript) runScript(verbScript, 0, 0, args);
}

void runInventoryScript(int i) {
	if (VAR(VAR_INVENTORY_SCRIPT)) {
		memset(args, 0, sizeof(args));
		args[0] = i;
		runScript((u16)VAR(VAR_INVENTORY_SCRIPT), 0, 0, args);
	}
}
