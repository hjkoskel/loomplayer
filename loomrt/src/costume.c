/* loomrt - classic costumes.
 * Port of ScummVM engines/scumm/costume.cpp (ClassicCostumeLoader,
 * ClassicCostumeRenderer) and base-costume.cpp (drawCostume,
 * paintCelByleRLECommon unscaled path, byleRLEDecode, skipCelLines) for
 * GF_OLD_BUNDLE 16-color costumes (format 0x58). GPLv2+. */
#include "costume.h"

#include <string.h>

#include "render.h"
#include "vm_internal.h"

int costume_load(int id, Costume *c) {
	uint32_t size = 0;
	memset(c, 0, sizeof(*c));
	const uint8_t *res = res_get(&G.res, RT_COSTUME, id, &size);
	if (!res || size < 41) return -1;
	/* GF_OLD_BUNDLE: ptr = res - 2, so ptr[n] = res[n - 2]; then _baseptr = res */
	c->id = id;
	c->base = res;
	c->size = size;
	c->numAnim = res[4];
	c->format = res[5] & 0x7F;
	c->mirror = (res[5] & 0x80) != 0;
	c->palette = res + 6;
	if (c->format != 0x58 && c->format != 0x59) return -1;
	/* _numColors = 1 for old bundle: ptr += 8 + 1 */
	const uint8_t *ptr = res + 7;
	c->frameOffsets = ptr + 2;
	c->dataOffsets = ptr + 34;
	uint16_t ac = rd16(ptr);
	if (ac >= size) return -1;
	c->animCmds = c->base + ac;
	return 0;
}

static int in_cost(const Costume *c, const uint8_t *p, uint32_t n) {
	return p >= c->base && p + n <= c->base + c->size;
}

void resetActorCostume(Actor *a) {
	CostumeData *k = &a->cost;
	k->animCounter = 0;
	k->soundCounter = 0;
	k->soundPos = 0;
	k->stopped = 0;
	memset(k->curpos, 0xFF, sizeof(k->curpos));
	memset(k->start, 0xFF, sizeof(k->start));
	memset(k->end, 0xFF, sizeof(k->end));
	memset(k->frame, 0xFF, sizeof(k->frame));
}

void costumeDecodeData(Actor *a, int frame, unsigned usemask) {
	Costume c;
	if (costume_load(a->costume, &c) != 0) return;
	int anim = newDirToOldDir(a->facing) + frame * 4;
	if (anim > c.numAnim) return;
	if (!in_cost(&c, c.dataOffsets + anim * 2, 2)) return;
	const uint8_t *r = c.base + rd16(c.dataOffsets + anim * 2);
	if (r == c.base) return;
	if (!in_cost(&c, r, 2)) return;
	unsigned mask = rd16(r);
	r += 2;
	int i = 0;
	do {
		if (mask & 0x8000) {
			if (!in_cost(&c, r, 1)) return;
			unsigned j = *r++;
			if (j == 0xFF) j = 0xFFFF;
			if (usemask & 0x8000) {
				if (j == 0xFFFF) {
					a->cost.curpos[i] = 0xFFFF;
					a->cost.start[i] = 0;
					a->cost.frame[i] = (uint16_t)anim;
				} else {
					if (!in_cost(&c, r, 1) || !in_cost(&c, c.animCmds + j, 1)) return;
					uint8_t extra = *r++;
					uint8_t cmd = c.animCmds[j];
					if (cmd == 0x7A) {
						a->cost.stopped &= (uint16_t)~(1 << i);
					} else if (cmd == 0x79) {
						a->cost.stopped |= (uint16_t)(1 << i);
					} else {
						a->cost.curpos[i] = a->cost.start[i] = (uint16_t)j;
						a->cost.end[i] = (uint16_t)(j + (extra & 0x7F));
						if (extra & 0x80) a->cost.curpos[i] |= 0x8000;
						a->cost.frame[i] = (uint16_t)anim;
					}
				}
			} else {
				if (j != 0xFFFF) r++;
			}
		}
		i++;
		usemask <<= 1;
		mask <<= 1;
	} while (mask & 0xFFFF);
}

