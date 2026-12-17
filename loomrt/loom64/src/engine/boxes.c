/* loom64: walk boxes (geometry and flags). Ported by hand from loomrt src/boxes.c (ScummVM
 * engines/scumm/boxes.cpp, version 3: 18-byte boxes) to C89. loomrt computes in 32-bit ints: the
 * products here are longs. (createBoxMatrix is not used by Loom's scripts: not ported.) GPLv2+. */
#include "engine.h"
#include "fatal.h"

#define SIZEOF_BOX_V3 18

u8 getNumBoxes(void) {
	return G.boxesSize ? G.boxes[0] : 0;
}

/* the box getBoxBaseAddr would read, or INVALID_BOX */
static u8 box_index(u8 box) {
	if (!G.boxesSize || box == INVALID_BOX) return INVALID_BOX;
	if (G.boxes[0] == box) box--; /* version <= 4 quirk */
	if (box >= G.boxes[0]) { vm_fatal(F_BOX); return INVALID_BOX; }
	return box;
}

/* (the flags byte, p[17], is G.boxFlags: the rest is the room resource's) */
static const u8 *getBoxBaseAddr(u8 box) {
	box = box_index(box);
	return box == INVALID_BOX ? 0 : G.boxes + box * SIZEOF_BOX_V3 + 1;
}

u8 getBoxFlags(u8 box) {
	box = box_index(box);
	return box == INVALID_BOX ? 0 : G.boxFlags[box];
}

void setBoxFlags(u8 box, u8 val) {
	box = box_index(box);
	if (box != INVALID_BOX) G.boxFlags[box] = val;
}

void getBoxCoordinates(u8 box, BoxCoords *b) {
	const u8 *p = getBoxBaseAddr(box);
	if (!p) {
		b->ul.x = b->ul.y = b->ur.x = b->ur.y = b->lr.x = b->lr.y = b->ll.x = b->ll.y = 0;
		return;
	}
	b->ul.x = RDS16(p + 0);
	b->ul.y = RDS16(p + 2);
	b->ur.x = RDS16(p + 4);
	b->ur.y = RDS16(p + 6);
	b->lr.x = RDS16(p + 8);
	b->lr.y = RDS16(p + 10);
	b->ll.x = RDS16(p + 12);
	b->ll.y = RDS16(p + 14);
}

u8 compareSlope(const Point16 *p1, const Point16 *p2, const Point16 *p3) {
	return (long)(p2->y - p1->y) * (p3->x - p1->x) <= (long)(p3->y - p1->y) * (p2->x - p1->x);
}

u8 checkXYInBoxBounds(u8 boxnum, int x, int y) {
	BoxCoords box;
	Point16 p;
	if (boxnum == INVALID_BOX) return 0;
	getBoxCoordinates(boxnum, &box);
	p.x = x;
	p.y = y;
	if (x < box.ul.x && x < box.ur.x && x < box.lr.x && x < box.ll.x) return 0;
	if (x > box.ul.x && x > box.ur.x && x > box.lr.x && x > box.ll.x) return 0;
	if (y < box.ul.y && y < box.ur.y && y < box.lr.y && y < box.ll.y) return 0;
	if (y > box.ul.y && y > box.ur.y && y > box.lr.y && y > box.ll.y) return 0;
	if (!compareSlope(&box.ul, &box.ur, &p)) return 0;
	if (!compareSlope(&box.ur, &box.lr, &p)) return 0;
	if (!compareSlope(&box.lr, &box.ll, &p)) return 0;
	if (!compareSlope(&box.ll, &box.ul, &p)) return 0;
	return 1;
}

static int iabs(int v) { return v < 0 ? -v : v; }

#ifdef __CC65__
/* closestPtOnLine's products and quotients on the C64, as C's (long, truncated towards zero): a 16 x 16
 * bit signed product (the factors' magnitudes in ptr1, ptr2; the product in ptr3/ptr4; its sign in
 * regsave) and a 32 / 16 bit signed quotient (the dividend's magnitude in ptr3/ptr4, the divisor's in
 * ptr1, the 17-bit remainder in tmp1-tmp3, the count in regsave+1). (optimize off: the arguments on the
 * C stack, the last at 0.) */
