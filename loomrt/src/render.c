/* loomrt - frame composition.
 * The room lives in a full-width canvas (background + objects, rebuilt the
 * way ScummEngine::redrawBGAreas / drawRoomObjects / processDrawQue decide).
 * Text and direct screen drawing go to 320x200 layers. Actors: Phase 3. GPLv2+. */
#include "render.h"

#include <string.h>

#include "c64.h"
#include "charset.h"

#include "costume.h"
#include "engine.h"
#include "gfx.h"

static RoomCanvas canvas;
static int canvasRoom = -1;
static uint8_t textLayer[SCREEN_W * SCREEN_H];
static uint8_t screenLayer[SCREEN_W * SCREEN_H];
static int lastCamX = -1;
static uint8_t actorLayer[SCREEN_W * SCREEN_H]; /* main virtual screen coordinates */

uint8_t *render_text_layer(void) { return textLayer; }
uint8_t *render_screen_layer(void) { return screenLayer; }

void render_init(void) {
	memset(textLayer, LAYER_TRANSPARENT, sizeof(textLayer));
	memset(screenLayer, LAYER_TRANSPARENT, sizeof(screenLayer));
	canvas_free(&canvas);
	canvasRoom = -1;
	render_begin_actors();
	if (c64_active()) c64_reset();
}

void render_clear_text(void) {
	memset(textLayer, LAYER_TRANSPARENT, sizeof(textLayer));
	if (c64_active()) c64_layer_clear(1, 0, 0, SCREEN_W - 1, SCREEN_H - 1);
}

void render_clear_main_screen_layer(void) {
	int h = G.screenH > 0 && G.screenH <= SCREEN_H ? G.screenH : SCREEN_H;
	memset(screenLayer, LAYER_TRANSPARENT, (size_t)SCREEN_W * h);
	if (c64_active()) c64_layer_clear(0, 0, 0, SCREEN_W - 1, h - 1);
}

void render_clear_rect(int x1, int y1, int x2, int y2) {
	if (c64_active()) c64_layer_clear(0, x1, y1, x2, y2);
	for (int y = y1; y <= y2; y++) {
		if (y < 0 || y >= SCREEN_H) continue;
		for (int x = x1; x <= x2; x++)
			if (x >= 0 && x < SCREEN_W) screenLayer[y * SCREEN_W + x] = LAYER_TRANSPARENT;
	}
}

void render_fill_rows(int y0, int y1, int color) {
	if (y0 < 0) y0 = 0;
	if (y1 > SCREEN_H) y1 = SCREEN_H;
	if (y1 > y0) memset(screenLayer + y0 * SCREEN_W, color, (size_t)(y1 - y0) * SCREEN_W);
	if (y1 > y0 && c64_active()) c64_layer_box(0, y0, SCREEN_W - 1, y1 - 1, color);
}

void render_room_changed(void) { canvasRoom = -1; }

static void draw_object(int idx) {
	ObjectData *od = &G.objs[idx];
	LocalObject lo;
	memset(&lo, 0, sizeof(lo));
	lo.objNr = od->objNr;
	lo.state = od->state;
	lo.x = od->x;
	lo.y = od->y;
	lo.width = od->width;
	lo.height = od->height & ~7;
	lo.obim = od->obim;
	lo.obcd = od->obcd;
	lo.hasImage = od->hasImage;
	if (lo.obim && lo.width && lo.height && gfx_draw_object(&canvas, &G.ri, &lo, G.roomPalette) == 0 && c64_active())
		c64_room_object(&canvas, G.roomResource, lo.objNr, lo.x, lo.y, lo.width, lo.height);
}

/* ScummEngine::drawRoomObject(s) for version <= 6 */
static void draw_room_objects(void) {
	for (int i = NUM_LOCAL_OBJECTS - 1; i > 0; i--) {
		ObjectData *od = &G.objs[i];
		if (od->objNr <= 0 || !(od->state & 0xF)) continue;
		const ObjectData *p = od;
		int guard = 0;
		for (;;) {
			int a = p->parentState;
			if (!p->parent) {
				draw_object(i);
				break;
			}
			if (p->parent >= NUM_LOCAL_OBJECTS || ++guard > NUM_LOCAL_OBJECTS) break;
			p = &G.objs[p->parent];
			if ((p->state & 0xF) != a) break;
		}
	}
}

void render_handle_drawing(void) {
	if (G.currentRoom == 0 || !G.ri.p) return;
	if (canvasRoom != G.roomResource) {
		canvas_free(&canvas);
		if (canvas_init(&canvas, G.roomWidth, G.roomHeight) != 0) return;
		canvasRoom = G.roomResource;
		G.fullRedraw = 1;
	}
	if (G.camera.curX != lastCamX || G.bgNeedsRedraw || G.fullRedraw) {
		if (G.fullRedraw) render_clear_main_screen_layer();
		gfx_draw_room_background(&canvas, &G.ri, G.roomPalette);
		if (c64_active()) c64_room_background(&canvas, G.roomResource);
		draw_room_objects();
		G.bgNeedsRedraw = 0;
	}
	lastCamX = G.camera.curX;
	/* processDrawQue */
	for (int i = 0; i < G.drawObjectQueNr; i++)
		if (G.drawObjectQue[i]) draw_object(G.drawObjectQue[i]);
	G.drawObjectQueNr = 0;
}

