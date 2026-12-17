/* loom64: the SCUMM v3 script interpreter for Loom, ported from loomrt (src/vm.c, src/opcodes.c)
 * to cc65: C89, 16-bit ints, static tables. Phase 0: the core and the common opcodes, to measure
 * code size and speed. GPLv2+. */
#ifndef LOOM64_VM_H
#define LOOM64_VM_H

#define NUM_SCRIPT_SLOT 20  /* phase 0 */
#define NUM_SCRIPT_LOCAL 25
#define NUM_VARS 800
#define MAX_NEST 15

#define SS_DEAD 0
#define SS_PAUSED 1
#define SS_RUNNING 2

#define WIO_ROOM 1
#define WIO_GLOBAL 2
#define WIO_LOCAL 3

typedef struct {
	unsigned offs;
	long delay;
	unsigned number;
	unsigned char status, where, freezeResistant, recursive, freezeCount, didexec, cutsceneOverride, cycle;
} ScriptSlot;

extern int vars[NUM_VARS];
extern int localvar[NUM_SCRIPT_SLOT][NUM_SCRIPT_LOCAL];
extern ScriptSlot slot[NUM_SCRIPT_SLOT];
extern unsigned char currentScript, opcode, fatal;
extern const unsigned char *scriptOrg;
extern const unsigned char *pc; /* in zero page (vmcore.s) */
#pragma zpsym("pc")
extern unsigned resultVar;

unsigned char fetchByte(void);
unsigned fetchWord(void);
int readVar(unsigned var);
void writeVar(unsigned var, int value);
void updateScriptPtr(void);
void executeScript(void);                            /* vmcore.s */
void __fastcall__ executeOpcodeC(unsigned char op); /* ops.c: what vmcore.s leaves to C */
void stopObjectCode(void);
void vm_fatal(unsigned char code);
/* phase 0: run a script at code (as global script number) in a fresh slot until it breaks or stops */
void runCode(const unsigned char *code, unsigned number);
void runAllScripts(void);

#endif
