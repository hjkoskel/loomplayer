/* loomrun - headless loomrt runner and differential tester.
 *
 *   loomrun DATA [--frames N] [--trace OUT] [--ops]
 *   loomrun DATA --replay REF.trace [--trace OUT] [--max-diffs N]
 *   loomrun DATA ... --ppm FRAME OUT.ppm     (dump the composed screen after FRAME)
 *   loomrun DATA ... --c64 PACK.c64pak       (--ppm and --video show the C64 mode, src/c64.h)
 *   loomrun DATA ... --c64 PACK --ppm F OUT --vic VIC   (also the frame as VIC-II state, for loom64)
 *   loomrun DATA ... --c64 PACK --vic-every N OUT   (composes every frame, as loom64 does, and writes every
 *            Nth frame's VIC-II state: u32 frame, then c64_vic_dump's form; loom64's phase 4 check)
 *   loomrun DATA ... --c64 PACK --video /dev/null --c64-scenes-out T   (each room's shared sprite colours)
 *   loomrun DATA ... --c64 PACK --video /dev/null --c64-scenes T       (the per-scene colour rule, compared)
 *   loomrun DATA ... --resuse OUT            (each resource and cel the first time a room visit uses it, for loom64)
 *   loomrun DATA ... --celuse OUT            (each costume cel drawn, per frame, for loom64)
 *   loomrun DATA ... --maxima                (the most the run uses of each engine table, for loom64's sizes)
 *   loomrun DATA ... --l64timer OUT          (each frame's music timer as updateMusicTimer sets it: "U frame value",
 *                                             for loom64's phase 3 replay)
 *   loomrun DATA ... --sid FILE.sid          (--pcm and --video sound like a C64: SID mode, src/sidplay.h)
 *   loomrun DATA ... --video OUT             (raw rgb24 320x200 at 60 fps, cursor included: each picture
 *                                             repeated per jiffy it is shown, in step with --pcm; a FIFO works)
 *   loomrun DATA ... --input FILE            (lines as LOOM_INPUT: "<frame> <x> <y> [L|R|K<key>|V..|S..]")
 *   loomrun DATA ... --pcm OUT.pcm           (sound output, raw s16le mono 44100 Hz; without it AdLib skips synthesis)
 *   loomrun DATA ... --boxes                 (list the final room's walk boxes)
 *   loomrun DATA ... --objects               (list the final room's objects, actors, verbs and drafts)
 *   loomrun DATA ... --until COND[:N] FROM   (stop when COND holds N frames in a row, from FROM:
 *                                             idle, room=R, var=V=X, bit=B.N=X)
 *   loomrun DATA ... --seed N                (random seed, default 1 like ScummVM --random-seed=1)
 *   loomrun DATA ... --sound adlib|speaker   (music device, default speaker; sets VAR_SOUNDCARD 3 / 0)
 *   loomrun DATA ... --savedir DIR           (save games; default $LOOMRT_SAVEDIR or the user data dir)
 *   loomrun DATA ... --profile OUT           (every script instruction run, counted: "where room number
 *                                             offset count" lines after a "P frames F ops N max M" line;
 *                                             tools/pseudoscript.py --profile shows them)
 *
 * Replay applies the reference trace's per-frame delta, input (I), random
 * numbers (R), music timer (M) and isSoundRunning results (N), then compares
 * the V/S/A/O/C/T records loomrt produces with the reference, frame by frame.
 * With --sound-check (references made with LOOM_AUDIO_SYNC) M and N are
 * compared instead of injected. Replays run in ScummVM's fast mode, like the
 * references (no actor walk sounds). GPLv2+. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/engine.h"
#include "../src/render.h"
#include "../src/save.h"
#include "../src/c64.h"
#include "../src/sound.h"
#include "../src/trace.h"

typedef struct {
	int delta, mx, my, lb, rb;
	int music;
	int *rnd;
	int nrnd, rpos;
	int *snd; /* isSoundRunning results */
	int nsnd, spos;
	char **recs; /* compared records */
	int nrecs;
} RefFrame;

/* --objects: what is on screen, in the screen coordinates --input uses */
static void print_name(const uint8_t *n) {
	putchar('"');
	for (; n && *n; n++) putchar(*n >= 32 && *n < 127 ? *n : '?');
	putchar('"');
}

