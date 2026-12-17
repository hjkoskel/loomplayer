/* loom64: opcode handlers (loomrt src/opcodes.c): phase 0 has the operand helpers, the
 * arithmetic, comparisons and jumps, which are most of what Loom's scripts execute. GPLv2+. */
#include "vm.h"

#define PARAM_1 0x80
#define PARAM_2 0x40
#define PARAM_3 0x20

static int getVar(void) { return readVar(fetchWord()); }

static int getVarOrDirectByte(unsigned char mask) {
	if (opcode & mask) return getVar();
	return fetchByte();
}

static int getVarOrDirectWord(unsigned char mask) {
	if (opcode & mask) return getVar();
	return (int)fetchWord();
}

static void getResultPos(void) {
	unsigned a;
	resultVar = fetchWord();
	if (resultVar & 0x2000) {
		a = fetchWord();
		if (a & 0x2000) resultVar += readVar(a & ~0x2000);
		else resultVar += a & 0xFFF;
		resultVar &= ~0x2000;
	}
}

#define setResult(v) writeVar(resultVar, (v))

static void jumpRelative(unsigned char cond) {
	int offset = (int)fetchWord();
	if (!cond) pc += offset;
}

static void o_unimpl(void) { vm_fatal(0x80); }

#define HAVE_o_stopObjectCode
static void o_stopObjectCode(void) { stopObjectCode(); }

#define HAVE_o_breakHere
static void o_breakHere(void) {
	updateScriptPtr();
	currentScript = 0xFF;
}

#define HAVE_o_move
static void o_move(void) { getResultPos(); setResult(getVarOrDirectWord(PARAM_1)); }
#define HAVE_o_add
static void o_add(void) { int a; getResultPos(); a = getVarOrDirectWord(PARAM_1); setResult(readVar(resultVar) + a); }
#define HAVE_o_subtract
static void o_subtract(void) { int a; getResultPos(); a = getVarOrDirectWord(PARAM_1); setResult(readVar(resultVar) - a); }
#define HAVE_o_multiply
static void o_multiply(void) { int a; getResultPos(); a = getVarOrDirectWord(PARAM_1); setResult(readVar(resultVar) * a); }
#define HAVE_o_divide
static void o_divide(void) {
	int a;
	getResultPos();
	a = getVarOrDirectWord(PARAM_1);
	if (a == 0) { vm_fatal(8); return; }
	setResult(readVar(resultVar) / a);
}
#define HAVE_o_and
static void o_and(void) { int a; getResultPos(); a = getVarOrDirectWord(PARAM_1); setResult(readVar(resultVar) & a); }
#define HAVE_o_or
static void o_or(void) { int a; getResultPos(); a = getVarOrDirectWord(PARAM_1); setResult(readVar(resultVar) | a); }
#define HAVE_o_increment
static void o_increment(void) { getResultPos(); setResult(readVar(resultVar) + 1); }
#define HAVE_o_decrement
static void o_decrement(void) { getResultPos(); setResult(readVar(resultVar) - 1); }
#define HAVE_o_jumpRelative
static void o_jumpRelative(void) { jumpRelative(0); }
#define HAVE_o_equalZero
static void o_equalZero(void) { int a = getVar(); jumpRelative(a == 0); }
#define HAVE_o_notEqualZero
static void o_notEqualZero(void) { int a = getVar(); jumpRelative(a != 0); }
#define HAVE_o_isEqual
static void o_isEqual(void) { int a = getVar(), b = getVarOrDirectWord(PARAM_1); jumpRelative(b == a); }
#define HAVE_o_isNotEqual
static void o_isNotEqual(void) { int a = getVar(), b = getVarOrDirectWord(PARAM_1); jumpRelative(b != a); }
#define HAVE_o_isGreater
static void o_isGreater(void) { int a = getVar(), b = getVarOrDirectWord(PARAM_1); jumpRelative(b > a); }
#define HAVE_o_isGreaterEqual
static void o_isGreaterEqual(void) { int a = getVar(), b = getVarOrDirectWord(PARAM_1); jumpRelative(b >= a); }
#define HAVE_o_isLess
static void o_isLess(void) { int a = getVar(), b = getVarOrDirectWord(PARAM_1); jumpRelative(b < a); }
#define HAVE_o_isLessEqual
static void o_isLessEqual(void) { int a = getVar(), b = getVarOrDirectWord(PARAM_1); jumpRelative(b <= a); }

#define HAVE_o_setVarRange
static void o_setVarRange(void) {
	unsigned char n;
	getResultPos();
	n = fetchByte();
	do {
		setResult(opcode & 0x80 ? (int)fetchWord() : fetchByte());
		resultVar++;
	} while (--n);
}

#include "optab.h"

void __fastcall__ executeOpcodeC(unsigned char op) { optab[op](); }
