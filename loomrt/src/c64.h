/* loomrt - C64 mode: the game shown as a Commodore 64 would show it. Presentation only: the
 * engine runs exactly as in EGA mode, this module draws its own frame from a converted pack
 * (tools/c64export + tools/c64conv) within the VIC-II's limits:
 *   - one multicolour bitmap, 160x200: each 4x8 cell shows the background colour ($D021) and up to
 *     3 colours of its own (screen RAM nibbles and colour RAM); the background colour may change
 *     between the text band, the room and the verb area (raster split)
 *   - actors and the cursor are hardware sprites: 24x21 hires or 12x21 multicolour (2 colours shared
 *     by all sprites + 1 own), 8 sprites, reused down the screen (multiplexed) when a sprite's
 *     previous use has ended; z-plane and text masking are done in software on the sprite data;
 *     when more than 8 would be needed on a line, the ones left out are painted into the bitmap
 *   - text is drawn into the bitmap with the C64 font (tools/c64conv/font-c64.txt), each line laid out
 *     with that font's widths and centred where the game put it (attribute clash where it meets colour)
 * GPLv2+. */
#ifndef LOOMRT_C64_H
#define LOOMRT_C64_H

#include <stdint.h>
#include <stdio.h>

#include "engine.h"
#include "gfx.h"

/* load a pack (tools/c64conv) and switch the C64 mode on; 0 on success */
int c64_load(const char *path, char *err, int errLen);
int c64_active(void);
void c64_reset(void); /* render_init: layers cleared, room forgotten */

/* the room canvas, as render.c builds it (after it drew into its own 320-wide canvas) */
void c64_room_background(const RoomCanvas *c, int room);
void c64_room_object(const RoomCanvas *c, int room, int objNr, int x, int y, int w, int h);

/* the screen and text layers, mirrored (inclusive game-pixel rectangles) */
void c64_layer_clear(int text, int x1, int y1, int x2, int y2);
void c64_layer_box(int x1, int y1, int x2, int y2, int color);
void c64_layer_glyph(int text, int chr, int x, int y, int drawTop, int color, int shadowType);
void c64_verb_image(int x, int y, const uint8_t *img, int size, int widthStrips, int height, const RoomCanvas *drawn);

/* actors, each frame in drawing order (later ones in front) */
void c64_actors_begin(void);
void c64_actor(Actor *a, const RoomCanvas *mask, int xstartStrip, int mainHeight);

/* the frame: 320x200 RGB (multicolour pixels doubled), cursor included; optional v3 banner */
void c64_compose(uint8_t *rgb, const uint8_t *banner, int bannerColor, int bannerCut);
/* one line for a debug display */
const char *c64_stats(void);
/* the last composed frame as VIC-II state and display program, for loom64 (its viewer shows it):
 *   "LOOMVIC2", u8 text-area background, mc1, mc2, nSprites, nEntries, 3 x 0, 1000 cells (c64pack.h),
 *   nSprites x 64 bytes of sprite data, nEntries x 8 bytes of the raster interrupt's program in order:
 *   u8 line, kind (0 sprite, 2 background, 3 end of frame), hw, X lo, X hi | multicolour << 1,
 *   Y, colour (kind 2: the background), sprite data index */
int c64_vic_dump(const char *path);
int c64_vic_write(FILE *f); /* the same, into an open file */

/* The per-scene colour rule, a variant for loom64 (LOOM64PORT.md 13.4), where cels must be stored
 * already reduced to sprite colours. The usual rule chooses the 2 shared sprite colours every frame
 * from the actors on screen, and each sprite's own colour from its visible pixels. The variant:
 *   - the 2 shared colours are fixed per room, from a table (c64_scene_collect + c64_scene_write);
 *   - each cel is reduced on its own to the shared pair + its most common other colour, before the
 *     actor is composed (so a reduced cel can be stored per room and palette);
 *   - a sprite's own colour is the most common non-shared colour of all its pixels (text over the
 *     actor not counted).
 * With the variant on, every frame is also built with the usual rule and compared, and the cels
 * shown are counted and sized both ways (c64_stats). */
int c64_scene_rule(const char *table, char *err, int errLen); /* 0 on success */
void c64_scene_collect(void); /* count each room's actor colours under the usual rule */
int c64_scene_write(const char *table); /* room mc1 mc2 lines, from what was collected */

#endif