#pragma optimize(push, off)
static long __fastcall__ bx_mul(int a, int b) {
	(void)a, (void)b;
	__asm__("ldy #3");
	__asm__("lda (c_sp),y");
	__asm__("sta ptr1+1");
	__asm__("ldy #1");
	__asm__("eor (c_sp),y");
	__asm__("sta regsave");
	__asm__("lda (c_sp),y");
	__asm__("sta ptr2+1");
	__asm__("dey");
	__asm__("lda (c_sp),y");
	__asm__("sta ptr2");
	__asm__("ldy #2");
	__asm__("lda (c_sp),y");
	__asm__("sta ptr1");
	__asm__("bit ptr1+1");
	__asm__("bpl %g", bm_apos);
	__asm__("sec");
	__asm__("lda #0");
	__asm__("sbc ptr1");
	__asm__("sta ptr1");
	__asm__("lda #0");
	__asm__("sbc ptr1+1");
	__asm__("sta ptr1+1");
bm_apos:
	__asm__("bit ptr2+1");
	__asm__("bpl %g", bm_bpos);
	__asm__("sec");
	__asm__("lda #0");
	__asm__("sbc ptr2");
	__asm__("sta ptr2");
	__asm__("lda #0");
	__asm__("sbc ptr2+1");
	__asm__("sta ptr2+1");
bm_bpos:
	__asm__("lda #0");
	__asm__("sta ptr4");
	__asm__("sta ptr4+1");
	__asm__("ldy #16");
bm_bit:
	__asm__("lsr ptr2+1");
	__asm__("ror ptr2");
	__asm__("bcc %g", bm_shift);
	__asm__("clc");
	__asm__("lda ptr4");
	__asm__("adc ptr1");
	__asm__("sta ptr4");
	__asm__("lda ptr4+1");
	__asm__("adc ptr1+1");
	__asm__("sta ptr4+1");
bm_shift:
	__asm__("ror ptr4+1");
	__asm__("ror ptr4");
	__asm__("ror ptr3+1");
	__asm__("ror ptr3");
	__asm__("dey");
	__asm__("bne %g", bm_bit);
	__asm__("bit regsave");
	__asm__("bpl %g", bm_ret);
	__asm__("sec");
	__asm__("lda #0");
	__asm__("sbc ptr3");
	__asm__("sta ptr3");
	__asm__("lda #0");
	__asm__("sbc ptr3+1");
	__asm__("sta ptr3+1");
	__asm__("lda #0");
	__asm__("sbc ptr4");
	__asm__("sta ptr4");
	__asm__("lda #0");
	__asm__("sbc ptr4+1");
	__asm__("sta ptr4+1");
bm_ret:
	__asm__("lda ptr4");
	__asm__("sta sreg");
	__asm__("lda ptr4+1");
	__asm__("sta sreg+1");
	__asm__("lda ptr3");
	__asm__("ldx ptr3+1");
	return __EAX__;
}

