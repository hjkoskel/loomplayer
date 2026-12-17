/* loomrt - actors: state, placement, walking, directions, animation, talking.
 * Port of ScummVM engines/scumm/actor.cpp (Actor / Actor_v3 paths). GPLv2+. */
#include "costume.h"
#include "render.h"
#include "vm_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int isValidActor(int id) { return id >= 0 && id < NUM_ACTORS; }

Actor *derefActor(int id, const char *who) {
	if (!isValidActor(id)) {
		vm_fatal("invalid actor %d in %s", id, who);
		return NULL;
	}
	return &G.actors[id];
}

Actor *derefActorSafe(int id, const char *who) {
	(void)who;
	if (!isValidActor(id)) return NULL;
	return &G.actors[id];
}

int isInCurrentRoom(const Actor *a) { return a->room == G.currentRoom; }

int newDirToOldDir(int dir) {
	if (dir >= 71 && dir <= 109) return 1;
	if (dir >= 109 && dir <= 251) return 2;
	if (dir >= 251 && dir <= 289) return 0;
	return 3;
}

int oldDirToNewDir(int dir) {
	static const int conv[4] = { 270, 90, 180, 0 };
	if (dir < 0 || dir > 3) { vm_fatal("oldDirToNewDir: invalid direction %d", dir); return 0; }
	return conv[dir];
}

void setTalkingActor(int i) { VAR(VAR_TALK_ACTOR) = i; }
int getTalkingActor(void) { return VAR(VAR_TALK_ACTOR); }

void stopActorMoving(Actor *a) {
	if (a->walkScript) stopScript(a->walkScript);
	a->moving = 0;
}

static int calcMovementFactor(Actor *a, Point16 next);

void setActorWalkSpeed(Actor *a, int sx, int sy) {
	if ((unsigned)sx == a->speedx && (unsigned)sy == a->speedy) return;
	a->speedx = (unsigned)sx;
	a->speedy = (unsigned)sy;
	if (a->moving) calcMovementFactor(a, a->walk.next);
}

void initActor(Actor *a, int mode) {
	if (mode == -1) {
		a->top = a->bottom = 0;
		a->needRedraw = 0;
		a->needBgReset = 0;
		a->costumeNeedsInit = 0;
		a->visible = 0;
		a->speedx = 8;
		a->speedy = 2;
		a->frame = 0;
		a->walkbox = 0;
		a->animProgress = 0;
		memset(a->palette, 0, sizeof(a->palette));
		memset(a->sound, 0, sizeof(a->sound));
		resetActorCostume(a);
		memset(&a->walk, 0, sizeof(a->walk));
		a->walk.point3.x = 32000;
		a->walkScript = 0;
		a->stepX = 1;          /* Actor_v3 */
		a->stepThreshold = 0;
	}
	if (mode == 1 || mode == -1) {
		a->costume = 0;
		a->room = 0;
		a->x = 0;
		a->y = 0;
		a->facing = 180;
	} else if (mode == 2) {
		a->facing = 180;
	}
	a->elevation = 0;
	a->width = 24;
	a->talkColor = 15;
	a->talkPosX = 0;
	a->talkPosY = -80;
	a->boxscale = a->scaley = a->scalex = 0xFF;
	a->charset = 0;
	memset(a->sound, 0, sizeof(a->sound));
	a->targetFacing = a->facing;
	a->lastValidX = 0;
	a->lastValidY = 0;
	a->shadowMode = 0;
	a->layer = 0;
	stopActorMoving(a);
	setActorWalkSpeed(a, 8, 2);
	a->animSpeed = 0;
	a->ignoreBoxes = 0;
	a->forceClip = 0;
	a->ignoreTurns = 0;
	a->initFrame = 1;
	a->walkFrame = 2;
	a->standFrame = 3;
	a->talkStartFrame = 4;
	a->talkStopFrame = 5;
	a->walkScript = 0;
	a->talkScript = 0;
	G.classData[a->number] = 0;
}

