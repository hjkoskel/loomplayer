/* loomrt - SCUMM v3 (Loom DOS/EGA) bytecode decoder.
 * Opcode table and operand encodings derived from ScummVM
 * engines/scumm/script_v5.cpp, script_v4.cpp, script_v3.cpp (GPLv2+). */
#ifndef LOOMRT_DISASM_H
#define LOOMRT_DISASM_H

#include <stddef.h>
#include <stdint.h>

#define DIS_MAX_KEYS 8

typedef struct {
	uint8_t opcode;
	const char *name;      /* handler name, e.g. "actorOps" */
	int len;               /* bytes consumed */
	int hasJump;
	uint32_t jumpTarget;   /* absolute pc (for hasJump) */
	int endsFlow;          /* stopObjectCode / unconditional jump */
	int numKeys;           /* coverage keys: "actorOps/SO_COSTUME", ... */
	char keys[DIS_MAX_KEYS * 4][40];
	int numRefs;           /* immediate resource references */
	struct { char type; int id; } refs[8];   /* type: 'r' room, 'c' costume, 's' script, 'S' sound */
	int warn;              /* data-dependent decode (e.g. doSentence via var) */
	char warnText[96];
} DisInsn;

/* Name of the handler bound to an opcode in Loom's v3 table (NULL = unused). */
const char *dis_opcode_name(uint8_t op);

/* Decode one instruction at code[pc] (code has codeLen bytes).
 * Writes a text rendering to text (may be NULL). Returns instruction length,
 * or -1 on error (unknown opcode / runs past codeLen); errText set on error. */
int dis_decode(const uint8_t *code, uint32_t codeLen, uint32_t pc, DisInsn *ins,
               char *text, size_t textLen, char *errText, size_t errLen);

/* handler id (ophandlers.h) for an opcode byte; H_NONE = invalid */
int dis_handler(uint8_t op);

#endif
