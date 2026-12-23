/* p3host: loom64's engine (src/engine) built for the PC, the quick check of phase 3 (LOOM64PORT.md 15):
 * plays a replay stream (replay.py) and writes loomrt's trace records (src/trace.c), for compare.py.
 * Resources come from mkdisks' dump of the disks' resources (loom.l64res), so the PC build sees the C64's
 * data. The C64 build (src/p3) reads the disks.
 *
 * Phase 4: it also composes each tick's picture (src/gfx/compose.c) as the C64 does.
 *
 * usage: p3host LOOM.l64res REPLAY.bin OUT.trace [FRAMES]
 *   P3_HEAP: the heap's size (default 65000)
 *   P4_VIC=FILE, P4_VIC_EVERY=N: every Nth frame's VIC-II state (u32 frame, then loomrt's LOOMVIC2 form,
 *   as loomrun --vic-every writes it)
 * GPLv2+. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/engine/engine.h"
#include "../../src/engine/hooks.h"
#include "../../src/engine/gfx.h"
#include "../../src/gfx/compose.h"
#include "../../src/engine/arena.h"
#include "../../src/lib/res.h"
#include "../../src/lib/resheap.h"

/* ---- resources (the src/lib/res.h interface) ---- */

typedef struct {
	u8 type, id;
	const u8 *p;         /* unpacked */
	const u8 *stored;    /* as on disk (res_read reads it) */
	unsigned size;       /* what res_get gives: the unpacked length; a costume's tables only */
	unsigned storedSize;
} Res;
static Res res[1024];
static int nres;
static unsigned heapFailures; /* (a failure fails the run: the C64 would not cope either) */
static u8 *src;
unsigned res_size;

static unsigned rd16(const u8 *p) { return p[0] | p[1] << 8; }
static unsigned rd32(const u8 *p) { return rd16(p) | (unsigned)rd16(p + 2) << 16; }

/* every resource as mkdisks -dump wrote it (loom.l64res): the disks' data */
static int load_res(const char *path) {
	FILE *f = fopen(path, "rb");
	long n;
	const u8 *p, *end;
	if (!f) { perror(path); return -1; }
	fseek(f, 0, SEEK_END);
	n = ftell(f);
	fseek(f, 0, SEEK_SET);
	src = malloc((size_t)n);
	if (fread(src, 1, (size_t)n, f) != (size_t)n) { fclose(f); return -1; }
	fclose(f);
	if (n < 9 || memcmp(src, "L64RES1", 8)) { fprintf(stderr, "%s: not a loom64 resource dump\n", path); return -1; }
	p = src + 8;
	end = src + n;
	while (p + 10 <= end && *p && nres < 1024) {
		Res *r = &res[nres++];
		unsigned ul = rd32(p + 2), sl = rd32(p + 6);
		r->type = p[0], r->id = p[1];
		r->p = p + 10, r->size = ul;
		r->stored = p + 10 + ul, r->storedSize = sl;
		/* a costume in the heap: its tables (u16 their length at the start of the stored form) */
		if (r->type == RT_COSTUME && sl >= 2) r->size = rd16(r->stored);
		p += 10 + ul + sl;
	}
	return 0;
}

static Res *find(unsigned char type, unsigned char id) {
	int i;
	for (i = 0; i < nres; i++)
		if (res[i].type == type && res[i].id == id) return &res[i];
	return 0;
}

/* (one disk that has everything) */
unsigned char res_disk = 1, res_disks = 1, res_flushes;
unsigned char res_where(unsigned char type, unsigned char id) { return find(type, id) ? 1 : 0; }
const unsigned char *res_need(unsigned char type, unsigned char id) { return (const unsigned char *)find(type, id); }
const unsigned char *res_entry(unsigned char type, unsigned char id) { return (const unsigned char *)find(type, id); }

unsigned char res_read(const unsigned char *e, unsigned off, unsigned len, unsigned char *dst) {
	const Res *r = (const Res *)e;
	if (!r || off + len > r->storedSize) return 0;
	memcpy(dst, r->stored + off, len);
	return 1;
}

/* (the REU's addresses: a resource's index + 1 above its stored form's offsets, 16 bits: compose.c keeps
 * them in a u32) */
