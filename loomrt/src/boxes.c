/* loomrt - walk boxes (geometry and flags).
 * Port of ScummVM engines/scumm/boxes.cpp for version 3 (18-byte boxes). GPLv2+. */
#include "vm_internal.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define SIZEOF_BOX_V3 18

int getNumBoxes(void) {
	return G.boxes ? G.boxes[0] : 0;
}

static uint8_t *getBoxBaseAddr(int box) {
	if (!G.boxes || box == INVALID_BOX) return NULL;
	if (G.boxes[0] == box) box--; /* version <= 4 quirk */
	if (box < 0 || box >= G.boxes[0]) { vm_fatal("box %d out of range", box); return NULL; }
	return G.boxes + box * SIZEOF_BOX_V3 + 1;
}

int getBoxFlags(int box) {
	uint8_t *p = getBoxBaseAddr(box);
	return p ? p[17] : 0;
}

void setBoxFlags(int box, int val) {
	uint8_t *p = getBoxBaseAddr(box);
	if (p) p[17] = (uint8_t)val;
}

BoxCoords getBoxCoordinates(int box) {
	BoxCoords b;
	memset(&b, 0, sizeof(b));
	uint8_t *p = getBoxBaseAddr(box);
	if (!p) return b;
	b.ul.x = (int16_t)rd16(p + 0);
	b.ul.y = (int16_t)rd16(p + 2);
	b.ur.x = (int16_t)rd16(p + 4);
	b.ur.y = (int16_t)rd16(p + 6);
	b.lr.x = (int16_t)rd16(p + 8);
	b.lr.y = (int16_t)rd16(p + 10);
	b.ll.x = (int16_t)rd16(p + 12);
	b.ll.y = (int16_t)rd16(p + 14);
	return b;
}

int compareSlope(Point16 p1, Point16 p2, Point16 p3) {
	return (p2.y - p1.y) * (p3.x - p1.x) <= (p3.y - p1.y) * (p2.x - p1.x);
}

int checkXYInBoxBounds(int boxnum, int x, int y) {
	if (boxnum < 0 || boxnum == INVALID_BOX) return 0;
	BoxCoords box = getBoxCoordinates(boxnum);
	Point16 p = { (int16_t)x, (int16_t)y };
	if (x < box.ul.x && x < box.ur.x && x < box.lr.x && x < box.ll.x) return 0;
	if (x > box.ul.x && x > box.ur.x && x > box.lr.x && x > box.ll.x) return 0;
	if (y < box.ul.y && y < box.ur.y && y < box.lr.y && y < box.ll.y) return 0;
	if (y > box.ul.y && y > box.ur.y && y > box.lr.y && y > box.ll.y) return 0;
	if (!compareSlope(box.ul, box.ur, p)) return 0;
	if (!compareSlope(box.ur, box.lr, p)) return 0;
	if (!compareSlope(box.lr, box.ll, p)) return 0;
	if (!compareSlope(box.ll, box.ul, p)) return 0;
	return 1;
}

Point16 closestPtOnLine(Point16 lineStart, Point16 lineEnd, Point16 p) {
	Point16 result;
	const int lxdiff = lineEnd.x - lineStart.x;
	const int lydiff = lineEnd.y - lineStart.y;

	if (lineEnd.x == lineStart.x) {
		result.x = lineStart.x;
		result.y = p.y;
	} else if (lineEnd.y == lineStart.y) {
		result.x = p.x;
		result.y = lineStart.y;
	} else {
		const int dist = lxdiff * lxdiff + lydiff * lydiff;
		int a, b, c;
		if (abs(lxdiff) > abs(lydiff)) {
			a = lineStart.x * lydiff / lxdiff;
			b = p.x * lxdiff / lydiff;
			c = (a + b - lineStart.y + p.y) * lydiff * lxdiff / dist;
			result.x = (int16_t)c;
			result.y = (int16_t)(c * lydiff / lxdiff - a + lineStart.y);
		} else {
			a = lineStart.y * lxdiff / lydiff;
			b = p.y * lydiff / lxdiff;
			c = (a + b - lineStart.x + p.x) * lydiff * lxdiff / dist;
			result.x = (int16_t)(c * lxdiff / lydiff - a + lineStart.x);
			result.y = (int16_t)c;
		}
	}

	if (abs(lydiff) < abs(lxdiff)) {
		if (lxdiff > 0) {
			if (result.x < lineStart.x) result = lineStart;
			else if (result.x > lineEnd.x) result = lineEnd;
		} else {
			if (result.x > lineStart.x) result = lineStart;
			else if (result.x < lineEnd.x) result = lineEnd;
		}
	} else {
		if (lydiff > 0) {
			if (result.y < lineStart.y) result = lineStart;
			else if (result.y > lineEnd.y) result = lineEnd;
		} else {
			if (result.y > lineStart.y) result = lineStart;
			else if (result.y < lineEnd.y) result = lineEnd;
		}
	}
	return result;
}

