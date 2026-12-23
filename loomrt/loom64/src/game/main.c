/* loom64: the game (LOOM64PLAYABLE.md step 1). The engine (src/engine) and the compose (src/gfx), their
 * code in REU overlay banks, the picture shown by the display interrupt (src/game/irq.s). Disk 1 boots
 * it: the start-up (src/game/boot.s, before main) checks the drive and the REU and loads the overlay
 * banks from disk 1's LOOM64.OVL into the REU.
 *
 * A tick is 5 frames of the 50 Hz raster (the engine's delta of 6 jiffies of 1/60 s: LOOM64PORT.md 3.3);
 * a slower tick only waits less. The engine is given the delta the game asks for, as ScummVM does, so the
 * game is the same however slow the C64 is.
 *
 * REU (2 MB):
 *   $000000-$0FFFFF  the resource cache (src/lib/res.c)
 *   $100000-$13FFFF  big memory below BIG_APIC (src/p4/plat.c)
 *   $140000-$17FFFF  the overlay banks (src/game/boot.s loads them)
 *   $180000-$1D8FFF  big memory from BIG_APIC on (a verb image's room's objects last)
 *   $1DB400-$1DFBFF  the resource cache's spill area (src/lib/res.c res_spill)
 *   $1DFC00-$1DFC7F  the unpacker's copies (src/lib/unlz.s; the Makefile's LZ_REU)
 *   $1E0000-$1E32FF  the heap's compaction stage (src/lib/resheap.c rh_stash)
 *   $1E3400-$1E371F  the screen's rows 0-1 under a disk request or the load bar (ui_cover)
 *   $1E4000-$1EFFFF  (GAME_REPLAY) the replay, as the test builds' (tools/p3/replay.py)
 *   $1F0000-         the display program's stage (src/game/irq.s)
 *   $1F1000-         (GAME_REPLAY) the VIC-II state at the stop (gfx_vic_dump)
 *   $1FFF00          (GAME_REPLAY) the tick to stop at (u16, 0: the replay's end)
 *
 * Built with -DGAME_REPLAY it is the test build of the game (tools/vice/game.py): the input comes from
 * a replay of loomrt's (the events, the music timer, the sound answers), and it stops after a tick
 * with the picture shown, for a screenshot, and its VIC-II state in the REU. GPLv2+. */
#include <string.h>
#include "../engine/engine.h"
#include "../engine/hooks.h"
#include "../engine/gfx.h"
#include "../gfx/compose.h"
#include "../lib/fastload.h"
#include "../lib/res.h"
#include "../lib/reu.h"
#include "../lib/resheap.h"

#define CACHE_BANKS 0x0f /* (the resource cache: the REU's first 15 banks; the 16th holds the sounds) */
#define SND_REU 0x0f0000ul /* the sounds (src/game/sid.s SND_REU): 3 bytes a sound (its REU address, 0 none), then
                            * every sound, unpacked at boot */
#define SND_TAB_SIZE (128u * 3)
#define SND_FREQ (SND_REU + 0x200) /* (sid.s FREQ_MID) the pitches' SID frequencies: lo, hi each */
#define SND_INSTR (SND_REU + 0x300) /* (sid.s INSTR_MID) the instruments: 8 bytes each, 6 used */
#define SND_SOUNDS (SND_REU + 0x500)
#define HEAP_STAGE 0x1e0000ul
#define HEAP_STAGE_SIZE 0x3300u
#define IRQ_STAGE 0x1f0000ul /* (src/game/irq.s IRQ_STAGE_BANK) */
#define SPILL 0x1db400ul /* (res_spill: RES_SPILL_MAX bytes, up to the heap's stage) */
#define LZ_COPY 0x1dfc00ul
typedef char spill_fits[SPILL + RES_SPILL_MAX <= LZ_COPY && LZ_COPY + 128 <= HEAP_STAGE ? 1 : -1];
#define UI_SAVE 0x1e3400ul /* rows 0-1 as they were: 640 bytes of bitmap, 80 of screen, 80 of colour */
#define REPLAY 0x1e4000ul
#define REPLAY_END 0x1f0000ul
#define STOP_AT 0x1fff00ul
#define VIC_OUT 0x1f1000ul /* (GAME_REPLAY) the VIC-II state at the stop: u32 the tick, then LOOMVIC2 */
typedef char reu_layout[BIG_SIZE - BIG_APIC <= SPILL - 0x180000ul && HEAP_STAGE + HEAP_STAGE_SIZE <= UI_SAVE &&
                        UI_SAVE + 800 <= REPLAY ? 1 : -1];