unsigned long res_reu_at(const unsigned char *e) {
	if (e && ((const Res *)e)->storedSize > 0xFFFF) { fprintf(stderr, "res_reu_at: over 64 KB\n"); abort(); }
	return e ? (unsigned long)((const Res *)e - res + 1) << 16 : 0;
}

void res_fetch(unsigned long at, unsigned len, unsigned char *dst) {
	const Res *r = &res[(at >> 16) - 1];
	unsigned off = at & 0xFFFF;
	if (off + len > r->storedSize) { fprintf(stderr, "res_fetch: past resource %u/%u\n", r->type, r->id); abort(); }
	memcpy(dst, r->stored + off, len);
}

/* ---- the picture's platform (src/gfx/compose.h) ---- */

static u8 big[BIG_SIZE];
static Cell disp[25][40];

void big_get(u32 addr, void *dst, u16 len) {
	if (addr + len > BIG_SIZE) { fprintf(stderr, "big_get %lx+%u\n", (unsigned long)addr, len); abort(); }
	memcpy(dst, big + addr, len);
}
void big_put(u32 addr, const void *src, u16 len) {
	if (addr + len > BIG_SIZE) { fprintf(stderr, "big_put %lx+%u\n", (unsigned long)addr, len); abort(); }
	memcpy(big + addr, src, len);
}
u8 big_same(u32 addr, const void *p, u16 len) {
	if (addr + len > BIG_SIZE) { fprintf(stderr, "big_same %lx+%u\n", (unsigned long)addr, len); abort(); }
	return !memcmp(big + addr, p, len);
}
u32 big_load(u8 type, u8 id, u32 addr, u8 *buf, u16 size, u8 *crcLo, u8 *crcHi) {
	const Res *r = find(type, id);
	u32 n = 0;
	memset(buf, 0x5a, size); /* (the C64 unpacks through them: nothing may count on what they held) */
	memset(crcLo, 0x5b, 256);
	memset(crcHi, 0x5c, 256);
	if (!r) return 0;
	if (type == RT_ROOM_BG) { /* its header (in the stored form), then the columns */
		if (r->storedSize < 5) return 0;
		memcpy(big + addr, r->stored, 5);
		n = 5;
	}
	if (addr + n + r->size > BIG_SIZE || (type != RT_ROOM_BG && addr + r->size > addr + 0x10000)) {
		fprintf(stderr, "big_load %d/%d: %u bytes\n", type, id, r->size);
		abort();
	}
	memcpy(big + addr + n, r->p, r->size);
	return n + r->size;
}
void disp_get(u8 row, Cell *cells) { memcpy(cells, disp[row], sizeof(disp[row])); }
void disp_put(u8 row, const Cell *cells) { memcpy(disp[row], cells, sizeof(disp[row])); }
static u8 sprMem[64][63];
void spr_put(u8 n, const u8 *data) { if (n >= 64) abort(); memcpy(sprMem[n], data, 63); }
void spr_get(u8 n, u8 *data) { if (n >= 64) abort(); memcpy(data, sprMem[n], 63); }

static FILE *vicf;
static void vic_out(const void *p, u16 len) { fwrite(p, 1, len, vicf); }

/* the C64's heap (src/lib/resheap.c, the same code), P3_HEAP bytes; built
 * with AddressSanitizer, a read of an evicted resource stops the run */
static u8 *heapMem;

/* the heap's staging area (the C64's is in the REU: src/p3/main.c) */
static u8 stage[0x3800];
static void stage_stash(const unsigned char *p, unsigned off, unsigned n) { memcpy(stage + off, p, n); }
static void stage_fetch(unsigned char *p, unsigned off, unsigned n) { memcpy(p, stage + off, n); }

unsigned char *res_get(unsigned char type, unsigned char id) {
	u8 *p = rh_find(type, id);
	if (p) {
		res_size = rh_len(p);
		return p;
	}
	{
		const Res *r = find(type, id);
		if (!r) return 0;
		p = rh_alloc(type, id, r->size);
		if (!p) {
			fprintf(stderr, "frame %u: no room in the heap for resource %d/%d (%u bytes)\n", G.frame + 1, type, id, r->size);
			++heapFailures;
			return 0;
		}
		memcpy(p, r->p, r->size);
		res_size = r->size;
		return p;
	}
}

