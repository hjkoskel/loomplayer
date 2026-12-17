/* loomrt - camera. Port of ScummVM engines/scumm/camera.cpp (version < 7). GPLv2+. */
#include "vm_internal.h"

#include <stdlib.h>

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
	if (G.camera.mode != CAM_FOLLOW || abs(pos_x - G.camera.curX) > SCREEN_W / 2) G.camera.curX = pos_x;
	G.camera.destX = pos_x;
	if (G.camera.curX < VAR(VAR_CAMERA_MIN_X)) G.camera.curX = (int16_t)VAR(VAR_CAMERA_MIN_X);
	if (G.camera.curX > VAR(VAR_CAMERA_MAX_X)) G.camera.curX = (int16_t)VAR(VAR_CAMERA_MAX_X);
	/* VAR_SCROLL_SCRIPT does not exist before v4 */
}

void setCameraAtEx(int at) {
	G.camera.mode = CAM_NORMAL;
	G.camera.curX = at;
	setCameraAt(at, 0);
	G.camera.movingToActor = 0;
}

void setCameraFollows(Actor *a) {
	G.camera.mode = CAM_FOLLOW;
	G.camera.follows = a->number;
	if (!isInCurrentRoom(a)) {
		startScene(a->room);
		G.camera.mode = CAM_FOLLOW;
		G.camera.curX = a->x;
		setCameraAt(G.camera.curX, 0);
	}
	int t = a->x / 8 - G.screenStartStrip;
	if (t < G.camera.leftTrigger || t > G.camera.rightTrigger) setCameraAt(a->x, 0);
	for (int i = 1; i < NUM_ACTORS; i++)
		if (isInCurrentRoom(&G.actors[i])) G.actors[i].needRedraw = 1;
	runInventoryScript(0);
}

void moveCamera(void) {
	Actor *a = NULL;
	const int snapToX = VAR(VAR_CAMERA_FAST_X) != 0;

	G.camera.curX &= 0xFFF8;

	if (G.camera.curX < VAR(VAR_CAMERA_MIN_X)) {
		if (snapToX)
			G.camera.curX = (int16_t)VAR(VAR_CAMERA_MIN_X);
		else
			G.camera.curX += 8;
		cameraMoved();
		return;
	}
	if (G.camera.curX > VAR(VAR_CAMERA_MAX_X)) {
		if (snapToX)
			G.camera.curX = (int16_t)VAR(VAR_CAMERA_MAX_X);
		else
			G.camera.curX -= 8;
		cameraMoved();
		return;
	}

	if (G.camera.mode == CAM_FOLLOW) {
		a = derefActor(G.camera.follows, "moveCamera");
		if (!a) return;
		int actorx = a->x;
		int t = actorx / 8 - G.screenStartStrip;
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
		a = derefActor(G.camera.follows, "moveCamera(2)");
		if (!a) return;
		G.camera.destX = a->x;
	}

	if (G.camera.destX < VAR(VAR_CAMERA_MIN_X)) G.camera.destX = (int16_t)VAR(VAR_CAMERA_MIN_X);
	if (G.camera.destX > VAR(VAR_CAMERA_MAX_X)) G.camera.destX = (int16_t)VAR(VAR_CAMERA_MAX_X);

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

void actorFollowCamera(int act) {
	int old = G.camera.follows;
	Actor *a = derefActor(act, "actorFollowCamera");
	if (!a) return;
	setCameraFollows(a);
	if (G.camera.follows != old) runInventoryScript(0);
	G.camera.movingToActor = 0;
}
