/* loom64: what the engine's drawing (render.c, charset.c) asks of the picture: loomrt's C64 mode
 * hooks (src/c64.h) in the engine's terms. src/gfx/compose.c implements them and composes the frame
 * the VIC-II shows. Coordinates are game pixels, rectangles inclusive. GPLv2+. */
#ifndef LOOM64_GFX_H
#define LOOM64_GFX_H

#include "engine.h"

/* render_init: layers cleared, the room forgotten */
void gfx_reset(void);
/* the room's background was drawn again (G.roomResource, the camera at G.screenStartStrip) */
void gfx_room_background(void);
/* an object's image was drawn over it (its game rectangle; the image is the room's own) */
void gfx_room_object(u16 objNr, int x, int y, int w, int h);

/* the screen (text = 0) and text (text = 1) layers */
void gfx_layer_clear(u8 text, int x1, int y1, int x2, int y2);
void gfx_layer_box(int x1, int y1, int x2, int y2, u8 color);
void gfx_glyph(u8 text, u8 chr, int x, int y, int drawTop, u8 color, u8 shadowType);
/* an object's picture as a verb (setVerbObject's room and object), at x (a multiple of 8), y */
void gfx_verb_image(int x, int y, u8 room, u16 objNr, u8 widthStrips, int height);

/* the actors, each tick in drawing order (later ones in front): gfx_actors_begin, then each one's cels
 * at once (gfx_actor, then gfx_actor_draw), then gfx_actors_done. palette: colour slot -> EGA colour;
 * masked: the room's z-plane is there to clip against. A cel: its record (the costume's tables offset), drawn with column
 * c at x0 + c (dir 1) or x0 - c (dir -1) from row y0 (main screen lines); zbuf: clipped by the z-plane */
typedef struct {
	u16 record;
	int x0, y0;
} GfxCel;
/* an actor: costume's n cels, each with dir and zbuf, the main screen's xstartStrip and mainHeight */
typedef struct {
	u8 palette[16];
	int xstartStrip, mainHeight;
	u8 masked, costume, zbuf, n;
	s8 dir;
	GfxCel cel[NUM_LIMBS];
} GfxActor;
extern GfxActor gfx_actor; /* (costume.c's: the engine fills it, then calls gfx_actor_draw) */
void gfx_actors_begin(void);
void gfx_actor_draw(void);
/* after the tick's gfx_actor_draw calls: the platform may keep them until here (the C64 does: the
 * costume's walk and its own work are in different overlay banks). gfx_actor is the platform's here. */
void gfx_actors_done(void);
/* set by gfx_actors_begin: this tick will not compose (not its turn, or gfx_motion skips it:
 * src/gfx/compose.c motion_skip). Then processActors does not draw the actors: only
 * the compose reads the drawing, and the engine's own part of it (costume_draw: top, bottom, the strips)
 * only getActorFromPos (the opcode actorFromPos), which none of Loom's 983 scripts uses
 * (LOOM64PLAYABLE.md step 8). */
extern u8 gfx_capSkip;
/* the compose's pace: every gfx_every-th tick (2: loomrt's C64 mode alike, src/c64.c, the test builds; 3: the
 * game, src/gfx/compose.c GFX_EVERY); gfx_pace counts the ticks (G.frame modulo gfx_every, without its 16-bit
 * wrap: loop_end steps both, engine_init clears both). A tick composes when it ends with gfx_pace 1. Only the
 * picture reads them: the game's logic never. (A variable: the engine's objects are the same in both builds.)
 * GFX_PACE_SKIP: set at 0 for a compose skipped, it counts on as 0 does, but no tick ends with 1. */
extern u8 gfx_pace, gfx_every;
#define GFX_PACE_SKIP 0x80
/* the player clicked or pressed a key: called before scummLoop, this tick composes, whatever the pace and
 * gfx_motion's skips (src/gfx/compose.c), and the pace counts on from it. 341 of the Practice playthrough's 358
 * clicks that show anything show it in their own tick (LOOM64PLAYABLE.md 8b). The game only: the test builds
 * compose when loomrt does. */
extern u8 gfx_motionSkipped;
#define GFX_NOW() (gfx_pace = 0, gfx_motionSkipped = 0xFF)

/* the frame: the VIC-II state for the platform to show (gfx/compose.h) */
u8 gfx_compose(void); /* 1: composed; 0: the display stays (not this tick, or nothing changed) */

#endif