static int increaseAnim(const Costume *c, Actor *a, int slot) {
	if (a->cost.curpos[slot] == 0xFFFF) return 0;
	int highflag = a->cost.curpos[slot] & 0x8000;
	int i = a->cost.curpos[slot] & 0x7FFF;
	int end = a->cost.end[slot];
	if (!in_cost(c, c->animCmds + i, 1)) return 0;
	uint8_t code = c->animCmds[i] & 0x7F;
	if (c->animCmds[i] & 0x80) a->cost.soundCounter++; /* version <= 3 */
	for (int guard = 0; guard < 0x10000; guard++) {
		if (!highflag) {
			if (i++ >= end) i = a->cost.start[slot];
		} else {
			if (i != end) i++;
		}
		if (!in_cost(c, c->animCmds + i, 1)) return 0;
		uint8_t nc = c->animCmds[i];
		if (nc == 0x7C) {
			a->cost.animCounter++;
			if (a->cost.start[slot] != end) continue;
		} else if (nc == 0x78) {
			a->cost.soundCounter++;
			if (a->cost.start[slot] != end) continue;
		}
		a->cost.curpos[slot] = (uint16_t)(i | highflag);
		return (c->animCmds[i] & 0x7F) != code;
	}
	return 0;
}

int costume_increaseAnims(Actor *a) {
	Costume c;
	if (costume_load(a->costume, &c) != 0) return 0;
	int r = 0;
	for (int i = 0; i != 16; i++)
		if (a->cost.curpos[i] != 0xFFFF) r |= increaseAnim(&c, a, i);
	return r;
}

/* ---- renderer ---- */

typedef struct {
	const Costume *c;
	const CostumeTarget *t;
	const uint8_t *src;
	int width, height;
	int xMove, yMove;
	int actorX, actorY;
	int drawActorToRight;
	uint8_t palette[16];
	int zbuf;
	int drawTop, drawBottom;
	uint8_t usage[32];
	/* ByleRLEData */
	int x, y, skipWidth, scaleXStep, repLen, repColor;
	CelVisitor visit; /* costume_visit_cels: report the cel instead of painting it */
	void *visitData;
} Painter;

static int revBitMask(int x) { return 0x80 >> x; }

static int src_ok(Painter *p, uint32_t n) { return in_cost(p->c, p->src, n); }

static void skipCelLines(Painter *p, int num) {
	num *= p->height;
	for (;;) {
		if (!src_ok(p, 1)) { p->repLen = 0; return; }
		p->repLen = *p->src++;
		p->repColor = p->repLen >> 4;
		p->repLen &= 15;
		if (!p->repLen) {
			if (!src_ok(p, 1)) return;
			p->repLen = *p->src++;
		}
		if ((num -= p->repLen) <= 0) {
			p->repLen = 1 - num;
			return;
		}
	}
}

/* markRectAsDirty(kMainVirtScreen, left, right + 1, top, bottom, actor): usage bits */
static void markDirty(Painter *p, int left, int right, int top, int bottom) {
	right += 1;
	if (left > right || top > bottom) return;
	if (top > p->t->h || bottom < 0) return;
	int lp = left / 8 + p->t->xstartStrip;
	if (lp < 0) lp = 0;
	int rp = (right + p->t->xstartStrip * 8) / 8;
	if (rp >= 200) rp = 200;
	for (; lp <= rp; lp++)
		if (lp < 256) p->usage[lp >> 3] |= (uint8_t)(1 << (lp & 7));
}

