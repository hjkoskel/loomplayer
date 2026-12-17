/* loomrt - engine setup and main loop.
 * Port of ScummVM ScummEngine::resetScumm, resetScummVars, scummLoop and
 * processInput (version 3 paths, Loom DOS EGA). GPLv2+. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "charset.h"
#include "sound.h"
#include "render.h"
#include "vm_internal.h"

static int restartRequested, quitRequested;

void engine_request_restart(void) { restartRequested = 1; }
void engine_request_quit(void) { quitRequested = 1; }
int engine_quit_requested(void) { return quitRequested; }
int engine_restart_requested(void) { return restartRequested; }

/* ---- cursor (ScummEngine_v5 resetCursors / redefineBuiltinCursorFromChar /
 * setBuiltinCursor / animateCursor) ---- */
static uint16_t cursorImages[4][17];
static uint8_t cursorHotspots[8];
static int cursorAnimateIndex, cursorColor = 15;
static const uint8_t default_cursor_colors[4] = { 15, 15, 7, 8 };

static void resetCursors(void) {
	static const uint16_t def[4][16] = {
		{ 0x0080, 0x0080, 0x0080, 0x0080, 0x0080, 0x0080, 0x0000, 0x7e3f,
		  0x0000, 0x0080, 0x0080, 0x0080, 0x0080, 0x0080, 0x0080, 0x0000 },
		{ 0x0000, 0x7ffe, 0x6006, 0x300c, 0x1818, 0x0c30, 0x0660, 0x03c0,
		  0x0660, 0x0c30, 0x1998, 0x33cc, 0x67e6, 0x7ffe, 0x0000, 0x0000 },
		{ 0x0000, 0x4000, 0x6000, 0x7000, 0x7800, 0x7c00, 0x7e00, 0x7f00,
		  0x7f80, 0x78c0, 0x7c00, 0x4600, 0x0600, 0x0300, 0x0300, 0x0180 },
		{ 0x1e00, 0x1200, 0x1200, 0x1200, 0x1200, 0x13ff, 0x1249, 0x1249,
		  0xf249, 0x9001, 0x9001, 0x9001, 0x8001, 0x8001, 0x8001, 0xffff },
	};
	static const uint8_t hot[8] = { 8, 7, 8, 7, 1, 1, 5, 0 };
	memset(cursorImages, 0, sizeof(cursorImages));
	for (int i = 0; i < 4; i++) memcpy(cursorImages[i], def[i], 32);
	memcpy(cursorHotspots, hot, 8);
}

void cursor_define_from_char(int idx, int chr) {
	if (idx < 0 || idx > 3) { vm_fatal("cursor image %d", idx); return; }
	/* charset 0 glyph, drawn with drawBits1 (8 rows) into a width x fontHeight surface */
	int oldId = CS.curId;
	charset_set_cur(0);
	int w = charset_char_width(chr), h = charset_font_height();
	if (w > 16) w = 16;
	if (h > 17) h = 17;
	uint16_t *ptr = cursorImages[idx];
	memset(ptr, 0, 17 * sizeof(uint16_t));
	if (CS.font && chr >= 0 && chr < CS.numChars) {
		const uint8_t *glyph = CS.font + chr * 8;
		/* drawBits1 reads ceil(w/8) bytes per row; Loom glyphs are <= 8 wide */
		for (int y = 0; y < h && y < 8; y++)
			for (int x = 0; x < w && x < 8; x++)
				if (glyph[y] & (0x80 >> x)) ptr[y] |= (uint16_t)(1 << (15 - x));
	}
	(void)oldId; /* ScummVM leaves charset 0 selected */
}

void cursor_set_hotspot(int idx, int x, int y) {
	if (idx < 0 || idx > 3) { vm_fatal("cursor hotspot %d", idx); return; }
	cursorHotspots[idx * 2] = (uint8_t)x;
	cursorHotspots[idx * 2 + 1] = (uint8_t)y;
}

static void setBuiltinCursor(int idx) { cursorColor = default_cursor_colors[idx & 3]; }

static void animateCursor(void) {
	if (G.cursorAnimate) {
		if (!(cursorAnimateIndex & 1)) setBuiltinCursor((cursorAnimateIndex >> 1) & 3);
		cursorAnimateIndex++;
	}
}

/* Common::RandomSource (xorshift, Marsaglia 13/21/11), so that a seed gives
 * the same numbers as ScummVM's --random-seed */
void rng_seed(uint32_t seed) { G.randSeed = seed ? seed : 1; }
unsigned rng_next(unsigned max) {
	uint32_t s = G.randSeed;
	s ^= s >> 13;
	s ^= s << 21;
	s ^= s >> 11;
	G.randSeed = s;
	return max == 0xFFFFFFFFu ? s * 0xDEADBF03u : (s * 0xDEADBF03u) % (max + 1);
}