/* (n at 2-5, d at 0-1; d not 0: closestPtOnLine divides by lxdiff and lydiff only when neither is) */
static long __fastcall__ bx_div(long n, int d) {
	(void)n, (void)d;
	__asm__("ldy #5");
	__asm__("lda (c_sp),y");
	__asm__("ldy #1");
	__asm__("eor (c_sp),y");
	__asm__("sta regsave");
	__asm__("lda (c_sp),y");
	__asm__("sta ptr1+1");
	__asm__("dey");
	__asm__("lda (c_sp),y");
	__asm__("sta ptr1");
	__asm__("bit ptr1+1");
	__asm__("bpl %g", bd_dpos);
	__asm__("sec");
	__asm__("lda #0");
	__asm__("sbc ptr1");
	__asm__("sta ptr1");
	__asm__("lda #0");
	__asm__("sbc ptr1+1");
	__asm__("sta ptr1+1");
bd_dpos:
	__asm__("ldy #2");
	__asm__("lda (c_sp),y");
	__asm__("sta ptr3");
	__asm__("iny");
	__asm__("lda (c_sp),y");
	__asm__("sta ptr3+1");
	__asm__("iny");
	__asm__("lda (c_sp),y");
	__asm__("sta ptr4");
	__asm__("iny");
	__asm__("lda (c_sp),y");
	__asm__("sta ptr4+1");
	__asm__("bpl %g", bd_npos);
	__asm__("sec");
	__asm__("lda #0");
	__asm__("sbc ptr3");
	__asm__("sta ptr3");
	__asm__("lda #0");
	__asm__("sbc ptr3+1");
	__asm__("sta ptr3+1");
	__asm__("lda #0");
	__asm__("sbc ptr4");
	__asm__("sta ptr4");
	__asm__("lda #0");
	__asm__("sbc ptr4+1");
	__asm__("sta ptr4+1");
bd_npos:
	__asm__("lda #0");
	__asm__("sta tmp1");
	__asm__("sta tmp2");
	__asm__("sta tmp3");
	__asm__("lda #32");
	__asm__("sta regsave+1");
bd_bit:
	__asm__("asl ptr3");
	__asm__("rol ptr3+1");
	__asm__("rol ptr4");
	__asm__("rol ptr4+1");
	__asm__("rol tmp1");
	__asm__("rol tmp2");
	__asm__("rol tmp3");
	__asm__("sec");
	__asm__("lda tmp1");
	__asm__("sbc ptr1");
	__asm__("tax");
	__asm__("lda tmp2");
	__asm__("sbc ptr1+1");
	__asm__("tay");
	__asm__("lda tmp3");
	__asm__("sbc #0");
	__asm__("bcc %g", bd_next);
	__asm__("sta tmp3");
	__asm__("stx tmp1");
	__asm__("sty tmp2");
	__asm__("inc ptr3");
bd_next:
	__asm__("dec regsave+1");
	__asm__("bne %g", bd_bit);
	__asm__("bit regsave");
	__asm__("bpl %g", bd_ret);
	__asm__("sec");
	__asm__("lda #0");
	__asm__("sbc ptr3");
	__asm__("sta ptr3");
	__asm__("lda #0");
	__asm__("sbc ptr3+1");
	__asm__("sta ptr3+1");
	__asm__("lda #0");
	__asm__("sbc ptr4");
	__asm__("sta ptr4");
	__asm__("lda #0");
	__asm__("sbc ptr4+1");
	__asm__("sta ptr4+1");
bd_ret:
	__asm__("lda ptr4");
	__asm__("sta sreg");
	__asm__("lda ptr4+1");
	__asm__("sta sreg+1");
	__asm__("lda ptr3");
	__asm__("ldx ptr3+1");
	return __EAX__;
}
#pragma optimize(pop)
#define BX_MUL(a, b) bx_mul(a, b)
#define BX_DIV(n, d) bx_div(n, d)
#else
#define BX_MUL(a, b) ((long)(a) * (b))
#define BX_DIV(n, d) ((n) / (d))
#endif

void closestPtOnLine(const Point16 *lineStart, const Point16 *lineEnd, const Point16 *p, Point16 *result) {
	const int lxdiff = lineEnd->x - lineStart->x;
	const int lydiff = lineEnd->y - lineStart->y;
	long dist, a, b, c;

	if (lineEnd->x == lineStart->x) {
		result->x = lineStart->x;
		result->y = p->y;
	} else if (lineEnd->y == lineStart->y) {
		result->x = p->x;
		result->y = lineStart->y;
	} else {
		dist = (long)lxdiff * lxdiff + (long)lydiff * lydiff;
		if (iabs(lxdiff) > iabs(lydiff)) {
			a = BX_DIV(BX_MUL(lineStart->x, lydiff), lxdiff);
			b = BX_DIV(BX_MUL(p->x, lxdiff), lydiff);
			c = (a + b - lineStart->y + p->y) * lydiff * lxdiff / dist;
			result->x = (int)(s16)c;
			result->y = (int)(s16)(BX_DIV(c * lydiff, lxdiff) - a + lineStart->y);
		} else {
			a = BX_DIV(BX_MUL(lineStart->y, lxdiff), lydiff);
			b = BX_DIV(BX_MUL(p->y, lydiff), lxdiff);
			c = (a + b - lineStart->x + p->x) * lydiff * lxdiff / dist;
			result->x = (int)(s16)(BX_DIV(c * lxdiff, lydiff) - a + lineStart->x);
			result->y = (int)(s16)c;
		}
	}

	if (iabs(lydiff) < iabs(lxdiff)) {
		if (lxdiff > 0) {
			if (result->x < lineStart->x) *result = *lineStart;
			else if (result->x > lineEnd->x) *result = *lineEnd;
		} else {
			if (result->x > lineStart->x) *result = *lineStart;
			else if (result->x < lineEnd->x) *result = *lineEnd;
		}
	} else {
		if (lydiff > 0) {
			if (result->y < lineStart->y) *result = *lineStart;
			else if (result->y > lineEnd->y) *result = *lineEnd;
		} else {
			if (result->y > lineStart->y) *result = *lineStart;
			else if (result->y < lineEnd->y) *result = *lineEnd;
		}
	}
}

