/* loom64 phase 3 test build (LOOM64PORT.md 15): the engine (src/engine, its code in REU overlays)
 * plays a replay of loomrt's input from the REU and writes loomrt's trace records, packed, into the
 * REU, where the harness (tools/vice/p3.py) reads them back. No picture: the screen is off (the
 * border shows progress). The PC build of the same engine is tools/p3/host.c, with the same records.
 *
 * REU layout (2 MB; the harness writes the overlays and the replay into the image first):
 *   $000000-$13FFFF  the resource cache (src/lib/res.c)
 *   $140000-$17FFFF  the overlay banks (tools/ovl/ovlsplit.py: Makefile OVL_REU)
 *   $180000-$187FFF  the replay (tools/p3/replay.py)
 *   $188000-$1EFFFF  the trace (tools/p3/untrace.py reads it)
 * (No REU transfer may cross a 64 KB boundary: src/lib/reu.c.)
 *   $1F0000-         the state of the last records (vars, slots, objects), compared by the REU
 * GPLv2+. */
#include <string.h>
#include "../engine/engine.h"
#include "../engine/hooks.h"
#include "../lib/fastload.h"
#include "../lib/res.h"
#include "../lib/reu.h"
#include "../lib/resheap.h"
#ifdef P4
#include "../engine/gfx.h"
#include "../gfx/compose.h"
#endif

/* Built with -DP4 (LOOM64PORT.md 16.4) it is the phase 4 test build: the game's memory map (the
 * bitmap at $E000, the overlay window at $C400: cfg/p4.cfg.in), the compose every tick, and every
 * P4_EVERY-th tick's VIC-II state into the REU from VIC_REU on (u32 the tick, then the LOOMVIC2 form,
 * as tools/p3/host.c writes them); the harness's REU is then 16 MB. Big memory is at $100000 (src/p4/
 * plat.c), so the resource cache keeps to 1 MB. */