void actors_init(void) {
	for (int i = 0; i < NUM_ACTORS; i++) {
		memset(&G.actors[i], 0, sizeof(Actor));
		G.actors[i].number = i;
		initActor(&G.actors[i], -1);
	}
}

void startAnimActor(Actor *a, int f) {
	/* CHORE_REDIRECT_INIT..STOP_TALK = 56..60 */
	switch (f) {
	case 56: f = a->initFrame; break;
	case 57: f = a->walkFrame; break;
	case 58: f = a->standFrame; break;
	case 59: f = a->talkStartFrame; break;
	case 60: f = a->talkStopFrame; break;
	default: break;
	}
	if (isInCurrentRoom(a) && a->costume != 0) {
		a->animProgress = 0;
		a->needRedraw = 1;
		a->cost.animCounter = 0;
		if (f == a->initFrame) resetActorCostume(a);
		costumeDecodeData(a, f, 0xFFFFFFFFu);
		a->frame = f;
	}
}

void setDirection(Actor *a, int direction) {
	direction = (direction + 360) % 360;
	if (a->facing == direction) return;
	a->facing = direction;
	if (a->costume == 0) return;
	if (!isInCurrentRoom(a)) return;
	unsigned aMask = 0x8000;
	for (int i = 0; i < 16; i++, aMask >>= 1) {
		unsigned vald = a->cost.frame[i];
		if (vald == 0xFFFF) continue;
		if ((int)(vald & 3) == newDirToOldDir(a->facing)) continue; /* version > 2 */
		vald >>= 2;
		costumeDecodeData(a, (int)vald, aMask);
	}
	a->needRedraw = 1;
}

void turnToDirection(Actor *a, int newdir) {
	if (newdir == -1 || a->ignoreTurns) return;
	a->targetFacing = newdir;
	a->moving = MF_TURN; /* version 3..6 */
}

void faceToObject(Actor *a, int obj) {
	int x2, y2, width, dir;
	if (!isInCurrentRoom(a)) return;
	if (getObjectOrActorXY(obj, &x2, &y2) == -1) return;
	getObjectOrActorWidth(obj, &width);
	dir = (a->x < x2) ? 1 : 0;
	if (abs(a->x - x2) < width / 2) dir = (a->y > y2) ? 3 : 2;
	turnToDirection(a, oldDirToNewDir(dir));
}

void animateActor(Actor *a, int anim) {
	int chore = anim >> 2;
	int dir = oldDirToNewDir(anim & 3);
	chore = 0x3F - chore + 2;
	switch (chore) {
	case 2: /* stop walking */
		if (isInCurrentRoom(a)) {
			startAnimActor(a, a->standFrame);
			stopActorMoving(a);
		}
		break;
	case 3: /* change direction immediately */
		if (isInCurrentRoom(a)) a->moving &= ~MF_TURN;
		setDirection(a, dir);
		break;
	case 4: /* turn to new direction */
		if (isInCurrentRoom(a)) turnToDirection(a, dir);
		break;
	default:
		startAnimActor(a, anim);
	}
}

static int inBoxQuickReject(BoxCoords box, int x, int y, int threshold) {
	int t = x - threshold;
	if (t > box.ul.x && t > box.ur.x && t > box.lr.x && t > box.ll.x) return 1;
	t = x + threshold;
	if (t < box.ul.x && t < box.ur.x && t < box.lr.x && t < box.ll.x) return 1;
	t = y - threshold;
	if (t > box.ul.y && t > box.ur.y && t > box.lr.y && t > box.ll.y) return 1;
	t = y + threshold;
	if (t < box.ul.y && t < box.ur.y && t < box.lr.y && t < box.ll.y) return 1;
	return 0;
}

