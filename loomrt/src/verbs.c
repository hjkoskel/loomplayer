/* loomrt - verbs. Port of ScummVM engines/scumm/verbs.cpp (generic
 * ScummEngine paths used by v3: drawVerb, drawVerbBitmap, restoreVerbBG,
 * findVerbAtPos, checkExecVerbs, setVerbObject, killVerb). GPLv2+. */
#include <stdlib.h>
#include <string.h>

#include "charset.h"
#include "render.h"
#include "vm_internal.h"

void verbs_reset(void) {
	for (int i = 0; i < NUM_VERBS; i++) {
		free(G.verbs[i].data);
		memset(&G.verbs[i], 0, sizeof(VerbSlot));
		G.verbs[i].right = SCREEN_W - 1;
		G.verbs[i].oldLeft = -1;
		G.verbs[i].color = 2;
		G.verbs[i].charsetNr = 1;
	}
	G.verbMouseOver = 0;
}

int getVerbSlot(int id, int mode) {
	for (int i = 1; i < NUM_VERBS; i++)
		if (G.verbs[i].verbid == id && G.verbs[i].saveid == mode) return i;
	return 0;
}

static void restoreVerbBG(int verb) {
	VerbSlot *vs = &G.verbs[verb];
	if (vs->oldLeft != -1) {
		/* restoreBackground: the main screen has a back buffer, the verb screen is filled */
		if (vs->oldTop < G.screenH)
			render_clear_rect(vs->oldLeft, vs->oldTop, vs->oldRight - 1, vs->oldBottom - 1);
		else
			render_draw_box(vs->oldLeft, vs->oldTop, vs->oldRight - 1, vs->oldBottom - 1, vs->bkcolor);
		vs->oldLeft = -1;
	}
}

static void drawVerbBitmap(int verb, int x, int y) {
	VerbSlot *vst = &G.verbs[verb];
	const uint8_t *obim = vst->data;
	if (!obim || vst->dataSize < 4) return;
	int imgw = obim[0];
	int imgh = obim[1] / 8;
	render_draw_verb_image(x & ~7, y, obim + 2, vst->dataSize - 2, imgw, imgh * 8);
	vst->right = vst->x + imgw * 8;
	vst->bottom = vst->y + imgh * 8;
	vst->oldLeft = vst->x;
	vst->oldTop = vst->y;
	vst->oldRight = vst->right;
	vst->oldBottom = vst->bottom;
}

void drawVerb(int verb, int mode) {
	if (!verb) return;
	VerbSlot *vs = &G.verbs[verb];
	if (!vs->saveid && vs->curmode && vs->verbid) {
		if (vs->type == 1) {
			drawVerbBitmap(verb, vs->x, vs->y);
			return;
		}
		restoreVerbBG(verb);
		TextStyle *s = &G.string[4].cur;
		s->charset = (uint8_t)vs->charsetNr;
		s->xpos = (int16_t)vs->x;
		s->ypos = (int16_t)vs->y;
		s->right = SCREEN_W - 1;
		s->center = (uint8_t)vs->center;
		if (vs->curmode == 2)
			s->color = (uint8_t)vs->dimcolor;
		else if (mode && vs->hicolor)
			s->color = (uint8_t)vs->hicolor;
		else
			s->color = (uint8_t)vs->color;
		if (!vs->data) return;
		int tmp = CS.center;
		drawString(4, vs->data);
		CS.center = tmp;
		vs->right = CS.strRight;
		vs->bottom = CS.strBottom;
		vs->oldLeft = CS.strLeft;
		vs->oldTop = CS.strTop;
		vs->oldRight = CS.strRight;
		vs->oldBottom = CS.strBottom;
		CS.strLeft = CS.strRight;
	} else {
		restoreVerbBG(verb);
	}
}

void killVerb(int slot) {
	if (slot == 0) return;
	VerbSlot *vs = &G.verbs[slot];
	vs->verbid = 0;
	vs->curmode = 0;
	free(vs->data);
	vs->data = NULL;
	vs->dataSize = 0;
	if (vs->saveid == 0) {
		drawVerb(slot, 0);
		verbMouseOver(0);
	}
	vs->saveid = 0;
}

