/* loom64: verbs, the logic side. Ported by hand from loomrt src/verbs.c (ScummVM
 * engines/scumm/verbs.cpp: drawVerb, findVerbAtPos, checkExecVerbs, setVerbObject, killVerb) to C89.
 * Drawing sets each verb's click area (right, bottom): an image verb's from its object's size, a
 * text verb's from the string's extent (charset.c). GPLv2+. */
#include <stddef.h>
#include <string.h>

#include "arena.h"
#include "charset.h"
#include "engine.h"
#include "fatal.h"
#include "gfx.h"

void verbs_reset(void) {
	u8 i;
	VerbSlot *vs;
	for (i = 0; i < NUM_VERBS; i++) {
		vs = &G.verbs[i];
		arena_free(AR_VERB + i);
		memset(vs, 0, sizeof(VerbSlot));
		vs->right = SCREEN_W - 1;
		vs->oldLeft = -1;
		vs->color = 2;
		vs->charsetNr = 1;
	}
	G.verbMouseOver = 0;
}

u8 getVerbSlot(u8 id, u8 mode) {
	u8 i;
	const VerbSlot *vs;
	for (i = 1, vs = &G.verbs[1]; i < NUM_VERBS; i++, vs++) /* (stepped: cc65 multiplies to index structs) */
		if (vs->verbid == id && vs->saveid == mode) return i;
	return 0;
}

