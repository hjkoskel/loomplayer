/* loom64: actors: state, placement, walking, directions, animation, talking. Ported by hand from
 * loomrt src/actor.c (ScummVM engines/scumm/actor.cpp, Actor / Actor_v3 paths) to C89. Drawing is
 * the platform's (processActors only animates). GPLv2+. */
#include <stddef.h>
#include <string.h>
#ifndef __CC65__
#include <stdlib.h>
#endif

#include "engine.h"
#include "gfx.h"
#include "fatal.h"

static int iabs(int v) { return v < 0 ? -v : v; }

/* (d + 360) % 360 with C's remainder, as loomrt computes it */
static int dir360(int d) {
	d += 360;
	return d >= 0 ? d % 360 : -(-d % 360);
}

u8 isValidActor(int id) { return id >= 0 && id < NUM_ACTORS; }

Actor *derefActor(int id) {
	if (!isValidActor(id)) {
		vm_fatal(F_ACTOR);
		return 0;
	}
	return &G.actors[id];
}

Actor *derefActorSafe(int id) {
	if (!isValidActor(id)) return 0;
	return &G.actors[id];
}

#ifndef __CC65__ /* (src/engine/vars.s) */
u8 newDirToOldDir(int dir) {
	if (dir >= 71 && dir <= 109) return 1;
	if (dir >= 109 && dir <= 251) return 2;
	if (dir >= 251 && dir <= 289) return 0;
	return 3;
}
#endif

int oldDirToNewDir(u8 dir) {
	static const int conv[4] = { 270, 90, 180, 0 };
	if (dir > 3) { vm_fatal(F_ACTOR); return 0; }
	return conv[dir];
}

void setTalkingActor(u8 i) { VAR(VAR_TALK_ACTOR) = i; }

void stopActorMoving(Actor *a) {
	if (a->walkScript) stopScript(a->walkScript);
	a->moving = 0;
}

static u8 calcMovementFactor(Actor *a, const Point16 *next);

void setActorWalkSpeed(Actor *a, u16 sx, u16 sy) {
	if (sx == a->speedx && sy == a->speedy) return;
	a->speedx = sx;
	a->speedy = sy;
	if (a->moving) calcMovementFactor(a, &a->walk.next);
}

void initActor(Actor *a, s8 mode) {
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
		a->stepX = 1; /* Actor_v3 */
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
	a->scaley = a->scalex = 0xFF;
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
	clearClassData(a->number);
}

void actors_init(void) {
	u8 i;
	for (i = 0; i < NUM_ACTORS; i++) {
		memset(&G.actors[i], 0, sizeof(Actor));
		G.actors[i].number = i;
		initActor(&G.actors[i], -1);
	}
}

void startAnimActor(Actor *a, u8 f) {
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
		costumeDecodeData(a, f, 0xFFFF);
		a->frame = f;
	}
}

void setDirection(Actor *a, int direction) {
	u16 aMask, vald;
	u8 i;
	direction = dir360(direction);
	if (a->facing == direction) return;
	a->facing = direction;
	if (a->costume == 0) return;
	if (!isInCurrentRoom(a)) return;
	aMask = 0x8000;
	for (i = 0; i < NUM_LIMBS; i++, aMask >>= 1) {
		vald = a->cost.frame[i];
		if (vald == 0xFF) continue;
		if ((vald & 3) == newDirToOldDir(a->facing)) continue; /* version > 2 */
		vald >>= 2;
		costumeDecodeData(a, (u8)vald, aMask);
	}
	a->needRedraw = 1;
}

void turnToDirection(Actor *a, int newdir) {
	if (newdir == -1 || a->ignoreTurns) return;
	a->targetFacing = newdir;
	a->moving = MF_TURN; /* version 3..6 */
}

void faceToObject(Actor *a, u16 obj) {
	int x2, y2, width;
	u8 dir;
	if (!isInCurrentRoom(a)) return;
	if (getObjectOrActorXY(obj, &x2, &y2) == -1) return;
	getObjectOrActorWidth(obj, &width);
	dir = (a->x < x2) ? 1 : 0;
	if (iabs(a->x - x2) < width / 2) dir = (a->y > y2) ? 3 : 2;
	turnToDirection(a, oldDirToNewDir(dir));
}