/* a part of a resource (res.h): the stored form's parts lie in the unpacked form's order */
unsigned char *res_get_part(unsigned char type, unsigned char id, unsigned off, unsigned char key,
                            unsigned char keyId) {
	u8 *p = rh_find(key, keyId);
	const Res *r;
	unsigned so = 0, uo = 0, len;
	if (p) {
		res_size = rh_len(p);
		return p;
	}
	if (!(r = find(type, id))) return 0;
	while (so < off && so + 6 <= r->storedSize) {
		uo += rd16(r->stored + so);
		so += 6 + rd16(r->stored + so + 2);
	}
	if (so != off || so + 6 > r->storedSize || uo + rd16(r->stored + so) > r->size) return 0;
	len = rd16(r->stored + so);
	if (!(p = rh_alloc(key, keyId, len))) {
		fprintf(stderr, "frame %u: no room in the heap for part %u of %d/%d (%u bytes)\n", G.frame + 1, off, type, id, len);
		++heapFailures;
		return 0;
	}
	memcpy(p, r->p + uo, len);
	res_size = len;
	return p;
}

void res_forget(unsigned char type, unsigned char dead) {
	rh_forget(type, dead);
}

void res_keep(const unsigned char *p, unsigned char on) {
	rh_keep(p, on);
}
unsigned char *res_keep_moved(unsigned char *p, unsigned char up) {
	return rh_keep_moved(p, up);
}

/* ---- the replay ---- */

static u8 *rp, *rend;
static u8 answers[64];
static int nanswers, apos;

/* ---- the trace (loomrt src/trace.c) ---- */

typedef struct { int room, x, y, costume, facing, moving, visible, elevation, walkbox; } ActRec;
static FILE *tf;
static struct {
	vint vars[NUM_VARS];
	ScriptSlot slots[NUM_SCRIPT_SLOT];
	ActRec act[NUM_ACTORS];
	u8 objOwnerState[1000];
	u32 objClass[1000];
} T;

u8 hook_sound_running(u8 id, u8 computed) {
	u8 v = computed;
	if (apos < nanswers) v = answers[apos++];
	else fprintf(stderr, "frame %u: isSoundRunning(%d) has no answer\n", G.frame + 1, id);
	fprintf(tf, "N %d %d\n", id, v);
	return v;
}

int hook_music_timer(void) { return 0; }
void hook_sound_start(u8 id) { (void)id; }
void hook_sound_stop(u8 id) { (void)id; }
void hook_random(u16 max, u16 value) { fprintf(tf, "R %d %d\n", max, value); }

void hook_text(u8 slot, const u8 *msg) {
	const u8 *p;
	u8 code;
	if (!msg) return;
	fprintf(tf, "T %d ", slot);
	for (p = msg; *p; p++) {
		if (*p == 0xFF && p[1]) {
			code = p[1];
			fprintf(tf, "\\xFF%02X", code);
			p++;
			if (code != 1 && code != 2 && code != 3 && code != 8) {
				if (!p[1] || !p[2]) break;
				fprintf(tf, "%02X%02X", p[1], p[2]);
				p += 2;
			}
		} else if (*p >= 32 && *p < 127 && *p != '\\') {
			fputc(*p, tf);
		} else {
			fprintf(tf, "\\x%02X", *p);
		}
	}
	fputc('\n', tf);
}
#ifdef RH_TRACE
void rh_trace(unsigned char kind, const unsigned char *b, unsigned off) {
	fprintf(tf, "H %d %d/%d %u at %u\n", kind, b[2], b[3], b[6] | b[7] << 8, off);
}
#endif