static unsigned sqrDist(Point16 a, Point16 b) {
	int dx = abs(a.x - b.x);
	if (dx >= 0x1000) return 0xFFFFFF;
	int dy = abs(a.y - b.y);
	if (dy >= 0x1000) return 0xFFFFFF;
	return (unsigned)(dx * dx + dy * dy);
}

int getClosestPtOnBox(BoxCoords box, int x, int y, int16_t *outX, int16_t *outY) {
	Point16 p = { (int16_t)x, (int16_t)y };
	Point16 tmp;
	unsigned dist, bestdist = 0xFFFFFF;
	Point16 edges[4][2] = { { box.ul, box.ur }, { box.ur, box.lr }, { box.lr, box.ll }, { box.ll, box.ul } };
	for (int i = 0; i < 4; i++) {
		tmp = closestPtOnLine(edges[i][0], edges[i][1], p);
		dist = sqrDist(p, tmp);
		if (dist < bestdist) {
			bestdist = dist;
			*outX = tmp.x;
			*outY = tmp.y;
		}
	}
	return (int)bestdist;
}

int getMaskFromBox(int box) {
	uint8_t *p = getBoxBaseAddr(box);
	return p ? p[16] : 0;
}

/* getBoxMatrixBaseAddr + getNextBox (version 3: runs of [from, to, next], 0xFF ends a box) */
int getNextBox(int from, int to) {
	int numOfBoxes = getNumBoxes();
	int dest = -1;
	if (from == to) return to;
	if (to == INVALID_BOX) return -1;
	if (from == INVALID_BOX) return to;
	if (from >= numOfBoxes || to >= numOfBoxes) { vm_fatal("getNextBox(%d, %d): %d boxes", from, to, numOfBoxes); return -1; }
	if (!G.boxMatrix) return -1;
	const uint8_t *boxm = G.boxMatrix;
	const uint8_t *end = G.boxMatrix + G.boxMatrixSize;
	if (*boxm == 0xFF) boxm++;
	for (int i = 0; i < from && boxm < end; i++) {
		while (boxm < end && *boxm != 0xFF) boxm += 3;
		boxm++;
	}
	while (boxm < end && boxm[0] != 0xFF) {
		if (boxm[0] <= to && to <= boxm[1]) dest = (int8_t)boxm[2];
		boxm += 3;
	}
	return dest;
}