void adjustXYToBeInBox(Actor *a, int dstX, int dstY, int *outX, int *outY, int *outBox) {
	static const int thresholdTable[] = { 30, 80, 0 };
	int16_t tmpX = 0, tmpY = 0;
	/* isOldSystem (version <= 4): start from the last valid position */
	int abrX = a->lastValidX, abrY = a->lastValidY, abrBox = INVALID_BOX;

	if (a->ignoreBoxes) {
		*outX = dstX;
		*outY = dstY;
		*outBox = INVALID_BOX;
		return;
	}
	for (int t = 0; t < 3; t++) {
		int threshold = thresholdTable[t];
		int numBoxes = getNumBoxes() - 1;
		if (numBoxes < 0) goto done; /* firstValidBox = 0 for GF_SMALL_HEADER */
		int bestDist = 0xFFFF, bestBox = INVALID_BOX;
		for (int box = numBoxes; box >= 0; box--) {
			int flags = getBoxFlags(box);
			if ((flags & 0x80) && !((flags & 0x20) && !getClass(a->number, kObjectClassPlayer))) continue;
			BoxCoords bc = getBoxCoordinates(box);
			if (threshold > 0 && inBoxQuickReject(bc, dstX, dstY, threshold)) continue;
			if (checkXYInBoxBounds(box, dstX, dstY)) {
				a->lastValidX = dstX;
				a->lastValidY = dstY;
				*outX = dstX;
				*outY = dstY;
				*outBox = box;
				return;
			}
			int tmpDist = getClosestPtOnBox(bc, dstX, dstY, &tmpX, &tmpY);
			if (tmpDist < bestDist) {
				a->lastValidX = tmpX;
				a->lastValidY = tmpY;
				abrX = tmpX;
				abrY = tmpY;
				if (tmpDist == 0) {
					abrBox = box;
					goto done;
				}
				bestDist = tmpDist;
				bestBox = box;
			}
		}
		if (threshold == 0 || threshold * threshold >= bestDist) {
			abrBox = bestBox;
			goto done;
		}
	}
done:
	*outX = abrX;
	*outY = abrY;
	*outBox = abrBox;
}

static void setBox(Actor *a, int box) {
	a->walkbox = box;
	a->scalex = a->scaley = 0xFF; /* Actor_v3::setupActorScale */
}

void adjustActorPos(Actor *a) {
	int x, y, box;
	adjustXYToBeInBox(a, a->x, a->y, &x, &y, &box);
	a->x = x;
	a->y = y;
	a->walk.destbox = box;
	setBox(a, box);
	a->walk.dest.x = -1;
	stopActorMoving(a);
	a->cost.soundCounter = 0;
	a->cost.soundPos = 0;
	if (a->walkbox != INVALID_BOX) {
		int flags = getBoxFlags(a->walkbox);
		if (flags & 7) turnToDirection(a, a->facing);
	}
}

void hideActor(Actor *a) {
	if (!a->visible) return;
	if (a->moving) {
		stopActorMoving(a);
		startAnimActor(a, a->standFrame);
	}
	a->visible = 0;
	a->cost.soundCounter = 0;
	a->cost.soundPos = 0;
	a->needRedraw = 0;
	a->needBgReset = 1;
}

void showActor(Actor *a) {
	if (G.currentRoom == 0 || a->visible) return;
	adjustActorPos(a);
	if (a->costumeNeedsInit) {
		startAnimActor(a, a->initFrame);
		a->costumeNeedsInit = 0;
	}
	stopActorMoving(a);
	a->visible = 1;
	a->needRedraw = 1;
}

void showActors(void) {
	for (int i = 1; i < NUM_ACTORS; i++)
		if (isInCurrentRoom(&G.actors[i])) showActor(&G.actors[i]);
}

void putActor(Actor *a, int dstX, int dstY, int newRoom) {
	if (a->visible && G.currentRoom != newRoom && getTalkingActor() == a->number) stopTalk();
	a->x = dstX;
	a->y = dstY;
	a->room = newRoom;
	a->needRedraw = 1;
	if (VAR(VAR_EGO) == a->number) G.egoPositioned = 1;
	if (a->visible) {
		if (isInCurrentRoom(a)) {
			if (a->moving) {
				stopActorMoving(a);
				startAnimActor(a, a->standFrame);
			}
			adjustActorPos(a);
		} else {
			hideActor(a);
		}
	} else {
		if (isInCurrentRoom(a)) showActor(a);
	}
}

