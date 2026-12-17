/* roomview - interactive raylib viewer for Loom rooms (Phase 1). GPLv2+.
 *
 * Usage: roomview <datadir> [room] [--shot out.png] [--objects 0|1|2] [--mask] [--boxes] [--scroll X]
 *
 * Keys:
 *   Left/Right, PgUp/PgDn   previous / next room
 *   A/D, mouse wheel, drag  scroll the 320-pixel viewport across wide rooms
 *   O   objects: off -> engine rules (initial states) -> all objects with images
 *   M   z-plane mask overlay        B   object boxes + ids
 *   F   fit whole room width        +/- zoom
 *   S   save current view to build/shots/ (local only: derived from your game data)
 *   click an object box to print its details
 */
#include "../src/gfx.h"
#include "../src/res.h"

#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
	LoomRes res;
	int room;
	RoomInfo ri;
	RoomCanvas canvas;
	LocalObject objs[ROOM_MAX_OBJ + 1];
	int numObjs;
	int objMode;      /* 0 off, 1 engine rules, 2 all */
	int showMask, showBoxes, fit;
	int scrollX;
	int zoom;
	int selected;
	Texture2D tex;
	int texW, texH;
	Color *rgba;
	char status[256];
} Viewer;

static const char *kObjModeNames[] = { "objects off", "objects: engine rules (initial state)", "objects: all with images" };

static int next_room(const Viewer *v, int from, int dir) {
	for (int k = 1; k <= v->res.num[RT_ROOM]; k++) {
		int r = (from + dir * k + v->res.num[RT_ROOM] * 4) % v->res.num[RT_ROOM];
		if (res_get(&v->res, RT_ROOM, r, NULL)) return r;
	}
	return from;
}

static void rebuild(Viewer *v) {
	uint8_t pal[16];
	for (int i = 0; i < 16; i++) pal[i] = (uint8_t)i;
	canvas_free(&v->canvas);
	if (room_parse(&v->res, v->room, &v->ri) != 0 || canvas_init(&v->canvas, v->ri.width, v->ri.height) != 0) {
		snprintf(v->status, sizeof(v->status), "room %d: cannot parse", v->room);
		return;
	}
	int bgErr = gfx_draw_room_background(&v->canvas, &v->ri, pal);
	v->numObjs = gfx_room_objects(&v->ri, v->res.objState, v->res.numGlobalObjects, v->objs, ROOM_MAX_OBJ + 1);
	int drawn = 0;
	if (v->objMode == 1) drawn = gfx_draw_room_objects(&v->canvas, &v->ri, v->objs, v->numObjs, pal, 0);
	if (v->objMode == 2) {
		for (int i = v->numObjs; i > 0; i--)
			if (v->objs[i].hasImage && gfx_draw_object(&v->canvas, &v->ri, &v->objs[i], pal) == 0) drawn++;
	}
	snprintf(v->status, sizeof(v->status), "room %d  %dx%d  objects %d (%d drawn)  %s%s%s", v->room, v->ri.width,
	         v->ri.height, v->numObjs, drawn, kObjModeNames[v->objMode], v->showMask ? "  [mask]" : "",
	         bgErr ? "  BACKGROUND DECODE ERROR" : "");

	/* upload as RGBA texture */
	free(v->rgba);
	v->rgba = malloc(sizeof(Color) * (size_t)v->canvas.width * v->canvas.height);
	for (int y = 0; y < v->canvas.height; y++)
		for (int x = 0; x < v->canvas.width; x++) {
			const uint8_t *rgb = kEgaPalette[v->canvas.pix[y * v->canvas.width + x] & 15];
			Color c = { rgb[0], rgb[1], rgb[2], 255 };
			if (v->showMask && (v->canvas.mask[y * v->canvas.numStrips + x / 8] & (0x80 >> (x & 7)))) {
				c.r = (unsigned char)(c.r / 3 + 170);
				c.g = (unsigned char)(c.g / 3);
				c.b = (unsigned char)(c.b / 3 + 85);
			}
			v->rgba[y * v->canvas.width + x] = c;
		}
	if (v->tex.id && (v->texW != v->canvas.width || v->texH != v->canvas.height)) {
		UnloadTexture(v->tex);
		v->tex.id = 0;
	}
	if (!v->tex.id) {
		Image img = { v->rgba, v->canvas.width, v->canvas.height, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };
		v->tex = LoadTextureFromImage(img);
		SetTextureFilter(v->tex, TEXTURE_FILTER_POINT);
		v->texW = v->canvas.width;
		v->texH = v->canvas.height;
	} else {
		UpdateTexture(v->tex, v->rgba);
	}
	int maxScroll = v->canvas.width - SCREEN_W;
	if (v->scrollX > maxScroll) v->scrollX = maxScroll;
	if (v->scrollX < 0) v->scrollX = 0;
}

