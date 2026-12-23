/* loom64: engine setup and the main loop. Ported by hand from loomrt src/loop.c (ScummVM
 * ScummEngine::resetScumm, resetScummVars, scummLoop and processInput, version 3 paths, Loom DOS) to
 * C89. GPLv2+. */
#include <string.h>

#include "arena.h"
#include "charset.h"
#include "engine.h"
#include "gfx.h"
#include "fatal.h"
#include "hooks.h"
#include "../lib/res.h"
#include "../lib/resheap.h"
extern unsigned rh_stamp; /* (src/lib/resheap.c) */

/* ---- cursor (ScummEngine_v5 resetCursors / redefineBuiltinCursorFromChar / setBuiltinCursor /
 * animateCursor) ---- */
static const u8 default_cursor_colors[4] = { 15, 15, 7, 8 };

static void resetCursors(void) {
	static const u16 def[4][16] = {
		{ 0x0080, 0x0080, 0x0080, 0x0080, 0x0080, 0x0080, 0x0000, 0x7e3f,
		  0x0000, 0x0080, 0x0080, 0x0080, 0x0080, 0x0080, 0x0080, 0x0000 },
		{ 0x0000, 0x7ffe, 0x6006, 0x300c, 0x1818, 0x0c30, 0x0660, 0x03c0,
		  0x0660, 0x0c30, 0x1998, 0x33cc, 0x67e6, 0x7ffe, 0x0000, 0x0000 },
		{ 0x0000, 0x4000, 0x6000, 0x7000, 0x7800, 0x7c00, 0x7e00, 0x7f00,
		  0x7f80, 0x78c0, 0x7c00, 0x4600, 0x0600, 0x0300, 0x0300, 0x0180 },
		{ 0x1e00, 0x1200, 0x1200, 0x1200, 0x1200, 0x13ff, 0x1249, 0x1249,
		  0xf249, 0x9001, 0x9001, 0x9001, 0x8001, 0x8001, 0x8001, 0xffff },
	};
	static const u8 hot[8] = { 8, 7, 8, 7, 1, 1, 5, 0 };
	memcpy(G.cursorImages, def, sizeof(def));
	memcpy(G.cursorHotspots, hot, 8);
}

/* charset 0's glyph (resident 5, read now), drawBits1 into a width x fontHeight cursor */
void cursor_define_from_char(u8 idx, u8 chr) {
	u8 w, h, x, y;
	u16 *ptr;
	const u8 *glyphs;
	if (idx > 3) { vm_fatal(F_OPCODE); return; }
	charset_set_cur(0); /* (ScummVM leaves charset 0 selected) */
	w = charset_char_width(chr);
	h = charset_font_height();
	if (w > 16) w = 16;
	if (h > 16) h = 16;
	ptr = G.cursorImages[idx];
	memset(ptr, 0, 16 * sizeof(u16));
	glyphs = res_get(RT_RESIDENT, 5);
	if (glyphs && chr < CS.numChars && (unsigned)chr * 8 + 8 <= res_size)
		/* drawBits1 reads ceil(w/8) bytes per row; Loom's glyphs are <= 8 wide */
		for (y = 0; y < h && y < 8; y++)
			for (x = 0; x < w && x < 8; x++)
				if (glyphs[chr * 8 + y] & (0x80 >> x)) ptr[y] |= (u16)(1u << (15 - x));
}

/* the cursor's picture: rows (bit 15 leftmost), hotspot, colour; 0 when it is hidden */
u8 cursor_get(const u16 **rows, u8 *hotX, u8 *hotY, u8 *color) {
	u8 c = G.currentCursor & 3;
	*rows = G.cursorImages[c];
	*hotX = G.cursorHotspots[c * 2];
	*hotY = G.cursorHotspots[c * 2 + 1];
	*color = G.cursorColor;
	return G.cursorState > 0;
}

void cursor_set_hotspot(u8 idx, u8 x, u8 y) {
	if (idx > 3) { vm_fatal(F_OPCODE); return; }
	G.cursorHotspots[idx * 2] = x;
	G.cursorHotspots[idx * 2 + 1] = y;
}

static void setBuiltinCursor(u8 idx) { G.cursorColor = default_cursor_colors[idx & 3]; }

static void animateCursor(void) {
	if (G.cursorAnimate) {
		if (!(G.cursorAnimateIndex & 1)) setBuiltinCursor((G.cursorAnimateIndex >> 1) & 3);
		G.cursorAnimateIndex++;
	}
}

/* Common::RandomSource (xorshift, Marsaglia 13/21/11), so that a seed gives the same numbers as
 * ScummVM's --random-seed */
void rng_seed(u32 seed) { G.randSeed = seed ? seed : 1; }