/* ScummEngine::dissolveEffect draws a random permutation of the screen
 * blocks; the picture is the frontend's business, but the random numbers it
 * takes must be taken here too */
static void dissolveRandom(int width, int height) {
	int vw = SCREEN_W, vh = G.screenH - G.screenB;
	int w = vw / width + (vw % width ? 1 : 0), h = vh / height + (vh % height ? 1 : 0);
	for (int i = 1; i < w * h; i++) rng_next((unsigned)(i - 1));
}

static void effectRandom(int effect) {
	switch (effect) {
	case 128: dissolveRandom(8, 4); break; /* dissolveEffectSelector, DOS EGA */
	case 134: dissolveRandom(1, 1); break;
	case 135: dissolveRandom(1, G.screenH - G.screenB); break;
	default: break;
	}
}

/* ScummEngine::fadeIn / fadeOut, as far as the engine state goes */
void fadeIn(int effect) {
	effectRandom(effect);
	G.screenEffectFlag = 1;
}

void fadeOut(int effect) {
	G.camera.lastX = G.camera.curX;
	if (G.screenEffectFlag && effect != 0) effectRandom(effect);
	G.screenEffectFlag = 0;
}

/* save.c: the cursor images, hotspots and animation step are part of a save */
size_t cursor_state_size(void) { return sizeof(cursorImages) + sizeof(cursorHotspots) + 2 * sizeof(int); }
void cursor_state_get(uint8_t *out) {
	memcpy(out, cursorImages, sizeof(cursorImages));
	memcpy(out + sizeof(cursorImages), cursorHotspots, sizeof(cursorHotspots));
	memcpy(out + sizeof(cursorImages) + sizeof(cursorHotspots), &cursorAnimateIndex, sizeof(int));
	memcpy(out + sizeof(cursorImages) + sizeof(cursorHotspots) + sizeof(int), &cursorColor, sizeof(int));
}
void cursor_state_set(const uint8_t *in) {
	memcpy(cursorImages, in, sizeof(cursorImages));
	memcpy(cursorHotspots, in + sizeof(cursorImages), sizeof(cursorHotspots));
	memcpy(&cursorAnimateIndex, in + sizeof(cursorImages) + sizeof(cursorHotspots), sizeof(int));
	memcpy(&cursorColor, in + sizeof(cursorImages) + sizeof(cursorHotspots) + sizeof(int), sizeof(int));
}

int cursor_get(uint16_t rows[16], int *hotX, int *hotY, int *color) {
	int c = G.currentCursor & 3;
	memcpy(rows, cursorImages[c], 16 * sizeof(uint16_t));
	*hotX = cursorHotspots[c * 2];
	*hotY = cursorHotspots[c * 2 + 1];
	*color = cursorColor;
	return G.cursorState > 0;
}

static void resetScummVars(void) {
	VAR(VAR_SOUNDCARD) = sound_device(); /* 0 PC speaker, 3 AdLib */
	VAR(VAR_VIDEOMODE) = 13; /* EGA */
	VAR(39) = 80;            /* Loom DOS v3 */
	VAR(VAR_HEAPSPACE) = 1400;
	VAR(VAR_CHARINC) = 4;
	setTalkingActor(0);
	VAR(VAR_CURRENT_LIGHTS) = 1 | 2 | 8; /* LIGHTMODE_actor_use_base_palette | room_lights_on | actor_use_colors */
}

static void resetScumm(void) {
	initScreens(16, 144);
	for (int i = 0; i < 16; i++) G.roomPalette[i] = G.shadowPalette[i] = (uint8_t)i;
	charset_init(G.res.charset ? G.res.charset + 2 : NULL, (int)(G.res.charsetSize > 2 ? G.res.charsetSize - 2 : 0));
	G.shakeEnabled = 0;
	G.cursorAnimate = 1;
	resetCursors();
	cursorAnimateIndex = 0;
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
	for (int i = 0; i < 6; i++) {
		TextStyle *d = &G.string[i].def;
		d->xpos = 0;
		d->ypos = 0;
		d->right = SCREEN_W - 1;
		d->height = 0;
		d->color = 0xF;
		d->center = 0;
		d->charset = 0;
	}
}

int engine_init(const char *dataDir, char *err, int errLen) {
	memset(&G, 0, sizeof(G));
	if (res_load(&G.res, dataDir, err, (size_t)errLen) != 0) return -1;
	G.haveRes = 1;
	G.forcedMusicTimer = -1;
	rng_seed(1);
	G.numGlobalObjects = G.res.numGlobalObjects;
	if (G.numGlobalObjects > 1000) {
		snprintf(err, (size_t)errLen, "too many global objects (%d)", G.numGlobalObjects);
		return -1;
	}
	for (int i = 0; i < G.numGlobalObjects; i++) {
		G.objOwner[i] = G.res.objOwner[i];
		G.objState[i] = G.res.objState[i];
		G.classData[i] = G.res.objClass[i];
	}
	render_init();
	resetScumm();
	resetScummVars();
	restartRequested = quitRequested = 0;
	sound_init();
	return 0;
}