void putActorHere(Actor *a) { putActor(a, a->x, a->y, a->room); }

void setActorCostume(Actor *a, int c) {
	a->costumeNeedsInit = 1;
	if (a->visible) {
		hideActor(a);
		resetActorCostume(a);
		a->costume = c;
		showActor(a);
	} else {
		a->costume = c;
		resetActorCostume(a);
	}
	for (int i = 0; i < 16; i++) a->palette[i] = (uint8_t)i; /* GF_OLD_BUNDLE */
}

void setActorPalette(Actor *a, int idx, int val) {
	a->palette[idx] = (uint8_t)val;
	a->needRedraw = 1;
}

void setElevation(Actor *a, int elev) {
	if (a->elevation != elev) {
		a->elevation = elev;
		a->needRedraw = 1;
	}
}

void classChanged(Actor *a, int cls, int set) {
	if (cls == kObjectClassAlwaysClip) a->forceClip = set;
	if (cls == kObjectClassIgnoreBoxes) a->ignoreBoxes = set;
}

void runActorTalkScript(Actor *a, int f) {
	if (!getTalkingActor() || a->room != G.currentRoom || a->frame == f) return;
	if (a->talkScript) {
		int args[NUM_SCRIPT_LOCAL];
		memset(args, 0, sizeof(args));
		args[1] = f;
		args[0] = a->number;
		runScript(a->talkScript, 1, 0, args);
	} else {
		startAnimActor(a, f);
	}
}

/* ---- walking (Actor_v3) ---- */

static int pt_eq(int x, int y, Point16 p) { return x == p.x && y == p.y; }

/* Actor::remapDirection for version 3 (no _extraBoxFlags in v3 scripts) */
static int remapDirection(Actor *a, int dir, int is_walking) {
	if (a->walkbox != INVALID_BOX) {
		int flags = getBoxFlags(a->walkbox);
		int flipX = a->walk.deltaXFactor > 0;
		int flipY = a->walk.deltaYFactor > 0;
		if ((flags & 0x08) || getClass(a->number, kObjectClassXFlip)) {
			dir = 360 - dir;
			flipX = !flipX;
		}
		if ((flags & 0x10) || getClass(a->number, kObjectClassYFlip)) {
			dir = 180 - dir;
			flipY = !flipY;
		}
		switch (flags & 7) {
		case 1:
			if (is_walking) return flipX ? 90 : 270;
			return (dir == 90) ? 90 : 270;
		case 2:
			if (is_walking) return flipY ? 180 : 0;
			return (dir == 0) ? 0 : 180;
		case 3: return 270;
		case 4: return 90;
		case 5: return 0;
		case 6: return 180;
		default: break;
		}
	} else {
		/* getBoxFlags(kOldInvalidBox) = 0: only the class flips apply */
		if (getClass(a->number, kObjectClassXFlip)) dir = 360 - dir;
		if (getClass(a->number, kObjectClassYFlip)) dir = 180 - dir;
	}
	dir = (dir + 360) % 360;
	return dir | 0x400;
}

static int updateActorDirection(Actor *a, int is_walking) {
	static const uint8_t actorTurnInterpolateTable[] = { 0, 2, 2, 3, 2, 1, 2, 3, 0, 1, 2, 1, 0, 1, 0, 3 };
	int dir = remapDirection(a, a->targetFacing, is_walking);
	if (dir & 0x400)
		dir = oldDirToNewDir(actorTurnInterpolateTable[newDirToOldDir(dir & 0x3ff) | (newDirToOldDir(a->facing) << 2)]);
	return dir;
}

static void startWalkAnim(Actor *a, int cmd, int angle) {
	if (angle == -1) angle = a->facing;
	if (a->walkScript) {
		int args[NUM_SCRIPT_LOCAL];
		memset(args, 0, sizeof(args));
		args[0] = a->number;
		args[1] = cmd;
		args[2] = angle;
		runScript(a->walkScript, 1, 0, args);
	} else {
		if (cmd == 3)
			turnToDirection(a, angle);
		else
			setDirection(a, angle);
		if (cmd == 1)
			startAnimActor(a, a->walkFrame);
		else if (cmd == 3)
			startAnimActor(a, a->standFrame);
	}
}

