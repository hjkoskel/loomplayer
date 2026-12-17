/* loomrt tools - enumerate every script region in the game data. GPLv2+. */
#ifndef LOOMRT_SCRIPTS_H
#define LOOMRT_SCRIPTS_H

#include "../src/res.h"

typedef enum { SK_GLOBAL, SK_ENTRY, SK_EXIT, SK_LOCAL, SK_OBJECT } ScriptKind;

typedef struct {
	ScriptKind kind;
	int room;           /* room for room-based scripts, file for global */
	int id;             /* global/local script id, object id */
	const uint8_t *base;/* pointer the script offsets are relative to */
	uint32_t start;     /* first code byte (relative to base) */
	uint32_t end;       /* one past last byte (relative to base) */
	int numEntries;     /* object verb entries (all relative to base) */
	uint8_t entryVerb[64];
	uint32_t entry[64];
	uint32_t baseOffs;  /* an object's: its code block's place in the room (the engine counts from there) */
} ScriptRegion;

typedef void (*ScriptVisitor)(const ScriptRegion *s, void *user);

/* Calls visit for every global script, every room entry/exit/local script and
 * every object code block. Returns number of regions visited, -1 on error. */
int scripts_enumerate(const LoomRes *r, ScriptVisitor visit, void *user, char *err, size_t errLen);

const char *script_kind_name(ScriptKind k);

#endif