/* for a harness (the test builds' places, tools/vice/p3.py) */
#define R_FRAMES (*(unsigned *)0x02e0)
#define R_FATAL (*(unsigned char *)0x02e2)
#define R_FSCRIPT (*(unsigned *)0x02e3)
#define R_FPC (*(unsigned *)0x02e5)
#define R_FOP (*(unsigned char *)0x02e7)
#define R_BUSY (*(unsigned long *)0x02e8) /* (GAME_REPLAY) the C64 time the ticks worked (not waited), a benchmark:
                                            * in 64 cycles (CIA 2's timers, free in the game) */
#define R_ERROR (*(unsigned char *)0x02f0) /* 2 bad replay, 3 engine_init, 4 the sounds, 5 gfx_load */
#define R_WANTRES ((unsigned char *)0x02f5) /* the resource a disk is asked for: type, id */
#define STATE (*(volatile unsigned char *)0x02f7) /* 1: stopped */
#define WANT (*(volatile unsigned char *)0x02f8)
#define ACK (*(volatile unsigned char *)0x02f9)
#define FORGET (*(volatile unsigned char *)0x02fa) /* (GAME_REPLAY) set: the game asks for its disk again
                                                    * before the next tick (the disk-request check) */

extern unsigned char heap_start[];
extern const unsigned heap_size;
void irq_start(void);
void irq_swap(void);
extern volatile unsigned char irq_frames;
extern volatile unsigned irq_curx;
extern volatile unsigned char irq_cury, irq_clicks, irq_live, irq_key;
static unsigned char taken; /* the fire presses taken as clicks (irq_clicks counts them) */

#define IDX_MAX 0x0028u /* the index's header and type table (8 + 3 x 10 types): the entries are in the REU
                         * (src/lib/res.c IDX_REU; the whole index: 1,570 bytes, 766 ids of 10 types) */
#define SCRATCH_MAX 0x0200u
static unsigned char IDX[IDX_MAX], SCRATCH[SCRATCH_MAX];

/* the SID driver (src/game/sid.s) */
void sid_init(void);
void __fastcall__ sid_start(unsigned char id);
void __fastcall__ sid_stop(unsigned char id);
unsigned char __fastcall__ sid_status(unsigned char id);
extern unsigned sid_timer;

static void stage_stash(const unsigned char *p, unsigned off, unsigned n) { reu_stash(p, HEAP_STAGE + off, n); }
static void stage_fetch(unsigned char *p, unsigned off, unsigned n) { reu_fetch(p, HEAP_STAGE + off, n); }

/* --- disk requests and the load bar (LOOM64PLAYABLE.md step 4) ---
 * Both show in the screen's rows 0-1 (Loom's message line and the room's first): what was there goes to
 * the REU first and comes back after, so the compose finds the display as it left it. A request asks for
 * the disk, the bar shows a chain's copy from the disk into the REU once it has taken 0.3 s. A harness
 * answers a request through ACK, as a player with fire. */
#define BITMAP ((u8 *)0xe000)
#define SCREEN ((u8 *)0xc000)
#define COLOUR ((u8 *)0xd800)
#define BAR_AFTER 15 /* frames: 0.3 s */
extern u8 fontN, fw[];                              /* (src/gfx/compose.c) */
void __fastcall__ font_rows(u8 chr, u8 *dst);       /* (src/gfx/iofont.s) */
static u8 covered, barCells, barStart;
static unsigned barNext;                            /* res_load_done at the bar's next cell */
u8 ui_bars; /* loads the bar showed for (a harness reads it) */

/* rows 0-1 into the REU and blank: white text (%01) and a light grey bar (%10) on the background */
static void ui_cover(void) {
	if (covered) return;
	covered = 1;
	reu_stash(BITMAP, UI_SAVE, 640);
	reu_stash(SCREEN, UI_SAVE + 640, 80);
	reu_stash(COLOUR, UI_SAVE + 720, 80);
	memset(BITMAP, 0, 640);
	memset(SCREEN, 0x1f, 80);
}

static void ui_uncover(void) {
	if (!covered) return;
	covered = 0;
	reu_fetch(BITMAP, UI_SAVE, 640);
	reu_fetch(SCREEN, UI_SAVE + 640, 80);
	reu_fetch(COLOUR, UI_SAVE + 720, 80);
}

/* the text: a character at ux in the row at ubm, in the game's font (multicolour pixels; the PETSCII of
 * cc65's literals and ca65's strings back to ASCII), and message n of src/game/diskmsg.s */
u8 __fastcall__ ui_msgc(u8 i); /* (src/game/diskmsg.s, in this bank) */
static u8 ux, *ubm;
static void ui_chr(u8 c) {
	u8 g[8], w, i, y;
	if (c >= 0x41 && c <= 0x5a) c += 0x20;
	else if (c >= 0xc1 && c <= 0xda) c -= 0x80;
	if (c >= fontN) return;
	font_rows(c, g);
	for (w = fw[c], i = 0; i < w && ux < 160; ++i, ++ux)
		for (y = 0; y < 8; ++y)
			if (g[y] & (0x80 >> i)) ubm[(ux >> 2) * 8 + y] |= 0x40 >> ((ux & 3) * 2);
}

static void ui_say(u8 n) {
	u8 i = 0, c;
	while (n)
		if (!ui_msgc(i++)) --n;
	while ((c = ui_msgc(i++)) != 0) ui_chr(c);
}

/* the bar's cells so far (1-38 of row 0, lines 3 and 4) */
static void ui_bar(void) {
	u8 n;
	unsigned per = res_load_total / 38 + 1;
	if (!covered) {
		ui_cover();
		++ui_bars;
	}
	for (n = (u8)(res_load_done / per); barCells < n; ++barCells)
		BITMAP[8 + barCells * 8 + 3] = BITMAP[8 + barCells * 8 + 4] = 0xaa;
	barNext = per * (barCells + 1);
}

/* res.c: a sector was read, or a chain's copy into the REU starts or ends (res_load_total, 0 at the end)
 * (after every sector, so in the disk's bank, src/game/overlays.extra; ui_bar's only when the bar changes) */
void ui_progress(void) {
	if (!res_load_total) {
		if (covered) ui_uncover();
	} else if (!res_load_done)
		barStart = irq_frames, barCells = 0, barNext = 0;
	else if (covered ? res_load_done >= barNext : (u8)(irq_frames - barStart) >= BAR_AFTER)
		ui_bar();
}

void ui_ask(unsigned char want, unsigned char found) {
	ui_cover();
	ubm = BITMAP, ux = 4;
	if (found) {
		ui_say(1); /* "This is LOOM disk N." */
		ui_chr((u8)('0' + found));
		ui_chr('.');
	} else
		ui_say(0); /* "No LOOM disk in the drive." */
	ubm = BITMAP + 320, ux = 4;
	ui_say(2); /* "Insert LOOM disk N and press fire." */
	ui_chr((u8)('0' + want));
	ui_say(3);
	R_WANTRES[0] = res_want_type, R_WANTRES[1] = res_want_id;
	WANT = want;
}

/* the disk asked for goes in, then fire (or Return); a harness answers through ACK */
void ui_wait(void) {
	ACK = 0;
	taken = irq_clicks;
	while (!ACK && taken == irq_clicks) ;
	taken = irq_clicks;
	ACK = 0;
	WANT = 0;
	ui_uncover();
}

#ifndef GAME_REPLAY
/* the last key pressed (ScummVM's code), 0 if none */
static u16 key_take(void) {
	u8 k;
	__asm__("sei");
	k = irq_key;
	irq_key = 0;
	__asm__("cli");
	return k >= 0xF1 ? 315 + (k - 0xF1) : k; /* (F1-F8: 315-322) */
}

/* the pause and the restart question (their banner shown): any key or fire goes on; the restart's yes
 * key (string 5's last character, either case) restarts (loomrt src/main.c) */
static void answer(void) {
	u16 k;
	const u8 *q;
	u8 yes;
	while (!(k = key_take()) && taken == irq_clicks) ;
	taken = irq_clicks;
	if (G.restartQuery && k) {
		q = string_ptr(5);
		yes = q && q[0] ? q[strlen((const char *)q) - 1] : 'Y';
		if (k == yes || k == (yes ^ 0x20)) G.restartRequested = 1;
	}
	G.paused = G.restartQuery = 0;
}
#endif

#ifdef GAME_REPLAY
/* --- the replay, read from the REU (as src/p3/main.c) --- */
#define RBUF 16
static unsigned char rbuf[RBUF], rpos;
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
enum { EV_KEY = 0x4b, EV_LEFT = 0x4c, EV_RIGHT = 0x52, EV_SCRIPT = 0x53, EV_VAR = 0x56 };
static unsigned char answers[64];
static unsigned char nanswers, apos;
static unsigned long vaddr = VIC_OUT;
static void vic_out(const void *p, u16 len) {
	reu_stash(p, vaddr, len); /* (within $1F0000-$1FFFFF: no 64 KB boundary) */
	vaddr += len;
}
#endif

/* the sounds (LOOM64PLAYABLE.md step 3): the driver's tables from its image (resident 3), and every
 * sound (all on disk 1, in the drive now) unpacked into the REU, where the driver reads them while they
 * play. 0: the driver image is missing */
static unsigned char snd_load(void) {
	static unsigned char id, i, ent[6];
	static unsigned long at;
	const unsigned char *p = res_get(RT_RESIDENT, 3);
	if (!p || res_size < 0x1d7 + 6 * 64) return 0;
	/* (sidconv's driver image at $1000: freqLo at $117, freqHi at $177, the instruments' 6 fields at
	 * $1d7, 64 apart) */
	for (i = 0; i < 96; i++) {
		ent[0] = p[0x117 + i], ent[1] = p[0x177 + i];
		reu_stash(ent, SND_FREQ + 2u * i, 2);
	}
	for (i = 0; i < 64; i++) {
		for (id = 0; id < 6; id++) ent[id] = p[0x1d7 + 64u * id + i];
		reu_stash(ent, SND_INSTR + 8u * i, 6);
	}
	reu_clear(SND_REU, SND_TAB_SIZE);
	at = SND_SOUNDS;
	for (id = 1; id < 128; id++) {
		if (!res_entry(RT_SOUND, id) || !(p = res_get(RT_SOUND, id))) continue;
		reu_stash(p, at, res_size);
		ent[0] = (unsigned char)at, ent[1] = (unsigned char)(at >> 8), ent[2] = (unsigned char)(at >> 16);
		reu_stash(ent, SND_REU + 3u * id, 3);
		at += res_size;
	}
	res_forget(RT_SOUND, 0);
	sid_init();
	return 1;
}

/* --- the hooks: the SID driver plays the sounds and says which still play --- */
u8 hook_sound_running(u8 id, u8 computed) {
#ifdef GAME_REPLAY
	if (apos < nanswers) return answers[apos++];
#endif
	return computed || sid_status(id);
}

int hook_music_timer(void) {
	static unsigned t;
	__asm__("sei");
	t = sid_timer;
	__asm__("cli");
	return (int)t;
}

void hook_sound_start(u8 id) {
	sid_start(id);
}

void hook_sound_stop(u8 id) {
	sid_stop(id);
}

void hook_random(u16 max, u16 value) {
	(void)max, (void)value;
}

void hook_text(u8 slot, const u8 *msg) {
	(void)slot, (void)msg;
}

/* the game (in an overlay bank: main switches the KERNAL out first, the window is under it) */
/* the run's state, for its tick loop (statics: ticks is resident and run banked) */
static unsigned tick, stopAt;
static unsigned char due, step; /* (the frame the last tick ended at; the frames a tick takes) */
#ifdef GAME_REPLAY
/* (R_BUSY's count: CIA 2's timers A and B as one 32-bit count down of cycles; mark, where it was last added
 * to. Frames counted (irq_frames) would lose 256 at a part of a tick over 255 frames: a long compose) */
static unsigned long mark;
static unsigned long busy_cycles(void) {
	static unsigned char a, b, c, d;
	do {
		d = *(volatile u8 *)0xdd07, c = *(volatile u8 *)0xdd06;
		b = *(volatile u8 *)0xdd05, a = *(volatile u8 *)0xdd04;
	} while (d != *(volatile u8 *)0xdd07 || c != *(volatile u8 *)0xdd06);
	return ~((unsigned long)d << 24 | (unsigned long)c << 16 | (unsigned long)b << 8 | a);
}
static void busy(void) {
	unsigned long t = busy_cycles();
	R_BUSY += (t - mark) >> 6;
	mark = t - ((t - mark) & 63);
}
#define BUSY() busy()
#else
#define BUSY()
#endif
static unsigned owed;
static int delta;
#ifdef GAME_REPLAY
/* a tick's input from the replay (banked: once a tick) */
static void replay_input(void) {
	static vint args[NUM_SCRIPT_LOCAL];
	unsigned char i, k;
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
}

/* the VIC-II state at the stop (banked) */
static void replay_stop(void) {
	static u8 fb[4];
	fb[0] = (u8)tick, fb[1] = (u8)(tick >> 8), fb[2] = fb[3] = 0;
	vic_out(fb, 4);
	gfx_vic_dump(vic_out);
}
#else
/* the restart the game asked for (banked: rare); 0 if the engine failed */
static unsigned char restart(void) {
	u32 seed = G.randSeed; /* (ScummVM keeps its random source over a restart) */
	sid_init(); /* (every sound stops) */
	if (!engine_init()) return 0;
	rng_seed(seed);
	engine_boot();
	return 1;
}
#endif

#ifndef GAME_REPLAY
/* a tick's input (LOOM64PLAYABLE.md step 2): the cursor where the sticks moved it; a fire press a click,
 * one a tick (two quick presses stay two clicks: a double click) */
static void input(void) {
	__asm__("sei");
	G.mouseX = (int)irq_curx;
	G.mouseY = irq_cury;
	__asm__("cli");
	if (taken != irq_clicks) {
		taken++;
		G.leftBtnPressed = 1;
	}
	G.keyPressed = key_take();
}
#endif

/* after a tick: questions, a restart, the stop, and the wait for the next tick (banked, with input);
 * 0: stop (1 more: engine_init failed at a restart) */
static unsigned char after(void) {
#ifdef GAME_REPLAY
	BUSY();
	G.paused = G.restartQuery = 0; /* (a replay goes on at once, as loomrun) */
#else
	if (G.paused || G.restartQuery) answer();
	if (G.restartRequested && !restart()) return 2;
	G.quitRequested = 0; /* (no quitting a C64 game) */
#endif
	R_FRAMES = tick;
#ifdef GAME_REPLAY
	if (tick == stopAt) {
		replay_stop();
		return 0;
	}
#endif
	/* (the game itself never stops: its tick count wraps after 65,535, a playthrough is about 70,100) */
	/* the tick's time: delta jiffies of 1/60 s, 5 frames for 6 (the rest owed to the next tick); a late
	 * tick waits for nothing, and the next one counts from now. The frames since the last tick's end (due)
	 * against the tick's own, not the sign of a difference: irq_frames is 8 bits, and a tick of 133-260 frames
	 * looked early and waited up to 2.5 s more (a tick of 256-260 still waits, at most its own 5 frames) */
	owed += (unsigned)delta * 5;
	step = (u8)(owed / 6);
	owed %= 6;
	if ((u8)(irq_frames - due) >= step) due = irq_frames;
	else {
		due += step;
		while (irq_frames != due) ;
	}
#ifdef GAME_REPLAY
	mark = busy_cycles(); /* (the wait not counted) */
#endif
	return 1;
}

/* the ticks, until the end or a fatal error (in a small bank of its own with input and after:
 * src/game/overlays.extra). 0: engine_init failed at a restart */
unsigned char ticks(void) {
	static unsigned char r;
	due = irq_frames;
#ifdef GAME_REPLAY
	*(volatile u8 *)0xdd0f = 0, *(volatile u8 *)0xdd0e = 0; /* (timer B counts A's underflows: one 32-bit count) */
	*(volatile u8 *)0xdd04 = 0xff, *(volatile u8 *)0xdd05 = 0xff, *(volatile u8 *)0xdd06 = 0xff, *(volatile u8 *)0xdd07 = 0xff;
	*(volatile u8 *)0xdd0f = 0x51, *(volatile u8 *)0xdd0e = 0x11;
	R_BUSY = 0, mark = busy_cycles();
#endif
	for (tick = 1; !G.fatal; tick++) {
		delta = engine_frame_delta();
#ifdef GAME_REPLAY
		if (FORGET) {
			FORGET = 0;
			r = res_disk;
			res_disk = 0;
			res_insert(r);
		}
		replay_input();
#else
		input();
#endif
		if (G.leftBtnPressed || G.keyPressed) GFX_NOW(); /* (what it does shows at once: gfx.h) */
		scummLoop(delta);
		BUSY(); /* (the replay build's count: each part of a tick under 256 frames) */
		if (gfx_composes() && gfx_compose()) { /* (gfx_composes resident: no bank copied in on a tick that does not compose) */
			reu_stash(gfx_irq_table(), IRQ_STAGE, GFX_IRQ_TAB_SIZE);
			irq_swap();
		}
		r = after();
		if (r != 1) return r != 2;
	}
	return 1;
}

static void run(void) {
	res_init(IDX, IDX_MAX, heap_start, heap_size, SCRATCH, SCRATCH_MAX);
	res_use_reu(CACHE_BANKS);
	res_spill = SPILL;
	rh_stash = stage_stash, rh_fetch = stage_fetch, rh_stageSize = HEAP_STAGE_SIZE;
#ifdef GAME_REPLAY
	raddr = REPLAY;
	replay_fill();
	if (rd8() != 0x4c || rd8() != 0x36 || rd8() != 0x34 || rd8() != 0x52) { /* "L64R" */
		R_ERROR = 2;
		goto done;
	}
	stopAt = rd16();
	reu_fetch(&tick, STOP_AT, 2);
	if (tick && (!stopAt || tick < stopAt)) stopAt = tick;
#endif
	res_insert(1);
	R_ERROR = 4; /* (the step that failed: 4 the sounds, 3 the engine, 5 the display's data) */
	if (!snd_load()) goto done;
	R_ERROR = 3;
	if (!engine_init()) goto done;
	R_ERROR = 5;
	if (!gfx_load()) goto done;
	R_ERROR = 0;
	engine_boot();
	if (!ticks()) {
		R_ERROR = 3;
		goto done;
	}
	if (G.fatal) {
		R_FATAL = G.fatalCode;
		R_FSCRIPT = G.fatalScript;
		R_FPC = G.fatalPc;
		R_FOP = G.fatalOpcode;
	}
done:
	STATE = 1;
	for (;;) ;
}

int main(void) {
	memset((void *)0x02e0, 0, 23); /* (not $02F7-$02FA) */
	STATE = 0;
#ifdef GAME_REPLAY
	FORGET = 0;
#endif
	__asm__("sei");
	*(unsigned char *)0x01 = 0x35; /* KERNAL and BASIC out, I/O in */
	irq_start(); /* (VIC bank 3: then the loader's lines) */
#ifndef GAME_REPLAY
	irq_live = 1; /* (the cursor's sprite follows the stick; a replay's test build shows the compose's) */
#endif
	fl_init();
	run();
	return 0;
}