static int actorWalkStep(Actor *a) {
	a->needRedraw = 1;
	int nextFacing = updateActorDirection(a, 1);
	if (!(a->moving & MF_IN_LEG) || a->facing != nextFacing) {
		if (a->walkFrame != a->frame || a->facing != nextFacing) startWalkAnim(a, 1, nextFacing);
		a->moving |= MF_IN_LEG;
		return 1;
	}
	if (a->walk.next.x - (int)a->stepX <= a->x && a->walk.next.x + (int)a->stepX >= a->x) a->x = a->walk.next.x;
	if (a->walk.next.y - (int)a->speedy <= a->y && a->walk.next.y + (int)a->speedy >= a->y) a->y = a->walk.next.y;

	if (a->walkbox != a->walk.curbox && checkXYInBoxBounds(a->walk.curbox, a->x, a->y)) setBox(a, a->walk.curbox);

	if (pt_eq(a->x, a->y, a->walk.next)) {
		a->moving &= ~MF_IN_LEG;
		return 0;
	}
	a->walk.xfrac = (uint16_t)(a->walk.xfrac + a->walk.xAdd);
	if (a->walk.xfrac >= a->stepThreshold) {
		if (a->x != a->walk.next.x) a->x += a->walk.deltaXFactor;
		a->walk.xfrac = (uint16_t)(a->walk.xfrac - a->stepThreshold);
	}
	a->walk.yfrac = (uint16_t)(a->walk.yfrac + a->walk.yAdd);
	if (a->walk.yfrac >= a->stepThreshold) {
		if (a->y != a->walk.next.y) a->y += a->walk.deltaYFactor;
		a->walk.yfrac = (uint16_t)(a->walk.yfrac - a->stepThreshold);
	}
	return 1;
}

static int calcMovementFactor(Actor *a, Point16 next) {
	if (pt_eq(a->x, a->y, next)) return 0;
	int diffX = next.x - a->x;
	int diffY = next.y - a->y;
	/* version 3 */
	if (!(a->moving & MF_LAST_LEG) && (int)a->speedx > abs(diffX) && (int)a->speedy > abs(diffY)) return 0;
	a->stepX = ((abs(diffY) / (int)a->speedy) >> 1) > (abs(diffX) / (int)a->speedx) ? a->speedy + 1 : a->speedx;
	{
		unsigned t1 = (unsigned)abs(diffY) / a->speedy;
		unsigned t2 = (unsigned)abs(diffX) / a->stepX;
		a->stepThreshold = t1 > t2 ? t1 : t2;
	}
	int32_t deltaXFactor = (int32_t)a->stepX;
	int32_t deltaYFactor = (int32_t)a->speedy;
	if (diffX < 0) deltaXFactor = -deltaXFactor;
	if (diffY < 0) deltaYFactor = -deltaYFactor;
	a->walk.xfrac = a->walk.xAdd = (uint16_t)(deltaXFactor ? diffX / deltaXFactor : 0);
	a->walk.yfrac = a->walk.yAdd = (uint16_t)(deltaYFactor ? diffY / deltaYFactor : 0);
	a->walk.cur.x = (int16_t)a->x;
	a->walk.cur.y = (int16_t)a->y;
	a->walk.next = next;
	a->walk.deltaXFactor = deltaXFactor;
	a->walk.deltaYFactor = deltaYFactor;
	a->walk.facing = diffX >= 0 ? (diffY >= 0 ? 1 : 0) : (diffY >= 0 ? 2 : 3);
	/* _facingXYratio = 3 for version 3 */
	a->targetFacing = oldDirToNewDir(((abs(diffY) * 3) > abs(diffX)) ? 3 - (diffY >= 0 ? 1 : 0) : (diffX >= 0 ? 1 : 0));
	return actorWalkStep(a);
}