void animateActor(Actor *a, u8 anim) {
	u8 chore = anim >> 2;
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

/* (not in adjustXYToBeInBox: its bank on the C64 has no room for getClass, which few boxes ask) */
static u8 actorIsPlayer(const Actor *a) { return getClass(a->number, kObjectClassPlayer); }

void adjustXYToBeInBox(Actor *a, int dstX, int dstY, int *outX, int *outY, u8 *outBox) {
	static const u8 thresholdTable[] = { 30, 80, 0 };
	static BoxCoords bc;
	static Point16 dst, tmp, abr;
	static u16 bestDist, tmpDist;
	static u8 abrBox, bestBox, t, threshold, box, where;

	abrBox = INVALID_BOX;
	dst.x = dstX;
	dst.y = dstY;
	if (a->ignoreBoxes) {
		abr = dst;
		goto done;
	}
	/* isOldSystem (version <= 4): start from the last valid position */
	abr.x = a->lastValidX;
	abr.y = a->lastValidY;
	for (t = 0; t < 3; t++) {
		threshold = thresholdTable[t];
		box = getNumBoxes();
		if (box == 0) goto done; /* firstValidBox = 0 for GF_SMALL_HEADER */
		bestDist = 0xFFFF;
		bestBox = INVALID_BOX;
		while (box--) {
			where = getBoxFlags(box);
			if ((where & 0x80) && (!(where & 0x20) || actorIsPlayer(a))) continue;
			getBoxCoordinates(box, &bc);
			where = boxTest(&bc, dst.x, dst.y, threshold);
			if (where == 0 && threshold) continue; /* inBoxQuickReject */
			if (where == 2) { /* checkXYInBoxBounds */
				abr = dst;
				abrBox = box;
				goto valid;
			}
			closestPtsOnBox(&bc, &dst, &tmp, &tmpDist, 1);
			if (tmpDist < bestDist) {
				abr = tmp;
				bestDist = tmpDist;
				bestBox = box;
				if (tmpDist == 0) break;
			}
		}
		if (bestBox != INVALID_BOX) {
			a->lastValidX = abr.x;
			a->lastValidY = abr.y;
		}
		if (threshold == 0 || (u16)threshold * threshold >= bestDist) {
			abrBox = bestBox;
			goto done;
		}
	}
	goto done;
valid:
	a->lastValidX = abr.x;
	a->lastValidY = abr.y;
done:
	*outX = abr.x;
	*outY = abr.y;
	*outBox = abrBox;
}

static void setBox(Actor *a, u8 box) {
	a->walkbox = box;
	a->scalex = a->scaley = 0xFF; /* Actor_v3::setupActorScale */
}

void adjustActorPos(Actor *a) {
	int x, y;
	u8 box;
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
		if (getBoxFlags(a->walkbox) & 7) turnToDirection(a, a->facing);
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
	u8 i;
	for (i = 1; i < NUM_ACTORS; i++)
		if (isInCurrentRoom(&G.actors[i])) showActor(&G.actors[i]);
}

void putActor(Actor *a, int dstX, int dstY, u8 newRoom) {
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

void setActorCostume(Actor *a, u8 c) {
	u8 i;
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
	for (i = 0; i < 16; i++) a->palette[i] = i; /* GF_OLD_BUNDLE */
}

void setActorPalette(Actor *a, u8 idx, u8 val) {
	if (idx < sizeof(a->palette)) a->palette[idx] = val;
	a->needRedraw = 1;
}

void setElevation(Actor *a, int elev) {
	if (a->elevation != elev) {
		a->elevation = elev;
		a->needRedraw = 1;
	}
}

void classChanged(Actor *a, u8 cls, u8 set) {
	if (cls == kObjectClassAlwaysClip) a->forceClip = set;
	if (cls == kObjectClassIgnoreBoxes) a->ignoreBoxes = set;
}

static vint args[NUM_SCRIPT_LOCAL]; /* parameter lists built here (loomrt: on the stack) */

void runActorTalkScript(Actor *a, u8 f) {
	if (!getTalkingActor() || a->room != G.currentRoom || a->frame == f) return;
	if (a->talkScript) {
		memset(args, 0, sizeof(args));
		args[1] = f;
		args[0] = a->number;
		runScript(a->talkScript, 1, 0, args);
	} else {
		startAnimActor(a, f);
	}
}

/* ---- walking (Actor_v3) ---- */

#define PT_EQ(px, py, p) ((px) == (p).x && (py) == (p).y)

/* The walk's step (actorWalkStep, each tick of a leg) and what it calls each time are in one overlay bank
 * on the C64 (src/game/overlays.extra walkstep), with these here, not calls: each call would copy in
 * another bank and this one again (a step was about 27,000 cycles, mostly that). The PC build checks
 * each against the call. */
/* getBoxFlags(box) (boxes.c: box_index, then the flags; out of range: its call, for its fatal error) */
static u8 walk_box_flags(u8 box) {
	u8 b = box;
	if (!G.boxesSize || box == INVALID_BOX) return 0;
	if (G.boxes[0] == b) b--; /* (version <= 4 quirk) */
	if (b >= G.boxes[0]) return getBoxFlags(box); /* (its fatal error) */
	return G.boxFlags[b];
}
/* getClass(actor, kObjectClassXFlip / YFlip): classes 19 and 18 after the remap, actorClass bits 2 and 1
 * (object.c class_bit) */
#define WALK_XFLIP(n) (G.actorClass[n] & 4)
#define WALK_YFLIP(n) (G.actorClass[n] & 2)

/* Actor::remapDirection for version 3 (no _extraBoxFlags in v3 scripts) */
static int remapDirection(Actor *a, int dir, u8 is_walking) {
	u8 flags, flipX, flipY;
#ifndef __CC65__ /* (the PC build's checks of the inline forms) */
	if (walk_box_flags(a->walkbox) != getBoxFlags(a->walkbox) ||
	    !WALK_XFLIP(a->number) != !getClass(a->number, kObjectClassXFlip) ||
	    !WALK_YFLIP(a->number) != !getClass(a->number, kObjectClassYFlip))
		abort();
#endif
	if (a->walkbox != INVALID_BOX) {
		flags = walk_box_flags(a->walkbox);
		flipX = a->walk.deltaXFactor > 0;
		flipY = a->walk.deltaYFactor > 0;
		if ((flags & 0x08) || WALK_XFLIP(a->number)) {
			dir = 360 - dir;
			flipX = !flipX;
		}
		if ((flags & 0x10) || WALK_YFLIP(a->number)) {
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
		if (WALK_XFLIP(a->number)) dir = 360 - dir;
		if (WALK_YFLIP(a->number)) dir = 180 - dir;
	}
	dir += 360; /* (dir360, here) */
	dir = dir >= 0 ? dir % 360 : -(-dir % 360);
	return dir | 0x400;
}

/* (actorTurnInterpolateTable[new | old << 2] = 0, 2, 2, 3, 2, 1, 2, 3, 0, 1, 2, 1, 0, 1, 0, 3: each old
 * direction's row 2 bits an entry in a byte, then oldDirToNewDir: 270, 90, 180, 0; as code, not tables: a
 * static const is resident on the C64, in RODATA) */
static int updateActorDirection(Actor *a, u8 is_walking) {
	u8 row, t;
	int dir = remapDirection(a, a->targetFacing, is_walking);
	if (dir & 0x400) {
#ifndef __CC65__
		static const u8 actorTurnInterpolateTable[] = { 0, 2, 2, 3, 2, 1, 2, 3, 0, 1, 2, 1, 0, 1, 0, 3 };
		int want = oldDirToNewDir(actorTurnInterpolateTable[newDirToOldDir(dir & 0x3ff) | (newDirToOldDir(a->facing) << 2)]);
#endif
		t = newDirToOldDir(a->facing);
		if (t == 0) row = 0xE8;
		else if (t == 1) row = 0xE6;
		else if (t == 2) row = 0x64;
		else row = 0xC4;
		for (t = newDirToOldDir(dir & 0x3ff); t; t--) row >>= 2; /* (a loop: a shift by a variable links cc65's
		                                                          * shift helpers, resident) */
		t = row & 3;
		if (t == 0) dir = 270;
		else if (t == 1) dir = 90;
		else if (t == 2) dir = 180;
		else dir = 0;
#ifndef __CC65__ /* (the PC build's check) */
		if (dir != want) abort();
#endif
	}
	return dir;
}

static void startWalkAnim(Actor *a, u8 cmd, int angle) {
	if (angle == -1) angle = a->facing;
	if (a->walkScript) {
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

static Actor *asT; /* (actors_sort's first actor; also the walk step's actor, ws_dir, ws_snap, ws_end) */
#ifdef __CC65__
/* The walk's step in assembly (the C under #else is the PC build's): the same int arithmetic, wrapping as
 * cc65's does. The actor in asT. */
#define WS_A(f) ((u8)offsetof(Actor, f))
#define WS_W(f) ((u8)(offsetof(Actor, walk) + offsetof(WalkData, f)))
#pragma optimize(push, off)
/* updateActorDirection(asT, 1); 0x7FFF: the C's to do (a box out of range: its fatal error; an angle
 * below -360) */
/* (ws_dir's, ws_snap's and ws_end's subroutines: functions, as cc65's inline assembly calls no label) */
/* the int at y - 1, y in ptr1's actor: > 0: A 1, else 0 */
static void ws_pos(void) {
	__asm__("lda (ptr1),y");
	__asm__("bmi %g", wp_z);
	__asm__("dey");
	__asm__("ora (ptr1),y");
	__asm__("beq %g", wp_r);
	__asm__("lda #1");
wp_r:
	__asm__("rts");
wp_z:
	__asm__("lda #0");
}
/* newDirToOldDir(A + 256 X) in A */
static void ws_old(void) {
	__asm__("cpx #0");
	__asm__("bne %g", wo_h);
	__asm__("cmp #71");
	__asm__("bcc %g", wo_3);
	__asm__("cmp #110");
	__asm__("bcc %g", wo_1);
	__asm__("cmp #252");
	__asm__("bcc %g", wo_2);
	__asm__("lda #0");
	__asm__("rts");
wo_h:
	__asm__("cpx #1");
	__asm__("bne %g", wo_3);
	__asm__("cmp #34");
	__asm__("bcs %g", wo_3);
	__asm__("lda #0");
	__asm__("rts");
wo_1:
	__asm__("lda #1");
	__asm__("rts");
wo_2:
	__asm__("lda #2");
	__asm__("rts");
wo_3:
	__asm__("lda #3");
}
/* the snap of one axis: the position at tmp3, the point at tmp4, the step at y: next - step <= pos &&
 * next + step >= pos: pos = next */
static void ws_snax(void) {
	__asm__("lda (ptr1),y");
	__asm__("sta ptr3");
	__asm__("iny");
	__asm__("lda (ptr1),y");
	__asm__("sta ptr3+1");
	__asm__("ldy tmp4");
	__asm__("lda (ptr1),y");
	__asm__("sta tmp1");
	__asm__("iny");
	__asm__("lda (ptr1),y");
	__asm__("sta tmp2");
	/* ptr2 = next - step; pos < it: no */
	__asm__("sec");
	__asm__("lda tmp1");
	__asm__("sbc ptr3");
	__asm__("sta ptr2");
	__asm__("lda tmp2");
	__asm__("sbc ptr3+1");
	__asm__("sta ptr2+1");
	__asm__("ldy tmp3");
	__asm__("lda (ptr1),y");
	__asm__("cmp ptr2");
	__asm__("iny");
	__asm__("lda (ptr1),y");
	__asm__("sbc ptr2+1");
	__asm__("bvc %g", sn_v1);
	__asm__("eor #$80");
sn_v1:
	__asm__("bmi %g", sn_no);
	/* ptr2 = next + step; it < pos: no */
	__asm__("clc");
	__asm__("lda tmp1");
	__asm__("adc ptr3");
	__asm__("sta ptr2");
	__asm__("lda tmp2");
	__asm__("adc ptr3+1");
	__asm__("sta ptr2+1");
	__asm__("ldy tmp3");
	__asm__("lda ptr2");
	__asm__("cmp (ptr1),y");
	__asm__("iny");
	__asm__("lda ptr2+1");
	__asm__("sbc (ptr1),y");
	__asm__("bvc %g", sn_v2);
	__asm__("eor #$80");
sn_v2:
	__asm__("bmi %g", sn_no);
	__asm__("lda tmp2");
	__asm__("sta (ptr1),y");
	__asm__("dey");
	__asm__("lda tmp1");
	__asm__("sta (ptr1),y");
sn_no:
	;
}
/* one axis' advance: frac (tmp3) += add (tmp4); frac >= stepThreshold: pos (sreg) += delta (ptr3)
 * unless at next (sreg+1), frac -= stepThreshold */
static void ws_enax(void) {
	__asm__("ldy tmp3");
	__asm__("lda (ptr1),y");
	__asm__("ldy tmp4");
	__asm__("clc");
	__asm__("adc (ptr1),y");
	__asm__("sta tmp1");
	__asm__("ldy tmp3");
	__asm__("iny");
	__asm__("lda (ptr1),y");
	__asm__("ldy tmp4");
	__asm__("iny");
	__asm__("adc (ptr1),y");
	__asm__("sta tmp2");
	__asm__("ldy #%b", WS_A(stepThreshold));
	__asm__("lda tmp1");
	__asm__("cmp (ptr1),y");
	__asm__("iny");
	__asm__("lda tmp2");
	__asm__("sbc (ptr1),y");
	__asm__("bcc %g", en_st);
	__asm__("ldy sreg");
	__asm__("lda (ptr1),y");
	__asm__("ldy sreg+1");
	__asm__("cmp (ptr1),y");
	__asm__("bne %g", en_mv);
	__asm__("ldy sreg");
	__asm__("iny");
	__asm__("lda (ptr1),y");
	__asm__("ldy sreg+1");
	__asm__("iny");
	__asm__("cmp (ptr1),y");
	__asm__("beq %g", en_sub);
en_mv:
	__asm__("ldy sreg");
	__asm__("lda (ptr1),y");
	__asm__("ldy ptr3");
	__asm__("clc");
	__asm__("adc (ptr1),y");
	__asm__("ldy sreg");
	__asm__("sta (ptr1),y");
	__asm__("iny");
	__asm__("lda (ptr1),y");
	__asm__("ldy ptr3");
	__asm__("iny");
	__asm__("adc (ptr1),y");
	__asm__("ldy sreg");
	__asm__("iny");
	__asm__("sta (ptr1),y");
en_sub:
	__asm__("ldy #%b", WS_A(stepThreshold));
	__asm__("sec");
	__asm__("lda tmp1");
	__asm__("sbc (ptr1),y");
	__asm__("sta tmp1");
	__asm__("iny");
	__asm__("lda tmp2");
	__asm__("sbc (ptr1),y");
	__asm__("sta tmp2");
en_st:
	__asm__("ldy tmp3");
	__asm__("lda tmp1");
	__asm__("sta (ptr1),y");
	__asm__("iny");
	__asm__("lda tmp2");
	__asm__("sta (ptr1),y");
}
static int ws_dir(void) {
	__asm__("lda %v", asT);
	__asm__("sta ptr1");
	__asm__("lda %v+1", asT);
	__asm__("sta ptr1+1");
	/* tmp3 the actor's classes; tmp1, tmp2 dir (targetFacing) */
	__asm__("ldy #%b", WS_A(number));
	__asm__("lda (ptr1),y");
	__asm__("tax");
	__asm__("lda %v+%w,x", G, (unsigned)offsetof(Engine, actorClass));
	__asm__("sta tmp3");
	__asm__("ldy #%b", WS_A(targetFacing));
	__asm__("lda (ptr1),y");
	__asm__("sta tmp1");
	__asm__("iny");
	__asm__("lda (ptr1),y");
	__asm__("sta tmp2");
	/* tmp4 the box's flags (walk_box_flags; no box: 0, and the class flips alone as the C's else) */
	__asm__("ldy #%b", WS_A(walkbox));
	__asm__("lda (ptr1),y");
	__asm__("cmp #$FF");
	__asm__("beq %g", wd_f0);
	__asm__("sta tmp4");
	__asm__("lda %v+%w", G, (unsigned)offsetof(Engine, boxesSize));
	__asm__("ora %v+%w", G, (unsigned)offsetof(Engine, boxesSize) + 1);
	__asm__("beq %g", wd_f0);
	__asm__("lda %v+%w", G, (unsigned)offsetof(Engine, boxes));
	__asm__("sta ptr2");
	__asm__("lda %v+%w", G, (unsigned)offsetof(Engine, boxes) + 1);
	__asm__("sta ptr2+1");
	__asm__("ldy #0");
	__asm__("lda (ptr2),y");
	__asm__("cmp tmp4");
	__asm__("bne %g", wd_b1);
	__asm__("dec tmp4");
wd_b1:
	__asm__("lda tmp4");
	__asm__("cmp (ptr2),y");
	__asm__("bcc %g", wd_b2);
	__asm__("jmp %g", wd_fb);
wd_b2:
	__asm__("ldx tmp4");
	__asm__("lda %v+%w,x", G, (unsigned)offsetof(Engine, boxFlags));
	__asm__("jmp %g", wd_fl);
wd_f0:
	__asm__("lda #0");
wd_fl:
	__asm__("sta tmp4");
	/* the flips: ptr3, ptr3+1 whether x, y were (flipX, flipY are then the deltas' signs xor them) */
	__asm__("lda #0");
	__asm__("sta ptr3");
	__asm__("sta ptr3+1");
	__asm__("lda tmp4");
	__asm__("and #8");
	__asm__("bne %g", wd_xf);
	__asm__("lda tmp3");
	__asm__("and #4");
	__asm__("beq %g", wd_nx);
wd_xf:
	__asm__("sec");
	__asm__("lda #<360");
	__asm__("sbc tmp1");
	__asm__("sta tmp1");
	__asm__("lda #>360");
	__asm__("sbc tmp2");
	__asm__("sta tmp2");
	__asm__("inc ptr3");
wd_nx:
	__asm__("lda tmp4");
	__asm__("and #$10");
	__asm__("bne %g", wd_yf);
	__asm__("lda tmp3");
	__asm__("and #2");
	__asm__("beq %g", wd_ny);
wd_yf:
	__asm__("sec");
	__asm__("lda #<180");
	__asm__("sbc tmp1");
	__asm__("sta tmp1");
	__asm__("lda #>180");
	__asm__("sbc tmp2");
	__asm__("sta tmp2");
	__asm__("inc ptr3+1");
wd_ny:
	__asm__("lda tmp4");
	__asm__("and #7");
	__asm__("beq %g", wd_mod);
	__asm__("cmp #7");
	__asm__("beq %g", wd_mod);
	__asm__("cmp #1");
	__asm__("bne %g", wd_c2);
	/* 1 (walking): flipX ? 90 : 270 */
	__asm__("ldy #%b", (u8)(WS_W(deltaXFactor) + 1));
	__asm__("jsr %v", ws_pos);
	__asm__("eor ptr3");
	__asm__("beq %g", wd_270);
	__asm__("bne %g", wd_90);
wd_c2:
	__asm__("cmp #2");
	__asm__("bne %g", wd_c3);
	/* 2 (walking): flipY ? 180 : 0 */
	__asm__("ldy #%b", (u8)(WS_W(deltaYFactor) + 1));
	__asm__("jsr %v", ws_pos);
	__asm__("eor ptr3+1");
	__asm__("beq %g", wd_0);
	__asm__("bne %g", wd_180);
wd_c3:
	__asm__("cmp #3");
	__asm__("beq %g", wd_270);
	__asm__("cmp #4");
	__asm__("beq %g", wd_90);
	__asm__("cmp #5");
	__asm__("beq %g", wd_0);
wd_180:
	__asm__("lda #180");
	__asm__("ldx #0");
	__asm__("rts");
wd_270:
	__asm__("lda #<270");
	__asm__("ldx #>270");
	__asm__("rts");
wd_90:
	__asm__("lda #90");
	__asm__("ldx #0");
	__asm__("rts");
wd_0:
	__asm__("lda #0");
	__asm__("tax");
	__asm__("rts");
wd_fb:
	__asm__("lda #$FF");
	__asm__("ldx #$7F");
	__asm__("rts");
wd_mod:
	/* dir360: dir + 360, then its remainder by 360 (a negative sum: the C's) */
	__asm__("clc");
	__asm__("lda tmp1");
	__asm__("adc #<360");
	__asm__("sta tmp1");
	__asm__("lda tmp2");
	__asm__("adc #>360");
	__asm__("sta tmp2");
	__asm__("bmi %g", wd_fb);
wd_m:
	__asm__("lda tmp1");
	__asm__("sec");
	__asm__("sbc #<360");
	__asm__("tax");
	__asm__("lda tmp2");
	__asm__("sbc #>360");
	__asm__("bcc %g", wd_md);
	__asm__("sta tmp2");
	__asm__("stx tmp1");
	__asm__("jmp %g", wd_m);
wd_md:
	/* the turn: actorTurnInterpolateTable[old(dir) | old(facing) << 2] (each old(facing)'s row 2 bits an
	 * entry, shifted by old(dir)), then oldDirToNewDir */
	__asm__("lda tmp1");
	__asm__("ldx tmp2");
	__asm__("jsr %v", ws_old);
	__asm__("sta tmp4");
	__asm__("ldy #%b", (u8)(WS_A(facing) + 1));
	__asm__("lda (ptr1),y");
	__asm__("tax");
	__asm__("dey");
	__asm__("lda (ptr1),y");
	__asm__("jsr %v", ws_old);
	__asm__("ldx #$E8");
	__asm__("cmp #0");
	__asm__("beq %g", wd_r);
	__asm__("ldx #$E6");
	__asm__("cmp #1");
	__asm__("beq %g", wd_r);
	__asm__("ldx #$64");
	__asm__("cmp #2");
	__asm__("beq %g", wd_r);
	__asm__("ldx #$C4");
wd_r:
	__asm__("stx tmp3");
	__asm__("ldx tmp4");
	__asm__("beq %g", wd_rs);
wd_rl:
	__asm__("lsr tmp3");
	__asm__("lsr tmp3");
	__asm__("dex");
	__asm__("bne %g", wd_rl);
wd_rs:
	__asm__("lda tmp3");
	__asm__("and #3");
	__asm__("beq %g", wd_270);
	__asm__("cmp #2");
	__asm__("bcc %g", wd_90);
	__asm__("beq %g", wd_180);
	__asm__("jmp %g", wd_0);
	return __AX__;
}
/* a step's snap: x to next.x if within stepX of it, y to next.y within speedy */
static void ws_snap(void) {
	__asm__("lda %v", asT);
	__asm__("sta ptr1");
	__asm__("lda %v+1", asT);
	__asm__("sta ptr1+1");
	__asm__("lda #%b", WS_A(x));
	__asm__("sta tmp3");
	__asm__("lda #%b", WS_W(next));
	__asm__("sta tmp4");
	__asm__("ldy #%b", WS_A(stepX));
	__asm__("jsr %v", ws_snax);
	__asm__("lda #%b", WS_A(y));
	__asm__("sta tmp3");
	__asm__("lda #%b", (u8)(WS_W(next) + 2));
	__asm__("sta tmp4");
	__asm__("ldy #%b", WS_A(speedy));
	__asm__("jmp %v", ws_snax);
}
/* a step's end: at next, the leg ended (0); else x, y advanced by their fractions (1) */
static u8 ws_end(void) {
	__asm__("lda %v", asT);
	__asm__("sta ptr1");
	__asm__("lda %v+1", asT);
	__asm__("sta ptr1+1");
	__asm__("ldx #3");
	__asm__("ldy #%b", (u8)(WS_A(x) + 3));
en_eq:
	/* (x, y and next.x, next.y: both 4 bytes, in the same order) */
	__asm__("lda (ptr1),y");
	__asm__("sta tmp1");
	__asm__("tya");
	__asm__("clc");
	__asm__("adc #%b", (u8)(WS_W(next) - WS_A(x)));
	__asm__("tay");
	__asm__("lda (ptr1),y");
	__asm__("cmp tmp1");
	__asm__("bne %g", en_go);
	__asm__("tya");
	__asm__("sec");
	__asm__("sbc #%b", (u8)(WS_W(next) - WS_A(x) + 1));
	__asm__("tay");
	__asm__("dex");
	__asm__("bpl %g", en_eq);
	__asm__("ldy #%b", WS_A(moving));
	__asm__("lda (ptr1),y");
	__asm__("and #%b", (u8)~MF_IN_LEG);
	__asm__("sta (ptr1),y");
	__asm__("lda #0");
	__asm__("tax");
	__asm__("rts");
en_go:
	__asm__("lda #%b", WS_W(xfrac));
	__asm__("sta tmp3");
	__asm__("lda #%b", WS_W(xAdd));
	__asm__("sta tmp4");
	__asm__("lda #%b", WS_A(x));
	__asm__("sta sreg");
	__asm__("lda #%b", WS_W(next));
	__asm__("sta sreg+1");
	__asm__("lda #%b", WS_W(deltaXFactor));
	__asm__("sta ptr3");
	__asm__("jsr %v", ws_enax);
	__asm__("lda #%b", WS_W(yfrac));
	__asm__("sta tmp3");
	__asm__("lda #%b", WS_W(yAdd));
	__asm__("sta tmp4");
	__asm__("lda #%b", WS_A(y));
	__asm__("sta sreg");
	__asm__("lda #%b", (u8)(WS_W(next) + 2));
	__asm__("sta sreg+1");
	__asm__("lda #%b", WS_W(deltaYFactor));
	__asm__("sta ptr3");
	__asm__("jsr %v", ws_enax);
	__asm__("lda #1");
	__asm__("ldx #0");
	__asm__("rts");
	return (u8)__AX__;
}
#pragma optimize(pop)
#endif

static u8 actorWalkStep(Actor *a) {
	int nextFacing;
	a->needRedraw = 1;
#ifdef __CC65__
	asT = a;
	nextFacing = ws_dir();
	if (nextFacing == 0x7FFF) nextFacing = updateActorDirection(a, 1);
#else
	nextFacing = updateActorDirection(a, 1);
#endif
	if (!(a->moving & MF_IN_LEG) || a->facing != nextFacing) {
		if (a->walkFrame != a->frame || a->facing != nextFacing) startWalkAnim(a, 1, nextFacing);
		a->moving |= MF_IN_LEG;
		return 1;
	}
#ifdef __CC65__
	ws_snap();
	if (a->walkbox != a->walk.curbox && checkXYInBoxBounds(a->walk.curbox, a->x, a->y)) setBox(a, a->walk.curbox);
	return ws_end();
#else
	if (a->walk.next.x - (int)a->stepX <= a->x && a->walk.next.x + (int)a->stepX >= a->x) a->x = a->walk.next.x;
	if (a->walk.next.y - (int)a->speedy <= a->y && a->walk.next.y + (int)a->speedy >= a->y) a->y = a->walk.next.y;

	if (a->walkbox != a->walk.curbox && checkXYInBoxBounds(a->walk.curbox, a->x, a->y)) setBox(a, a->walk.curbox);

	if (PT_EQ(a->x, a->y, a->walk.next)) {
		a->moving &= ~MF_IN_LEG;
		return 0;
	}
	a->walk.xfrac = a->walk.xfrac + a->walk.xAdd;
	if (a->walk.xfrac >= a->stepThreshold) {
		if (a->x != a->walk.next.x) a->x += a->walk.deltaXFactor;
		a->walk.xfrac = a->walk.xfrac - a->stepThreshold;
	}
	a->walk.yfrac = a->walk.yfrac + a->walk.yAdd;
	if (a->walk.yfrac >= a->stepThreshold) {
		if (a->y != a->walk.next.y) a->y += a->walk.deltaYFactor;
		a->walk.yfrac = a->walk.yfrac - a->stepThreshold;
	}
	return 1;
#endif
}

static u8 calcMovementFactor(Actor *a, const Point16 *nextp) {
	Point16 next;
	int diffX, diffY, adx, ady, deltaXFactor, deltaYFactor;
	u16 t1, t2;
	next = *nextp; /* (it may be the actor's own walk.next) */
	if (PT_EQ(a->x, a->y, next)) return 0;
	diffX = next.x - a->x;
	diffY = next.y - a->y;
	adx = iabs(diffX);
	ady = iabs(diffY);
	/* version 3 */
	if (!(a->moving & MF_LAST_LEG) && (int)a->speedx > adx && (int)a->speedy > ady) return 0;
	/* (no ?: stored through a pointer here: tools/cc65lint.py) */
	if (((ady / (int)a->speedy) >> 1) > (adx / (int)a->speedx)) a->stepX = a->speedy + 1;
	else a->stepX = a->speedx;
	t1 = (u16)ady / a->speedy;
	t2 = (u16)adx / a->stepX;
	if (t1 > t2) a->stepThreshold = t1;
	else a->stepThreshold = t2;
	deltaXFactor = (int)a->stepX;
	deltaYFactor = (int)a->speedy;
	if (diffX < 0) deltaXFactor = -deltaXFactor;
	if (diffY < 0) deltaYFactor = -deltaYFactor;
	t1 = 0, t2 = 0;
	if (deltaXFactor) t1 = (u16)(diffX / deltaXFactor);
	if (deltaYFactor) t2 = (u16)(diffY / deltaYFactor);
	a->walk.xfrac = a->walk.xAdd = t1;
	a->walk.yfrac = a->walk.yAdd = t2;
	a->walk.cur.x = a->x;
	a->walk.cur.y = a->y;
	a->walk.next = next;
	a->walk.deltaXFactor = deltaXFactor;
	a->walk.deltaYFactor = deltaYFactor;
	if (diffX >= 0) t1 = diffY >= 0 ? 1 : 0;
	else t1 = diffY >= 0 ? 2 : 3;
	a->walk.facing = (int)t1;
	/* _facingXYratio = 3 for version 3 */
	if (ady * 3 > adx) t1 = 3 - (diffY >= 0 ? 1 : 0);
	else t1 = diffX >= 0 ? 1 : 0;
	a->targetFacing = oldDirToNewDir((u8)t1);
	return actorWalkStep(a);
}

/* Actor_v3::findPathTowardsOld */
static void findPathTowardsOld(Actor *a, u8 box1, u8 box2, u8 finalBox, Point16 *p2, Point16 *p3) {
	static Point16 gateA[2], gateB[2];
	static BoxCoords b1, b2;
	Point16 pos;
	getBoxCoordinates(box1, &b1);
	getBoxCoordinates(box2, &b2);
	getGates(&b1, &b2, gateA, gateB);
	p2->x = 32000;
	p3->x = 32000;
	pos.x = a->x;
	pos.y = a->y;
	if (box2 == finalBox) {
		if (compareSlope(&pos, &a->walk.dest, &gateA[0]) != compareSlope(&pos, &a->walk.dest, &gateB[0]) &&
		    compareSlope(&pos, &a->walk.dest, &gateA[1]) != compareSlope(&pos, &a->walk.dest, &gateB[1]))
			return;
	}
	closestPtOnLine(&gateA[1], &gateB[1], &pos, p3);
	if (compareSlope(&pos, p3, &gateA[0]) == compareSlope(&pos, p3, &gateB[0])) closestPtOnLine(&gateA[0], &gateB[0], &pos, p2);
}

/* walkActor past a leg's step: the leg's end, the next leg (in a bank of its own on the C64: the step's
 * is full) */
static void walkActor_leg(Actor *a) {
	Point16 p2, p3;
	int new_dir, next_box;
	u16 guard;

	if (!(a->moving & MF_NEW_LEG)) {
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
			if (calcMovementFactor(a, &a->walk.point3)) {
				a->walk.point3.x = 32000;
				return;
			}
			a->walk.point3.x = 32000;
		}
		setBox(a, a->walk.curbox);
		a->moving &= MF_IN_LEG;
	}

	a->moving &= ~MF_NEW_LEG;
	for (guard = 0; guard < 256; guard++) {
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
		a->walk.curbox = (u8)next_box;
		findPathTowardsOld(a, a->walkbox, (u8)next_box, a->walk.destbox, &p2, &p3);
		if (p2.x == 32000 && p3.x == 32000) break;
		if (p2.x != 32000) {
			if (calcMovementFactor(a, &p2)) {
				a->walk.point3 = p3;
				return;
			}
		}
		if (calcMovementFactor(a, &p3)) return;
		setBox(a, a->walk.curbox);
	}
	a->moving |= MF_LAST_LEG;
	calcMovementFactor(a, &a->walk.dest);
}

static void walkActor(Actor *a) {
	if (!a->moving) return;
	if (!(a->moving & MF_NEW_LEG) && (a->moving & MF_IN_LEG) && actorWalkStep(a)) return;
	walkActor_leg(a);
}

void startWalkActor(Actor *a, int destX, int destY, int dir) {
	int ax = destX, ay = destY;
	u8 abox = INVALID_BOX; /* version <= 4 */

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
	a->walk.dest.x = ax;
	a->walk.dest.y = ay;
	a->walk.destbox = abox;
	a->walk.destdir = dir;
	a->walk.point3.x = 32000;
	a->walk.curbox = a->walkbox;
	a->moving = (a->moving & MF_IN_LEG) | MF_NEW_LEG;
}

void walkActorToActor(u8 actor, u8 toActor, u8 d) {
	Actor *a = derefActor(actor);
	Actor *to = derefActor(toActor);
	int x, y, dist = d;
	if (!a || !to) return;
	y = to->y;
	x = to->x;
	if (dist == 0xFF) {
		dist = (int)((long)a->scalex * a->width / 0xFF);
		dist += (int)((long)to->scalex * to->width / 0xFF) / 2;
	}
	if (x < a->x) x += dist;
	else x -= dist;
	startWalkActor(a, x, y, -1);
}

/* from the first actor that moves: the rest (walkActor's own test, here first: on the C64 a tick in which nobody
 * walks leaves the walk's bank out, and one in which some do copies it in once) */
static void walkActors_from(Actor *a) {
	for (; a < &G.actors[NUM_ACTORS]; a++) /* (stepped: no multiply) */
		if (isInCurrentRoom(a)) walkActor(a);
}

void walkActors(void) {
	Actor *a;
	for (a = &G.actors[1]; a < &G.actors[NUM_ACTORS]; a++)
		if (a->moving && isInCurrentRoom(a)) {
			walkActors_from(a);
			return;
		}
}

/* ---- processActors: drawing (render.c) and animation ---- */

static void animateCostume(Actor *a) {
	if (a->costume == 0) return;
	a->animProgress++;
	if (a->animProgress >= a->animSpeed) {
		a->animProgress = 0;
		if (costume_increaseAnims(a)) a->needRedraw = 1;
	}
}

static Actor *sorted[NUM_ACTORS];

/* (actors_sort's keys, count and actor: also its assembly's) */
static s16 asK[NUM_ACTORS];
static u8 asN;
#ifdef __CC65__
typedef char actor_under_256[sizeof(Actor) < 256 ? 1 : -1]; /* (as_sort steps by a byte) */
static u8 asOk;
/* actors_sort's usual case in assembly: no actor in the room with a layer (16-bit keys) */
#pragma optimize(push, off)
static void as_sort(void) {
	/* actors_sort (the C under it): the actors in the room from asT (&G.actors[1]), their keys their y; */
	/* asOk 0 if one has a layer (then the C, with its long keys). The same exchange sort: the same swaps */
	__asm__("lda #0");
	__asm__("sta %v", asN);
	__asm__("sta %v", asOk);
	__asm__("lda %v", asT);
	__asm__("sta ptr1");
	__asm__("lda %v+1", asT);
	__asm__("sta ptr1+1");
	__asm__("lda #%b", (u8)(NUM_ACTORS - 1));
	__asm__("sta tmp1");
so_act:
	__asm__("ldy #%b", (u8)(offsetof(Actor, room)));
	__asm__("lda (ptr1),y");
	__asm__("cmp %v+%w", G, (unsigned)(offsetof(Engine, currentRoom)));
	__asm__("bne %g", so_anext);
	__asm__("ldy #%b", (u8)(offsetof(Actor, layer)));
	__asm__("lda (ptr1),y");
	__asm__("beq %g", so_a0);
	__asm__("jmp %g", so_done);
so_a0:
	__asm__("lda %v", asN);
	__asm__("asl a");
	__asm__("tax");
	__asm__("ldy #%b", (u8)(offsetof(Actor, y)));
	__asm__("lda (ptr1),y");
	__asm__("sta %v,x", asK);
	__asm__("iny");
	__asm__("lda (ptr1),y");
	__asm__("sta %v+1,x", asK);
	__asm__("lda ptr1");
	__asm__("sta %v,x", sorted);
	__asm__("lda ptr1+1");
	__asm__("sta %v+1,x", sorted);
	__asm__("inc %v", asN);
so_anext:
	__asm__("lda ptr1");
	__asm__("clc");
	__asm__("adc #%b", (u8)(sizeof(Actor)));
	__asm__("sta ptr1");
	__asm__("bcc %g", so_a1);
	__asm__("inc ptr1+1");
so_a1:
	__asm__("dec tmp1");
	__asm__("bne %g", so_act);
	/* the sort: j (tmp4) and i (y) as 2 * the index, n2 (tmp1); kj in tmp2, tmp3 */
	__asm__("lda %v", asN);
	__asm__("asl a");
	__asm__("sta tmp1");
	__asm__("lda #0");
	__asm__("sta tmp4");
so_j:
	__asm__("lda tmp4");
	__asm__("cmp tmp1");
	__asm__("bcs %g", so_sorted);
	__asm__("tax");
	__asm__("lda %v,x", asK);
	__asm__("sta tmp2");
	__asm__("lda %v+1,x", asK);
	__asm__("sta tmp3");
	__asm__("ldy #0");
so_i:
	__asm__("cpy tmp1");
	__asm__("bcs %g", so_jn);
	__asm__("lda tmp2");
	__asm__("cmp %v,y", asK);
	__asm__("lda tmp3");
	__asm__("sbc %v+1,y", asK);
	__asm__("bvc %g", so_v);
	__asm__("eor #$80");
so_v:
	__asm__("bpl %g", so_in);
	__asm__("ldx tmp4");
	__asm__("lda %v,y", sorted);
	__asm__("pha");
	__asm__("lda %v+1,y", sorted);
	__asm__("pha");
	__asm__("lda %v,x", sorted);
	__asm__("sta %v,y", sorted);
	__asm__("lda %v+1,x", sorted);
	__asm__("sta %v+1,y", sorted);
	__asm__("pla");
	__asm__("sta %v+1,x", sorted);
	__asm__("pla");
	__asm__("sta %v,x", sorted);
	__asm__("lda %v,y", asK);
	__asm__("pha");
	__asm__("lda %v+1,y", asK);
	__asm__("pha");
	__asm__("lda tmp2");
	__asm__("sta %v,y", asK);
	__asm__("lda tmp3");
	__asm__("sta %v+1,y", asK);
	__asm__("pla");
	__asm__("sta tmp3");
	__asm__("sta %v+1,x", asK);
	__asm__("pla");
	__asm__("sta tmp2");
	__asm__("sta %v,x", asK);
so_in:
	__asm__("iny");
	__asm__("iny");
	__asm__("jmp %g", so_i);
so_jn:
	__asm__("inc tmp4");
	__asm__("inc tmp4");
	__asm__("jmp %g", so_j);
so_sorted:
	__asm__("inc %v", asOk);
so_done:
	;
}
#pragma optimize(pop)
#endif

/* the actors in the room in drawing order (sorted): how many */
static u8 actors_sort_all(void) {
	static long key[NUM_ACTORS], tk;
	static s16 kj, ti;
	static u8 i, j, wide;
#define k16 asK
#define n asN
#define t asT
	n = 0, wide = 0;
	for (i = 1, t = &G.actors[1]; i < NUM_ACTORS; i++, t++) /* (stepped: no multiply) */
		if (isInCurrentRoom(t)) {
			k16[n] = t->y; /* (each actor's key once: it moves with it) */
			if (t->layer) { /* (a 32-bit multiply on the 6502: only when needed) */
				key[n] = t->y - t->layer * 2000L;
				if (key[n] < -32768L || key[n] > 32767L) wide = 1;
				k16[n] = (s16)key[n];
			}
			sorted[n++] = t;
		}
	/* the same (unstable) exchange sort as ScummVM: the drawing order. On 16-bit keys when all fit
	 * (always, in Loom: cc65 compares longs through its helpers), the same swaps. */
	if (!wide) {
		for (j = 0; j < n; ++j) {
			kj = k16[j];
			for (i = 0; i < n; ++i) {
				ti = k16[i];
				if (kj < ti) {
					t = sorted[i];
					sorted[i] = sorted[j], k16[i] = kj;
					sorted[j] = t, k16[j] = kj = ti;
				}
			}
		}
		return n;
	}
	for (i = 0; i < n; i++)
		key[i] = k16[i];
	for (i = 0; i < n; i++) /* (the keys again in full: k16 cut them) */
		if (sorted[i]->layer) key[i] = sorted[i]->y - sorted[i]->layer * 2000L;
	for (j = 0; j < n; ++j)
		for (i = 0; i < n; ++i)
			if (key[j] < key[i]) {
				t = sorted[i], tk = key[i];
				sorted[i] = sorted[j], key[i] = key[j];
				sorted[j] = t, key[j] = tk;
			}
	return n;
}
#undef k16
#undef n
#undef t

static void actors_animate(u8 n) {
	u8 k;
	for (k = 0; k < n; k++)
		if (sorted[k]->costume) animateCostume(sorted[k]);
}

/* each drawn (drawActorCostume; only in a tick that composes: gfx.h gfx_capSkip), then each animated,
 * where ScummVM does both to one actor, then the next: neither reads what the other changes of another actor. On the C64 this stays resident
 * (src/p4/overlays.extra): the sort, the drawing, the compose's replay of the calls and the animation
 * are each in their own overlay bank, and each returns here, where no bank is loaded again. */
#if defined(CTIME) && defined(__CC65__) /* (a measurement: src/gfx/compose.c cte) */
void __fastcall__ ce(u8 i);
#define CE(i) ce(i);
#else
#define CE(i)
#endif
/* (as_sort does all but the rare cases: the C above is in a bank of its own on the C64) */
static u8 actors_sort(void) {
#ifdef __CC65__
	asT = &G.actors[1];
	as_sort();
	if (asOk) return asN;
#endif
	return actors_sort_all();
}

void processActors(void) {
#if defined(CTIME) && defined(__CC65__)
	u8 n;
	CE(10)
	n = actors_sort();
	CE(11)
	if (!n) return;
	if (!gfx_capSkip) { /* (gfx.h: a tick that composes) */
		render_draw_actors(sorted, n);
		CE(12)
		gfx_actors_done();
	}
	CE(13)
	actors_animate(n);
	CE(14)
#else
	u8 n = actors_sort();
	if (!n) return;
	if (!gfx_capSkip) { /* (gfx.h: a tick that composes) */
		render_draw_actors(sorted, n);
		gfx_actors_done();
	}
	actors_animate(n);
#endif
}

u8 getActorFromPos(int x, int y) {
	int strip = x / 8;
	u8 i;
	const Actor *a;
	if (strip < 0 || strip > 200) return 0; /* (no strip past 200 is ever marked: costume.c markDirty) */
	for (i = 1, a = &G.actors[1]; i < NUM_ACTORS; i++, a++) {
		if (!isInCurrentRoom(a) || !a->visible) continue;
		if ((a->usage[strip >> 3] >> (strip & 7) & 1) && !getClass(i, kObjectClassUntouchable) &&
		    y >= (s16)a->top && y <= (s16)a->bottom)
			return i;
	}
	return 0;
}

/* LOOM FIX (kEnhMinorBugFixes): Hetchel's double head (script_v5.cpp) */
void workaroundLoomHetchelDoubleHead(Actor *a, u8 act) {
	int num;
	if (act != 11 && act != 12) return;
	num = G.currentScript != 0xFF ? (int)G.slot[G.currentScript].number : -1;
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