static void dump_objects(void) {
	int left = G.screenStartStrip * 8, ego = G.vars[VAR_EGO];
	printf("state: room %d userput %d cursor %d cutscene %d ego %d camera %d\n", G.currentRoom, G.userPut,
	       G.cursorState, G.cutSceneStackPointer, ego, G.camera.curX);
	for (int i = 1; i < NUM_LOCAL_OBJECTS; i++) {
		ObjectData *o = &G.objs[i];
		if (o->objNr < 1) continue;
		int sx = o->x - left, sy = o->y + G.screenB;
		printf("obj %4d %-24s", o->objNr, "");
		print_name(getObjOrActorName(o->objNr));
		printf(" state %d%s%s at %d,%d size %dx%d click %d,%d\n", o->state,
		       getClass(o->objNr, kObjectClassUntouchable) ? " untouchable" : "",
		       findObject(o->x + o->width / 2, o->y + o->height / 2) == o->objNr ? "" : " (hidden)", sx, sy, o->width,
		       o->height, sx + o->width / 2, sy + o->height / 2);
	}
	for (int i = 1; i < NUM_ACTORS; i++) {
		Actor *a = &G.actors[i];
		if (a->room != G.currentRoom || !a->visible) continue;
		printf("actor %2d%s ", i, i == ego ? " (ego)" : "");
		print_name(getObjOrActorName(i));
		printf(" at %d,%d screen %d,%d moving %d\n", a->x, a->y, a->x - left, a->y + G.screenB, a->moving);
	}
	static const char *draftNames[16] = { "opening", "straw", "dyeing", "nightvision", "twisting", "sleep",
		"emptying", "invisibility", "terror", "sharpening", "reflection", "healing", "silence", "shaping", "unmaking",
		"transcendence" };
	printf("notes known: %d\n", G.vars[122]);
	for (int i = 0; i < 16; i++) {
		int d = G.vars[50 + 2 * i];
		int vv = G.vars[51 + 2 * i];
		printf("draft %-13s %c%c%c%c verb %d/%d%s%s\n", draftNames[i], "cdefgabC"[d & 7], "cdefgabC"[(d >> 3) & 7],
		       "cdefgabC"[(d >> 6) & 7], "cdefgabC"[(d >> 9) & 7], vv & 0xFF, (vv >> 8) & 0xFF,
		       d & 0x2000 ? " known" : "", d & 0x4000 ? " used" : "");
	}
	for (int i = 0; i < NUM_VERBS; i++) {
		VerbSlot *v = &G.verbs[i];
		if (!v->verbid || v->curmode != 1) continue;
		printf("verb %3d slot %2d at %d,%d-%d,%d ", v->verbid, i, v->x, v->y, v->right, v->bottom);
		if (v->type == 0 && v->data) print_name(v->data);
		putchar('\n');
	}
}

/* --until: idle = the player has control and nothing is going on;
 * room=N; var=N=V */
static const char *untilCond;
/* --profile: instructions run, by (where, room, script number, offset) */
#define PROF_SIZE (1 << 20)
static struct { uint64_t key; uint32_t n; } *prof;
static void (*profNext)(int slot, int number, uint32_t offs, uint8_t opcode);
static uint64_t profOps, profTickOps, profMax;
static void prof_hook(int slot, int number, uint32_t offs, uint8_t opcode) {
	ScriptSlot *s = &G.slot[slot];
	int room = s->where == WIO_GLOBAL ? 0 : G.currentRoom;
	uint64_t key = ((uint64_t)s->where << 56 | (uint64_t)room << 48 | (uint64_t)(number & 0xFFFF) << 32 | offs) + 1;
	uint32_t h = (uint32_t)((key * 0x9E3779B97F4A7C15ull) >> 44);
	while (prof[h].key && prof[h].key != key) h = (h + 1) & (PROF_SIZE - 1);
	prof[h].key = key;
	prof[h].n++;
	profOps++;
	profTickOps++;
	if (profNext) profNext(slot, number, offs, opcode);
}
static void prof_write(const char *path, int frames) {
	FILE *f = fopen(path, "w");
	if (!f) { perror(path); return; }
	fprintf(f, "P frames %d ops %llu max %llu\n", frames, (unsigned long long)profOps, (unsigned long long)profMax);
	for (uint32_t i = 0; i < PROF_SIZE; i++)
		if (prof[i].key) {
			uint64_t k = prof[i].key - 1;
			fprintf(f, "%d %d %d %u %u\n", (int)(k >> 56), (int)(k >> 48 & 0xFF), (int)(k >> 32 & 0xFFFF), (unsigned)(k & 0xFFFFFFFF), prof[i].n);
		}
	fclose(f);
}