static void restoreVerbBG(u8 verb) {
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

static void drawVerbBitmap(u8 verb) {
	VerbSlot *vst = &G.verbs[verb];
	const u8 *d = arena_ptr(AR_VERB + verb);
	if (!d || arena_len(AR_VERB + verb) < 5) return;
	gfx_verb_image(vst->x & ~7, vst->y, d[2], RD16(d + 3), d[0], d[1] / 8 * 8);
	vst->right = vst->x + d[0] * 8;
	vst->bottom = vst->y + d[1] / 8 * 8;
	vst->oldLeft = vst->x;
	vst->oldTop = vst->y;
	vst->oldRight = vst->right;
	vst->oldBottom = vst->bottom;
}

void drawVerb(u8 verb, u8 mode) {
	VerbSlot *vs;
	TextStyle *s;
	const u8 *d;
	u8 tmp;
	if (!verb) return;
	vs = &G.verbs[verb];
	if (!vs->saveid && vs->curmode && vs->verbid) {
		if (vs->type == 1) {
			drawVerbBitmap(verb);
			return;
		}
		restoreVerbBG(verb);
		s = &G.string[4].cur;
		s->charset = vs->charsetNr;
		s->xpos = vs->x;
		s->ypos = vs->y;
		s->right = SCREEN_W - 1;
		s->center = vs->center;
		if (vs->curmode == 2)
			s->color = vs->dimcolor;
		else if (mode && vs->hicolor)
			s->color = vs->hicolor;
		else
			s->color = vs->color;
		d = arena_ptr(AR_VERB + verb);
		if (!d) return;
		tmp = CS.center;
		drawString(4, d);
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

void killVerb(u8 slot) {
	VerbSlot *vs;
	if (slot == 0) return;
	vs = &G.verbs[slot];
	vs->verbid = 0;
	vs->curmode = 0;
	arena_free(AR_VERB + slot);
	if (vs->saveid == 0) {
		drawVerb(slot, 0);
		verbMouseOver(0);
	}
	vs->saveid = 0;
}

/* the verb's data for an image: the object's width (strips) and height from its OBCD, and where the
 * picture is (the platform finds it by room and object) */
void setVerbObject(u8 room, u16 object, u8 verb) {
	static RoomInfo tmp;
	const RoomInfo *ri;
	const u8 *tab, *cd, *obcd;
	u8 i, k;
	u8 *d;
	const ObjectData *od;
	for (i = NUM_LOCAL_OBJECTS - 1, od = &G.objs[NUM_LOCAL_OBJECTS - 1]; i > 0; i--, od--) { /* (stepped: no multiply) */
		if (od->objNr != object) continue;
		/* findObjectInRoom(foImageHeader, object, room) */
		ri = &G.ri;
		if (room != G.roomResource) {
			if (room_parse(room, &tmp)) { vm_fatal(F_VERB); return; }
			ri = &tmp;
		}
		tab = ri->p + ri->objTable;
		obcd = 0;
		for (k = 0; k < ri->numObjects; k++) {
			cd = ri->p + RD16(tab + 2 * ri->numObjects + 2 * k);
			if (RD16(cd + 4) == object) {
				obcd = cd;
				break;
			}
		}
		if (!obcd) { vm_fatal(F_VERB); return; }
		d = arena_alloc(AR_VERB + verb, 5);
		if (!d) return;
		d[0] = obcd[9];  /* width (strips) */
		d[1] = obcd[15]; /* height */
		d[2] = room;
		d[3] = (u8)object;
		d[4] = (u8)(object >> 8);
		return;
	}
}

#ifdef __CC65__
/* (on the C64 in assembly: the C below's tests, slot NUM_VERBS - 1 down to 1, each int compare signed as
 * C's; y (the last argument) at the C stack's top, x below it; the slot at ptr1, i in tmp1) */
#define FV_OFF(f) (u8)offsetof(VerbSlot, f)
#pragma optimize(push, off)
u8 findVerbAtPos(int x, int y) {
	(void)x, (void)y;
	__asm__("ldy #0");
	__asm__("lda (c_sp),y");
	__asm__("sta ptr2");
	__asm__("iny");
	__asm__("lda (c_sp),y");
	__asm__("sta ptr2+1");
	__asm__("iny");
	__asm__("lda (c_sp),y");
	__asm__("sta ptr3");
	__asm__("iny");
	__asm__("lda (c_sp),y");
	__asm__("sta ptr3+1");
	__asm__("lda #<(%v+%w)", G, (unsigned)(offsetof(Engine, verbs) + (NUM_VERBS - 1) * sizeof(VerbSlot)));
	__asm__("sta ptr1");
	__asm__("lda #>(%v+%w)", G, (unsigned)(offsetof(Engine, verbs) + (NUM_VERBS - 1) * sizeof(VerbSlot)));
	__asm__("sta ptr1+1");
	__asm__("lda #%b", (u8)(NUM_VERBS - 1));
	__asm__("sta tmp1");
fv_slot:
	__asm__("ldy #%b", FV_OFF(curmode));
	__asm__("lda (ptr1),y");
	__asm__("cmp #1");
	__asm__("bne %g", fv_next);
	__asm__("ldy #%b", FV_OFF(verbid));
	__asm__("lda (ptr1),y");
	__asm__("beq %g", fv_next);
	__asm__("ldy #%b", FV_OFF(saveid));
	__asm__("lda (ptr1),y");
	__asm__("bne %g", fv_next);
	/* y < vs->y: next */
	__asm__("ldy #%b", FV_OFF(y));
	__asm__("lda ptr2");
	__asm__("cmp (ptr1),y");
	__asm__("iny");
	__asm__("lda ptr2+1");
	__asm__("sbc (ptr1),y");
	__asm__("bvc %g", fv_v1);
	__asm__("eor #$80");
fv_v1:
	__asm__("bmi %g", fv_next);
	/* y >= vs->bottom: next */
	__asm__("ldy #%b", FV_OFF(bottom));
	__asm__("lda ptr2");
	__asm__("cmp (ptr1),y");
	__asm__("iny");
	__asm__("lda ptr2+1");
	__asm__("sbc (ptr1),y");
	__asm__("bvc %g", fv_v2);
	__asm__("eor #$80");
fv_v2:
	__asm__("bpl %g", fv_next);
	/* the left: vs->x, or if centred -(vs->right - 2 * vs->x) (16 bits, as C's int): in ptr4 */
	__asm__("ldy #%b", FV_OFF(x));
	__asm__("lda (ptr1),y");
	__asm__("sta ptr4");
	__asm__("iny");
	__asm__("lda (ptr1),y");
	__asm__("sta ptr4+1");
	__asm__("ldy #%b", FV_OFF(center));
	__asm__("lda (ptr1),y");
	__asm__("beq %g", fv_left);
	__asm__("asl ptr4");
	__asm__("rol ptr4+1");
	__asm__("ldy #%b", FV_OFF(right));
	__asm__("sec");
	__asm__("lda ptr4");
	__asm__("sbc (ptr1),y");
	__asm__("sta ptr4");
	__asm__("iny");
	__asm__("lda ptr4+1");
	__asm__("sbc (ptr1),y");
	__asm__("sta ptr4+1");
fv_left:
	/* x < the left: next */
	__asm__("lda ptr3");
	__asm__("cmp ptr4");
	__asm__("lda ptr3+1");
	__asm__("sbc ptr4+1");
	__asm__("bvc %g", fv_v3);
	__asm__("eor #$80");
fv_v3:
	__asm__("bmi %g", fv_next);
	/* x >= vs->right: next */
	__asm__("ldy #%b", FV_OFF(right));
	__asm__("lda ptr3");
	__asm__("cmp (ptr1),y");
	__asm__("iny");
	__asm__("lda ptr3+1");
	__asm__("sbc (ptr1),y");
	__asm__("bvc %g", fv_v4);
	__asm__("eor #$80");
fv_v4:
	__asm__("bpl %g", fv_next);
	__asm__("lda tmp1");
	__asm__("jmp %g", fv_done);
fv_next:
	__asm__("sec");
	__asm__("lda ptr1");
	__asm__("sbc #%b", (u8)sizeof(VerbSlot));
	__asm__("sta ptr1");
	__asm__("bcs %g", fv_nc);
	__asm__("dec ptr1+1");
fv_nc:
	__asm__("dec tmp1");
	__asm__("beq %g", fv_none);
	__asm__("jmp %g", fv_slot);
fv_none:
	__asm__("lda #0"); /* (none: 0) */
fv_done:
	__asm__("ldx #0");
	return __A__;
}
#pragma optimize(pop)
#else
u8 findVerbAtPos(int x, int y) {
	u8 i;
	const VerbSlot *vs;
	for (i = NUM_VERBS - 1, vs = &G.verbs[NUM_VERBS - 1]; i > 0; i--, vs--) { /* (stepped: no multiply) */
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
#endif

void verbMouseOver(u8 verb) {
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
	u8 verb = 0, i;
	if (G.cursorState > 0) verb = findVerbAtPos(G.mouseX, G.mouseY);
	for (i = 0; i < NUM_VERBS; i++) drawVerb(i, i == verb && G.verbs[verb].hicolor);
	G.verbMouseOver = verb;
}

void handleMouseOver(void) {
	if (G.cursorState > 0) verbMouseOver(findVerbAtPos(G.mouseX, G.mouseY));
}

void checkExecVerbs(void) {
	u8 i, over;
	VerbSlot *vs;
	int y;
	if (G.userPut <= 0 || G.mouseAndKeyboardStat == 0) return;
	if (G.mouseAndKeyboardStat < MBS_MAX_KEY) {
		for (i = 1, vs = &G.verbs[1]; i < NUM_VERBS; i++, vs++) {
			if (vs->verbid && vs->saveid == 0 && vs->curmode == 1 && G.mouseAndKeyboardStat == vs->key) {
				runInputScript(kVerbClickArea, vs->verbid, 1);
				return;
			}
		}
		runInputScript(kKeyClickArea, G.mouseAndKeyboardStat, 1);
	} else if (G.mouseAndKeyboardStat & MBS_MOUSE_MASK) {
		y = G.mouseY;
		if (y < 0 || y >= SCREEN_H) return; /* findVirtScreen failed */
		over = findVerbAtPos(G.mouseX, G.mouseY);
		if (over != 0)
			runInputScript(kVerbClickArea, G.verbs[over].verbid, 0);
		else
			runInputScript(y >= G.screenB && y < G.screenH ? kSceneClickArea : kVerbClickArea, 0, 0);
	}
}