void (*verb_image_hook)(int room, int object);

void setVerbObject(int room, int object, int verb) {
	if (verb_image_hook) verb_image_hook(room, object);
	if (whereIsObject(object) == WIO_FLOBJECT) {
		vm_fatal("can't grab verb image from flobject");
		return;
	}
	for (int i = NUM_LOCAL_OBJECTS - 1; i > 0; i--) {
		if (G.objs[i].objNr != object) continue;
		/* findObjectInRoom(foImageHeader, object, room) */
		RoomInfo tmp;
		const RoomInfo *ri = &G.ri;
		if (room != G.roomResource) {
			if (room_parse(&G.res, room, &tmp) != 0) { vm_fatal("setVerbObject: room %d missing", room); return; }
			ri = &tmp;
		}
		int k;
		const uint8_t *obim = NULL, *obcd = NULL;
		for (k = 0; k < ri->numObjects; k++) {
			const uint8_t *cd = ri->p + ri->obcd[k];
			if (rd16(cd + 4) == object) {
				obim = ri->p + ri->obim[k];
				obcd = cd;
				break;
			}
		}
		if (!obim) { vm_fatal("setVerbObject: object %d not in room %d", object, room); return; }
		uint32_t size = rd16(obim);
		VerbSlot *vs = &G.verbs[verb];
		free(vs->data);
		vs->data = malloc(size + 2);
		vs->dataSize = (int)size + 2;
		vs->data[0] = obcd[9];  /* width (strips) */
		vs->data[1] = obcd[15]; /* height */
		memcpy(vs->data + 2, obim, size);
		return;
	}
}

int findVerbAtPos(int x, int y) {
	for (int i = NUM_VERBS - 1; i > 0; i--) {
		const VerbSlot *vs = &G.verbs[i];
		if (vs->curmode != 1 || !vs->verbid || vs->saveid || y < vs->y || y >= vs->bottom) continue;
		if (vs->center) {
			if (x < -(vs->right - 2 * vs->x) || x >= vs->right) continue;
		} else {
			if (x < vs->x || x >= vs->right) continue;
		}
		return i;
	}
	return 0;
}

void verbMouseOver(int verb) {
	if (G.verbMouseOver != verb) {
		if (G.verbs[G.verbMouseOver].type != 1) {
			drawVerb(G.verbMouseOver, 0);
			G.verbMouseOver = verb;
		}
		if (G.verbs[verb].type != 1 && G.verbs[verb].hicolor) {
			drawVerb(verb, 1);
			G.verbMouseOver = verb;
		}
	}
}

void redrawVerbs(void) {
	int verb = 0;
	if (G.cursorState > 0) verb = findVerbAtPos(G.mouseX, G.mouseY);
	for (int i = 0; i < NUM_VERBS; i++) drawVerb(i, i == verb && G.verbs[verb].hicolor);
	G.verbMouseOver = verb;
}

void handleMouseOver(void) {
	if (G.cursorState > 0) verbMouseOver(findVerbAtPos(G.mouseX, G.mouseY));
}

void checkExecVerbs(void) {
	if (G.userPut <= 0 || G.mouseAndKeyboardStat == 0) return;
	if (G.mouseAndKeyboardStat < MBS_MAX_KEY) {
		for (int i = 1; i < NUM_VERBS; i++) {
			VerbSlot *vs = &G.verbs[i];
			if (vs->verbid && vs->saveid == 0 && vs->curmode == 1 && G.mouseAndKeyboardStat == vs->key) {
				runInputScript(kVerbClickArea, vs->verbid, 1);
				return;
			}
		}
		runInputScript(kKeyClickArea, G.mouseAndKeyboardStat, 1);
	} else if (G.mouseAndKeyboardStat & MBS_MOUSE_MASK) {
		int y = G.mouseY;
		if (y < 0 || y >= SCREEN_H) return; /* findVirtScreen failed */
		int over = findVerbAtPos(G.mouseX, G.mouseY);
		if (over != 0)
			runInputScript(kVerbClickArea, G.verbs[over].verbid, 0);
		else
			runInputScript(y >= G.screenB && y < G.screenH ? kSceneClickArea : kVerbClickArea, 0, 0);
	}
}