#ifdef __CC65__
u32 rng_s;
void __fastcall__ rng_steps(u16 n); /* src/engine/rng.s: n steps of rng_s, as rng_step's below */
static void rng_run(u16 n) {
	rng_s = G.randSeed;
	rng_steps(n);
	G.randSeed = rng_s;
}
#define rng_step() rng_run(1)
#else
static void rng_step(void) {
	u32 s = G.randSeed;
	s ^= s >> 13;
	s ^= s << 21;
	s ^= s >> 11;
	G.randSeed = s;
}
#endif

u16 rng_next(u16 max) {
	rng_step();
	return (u16)((u32)(G.randSeed * 0xDEADBF03ul) % ((u32)max + 1));
}

/* ScummEngine::dissolveEffect draws a random permutation of the screen blocks; the picture is the
 * platform's, but the random numbers it takes must be taken here too. Only the generator's state
 * matters (the numbers are not used), and each takes one step of it. */
static void dissolveRandom(int width, int height) {
	int vw = SCREEN_W, vh = G.screenH - G.screenB;
	u16 w = vw / width + (vw % width ? 1 : 0), h = vh / height + (vh % height ? 1 : 0);
	u16 n = w * h;
#ifdef __CC65__
	if (n > 1) rng_run(n - 1);
#else
	u16 i;
	for (i = 1; i < n; i++) rng_step();
#endif
}

static void effectRandom(u8 effect) {
	switch (effect) {
	case 128: dissolveRandom(8, 4); break; /* dissolveEffectSelector, DOS EGA */
	case 134: dissolveRandom(1, 1); break;
	case 135: dissolveRandom(1, G.screenH - G.screenB); break;
	default: break;
	}
}

/* ScummEngine::fadeIn / fadeOut, as far as the engine state goes */
void fadeIn(u8 effect) {
	effectRandom(effect);
	G.screenEffectFlag = 1;
}

void fadeOut(u8 effect) {
	G.camera.lastX = G.camera.curX;
	if (G.screenEffectFlag && effect != 0) effectRandom(effect);
	G.screenEffectFlag = 0;
}

static void resetScummVars(void) {
	VAR(VAR_SOUNDCARD) = 3;  /* loom64 plays the AdLib arrangement (on the SID): AdLib */
	VAR(VAR_VIDEOMODE) = 13; /* EGA */
	VAR(39) = 80;            /* Loom DOS v3 */
	VAR(VAR_HEAPSPACE) = 1400;
	VAR(VAR_CHARINC) = 4;
	setTalkingActor(0);
	VAR(VAR_CURRENT_LIGHTS) = 1 | 2 | 8; /* LIGHTMODE_actor_use_base_palette | room_lights_on | actor_use_colors */
}

static void resetScumm(void) {
	u8 i;
	TextStyle *d;
	initScreens(16, 144);
	for (i = 0; i < 16; i++) G.roomPalette[i] = G.shadowPalette[i] = i;
	charset_init();
	G.shakeEnabled = 0;
	G.cursorAnimate = 1;
	resetCursors();
	G.cursorAnimateIndex = 0;
	setBuiltinCursor(0);
	actors_init();
	G.numNestedScripts = 0;
	G.cutSceneStackPointer = 0;
	memset(G.cutScenePtr, 0, sizeof(G.cutScenePtr));
	memset(G.cutSceneData, 0, sizeof(G.cutSceneData));
	verbs_reset();
	G.camera.leftTrigger = 10;
	G.camera.rightTrigger = 30;
	G.camera.mode = 0;
	G.camera.follows = 0;
	G.mouseX = 104;
	G.mouseY = 56;
	G.ENCD_offs = G.EXCD_offs = 0;
	G.currentScript = 0xFF;
	G.sentenceNum = 0;
	G.currentRoom = 0;
	G.numObjectsInRoom = 0;
	G.actorToPrintStrFor = 0;
	G.charsetBufPos = 0;
	G.haveMsg = 0;
	G.haveActorSpeechMsg = 0;
	G.screenStartStrip = 0;
	G.defaultTextSpeed = 6;
	G.talkDelay = 0;
	G.keepText = 0;
	G.nextLeft = G.nextTop = 0;
	G.currentCursor = 0;
	G.cursorState = 0;
	G.userPut = 0;
	G.newEffect = 129;
	G.fullRedraw = 1;
	clearDrawObjectQueue();
	for (i = 0; i < 6; i++) {
		d = &G.string[i].def;
		d->xpos = 0;
		d->ypos = 0;
		d->right = SCREEN_W - 1;
		d->height = 0;
		d->color = 0xF;
		d->center = 0;
		d->charset = 0;
	}
}

/* the global objects' first state, owner and classes: resident resource 2 (l64export INDX: per
 * object u8 owner | state << 4, then 24 class bits); 1 = fine */