static void print_object(const Viewer *v, int i) {
	const LocalObject *o = &v->objs[i];
	ObjCode oc;
	obj_parse(v->ri.p + o->obcd, &oc);
	printf("room %d local #%d: object %d \"%s\" at (%d,%d) %dx%d state %d parent %d/%d walk (%d,%d) dir %d %s, %d verb entries\n",
	       v->room, i, o->objNr, oc.name, o->x, o->y, o->width, o->height, o->state, o->parent, o->parentState,
	       oc.walkX, oc.walkY, oc.actorDir, o->hasImage ? "image" : "no image (hotspot)", oc.numVerbs);
	fflush(stdout);
}

int main(int argc, char **argv) {
	if (argc < 2) {
		fprintf(stderr, "usage: %s <datadir> [room] [--shot out.png] [--objects 0|1|2] [--mask] [--boxes] [--scroll X]\n", argv[0]);
		return 2;
	}
	static Viewer v;
	char err[256];
	if (res_load(&v.res, argv[1], err, sizeof(err)) != 0) {
		fprintf(stderr, "load: %s\n", err);
		return 1;
	}
	const char *shot = NULL;
	v.room = 1;
	v.zoom = 3;
	for (int i = 2; i < argc; i++) {
		if (!strcmp(argv[i], "--shot") && i + 1 < argc) shot = argv[++i];
		else if (!strcmp(argv[i], "--objects") && i + 1 < argc) v.objMode = atoi(argv[++i]) % 3;
		else if (!strcmp(argv[i], "--mask")) v.showMask = 1;
		else if (!strcmp(argv[i], "--boxes")) v.showBoxes = 1;
		else if (!strcmp(argv[i], "--fit")) v.fit = 1;
		else if (!strcmp(argv[i], "--scroll") && i + 1 < argc) v.scrollX = atoi(argv[++i]);
		else v.room = atoi(argv[i]);
	}
	if (!res_get(&v.res, RT_ROOM, v.room, NULL)) v.room = next_room(&v, v.room, 1);
	v.selected = -1;

	const int barH = 40;
	SetTraceLogLevel(LOG_WARNING);
	SetConfigFlags(FLAG_WINDOW_RESIZABLE | (shot ? FLAG_WINDOW_HIDDEN : 0));
	InitWindow(SCREEN_W * v.zoom, 144 * v.zoom + barH, "loomrt roomview");
	SetTargetFPS(60);
	rebuild(&v);

	int dragging = 0;
	float dragStartX = 0;
	int dragStartScroll = 0;
	int frames = 0;

	while (!WindowShouldClose()) {
		int dirty = 0;
		if (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_PAGE_DOWN)) { v.room = next_room(&v, v.room, 1); v.scrollX = 0; v.selected = -1; dirty = 1; }
		if (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_PAGE_UP)) { v.room = next_room(&v, v.room, -1); v.scrollX = 0; v.selected = -1; dirty = 1; }
		if (IsKeyPressed(KEY_O)) { v.objMode = (v.objMode + 1) % 3; dirty = 1; }
		if (IsKeyPressed(KEY_M)) { v.showMask = !v.showMask; dirty = 1; }
		if (IsKeyPressed(KEY_B)) v.showBoxes = !v.showBoxes;
		if (IsKeyPressed(KEY_F)) v.fit = !v.fit;
		if (IsKeyPressed(KEY_EQUAL) || IsKeyPressed(KEY_KP_ADD)) { if (v.zoom < 6) v.zoom++; SetWindowSize(SCREEN_W * v.zoom, 144 * v.zoom + barH); }
		if (IsKeyPressed(KEY_MINUS) || IsKeyPressed(KEY_KP_SUBTRACT)) { if (v.zoom > 1) v.zoom--; SetWindowSize(SCREEN_W * v.zoom, 144 * v.zoom + barH); }
		if (dirty) rebuild(&v);

		int viewW = v.fit ? v.canvas.width : SCREEN_W;
		float scale = (float)GetScreenWidth() / (float)viewW;
		float scaleY = (float)(GetScreenHeight() - barH) / (float)v.canvas.height;
		if (scaleY < scale) scale = scaleY;
		int maxScroll = v.canvas.width - SCREEN_W;
		if (maxScroll < 0) maxScroll = 0;
		if (!v.fit) {
			if (IsKeyDown(KEY_D)) v.scrollX += 4;
			if (IsKeyDown(KEY_A)) v.scrollX -= 4;
			v.scrollX -= (int)(GetMouseWheelMove() * 24);
			if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) { dragging = 1; dragStartX = GetMouseX(); dragStartScroll = v.scrollX; }
			if (IsMouseButtonReleased(MOUSE_BUTTON_RIGHT)) dragging = 0;
			if (dragging) v.scrollX = dragStartScroll - (int)((GetMouseX() - dragStartX) / scale);
			if (v.scrollX < 0) v.scrollX = 0;
			if (v.scrollX > maxScroll) v.scrollX = maxScroll;
		}
		int sx = v.fit ? 0 : v.scrollX;

		/* mouse in room coordinates */
		int mx = (int)(GetMouseX() / scale) + sx;
		int my = (int)(GetMouseY() / scale);
		if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
			/* engine findObject order: highest local index first */
			for (int i = v.numObjs; i > 0; i--) {
				const LocalObject *o = &v.objs[i];
				if (mx >= o->x && mx < o->x + o->width && my >= o->y && my < o->y + o->height) {
					v.selected = i;
					print_object(&v, i);
					break;
				}
			}
		}
		if (IsKeyPressed(KEY_S)) {
			char path[256];
			MakeDirectory("build/shots");
			snprintf(path, sizeof(path), "build/shots/room_%03d.png", v.room);
			TakeScreenshot(path);
		}

		BeginDrawing();
		ClearBackground((Color){ 20, 20, 28, 255 });
		Rectangle src = { (float)sx, 0, (float)viewW, (float)v.canvas.height };
		Rectangle dst = { 0, 0, viewW * scale, v.canvas.height * scale };
		DrawTexturePro(v.tex, src, dst, (Vector2){ 0, 0 }, 0, WHITE);
		if (v.showBoxes || v.selected > 0) {
			for (int i = 1; i <= v.numObjs; i++) {
				const LocalObject *o = &v.objs[i];
				if (!v.showBoxes && i != v.selected) continue;
				Rectangle r = { (o->x - sx) * scale, o->y * scale, o->width * scale, o->height * scale };
				Color col = i == v.selected ? YELLOW : (o->hasImage ? (Color){ 0, 255, 255, 200 } : (Color){ 255, 120, 0, 200 });
				DrawRectangleLinesEx(r, 1, col);
				DrawText(TextFormat("%d", o->objNr), (int)r.x + 2, (int)r.y + 2, 10, col);
			}
		}
		DrawRectangle(0, GetScreenHeight() - barH, GetScreenWidth(), barH, (Color){ 0, 0, 0, 255 });
		DrawText(v.status, 6, GetScreenHeight() - barH + 4, 10, RAYWHITE);
		DrawText(TextFormat("x %d  y %d   scroll %d/%d   [</>] room [O]bjects [M]ask [B]oxes [F]it [S]ave", mx, my, sx,
		                    maxScroll, 0), 6, GetScreenHeight() - barH + 22, 10, GRAY);
		EndDrawing();

		if (shot && ++frames >= 2) {
			TakeScreenshot(shot);   /* raylib writes relative to the working directory */
			break;
		}
	}
	UnloadTexture(v.tex);
	CloseWindow();
	canvas_free(&v.canvas);
	free(v.rgba);
	res_free(&v.res);
	return 0;
}
