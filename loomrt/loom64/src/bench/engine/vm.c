/* loom64: script slots, variables, fetch (loomrt src/vm.c). GPLv2+. */
#include "vm.h"

/* vmcore.s indexes the slots: 16 bytes each, didexec at 13 (offs 2, delay 4, number 2, then bytes) */

int vars[NUM_VARS];
int localvar[NUM_SCRIPT_SLOT][NUM_SCRIPT_LOCAL];
ScriptSlot slot[NUM_SCRIPT_SLOT];
unsigned char currentScript = 0xFF, opcode, fatal;
const unsigned char *scriptOrg;
unsigned resultVar;

void vm_fatal(unsigned char code) {
	if (!fatal) fatal = code;
	currentScript = 0xFF;
}

unsigned char fetchByte(void) { return *pc++; }

unsigned fetchWord(void) {
	unsigned a = *pc++;
	return a | (unsigned)*pc++ << 8;
}

static const unsigned bitmask[16] = { 1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048, 4096, 8192, 16384, 32768u };

int readVar(unsigned var) {
	unsigned a;
	if (var & 0x2000) {
		a = fetchWord();
		if (a & 0x2000) var += readVar(a & ~0x2000);
		else var += a & 0xFFF;
		var &= ~0x2000;
	}
	if (!(var & 0xF000)) {
		if (var >= NUM_VARS) { vm_fatal(1); return 0; }
		return vars[var];
	}
	if (var & 0x8000) return (vars[(var >> 4) & 0xFF] & bitmask[var & 15]) ? 1 : 0;
	if (var & 0x4000) {
		var &= 0xFFF;
		if (var > 20 || currentScript == 0xFF) { vm_fatal(2); return 0; }
		return localvar[currentScript][var];
	}
	vm_fatal(3);
	return -1;
}

void writeVar(unsigned var, int value) {
	if (!(var & 0xF000)) {
		if (var >= NUM_VARS) { vm_fatal(4); return; }
		vars[var] = value;
		return;
	}
	if (var & 0x8000) {
		if (value) vars[(var >> 4) & 0xFF] |= bitmask[var & 15];
		else vars[(var >> 4) & 0xFF] &= ~bitmask[var & 15];
		return;
	}
	if (var & 0x4000) {
		var &= 0xFFF;
		if (var > 20 || currentScript == 0xFF) { vm_fatal(5); return; }
		localvar[currentScript][var] = value;
		return;
	}
	vm_fatal(6);
}

void updateScriptPtr(void) {
	if (currentScript != 0xFF) slot[currentScript].offs = (unsigned)(pc - scriptOrg);
}

void stopObjectCode(void) {
	ScriptSlot *ss;
	if (currentScript == 0xFF) return;
	ss = &slot[currentScript];
	ss->number = 0;
	ss->status = SS_DEAD;
	currentScript = 0xFF;
}

static const unsigned char *code0; /* phase 0: one code block for every slot */

void runCode(const unsigned char *code, unsigned number) {
	unsigned char i;
	ScriptSlot *s;
	for (i = 1; i < NUM_SCRIPT_SLOT && slot[i].status != SS_DEAD; i++) ;
	if (i == NUM_SCRIPT_SLOT) { vm_fatal(7); return; }
	s = &slot[i];
	s->number = number;
	s->offs = 0;
	s->status = SS_RUNNING;
	s->where = WIO_GLOBAL;
	s->cycle = 1;
	code0 = code;
	currentScript = i;
	scriptOrg = code;
	pc = code;
	executeScript();
}

void runAllScripts(void) {
	unsigned char i;
	for (i = 0; i < NUM_SCRIPT_SLOT; i++) slot[i].didexec = 0;
	currentScript = 0xFF;
	for (i = 0; i < NUM_SCRIPT_SLOT && !fatal; i++)
		if (slot[i].cycle == 1 && slot[i].status == SS_RUNNING && !slot[i].didexec) {
			currentScript = i;
			scriptOrg = code0;
			pc = code0 + slot[i].offs;
			executeScript();
		}
}
