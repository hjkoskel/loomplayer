/* loomplay - loomrt raylib frontend.
 *
 *   loomplay [DATA_DIR] [--scale N] [--savedir DIR] [--seed N] [--sound adlib|speaker] [--c64 [PACK.c64pak]]
 *            [--sid [FILE.sid]]
 *
 * Runs the engine at the original pace: one scummLoop(delta) every delta/60 s.
 * Mouse = cursor, left/right button = clicks, keys go to the scripts.
 * Sound: AdLib (emulated OPL2, the default) or the PC speaker (--sound speaker), at 44.1 kHz;
 * Shift+S toggles it.
 * F5 opens the game's own save/load screen; saves go to --savedir, else
 * $LOOMRT_SAVEDIR, else the user data dir (e.g. ~/.local/share/loomrt).
 * --c64: the Commodore 64 look (src/c64.h) from a converted pack (default build/c64/loom.c64pak);
 * F9 switches between it and EGA. --sid: the sounds as a C64 plays them (src/sidplay.h), from the .sid
 * `make sid` builds (default build/sid/loom.sid); F10 switches between the SID and AdLib.
 * F11 toggles a small debug line. GPLv2+. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <string.h>

#include "raylib.h"

#include "engine.h"
#include "render.h"
#include "save.h"
#include "c64.h"
#include "sound.h"

/* Keys as ScummVM hands them to processKeyboard: ascii, Ctrl+letter = 1..26,
 * F1..F9 = 315..323, arrows (original GUI) = 328/336/331/333. */
static int read_key(void) {
	int key = 0, c;
	while ((c = GetCharPressed()) != 0)
		if (c > 0 && c < 256) key = c;
	int ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
	if (ctrl)
		for (int k = KEY_A; k <= KEY_Z; k++)
			if (IsKeyPressed(k)) key = (k - KEY_A + 'a') & 0x1F;
	static const struct { int rl, code; } special[] = {
		{ KEY_ESCAPE, 27 }, { KEY_ENTER, 13 }, { KEY_KP_ENTER, 13 }, { KEY_BACKSPACE, 8 }, { KEY_TAB, 9 },
		{ KEY_F1, 315 }, { KEY_F2, 316 }, { KEY_F3, 317 }, { KEY_F4, 318 }, { KEY_F5, 319 },
		{ KEY_F6, 320 }, { KEY_F7, 321 }, { KEY_F8, 322 }, { KEY_F9, 323 },
		{ KEY_UP, 328 }, { KEY_DOWN, 336 }, { KEY_LEFT, 331 }, { KEY_RIGHT, 333 }, { KEY_DELETE, 339 },
	};
	for (size_t i = 0; i < sizeof(special) / sizeof(special[0]); i++)
		if (IsKeyPressed(special[i].rl)) key = special[i].code;
	return key;
}

/* ---- audio: the engine renders samples as each frame starts (sound.c); the
 * device callback plays them. An underrun holds the last sample (the speaker
 * filter output), which is silent. ---- */
static volatile int muted;
static void audio_callback(void *buffer, unsigned int frames) {
	static int16_t last;
	int16_t *out = buffer;
	int got = sound_read(out, (int)frames);
	if (got > 0) last = out[got - 1];
	for (unsigned i = (unsigned)got; i < frames; i++) out[i] = last;
	if (muted) memset(out, 0, frames * sizeof(int16_t));
}

static void draw_cursor(uint8_t *rgba) {
	uint16_t rows[16];
	int hx, hy, color;
	if (!cursor_get(rows, &hx, &hy, &color)) return;
	const uint8_t *c = display_rgb((uint8_t)color);
	for (int y = 0; y < 16; y++)
		for (int x = 0; x < 16; x++) {
			if (!(rows[y] & (1 << (15 - x)))) continue;
			int px = G.mouseX - hx + x, py = G.mouseY - hy + y;
			if (px < 0 || px >= SCREEN_W || py < 0 || py >= SCREEN_H) continue;
			uint8_t *d = &rgba[(py * SCREEN_W + px) * 4];
			d[0] = c[0];
			d[1] = c[1];
			d[2] = c[2];
		}
}

