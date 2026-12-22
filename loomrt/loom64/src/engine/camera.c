/* loom64: the camera. Ported by hand from loomrt src/camera.c (ScummVM engines/scumm/camera.cpp,
 * version < 7) to C89. GPLv2+. */
#include "engine.h"

static int iabs(int v) { return v < 0 ? -v : v; }

void cameraMoved(void) {
	if (G.camera.curX < SCREEN_W / 2)
		G.camera.curX = SCREEN_W / 2;
	else if (G.camera.curX > G.roomWidth - SCREEN_W / 2)
		G.camera.curX = G.roomWidth - SCREEN_W / 2;
	G.screenStartStrip = G.camera.curX / 8 - (SCREEN_W / 8) / 2;
	G.screenEndStrip = G.screenStartStrip + (SCREEN_W / 8) - 1;
	G.screenTop = G.camera.curY - (SCREEN_H / 2);
}

void setCameraAt(int pos_x, int pos_y) {
	(void)pos_y;
	if (G.camera.mode != CAM_FOLLOW || iabs(pos_x - G.camera.curX) > SCREEN_W / 2) G.camera.curX = pos_x;
	G.camera.destX = pos_x;
	if (G.camera.curX < VAR(VAR_CAMERA_MIN_X)) G.camera.curX = (int)VAR(VAR_CAMERA_MIN_X);
	if (G.camera.curX > VAR(VAR_CAMERA_MAX_X)) G.camera.curX = (int)VAR(VAR_CAMERA_MAX_X);
	/* VAR_SCROLL_SCRIPT does not exist before v4 */
}

void setCameraAtEx(int at) {
	G.camera.mode = CAM_NORMAL;
	G.camera.curX = at;
	setCameraAt(at, 0);
	G.camera.movingToActor = 0;
}

void setCameraFollows(Actor *a) {
	int t;
	u8 i;
	Actor *b;
	G.camera.mode = CAM_FOLLOW;
	G.camera.follows = a->number;
	if (!isInCurrentRoom(a)) {
		startScene(a->room);
		G.camera.mode = CAM_FOLLOW;
		G.camera.curX = a->x;
		setCameraAt(G.camera.curX, 0);
	}
	t = a->x / 8 - G.screenStartStrip;
	if (t < G.camera.leftTrigger || t > G.camera.rightTrigger) setCameraAt(a->x, 0);
	for (i = 1, b = &G.actors[1]; i < NUM_ACTORS; i++, b++) /* (stepped: no multiply) */
		if (isInCurrentRoom(b)) b->needRedraw = 1;
	runInventoryScript(0);
}

#ifdef __CC65__
/* moveCamera is src/engine/camstill.s on the C64: it calls this C only when something changes (2 ticks in 100). The
 * Engine's layout it was written for */
#include <stddef.h>
#define CAM_OFF(f) (offsetof(Engine, camera.f) - offsetof(Engine, camera.curX))
typedef char camstill_offsets[offsetof(Engine, vars) == 0x38C && VAR_CAMERA_MIN_X == 17 && VAR_CAMERA_MAX_X == 18 &&
                              VAR_CAMERA_FAST_X == 26 && offsetof(Engine, roomWidth) == 0x12F9 &&
                              offsetof(Engine, screenStartStrip) == 0x13DA && offsetof(Engine, screenEndStrip) == 0x13DC &&
                              offsetof(Engine, screenTop) == 0x13DE && offsetof(Engine, camera.curX) == 0x13E4 &&
                              CAM_OFF(curY) == 2 && CAM_OFF(destX) == 4 && CAM_OFF(leftTrigger) == 12 &&
                              CAM_OFF(rightTrigger) == 14 && CAM_OFF(mode) == 16 && CAM_OFF(follows) == 17 &&
                              CAM_OFF(movingToActor) == 18 && CAM_FOLLOW == 2 && offsetof(Engine, actors) == 0x13F7 &&
                              sizeof(Actor) == 181 && offsetof(Actor, x) == 2 && NUM_ACTORS == 13 && SCREEN_W == 320 &&
                              SCREEN_H == 200 ? 1 : -1];
void camera_move(void) {
#else
void moveCamera(void) {
#endif
	Actor *a = 0;
	const u8 snapToX = VAR(VAR_CAMERA_FAST_X) != 0;
	int actorx, t;

	G.camera.curX &= 0xFFF8;

	if (G.camera.curX < VAR(VAR_CAMERA_MIN_X)) {
		if (snapToX)
			G.camera.curX = (int)VAR(VAR_CAMERA_MIN_X);
		else
			G.camera.curX += 8;
		cameraMoved();
		return;
	}
	if (G.camera.curX > VAR(VAR_CAMERA_MAX_X)) {
		if (snapToX)
			G.camera.curX = (int)VAR(VAR_CAMERA_MAX_X);
		else
			G.camera.curX -= 8;
		cameraMoved();
		return;
	}

	if (G.camera.mode == CAM_FOLLOW) {
		a = derefActor(G.camera.follows);
		if (!a) return;
		actorx = a->x;
		t = actorx / 8 - G.screenStartStrip;
		if (t < G.camera.leftTrigger || t > G.camera.rightTrigger) {
			if (snapToX) {
				if (t > 40 - 5) G.camera.destX = actorx + 80;
				if (t < 5) G.camera.destX = actorx - 80;
			} else {
				G.camera.movingToActor = 1;
			}
		}
	}

	if (G.camera.movingToActor) {
		a = derefActor(G.camera.follows);
		if (!a) return;
		G.camera.destX = a->x;
	}

	if (G.camera.destX < VAR(VAR_CAMERA_MIN_X)) G.camera.destX = (int)VAR(VAR_CAMERA_MIN_X);
	if (G.camera.destX > VAR(VAR_CAMERA_MAX_X)) G.camera.destX = (int)VAR(VAR_CAMERA_MAX_X);

	if (snapToX) {
		G.camera.curX = G.camera.destX;
	} else {
		if (G.camera.curX < G.camera.destX) G.camera.curX += 8;
		if (G.camera.curX > G.camera.destX) G.camera.curX -= 8;
	}

	if (G.camera.movingToActor && a && (G.camera.curX / 8) == (a->x / 8)) G.camera.movingToActor = 0;

	cameraMoved();
}

void panCameraTo(int x, int y) {
	(void)y;
	G.camera.destX = x;
	G.camera.mode = CAM_PANNING;
	G.camera.movingToActor = 0;
}

void actorFollowCamera(u8 act) {
	u8 old = G.camera.follows;
	Actor *a = derefActor(act);
	if (!a) return;
	setCameraFollows(a);
	if (G.camera.follows != old) runInventoryScript(0);
	G.camera.movingToActor = 0;
}