static int untilHold = 1, untilRun;
static int until_holds(const char *c) {
	if (!strcmp(c, "idle")) {
		Actor *e = G.vars[VAR_EGO] > 0 && G.vars[VAR_EGO] < NUM_ACTORS ? &G.actors[G.vars[VAR_EGO]] : NULL;
		return G.userPut > 0 && G.cursorState > 0 && G.cutSceneStackPointer == 0 && !G.haveMsg && G.sentenceNum == 0 &&
		       (!e || !e->moving);
	}
	if (!strncmp(c, "room=", 5)) return G.currentRoom == atoi(c + 5);
	if (!strncmp(c, "bit=", 4)) { /* bit=214.15=0 */
		int a = 0, b = 0, v = 0;
		if (sscanf(c + 4, "%d.%d=%d", &a, &b, &v) != 3) return 0;
		return vm_read_var(0x8000u | (unsigned)(a << 4 | b)) == v;
	}
	if (!strncmp(c, "var=", 4)) {
		int v = atoi(c + 4);
		const char *eq = strchr(c + 4, '=');
		return eq && v >= 0 && v < NUM_VARS && G.vars[v] == atoi(eq + 1);
	}
	return 0;
}

typedef struct { int frame, x, y, code, val; char kind; } InEv;
static InEv *inEv;
static int nInEv, inPos;

static RefFrame *ref;
static int nref;
static int curFrame;

static int is_compared(const char *l) {
	return (l[0] == 'V' || l[0] == 'S' || l[0] == 'A' || l[0] == 'O' || l[0] == 'C' || l[0] == 'T') && l[1] == ' ';
}

static void push_rec(RefFrame *f, const char *l) {
	f->recs = realloc(f->recs, sizeof(char *) * (size_t)(f->nrecs + 1));
	f->recs[f->nrecs++] = strdup(l);
}

/* parse a trace into frames; frame index 0 = records before the first F */
static RefFrame *load_trace(const char *path, int *count) {
	FILE *f = fopen(path, "r");
	if (!f) { perror(path); return NULL; }
	RefFrame *fr = calloc(1, sizeof(RefFrame));
	int n = 1;
	char line[4096];
	while (fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\r\n")] = 0;
		RefFrame *c = &fr[n - 1];
		if (line[0] == 'F' && line[1] == ' ') {
			fr = realloc(fr, sizeof(RefFrame) * (size_t)(n + 1));
			memset(&fr[n], 0, sizeof(RefFrame));
			c = &fr[n++];
			c->music = -1;
			char *d = strstr(line, "delta=");
			c->delta = d ? atoi(d + 6) : 1;
		} else if (line[0] == 'I' && line[1] == ' ') {
			sscanf(line + 2, "%d %d %d %d", &c->mx, &c->my, &c->lb, &c->rb);
		} else if (line[0] == 'R' && line[1] == ' ') {
			int mx, v;
			if (sscanf(line + 2, "%d %d", &mx, &v) == 2) {
				c->rnd = realloc(c->rnd, sizeof(int) * (size_t)(c->nrnd + 1));
				c->rnd[c->nrnd++] = v;
			}
			push_rec(c, line);
		} else if (line[0] == 'N' && line[1] == ' ') {
			int id, v;
			if (sscanf(line + 2, "%d %d", &id, &v) == 2) {
				c->snd = realloc(c->snd, sizeof(int) * (size_t)(c->nsnd + 1));
				c->snd[c->nsnd++] = v;
			}
			push_rec(c, line);
		} else if (line[0] == 'M' && line[1] == ' ') {
			c->music = atoi(line + 2);
		} else if (is_compared(line)) {
			push_rec(c, line);
		}
	}
	fclose(f);
	*count = n;
	return fr;
}

static int replay_random(int max, void *user) {
	(void)user;
	if (curFrame < nref) {
		RefFrame *f = &ref[curFrame];
		if (f->rpos < f->nrnd) return f->rnd[f->rpos++];
	}
	return max > 0 ? rand() % (max + 1) : 0;
}

/* test hooks shared with the ScummVM patch: V<var>=<val>, S<script>[,<arg>] */
static void apply_hook(const InEv *e) {
	if (e->kind == 'V') {
		vm_write_var((unsigned)e->code, e->val);
	} else if (e->kind == 'S') {
		int args[NUM_SCRIPT_LOCAL] = { 0 };
		args[0] = e->val;
		runScript(e->code, 0, 0, args);
	}
}

static int load_input(const char *path) {
	FILE *f = fopen(path, "r");
	if (!f) { perror(path); return -1; }
	char line[128];
	while (fgets(line, sizeof(line), f)) {
		int fr, x, y;
		char act[16] = "";
		if (line[0] == '#' || sscanf(line, "%d %d %d %15s", &fr, &x, &y, act) < 3) continue;
		inEv = realloc(inEv, sizeof(InEv) * (size_t)(nInEv + 1));
		InEv *e = &inEv[nInEv++];
		e->frame = fr;
		e->x = x;
		e->y = y;
		e->kind = act[0] ? act[0] : 'M';
		e->code = act[0] ? atoi(act + 1) : 0;
		const char *sep = strpbrk(act + 1, "=,");
		e->val = sep ? atoi(sep + 1) : 0;
	}
	fclose(f);
	return 0;
}

