/* loomdis - disassemble Loom scripts. GPLv2+.
 *
 * Usage:
 *   loomdis <datadir> global <n>
 *   loomdis <datadir> room <r> [entry|exit|local <id>|object <id>|all]
 *   loomdis <datadir> all          (everything; large output)
 *
 * Output is derived from the game data (fine in this private repository).
 */
#include "../src/disasm.h"
#include "scripts.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
	int kind;          /* -1 = any */
	int room;          /* -1 = any */
	int id;            /* -1 = any */
	int found;
} Filter;

static void dump(const ScriptRegion *s) {
	printf("\n=== %s room/file %d id %d  [%04X..%04X)\n", script_kind_name(s->kind), s->room, s->id, s->start, s->end);
	if (s->kind == SK_OBJECT) {
		ObjCode oc;
		obj_parse(s->base, &oc);
		printf("    object %d \"%s\" x=%d y=%d w=%d h=%d parent=%d/%d walk=(%d,%d) dir=%d room-offset=%04X\n",
		       oc.id, oc.name, oc.x, oc.y, oc.width, oc.height, oc.parent, oc.parentState,
		       oc.walkX, oc.walkY, oc.actorDir, (unsigned)s->baseOffs);
		for (int i = 0; i < s->numEntries; i++)
			printf("    verb %3d -> %04X\n", s->entryVerb[i], s->entry[i]);
	}
	uint32_t pc = s->start;
	char text[2048], err[160];
	while (pc < s->end) {
		DisInsn in;
		int n = dis_decode(s->base, s->end, pc, &in, text, sizeof(text), err, sizeof(err));
		for (int i = 0; i < s->numEntries; i++)
			if (s->entry[i] == pc) printf("  ; verb %d\n", s->entryVerb[i]);
		if (n < 0) {
			printf("  %04X: <%s>\n", pc, err);
			break;
		}
		printf("  %04X: [%02X] %s%s%s\n", pc, in.opcode, text, in.warn ? "   ; WARN " : "", in.warn ? in.warnText : "");
		pc += (uint32_t)n;
	}
}

static void visit(const ScriptRegion *s, void *user) {
	Filter *f = user;
	if (f->kind >= 0 && (int)s->kind != f->kind) return;
	if (f->room >= 0 && s->room != f->room && s->kind != SK_GLOBAL) return;
	if (f->id >= 0 && s->id != f->id) return;
	if (f->kind < 0 && f->room >= 0 && s->kind == SK_GLOBAL) return;
	f->found++;
	dump(s);
}

int main(int argc, char **argv) {
	if (argc < 3) {
		fprintf(stderr, "usage: %s <datadir> global <n> | room <r> [entry|exit|local <id>|object <id>|all] | all\n", argv[0]);
		return 2;
	}
	static LoomRes r;
	char err[256];
	if (res_load(&r, argv[1], err, sizeof(err)) != 0) {
		fprintf(stderr, "load: %s\n", err);
		return 1;
	}
	Filter f = { -1, -1, -1, 0 };
	if (!strcmp(argv[2], "global") && argc > 3) {
		f.kind = SK_GLOBAL; f.id = atoi(argv[3]);
	} else if (!strcmp(argv[2], "room") && argc > 3) {
		f.room = atoi(argv[3]);
		if (argc > 4) {
			if (!strcmp(argv[4], "entry")) f.kind = SK_ENTRY;
			else if (!strcmp(argv[4], "exit")) f.kind = SK_EXIT;
			else if (!strcmp(argv[4], "local") && argc > 5) { f.kind = SK_LOCAL; f.id = atoi(argv[5]); }
			else if (!strcmp(argv[4], "object") && argc > 5) { f.kind = SK_OBJECT; f.id = atoi(argv[5]); }
		}
	} else if (strcmp(argv[2], "all") != 0) {
		fprintf(stderr, "bad arguments\n");
		return 2;
	}
	if (scripts_enumerate(&r, visit, &f, err, sizeof(err)) < 0) {
		fprintf(stderr, "enumerate: %s\n", err);
		return 1;
	}
	if (!f.found) fprintf(stderr, "no matching script\n");
	res_free(&r);
	return f.found ? 0 : 1;
}
