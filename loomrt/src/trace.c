/* loomrt - loomtrace v1 writer, same records as tools/scummvm-trace.patch. GPLv2+. */
#include "trace.h"

#include <string.h>

#include "engine.h"

typedef struct { int room, x, y, costume, facing, moving, visible, elevation, walkbox; } ActRec;

static struct {
	FILE *f;
	int ops;
	unsigned frame;
	int32_t vars[NUM_VARS];
	ScriptSlot slots[NUM_SCRIPT_SLOT];
	ActRec act[NUM_ACTORS];
	uint8_t objState[1000], objOwner[1000];
	uint32_t objClass[1000];
} T;

static void op_hook(int slot, int number, uint32_t offs, uint8_t opcode) {
	if (T.ops) fprintf(T.f, "X %d %d %u %02X\n", slot, number, offs, opcode);
}

static void rand_hook(int max, int value) { fprintf(T.f, "R %d %d\n", max, value); }

static void sound_hook(int snd, int running) { fprintf(T.f, "N %d %d\n", snd, running); }

static void text_hook(int slot, const uint8_t *msg) {
	if (!msg) return;
	fprintf(T.f, "T %d ", slot);
	for (const uint8_t *p = msg; *p; p++) {
		if (*p == 0xFF && p[1]) {
			uint8_t code = p[1];
			fprintf(T.f, "\\xFF%02X", code);
			p++;
			if (code != 1 && code != 2 && code != 3 && code != 8) {
				if (!p[1] || !p[2]) break;
				fprintf(T.f, "%02X%02X", p[1], p[2]);
				p += 2;
			}
		} else if (*p >= 32 && *p < 127 && *p != '\\') {
			fputc(*p, T.f);
		} else {
			fprintf(T.f, "\\x%02X", *p);
		}
	}
	fputc('\n', T.f);
}

void trace_open(FILE *f, int ops) {
	memset(&T, 0, sizeof(T));
	T.f = f;
	T.ops = ops;
	for (int i = 0; i < NUM_ACTORS; i++) {
		ActRec r = { -1, -1, -1, -1, -1, -1, -1, -1, -1 };
		T.act[i] = r;
	}
	G.opHook = op_hook;
	G.randHook = rand_hook;
	G.textHook = text_hook;
	G.soundHook = sound_hook;
	fprintf(f, "H loomtrace 1 vars=%d objects=%d actors=%d slots=%d\n", NUM_VARS, G.numGlobalObjects, NUM_ACTORS, NUM_SCRIPT_SLOT);
}

void trace_close(void) {
	if (T.f) fflush(T.f);
	G.opHook = NULL;
	G.randHook = NULL;
	G.textHook = NULL;
	G.soundHook = NULL;
	T.f = NULL;
}

void trace_frame_begin(int delta, int lbtn, int rbtn) {
	if (!T.f) return;
	T.frame++;
	fprintf(T.f, "F %u delta=%d room=%d cam=%d\n", T.frame, delta, G.currentRoom, G.camera.curX);
	fprintf(T.f, "I %d %d %d %d %d\n", G.mouseX, G.mouseY, lbtn, rbtn, G.mouseAndKeyboardStat);
}

void trace_frame_end(void) {
	if (!T.f) return;
	fprintf(T.f, "M %d\n", VAR(VAR_MUSIC_TIMER));
	for (int i = 0; i < NUM_VARS; i++)
		if (G.vars[i] != T.vars[i]) {
			fprintf(T.f, "V %d %d\n", i, G.vars[i]);
			T.vars[i] = G.vars[i];
		}
	for (int i = 0; i < NUM_SCRIPT_SLOT; i++) {
		const ScriptSlot *s = &G.slot[i];
		ScriptSlot *o = &T.slots[i];
		if (s->number != o->number || s->status != o->status || s->where != o->where || s->offs != o->offs ||
		    s->delay != o->delay || s->freezeCount != o->freezeCount || s->cutsceneOverride != o->cutsceneOverride) {
			fprintf(T.f, "S %d num=%d st=%d where=%d offs=%u delay=%d freeze=%d cso=%d\n", i, s->number, s->status,
			        s->where, s->offs, s->delay, s->freezeCount, s->cutsceneOverride);
			*o = *s;
		}
	}
	for (int i = 1; i < NUM_ACTORS; i++) {
		const Actor *a = &G.actors[i];
		ActRec n = { a->room, a->x, a->y, a->costume, a->facing, a->moving, a->visible ? 1 : 0, a->elevation, a->walkbox };
		if (memcmp(&n, &T.act[i], sizeof(n)) != 0) {
			fprintf(T.f, "A %d room=%d x=%d y=%d cost=%d face=%d mov=%d vis=%d elev=%d box=%d\n", i, n.room, n.x, n.y,
			        n.costume, n.facing, n.moving, n.visible, n.elevation, n.walkbox);
			T.act[i] = n;
		}
	}
	for (int i = 0; i < G.numGlobalObjects; i++) {
		if (G.objState[i] != T.objState[i] || G.objOwner[i] != T.objOwner[i]) {
			fprintf(T.f, "O %d state=%d owner=%d\n", i, G.objState[i], G.objOwner[i]);
			T.objState[i] = G.objState[i];
			T.objOwner[i] = G.objOwner[i];
		}
		if (G.classData[i] != T.objClass[i]) {
			fprintf(T.f, "C %d %u\n", i, G.classData[i]);
			T.objClass[i] = G.classData[i];
		}
	}
	fflush(T.f);
}
