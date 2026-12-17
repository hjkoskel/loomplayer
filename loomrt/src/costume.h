/* loomrt - classic (v3, GF_OLD_BUNDLE, 16-color) costumes. GPLv2+. */
#ifndef LOOMRT_COSTUME_H
#define LOOMRT_COSTUME_H

#include <stdint.h>

#include "engine.h"

typedef struct {
	int id;
	const uint8_t *base; /* _baseptr: the costume chunk */
	uint32_t size;
	int numAnim, format, mirror;
	const uint8_t *palette, *frameOffsets, *dataOffsets, *animCmds;
} Costume;

/* ClassicCostumeLoader::loadCostume. Returns 0 on success. */
int costume_load(int id, Costume *c);
/* ClassicCostumeLoader::costumeDecodeData */
void costumeDecodeData(Actor *a, int frame, unsigned usemask);
/* ClassicCostumeLoader::increaseAnims: 1 if any limb changed its cel */
int costume_increaseAnims(Actor *a);

/* Draw target: the main virtual screen (w x h, 8-bit, LAYER_TRANSPARENT = empty)
 * plus the room z-plane as RoomCanvas lays it out. */
typedef struct {
	uint8_t *pix;
	int w, h;
	const uint8_t *mask;  /* canvas mask, NULL = no masking */
	int maskStrips;       /* canvas strips per row */
	int xstartStrip;      /* first visible canvas strip */
	int maskHeight;
} CostumeTarget;

/* BaseCostumeRenderer::drawCostume for one actor. Returns the OR of the limb
 * draw flags; sets a->top/bottom and a->stripsDrawn. */
int costume_draw_actor(Actor *a, const CostumeTarget *t);

/* Where costume_draw_actor would paint each limb's cel, without painting or changing the actor
 * (the C64 mode draws its own converted cels there). Column c of the cel is at screen x
 * x0 + c * dir, row r at y0 + r (main virtual screen coordinates, x relative to xstartStrip). */
typedef struct {
	int costume;
	uint32_t celOffset;      /* of the cel header in the costume resource */
	int x0, dir, y0, width, height;
	const uint8_t *palette;  /* colour slot -> colour, as painted */
	int zbuf;                /* masked by the room z-plane */
} CelPlacement;
typedef void (*CelVisitor)(const CelPlacement *cp, void *ud);
void costume_visit_cels(Actor *a, int xstartStrip, CelVisitor fn, void *ud);

#endif