#ifdef __CC65__
/* dx * dx + dy * dy (each under $1000) on the C64: two 12-bit shift-and-add squares, no 32-bit multiply.
 * (optimize off: both on the C stack, dy at 0, dx at 2); the sum in ptr3/ptr4 (32 bits), the square's multiplier in ptr2, the
 * multiplicand (24 bits) in tmp1-tmp3, the passes left in tmp4 */
#pragma optimize(push, off)
static u32 __fastcall__ sq2(u16 dx, u16 dy) {
	(void)dx, (void)dy;
	__asm__("ldy #2");
	__asm__("sty tmp4");
	__asm__("ldy #0");
	__asm__("sty ptr3");
	__asm__("sty ptr3+1");
	__asm__("sty ptr4");
	__asm__("sty ptr4+1");
	__asm__("iny"); /* (dy) */
	__asm__("lda (c_sp),y");
	__asm__("tax");
	__asm__("dey");
	__asm__("lda (c_sp),y");
sq_pass:
	__asm__("sta ptr2");
	__asm__("sta tmp1");
	__asm__("stx ptr2+1");
	__asm__("stx tmp2");
	__asm__("lda #0");
	__asm__("sta tmp3");
	__asm__("ldy #12");
sq_bit:
	__asm__("lsr ptr2+1");
	__asm__("ror ptr2");
	__asm__("bcc %g", sq_shift);
	__asm__("clc");
	__asm__("lda ptr3");
	__asm__("adc tmp1");
	__asm__("sta ptr3");
	__asm__("lda ptr3+1");
	__asm__("adc tmp2");
	__asm__("sta ptr3+1");
	__asm__("lda ptr4");
	__asm__("adc tmp3");
	__asm__("sta ptr4");
	__asm__("bcc %g", sq_shift);
	__asm__("inc ptr4+1");
sq_shift:
	__asm__("asl tmp1");
	__asm__("rol tmp2");
	__asm__("rol tmp3");
	__asm__("dey");
	__asm__("bne %g", sq_bit);
	__asm__("dec tmp4");
	__asm__("beq %g", sq_done);
	__asm__("ldy #3"); /* (dx) */
	__asm__("lda (c_sp),y");
	__asm__("tax");
	__asm__("dey");
	__asm__("lda (c_sp),y");
	__asm__("jmp %g", sq_pass);
sq_done:
	__asm__("lda ptr4");
	__asm__("sta sreg");
	__asm__("lda ptr4+1");
	__asm__("sta sreg+1");
	__asm__("lda ptr3");
	__asm__("ldx ptr3+1");
	return __EAX__;
}
#pragma optimize(pop)
#endif

static u32 sqrDist(const Point16 *a, const Point16 *b) {
	int dx = iabs(a->x - b->x), dy;
	if (dx >= 0x1000) return 0xFFFFFFul;
	dy = iabs(a->y - b->y);
	if (dy >= 0x1000) return 0xFFFFFFul;
#ifdef __CC65__
	return sq2(dx, dy);
#else
	return (u32)dx * dx + (u32)dy * dy;
#endif
}

u32 getClosestPtOnBox(const BoxCoords *box, int x, int y, int *outX, int *outY) {
	Point16 p, tmp;
	const Point16 *e[5];
	u32 dist, bestdist = 0xFFFFFFul;
	u8 i;
	p.x = x;
	p.y = y;
	e[0] = &box->ul, e[1] = &box->ur, e[2] = &box->lr, e[3] = &box->ll, e[4] = &box->ul;
	for (i = 0; i < 4; i++) {
		closestPtOnLine(e[i], e[i + 1], &p, &tmp);
		dist = sqrDist(&p, &tmp);
		if (dist < bestdist) {
			bestdist = dist;
			*outX = tmp.x;
			*outY = tmp.y;
		}
	}
	return bestdist;
}

u8 getMaskFromBox(u8 box) {
	const u8 *p = getBoxBaseAddr(box);
	return p ? p[16] : 0;
}