#ifdef P4
#ifndef CACHE_BANKS
#define CACHE_BANKS 0x10
#endif
#define VIC_REU 0x200000ul
#define VIC_END 0xaf0000ul /* (then the spill area, the replay and the trace: a whole playthrough's, LOOM64PLAYABLE.md step 6) */
#define SPILL 0xaf0000ul   /* (src/lib/res.c res_spill) */
#define GFX_ST_REU 0xff0000ul /* gfx_st at the end (then the piece) */
#define PIECE_REU 0xff0200ul /* a piece of the replay (tools/vice/p4par.py): u16 the first tick composed, u16 the
                             * last tick run (0: the replay's), u32 the sprite rotation then (gfx_resume), u8 the
                             * first tick's bits 16-23, u8 the last's */
#ifndef P4_EVERY
#define P4_EVERY 10
#endif
/* the heap's compaction moves its blocks through the REU (src/lib/resheap.c rh_stash): after big memory's
 * upper part (src/p4/plat.c BIG_REU2), below gfx_st */
#define HEAP_STAGE 0xfecd00ul
#define HEAP_STAGE_SIZE 0x3300u
#define LZ_COPY 0xfecc00ul /* the unpacker's copies, 128 bytes (src/lib/unlz.s; the Makefile's LZ_REU) */
typedef char heap_stage_after_big[0xf90000ul + BIG_SIZE - BIG_APIC <= LZ_COPY && LZ_COPY + 128 <= HEAP_STAGE &&
                                  HEAP_STAGE + HEAP_STAGE_SIZE <= GFX_ST_REU ? 1 : -1];
#else
#define CACHE_BANKS 0x14
#endif
#ifdef P4
#define REPLAY 0xb00000ul    /* (512 KB: a playthrough's replay is about 300 KB) */
#define TRACE 0xb80000ul     /* (to big memory's BIG_APIC part, 4 MB: a playthrough's trace is about 3.3 MB) */
#define TRACE_END 0xf90000ul
#else
#define SPILL 0x1f4000ul /* (src/lib/res.c res_spill: between the shadows and SH_SCRATCH) */
#define REPLAY 0x180000ul
#define TRACE 0x188000ul
#define TRACE_END 0x1f0000ul
#endif
#define SH_VARS 0x1f0000ul
#define SH_SLOTS 0x1f0400ul
#define SH_OWNERSTATE 0x1f0800ul
#define SH_CLASS 0x1f1000ul /* two arrays, 0x400 apart */
#define SH_ACT 0x1f1800ul   /* the actors' records (ActRec) */
#define SH_SCRATCH 0x1fff00ul

/* results for the harness */
#define R_FRAMES (*(unsigned *)0x02e0)
#define R_FRAMES_HI (*(unsigned char *)0x02cb) /* the tick's bits 16-23 (a playthrough is over 65,535 ticks) */
#define R_FATAL (*(unsigned char *)0x02e2)
#define R_FSCRIPT (*(unsigned *)0x02e3)
#define R_FPC (*(unsigned *)0x02e5)
#define R_FOP (*(unsigned char *)0x02e7)
#define R_TRACE ((unsigned char *)0x02e8) /* 3 bytes: the trace's length */
#define R_OVERFLOW (*(unsigned char *)0x02eb)
#define R_LOADS (*(unsigned *)0x02ec)     /* overlay banks copied into the window */
#define R_HEAP (*(unsigned *)0x02ee)
#define R_ERROR (*(unsigned char *)0x02f0) /* 1 no REU compare, 2 bad replay, 3 engine_init */
#define R_TOD ((unsigned char *)0x02f1)    /* 4 bytes: CIA 1's clock at the end (h m s tenths, BCD) */
#define R_WANTRES ((unsigned char *)0x02f5) /* the resource a disk is asked for: type, id */
#define R_VIC ((unsigned char *)0x02c4)       /* 3 bytes: the VIC states' length (P4) */
#define R_TOD_FROM ((unsigned char *)0x02c7) /* 4 bytes: the clock (as R_TOD) when the first tick composed began (P4) */
#define R_STACK (*(unsigned *)0x02c2)      /* the most of the C stack used (bytes, measured; after RES_LOG) */
#define STACK_SIZE 0x0200u                 /* (cfg: __STACKSIZE__; the stack is above the heap) */
#define STACK_FILL 0xa5
#define STATE (*(volatile unsigned char *)0x02f7)
#define WANT (*(volatile unsigned char *)0x02f8)
#define ACK (*(volatile unsigned char *)0x02f9)
#define STOP (*(volatile unsigned char *)0x02fa) /* set by the harness: end the replay here (its time is up) */

#define BORDER (*(volatile unsigned char *)0xd020)

extern unsigned char heap_start[];
extern const unsigned heap_size;
extern unsigned ovl_loads;

/* the index, the scratch buffer (resources bigger than it are unpacked from the REU through it) and
 * the replay's and the trace's buffers fill $E000-$EFFF (cfg/p3.cfg.in); in P4 the bitmap is there */
#define IDX_MAX 0x0028u /* the index's header and type table (8 + 3 x 10 types): the entries are in the REU
                         * (src/lib/res.c IDX_REU; the whole index: 1,570 bytes, 766 ids of 10 types) */
#define SCRATCH_MAX 0x0200u
#ifndef P4
#pragma bss-name(push, "HIBSS")
#endif
static unsigned char IDX[IDX_MAX], SCRATCH[SCRATCH_MAX];
#define RBUF 16 /* the replay's and the trace's buffers (DMA from and to the REU) */
static unsigned char rbuf[RBUF], tbuf[RBUF];
#ifndef P4
#pragma bss-name(pop)
#endif

#ifdef P4
static void stage_stash(const unsigned char *p, unsigned off, unsigned n) { reu_stash(p, HEAP_STAGE + off, n); }
static void stage_fetch(unsigned char *p, unsigned off, unsigned n) { reu_fetch(p, HEAP_STAGE + off, n); }
#endif

static void nmi(void) {
	__asm__("rti");
}

/* --- what the resource manager asks: the harness answers through $02F8/$02F9 --- */
void ui_progress(void) {
	++BORDER;
}

void ui_ask(unsigned char want, unsigned char found) {
	(void)found;
	R_WANTRES[0] = res_want_type, R_WANTRES[1] = res_want_id;
	WANT = want;
}

void ui_wait(void) {
	ACK = 0;
	while (!ACK) ;
	ACK = 0;
	WANT = 0;
}

/* --- the replay, read from the REU --- */
static unsigned char rpos;
static unsigned long raddr;

static void replay_fill(void) {
	reu_fetch(rbuf, raddr, RBUF);
	raddr += RBUF;
	rpos = 0;
}

static unsigned char rd8(void) {
	unsigned char b = rbuf[rpos];
	if (++rpos == RBUF) replay_fill();
	return b;
}

static unsigned rd16(void) {
	unsigned char lo = rd8();
	return lo | rd8() << 8;
}

/* --- the trace, written into the REU --- */
static unsigned char tpos;
static unsigned long taddr = TRACE;

/* the buffer's first n bytes into the REU */
static void trace_put(unsigned n) {
	if (taddr + n > TRACE_END) {
		R_OVERFLOW = 1;
		return;
	}
	reu_stash(tbuf, taddr, n);
	taddr += n;
}

static void w8(unsigned char b) {
	tbuf[tpos] = b;
	if (++tpos == RBUF) {
		trace_put(RBUF);
		tpos = 0;
	}
}

static void w16(unsigned v) {
	w8((unsigned char)v);
	w8((unsigned char)(v >> 8));
}

static void w32(unsigned long v) {
	w16((unsigned)v);
	w16((unsigned)(v >> 16));
}

/* the replay's event kinds, ASCII (tools/p3/replay.py) */
enum { EV_KEY = 0x4b, EV_LEFT = 0x4c, EV_RIGHT = 0x52, EV_SCRIPT = 0x53, EV_VAR = 0x56 };

/* record tags (tools/p3/untrace.py) */
enum { T_F = 1, T_V, T_VS, T_S, T_A, T_O, T_C, T_T, T_R, T_N, T_W, T_H, T_END = 0xff };

/* --- the hooks (as tools/p3/host.c) --- */
#ifdef RH_TRACE
void rh_trace(unsigned char kind, const unsigned char *b, unsigned off) {
	w8(T_H);
	w8(kind);
	w8(b[2]);
	w8(b[3]);
	w16(b[6] | b[7] << 8);
	w16(off);
}
#endif

static unsigned char answers[64];
static unsigned char nanswers, apos;

u8 hook_sound_running(u8 id, u8 computed) {
	u8 v = computed;
	if (apos < nanswers) v = answers[apos++];
	w8(T_N);
	w8(id);
	w8(v);
	return v;
}

int hook_music_timer(void) {
	return 0;
}

void hook_sound_start(u8 id) {
	(void)id;
}

void hook_sound_stop(u8 id) {
	(void)id;
}

void hook_random(u16 max, u16 value) {
	w8(T_R);
	w16(max);
	w16(value);
}

void hook_text(u8 slot, const u8 *msg) {
	if (!msg) return;
	w8(T_T);
	w8(slot);
	do w8(*msg);
	while (*msg++);
}

/* --- the records of a frame's end (host.c frame_end) --- */
typedef struct {
	u8 room;
	int x, y;
	u8 costume;
	int facing;
	u8 moving, visible;
	int elevation;
	u8 walkbox;
} ActRec;

/* the next element, from `from`, whose bytes differ from the REU copy at sh (n elements of size sz) */
static unsigned next_diff(const void *base, unsigned long sh, unsigned from, unsigned n, unsigned char sz) {
	unsigned d, len;
	if (from >= n) return n;
	len = (n - from) * sz;
	d = from * sz; /* (the arrays are under 64 KB) */
	d = reu_compare((const u8 *)base + d, sh + d, len);
	if (d >= len) return n;
	return from + d / sz;
}

/* the next actor from `from` whose classes 17-23 changed, else n */
static unsigned next_actor_class(unsigned from, unsigned n) {
	unsigned i = next_diff(G.actorClass, SH_CLASS + 0x400, from, NUM_ACTORS, 1);
	return i < NUM_ACTORS ? i : n;
}

static void frame_end(void) {
	static ScriptSlot old;
	static ActRec n;
	unsigned i, no, nc0, nc1, numObj = G.numGlobalObjects;
	const ScriptSlot *s;
	const Actor *a;
#ifdef P3_WALKDBG
	a = &G.actors[P3_WALKDBG]; /* (debug: an actor's walk state, as tools/p3/host.c) */
	w8(T_W);
	w16((unsigned)(a->x));
	w16((unsigned)(a->y));
	w16((unsigned)(a->walk.next.x));
	w16((unsigned)(a->walk.next.y));
	w16((unsigned)(a->walk.dest.x));
	w16((unsigned)(a->walk.dest.y));
	w16((unsigned)(a->speedx));
	w16((unsigned)(a->speedy));
	w16((unsigned)(a->stepX));
	w16((unsigned)(a->stepThreshold));
	w16((unsigned)(a->walk.xAdd));
	w16((unsigned)(a->walk.yAdd));
	w16((unsigned)(a->walk.xfrac));
	w16((unsigned)(a->walk.yfrac));
	w16((unsigned)(a->walk.deltaXFactor));
	w16((unsigned)(a->walk.deltaYFactor));
	w16((unsigned)(a->moving));
	w16((unsigned)(a->walk.curbox));
	w16((unsigned)(a->walkbox));
#endif
	/* V */
	for (i = next_diff(G.vars, SH_VARS, 0, NUM_VARS, sizeof(G.vars[0])); i < NUM_VARS;
	     i = next_diff(G.vars, SH_VARS, i + 1, NUM_VARS, sizeof(G.vars[0]))) {
		vint v = var_value((u8)i); /* (a timer's low 16 bits are in G.vars: a change shows there) */
		if (v >= -32768L && v <= 32767L) {
			w8(T_VS);
			w8((u8)i);
			w16((unsigned)v);
		} else {
			w8(T_V);
			w8((u8)i);
			w32((unsigned long)v);
		}
		reu_stash(&G.vars[i], SH_VARS + i * sizeof(G.vars[0]), sizeof(G.vars[0]));
	}
	/* S */
	for (i = next_diff(G.slot, SH_SLOTS, 0, NUM_SCRIPT_SLOT, sizeof(ScriptSlot)); i < NUM_SCRIPT_SLOT;
	     i = next_diff(G.slot, SH_SLOTS, i + 1, NUM_SCRIPT_SLOT, sizeof(ScriptSlot))) {
		s = &G.slot[i];
		reu_fetch(&old, SH_SLOTS + i * sizeof(ScriptSlot), sizeof(ScriptSlot));
		if (s->number != old.number || s->status != old.status || s->where != old.where || s->offs != old.offs ||
		    s->delay != old.delay || s->freezeCount != old.freezeCount || s->cutsceneOverride != old.cutsceneOverride) {
			w8(T_S);
			w8((u8)i);
			w16(s->number);
			w8(s->status);
			w8(s->where);
			w16(s->offs);
			w32((unsigned long)s->delay);
			w8(s->freezeCount);
			w8(s->cutsceneOverride);
		}
		reu_stash(s, SH_SLOTS + i * sizeof(ScriptSlot), sizeof(ScriptSlot));
	}
	/* A */
	for (i = 1; i < NUM_ACTORS; i++) {
		a = &G.actors[i];
		n.room = a->room, n.x = a->x, n.y = a->y, n.costume = a->costume, n.facing = a->facing, n.moving = a->moving;
		n.visible = a->visible ? 1 : 0, n.elevation = a->elevation, n.walkbox = a->walkbox;
		if (reu_compare(&n, SH_ACT + i * sizeof(n), sizeof(n)) < sizeof(n)) { /* (the last ones: in the REU) */
			w8(T_A);
			w8((u8)i);
			w8(n.room);
			w16(n.x);
			w16(n.y);
			w8(n.costume);
			w16(n.facing);
			w8(n.moving);
			w8(n.visible);
			w16(n.elevation);
			w8(n.walkbox);
			reu_stash(&n, SH_ACT + i * sizeof(n), sizeof(n));
		}
	}
	/* O and C, in object order */
	no = next_diff(G.objOwnerState, SH_OWNERSTATE, 0, numObj, 1);
	nc0 = next_diff(G.classData, SH_CLASS, 0, numObj, 1);
	nc1 = next_actor_class(0, numObj);
	for (;;) {
		i = no;
		if (nc0 < i) i = nc0;
		if (nc1 < i) i = nc1;
		if (i >= numObj) break;
		if (no == i) {
			w8(T_O);
			w16(i);
			w8(G.objOwnerState[i] >> 4);
			w8(G.objOwnerState[i] & 0x0F);
			reu_stash(&G.objOwnerState[i], SH_OWNERSTATE + i, 1);
			no = next_diff(G.objOwnerState, SH_OWNERSTATE, i + 1, numObj, 1);
		}
		if (nc0 == i || nc1 == i) {
			w8(T_C);
			w16(i);
			w32(getClassData(i));
			reu_stash(&G.classData[i], SH_CLASS + i, 1);
			if (i < NUM_ACTORS) reu_stash(&G.actorClass[i], SH_CLASS + 0x400 + i, 1);
			nc0 = next_diff(G.classData, SH_CLASS, i + 1, numObj, 1);
			nc1 = next_actor_class(i + 1, numObj);
		}
	}
}

#ifdef P4
/* --- the VIC-II states, into the REU --- */
static unsigned long vaddr = VIC_REU;

static void vic_out(const void *p, u16 len) {
	const u8 *s = (const u8 *)p;
	u16 n;
	if (vaddr + len > VIC_END) {
		R_OVERFLOW = 2;
		return;
	}
	while (len) { /* (a transfer may not cross a 64 KB boundary) */
		n = 0 - (u16)vaddr;
		if (!n || n > len) n = len;
		reu_stash(s, vaddr, n);
		vaddr += n, s += n, len -= n;
	}
}
#endif

/* the run (in an overlay bank: main switches the KERNAL out first, the window is under it) */
static void run(void) {
	static vint args[NUM_SCRIPT_LOCAL];
	unsigned long frames, f1;
#ifdef P4
	unsigned long from;
	u32 rot;
#endif
	unsigned char i, k;
	int delta;
#ifdef HEAP_CAP /* (a measurement: the heap as if it were this size, LOOM64PLAYABLE.md) */
	res_init(IDX, IDX_MAX, heap_start, heap_size > HEAP_CAP ? HEAP_CAP : heap_size, SCRATCH, SCRATCH_MAX);
#else
	res_init(IDX, IDX_MAX, heap_start, heap_size, SCRATCH, SCRATCH_MAX);
#endif
	res_use_reu(CACHE_BANKS);
	res_spill = SPILL;
#ifdef P4
	rh_stash = stage_stash, rh_fetch = stage_fetch, rh_stageSize = HEAP_STAGE_SIZE;
#endif
	R_HEAP = heap_size;
	if (!reu_compare_calibrate(SH_SCRATCH)) {
		R_ERROR = 1;
		goto done;
	}
	/* the shadows start as host.c's: zero */
	reu_clear(SH_VARS, 0x400);
	reu_clear(SH_SLOTS, 0x400);
	reu_clear(SH_OWNERSTATE, 0x400);
	reu_clear(SH_CLASS, 0x800);
	memset(SCRATCH, 0xff, NUM_ACTORS * sizeof(ActRec)); /* (the actors' records: none yet) */
	reu_stash(SCRATCH, SH_ACT, NUM_ACTORS * sizeof(ActRec));
	/* (CIA 1's time of day from 0, 50 Hz mains) */
	*(unsigned char *)0xdc0e |= 0x80;
	*(unsigned char *)0xdc0b = 0, *(unsigned char *)0xdc0a = 0, *(unsigned char *)0xdc09 = 0,
	*(unsigned char *)0xdc08 = 0;

	raddr = REPLAY;
	replay_fill();
	if (rd8() != 0x4c || rd8() != 0x36 || rd8() != 0x34 || rd8() != 0x52) { /* "L64R" (ASCII: cc65 makes 'L' PETSCII) */
		R_ERROR = 2;
		goto done;
	}
	frames = rd16();
	if (!frames) frames = 0xFFFFFFFFul; /* (0: more than 65,535, as many as the replay holds or a test runs) */
#ifdef P4
	{
		static u8 pc[10];
		static unsigned long last;
		reu_fetch(pc, PIECE_REU, 10);
		from = (unsigned)(pc[0] | pc[1] << 8) | (unsigned long)pc[8] << 16; /* (cc65: u8 << 8 is a signed int) */
		if (!from) from = 1;
		last = (unsigned)(pc[2] | pc[3] << 8) | (unsigned long)pc[9] << 16;
		if (last && last < frames) frames = last;
		rot = pc[4] | (u16)pc[5] << 8 | (u32)pc[6] << 16 | (u32)pc[7] << 24;
	}
#endif
	res_insert(1);
#ifdef P4
	if (!engine_init() || !gfx_load()) {
#else
	if (!engine_init()) {
#endif
		R_ERROR = 3;
		goto done;
	}
	engine_boot();
	for (f1 = 1; f1 <= frames && !G.fatal && STOP != 1; f1++) {
		delta = engine_frame_delta();
		G.forcedMusicTimer = (int)rd16();
		k = rd8();
		for (i = 0; i < k; i++) {
			u8 kind = rd8();
			int x = (int)rd16(), y = (int)rd16(), code = (int)rd16(), val = (int)rd16();
			if (kind == EV_VAR) {
				vm_write_var((u16)code, val);
				continue;
			}
			if (kind == EV_SCRIPT) {
				memset(args, 0, sizeof(args));
				args[0] = val;
				runScript((u16)code, 0, 0, args);
				continue;
			}
			G.mouseX = x;
			G.mouseY = y;
			if (kind == EV_LEFT) G.leftBtnPressed = 1;
			else if (kind == EV_RIGHT) G.rightBtnPressed = 1;
			else if (kind == EV_KEY) G.keyPressed = (u16)code;
		}
		nanswers = rd8();
		for (i = 0; i < nanswers; i++) answers[i] = rd8();
		apos = 0;
		w8(T_F);
		w8((u8)delta);
		w8(G.currentRoom);
		w16(G.camera.curX);
		scummLoop(delta);
		frame_end();
#ifdef P4
		/* the picture, every tick (the sprite rotation counts them); then loomrun's headless resume */
		if (f1 == from && !gfx_composes()) from++; /* (a piece starts at a tick that composes: the next, then) */
		if (f1 >= from) {
			if (f1 == from) {
				R_TOD_FROM[0] = *(unsigned char *)0xdc0b; /* (reading the hours latches the rest) */
				R_TOD_FROM[1] = *(unsigned char *)0xdc0a;
				R_TOD_FROM[2] = *(unsigned char *)0xdc09;
				R_TOD_FROM[3] = *(unsigned char *)0xdc08;
				if (from > 1) gfx_resume(rot);
			}
			if (gfx_composes()) gfx_compose(); /* (resident: no bank copied in on a tick that does not compose) */
		}
		if (f1 >= from && f1 % P4_EVERY == 0) {
			static u8 fb[4];
			fb[0] = (u8)f1, fb[1] = (u8)(f1 >> 8), fb[2] = (u8)(f1 >> 16), fb[3] = 0;
			vic_out(fb, 4);
			gfx_vic_dump(vic_out);
		}
		G.paused = G.restartQuery = 0;
#endif
		R_FRAMES = (unsigned)f1;
		R_FRAMES_HI = (u8)(f1 >> 16);
		BORDER = (u8)f1;
	}
	if (G.fatal) {
		R_FATAL = G.fatalCode;
		R_FSCRIPT = G.fatalScript;
		R_FPC = G.fatalPc;
		R_FOP = G.fatalOpcode;
	}
done:
	w8(T_END);
	if (tpos) trace_put(tpos);
	R_TRACE[0] = (u8)(taddr - TRACE);
	R_TRACE[1] = (u8)((taddr - TRACE) >> 8);
	R_TRACE[2] = (u8)((taddr - TRACE) >> 16);
	R_LOADS = ovl_loads;
#ifdef P4
	R_VIC[0] = (u8)(vaddr - VIC_REU);
	R_VIC[1] = (u8)((vaddr - VIC_REU) >> 8);
	R_VIC[2] = (u8)((vaddr - VIC_REU) >> 16);
	reu_stash(&gfx_st, GFX_ST_REU, sizeof(gfx_st));
	{
		extern unsigned char ovl_count[288];
		reu_stash(ovl_count, GFX_ST_REU + 0x100, 288);
	}
#endif
	R_TOD[0] = *(unsigned char *)0xdc0b; /* (reading the hours latches the rest) */
	R_TOD[1] = *(unsigned char *)0xdc0a;
	R_TOD[2] = *(unsigned char *)0xdc09;
	R_TOD[3] = *(unsigned char *)0xdc08;
	{ /* the stack's deepest point: the first byte main's fill is gone from */
		const unsigned char *b = heap_start + heap_size;
		while (b < heap_start + heap_size + STACK_SIZE && *b == STACK_FILL) ++b;
		R_STACK = (unsigned)(heap_start + heap_size + STACK_SIZE - b);
	}
	STATE = 1;
	for (;;) ;
}

int main(void) {
	memset((void *)0x02e0, 0, 23); /* (not $02F7-$02FA) */
	memset(heap_start + heap_size, STACK_FILL, STACK_SIZE - 64); /* (main's caller and frame: the top) */
	STATE = 0;
	STOP = 0;
	if (fl_status) return 1; /* (the install ran before main, with the KERNAL: src/lib/flonce.s) */
	__asm__("sei");
	*(unsigned char *)0x01 = 0x35; /* KERNAL and BASIC out, I/O in */
	*(unsigned *)0xfffa = (unsigned)nmi; /* (RESTORE: nothing) */
	*(unsigned char *)0xd011 &= ~0x10; /* the screen off: no badlines */
	fl_init();
	run();
	return 0;
}
