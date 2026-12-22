/* loom64: walk boxes (geometry and flags). Ported by hand from loomrt src/boxes.c (ScummVM
 * engines/scumm/boxes.cpp, version 3: 18-byte boxes) to C89. loomrt computes in 32-bit ints: the
 * products here are longs. (createBoxMatrix is not used by Loom's scripts: not ported.) GPLv2+. */
#include "engine.h"
#include "fatal.h"
#include <string.h>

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

/* (the room's bytes are a BoxCoords on the C64: 8 little-endian ints) */
void getBoxCoordinates(u8 box, BoxCoords *b) {
	const u8 *p = getBoxBaseAddr(box);
#ifdef __CC65__
	if (p) memcpy(b, p, sizeof(BoxCoords));
	else memset(b, 0, sizeof(BoxCoords));
#else
	if (!p) {
		memset(b, 0, sizeof(BoxCoords));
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
#endif
}

u8 checkXYInBoxBounds(u8 boxnum, int x, int y) {
	BoxCoords box;
	if (boxnum == INVALID_BOX) return 0;
	getBoxCoordinates(boxnum, &box);
	return boxTest(&box, x, y, 0) == 2;
}

static int iabs(int v) { return v < 0 ? -v : v; }

/* The geometry: on the C64 src/engine/boxgeo.s, the same in assembly. */
#ifndef __CC65__
u8 compareSlope(const Point16 *p1, const Point16 *p2, const Point16 *p3) {
	return (long)(p2->y - p1->y) * (p3->x - p1->x) <= (long)(p3->y - p1->y) * (p2->x - p1->x);
}

/* 0: x, y is out of the box's bounds by more than threshold (inBoxQuickReject); 2: in the box
 * (checkXYInBoxBounds); else 1 */
static u8 boxOut(const BoxCoords *b, int x, int y, int threshold) {
	int t = x - threshold;
	if (t > b->ul.x && t > b->ur.x && t > b->lr.x && t > b->ll.x) return 1;
	t = x + threshold;
	if (t < b->ul.x && t < b->ur.x && t < b->lr.x && t < b->ll.x) return 1;
	t = y - threshold;
	if (t > b->ul.y && t > b->ur.y && t > b->lr.y && t > b->ll.y) return 1;
	t = y + threshold;
	if (t < b->ul.y && t < b->ur.y && t < b->lr.y && t < b->ll.y) return 1;
	return 0;
}

u8 boxTest(const BoxCoords *b, int x, int y, u8 threshold) {
	Point16 p;
	p.x = x;
	p.y = y;
	if (boxOut(b, x, y, threshold)) return 0;
	if (boxOut(b, x, y, 0)) return 1;
	if (!compareSlope(&b->ul, &b->ur, &p)) return 1;
	if (!compareSlope(&b->ur, &b->lr, &p)) return 1;
	if (!compareSlope(&b->lr, &b->ll, &p)) return 1;
	if (!compareSlope(&b->ll, &b->ul, &p)) return 1;
	return 2;
}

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
			a = (long)lineStart->x * lydiff / lxdiff;
			b = (long)p->x * lxdiff / lydiff;
			c = (a + b - lineStart->y + p->y) * lydiff * lxdiff / dist;
			result->x = (int)(s16)c;
			result->y = (int)(s16)(c * lydiff / lxdiff - a + lineStart->y);
		} else {
			a = (long)lineStart->y * lxdiff / lydiff;
			b = (long)p->y * lydiff / lxdiff;
			c = (a + b - lineStart->x + p->x) * lydiff * lxdiff / dist;
			result->x = (int)(s16)(c * lxdiff / lydiff - a + lineStart->x);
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

static u32 sqrDist(const Point16 *a, const Point16 *b) {
	int dx = iabs(a->x - b->x), dy;
	if (dx >= 0x1000) return 0xFFFFFFul;
	dy = iabs(a->y - b->y);
	if (dy >= 0x1000) return 0xFFFFFFul;
	return (u32)dx * dx + (u32)dy * dy;
}

/* getClosestPtOnBox for n points (at most 4): each one's nearest point on the box, and its distance (squared),
 * at most 0xFFFF: the callers only compare those under it */
void closestPtsOnBox(const BoxCoords *box, const Point16 *pts, Point16 *out, u16 *distance, u8 n) {
	Point16 tmp;
	const Point16 *e[5];
	u32 dist, bestdist;
	u8 i, j;
	e[0] = &box->ul, e[1] = &box->ur, e[2] = &box->lr, e[3] = &box->ll, e[4] = &box->ul;
	for (j = 0; j < n; j++) {
		bestdist = 0xFFFFFFul;
		for (i = 0; i < 4; i++) {
			closestPtOnLine(e[i], e[i + 1], &pts[j], &tmp);
			dist = sqrDist(&pts[j], &tmp);
			if (dist < bestdist) {
				bestdist = dist;
				out[j] = tmp;
			}
		}
		if (bestdist > 0xFFFF) bestdist = 0xFFFF;
		distance[j] = (u16)bestdist;
	}
}

/* (int)sqrt((double)n) for n <= 0xFFFF: the floor of the square root */
u16 isqrt(u16 n) {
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
#endif /* !__CC65__ */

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

/* getGates: the corridor between two boxes */
void getGates(const BoxCoords *box1, const BoxCoords *box2, Point16 gateA[2], Point16 gateB[2]) {
	static u16 dist[8];
	static Point16 closestPoint[8], boxCorner[8];
	static int minDist[3];
	static u8 closest[3], box[3];
	u16 m;
	u8 i, j, line1, line2;

	memcpy(boxCorner, box1, sizeof(BoxCoords));
	memcpy(boxCorner + 4, box2, sizeof(BoxCoords));
	closestPtsOnBox(box2, boxCorner, closestPoint, dist, 4);
	closestPtsOnBox(box1, boxCorner + 4, closestPoint + 4, dist + 4, 4);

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
		minDist[j] = isqrt(m);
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
