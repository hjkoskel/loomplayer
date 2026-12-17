/* loom64: the engine's fatal errors (loomrt's vm_fatal messages, as codes: G.fatalCode). GPLv2+. */
#ifndef LOOM64_FATAL_H
#define LOOM64_FATAL_H

enum {
	F_NONE,
	F_SCRIPT_BOUNDS,  /* script read out of bounds */
	F_VAR_READ,       /* variable out of range (read) */
	F_VAR_WRITE,      /* variable out of range (write) */
	F_LOCAL_READ,     /* local variable out of range (read) */
	F_LOCAL_WRITE,    /* local variable out of range (write) */
	F_VARBITS,        /* illegal varbits */
	F_GLOBAL_SCRIPT,  /* global script not available */
	F_SCRIPT_WHERE,   /* bad script type */
	F_SLOTS,          /* too many scripts running */
	F_NEST,           /* too many nested scripts */
	F_LOCAL_SCRIPT,   /* local script not in the room */
	F_CUTSCENE,       /* cutscene stack over- or underflow */
	F_SENTENCE,       /* sentence overflow */
	F_OPCODE,         /* an opcode loom64 does not implement */
	F_ACTOR,          /* invalid actor */
	F_OBJECT,         /* object table */
	F_ROOM,           /* room resource missing or malformed */
	F_VERB,           /* verb slots or verb data */
	F_STRING,         /* strings */
	F_HEAP,           /* a resource does not fit the heap */
	F_ARENA,          /* the arena (strings, names, verbs) is full */
	F_DIVIDE,         /* divide by zero */
	F_STACK,          /* the expression stack */
	F_BOX,            /* walk boxes */
	F_SOUND,          /* the sound queue */
	F_VALUE           /* a value outside 16 bits stored in a variable that keeps 16 (engine.h) */
};

#endif