int pclTick; /* (the tick, for compose.c's PCLOG) */
static void frame_end(void) {
	int i;
	const ScriptSlot *s;
	ScriptSlot *o;
	const Actor *a;
	ActRec n;
	fprintf(tf, "M %d\n", (int)VAR(VAR_MUSIC_TIMER));
#ifdef P3_WALKDBG
	a = &G.actors[P3_WALKDBG]; /* (debug: an actor's walk state, as src/p3/main.c) */
	fprintf(tf, "W");
	fprintf(tf, " %d", (short)(a->x));
	fprintf(tf, " %d", (short)(a->y));
	fprintf(tf, " %d", (short)(a->walk.next.x));
	fprintf(tf, " %d", (short)(a->walk.next.y));
	fprintf(tf, " %d", (short)(a->walk.dest.x));
	fprintf(tf, " %d", (short)(a->walk.dest.y));
	fprintf(tf, " %d", (short)(a->speedx));
	fprintf(tf, " %d", (short)(a->speedy));
	fprintf(tf, " %d", (short)(a->stepX));
	fprintf(tf, " %d", (short)(a->stepThreshold));
	fprintf(tf, " %d", (short)(a->walk.xAdd));
	fprintf(tf, " %d", (short)(a->walk.yAdd));
	fprintf(tf, " %d", (short)(a->walk.xfrac));
	fprintf(tf, " %d", (short)(a->walk.yfrac));
	fprintf(tf, " %d", (short)(a->walk.deltaXFactor));
	fprintf(tf, " %d", (short)(a->walk.deltaYFactor));
	fprintf(tf, " %d", (short)(a->moving));
	fprintf(tf, " %d", (short)(a->walk.curbox));
	fprintf(tf, " %d", (short)(a->walkbox));
	fprintf(tf, "\n");
#endif
	for (i = 0; i < NUM_VARS; i++)
		if (var_value((u8)i) != T.vars[i]) {
			T.vars[i] = var_value((u8)i);
			fprintf(tf, "V %d %ld\n", i, (long)T.vars[i]);
		}
	for (i = 0; i < NUM_SCRIPT_SLOT; i++) {
		s = &G.slot[i];
		o = &T.slots[i];
		if (s->number != o->number || s->status != o->status || s->where != o->where || s->offs != o->offs ||
		    s->delay != o->delay || s->freezeCount != o->freezeCount || s->cutsceneOverride != o->cutsceneOverride) {
			fprintf(tf, "S %d num=%d st=%d where=%d offs=%u delay=%d freeze=%d cso=%d\n", i, s->number, s->status, s->where,
			        s->offs, (int)s->delay, s->freezeCount, s->cutsceneOverride);
			*o = *s;
		}
	}
	for (i = 1; i < NUM_ACTORS; i++) {
		a = &G.actors[i];
		n.room = a->room, n.x = a->x, n.y = a->y, n.costume = a->costume, n.facing = a->facing, n.moving = a->moving;
		n.visible = a->visible ? 1 : 0, n.elevation = a->elevation, n.walkbox = a->walkbox;
		if (memcmp(&n, &T.act[i], sizeof(n)) != 0) {
			fprintf(tf, "A %d room=%d x=%d y=%d cost=%d face=%d mov=%d vis=%d elev=%d box=%d\n", i, n.room, n.x, n.y,
			        n.costume, n.facing, n.moving, n.visible, n.elevation, n.walkbox);
			T.act[i] = n;
		}
	}
	for (i = 0; i < G.numGlobalObjects; i++) {
		if (G.objOwnerState[i] != T.objOwnerState[i]) {
			fprintf(tf, "O %d state=%d owner=%d\n", i, G.objOwnerState[i] >> 4, G.objOwnerState[i] & 0x0F);
			T.objOwnerState[i] = G.objOwnerState[i];
		}
		if (getClassData(i) != T.objClass[i]) {
			fprintf(tf, "C %d %u\n", i, (unsigned)getClassData(i));
			T.objClass[i] = getClassData(i);
		}
	}
}

static int s16at(const u8 *p) { return (short)rd16(p); }