static void byleRLEDecode(Painter *p) {
	const CostumeTarget *t = p->t;
	uint8_t len = (uint8_t)p->repLen; /* byte, as in ScummVM */
	int color = p->repColor;
	int y = p->y;
	unsigned height = (unsigned)p->height;
	const int bl = 0, bt = 0, br = t->w, bb = t->h;

	if (len) goto StartPos;
	for (;;) {
		if (!src_ok(p, 1)) return;
		len = *p->src++;
		color = len >> 4;
		len &= 15;
		if (!len) {
			if (!src_ok(p, 1)) return;
			len = *p->src++;
		}
		do {
			{
				int masked = (y < bt || y >= bb) || (p->x < bl || p->x >= br);
				if (!masked && t->mask && p->zbuf) {
					int strip = t->xstartStrip + p->x / 8;
					if (y < t->maskHeight && strip < t->maskStrips)
						masked = (t->mask[y * t->maskStrips + strip] & revBitMask(p->x & 7)) != 0;
				}
				if (color && !masked) t->pix[y * t->w + p->x] = p->palette[color];
			}
			y++;
			if (!--height) {
				if (!--p->skipWidth) return;
				height = (unsigned)p->height;
				y = p->y;
				p->x += p->scaleXStep;
				if (p->x < bl || p->x >= br) return;
			}
		StartPos:;
		} while (--len);
	}
}

static int paintCel(Painter *p, int xMoveCur, int yMoveCur) {
	const CostumeTarget *t = p->t;
	int drawFlag = 1;
	int linesToSkip;
	int bl = 0, bt = 0, br = t->w, bb = t->h;
	int rl, rr, rt, rb;

	p->x = p->actorX;
	p->y = p->actorY;
	if (!p->drawActorToRight) xMoveCur = -xMoveCur;
	p->x += xMoveCur;
	p->y += yMoveCur;
	if (p->drawActorToRight) {
		rl = p->x;
		rr = p->x + p->width;
	} else {
		rl = p->x - p->width;
		rr = p->x;
	}
	rt = p->y;
	rb = rt + p->height;
	p->skipWidth = p->width;
	p->scaleXStep = p->drawActorToRight ? 1 : -1;
	markDirty(p, rl, rr, rt, rb);

	if (rt >= bb || rb <= bt) return 0;
	if (rl >= br || rr <= bl) return 0;

	p->repLen = 0;
	if (p->drawActorToRight) {
		linesToSkip = bl - p->x;
		if (linesToSkip > 0) {
			p->skipWidth -= linesToSkip;
			skipCelLines(p, linesToSkip);
			p->x = bl;
		} else {
			linesToSkip = rr - br;
			if (linesToSkip <= 0)
				drawFlag = 2;
			else
				p->skipWidth -= linesToSkip;
		}
	} else {
		linesToSkip = rr - br;
		if (linesToSkip > 0) {
			p->skipWidth -= linesToSkip;
			skipCelLines(p, linesToSkip);
			p->x = br - 1;
		} else {
			linesToSkip = (bl - 1) - rl;
			if (linesToSkip <= 0)
				drawFlag = 2;
			else
				p->skipWidth -= linesToSkip;
		}
	}
	if (p->skipWidth <= 0) return 0;
	if (rt < bt) rt = bt;
	if (rt > bb) rt = bb;
	if (rb > bb) rb = bb;
	if (p->drawTop > rt) p->drawTop = rt;
	if (p->drawBottom < rb) p->drawBottom = rb;
	if (p->height + rt >= 256) return 2;
	if (p->height <= 0) return drawFlag;
	byleRLEDecode(p);
	return drawFlag;
}

void (*cel_use_hook)(int costume, unsigned celOffset);