static int replay_sound(int snd, int running, void *user) {
	(void)snd;
	(void)user;
	if (curFrame < nref) {
		RefFrame *f = &ref[curFrame];
		if (f->spos < f->nsnd) return f->snd[f->spos++];
	}
	return running;
}

static const uint8_t *banner_msg(int *cut) {
	*cut = G.restartQuery && !G.paused;
	return G.paused ? G.strings[4] : G.restartQuery ? G.strings[5] : NULL;
}

static int write_ppm(const char *path) {
	static uint8_t px[SCREEN_W * SCREEN_H];
	if (c64_active()) {
		static uint8_t rgb[SCREEN_W * SCREEN_H * 3];
		int cut;
		const uint8_t *b = banner_msg(&cut);
		c64_compose(rgb, b, 12, cut);
		FILE *f = fopen(path, "wb");
		if (!f) { perror(path); return -1; }
		fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
		fwrite(rgb, 1, sizeof(rgb), f);
		fclose(f);
		return 0;
	}
	render_compose(px);
	if (G.paused) render_banner(px, G.strings[4], 12, 0);
	else if (G.restartQuery) render_banner(px, G.strings[5], 12, 1);
	FILE *f = fopen(path, "wb");
	if (!f) { perror(path); return -1; }
	fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
	for (int i = 0; i < SCREEN_W * SCREEN_H; i++) fwrite(display_rgb(px[i]), 1, 3, f);
	fclose(f);
	return 0;
}

/* --video: the screen as the player sees it (with the cursor), raw rgb24 320x200 at a constant 60 fps */
static void compose_rgb(uint8_t *rgb) {
	static uint8_t px[SCREEN_W * SCREEN_H];
	if (c64_active()) {
		int cut;
		const uint8_t *b = banner_msg(&cut);
		c64_compose(rgb, b, 12, cut);
		return;
	}
	render_compose(px);
	if (G.paused) render_banner(px, G.strings[4], 12, 0);
	else if (G.restartQuery) render_banner(px, G.strings[5], 12, 1);
	for (int i = 0; i < SCREEN_W * SCREEN_H; i++) memcpy(&rgb[i * 3], display_rgb(px[i]), 3);
	uint16_t rows[16];
	int hx, hy, color;
	if (!cursor_get(rows, &hx, &hy, &color)) return;
	const uint8_t *c = display_rgb((uint8_t)color);
	for (int y = 0; y < 16; y++)
		for (int x = 0; x < 16; x++) {
			if (!(rows[y] & (1 << (15 - x)))) continue;
			int sx = G.mouseX - hx + x, sy = G.mouseY - hy + y;
			if (sx < 0 || sx >= SCREEN_W || sy < 0 || sy >= SCREEN_H) continue;
			memcpy(&rgb[(sy * SCREEN_W + sx) * 3], c, 3);
		}
}

static int diff_traces(RefFrame *a, int na, RefFrame *b, int nb, int maxDiffs) {
	int n = na < nb ? na : nb, shown = 0;
	for (int i = 0; i < n && shown < maxDiffs; i++) {
		RefFrame *x = &a[i], *y = &b[i];
		int same = x->nrecs == y->nrecs;
		for (int k = 0; same && k < x->nrecs; k++) same = strcmp(x->recs[k], y->recs[k]) == 0;
		if (same) continue;
		shown++;
		printf("=== frame %d differs (ref %d records, loomrt %d)\n", i, x->nrecs, y->nrecs);
		int lines = 0;
		for (int k = 0; k < x->nrecs && lines < 40; k++) {
			int found = 0;
			for (int j = 0; j < y->nrecs && !found; j++) found = strcmp(x->recs[k], y->recs[j]) == 0;
			if (!found) { printf("  ref   : %s\n", x->recs[k]); lines++; }
		}
		for (int k = 0; k < y->nrecs && lines < 80; k++) {
			int found = 0;
			for (int j = 0; j < x->nrecs && !found; j++) found = strcmp(y->recs[k], x->recs[j]) == 0;
			if (!found) { printf("  loomrt: %s\n", y->recs[k]); lines++; }
		}
		if (lines == 0) printf("  (same records, different order)\n");
	}
	if (shown == 0) printf("traces match for %d frames\n", n - 1);
	return shown;
}

/* --resuse: every room change ("R room"), then each resource the first time this visit uses it
 * ("U room type id"), each costume cel the first time this visit draws it ("C room costume offset"),
 * and every verb image copied ("V room fromRoom object"), in playing order; loom64's mkdisks lays out
 * its disks and the rooms' cel lists from this */