int main(int argc, char **argv) {
	FILE *f;
	long n;
	u8 *rb;
	int frames, f1, i, k, lb, rb2, delta, vicEvery, from, vicComposed, composed, clickNow;
	FILE *rotf = NULL;
	ActRec none = { -1, -1, -1, -1, -1, -1, -1, -1, -1 };
	if (argc < 4) {
		fprintf(stderr, "usage: %s LOOM.l64res REPLAY.bin OUT.trace [FRAMES]\n", argv[0]);
		return 2;
	}
	if (load_res(argv[1])) return 1;
	{
		unsigned hs = getenv("P3_HEAP") ? (unsigned)atoi(getenv("P3_HEAP")) : 65000u;
		heapMem = malloc(hs);
		rh_init(heapMem, hs);
		rh_stash = stage_stash, rh_fetch = stage_fetch, rh_stageSize = sizeof(stage); /* (as the C64's REU) */
	}
	if (!(f = fopen(argv[2], "rb"))) { perror(argv[2]); return 1; }
	fseek(f, 0, SEEK_END);
	n = ftell(f);
	fseek(f, 0, SEEK_SET);
	rb = malloc((size_t)n);
	if (fread(rb, 1, (size_t)n, f) != (size_t)n || memcmp(rb, "L64R", 4)) { fprintf(stderr, "%s: bad replay\n", argv[2]); return 1; }
	fclose(f);
	frames = (int)rd16(rb + 4);
	if (!frames) frames = 1 << 30; /* (all the file holds) */
	if (argc > 4 && atoi(argv[4]) < frames) frames = atoi(argv[4]);
	rp = rb + 6;
	rend = rb + n;
	if (!(tf = fopen(argv[3], "w"))) { perror(argv[3]); return 1; }

	if (!engine_init() || !gfx_load()) { fprintf(stderr, "engine_init failed\n"); return 1; }
	if (getenv("P4_VIC") && !(vicf = fopen(getenv("P4_VIC"), "wb"))) { perror(getenv("P4_VIC")); return 1; }
	vicEvery = getenv("P4_VIC_EVERY") ? atoi(getenv("P4_VIC_EVERY")) : 50;
	if (vicEvery < 1) vicEvery = 1;
	/* P4_MOTION=1: the game's compose (gfx_motion); P4_VIC_COMPOSED=1: a picture only when composed */
	gfx_motion = getenv("P4_MOTION") && atoi(getenv("P4_MOTION"));
	vicComposed = getenv("P4_VIC_COMPOSED") && atoi(getenv("P4_VIC_COMPOSED"));
	/* P4_PACE=N: compose every Nth tick (gfx.h gfx_every; the game's is 3, src/gfx/compose.c) */
	if (getenv("P4_PACE")) gfx_every = (u8)atoi(getenv("P4_PACE"));
	/* P4_CLICK=1: a tick with a click or a key composes, as the game's (gfx.h GFX_NOW, src/game/main.c) */
	clickNow = getenv("P4_CLICK") && atoi(getenv("P4_CLICK"));
	from = getenv("P4_FROM") ? atoi(getenv("P4_FROM")) : 0;
	if (getenv("P4_ROTS") && !(rotf = fopen(getenv("P4_ROTS"), from ? "rb" : "wb"))) { perror(getenv("P4_ROTS")); return 1; }
	if (from && !rotf) { fprintf(stderr, "P4_FROM needs P4_ROTS\n"); return 1; }
	memset(&T, 0, sizeof(T));
	for (i = 0; i < NUM_ACTORS; i++) T.act[i] = none;
	fprintf(tf, "H loomtrace 1 vars=%d objects=%d actors=%d slots=%d\n", NUM_VARS, G.numGlobalObjects, NUM_ACTORS, NUM_SCRIPT_SLOT);
	engine_boot();
	for (f1 = 1; f1 <= frames && !G.fatal && rp < rend; f1++) {
		pclTick = f1; /* (compose.c's PCLOG) */
		delta = engine_frame_delta();
		lb = rb2 = 0;
		G.forcedMusicTimer = (int)rd16(rp);
		rp += 2;
		k = *rp++;
		for (i = 0; i < k; i++, rp += 9) {
			u8 kind = rp[0];
			int x = s16at(rp + 1), y = s16at(rp + 3), code = (int)rd16(rp + 5), val = s16at(rp + 7);
			if (kind == 'V') { vm_write_var((u16)code, val); continue; }
			if (kind == 'S') {
				static vint args[NUM_SCRIPT_LOCAL];
				memset(args, 0, sizeof(args));
				args[0] = val;
				runScript((u16)code, 0, 0, args);
				continue;
			}
			G.mouseX = x;
			G.mouseY = y;
			if (kind == 'L') G.leftBtnPressed = 1, lb = 3;
			else if (kind == 'R') G.rightBtnPressed = 1, rb2 = 3;
			else if (kind == 'K') G.keyPressed = (u16)code;
		}
		nanswers = *rp++;
		for (i = 0; i < nanswers; i++) answers[i] = *rp++;
		apos = 0;
		fprintf(tf, "F %d delta=%d room=%d cam=%d\n", f1, delta, G.currentRoom, G.camera.curX);
		fprintf(tf, "I %d %d %d %d %d\n", G.mouseX, G.mouseY, lb, rb2, G.mouseAndKeyboardStat);
		if (clickNow && (G.leftBtnPressed || G.keyPressed)) GFX_NOW();
		scummLoop(delta);
		frame_end();
		/* the picture, every tick (the sprite rotation counts them); then loomrun's headless resume */
		/* P4_FROM: the compose from that tick on (gfx_resume, its state from P4_ROTS: a full run's
		 * gfx_resume_state after each tick, u32 each), as tools/vice/p3.py's pieces run it; P4_ROTS
		 * alone writes that file */
		if (rotf && !from) {
			u32 st = gfx_resume_state();
			u8 b[4];
			b[0] = (u8)st, b[1] = (u8)(st >> 8), b[2] = (u8)(st >> 16), b[3] = (u8)(st >> 24);
			if (f1 > 1) fwrite(b, 1, 4, rotf);
		}
		if (from && f1 == from && !gfx_composes()) from++; /* (a piece starts at a tick that composes) */
		if (from && f1 == from) {
			u8 b[4] = { 0, 0, 0, 0xFF }; /* (tick 1: as a cold start) */
			if (from > 1 && (fseek(rotf, 4L * (from - 2), SEEK_SET) || fread(b, 1, 4, rotf) != 4)) {
				fprintf(stderr, "P4_ROTS: no tick %d\n", from - 1);
				return 1;
			}
			gfx_resume(b[0] | (u32)b[1] << 8 | (u32)b[2] << 16 | (u32)b[3] << 24);
		}
		composed = f1 >= from && gfx_compose();
		if (vicf && f1 >= from && f1 % vicEvery == 0 && (!vicComposed || composed)) {
			u8 fb[4];
			fb[0] = (u8)f1, fb[1] = (u8)(f1 >> 8), fb[2] = (u8)(f1 >> 16), fb[3] = (u8)(f1 >> 24);
			fwrite(fb, 1, 4, vicf);
			gfx_vic_dump(vic_out);
		}
		G.paused = G.restartQuery = 0;
		if (getenv("P3_HEAPDUMP") && atoi(getenv("P3_HEAPDUMP")) == f1) rh_dump(stdout);
		if (apos < nanswers) fprintf(stderr, "frame %d: %d isSoundRunning answers unused\n", f1, nanswers - apos);
	}
	if (G.fatal) printf("FATAL %d at frame %d (script %d, pc %u, opcode %02X)\n", G.fatalCode, f1 - 1, G.fatalScript,
	                    G.fatalPc, G.fatalOpcode);
	printf("ran %d frames, room %d\n", f1 - 1, G.currentRoom);
	printf("arena peak %u of %u bytes\n", arena_peak, ARENA_SIZE);
	{
		extern u32 gfx_skipped, gfx_motion_skips;
		printf("composes skipped (nothing changed): %lu\n", (unsigned long)gfx_skipped);
		if (gfx_motion) printf("composes skipped (only motion, P4_MOTION): %lu\n", (unsigned long)gfx_motion_skips);
	}
	printf("C64 frames %u: most sprites %u (wanted %u), frames dropping %u, frames clashing %u, split cells unfixed %u; "
	       "most glyphs %u, rectangles %u, verb cells %u, covered cells %u, cel bytes %u, actor width %u, cels %u, text runs %u; "
	       "over a limit %u, missing %u\n",
	       gfx_st.frames, gfx_st.maxSprites, gfx_st.maxWanted, gfx_st.dropFrames, gfx_st.clashFrames, gfx_st.splitBad,
	       gfx_st.maxGlyphs, gfx_st.maxRects, gfx_st.maxVcells, gfx_st.maxCov, gfx_st.maxCelBytes, gfx_st.maxActorW, gfx_st.maxCels, gfx_st.maxRuns,
	       gfx_st.overflow, gfx_st.missing);
	printf("actor calls: %u begun, %u cels, %u cels kept, %u actors kept, %u reused, %u pictures from the cache\n",
	       gfx_st.actorBegins, gfx_st.actorCels, gfx_st.celsKept, gfx_st.actorsKept, gfx_st.actorsReused, gfx_st.picHits);
	if (vicf) fclose(vicf);
	fclose(tf);
	free(rb);
	if (heapFailures) printf("%u resources found no room in the heap\n", heapFailures);
	return G.fatal || heapFailures ? 1 : 0;
}
