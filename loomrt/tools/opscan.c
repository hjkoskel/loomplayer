/* opscan - decode every script in Loom's data and report exactly which
 * opcodes / sub-opcodes are used. Defines the minimal VM. GPLv2+.
 *
 * Usage: opscan <datadir> [--verbose]
 *
 * Self-checks per region (linear sweep from start to end):
 *  - every byte decodes (no unknown opcode, no read past region end)
 *  - the sweep ends exactly at the region end (trailing bytes reported)
 *  - every jump target and object verb entry lands on an instruction start
 */
#include "../src/disasm.h"
#include "scripts.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_KEYS 1024

typedef struct { char key[40]; int count; int firstRoom; char firstWhere[48]; } KeyStat;

typedef struct {
	KeyStat keys[MAX_KEYS];
	int numKeys;
	int regions, insns, bytes;
	int errors, badJumps, badEntries, trailing, warnings;
	int verbose;
	int opcodeCount[256];
	const LoomRes *res;
	int refCount[4][256];          /* r c s S */
	char refWhere[4][256][48];
} Scan;

static int ref_index(char t) { return t == 'r' ? 0 : t == 'c' ? 1 : t == 's' ? 2 : 3; }

static void add_key(Scan *sc, const char *k, const ScriptRegion *s) {
	for (int i = 0; i < sc->numKeys; i++)
		if (!strcmp(sc->keys[i].key, k)) { sc->keys[i].count++; return; }
	if (sc->numKeys >= MAX_KEYS) return;
	KeyStat *ks = &sc->keys[sc->numKeys++];
	snprintf(ks->key, sizeof(ks->key), "%s", k);
	ks->count = 1;
	ks->firstRoom = s->room;
	snprintf(ks->firstWhere, sizeof(ks->firstWhere), "%s %d/%d", script_kind_name(s->kind), s->room, s->id);
}

static void where(const ScriptRegion *s, char *buf, size_t n) {
	snprintf(buf, n, "%s room/file %d id %d", script_kind_name(s->kind), s->room, s->id);
}

static void visit(const ScriptRegion *s, void *user) {
	Scan *sc = user;
	char w[80];
	where(s, w, sizeof(w));
	sc->regions++;

	uint32_t len = s->end;
	uint8_t *isStart = calloc(len + 1, 1);
	uint32_t *jumps = malloc(sizeof(uint32_t) * (len + 1));
	int nj = 0;

	uint32_t pc = s->start;
	char err[160];
	while (pc < s->end) {
		DisInsn in;
		int n = dis_decode(s->base, s->end, pc, &in, NULL, 0, err, sizeof(err));
		if (n < 0) {
			/* tolerate zero padding after the last instruction */
			int allZero = 1;
			for (uint32_t k = pc; k < s->end; k++) if (s->base[k]) { allZero = 0; break; }
			if (!allZero) {
				printf("ERROR %s @%04X: %s\n", w, pc, err);
				sc->errors++;
			} else {
				sc->trailing++;
			}
			break;
		}
		isStart[pc] = 1;
		sc->insns++;
		sc->bytes += n;
		sc->opcodeCount[in.opcode]++;
		for (int k = 0; k < in.numKeys; k++) add_key(sc, in.keys[k], s);
		if (in.warn) {
			sc->warnings++;
			if (sc->verbose) printf("WARN  %s @%04X: %s\n", w, pc, in.warnText);
		}
		if (in.hasJump) jumps[nj++] = in.jumpTarget;
		for (int k = 0; k < in.numRefs; k++) {
			int ti = ref_index(in.refs[k].type), id = in.refs[k].id;
			if (id < 0 || id > 255) continue;
			if (!sc->refCount[ti][id]++)
				snprintf(sc->refWhere[ti][id], sizeof(sc->refWhere[ti][id]), "%s %d/%d @%04X",
				         script_kind_name(s->kind), s->room, s->id, pc);
		}
		pc += (uint32_t)n;
	}
	isStart[s->end] = 1;   /* jumping to the very end = falling off */

	for (int i = 0; i < nj; i++) {
		if (jumps[i] < s->start || jumps[i] > s->end || !isStart[jumps[i]]) {
			printf("BADJMP %s -> %04X (region %04X..%04X)\n", w, jumps[i], s->start, s->end);
			sc->badJumps++;
		}
	}
	for (int i = 0; i < s->numEntries; i++) {
		if (s->entry[i] >= s->end || !isStart[s->entry[i]]) {
			printf("BADENTRY %s verb %d -> %04X\n", w, s->entryVerb[i], s->entry[i]);
			sc->badEntries++;
		}
	}
	free(isStart);
	free(jumps);
}

static int cmp_key(const void *a, const void *b) {
	return strcmp(((const KeyStat *)a)->key, ((const KeyStat *)b)->key);
}

int main(int argc, char **argv) {
	if (argc < 2) {
		fprintf(stderr, "usage: %s <datadir> [--verbose]\n", argv[0]);
		return 2;
	}
	static Scan sc;
	sc.verbose = argc > 2 && !strcmp(argv[2], "--verbose");

	static LoomRes r;
	char err[256];
	if (res_load(&r, argv[1], err, sizeof(err)) != 0) {
		fprintf(stderr, "load: %s\n", err);
		return 1;
	}
	if (scripts_enumerate(&r, visit, &sc, err, sizeof(err)) < 0) {
		fprintf(stderr, "enumerate: %s\n", err);
		return 1;
	}

	/* immediate references to resources that cannot be loaded */
	static const int rtype[4] = { RT_ROOM, RT_COSTUME, RT_SCRIPT, RT_SOUND };
	static const char *rstat[4] = { "ok", "not listed", "file missing", "stale index entry" };
	int badRefs = 0;
	for (int ti = 0; ti < 4; ti++)
		for (int id = 0; id < 256; id++) {
			if (!sc.refCount[ti][id]) continue;
			int st = res_status(&r, rtype[ti], id);
			if (st == 0) continue;
			printf("BADREF %s %d (%s), %d refs, first at %s\n", res_type_name(rtype[ti]), id, rstat[st],
			       sc.refCount[ti][id], sc.refWhere[ti][id]);
			badRefs++;
		}

	qsort(sc.keys, (size_t)sc.numKeys, sizeof(sc.keys[0]), cmp_key);
	printf("\n# Opcode coverage (Loom DOS/EGA)\n\n");
	printf("regions %d, instructions %d, bytes %d\n", sc.regions, sc.insns, sc.bytes);
	printf("unloadable immediate resource references %d\n", badRefs);
	printf("errors %d, bad jumps %d, bad entries %d, zero-padded tails %d, data-dependent decodes %d\n\n",
	       sc.errors, sc.badJumps, sc.badEntries, sc.trailing, sc.warnings);

	printf("## Handlers and sub-operations used\n\n| key | count | first seen |\n|---|---:|---|\n");
	for (int i = 0; i < sc.numKeys; i++)
		printf("| %s | %d | %s |\n", sc.keys[i].key, sc.keys[i].count, sc.keys[i].firstWhere);

	printf("\n## Raw opcode bytes used\n\n");
	int used = 0;
	for (int op = 0; op < 256; op++) {
		if (!sc.opcodeCount[op]) continue;
		printf("0x%02X %-18s %d\n", op, dis_opcode_name((uint8_t)op), sc.opcodeCount[op]);
		used++;
	}
	printf("\n%d distinct opcode bytes, %d distinct handler/sub-op keys\n", used, sc.numKeys);

	res_free(&r);
	return (sc.errors || sc.badJumps || sc.badEntries) ? 1 : 0;
}