int main(int argc, char **argv) {
	const char *data = "originalLoom";
	long seed = -1;
	int scale = 3;
	const char *c64pack = NULL;
	sound_set_device(SOUND_ADLIB); /* the default here; --sound speaker for the PC speaker */
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--scale") && i + 1 < argc) scale = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--savedir") && i + 1 < argc) save_set_dir(argv[++i]);
		else if (!strcmp(argv[i], "--seed") && i + 1 < argc) seed = atol(argv[++i]);
		else if (!strcmp(argv[i], "--sound") && i + 1 < argc) {
			const char *d = argv[++i];
			if (!strcmp(d, "adlib")) sound_set_device(SOUND_ADLIB);
			else if (!strcmp(d, "speaker")) sound_set_device(SOUND_SPEAKER);
			else { fprintf(stderr, "--sound: adlib or speaker\n"); return 1; }
		}
		else if (!strcmp(argv[i], "--sid")) { /* optional .sid path */
			const char *f = (i + 1 < argc && strncmp(argv[i + 1], "--", 2) && strstr(argv[i + 1], ".sid")) ? argv[++i] : "build/sid/loom.sid";
			char e[256];
			if (sound_set_sid(f, e, sizeof(e)) != 0) {
				fprintf(stderr, "loomplay: %s\n", e);
				return 1;
			}
		}
		else if (!strcmp(argv[i], "--c64")) /* optional pack path */
			c64pack = (i + 1 < argc && strncmp(argv[i + 1], "--", 2) && strstr(argv[i + 1], ".c64pak")) ? argv[++i] : "build/c64/loom.c64pak";
		else data = argv[i];
	}
	if (scale < 1) scale = 1;

	char err[256];
	if (engine_init(data, err, sizeof(err)) != 0) {
		fprintf(stderr, "loomplay: %s\n", err);
		return 1;
	}
	if (c64pack && c64_load(c64pack, err, sizeof(err)) != 0) {
		fprintf(stderr, "loomplay: %s\n", err);
		return 1;
	}
	int showC64 = c64pack != NULL;
	rng_seed(seed >= 0 ? (uint32_t)seed : (uint32_t)time(NULL)); /* the drafts' notes differ per game */

	SetTraceLogLevel(LOG_WARNING);
	InitWindow(SCREEN_W * scale, SCREEN_H * scale, "loomrt");
	SetExitKey(KEY_NULL);
	SetTargetFPS(60);
	HideCursor();

	static uint8_t idx[SCREEN_W * SCREEN_H];
	static uint8_t rgba[SCREEN_W * SCREEN_H * 4];
	Image img = { rgba, SCREEN_W, SCREEN_H, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
	Texture2D tex = LoadTextureFromImage(img);
	SetTextureFilter(tex, TEXTURE_FILTER_POINT);

	InitAudioDevice();
	SetAudioStreamBufferSizeDefault(1024);
	AudioStream audio = LoadAudioStream(SOUND_RATE, 16, 1);
	SetAudioStreamCallback(audio, audio_callback);
	PlayAudioStream(audio);
	double bannerUntil = 0; /* "Sounds On/Off" banner, the game waits meanwhile */

	engine_boot();
	double acc = 0.0;
	int debug = 0;
	while (!WindowShouldClose() && !G.fatal && !engine_quit_requested()) {
		acc += GetFrameTime();
		Vector2 m = GetMousePosition();
		G.mouseX = (int)m.x / scale;
		G.mouseY = (int)m.y / scale;
		if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) G.leftBtnPressed = 1;
		if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) G.rightBtnPressed = 1;
		int key = read_key();
		if (IsKeyPressed(KEY_F11)) debug = !debug;
		if (IsKeyPressed(KEY_F9) && c64_active()) showC64 = !showC64; /* EGA <-> C64 */
		if (IsKeyPressed(KEY_F10) && sound_sid_active()) sound_sid_output(!sound_sid_output_on()); /* SID <-> AdLib */
		int shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
		if (key == 'S' && shift && G.currentRoom != 70) {
			/* v3 original GUI: Shift+S toggles the speaker, shown for 90 jiffies */
			muted = !muted;
			bannerUntil = GetTime() + 1.5;
			key = 0;
		}
		if (bannerUntil > 0 && (GetTime() >= bannerUntil || key)) {
			bannerUntil = 0;
			key = 0;
			acc = 0;
		}
		if (G.paused || G.restartQuery) {
			/* banner shown below; any key resumes, Y confirms the restart */
			if (key) {
				/* the yes key is the last character of string 5 ("...(Y or N)Y") */
				const uint8_t *q = G.strings[5];
				int yes = q && q[0] ? q[strlen((const char *)q) - 1] : 'Y';
				if (G.restartQuery && (key == tolower(yes) || key == toupper(yes))) engine_request_restart();
				G.paused = G.restartQuery = 0;
				acc = 0;
			}
			key = 0;
			G.leftBtnPressed = G.rightBtnPressed = 0;
		} else if (key) {
			G.keyPressed = key;
		}
		if (engine_restart_requested()) {
			uint32_t keepSeed = G.randSeed; /* ScummVM keeps its random source over a restart */
			PauseAudioStream(audio);
			engine_shutdown();
			if (engine_init(data, err, sizeof(err)) != 0) {
				fprintf(stderr, "loomplay: restart: %s\n", err);
				break;
			}
			rng_seed(keepSeed);
			engine_boot();
			acc = 0;
			ResumeAudioStream(audio);
		}

		int delta = engine_frame_delta();
		double step = delta / 60.0;
		if (acc > 0.5) acc = step; /* do not try to catch up after a stall */
		if (acc >= step && !G.paused && !G.restartQuery && bannerUntil == 0) {
			acc -= step;
			scummLoop(delta);
			/* the audio clock and the frame clock drift apart slowly: keep the
			 * latency below a quarter second */
			if (sound_buffered() > SOUND_RATE / 4) sound_discard();
		}

		const uint8_t *bannerMsg = NULL;
		int bannerColor = 12, bannerCut = 0;
		if (G.paused) bannerMsg = G.strings[4];
		else if (G.restartQuery) bannerMsg = G.strings[5], bannerCut = 1;
		else if (bannerUntil > 0) bannerMsg = (const uint8_t *)(muted ? "Sounds Off" : "Sounds On"), bannerColor = 9;
		if (showC64) {
			static uint8_t rgb[SCREEN_W * SCREEN_H * 3];
			c64_compose(rgb, bannerMsg, bannerColor, bannerCut); /* the cursor is a sprite there */
			for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
				memcpy(&rgba[i * 4], &rgb[i * 3], 3);
				rgba[i * 4 + 3] = 255;
			}
		} else {
			render_compose(idx);
			if (bannerMsg) render_banner(idx, bannerMsg, bannerColor, bannerCut);
			for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
				const uint8_t *c = display_rgb(idx[i]);
				rgba[i * 4 + 0] = c[0];
				rgba[i * 4 + 1] = c[1];
				rgba[i * 4 + 2] = c[2];
				rgba[i * 4 + 3] = 255;
			}
			draw_cursor(rgba);
		}
		UpdateTexture(tex, rgba);

		BeginDrawing();
		ClearBackground(BLACK);
		DrawTextureEx(tex, (Vector2){ 0, 0 }, 0.0f, (float)scale, WHITE);
		if (debug)
			DrawText(TextFormat("room %d  frame %d  cam %d  mouse %d,%d%s%s", G.currentRoom, G.frame, G.camera.curX, G.mouseX,
			                    G.mouseY, showC64 ? "  " : "", showC64 ? c64_stats() : ""),
			         4, 4, 10 * scale / 2, YELLOW);
		EndDrawing();
	}
	if (G.fatal) fprintf(stderr, "loomplay: %s\n", G.fatalMsg);
	UnloadAudioStream(audio);
	CloseAudioDevice();
	UnloadTexture(tex);
	CloseWindow();
	engine_shutdown();
	return G.fatal ? 1 : 0;
}
