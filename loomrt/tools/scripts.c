/* loomrt tools - enumerate every script region in the game data. GPLv2+. */
#include "scripts.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *script_kind_name(ScriptKind k) {
	static const char *n[] = { "global", "entry", "exit", "local", "object" };
	return n[k];
}

static int cmp_u32(const void *a, const void *b) {
	uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
	return (x > y) - (x < y);
}

/* End of a room-relative region = next known structure start after `start`. */
static uint32_t next_boundary(const uint32_t *marks, int n, uint32_t start, uint32_t roomSize) {
	for (int i = 0; i < n; i++)
		if (marks[i] > start) return marks[i];
	return roomSize;
}

int scripts_enumerate(const LoomRes *r, ScriptVisitor visit, void *user, char *err, size_t errLen) {
	int count = 0;

	for (int i = 0; i < r->num[RT_SCRIPT]; i++) {
		uint32_t size;
		const uint8_t *p = res_get(r, RT_SCRIPT, i, &size);
		if (!p) continue;
		ScriptRegion s = { SK_GLOBAL, r->dir[RT_SCRIPT][i].file, i, p, 4, size, 0, {0}, {0}, 0 };
		visit(&s, user);
		count++;
	}

	for (int room = 0; room < r->num[RT_ROOM]; room++) {
		RoomInfo ri;
		if (!res_get(r, RT_ROOM, room, NULL)) continue;
		if (room_parse(r, room, &ri) != 0) {
			snprintf(err, errLen, "room %d: header parse failed", room);
			return -1;
		}
		/* boundary marks: everything with a known start inside the room chunk */
		uint32_t marks[3 * ROOM_MAX_OBJ + ROOM_MAX_LOCAL + 8];
		int nm = 0;
		if (ri.im00) marks[nm++] = ri.im00;
		if (ri.excd) marks[nm++] = ri.excd;
		if (ri.encd) marks[nm++] = ri.encd;
		if (ri.boxOffs) marks[nm++] = (uint32_t)ri.boxOffs;
		for (int i = 0; i < ri.numObjects; i++) {
			if (ri.obim[i]) marks[nm++] = ri.obim[i];
			marks[nm++] = ri.obcd[i];
		}
		for (int i = 0; i < ri.numLocal; i++) marks[nm++] = ri.localOffs[i];
		qsort(marks, (size_t)nm, sizeof(marks[0]), cmp_u32);

		if (ri.excd) {
			ScriptRegion s = { SK_EXIT, room, 10001, ri.p, ri.excd,
				next_boundary(marks, nm, ri.excd, ri.size), 0, {0}, {0}, 0 };
			visit(&s, user); count++;
		}
		if (ri.encd) {
			ScriptRegion s = { SK_ENTRY, room, 10002, ri.p, ri.encd,
				next_boundary(marks, nm, ri.encd, ri.size), 0, {0}, {0}, 0 };
			visit(&s, user); count++;
		}
		for (int i = 0; i < ri.numLocal; i++) {
			ScriptRegion s = { SK_LOCAL, room, ri.localId[i], ri.p, ri.localOffs[i],
				next_boundary(marks, nm, ri.localOffs[i], ri.size), 0, {0}, {0}, 0 };
			visit(&s, user); count++;
		}
		for (int i = 0; i < ri.numObjects; i++) {
			const uint8_t *objp = ri.p + ri.obcd[i];
			ObjCode oc;
			if (ri.obcd[i] + 18u > ri.size || obj_parse(objp, &oc) != 0 || ri.obcd[i] + (uint32_t)oc.size > ri.size) {
				snprintf(err, errLen, "room %d object #%d: bad OC block", room, i);
				return -1;
			}
			if (oc.numVerbs == 0) continue;
			ScriptRegion s;
			memset(&s, 0, sizeof(s));
			s.kind = SK_OBJECT;
			s.room = room;
			s.id = oc.id;
			s.base = objp;
			s.baseOffs = ri.obcd[i];
			s.end = oc.size;
			s.start = oc.size;
			s.numEntries = oc.numVerbs;
			for (int v = 0; v < oc.numVerbs; v++) {
				s.entryVerb[v] = oc.verb[v];
				s.entry[v] = oc.verbOffs[v];
				if (s.entry[v] < s.start) s.start = s.entry[v];
			}
			visit(&s, user);
			count++;
		}
	}
	return count;
}