/* getGates: the corridor between two boxes */
void getGates(BoxCoords box1, BoxCoords box2, Point16 gateA[2], Point16 gateB[2]) {
	int i, j, dist[8], minDist[3], closest[3] = { 0, 0, 0 }, box[3];
	Point16 closestPoint[8], boxCorner[8];
	int line1, line2;

	boxCorner[0] = box1.ul;
	boxCorner[1] = box1.ur;
	boxCorner[2] = box1.lr;
	boxCorner[3] = box1.ll;
	for (i = 0; i < 4; i++)
		dist[i] = getClosestPtOnBox(box2, boxCorner[i].x, boxCorner[i].y, &closestPoint[i].x, &closestPoint[i].y);
	boxCorner[4] = box2.ul;
	boxCorner[5] = box2.ur;
	boxCorner[6] = box2.lr;
	boxCorner[7] = box2.ll;
	for (i = 4; i < 8; i++)
		dist[i] = getClosestPtOnBox(box1, boxCorner[i].x, boxCorner[i].y, &closestPoint[i].x, &closestPoint[i].y);

	for (j = 0; j < 3; j++) {
		minDist[j] = 0xFFFF;
		for (i = 0; i < 8; i++) {
			if (dist[i] < minDist[j]) {
				minDist[j] = dist[i];
				closest[j] = i;
			}
		}
		dist[closest[j]] = 0xFFFF;
		minDist[j] = (int)sqrt((double)minDist[j]);
		box[j] = (closest[j] > 3);
	}

	if (box[0] == box[1] && abs(minDist[0] - minDist[1]) < 4) {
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
	} else if (box[0] == box[2] && abs(minDist[0] - minDist[2]) < 4) {
		line1 = closest[0];
		line2 = closest[2];
	} else if (abs(minDist[0] - minDist[2]) < 4) {
		line1 = closest[1];
		line2 = closest[2];
	} else if (abs(minDist[0] - minDist[1]) < 4) {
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

#define SWAP16(a, b) do { int16_t t_ = (a); (a) = (b); (b) = t_; } while (0)

static int areBoxesNeighbors(int box1nr, int box2nr) {
	Point16 tmp;
	if ((getBoxFlags(box1nr) & 0x80) || (getBoxFlags(box2nr) & 0x80)) return 0;
	BoxCoords box2 = getBoxCoordinates(box1nr);
	BoxCoords box = getBoxCoordinates(box2nr);
	for (int j = 0; j < 4; j++) {
		for (int k = 0; k < 4; k++) {
			if (box2.ur.x == box2.ul.x && box.ul.x == box2.ul.x && box.ur.x == box2.ul.x) {
				int s2 = 0, s1 = 0;
				if (box2.ur.y < box2.ul.y) { s2 = 1; SWAP16(box2.ur.y, box2.ul.y); }
				if (box.ur.y < box.ul.y) { s1 = 1; SWAP16(box.ur.y, box.ul.y); }
				if (!(box.ur.y < box2.ul.y || box.ul.y > box2.ur.y ||
				      ((box.ul.y == box2.ur.y || box.ur.y == box2.ul.y) && box2.ur.y != box2.ul.y && box.ul.y != box.ur.y)))
					return 1;
				if (s2) SWAP16(box2.ur.y, box2.ul.y);
				if (s1) SWAP16(box.ur.y, box.ul.y);
			}
			if (box2.ur.y == box2.ul.y && box.ul.y == box2.ul.y && box.ur.y == box2.ul.y) {
				int s2 = 0, s1 = 0;
				if (box2.ur.x < box2.ul.x) { s2 = 1; SWAP16(box2.ur.x, box2.ul.x); }
				if (box.ur.x < box.ul.x) { s1 = 1; SWAP16(box.ur.x, box.ul.x); }
				if (!(box.ur.x < box2.ul.x || box.ul.x > box2.ur.x ||
				      ((box.ul.x == box2.ur.x || box.ur.x == box2.ul.x) && box2.ur.x != box2.ul.x && box.ul.x != box.ur.x)))
					return 1;
				if (s2) SWAP16(box2.ur.x, box2.ul.x);
				if (s1) SWAP16(box.ur.x, box.ul.x);
			}
			tmp = box2.ul;
			box2.ul = box2.ur;
			box2.ur = box2.lr;
			box2.lr = box2.ll;
			box2.ll = tmp;
		}
		tmp = box.ul;
		box.ul = box.ur;
		box.ur = box.lr;
		box.lr = box.ll;
		box.ll = tmp;
	}
	return 0;
}

/* createBoxMatrix (o5_matrixOps 4): rebuild rtMatrix 1 from box adjacency */
void createBoxMatrix(void) {
	enum { BS = 64 };
	int num = getNumBoxes();
	if (num > BS) { vm_fatal("createBoxMatrix: %d boxes", num); return; }
	static uint8_t itin[BS * BS], adj[BS * BS];
	for (int i = 0; i < num; i++)
		for (int j = 0; j < num; j++) {
			if (i == j) {
				adj[i * BS + j] = 0;
				itin[i * BS + j] = (uint8_t)j;
			} else if (areBoxesNeighbors(i, j)) {
				adj[i * BS + j] = 1;
				itin[i * BS + j] = (uint8_t)j;
			} else {
				adj[i * BS + j] = 255;
				itin[i * BS + j] = INVALID_BOX;
			}
		}
	for (int k = 0; k < num; k++)
		for (int i = 0; i < num; i++)
			for (int j = 0; j < num; j++) {
				if (i == j) continue;
				int dIK = adj[BS * i + k], dKJ = adj[BS * k + j];
				if (adj[BS * i + j] > dIK + dKJ) {
					adj[BS * i + j] = (uint8_t)(dIK + dKJ); /* byte arithmetic as in ScummVM */
					itin[BS * i + j] = itin[BS * i + k];
				}
			}
	uint8_t *m = malloc((size_t)(num * (num * 3 + 1) + 2));
	int n = 0;
	for (int i = 0; i < num; i++) {
		m[n++] = 0xFF;
		for (int j = 0; j < num; j++) {
			uint8_t it = itin[BS * i + j];
			if (it != INVALID_BOX) {
				m[n++] = (uint8_t)j;
				while (j < num - 1 && it == itin[BS * i + (j + 1)]) j++;
				m[n++] = (uint8_t)j;
				m[n++] = it;
			}
		}
	}
	m[n++] = 0xFF;
	free(G.boxMatrix);
	G.boxMatrix = m;
	G.boxMatrixSize = n;
}