static FILE *resUse;
static uint8_t resSeen[100][RT_COUNT][32];
static int resLastRoom = -1;
static uint32_t celSeen[8192]; /* this visit's cels drawn: costume << 16 | offset, + 1 (0 = empty) */
static void res_use(int type, int idx) {
	int room = G.currentRoom;
	if (room < 0 || room >= 100 || idx < 0 || idx >= 256) return;
	if (room != resLastRoom) {
		fprintf(resUse, "R %d\n", resLastRoom = room);
		memset(resSeen[room], 0, sizeof(resSeen[room]));
		memset(celSeen, 0, sizeof(celSeen));
	}
	if (resSeen[room][type][idx >> 3] & (1 << (idx & 7))) return;
	resSeen[room][type][idx >> 3] |= (uint8_t)(1 << (idx & 7));
	fprintf(resUse, "U %d %s %d\n", room, res_type_name(type), idx);
}
/* --l64timer: updateMusicTimer's value each frame */
static FILE *l64timer;
static void l64timer_hook(int value) { fprintf(l64timer, "U %d %d\n", curFrame, value); }

/* --maxima: the most each engine table holds at a frame end, so loom64 can size its state */
static struct {
	int objects, verbSlot, verbData, nest, cutscene, sentence, inventory, stack, scriptSlot, actorName, strings, string,
	    localScriptOffsets, boxes, boxMatrix, charsetBuf, newNames;
} mx;

static void maxima_frame(void) {
#define MX(f, v) do { if ((v) > mx.f) mx.f = (v); } while (0)
	MX(objects, G.numObjectsInRoom);
	for (int i = 0; i < NUM_VERBS; i++)
		if (G.verbs[i].verbid) {
			MX(verbSlot, i);
			MX(verbData, G.verbs[i].dataSize);
		}
	MX(nest, G.numNestedScripts);
	MX(cutscene, G.cutSceneStackPointer);
	MX(sentence, G.sentenceNum);
	{
		int n = 0;
		for (int i = 0; i < NUM_INVENTORY; i++) n += G.inventory[i] != 0;
		MX(inventory, n);
	}
	MX(stack, G.stackPos);
	for (int i = 0; i < NUM_SCRIPT_SLOT; i++)
		if (G.slot[i].status != ssDead) MX(scriptSlot, i);
	for (int i = 0; i < NUM_ACTORS; i++) MX(actorName, (int)strlen((const char *)G.actors[i].name));
	{
		int n = 0;
		for (int i = 0; i < NUM_STRINGS; i++)
			if (G.strings[i]) {
				n += G.stringSize[i];
				MX(string, G.stringSize[i]);
			}
		MX(strings, n);
	}
	for (int i = 0; i < 1024 - NUM_GLOBAL_SCRIPTS; i++)
		if (G.localScriptOffsets[i]) MX(localScriptOffsets, i + NUM_GLOBAL_SCRIPTS);
	MX(boxes, G.boxesSize);
	MX(boxMatrix, G.boxMatrixSize);
	MX(charsetBuf, G.charsetBufPos);
	{
		int n = 0;
		for (int i = 0; i < NUM_NEWNAMES; i++) n += G.newNames[i] != 0;
		MX(newNames, n);
	}
#undef MX
}

static void maxima_print(void) {
	printf("maxima: room objects %d, highest verb slot %d (verb data up to %d bytes), nested scripts %d, "
	       "cutscene depth %d, sentences %d, inventory %d, stack %d, highest script slot %d, actor name %d, "
	       "strings %d bytes (one up to %d), highest local script %d, boxes %d + matrix %d bytes, charset buffer %d, "
	       "new names %d, highest variable %u, highest local variable %u\n",
	       mx.objects, mx.verbSlot, mx.verbData, mx.nest, mx.cutscene, mx.sentence, mx.inventory, mx.stack, mx.scriptSlot,
	       mx.actorName, mx.strings, mx.string, mx.localScriptOffsets, mx.boxes, mx.boxMatrix, mx.charsetBuf, mx.newNames,
	       vm_maxVar, vm_maxLocal);
}

/* --celuse: every costume cel drawn, once per frame ("frame costume offset"): loom64's cel cache sizing */
static FILE *celUse;
static int celFrame;
static void cel_use(int costume, unsigned off) {
	static int lastFrame = -1, n;
	static unsigned seen[64];
	unsigned key = (unsigned)costume << 16 | off;
	if (resUse && G.currentRoom == resLastRoom) {
		uint32_t k = key + 1, i = (k * 2654435761u >> 19) & 8191;
		while (celSeen[i] && celSeen[i] != k) i = (i + 1) & 8191;
		if (!celSeen[i]) {
			celSeen[i] = k;
			fprintf(resUse, "C %d %d %u\n", resLastRoom, costume, off);
		}
	}
	if (!celUse) return;
	if (celFrame != lastFrame) lastFrame = celFrame, n = 0;
	for (int i = 0; i < n; i++)
		if (seen[i] == key) return;
	if (n < 64) seen[n++] = key;
	fprintf(celUse, "%d %d %u\n", celFrame, costume, off);
}
static void verb_image(int room, int object) { fprintf(resUse, "V %d %d %d\n", G.currentRoom, room, object); }

