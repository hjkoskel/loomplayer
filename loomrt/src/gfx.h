/* loomrt - EGA background/object/mask decoding (pure C, no raylib).
 * Derived from ScummVM engines/scumm/gfx.cpp and object.cpp (GPLv2+). */
#ifndef LOOMRT_GFX_H
#define LOOMRT_GFX_H

#include <stdint.h>

#include "res.h"

#define SCREEN_W 320
#define SCREEN_H 200
#define ROOM_MAX_W 2048

extern const uint8_t kEgaPalette[16][3];
extern int gfx_stat_copyleft_col0, gfx_stat_overrun;

/* An 8-bit indexed room-sized canvas plus its 1-bpp z-plane mask.
 * mask layout: mask[y * numStrips + strip], bit 7 = leftmost pixel of the strip. */
typedef struct {
	int width, height, numStrips;
	uint8_t *pix;     /* width * height */
	uint8_t *mask;    /* numStrips * height */
} RoomCanvas;

int canvas_init(RoomCanvas *c, int width, int height);
void canvas_free(RoomCanvas *c);

/* Decode `numstrip` strips of an EGA SMAP (16-color, small header) starting at
 * strip `stripnr` of the image, into canvas columns starting at strip `x`,
 * rows y .. y+height. Also decodes the image's z-plane into the canvas mask
 * (Gdi::drawBitmap + drawStripEGA + decodeMask, GF_OLD_BUNDLE|GF_16COLOR).
 * `avail` = bytes readable from smap. Returns 0 on success, -1 on bad data. */
int gfx_draw_smap(RoomCanvas *c, const uint8_t *smap, uint32_t avail, int x, int y, int height,
                  int stripnr, int numstrip, const uint8_t roomPalette[16]);

/* Room background (IM00) over the whole canvas. */
int gfx_draw_room_background(RoomCanvas *c, const RoomInfo *ri, const uint8_t roomPalette[16]);

/* Local object table entry as the engine keeps it (ObjectData subset). */
typedef struct {
	int objNr;
	int state;
	int x, y, width, height;   /* pixels; height already &~7 */
	int parent, parentState;   /* parent = 1-based local index, 0 = none */
	uint16_t obim, obcd;       /* offsets in the room */
	int hasImage;              /* image strip table matches width (hotspots share the next object's OBIM) */
} LocalObject;

/* Fill objs[1..n] from the room (index 0 unused, like ScummVM _objs). States
 * come from `globalState` (indexed by object number). Returns n. */
int gfx_room_objects(const RoomInfo *ri, const uint8_t *globalState, int numGlobal, LocalObject *objs, int maxObjs);

/* Draw object i (drawObject) into the canvas. */
int gfx_draw_object(RoomCanvas *c, const RoomInfo *ri, const LocalObject *o, const uint8_t roomPalette[16]);

/* ScummEngine::drawRoomObjects (v3): reverse local order, state and parent rules.
 * If forceAll, every object with an image is drawn regardless of state. Returns count drawn. */
int gfx_draw_room_objects(RoomCanvas *c, const RoomInfo *ri, LocalObject *objs, int n,
                          const uint8_t roomPalette[16], int forceAll);

#endif