u8 engine_init(void) {
	const u8 *p;
	u16 i;
	memset(&G, 0, sizeof(G));
	gfx_pace = 0; /* (gfx.h: with G.frame) */
	arena_reset();
	vm_follow_heap();
	G.forcedMusicTimer = -1;
	rng_seed(1);
	p = res_get(RT_RESIDENT, 2);
	if (!p) return 0;
	G.numGlobalObjects = res_size / 4;
	if (G.numGlobalObjects > NUM_GLOBAL_OBJECTS) return 0;
	for (i = 0; i < G.numGlobalObjects; i++, p += 4) {
		G.objOwnerState[i] = p[0];
		/* classes 5-7 and 9-16 none; 17-23 only on actors (engine.h) */
		if ((p[1] & 0x70) || p[2] || ((p[3] & 0x7F) && i >= NUM_ACTORS)) return 0;
		G.classData[i] = (p[1] & 0x8F) | (p[3] & 0x80) >> 3;
		if (i < NUM_ACTORS) G.actorClass[i] = p[3] & 0x7F;
	}
	if (!charset_load()) return 0;
	render_init();
	resetScumm();
	resetScummVars();
	sound_init();
	return 1;
}

void engine_boot(void) {
	static vint args[NUM_SCRIPT_LOCAL];
	memset(args, 0, sizeof(args));
	args[0] = 0; /* bootParam */
	runScript(1, 0, 0, args);
}

/* ScummEngine::go: delta in jiffies (60 Hz). (loom64's tick is 5 PAL frames: the game's 6 jiffies.) */
int engine_frame_delta(void) {
	vint delta = VAR(VAR_TIMER_NEXT);
	if (delta < 1) delta = 1;
	return (int)delta;
}

/* ScummEngine::processKeyboard, original-GUI path for v3 DOS. Keys are ScummVM "ascii" values:
 * characters, 27 Esc, 8 Backspace, 13 Enter, 315..323 F1..F9, 328/336/331/333 arrows. */
static void processKeyboard(u16 key) {
	u8 cutsceneExitKeyEnabled = VAR(VAR_CUTSCENEEXIT_KEY) != 0;
	if (VAR(VAR_PAUSE_KEY) && key == VAR(VAR_PAUSE_KEY)) {
		G.paused = 1; /* showOldStyleBannerAndPause(gsPause): the platform waits for a key */
		return;
	}
	if (VAR(VAR_RESTART_KEY) && key == VAR(VAR_RESTART_KEY)) {
		G.restartQuery = 1; /* queryRestart: the platform asks */
		return;
	}
	if (key == '.') {
		G.talkDelay = 0; /* talkstop key */
	} else if (cutsceneExitKeyEnabled && key == 27) {
		abortCutscene();
		G.mouseAndKeyboardStat = (u16)VAR(VAR_CUTSCENEEXIT_KEY);
	} else {
		G.mouseAndKeyboardStat = key;
	}
}

static void processInput(void) {
	u16 lastKeyHit = G.keyPressed;
	G.keyPressed = 0;
	if (G.mouseX < 0) G.mouseX = 0;
	if (G.mouseX > SCREEN_W - 1) G.mouseX = SCREEN_W - 1;
	if (G.mouseY < 0) G.mouseY = 0;
	if (G.mouseY > SCREEN_H - 1) G.mouseY = SCREEN_H - 1;
	G.virtMouseX = G.mouseX + G.screenStartStrip * 8;
	G.virtMouseY = G.mouseY - G.screenB;
	if (G.virtMouseY < 0 || G.virtMouseY >= G.screenH - G.screenB) G.virtMouseY = -1;

	G.mouseAndKeyboardStat = 0;
	/* Loom (v3) does not map the right button to Escape */
	if (G.leftBtnPressed)
		G.mouseAndKeyboardStat = MBS_LEFT_CLICK;
	else if (G.rightBtnPressed)
		G.mouseAndKeyboardStat = MBS_RIGHT_CLICK;
	G.leftBtnPressed = G.rightBtnPressed = 0;

	if (lastKeyHit) processKeyboard(lastKeyHit);
}

/* Sound::updateMusicTimer (the replay may force the reference value) */
static void updateMusicTimer(void) {
	VAR(VAR_MUSIC_TIMER) = G.forcedMusicTimer >= 0 ? G.forcedMusicTimer : hook_music_timer();
}

/* ScummEngine::playActorSounds */
static void playActorSounds(void) {
	u8 i, j;
	Actor *a;
	for (i = 1, a = &G.actors[1]; i < NUM_ACTORS; i++, a++) { /* (stepped: no multiply) */
		if (a->cost.soundCounter && isInCurrentRoom(a)) {
			G.currentScript = 0xFF;
			if (!G.fastMode) sound_start(a->sound[0]); /* ScummVM: fast mode would flood the queue */
			for (j = 1; j < NUM_ACTORS; j++) G.actors[j].cost.soundCounter = 0;
			return;
		}
	}
}