int main(int argc, char **argv) {
	if (argc < 2) {
		fprintf(stderr, "usage: %s DATA [--frames N] [--trace OUT] [--ops] [--replay REF] [--max-diffs N] [--ppm FRAME OUT] [--pcm OUT] [--sound-check] [--fast] [--savedir DIR] [--sound adlib|speaker] [--video OUT] [--c64 PACK [--vic OUT] [--vic-every N OUT] [--c64-scenes TABLE | --c64-scenes-out TABLE]] [--sid FILE] [--resuse OUT] [--celuse OUT] [--maxima] [--l64timer OUT]\n", argv[0]);
		return 2;
	}
	const char *profOut = NULL;
	const char *data = argv[1], *traceOut = NULL, *replay = NULL, *ppmOut = NULL;
	int frames = 600, ops = 0, maxDiffs = 3, ppmFrame = -1, seed = -1, dumpBoxes = 0, dumpObjects = 0, untilFrom = 0, soundCheck = 0, fast = 0, maxima = 0;
	FILE *rgbF = NULL; /* --rgb-frames FROM TO OUT: each frame's picture (as --video's, cursor included), raw rgb24
	                    * 320x200 after a 6-byte header: the frame (its low 16 bits), mouse x, mouse y (16 bits each, little-endian) */
	int rgbFrom = 0, rgbTo = -1;
	const char *pcmOut = NULL, *videoOut = NULL, *c64pack = NULL, *vicOut = NULL, *vicEveryOut = NULL;
	int vicEvery = 0;
	const char *sceneIn = NULL, *sceneOut = NULL; /* the C64 mode's per-scene colour rule (c64.h) */
	for (int i = 2; i < argc; i++) {
		if (!strcmp(argv[i], "--frames") && i + 1 < argc) frames = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--trace") && i + 1 < argc) traceOut = argv[++i];
		else if (!strcmp(argv[i], "--profile") && i + 1 < argc) profOut = argv[++i];
		else if (!strcmp(argv[i], "--ops")) ops = 1;
		else if (!strcmp(argv[i], "--replay") && i + 1 < argc) replay = argv[++i];
		else if (!strcmp(argv[i], "--max-diffs") && i + 1 < argc) maxDiffs = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--input") && i + 1 < argc) { if (load_input(argv[++i]) != 0) return 1; }
		else if (!strcmp(argv[i], "--boxes")) dumpBoxes = 1;
		else if (!strcmp(argv[i], "--objects")) dumpObjects = 1;
		else if (!strcmp(argv[i], "--seed") && i + 1 < argc) seed = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--sound") && i + 1 < argc) {
			const char *d = argv[++i];
			if (!strcmp(d, "adlib")) sound_set_device(SOUND_ADLIB);
			else if (!strcmp(d, "speaker")) sound_set_device(SOUND_SPEAKER);
			else { fprintf(stderr, "--sound: adlib or speaker\n"); return 1; }
		}
		else if (!strcmp(argv[i], "--until") && i + 2 < argc) {
			untilCond = argv[++i];
			untilFrom = atoi(argv[++i]);
			char *colon = strchr(untilCond, ':'); /* COND:N = holds for N frames in a row */
			if (colon) {
				*colon = 0;
				untilHold = atoi(colon + 1) > 0 ? atoi(colon + 1) : 1;
			}
		}
		else if (!strcmp(argv[i], "--pcm") && i + 1 < argc) pcmOut = argv[++i];
		else if (!strcmp(argv[i], "--sound-check")) soundCheck = 1; /* compare M/N instead of injecting them */
		else if (!strcmp(argv[i], "--fast")) fast = 1;
		else if (!strcmp(argv[i], "--maxima")) maxima = 1;
		else if (!strcmp(argv[i], "--l64timer") && i + 1 < argc) {
			if (!(l64timer = fopen(argv[++i], "w"))) { perror(argv[i]); return 1; }
		}
		else if (!strcmp(argv[i], "--savedir") && i + 1 < argc) save_set_dir(argv[++i]);
		else if (!strcmp(argv[i], "--ppm") && i + 2 < argc) { ppmFrame = atoi(argv[++i]); ppmOut = argv[++i]; }
		else if (!strcmp(argv[i], "--video") && i + 1 < argc) videoOut = argv[++i];
		else if (!strcmp(argv[i], "--rgb-frames") && i + 3 < argc) {
			rgbFrom = atoi(argv[++i]), rgbTo = atoi(argv[++i]);
			if (!(rgbF = fopen(argv[++i], "wb"))) { perror(argv[i]); return 1; }
		}
		else if (!strcmp(argv[i], "--c64") && i + 1 < argc) c64pack = argv[++i];
		else if (!strcmp(argv[i], "--vic") && i + 1 < argc) vicOut = argv[++i];
		else if (!strcmp(argv[i], "--vic-every") && i + 2 < argc) { vicEvery = atoi(argv[++i]); vicEveryOut = argv[++i]; }
		else if (!strcmp(argv[i], "--c64-scenes") && i + 1 < argc) sceneIn = argv[++i];
		else if (!strcmp(argv[i], "--c64-scenes-out") && i + 1 < argc) sceneOut = argv[++i];
		else if (!strcmp(argv[i], "--celuse") && i + 1 < argc) {
			if (!(celUse = fopen(argv[++i], "w"))) {
				perror(argv[i]);
				return 1;
			}
			cel_use_hook = cel_use;
		} else if (!strcmp(argv[i], "--resuse") && i + 1 < argc) {
			if (!(resUse = fopen(argv[++i], "w"))) {
				perror(argv[i]);
				return 1;
			}
			res_use_hook = res_use;
			verb_image_hook = verb_image;
			cel_use_hook = cel_use;
		}
		else if (!strcmp(argv[i], "--sid") && i + 1 < argc) {
			char e[256];
			if (sound_set_sid(argv[++i], e, sizeof(e)) != 0) {
				fprintf(stderr, "loomrun: %s\n", e);
				return 1;
			}
		}
		else { fprintf(stderr, "unknown argument %s\n", argv[i]); return 2; }
	}
	if (replay) {
		ref = load_trace(replay, &nref);
		if (!ref) return 1;
		frames = nref - 1;
		if (!traceOut) traceOut = "build/loomrun.trace";
	}

	char err[256];
	if (engine_init(data, err, sizeof(err)) != 0) {
		fprintf(stderr, "init: %s\n", err);
		return 1;
	}
	if (c64pack && c64_load(c64pack, err, sizeof(err)) != 0) {
		fprintf(stderr, "c64: %s\n", err);
		return 1;
	}
	if (c64pack && sceneIn && c64_scene_rule(sceneIn, err, sizeof(err)) != 0) {
		fprintf(stderr, "c64: %s\n", err);
		return 1;
	}
	if (c64pack && sceneOut) c64_scene_collect();
	if (seed >= 0) rng_seed((uint32_t)seed);
	FILE *tf = NULL;
	if (traceOut) {
		tf = fopen(traceOut, "w");
		if (!tf) { perror(traceOut); return 1; }
		trace_open(tf, ops);
	}
	if (replay) {
		G.randomHook = replay_random;
		if (!soundCheck) G.soundRunningHook = replay_sound;
		fast = 1; /* references are recorded with LOOM_FAST (ScummVM _fastMode) */
	}
	G.fastMode = fast;
	if (l64timer) G.musicTimerHook = l64timer_hook;
	FILE *pcm = NULL;
	if (pcmOut && !(pcm = fopen(pcmOut, "wb"))) { perror(pcmOut); return 1; }
	sound_set_output(pcm != NULL);
	FILE *video = NULL;
	static uint8_t frameRgb[SCREEN_W * SCREEN_H * 3]; /* the picture on screen until the next frame: black at boot */
	if (videoOut && !(video = fopen(videoOut, "wb"))) { perror(videoOut); return 1; }
	FILE *vicEveryF = NULL;
	if (vicEveryOut && (vicEvery < 1 || !(vicEveryF = fopen(vicEveryOut, "wb")))) { perror(vicEveryOut); return 1; }

	if (profOut) {
		if (!(prof = calloc(PROF_SIZE, sizeof(*prof)))) { perror("--profile"); return 1; }
		profNext = G.opHook;
		G.opHook = prof_hook;
	}
	curFrame = 0;
	engine_boot();
	int f;
	for (f = 1; f <= frames && !G.fatal; f++) {
		celFrame = f;
		curFrame = f;
		int delta = engine_frame_delta();
		int lb = 0, rb = 0;
		if (replay) {
			RefFrame *r = &ref[f];
			if (r->delta != delta) {
				printf("frame %d: delta %d, reference %d\n", f, delta, r->delta);
				delta = r->delta;
			}
			G.mouseX = r->mx;
			G.mouseY = r->my;
			lb = r->lb;
			rb = r->rb;
			G.leftBtnPressed = (lb & 2) != 0;  /* msClicked */
			G.rightBtnPressed = (rb & 2) != 0;
			if (!soundCheck) G.forcedMusicTimer = r->music;
			/* keys and test hooks are not in the trace: take them from --input */
			while (inPos < nInEv && inEv[inPos].frame <= f) {
				InEv *e = &inEv[inPos++];
				if (e->kind == 'K') G.keyPressed = e->code;
				else apply_hook(e);
			}
		} else {
			while (inPos < nInEv && inEv[inPos].frame <= f) {
				InEv *e = &inEv[inPos++];
				if (e->kind == 'V' || e->kind == 'S') { apply_hook(e); continue; }
				G.mouseX = e->x;
				G.mouseY = e->y;
				if (e->kind == 'L') { G.leftBtnPressed = 1; lb = 3; }
				else if (e->kind == 'R') { G.rightBtnPressed = 1; rb = 3; }
				else if (e->kind == 'K') G.keyPressed = e->code;
				else apply_hook(e);
			}
		}
		/* the previous picture stays on screen while this frame waits its delta jiffies; the sound
		 * rendered at the start of scummLoop(delta) covers the same jiffies */
		if (video)
			for (int j = 0; j < delta; j++) fwrite(frameRgb, 1, sizeof(frameRgb), video);
		trace_frame_begin(delta, lb, rb);
		profTickOps = 0;
		scummLoop(delta);
		if (profTickOps > profMax) profMax = profTickOps;
		trace_frame_end();
		if (maxima) maxima_frame();
		{
			int16_t buf[4096];
			int n;
			while ((n = sound_read(buf, 4096)) > 0)
				if (pcm) fwrite(buf, sizeof(int16_t), (size_t)n, pcm);
		}
		if (f == ppmFrame && ppmOut) {
			write_ppm(ppmOut);
			if (vicOut && c64_active()) c64_vic_dump(vicOut);
		}
		if (video) compose_rgb(frameRgb);
		if (rgbF && f >= rgbFrom && f <= rgbTo) {
			uint8_t h[6] = { (uint8_t)f, (uint8_t)(f >> 8), (uint8_t)G.mouseX, (uint8_t)(G.mouseX >> 8), (uint8_t)G.mouseY, (uint8_t)(G.mouseY >> 8) };
			if (!video) compose_rgb(frameRgb);
			fwrite(h, 1, 6, rgbF);
			fwrite(frameRgb, 1, sizeof(frameRgb), rgbF);
		}
		if (vicEveryF && c64_active()) {
			if (!video) compose_rgb(frameRgb);
			if (f % vicEvery == 0) {
				uint8_t fb[4] = { (uint8_t)f, (uint8_t)(f >> 8), (uint8_t)(f >> 16), (uint8_t)(f >> 24) };
				fwrite(fb, 1, 4, vicEveryF);
				c64_vic_write(vicEveryF);
			}
		}
		G.paused = G.restartQuery = 0; /* headless: resume at once */
		if (untilCond && f >= untilFrom) {
			untilRun = until_holds(untilCond) ? untilRun + 1 : 0;
			if (untilRun >= untilHold) {
				printf("until %s at %d\n", untilCond, f);
				f++;
				break;
			}
		}
	}
	if (untilCond && f > frames) printf("until %s: not reached\n", untilCond);
	if (c64_active()) {
		static uint8_t rgb[SCREEN_W * SCREEN_H * 3];
		if (!video && !ppmOut) c64_compose(rgb, NULL, 0, 0); /* for the statistics */
		printf("%s\n", c64_stats());
		if (sceneOut && c64_scene_write(sceneOut) != 0) perror(sceneOut);
	}
	if (pcm) fclose(pcm);
	if (vicEveryF && fclose(vicEveryF) != 0) perror(vicEveryOut);
	if (video && fclose(video) != 0) perror(videoOut);
	if (rgbF && fclose(rgbF) != 0) perror("--rgb-frames");
	if (G.fatal) printf("FATAL at frame %d: %s\n", f - 1, G.fatalMsg);
	if (tf) {
		trace_close();
		fclose(tf);
	}
	if (profOut) prof_write(profOut, f - 1);
	printf("ran %d frames, room %d\n", f - 1, G.currentRoom);
	if (maxima) maxima_print();
	if (dumpBoxes)
		for (int b = 0; b < getNumBoxes(); b++) {
			BoxCoords c = getBoxCoordinates(b);
			printf("box %2d flags %02x mask %d  ul %d,%d ur %d,%d lr %d,%d ll %d,%d\n", b, getBoxFlags(b), getMaskFromBox(b),
			       c.ul.x, c.ul.y, c.ur.x, c.ur.y, c.lr.x, c.lr.y, c.ll.x, c.ll.y);
		}
	if (dumpObjects) dump_objects();
	int rc = G.fatal ? 1 : 0;
	if (replay) {
		int nours;
		RefFrame *ours = load_trace(traceOut, &nours);
		if (ours && diff_traces(ref, nref, ours, nours, maxDiffs) > 0) rc = 1;
	}
	engine_shutdown();
	return rc;
}