/* Actor_v3::findPathTowardsOld */
static void findPathTowardsOld(Actor *a, int box1, int box2, int finalBox, Point16 *p2, Point16 *p3) {
	Point16 gateA[2], gateB[2];
	getGates(getBoxCoordinates(box1), getBoxCoordinates(box2), gateA, gateB);
	p2->x = 32000;
	p3->x = 32000;
	Point16 pos = { (int16_t)a->x, (int16_t)a->y };
	if (box2 == finalBox) {
		if (compareSlope(pos, a->walk.dest, gateA[0]) != compareSlope(pos, a->walk.dest, gateB[0]) &&
		    compareSlope(pos, a->walk.dest, gateA[1]) != compareSlope(pos, a->walk.dest, gateB[1]))
			return;
	}
	*p3 = closestPtOnLine(gateA[1], gateB[1], pos);
	if (compareSlope(pos, *p3, gateA[0]) == compareSlope(pos, *p3, gateB[0])) *p2 = closestPtOnLine(gateA[0], gateB[0], pos);
}

static void walkActor(Actor *a) {
	Point16 p2, p3;
	int new_dir, next_box;

	if (!a->moving) return;

	if (!(a->moving & MF_NEW_LEG)) {
		if ((a->moving & MF_IN_LEG) && actorWalkStep(a)) return;

		if (a->moving & MF_LAST_LEG) {
			a->moving = 0;
			startAnimActor(a, a->standFrame);
			if (a->targetFacing != a->walk.destdir) turnToDirection(a, a->walk.destdir);
			return;
		}
		if (a->moving & MF_TURN) {
			new_dir = updateActorDirection(a, 0);
			if (a->facing != new_dir)
				setDirection(a, new_dir);
			else
				a->moving = 0;
			return;
		}
		if (a->walk.point3.x != 32000) {
			if (calcMovementFactor(a, a->walk.point3)) {
				a->walk.point3.x = 32000;
				return;
			}
			a->walk.point3.x = 32000;
		}
		setBox(a, a->walk.curbox);
		a->moving &= MF_IN_LEG;
	}

	a->moving &= ~MF_NEW_LEG;
	for (int guard = 0; guard < 256; guard++) {
		if (a->walkbox == INVALID_BOX) {
			setBox(a, a->walk.destbox);
			a->walk.curbox = a->walk.destbox;
			break;
		}
		if (a->walkbox == a->walk.destbox) break;
		next_box = getNextBox(a->walkbox, a->walk.destbox);
		if (next_box < 0) {
			a->moving |= MF_LAST_LEG;
			return;
		}
		a->walk.curbox = next_box;
		findPathTowardsOld(a, a->walkbox, next_box, a->walk.destbox, &p2, &p3);
		if (p2.x == 32000 && p3.x == 32000) break;
		if (p2.x != 32000) {
			if (calcMovementFactor(a, p2)) {
				a->walk.point3 = p3;
				return;
			}
		}
		if (calcMovementFactor(a, p3)) return;
		setBox(a, a->walk.curbox);
	}
	a->moving |= MF_LAST_LEG;
	calcMovementFactor(a, a->walk.dest);
}

void startWalkActor(Actor *a, int destX, int destY, int dir) {
	int ax = destX, ay = destY, abox = INVALID_BOX; /* version <= 4 */

	if (!isInCurrentRoom(a)) {
		a->x = ax;
		a->y = ay;
		if (!a->ignoreTurns && dir != -1) a->facing = dir;
		return;
	}
	if (a->ignoreBoxes) {
		abox = INVALID_BOX;
		a->walkbox = INVALID_BOX;
	} else {
		if (checkXYInBoxBounds(a->walk.destbox, ax, ay)) {
			abox = a->walk.destbox;
		} else {
			adjustXYToBeInBox(a, ax, ay, &ax, &ay, &abox);
		}
		if (a->moving && a->walk.destdir == dir && a->walk.dest.x == ax && a->walk.dest.y == ay) return;
	}
	if (a->x == ax && a->y == ay) {
		if (dir != a->facing) turnToDirection(a, dir);
		return;
	}
	a->walk.dest.x = (int16_t)ax;
	a->walk.dest.y = (int16_t)ay;
	a->walk.destbox = abox;
	a->walk.destdir = dir;
	a->walk.point3.x = 32000;
	a->walk.curbox = a->walkbox;
	a->moving = (a->moving & MF_IN_LEG) | MF_NEW_LEG;
}