void render_draw_box(int x, int y, int x2, int y2, int color) {
	if (x > x2) { int t = x; x = x2; x2 = t; }
	if (y > y2) { int t = y; y = y2; y2 = t; }
	for (int yy = y; yy <= y2; yy++) {
		if (yy < 0 || yy >= SCREEN_H) continue;
		for (int xx = x; xx <= x2; xx++)
			if (xx >= 0 && xx < SCREEN_W) screenLayer[yy * SCREEN_W + xx] = (uint8_t)(color & 0x0F);
	}
	if (c64_active()) c64_layer_box(x, y, x2, y2, color & 0x0F);
}

void render_draw_verb_image(int x, int y, const uint8_t *img, int size, int widthStrips, int height) {
	/* verb images are object images (SMAP + z-plane) drawn into the verb area */
	RoomCanvas tmp;
	if (widthStrips <= 0 || height <= 0 || canvas_init(&tmp, widthStrips * 8, height) != 0) return;
	uint8_t pal[16];
	for (int i = 0; i < 16; i++) pal[i] = (uint8_t)i;
	gfx_draw_smap(&tmp, img, (uint32_t)size, 0, 0, height, 0, widthStrips, pal);
	for (int yy = 0; yy < height; yy++)
		for (int xx = 0; xx < widthStrips * 8; xx++) {
			int sx = x + xx, sy = y + yy;
			if (sx >= 0 && sx < SCREEN_W && sy >= 0 && sy < SCREEN_H) screenLayer[sy * SCREEN_W + sx] = tmp.pix[yy * tmp.width + xx];
		}
	if (c64_active()) c64_verb_image(x, y, img, size, widthStrips, height, &tmp);
	canvas_free(&tmp);
}

void render_begin_actors(void) {
	memset(actorLayer, LAYER_TRANSPARENT, sizeof(actorLayer));
	if (c64_active()) c64_actors_begin();
}

void render_draw_actor(void *actor) {
	Actor *a = actor;
	CostumeTarget t;
	t.pix = actorLayer;
	t.w = SCREEN_W;
	t.h = G.screenH - G.screenB;
	if (t.h <= 0 || t.h > SCREEN_H) return;
	int ok = canvas.pix && canvasRoom == G.roomResource;
	t.mask = ok ? canvas.mask : NULL;
	t.maskStrips = ok ? canvas.numStrips : 0;
	t.maskHeight = ok ? canvas.height : 0;
	t.xstartStrip = G.screenStartStrip;
	costume_draw_actor(a, &t);
	if (c64_active()) c64_actor(a, ok ? &canvas : NULL, G.screenStartStrip, t.h);
}

const uint8_t *display_rgb(uint8_t idx) {
	return kEgaPalette[G.shadowPalette[idx & 15] & 15];
}

void render_compose(uint8_t *out) {
	memset(out, 0, SCREEN_W * SCREEN_H);
	int mainTop = G.screenB, mainH = G.screenH - G.screenB;
	if (G.currentRoom != 0 && canvas.pix && canvasRoom == G.roomResource) {
		int xstart = G.screenStartStrip * 8;
		for (int y = 0; y < mainH && y < canvas.height; y++) {
			int sy = y + mainTop;
			if (sy < 0 || sy >= SCREEN_H) continue;
			for (int x = 0; x < SCREEN_W; x++) {
				int rx = x + xstart;
				if (rx >= 0 && rx < canvas.width) out[sy * SCREEN_W + x] = canvas.pix[y * canvas.width + rx];
			}
		}
	}
	if (G.currentRoom != 0) {
		for (int y = 0; y < mainH; y++) {
			int sy = y + mainTop;
			if (sy < 0 || sy >= SCREEN_H) continue;
			for (int x = 0; x < SCREEN_W; x++) {
				uint8_t c = actorLayer[y * SCREEN_W + x];
				if (c != LAYER_TRANSPARENT) out[sy * SCREEN_W + x] = c;
			}
		}
	}
	for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
		if (screenLayer[i] != LAYER_TRANSPARENT) out[i] = screenLayer[i];
		if (textLayer[i] != LAYER_TRANSPARENT) out[i] = textLayer[i];
	}
}

/* showOldStyleBannerAndPause (v3, non-FM-Towns): banner virtscreen rows 80..91,
 * black, a line in `color` at its top and bottom, the message centred in
 * charset 0. Drawn over a composed frame; the engine state is not touched.
 * `cut` drops that many characters from the end (queryRestart's yes key). */
void render_banner(uint8_t *out, const uint8_t *msg, int color, int cut) {
	const int top = 80, h = 12;
	memset(out + top * SCREEN_W, 0, (size_t)SCREEN_W * h);
	memset(out + top * SCREEN_W, color, SCREEN_W);
	memset(out + (top + h - 1) * SCREEN_W, color, SCREEN_W);
	if (!msg) return;
	int len = (int)strlen((const char *)msg) - cut;
	if (len <= 0) return;
	int oldId = CS.curId;
	charset_set_cur(0);
	int w = 0;
	for (int i = 0; i < len; i++) w += charset_char_width(msg[i]);
	int x = SCREEN_W / 2 - w / 2, y = top + 2;
	for (int i = 0; i < len; i++) {
		int c = msg[i], cw = charset_char_width(c);
		if (CS.font && c < CS.numChars)
			for (int r = 0; r < 8 && r < CS.fontHeight; r++)
				for (int b = 0; b < cw && b < 8; b++)
					if (CS.font[c * 8 + r] & (0x80 >> b) && x + b >= 0 && x + b < SCREEN_W)
						out[(y + r) * SCREEN_W + x + b] = (uint8_t)color;
		x += cw;
	}
	charset_set_cur(oldId);
}