/* scummLoop's own work, in parts: scummLoop is little more than its calls, so the overlay bank each
 * call returns to (on the C64) is small, or none if the plan keeps scummLoop resident. (It tests what
 * makes displayDialog, checkExecVerbs and loop_effect return at once: most ticks, so their banks are
 * not loaded for nothing.) */
static void loop_begin(int delta) {
	rh_frame = rh_stamp + 1; /* (blocks used from here on are this tick's: src/lib/resheap.c rh_alloc) */
	VAR(VAR_TIMER) = delta;
	timers_advance(delta);
	if (delta > 15) delta = 15;
	decreaseScriptDelay(delta);
	G.talkDelay -= delta;
	if (G.talkDelay < 0) G.talkDelay = 0;
}

static void loop_vars(void) {
	/* scummLoop_updateScummVars */
	VAR(VAR_CAMERA_POS_X) = G.camera.curX;
	VAR(VAR_HAVE_MSG) = G.haveMsg;
	VAR(VAR_VIRT_MOUSE_X) = G.virtMouseX;
	VAR(VAR_VIRT_MOUSE_Y) = G.virtMouseY;
	VAR(VAR_MOUSE_X) = G.mouseX;
	VAR(VAR_MOUSE_Y) = G.mouseY;

	updateMusicTimer();
	/* scummLoop_handleSaveLoad: loads happen inside o4_saveLoadGame; then */
	if (G.completeScreenRedraw) {
		handleMouseOver();
		G.completeScreenRedraw = 0;
		G.fullRedraw = 1;
	}
}

static void loop_effect(void) {
	G.doEffect = 0;
	fadeIn(G.newEffect);
	/* clearClickedStatus */
	G.leftBtnPressed = G.rightBtnPressed = 0;
	G.keyPressed = 0;
	G.mouseAndKeyboardStat = 0;
}

static void loop_end(void) {
	G.camera.lastX = G.camera.curX;
	G.camera.lastY = G.camera.curY;
	animateCursor();
	G.frame++;
	if ((++gfx_pace & (GFX_PACE_SKIP - 1)) == gfx_every) gfx_pace = 0; /* (gfx.h: the compose's pace) */
}

#if defined(CTIME) && defined(__CC65__) /* (a measurement: each part's cycles, src/gfx/compose.c cte) */
void __fastcall__ ce(u8 i);
#define CE(i) ce(i);
/* the last tick's parts (and the compose after it) added to cteO when it did not compose (frame odd) */
#ifdef CTIME_PAR /* (the split by parity: 1.3 KB less heap) */
extern u32 cte[56], cteL[56], cteO[56], cteLO[56];
static u32 ctS[56], ctSL[56];
static u8 ctPar, ctI;
#define CT_FOLD \
	if (ctPar) for (ctI = 0; ctI < 56; ctI++) cteO[ctI] += cte[ctI] - ctS[ctI], cteLO[ctI] += cteL[ctI] - ctSL[ctI]; \
	memcpy(ctS, cte, sizeof ctS), memcpy(ctSL, cteL, sizeof ctSL); \
	ctPar = G.frame & 1;
#else
#define CT_FOLD
#endif
#else
#define CE(i)
#define CT_FOLD
#endif
void scummLoop(int delta) {
	CT_FOLD
	CE(0xFF)
	loop_begin(delta);
	if (G.haveMsg) displayDialog();
	processInput();
	loop_vars();
	CE(0)
	runAllScripts();
	CE(1)
	if (G.fatal) return;
	if (G.userPut > 0 && G.mouseAndKeyboardStat != 0) checkExecVerbs();
	if (G.sentenceNum) checkAndRunSentenceScript(); /* (it does nothing without one: no bank copied in for it) */
	CE(2)
	if (G.fatal) return;

	if (G.currentRoom != 0) {
		walkActors();
		CE(3)
		moveCamera();
		CE(4)
		if (render_pend) render_settle(0); /* (the last tick's redraw, unless this one redraws: with its objects' states) */
		updateObjectStates();
		CE(5)
		render_begin_actors(); /* (first: it decides whether the tick composes, gfx.h gfx_capSkip, which the drawing reads) */
		render_handle_drawing();
		CE(6)
		/* scummLoop_handleActors (flashlight: not used with the room lights on) */
		processActors();
		CE(7)
		G.fullRedraw = 0;
		if (G.doEffect) loop_effect();
		handleMouseOver();
		playActorSounds();
		CE(8)
	}
	sound_process(); /* scummLoop_handleSound */
	loop_end();
	CE(9)
}