static int drawLimb(Painter *p, const Actor *a, int limb) {
	const Costume *c = p->c;
	if (a->cost.curpos[limb] == 0xFFFF || (a->cost.stopped & (1 << limb))) return 0;
	int i = a->cost.curpos[limb] & 0x7FFF;
	if (!in_cost(c, c->frameOffsets + limb * 2, 2) || !in_cost(c, c->animCmds + i, 1)) return 0;
	const uint8_t *frameptr = c->base + rd16(c->frameOffsets + limb * 2);
	int code = c->animCmds[i] & 0x7F;
	if (code == 0x7B) return 0;
	if (!in_cost(c, frameptr + code * 2, 2)) return 0;
	p->src = c->base + rd16(frameptr + code * 2);
	if (!src_ok(p, 12)) return 0;
	if (cel_use_hook) cel_use_hook(c->id, (unsigned)(p->src - c->base));
	/* CostumeInfo: width, height, relX, relY, moveX, moveY */
	p->width = rd16(p->src);
	p->height = rd16(p->src + 2);
	int xmoveCur = p->xMove + (int16_t)rd16(p->src + 4);
	int ymoveCur = p->yMove + (int16_t)rd16(p->src + 6);
	p->xMove += (int16_t)rd16(p->src + 8);
	p->yMove -= (int16_t)rd16(p->src + 10);
	if (p->visit) {
		/* paintCel's placement: drawing to the right, column c is at x + c; mirrored at x - c */
		CelPlacement cp;
		cp.costume = c->id;
		cp.celOffset = (uint32_t)(p->src - c->base);
		cp.dir = p->drawActorToRight ? 1 : -1;
		cp.x0 = p->actorX + (p->drawActorToRight ? xmoveCur : -xmoveCur);
		cp.y0 = p->actorY + ymoveCur;
		cp.width = p->width;
		cp.height = p->height;
		cp.palette = p->palette;
		cp.zbuf = p->zbuf;
		p->visit(&cp, p->visitData);
		return 0;
	}
	p->src += 12;
	return paintCel(p, xmoveCur, ymoveCur);
}

/* drawCostume's setup: palette, facing, z-buffer, start offsets */
static void painter_setup(Painter *pp, const Costume *c, Actor *a, int xstartStrip) {
	Painter p;
	memset(&p, 0, sizeof(p));
	p.c = c;
	p.actorX = a->x - xstartStrip * 8;
	p.actorY = a->y - a->elevation;
	/* setPalette, GF_OLD_BUNDLE */
	if (VAR(VAR_CURRENT_LIGHTS) & 8) { /* LIGHTMODE_actor_use_colors */
		for (int i = 0; i < 16; i++) p.palette[i] = a->palette[i];
	} else {
		for (int i = 0; i < 16; i++) p.palette[i] = 8;
		p.palette[12] = 0;
	}
	p.palette[c->palette[0] & 15] = p.palette[0];
	/* setFacing */
	p.drawActorToRight = newDirToOldDir(a->facing) != 0 || c->mirror;
	/* zbuf: forceClip, NeverClip class, else the walkbox mask (clamped to _numZBuffer - 1 = 1) */
	if (a->forceClip)
		p.zbuf = a->forceClip;
	else if (getClass(a->number, kObjectClassNeverClip))
		p.zbuf = 0;
	else {
		p.zbuf = getMaskFromBox(a->walkbox);
		if (p.zbuf > 1) p.zbuf = 1;
	}
	p.drawTop = 0x7fffffff;
	p.drawBottom = 0;
	/* GF_OLD_BUNDLE */
	p.xMove = -72;
	p.yMove = -100;
	*pp = p;
}

void costume_visit_cels(Actor *a, int xstartStrip, CelVisitor fn, void *ud) {
	Costume c;
	if (!a->costume || costume_load(a->costume, &c) != 0) return;
	Painter p;
	painter_setup(&p, &c, a, xstartStrip);
	p.visit = fn;
	p.visitData = ud;
	for (int i = 0; i < 16; i++) drawLimb(&p, a, i);
}

int costume_draw_actor(Actor *a, const CostumeTarget *t) {
	Costume c;
	if (!a->costume || costume_load(a->costume, &c) != 0) return 0;
	Painter p;
	painter_setup(&p, &c, a, t->xstartStrip);
	p.t = t;
	int result = 0;
	for (int i = 0; i < 16; i++) result |= drawLimb(&p, a, i);
	a->top = p.drawTop;
	a->bottom = p.drawBottom;
	memcpy(a->usage, p.usage, sizeof(a->usage));
	return result;
}