/* getBoxMatrixBaseAddr + getNextBox (version 3: runs of [from, to, next], 0xFF ends a box) */
int getNextBox(u8 from, u8 to) {
	u8 numOfBoxes = getNumBoxes(), i;
	int dest = -1;
	const u8 *boxm, *end;
	if (from == to) return to;
	if (to == INVALID_BOX) return -1;
	if (from == INVALID_BOX) return to;
	if (from >= numOfBoxes || to >= numOfBoxes) { vm_fatal(F_BOX); return -1; }
	if (!G.boxMatrix) return -1;
	boxm = G.boxMatrix;
	end = G.boxMatrix + G.boxMatrixSize;
	if (*boxm == 0xFF) boxm++;
	for (i = 0; i < from && boxm < end; i++) {
		while (boxm < end && *boxm != 0xFF) boxm += 3;
		boxm++;
	}
	while (boxm < end && boxm[0] != 0xFF) {
		if (boxm[0] <= to && to <= boxm[1]) dest = (s8)boxm[2];
		boxm += 3;
	}
	return dest;
}

/* (int)sqrt((double)n) for n <= 0xFFFF: the floor of the square root */
static u16 isqrt(u16 n) {
	u16 r = 0, bit = 1u << 14, t;
	while (bit > n) bit >>= 2;
	while (bit) {
		t = r + bit;
		if (n >= t) {
			n -= t;
			r = (r >> 1) + bit;
		} else {
			r >>= 1;
		}
		bit >>= 2;
	}
	return r;
}

/* getGates: the corridor between two boxes */
void getGates(const BoxCoords *box1, const BoxCoords *box2, Point16 gateA[2], Point16 gateB[2]) {
	static u32 dist[8];
	static Point16 closestPoint[8], boxCorner[8];
	u32 m;
	int minDist[3];
	u8 i, j, closest[3], box[3], line1, line2;

	boxCorner[0] = box1->ul;
	boxCorner[1] = box1->ur;
	boxCorner[2] = box1->lr;
	boxCorner[3] = box1->ll;
	for (i = 0; i < 4; i++)
		dist[i] = getClosestPtOnBox(box2, boxCorner[i].x, boxCorner[i].y, &closestPoint[i].x, &closestPoint[i].y);
	boxCorner[4] = box2->ul;
	boxCorner[5] = box2->ur;
	boxCorner[6] = box2->lr;
	boxCorner[7] = box2->ll;
	for (i = 4; i < 8; i++)
		dist[i] = getClosestPtOnBox(box1, boxCorner[i].x, boxCorner[i].y, &closestPoint[i].x, &closestPoint[i].y);

	closest[0] = closest[1] = closest[2] = 0;
	for (j = 0; j < 3; j++) {
		m = 0xFFFF;
		for (i = 0; i < 8; i++) {
			if (dist[i] < m) {
				m = dist[i];
				closest[j] = i;
			}
		}
		dist[closest[j]] = 0xFFFF;
		minDist[j] = isqrt((u16)m);
		box[j] = (closest[j] > 3);
	}

	if (box[0] == box[1] && iabs(minDist[0] - minDist[1]) < 4) {
		line1 = closest[0];
		line2 = closest[1];
	} else if (box[0] == box[1] && minDist[0] == minDist[1]) {
		line1 = closest[0];
		line2 = closest[1];
	} else if (box[0] == box[2] && minDist[0] == minDist[2]) {
		line1 = closest[0];
		line2 = closest[2];
	} else if (box[1] == box[2] && minDist[1] == minDist[2]) {
		line1 = closest[1];
		line2 = closest[2];
	} else if (box[0] == box[2] && iabs(minDist[0] - minDist[2]) < 4) {
		line1 = closest[0];
		line2 = closest[2];
	} else if (iabs(minDist[0] - minDist[2]) < 4) {
		line1 = closest[1];
		line2 = closest[2];
	} else if (iabs(minDist[0] - minDist[1]) < 4) {
		line1 = closest[0];
		line2 = closest[1];
	} else {
		line1 = closest[0];
		line2 = closest[0];
	}

	if (line1 < 4) {
		gateA[0] = boxCorner[line1];
		gateA[1] = closestPoint[line1];
	} else {
		gateA[1] = boxCorner[line1];
		gateA[0] = closestPoint[line1];
	}
	if (line2 < 4) {
		gateB[0] = boxCorner[line2];
		gateB[1] = closestPoint[line2];
	} else {
		gateB[1] = boxCorner[line2];
		gateB[0] = closestPoint[line2];
	}
}
