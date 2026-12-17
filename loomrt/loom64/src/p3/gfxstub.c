/* loom64 phase 3 test build: the engine's picture calls (src/engine/gfx.h), doing nothing. The phase 4
 * build composes the picture (src/gfx/compose.c). GPLv2+. */
#include "../engine/gfx.h"

void gfx_reset(void) {}
void gfx_room_background(void) {}
void gfx_room_object(u16 objNr, int x, int y, int w, int h) { (void)objNr, (void)x, (void)y, (void)w, (void)h; }
void gfx_layer_clear(u8 text, int x1, int y1, int x2, int y2) { (void)text, (void)x1, (void)y1, (void)x2, (void)y2; }
void gfx_layer_box(int x1, int y1, int x2, int y2, u8 color) { (void)x1, (void)y1, (void)x2, (void)y2, (void)color; }
void gfx_glyph(u8 text, u8 chr, int x, int y, int drawTop, u8 color, u8 shadowType) {
	(void)text, (void)chr, (void)x, (void)y, (void)drawTop, (void)color, (void)shadowType;
}
void gfx_verb_image(int x, int y, u8 room, u16 objNr, u8 widthStrips, int height) {
	(void)x, (void)y, (void)room, (void)objNr, (void)widthStrips, (void)height;
}
u8 gfx_capSkip; /* (0: the actors drawn every tick, as before) */
u8 gfx_pace, gfx_every = 2;
void gfx_actors_begin(void) {}
void gfx_actors_done(void) {}
void gfx_actor_draw(void) {}
u8 gfx_compose(void) { return 0; }
