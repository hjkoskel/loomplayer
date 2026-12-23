/* loom64: the drawing decisions. Ported by hand from loomrt src/render.c to C89: when the room and
 * its objects are drawn again, the draw queue, the layers' clears and boxes, verb images, the
 * actors. loomrt paints into its own canvas and layers and tells its C64 mode; loom64 only tells
 * the platform (gfx.h), the same calls in the same order. GPLv2+. */
#include "engine.h"
#include "gfx.h"

static int lastCamX = -1;
static int canvasRoom = -1; /* the room the canvas (the platform's room picture) holds */
u8 render_deferN; /* (the draw queue's entries from earlier ticks: render_handle_drawing) */
u8 render_pend; /* (a redraw of the room's picture still to be made: render_handle_drawing) */
static int pendStrip; /* (its camera: G.screenStartStrip then) */

void render_begin_actors(void) { gfx_actors_begin(); }

void render_init(void) {
	canvasRoom = -1;
	render_begin_actors();
	gfx_reset();
}

void render_clear_text(void) { gfx_layer_clear(1, 0, 0, SCREEN_W - 1, SCREEN_H - 1); }

void render_clear_main_screen_layer(void) {
	int h = SCREEN_H;
	if (G.screenH > 0 && G.screenH <= SCREEN_H) h = G.screenH;
	gfx_layer_clear(0, 0, 0, SCREEN_W - 1, h - 1);
}

void render_clear_rect(int x1, int y1, int x2, int y2) { gfx_layer_clear(0, x1, y1, x2, y2); }

void render_fill_rows(int y0, int y1, u8 color) {
	if (y0 < 0) y0 = 0;
	if (y1 > SCREEN_H) y1 = SCREEN_H;
	if (y1 > y0) gfx_layer_box(0, y0, SCREEN_W - 1, y1 - 1, color);
}

void render_room_changed(void) { canvasRoom = -1; }

#if defined(CTIME) && defined(__CC65__) /* (a measurement: src/gfx/compose.c cte; rdN: redraws, objects
                                         * drawn in them, from the queue) */
void __fastcall__ ce(u8 i);
#define CE(i) ce(i);
u16 rdN[3];
#define CTN(i) rdN[i]++;
#else
#define CE(i)
#define CTN(i)
#endif

/* gfx_draw_object: an object with an image is drawn unless it reaches below the room */
static void draw_object(u8 idx) {
	const ObjectData *od = &G.objs[idx];
	int h = od->height & ~7;
	if (!od->obim || !od->width || !h) return;
	if (!od->objNr) return; /* (loomrt: nothing drawn, and its C64 mode finds no image) */
	if (od->y < 0 || od->y + h > G.roomHeight) return;
	gfx_room_object(od->objNr, od->x, od->y, od->width, h);
	CTN(1)
}

/* ScummEngine::drawRoomObject(s) for version <= 6 */
static void draw_room_objects(void) {
	u8 i, a, guard;
	const ObjectData *od, *p;
	for (i = NUM_LOCAL_OBJECTS - 1, od = &G.objs[NUM_LOCAL_OBJECTS - 1]; i > 0; i--, od--) { /* (stepped: no multiply) */
		if (od->objNr == 0 || !(od->state & 0xF)) continue;
		p = od;
		guard = 0;
		for (;;) {
			a = p->parentState;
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

/* The room's picture (the platform's: its cells and z-plane under the camera, the objects over them) is read
 * by the compose only, and a redraw makes all of it again. So a redraw is only noted (render_pend) and made
 * when a compose is to show it (gfx_compose), or in the next tick if that tick does not redraw (scummLoop,
 * before updateObjectStates: with the objects' states it had). When it does, as a pan does tick after tick,
 * the earlier one is under it and is never made (LOOM64PLAYABLE.md 8b).
 * The draw queue goes on top of the redraw, so it waits with it. It also waits alone, in a tick that will not
 * compose (gfx.h gfx_capSkip) and does not redraw: the next tick draws its entries before its own, or drops
 * them if it redraws (the whole window, and the room's objects again by their states: they would be under it).
 * The entries drawn or dropped are the queue's first render_deferN.
 * Not a full redraw (another room, the layers cleared). An object about to move is drawn first where it was
 * (o_drawObject), and a full queue first drawn as far as it waits (addObjectToDrawQue). */

/* the earlier ticks' entries out of the queue */
static void queue_drop(void) {
	u8 i = 0;
	while (render_deferN < G.drawObjectQueNr) G.drawObjectQue[i++] = G.drawObjectQue[render_deferN++];
	G.drawObjectQueNr = i;
	render_deferN = 0;
}

/* the redraw that waits, made; now 0: only if this tick does not redraw, and the queue waits on; 1: the
 * queue's entries that wait with it too */
void render_settle(u8 now) {
	u8 i;
	int strip;
	if (!now && (G.camera.curX != lastCamX || G.bgNeedsRedraw || G.fullRedraw)) return;
	if (render_pend) {
		render_pend = 0;
		strip = G.screenStartStrip;
		G.screenStartStrip = pendStrip;
		CE(0xFF)
		gfx_room_background();
		G.screenStartStrip = strip;
		CE(19)
		draw_room_objects();
		CE(20)
		CTN(0)
	}
	if (now && render_deferN) {
		for (i = 0; i < render_deferN; i++)
			if (G.drawObjectQue[i]) { draw_object(G.drawObjectQue[i]); CTN(2) }
		queue_drop();
	}
}

void render_handle_drawing(void) {
	u8 i;
	if (G.currentRoom == 0 || !G.ri.p) return;
	if (canvasRoom != G.roomResource) {
		canvasRoom = G.roomResource;
		G.fullRedraw = 1;
	}
	if (G.camera.curX != lastCamX || G.bgNeedsRedraw || G.fullRedraw) {
		if (render_deferN) queue_drop();
		G.bgNeedsRedraw = 0;
		lastCamX = G.camera.curX;
		pendStrip = G.screenStartStrip;
		render_pend = 1;
		if (!G.fullRedraw) goto wait;
		render_clear_main_screen_layer();
		render_settle(1);
	} else if (gfx_capSkip) {
	wait:
		render_deferN = G.drawObjectQueNr;
		return;
	}
	render_deferN = 0;
	/* processDrawQue */
	CE(0xFF)
	for (i = 0; i < G.drawObjectQueNr; i++)
		if (G.drawObjectQue[i]) { draw_object(G.drawObjectQue[i]); CTN(2) }
	CE(21)
	G.drawObjectQueNr = 0;
}

void render_draw_box(int x, int y, int x2, int y2, u8 color) {
	int t;
	if (x > x2) t = x, x = x2, x2 = t;
	if (y > y2) t = y, y = y2, y2 = t;
	gfx_layer_box(x, y, x2, y2, color & 0x0F);
}

/* the actors in the room, in drawing order (processActors): loomrt redraws every visible one each frame
 * (render_draw_actor: the main screen's height, then costume_draw) */
#ifdef __CC65__
#pragma codesize(push, 100) /* (as -O: its bank's functions fit with -Oi) */
#endif
void render_draw_actors(Actor **sorted, u8 n) {
	Actor *t;
	u8 k, masked = canvasRoom == G.roomResource;
	int h = G.screenH - G.screenB;
	for (k = 0; k < n; k++) {
		t = sorted[k];
		if (!t->costume) continue;
		if (t->visible && h > 0 && h <= SCREEN_H) costume_draw(t, G.screenStartStrip, h, masked);
		t->needRedraw = 0;
	}
}
#ifdef __CC65__
#pragma codesize(pop)
#endif