void walkActorToActor(int actor, int toActor, int dist) {
	Actor *a = derefActor(actor, "walkActorToActor");
	Actor *to = derefActor(toActor, "walkActorToActor(2)");
	if (!a || !to) return;
	int y = to->y;
	int x = to->x;
	if (dist == 0xFF) {
		dist = a->scalex * a->width / 0xFF;
		dist += (to->scalex * to->width / 0xFF) / 2;
	}
	if (x < a->x) x += dist;
	else x -= dist;
	startWalkActor(a, x, y, -1);
}

void walkActors(void) {
	for (int i = 1; i < NUM_ACTORS; i++)
		if (isInCurrentRoom(&G.actors[i])) walkActor(&G.actors[i]);
}

/* ---- drawing (processActors) ---- */

static void animateCostume(Actor *a) {
	if (a->costume == 0) return;
	a->animProgress = (a->animProgress + 1) & 0xFF;
	if (a->animProgress >= a->animSpeed) {
		a->animProgress = 0;
		if (costume_increaseAnims(a)) a->needRedraw = 1;
	}
}

void processActors(void) {
	Actor *sorted[NUM_ACTORS];
	int n = 0;
	for (int i = 1; i < NUM_ACTORS; i++)
		if (isInCurrentRoom(&G.actors[i])) sorted[n++] = &G.actors[i];
	if (!n) return;
	/* the same (unstable) exchange sort as ScummVM */
	for (int j = 0; j < n; ++j)
		for (int i = 0; i < n; ++i) {
			int s1 = sorted[j]->y - sorted[j]->layer * 2000;
			int s2 = sorted[i]->y - sorted[i]->layer * 2000;
			if (s1 < s2) {
				Actor *t = sorted[i];
				sorted[i] = sorted[j];
				sorted[j] = t;
			}
		}
	for (int k = 0; k < n; k++) {
		Actor *a = sorted[k];
		if (!a->costume) continue;
		/* drawActorCostume: loomrt redraws every visible actor each frame */
		if (a->visible) render_draw_actor(a);
		a->needRedraw = 0;
		animateCostume(a);
	}
}

int getActorFromPos(int x, int y) {
	int strip = x / 8;
	if (strip < 0 || strip > 255) return 0;
	for (int i = 1; i < NUM_ACTORS; i++) {
		Actor *a = &G.actors[i];
		if (!isInCurrentRoom(a) || !a->visible) continue;
		if ((a->usage[strip >> 3] >> (strip & 7) & 1) && !getClass(i, kObjectClassUntouchable) && y >= (int16_t)a->top && y <= (int16_t)a->bottom)
			return i;
	}
	return 0;
}

/* LOOM FIX (kEnhMinorBugFixes): Hetchel's double head (script_v5.cpp) */
void workaroundLoomHetchelDoubleHead(Actor *a, int act) {
	if (act != 11 && act != 12) return;
	int num = G.currentScript != 0xFF ? G.slot[G.currentScript].number : -1;
	if (num == 88 && G.roomResource == 34) {
		if (a->walkFrame == 6 && a->standFrame == 6) {
			a->talkStartFrame = a->talkStopFrame = 6;
		} else if (a->walkFrame == 2 && a->standFrame == 3 && act == 11) {
			a->talkStartFrame = 4;
			a->talkStopFrame = 5;
		}
	}
	if (num == 87 && G.roomResource >= 38 && G.roomResource <= 40) {
		if (a->walkFrame == 6 && a->standFrame == 6 && act == 12) a->talkStartFrame = a->talkStopFrame = 6;
	}
}