void engine_shutdown(void) {
	for (int i = 0; i < NUM_STRINGS; i++) free(G.strings[i]);
	for (int i = 0; i < NUM_NEWNAMES; i++) free(G.newNameData[i]);
	for (int i = 0; i < NUM_VERBS; i++) free(G.verbs[i].data);
	free(G.boxes);
	free(G.boxMatrix);
	if (G.haveRes) res_free(&G.res);
	memset(&G, 0, sizeof(G));
}

void engine_boot(void) {
	int args[NUM_SCRIPT_LOCAL];
	memset(args, 0, sizeof(args));
	args[0] = 0; /* bootParam */
	runScript(1, 0, 0, args);
}

/* ScummEngine::go: delta in jiffies (60 Hz); waitForTimer(delta * 4) quarter ticks at 240 Hz */
int engine_frame_delta(void) {
	int delta = VAR(VAR_TIMER_NEXT);
	if (delta < 1) delta = 1;
	return delta;
}

/* ScummEngine::processKeyboard, original-GUI path for v3 DOS. Keys arrive as
 * ScummVM "ascii" values: characters, 27 Esc, 8 Backspace, 13 Enter,
 * 315..323 F1..F9, 328/336/331/333 arrows. */
static void processKeyboard(int key) {
	int cutsceneExitKeyEnabled = VAR(VAR_CUTSCENEEXIT_KEY) != 0;
	if (VAR(VAR_PAUSE_KEY) && key == VAR(VAR_PAUSE_KEY)) {
		G.paused = 1; /* showOldStyleBannerAndPause(gsPause); the frontend waits for a key */
		return;
	}
	if (VAR(VAR_RESTART_KEY) && key == VAR(VAR_RESTART_KEY)) {
		G.restartQuery = 1; /* queryRestart: the frontend asks */
		return;
	}
	if (key == '.') {
		G.talkDelay = 0; /* talkstop key */
	} else if (cutsceneExitKeyEnabled && key == 27) {
		abortCutscene();
		G.mouseAndKeyboardStat = VAR(VAR_CUTSCENEEXIT_KEY);
	} else {
		G.mouseAndKeyboardStat = key;
	}
}

static void processInput(void) {
	int lastKeyHit = G.keyPressed;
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

/* Sound::updateMusicTimer (replay may force the reference value) */
static void updateMusicTimer(void) {
	VAR(VAR_MUSIC_TIMER) = G.forcedMusicTimer >= 0 ? G.forcedMusicTimer : sound_music_timer();
	if (G.musicTimerHook) G.musicTimerHook(VAR(VAR_MUSIC_TIMER));
}

/* ScummEngine::playActorSounds */
static void playActorSounds(void) {
	for (int i = 1; i < NUM_ACTORS; i++) {
		Actor *a = &G.actors[i];
		if (a->cost.soundCounter && isInCurrentRoom(a)) {
			G.currentScript = 0xFF;
			if (!G.fastMode) sound_start(a->sound[0]); /* ScummVM: fast mode would flood the queue */
			for (int j = 1; j < NUM_ACTORS; j++) G.actors[j].cost.soundCounter = 0;
			return;
		}
	}
}

void scummLoop(int delta) {
	sound_advance(delta); /* the output for this frame's time slice, rendered before the scripts run */
	VAR(VAR_TIMER) = delta;
	VAR(VAR_TIMER_TOTAL) += delta;
	VAR(VAR_TMR_1) += delta;
	VAR(VAR_TMR_2) += delta;
	VAR(VAR_TMR_3) += delta;
	if (delta > 15) delta = 15;
	decreaseScriptDelay(delta);
	G.talkDelay -= delta;
	if (G.talkDelay < 0) G.talkDelay = 0;

	displayDialog();
	processInput();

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
	runAllScripts();
	if (G.fatal) return;
	checkExecVerbs();
	checkAndRunSentenceScript();
	if (G.fatal) return;

	if (G.currentRoom != 0) {
		walkActors();
		moveCamera();
		updateObjectStates();
		render_handle_drawing();
		/* scummLoop_handleActors (flashlight: not used with the room lights on) */
		render_begin_actors();
		processActors();
		G.fullRedraw = 0;
		if (G.doEffect) {
			G.doEffect = 0;
			fadeIn(G.newEffect);
			/* clearClickedStatus */
			G.leftBtnPressed = G.rightBtnPressed = 0;
			G.keyPressed = 0;
			G.mouseAndKeyboardStat = 0;
		}
		handleMouseOver();
		playActorSounds();
	}
	sound_process(); /* scummLoop_handleSound */
	G.camera.lastX = G.camera.curX;
	G.camera.lastY = G.camera.curY;
	animateCursor();
	G.frame++;
}
