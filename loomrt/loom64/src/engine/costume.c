/* loom64: costume animation. Ported by hand from the loader half of loomrt src/costume.c (ScummVM
 * engines/scumm/costume.cpp ClassicCostumeLoader: loadCostume, costumeDecodeData, increaseAnims) to
 * C89, for GF_OLD_BUNDLE 16-colour costumes. The costume is loom64's tables (res_get): the original
 * structure with the same offsets, only its frame-table entries point at loom64's cel records.
 * The drawing half (loomrt costume_draw_actor and costume_visit_cels) finds where each limb's cel goes
 * and hands it to the platform (gfx_actor_draw), which draws loom64's own cels. GPLv2+. */
#include <stddef.h>
#include <string.h>
#include <stdlib.h>

#include "engine.h"
#include "fatal.h"
#include "celrec.h"
#include "gfx.h"
#include "../lib/res.h"

typedef struct {
	const u8 *base; /* _baseptr: the costume chunk */
	u16 size;
	u8 numAnim, mirror, compact;
	const u8 *palette, *frameOffsets, *dataOffsets, *animCmds;
} Costume;

/* (three times: costume_load_draw is the same into dc, in the drawing's overlay bank on the C64,
 * src/p4/overlays.extra: the animation calls costume_load from another) */
#define COSTUME_LOAD(name, params, C) static u8 name params { \
	static const u8 *p; /* (statics: cc65 reaches them without its stack helpers) */ \
	static u16 ac; \
	p = res_get(RT_COSTUME, id); \
	if (!p || res_size < 41) return 1; \
	/* GF_OLD_BUNDLE: ptr = res - 2, so ptr[n] = res[n - 2]; then _baseptr = res */ \
	C base = p; \
	C size = res_size; \
	C numAnim = p[4]; \
	C mirror = (p[5] & 0x80) != 0; \
	C compact = CEL_COMPACT(p); \
	C palette = p + 6; \
	if ((p[5] & 0x7B) != 0x58 && (p[5] & 0x7B) != 0x59) return 1; /* (bit 2: loom64's compact records) */ \
	/* _numColors = 1 for old bundle: ptr += 8 + 1 */ \
	C frameOffsets = p + 7 + 2; \
	C dataOffsets = p + 7 + 34; \
	ac = RD16(p + 7); \
	if (ac >= res_size) return 1; \
	C animCmds = p + ac; \
	return 0; \
}
static Costume *clC; /* (costume_load's costume: its callers set it, no second argument to push) */
COSTUME_LOAD(costume_load, (u8 id), clC->)
COSTUME_LOAD(costume_load_decode, (u8 id), clC->) /* (costumeDecodeData's, in its bank) */

#define IN_COST(c, q, n) ((q) >= (c)->base && (q) + (n) <= (c)->base + (c)->size)

void resetActorCostume(Actor *a) {
	CostumeData *k = &a->cost;
	k->animCounter = 0;
	k->soundCounter = 0;
	k->soundPos = 0;
	k->stopped = 0;
	k->highflags = 0;
	memset(k->curpos, 0xFF, sizeof(k->curpos));
	memset(k->start, 0xFF, sizeof(k->start));
	memset(k->end, 0xFF, sizeof(k->end));
	memset(k->frame, 0xFF, sizeof(k->frame));
}

void costumeDecodeData(Actor *a, u8 frame, u16 usemask) {
	static Costume c;
	const u8 *r;
	u16 anim, mask, j;
	u8 i, extra, cmd;
	clC = &c;
	if (costume_load_decode(a->costume)) return;
	anim = newDirToOldDir(a->facing) + frame * 4;
	if (anim > c.numAnim) return;
	if (!IN_COST(&c, c.dataOffsets + anim * 2, 2)) return;
	r = c.base + RD16(c.dataOffsets + anim * 2);
	if (r == c.base) return;
	if (!IN_COST(&c, r, 2)) return;
	mask = RD16(r);
	r += 2;
	i = 0;
	do {
		if (mask & 0x8000) {
			if (i >= NUM_LIMBS) { vm_fatal(F_ACTOR); return; }
			if (!IN_COST(&c, r, 1)) return;
			j = *r++;
			if (j == 0xFF) j = 0xFFFF;
			if (usemask & 0x8000) {
				if (j == 0xFFFF) {
					a->cost.curpos[i] = 0xFF;
					a->cost.start[i] = 0;
					a->cost.frame[i] = (u8)anim;
				} else {
					if (!IN_COST(&c, r, 1) || !IN_COST(&c, c.animCmds + j, 1)) return;
					extra = *r++;
					cmd = c.animCmds[j];
					if (cmd == 0x7A) {
						a->cost.stopped &= ~(1u << i);
					} else if (cmd == 0x79) {
						a->cost.stopped |= 1u << i;
					} else {
						if (j + (extra & 0x7F) > 254) { vm_fatal(F_ACTOR); return; }
						a->cost.curpos[i] = a->cost.start[i] = (u8)j;
						a->cost.end[i] = (u8)(j + (extra & 0x7F));
						if (extra & 0x80) a->cost.highflags |= 1u << i;
						else a->cost.highflags &= ~(1u << i);
						a->cost.frame[i] = (u8)anim;
					}
				}
			} else {
				if (j != 0xFFFF) r++;
			}
		}
		i++;
		usemask <<= 1;
		mask <<= 1;
	} while (mask);
}

static const u8 bitOf8[8] = { 1, 2, 4, 8, 16, 32, 64, 128 };
/* (the costume and actor of increaseAnim, statics: cc65 reaches them without its stack helpers) */
static Costume iaC;
static Actor *iaA;
#ifndef __CC65__ /* (on the C64: as_ianims) */
static u8 increaseAnim(u8 slot) {
	static u16 highflag, i, end, guard, start;
	static u8 code, nc;
	static const u8 *cmds, *lo, *hi;
	if (iaA->cost.curpos[slot] == 0xFF) return 0;
	highflag = iaA->cost.highflags & (1u << slot);
	i = iaA->cost.curpos[slot];
	end = iaA->cost.end[slot];
	start = iaA->cost.start[slot];
	cmds = iaC.animCmds, lo = iaC.base, hi = iaC.base + iaC.size; /* (IN_COST(&iaC, cmds + i, 1)) */
	if (!(cmds + i >= lo && cmds + i + 1 <= hi)) return 0;
	code = cmds[i] & 0x7F;
	if (cmds[i] & 0x80) iaA->cost.soundCounter++; /* version <= 3 */
	for (guard = 0; guard < 0x8000; guard++) {
		if (!highflag) {
			if (i++ >= end) i = start;
		} else {
			if (i != end) i++;
		}
		if (!(cmds + i >= lo && cmds + i + 1 <= hi)) return 0;
		nc = cmds[i];
		if (nc == 0x7C) {
			iaA->cost.animCounter++;
			if (start != end) continue;
		} else if (nc == 0x78) {
			iaA->cost.soundCounter++;
			if (start != end) continue;
		}
		iaA->cost.curpos[slot] = (u8)i;
		return (cmds[i] & 0x7F) != code;
	}
	return 0;
}
#else
/* costume_increaseAnims' limbs in assembly: iaS the limb, iaR whether one moved */
static u8 iaS, iaR;
#pragma optimize(push, off)
static void as_ianims(void) {
	/* costume_increaseAnims' limbs, increaseAnim inline (the C under #else): iaR |= each moved limb. ptr1 the actor, */
	/* ptr2 iaC.animCmds, sreg the costume's end; ptr3 i, ptr4 the guard; tmp1 end, tmp2 start, tmp3 code, tmp4 highflag */
	__asm__("lda %v", iaA);
	__asm__("sta ptr1");
	__asm__("lda %v+1", iaA);
	__asm__("sta ptr1+1");
	__asm__("lda %v+%b", iaC, (u8)(offsetof(Costume, animCmds)));
	__asm__("sta ptr2");
	__asm__("lda %v+%b", iaC, (u8)(offsetof(Costume, animCmds) + 1));
	__asm__("sta ptr2+1");
	__asm__("lda %v", iaC);
	__asm__("clc");
	__asm__("adc %v+%b", iaC, (u8)(offsetof(Costume, size)));
	__asm__("sta sreg");
	__asm__("lda %v+1", iaC);
	__asm__("adc %v+%b", iaC, (u8)(offsetof(Costume, size) + 1));
	__asm__("sta sreg+1");
	__asm__("lda #0");
	__asm__("sta %v", iaR);
	__asm__("sta %v", iaS);
ia_slot:
	__asm__("lda %v", iaS);
	__asm__("clc");
	__asm__("adc #%b", (u8)(offsetof(Actor, cost.curpos)));
	__asm__("tay");
	__asm__("lda (ptr1),y");
	__asm__("cmp #$FF");
	__asm__("bne %g", ia_s0);
	__asm__("jmp %g", ia_snext);
ia_s0:
	__asm__("sta ptr3");
	__asm__("lda #0");
	__asm__("sta ptr3+1");
	/* highflag: highflags & 1 << slot */
	__asm__("ldy #%b", (u8)(offsetof(Actor, cost.highflags)));
	__asm__("ldx %v", iaS);
	__asm__("cpx #8");
	__asm__("bcc %g", ia_h0);
	__asm__("iny");
	__asm__("txa");
	__asm__("sbc #8");
	__asm__("tax");
ia_h0:
	__asm__("lda (ptr1),y");
	__asm__("and %v,x", bitOf8);
	__asm__("sta tmp4");
	__asm__("lda %v", iaS);
	__asm__("clc");
	__asm__("adc #%b", (u8)(offsetof(Actor, cost.end)));
	__asm__("tay");
	__asm__("lda (ptr1),y");
	__asm__("sta tmp1");
	__asm__("lda %v", iaS);
	__asm__("clc");
	__asm__("adc #%b", (u8)(offsetof(Actor, cost.start)));
	__asm__("tay");
	__asm__("lda (ptr1),y");
	__asm__("sta tmp2");
	__asm__("lda ptr2");
	__asm__("clc");
	__asm__("adc ptr3");
	__asm__("sta regsave");
	__asm__("lda ptr2+1");
	__asm__("adc ptr3+1");
	__asm__("sta regsave+1");
	__asm__("cmp %v+1", iaC);
	__asm__("bcc %g", ia_f1);
	__asm__("bne %g", ia_a1);
	__asm__("lda regsave");
	__asm__("cmp %v", iaC);
	__asm__("bcc %g", ia_f1);
ia_a1:
	__asm__("lda regsave");
	__asm__("clc");
	__asm__("adc #1");
	__asm__("tax");
	__asm__("lda regsave+1");
	__asm__("adc #0");
	__asm__("cmp sreg+1");
	__asm__("bcc %g", ia_o1);
	__asm__("bne %g", ia_f1);
	__asm__("cpx sreg");
	__asm__("bcc %g", ia_o1);
	__asm__("beq %g", ia_o1);
ia_f1:
	__asm__("jmp %g", ia_snext);
ia_o1:
	__asm__("ldy #0");
	/* code; the sound counter on bit 7 */
	__asm__("lda (regsave),y");
	__asm__("and #$7F");
	__asm__("sta tmp3");
	__asm__("lda (regsave),y");
	__asm__("bpl %g", ia_g0);
	__asm__("ldy #%b", (u8)(offsetof(Actor, cost.soundCounter)));
	__asm__("lda (ptr1),y");
	__asm__("clc");
	__asm__("adc #1");
	__asm__("sta (ptr1),y");
ia_g0:
	__asm__("lda #0");
	__asm__("sta ptr4");
	__asm__("sta ptr4+1");
	/* the next command: (no highflag) i >= end: start, else i + 1; (highflag) i != end: i + 1 */
ia_step:
	__asm__("lda tmp4");
	__asm__("bne %g", ia_hf);
	__asm__("lda ptr3+1");
	__asm__("bne %g", ia_wrap);
	__asm__("lda ptr3");
	__asm__("cmp tmp1");
	__asm__("bcs %g", ia_wrap);
ia_inc:
	__asm__("inc ptr3");
	__asm__("bne %g", ia_in);
	__asm__("inc ptr3+1");
	__asm__("jmp %g", ia_in);
ia_wrap:
	__asm__("lda tmp2");
	__asm__("sta ptr3");
	__asm__("lda #0");
	__asm__("sta ptr3+1");
	__asm__("jmp %g", ia_in);
ia_hf:
	__asm__("lda ptr3+1");
	__asm__("bne %g", ia_inc);
	__asm__("lda ptr3");
	__asm__("cmp tmp1");
	__asm__("bne %g", ia_inc);
ia_in:
	__asm__("lda ptr2");
	__asm__("clc");
	__asm__("adc ptr3");
	__asm__("sta regsave");
	__asm__("lda ptr2+1");
	__asm__("adc ptr3+1");
	__asm__("sta regsave+1");
	__asm__("cmp %v+1", iaC);
	__asm__("bcc %g", ia_f2);
	__asm__("bne %g", ia_a2);
	__asm__("lda regsave");
	__asm__("cmp %v", iaC);
	__asm__("bcc %g", ia_f2);
ia_a2:
	__asm__("lda regsave");
	__asm__("clc");
	__asm__("adc #1");
	__asm__("tax");
	__asm__("lda regsave+1");
	__asm__("adc #0");
	__asm__("cmp sreg+1");
	__asm__("bcc %g", ia_o2);
	__asm__("bne %g", ia_f2);
	__asm__("cpx sreg");
	__asm__("bcc %g", ia_o2);
	__asm__("beq %g", ia_o2);
ia_f2:
	__asm__("jmp %g", ia_snext);
ia_o2:
	__asm__("ldy #0");
	__asm__("lda (regsave),y");
	__asm__("cmp #$7C");
	__asm__("bne %g", ia_n78);
	__asm__("ldy #%b", (u8)(offsetof(Actor, cost.animCounter)));
	__asm__("lda (ptr1),y");
	__asm__("clc");
	__asm__("adc #1");
	__asm__("sta (ptr1),y");
	__asm__("iny");
	__asm__("lda (ptr1),y");
	__asm__("adc #0");
	__asm__("sta (ptr1),y");
	__asm__("jmp %g", ia_cont);
ia_n78:
	__asm__("cmp #$78");
	__asm__("bne %g", ia_set);
	__asm__("ldy #%b", (u8)(offsetof(Actor, cost.soundCounter)));
	__asm__("lda (ptr1),y");
	__asm__("clc");
	__asm__("adc #1");
	__asm__("sta (ptr1),y");
	/* (a counter: on to the next unless start == end) */
ia_cont:
	__asm__("lda tmp2");
	__asm__("cmp tmp1");
	__asm__("beq %g", ia_set);
	__asm__("inc ptr4");
	__asm__("bne %g", ia_step0);
	__asm__("inc ptr4+1");
ia_step0:
	__asm__("lda ptr4+1");
	__asm__("cmp #$80");
	__asm__("bcs %g", ia_snext);
	__asm__("jmp %g", ia_step);
	/* curpos = i; moved: the command (7 bits) is not code */
ia_set:
	__asm__("lda %v", iaS);
	__asm__("clc");
	__asm__("adc #%b", (u8)(offsetof(Actor, cost.curpos)));
	__asm__("tay");
	__asm__("lda ptr3");
	__asm__("sta (ptr1),y");
	__asm__("ldy #0");
	__asm__("lda (regsave),y");
	__asm__("and #$7F");
	__asm__("cmp tmp3");
	__asm__("beq %g", ia_snext);
	__asm__("lda #1");
	__asm__("sta %v", iaR);
ia_snext:
	__asm__("inc %v", iaS);
	__asm__("lda %v", iaS);
	__asm__("cmp #%b", (u8)(NUM_LIMBS));
	__asm__("beq %g", ia_done);
	__asm__("jmp %g", ia_slot);
ia_done:
	;
}
#pragma optimize(pop)
#endif

u8 costume_increaseAnims(Actor *a) {
#ifndef __CC65__
	static u8 i, r;
	r = 0;
#endif
	clC = &iaC;
	if (costume_load(a->costume)) return 0;
	iaA = a;
#ifdef __CC65__
	as_ianims();
	return iaR;
#else
	for (i = 0; i != NUM_LIMBS; i++)
		if (a->cost.curpos[i] != 0xFF) r |= increaseAnim(i);
	return r;
#endif
}

/* ---- drawing: BaseCostumeRenderer::drawCostume's placement and extent ---- */

static int drawTop, drawBottom, mainH, xStart;

/* (the cel being placed, and the actor: celExtent's and markDirty's arguments, in statics, which cc65
 * reaches in less code than its stack) */
#ifdef __CC65__ /* (in zero page on the C64: free there, where BSS takes from the heap; and shorter code) */
#pragma bss-name(push, "ZEROPAGE")
#endif
static Actor *la;
static int ceX, ceY, ceW, ceH, rl, rr, rt, rb;
static u8 ceRight;
/* (costume_limbs') */
static const u8 *frameptr, *src;
static int actorX, actorY, xMove, yMove, xmoveCur, ymoveCur;
static u8 limb, code, ncel;
static GfxCel *cp;
#ifdef __CC65__
#pragma bss-name(pop)
#endif

/* x / 8 as C divides (towards zero), in shifts: cc65 divides through its runtime (its helpers) */
#define DIV8(x) ((x) >= 0 ? (int)((unsigned)(x) >> 3) : -(int)((0u - (unsigned)(x)) >> 3))

#ifndef __CC65__ /* (on the C64: as_celext) */
/* markRectAsDirty(kMainVirtScreen, rl, rr + 1, rt, rb, la): the strips it covers */
#ifdef __CC65__
#pragma codesize(push, 100) /* (as -O: its bank's functions fit with -Oi) */
#endif
static void markDirty(void) {
	static int lp, rp, right; /* (statics: cc65 reaches them without its stack helpers) */
	right = rr + 1;
	if (rl > right || rt > rb) return;
	if (rt > mainH || rb < 0) return;
	lp = DIV8(rl) + xStart;
	if (lp < 0) lp = 0;
	rp = right + xStart * 8;
	rp = DIV8(rp);
	if (rp >= 200) rp = 200;
	for (; lp <= rp; lp++)
		la->usage[(u8)lp >> 3] |= bitOf8[(u8)lp & 7]; /* (0 <= lp <= 200) */
}
#ifdef __CC65__
#pragma codesize(pop)
#endif

/* paintCel without the painting, for the cel ceW x ceH at ceX, ceY (ceRight: drawn to the right): the
 * dirty strips and drawTop/drawBottom (the target is the main screen, SCREEN_W wide and mainH high) */
#ifdef __CC65__
#pragma codesize(push, 100) /* (as -O: its bank's functions fit with -Oi) */
#endif
static void celExtent(void) {
	if (ceRight) {
		rl = ceX;
		rr = ceX + ceW;
	} else {
		rl = ceX - ceW;
		rr = ceX;
	}
	rt = ceY;
	rb = rt + ceH;
	markDirty();
	if (rt >= mainH || rb <= 0) return;
	if (rl >= SCREEN_W || rr <= 0) return;
	/* ScummVM then takes the columns off the screen from the width (skipWidth) and returns if none are
	 * left: with the cel on the screen (the tests above), only when the width is not positive */
	if (ceW <= 0) return;
	if (rt < 0) rt = 0; /* (rt < mainH: the test above) */
	if (rb > mainH) rb = mainH;
	if (drawTop > rt) drawTop = rt;
	if (drawBottom < rb) drawBottom = rb;
}
#ifdef __CC65__
#pragma codesize(pop)
#endif
#endif

/* loomrt costume_draw_actor + c64_actor: each limb's cel to the platform; the actor's top, bottom and
 * strip usage (getActorFromPos). mainHeight: the main screen's height; masked: the room's z-plane is
 * drawn (the platform clips zbuf cels against it). (Two parts, for the overlay banks: costume_draw
 * calls out; costume_limbs, the limbs' walk, calls nothing in another bank.) */
static Costume dc; /* (the drawn actor's costume) */
#ifdef __CC65__
#pragma codesize(push, 100) /* (as -O: its bank's functions fit with -Oi) */
#endif
COSTUME_LOAD(costume_load_draw, (u8 id), dc.)
#ifdef __CC65__
#pragma codesize(pop)
#endif
GfxActor gfx_actor; /* (gfx.h: the actor drawn, its cels, to the platform after the limbs in one call) */

/* (the limbs' walk: IN_COST(&dc, q, n) against the costume's end, dcEnd, set once an actor) */
static const u8 *dcEnd;
#ifndef __CC65__ /* (on the C64 inline in as_limbs) */
static const u8 *dcQ;
static u8 dc_in(u8 n) { /* (the place in dcQ: one argument, in registers) */
	return dcQ >= dc.base && dcQ + n <= dcEnd;
}
#endif
/* CostumeInfo: width, height, relX, relY, moveX, moveY, as celrec.h's CEL_WIDTH ... CEL_MOVEY read them */
static int ci[6];
#define cW ci[0]
#define cH ci[1]
#define cRelX ci[2]
#define cRelY ci[3]
#define cMoveX ci[4]
#define cMoveY ci[5]
#ifndef __CC65__ /* (on the C64 inline in as_limbs) */
#ifdef __CC65__
#pragma codesize(push, 100) /* (as -O: its bank's functions fit with -Oi) */
#endif
static void dc_cel_info(void) { /* (the record at src) */
	static u8 k; /* (statics: cc65 reaches them without its stack helpers) */
	static int v;
	for (k = 0; k < 6; k++) {
		if (!dc.compact) {
			if (k < 2) v = (int)RD16(src + 2 * k); /* (unsigned on the PC) */
			else v = RDS16(src + 2 * k);
		} else if (k < 2) {
			v = src[k];
		} else if (k == 3) {
			v = (int)src[3] - 64;
		} else {
			v = (signed char)src[k];
		}
		ci[k] = v;
	}
#ifndef __CC65__ /* (the PC build's check: the same as celrec.h's) */
	if (cW != CEL_WIDTH(dc.compact, src) || cH != CEL_HEIGHT(dc.compact, src) || cRelX != CEL_RELX(dc.compact, src) ||
	    cRelY != CEL_RELY(dc.compact, src) || cMoveX != CEL_MOVEX(dc.compact, src) || cMoveY != CEL_MOVEY(dc.compact, src))
		abort();
#endif
}
#ifdef __CC65__
#pragma codesize(pop)
#endif
#endif

#ifdef __CC65__
#pragma codesize(push, 100) /* (as -O: its bank's functions fit with -Oi) */
#endif
#ifdef __CC65__
/* celExtent with markDirty in assembly (as_limbs' each cel) */
#pragma optimize(push, off)
static void as_celext(void) {
	/* celExtent, markDirty inline (the C under #else): the cel at ceX, ceY, ceW, ceH (ceRight) -> rl, rr, rt, rb; */
	/* the strips it covers in la->usage; drawTop, drawBottom */
	__asm__("lda %v", ceRight);
	__asm__("beq %g", ce_left);
	__asm__("lda %v", ceX);
	__asm__("sta %v", rl);
	__asm__("clc");
	__asm__("adc %v", ceW);
	__asm__("sta %v", rr);
	__asm__("lda %v+1", ceX);
	__asm__("sta %v+1", rl);
	__asm__("adc %v+1", ceW);
	__asm__("sta %v+1", rr);
	__asm__("jmp %g", ce_top);
ce_left:
	__asm__("lda %v", ceX);
	__asm__("sta %v", rr);
	__asm__("sec");
	__asm__("sbc %v", ceW);
	__asm__("sta %v", rl);
	__asm__("lda %v+1", ceX);
	__asm__("sta %v+1", rr);
	__asm__("sbc %v+1", ceW);
	__asm__("sta %v+1", rl);
ce_top:
	__asm__("lda %v", ceY);
	__asm__("sta %v", rt);
	__asm__("clc");
	__asm__("adc %v", ceH);
	__asm__("sta %v", rb);
	__asm__("lda %v+1", ceY);
	__asm__("sta %v+1", rt);
	__asm__("adc %v+1", ceH);
	__asm__("sta %v+1", rb);
	/* markDirty: right (ptr3) = rr + 1; none if rl > right, rt > rb, rt > mainH, rb < 0 */
	__asm__("lda %v", rr);
	__asm__("clc");
	__asm__("adc #1");
	__asm__("sta ptr3");
	__asm__("lda %v+1", rr);
	__asm__("adc #0");
	__asm__("sta ptr3+1");
	__asm__("lda ptr3");
	__asm__("cmp %v", rl);
	__asm__("lda ptr3");
	__asm__("sbc %v+1", rl);
	__asm__("bvc %g", ce_v1);
	__asm__("eor #$80");
ce_v1:
	__asm__("bpl %g", ce_j2);
	__asm__("jmp %g", ce_mdone);
ce_j2:
	__asm__("lda %v", rb);
	__asm__("cmp %v", rt);
	__asm__("lda %v+1", rb);
	__asm__("sbc %v+1", rt);
	__asm__("bvc %g", ce_v3);
	__asm__("eor #$80");
ce_v3:
	__asm__("bpl %g", ce_j4);
	__asm__("jmp %g", ce_mdone);
ce_j4:
	__asm__("lda %v", mainH);
	__asm__("cmp %v", rt);
	__asm__("lda %v+1", mainH);
	__asm__("sbc %v+1", rt);
	__asm__("bvc %g", ce_v5);
	__asm__("eor #$80");
ce_v5:
	__asm__("bpl %g", ce_j6);
	__asm__("jmp %g", ce_mdone);
ce_j6:
	__asm__("lda %v+1", rb);
	__asm__("bpl %g", ce_m0);
	__asm__("jmp %g", ce_mdone);
	/* lp (ptr4) = DIV8(rl) + xStart (towards zero), at least 0 */
ce_m0:
	__asm__("lda %v", rl);
	__asm__("sta ptr4");
	__asm__("lda %v+1", rl);
	__asm__("sta ptr4+1");
	__asm__("php");
	__asm__("bpl %g", ce_d0);
	__asm__("sec");
	__asm__("lda #0");
	__asm__("sbc ptr4");
	__asm__("sta ptr4");
	__asm__("lda #0");
	__asm__("sbc ptr4+1");
	__asm__("sta ptr4+1");
ce_d0:
	__asm__("lsr ptr4+1");
	__asm__("ror ptr4");
	__asm__("lsr ptr4+1");
	__asm__("ror ptr4");
	__asm__("lsr ptr4+1");
	__asm__("ror ptr4");
	__asm__("plp");
	__asm__("bpl %g", ce_d1);
	__asm__("sec");
	__asm__("lda #0");
	__asm__("sbc ptr4");
	__asm__("sta ptr4");
	__asm__("lda #0");
	__asm__("sbc ptr4+1");
	__asm__("sta ptr4+1");
ce_d1:
	__asm__("lda ptr4");
	__asm__("clc");
	__asm__("adc %v", xStart);
	__asm__("sta ptr4");
	__asm__("lda ptr4+1");
	__asm__("adc %v+1", xStart);
	__asm__("sta ptr4+1");
	__asm__("bpl %g", ce_d2);
	__asm__("lda #0");
	__asm__("sta ptr4");
	__asm__("sta ptr4+1");
	/* rp (ptr3) = DIV8(right + xStart * 8), at most 200 */
ce_d2:
	__asm__("lda %v", xStart);
	__asm__("sta tmp1");
	__asm__("lda %v+1", xStart);
	__asm__("asl tmp1");
	__asm__("rol a");
	__asm__("asl tmp1");
	__asm__("rol a");
	__asm__("asl tmp1");
	__asm__("rol a");
	__asm__("tax");
	__asm__("lda tmp1");
	__asm__("clc");
	__asm__("adc ptr3");
	__asm__("sta ptr3");
	__asm__("txa");
	__asm__("adc ptr3+1");
	__asm__("sta ptr3+1");
	__asm__("php");
	__asm__("bpl %g", ce_e0);
	__asm__("sec");
	__asm__("lda #0");
	__asm__("sbc ptr3");
	__asm__("sta ptr3");
	__asm__("lda #0");
	__asm__("sbc ptr3+1");
	__asm__("sta ptr3+1");
ce_e0:
	__asm__("lsr ptr3+1");
	__asm__("ror ptr3");
	__asm__("lsr ptr3+1");
	__asm__("ror ptr3");
	__asm__("lsr ptr3+1");
	__asm__("ror ptr3");
	__asm__("plp");
	__asm__("bpl %g", ce_e1);
	__asm__("sec");
	__asm__("lda #0");
	__asm__("sbc ptr3");
	__asm__("sta ptr3");
	__asm__("lda #0");
	__asm__("sbc ptr3+1");
	__asm__("sta ptr3+1");
ce_e1:
	__asm__("lda ptr3");
	__asm__("cmp #<200");
	__asm__("lda ptr3");
	__asm__("sbc #>200");
	__asm__("bvc %g", ce_v7);
	__asm__("eor #$80");
ce_v7:
	__asm__("bpl %g", ce_j8);
	__asm__("jmp %g", ce_e2);
ce_j8:
	__asm__("lda #200");
	__asm__("sta ptr3");
	__asm__("lda #0");
	__asm__("sta ptr3+1");
	/* lp .. rp (both 0..200 when lp <= rp) */
ce_e2:
	__asm__("lda ptr3");
	__asm__("cmp ptr4");
	__asm__("lda ptr3");
	__asm__("sbc ptr4");
	__asm__("bvc %g", ce_v9);
	__asm__("eor #$80");
ce_v9:
	__asm__("bpl %g", ce_j10);
	__asm__("jmp %g", ce_mdone);
ce_j10:
	__asm__("lda %v", la);
	__asm__("sta ptr1");
	__asm__("lda %v+1", la);
	__asm__("sta ptr1+1");
ce_mark:
	__asm__("lda ptr4");
	__asm__("and #7");
	__asm__("tax");
	__asm__("lda ptr4");
	__asm__("lsr a");
	__asm__("lsr a");
	__asm__("lsr a");
	__asm__("clc");
	__asm__("adc #%b", (u8)(offsetof(Actor, usage)));
	__asm__("tay");
	__asm__("lda (ptr1),y");
	__asm__("ora %v,x", bitOf8);
	__asm__("sta (ptr1),y");
	__asm__("lda ptr4");
	__asm__("cmp ptr3");
	__asm__("beq %g", ce_mdone);
	__asm__("inc ptr4");
	__asm__("jmp %g", ce_mark);
	/* on the screen only: rt < mainH, rb > 0, rl < SCREEN_W, rr > 0, ceW > 0 */
ce_mdone:
	__asm__("lda %v", rt);
	__asm__("cmp %v", mainH);
	__asm__("lda %v+1", rt);
	__asm__("sbc %v+1", mainH);
	__asm__("bvc %g", ce_v11);
	__asm__("eor #$80");
ce_v11:
	__asm__("bmi %g", ce_j12);
	__asm__("jmp %g", ce_done);
ce_j12:
	__asm__("lda %v+1", rb);
	__asm__("bmi %g", ce_n13);
	__asm__("bne %g", ce_p13);
	__asm__("lda %v", rb);
	__asm__("bne %g", ce_p13);
ce_n13:
	__asm__("jmp %g", ce_done);
ce_p13:
	__asm__("lda %v", rl);
	__asm__("cmp #<%w", (unsigned)(SCREEN_W));
	__asm__("lda %v+1", rl);
	__asm__("sbc #>%w", (unsigned)(SCREEN_W));
	__asm__("bvc %g", ce_v14);
	__asm__("eor #$80");
ce_v14:
	__asm__("bmi %g", ce_j15);
	__asm__("jmp %g", ce_done);
ce_j15:
	__asm__("lda %v+1", rr);
	__asm__("bmi %g", ce_n16);
	__asm__("bne %g", ce_p16);
	__asm__("lda %v", rr);
	__asm__("bne %g", ce_p16);
ce_n16:
	__asm__("jmp %g", ce_done);
ce_p16:
	__asm__("lda %v+1", ceW);
	__asm__("bmi %g", ce_n17);
	__asm__("bne %g", ce_p17);
	__asm__("lda %v", ceW);
	__asm__("bne %g", ce_p17);
ce_n17:
	__asm__("jmp %g", ce_done);
ce_p17:
	/* rt at least 0, rb at most mainH */
	__asm__("lda %v+1", rt);
	__asm__("bpl %g", ce_t0);
	__asm__("lda #0");
	__asm__("sta %v", rt);
	__asm__("sta %v+1", rt);
ce_t0:
	__asm__("lda %v", mainH);
	__asm__("cmp %v", rb);
	__asm__("lda %v+1", mainH);
	__asm__("sbc %v+1", rb);
	__asm__("bvc %g", ce_v18);
	__asm__("eor #$80");
ce_v18:
	__asm__("bpl %g", ce_j19);
	__asm__("lda %v", mainH);
	__asm__("sta %v", rb);
	__asm__("lda %v+1", mainH);
	__asm__("sta %v+1", rb);
ce_j19:
	/* drawTop = min, drawBottom = max */
	__asm__("lda %v", rt);
	__asm__("cmp %v", drawTop);
	__asm__("lda %v+1", rt);
	__asm__("sbc %v+1", drawTop);
	__asm__("bvc %g", ce_v20);
	__asm__("eor #$80");
ce_v20:
	__asm__("bpl %g", ce_j21);
	__asm__("lda %v", rt);
	__asm__("sta %v", drawTop);
	__asm__("lda %v+1", rt);
	__asm__("sta %v+1", drawTop);
ce_j21:
	__asm__("lda %v", drawBottom);
	__asm__("cmp %v", rb);
	__asm__("lda %v+1", drawBottom);
	__asm__("sbc %v+1", rb);
	__asm__("bvc %g", ce_v22);
	__asm__("eor #$80");
ce_v22:
	__asm__("bpl %g", ce_j23);
	__asm__("lda %v", rb);
	__asm__("sta %v", drawBottom);
	__asm__("lda %v+1", rb);
	__asm__("sta %v+1", drawBottom);
ce_j23:
ce_done:
	;
}
#pragma optimize(pop)
/* costume_limbs' limbs in assembly (the C below under #else: the PC's): dc_in, dc_cel_info inline */
#pragma optimize(push, off)
static void as_limbs(void) {
	/* costume_limbs' limbs (as the C under #else): dc_in and dc_cel_info inline; code holds i until the */
	/* command is read; ptr2 the command; celExtent (C) between */
	__asm__("lda #0");
	__asm__("sta %v", limb);
cl_limb:
	__asm__("lda %v", limb);
	__asm__("cmp #%b", (u8)(NUM_LIMBS));
	__asm__("bcc %g", cl_l0);
	__asm__("jmp %g", cl_end);
cl_l0:
	__asm__("lda %v", la);
	__asm__("sta ptr1");
	__asm__("lda %v+1", la);
	__asm__("sta ptr1+1");
	__asm__("lda %v", limb);
	__asm__("clc");
	__asm__("adc #%b", (u8)(offsetof(Actor, cost.curpos)));
	__asm__("tay");
	__asm__("lda (ptr1),y");
	__asm__("cmp #$FF");
	__asm__("bne %g", cl_l1);
	__asm__("jmp %g", cl_next);
cl_l1:
	__asm__("sta %v", code);
	/* stopped & 1 << limb */
	__asm__("ldy #%b", (u8)(offsetof(Actor, cost.stopped)));
	__asm__("ldx %v", limb);
	__asm__("cpx #8");
	__asm__("bcc %g", cl_s0);
	__asm__("iny");
	__asm__("txa");
	__asm__("sbc #8");
	__asm__("tax");
cl_s0:
	__asm__("lda (ptr1),y");
	__asm__("and %v,x", bitOf8);
	__asm__("beq %g", cl_s1);
	__asm__("jmp %g", cl_next);
	/* frameptr = dc.frameOffsets + limb * 2: 2 bytes in */
cl_s1:
	__asm__("lda %v", limb);
	__asm__("asl a");
	__asm__("clc");
	__asm__("adc %v+%b", dc, (u8)(offsetof(Costume, frameOffsets)));
	__asm__("sta %v", frameptr);
	__asm__("lda %v+%b", dc, (u8)(offsetof(Costume, frameOffsets) + 1));
	__asm__("adc #0");
	__asm__("sta %v+1", frameptr);
	__asm__("lda %v+1", frameptr);
	__asm__("cmp %v+1", dc);
	__asm__("bcc %g", cl_f1);
	__asm__("bne %g", cl_a1);
	__asm__("lda %v", frameptr);
	__asm__("cmp %v", dc);
	__asm__("bcc %g", cl_f1);
cl_a1:
	__asm__("lda %v", frameptr);
	__asm__("clc");
	__asm__("adc #2");
	__asm__("sta tmp1");
	__asm__("lda %v+1", frameptr);
	__asm__("adc #0");
	__asm__("sta tmp2");
	__asm__("lda %v+1", dcEnd);
	__asm__("cmp tmp2");
	__asm__("bcc %g", cl_f1);
	__asm__("bne %g", cl_o1);
	__asm__("lda %v", dcEnd);
	__asm__("cmp tmp1");
	__asm__("bcs %g", cl_o1);
cl_f1:
	__asm__("jmp %g", cl_next);
cl_o1:
	/* dc.animCmds + i: 1 byte in (ptr2) */
	__asm__("lda %v", code);
	__asm__("clc");
	__asm__("adc %v+%b", dc, (u8)(offsetof(Costume, animCmds)));
	__asm__("sta ptr2");
	__asm__("lda %v+%b", dc, (u8)(offsetof(Costume, animCmds) + 1));
	__asm__("adc #0");
	__asm__("sta ptr2+1");
	__asm__("lda ptr2+1");
	__asm__("cmp %v+1", dc);
	__asm__("bcc %g", cl_f2);
	__asm__("bne %g", cl_a2);
	__asm__("lda ptr2");
	__asm__("cmp %v", dc);
	__asm__("bcc %g", cl_f2);
cl_a2:
	__asm__("lda ptr2");
	__asm__("clc");
	__asm__("adc #1");
	__asm__("sta tmp1");
	__asm__("lda ptr2+1");
	__asm__("adc #0");
	__asm__("sta tmp2");
	__asm__("lda %v+1", dcEnd);
	__asm__("cmp tmp2");
	__asm__("bcc %g", cl_f2);
	__asm__("bne %g", cl_o2);
	__asm__("lda %v", dcEnd);
	__asm__("cmp tmp1");
	__asm__("bcs %g", cl_o2);
cl_f2:
	__asm__("jmp %g", cl_next);
cl_o2:
	/* frameptr = dc.base + RD16(frameptr) */
	__asm__("lda %v", frameptr);
	__asm__("sta ptr1");
	__asm__("lda %v+1", frameptr);
	__asm__("sta ptr1+1");
	__asm__("ldy #0");
	__asm__("lda (ptr1),y");
	__asm__("clc");
	__asm__("adc %v", dc);
	__asm__("tax");
	__asm__("iny");
	__asm__("lda (ptr1),y");
	__asm__("adc %v+1", dc);
	__asm__("sta %v+1", frameptr);
	__asm__("stx %v", frameptr);
	/* code = the command & $7F, not $7B */
	__asm__("ldy #0");
	__asm__("lda (ptr2),y");
	__asm__("and #$7F");
	__asm__("sta %v", code);
	__asm__("cmp #$7B");
	__asm__("bne %g", cl_c1);
	__asm__("jmp %g", cl_next);
	/* src = frameptr + code * 2: 2 bytes in */
cl_c1:
	__asm__("asl a");
	__asm__("clc");
	__asm__("adc %v", frameptr);
	__asm__("sta %v", src);
	__asm__("lda %v+1", frameptr);
	__asm__("adc #0");
	__asm__("sta %v+1", src);
	__asm__("lda %v+1", src);
	__asm__("cmp %v+1", dc);
	__asm__("bcc %g", cl_f3);
	__asm__("bne %g", cl_a3);
	__asm__("lda %v", src);
	__asm__("cmp %v", dc);
	__asm__("bcc %g", cl_f3);
cl_a3:
	__asm__("lda %v", src);
	__asm__("clc");
	__asm__("adc #2");
	__asm__("sta tmp1");
	__asm__("lda %v+1", src);
	__asm__("adc #0");
	__asm__("sta tmp2");
	__asm__("lda %v+1", dcEnd);
	__asm__("cmp tmp2");
	__asm__("bcc %g", cl_f3);
	__asm__("bne %g", cl_o3);
	__asm__("lda %v", dcEnd);
	__asm__("cmp tmp1");
	__asm__("bcs %g", cl_o3);
cl_f3:
	__asm__("jmp %g", cl_next);
cl_o3:
	/* src = dc.base + RD16(src): its record in */
	__asm__("lda %v", src);
	__asm__("sta ptr1");
	__asm__("lda %v+1", src);
	__asm__("sta ptr1+1");
	__asm__("ldy #0");
	__asm__("lda (ptr1),y");
	__asm__("clc");
	__asm__("adc %v", dc);
	__asm__("tax");
	__asm__("iny");
	__asm__("lda (ptr1),y");
	__asm__("adc %v+1", dc);
	__asm__("sta %v+1", src);
	__asm__("stx %v", src);
	__asm__("ldx #18");
	__asm__("lda %v+%b", dc, (u8)(offsetof(Costume, compact)));
	__asm__("beq %g", cl_n18);
	__asm__("ldx #20");
cl_n18:
	__asm__("stx tmp3");
	__asm__("lda %v+1", src);
	__asm__("cmp %v+1", dc);
	__asm__("bcc %g", cl_f4);
	__asm__("bne %g", cl_a4);
	__asm__("lda %v", src);
	__asm__("cmp %v", dc);
	__asm__("bcc %g", cl_f4);
cl_a4:
	__asm__("lda %v", src);
	__asm__("clc");
	__asm__("adc tmp3");
	__asm__("sta tmp1");
	__asm__("lda %v+1", src);
	__asm__("adc #0");
	__asm__("sta tmp2");
	__asm__("lda %v+1", dcEnd);
	__asm__("cmp tmp2");
	__asm__("bcc %g", cl_f4);
	__asm__("bne %g", cl_o4);
	__asm__("lda %v", dcEnd);
	__asm__("cmp tmp1");
	__asm__("bcs %g", cl_o4);
cl_f4:
	__asm__("jmp %g", cl_next);
cl_o4:
	/* dc_cel_info: ci from the record */
	__asm__("lda %v", src);
	__asm__("sta ptr1");
	__asm__("lda %v+1", src);
	__asm__("sta ptr1+1");
	__asm__("lda %v+%b", dc, (u8)(offsetof(Costume, compact)));
	__asm__("bne %g", cl_cmp);
	__asm__("ldy #11");
cl_cw:
	__asm__("lda (ptr1),y");
	__asm__("sta %v,y", ci);
	__asm__("dey");
	__asm__("bpl %g", cl_cw);
	__asm__("jmp %g", cl_ci);
	/* compact: w, h bytes; relX, moveX, moveY signed; relY - 64 */
cl_cmp:
	__asm__("ldy #0");
	__asm__("sty %v+1", ci);
	__asm__("sty %v+3", ci);
	__asm__("lda (ptr1),y");
	__asm__("sta %v", ci);
	__asm__("iny");
	__asm__("lda (ptr1),y");
	__asm__("sta %v+2", ci);
	__asm__("ldy #2");
	__asm__("ldx #0");
	__asm__("lda (ptr1),y");
	__asm__("bpl %g", cl_x2);
	__asm__("dex");
cl_x2:
	__asm__("sta %v+4", ci);
	__asm__("stx %v+5", ci);
	__asm__("ldy #4");
	__asm__("ldx #0");
	__asm__("lda (ptr1),y");
	__asm__("bpl %g", cl_x4);
	__asm__("dex");
cl_x4:
	__asm__("sta %v+8", ci);
	__asm__("stx %v+9", ci);
	__asm__("ldy #5");
	__asm__("ldx #0");
	__asm__("lda (ptr1),y");
	__asm__("bpl %g", cl_x5);
	__asm__("dex");
cl_x5:
	__asm__("sta %v+10", ci);
	__asm__("stx %v+11", ci);
	__asm__("ldy #3");
	__asm__("ldx #0");
	__asm__("lda (ptr1),y");
	__asm__("sec");
	__asm__("sbc #64");
	__asm__("bcs %g", cl_y3);
	__asm__("dex");
cl_y3:
	__asm__("sta %v+6", ci);
	__asm__("stx %v+7", ci);
	/* xmoveCur = xMove + relX, ymoveCur = yMove + relY, xMove += moveX, yMove -= moveY */
cl_ci:
	__asm__("lda %v", xMove);
	__asm__("clc");
	__asm__("adc %v+4", ci);
	__asm__("sta %v", xmoveCur);
	__asm__("lda %v+1", xMove);
	__asm__("adc %v+5", ci);
	__asm__("sta %v+1", xmoveCur);
	__asm__("lda %v", yMove);
	__asm__("clc");
	__asm__("adc %v+6", ci);
	__asm__("sta %v", ymoveCur);
	__asm__("lda %v+1", yMove);
	__asm__("adc %v+7", ci);
	__asm__("sta %v+1", ymoveCur);
	__asm__("lda %v", xMove);
	__asm__("clc");
	__asm__("adc %v+8", ci);
	__asm__("sta %v", xMove);
	__asm__("lda %v+1", xMove);
	__asm__("adc %v+9", ci);
	__asm__("sta %v+1", xMove);
	__asm__("lda %v", yMove);
	__asm__("sec");
	__asm__("sbc %v+10", ci);
	__asm__("sta %v", yMove);
	__asm__("lda %v+1", yMove);
	__asm__("sbc %v+11", ci);
	__asm__("sta %v+1", yMove);
	/* ceX = actorX +- xmoveCur, ceY = actorY + ymoveCur, ceW, ceH */
	__asm__("lda %v", ceRight);
	__asm__("beq %g", cl_lf);
	__asm__("lda %v", actorX);
	__asm__("clc");
	__asm__("adc %v", xmoveCur);
	__asm__("sta %v", ceX);
	__asm__("lda %v+1", actorX);
	__asm__("adc %v+1", xmoveCur);
	__asm__("jmp %g", cl_cx);
cl_lf:
	__asm__("lda %v", actorX);
	__asm__("sec");
	__asm__("sbc %v", xmoveCur);
	__asm__("sta %v", ceX);
	__asm__("lda %v+1", actorX);
	__asm__("sbc %v+1", xmoveCur);
cl_cx:
	__asm__("sta %v+1", ceX);
	__asm__("lda %v", actorY);
	__asm__("clc");
	__asm__("adc %v", ymoveCur);
	__asm__("sta %v", ceY);
	__asm__("lda %v+1", actorY);
	__asm__("adc %v+1", ymoveCur);
	__asm__("sta %v+1", ceY);
	__asm__("lda %v", ci);
	__asm__("sta %v", ceW);
	__asm__("lda %v+1", ci);
	__asm__("sta %v+1", ceW);
	__asm__("lda %v+2", ci);
	__asm__("sta %v", ceH);
	__asm__("lda %v+3", ci);
	__asm__("sta %v+1", ceH);
	__asm__("jsr %v", as_celext);
	/* the cel: record = src - dc.base, x0 = ceX, y0 = ceY; cp++, ncel++ */
	__asm__("lda %v", cp);
	__asm__("sta ptr1");
	__asm__("lda %v+1", cp);
	__asm__("sta ptr1+1");
	__asm__("ldy #0");
	__asm__("lda %v", src);
	__asm__("sec");
	__asm__("sbc %v", dc);
	__asm__("sta (ptr1),y");
	__asm__("iny");
	__asm__("lda %v+1", src);
	__asm__("sbc %v+1", dc);
	__asm__("sta (ptr1),y");
	__asm__("iny");
	__asm__("lda %v", ceX);
	__asm__("sta (ptr1),y");
	__asm__("iny");
	__asm__("lda %v+1", ceX);
	__asm__("sta (ptr1),y");
	__asm__("iny");
	__asm__("lda %v", ceY);
	__asm__("sta (ptr1),y");
	__asm__("iny");
	__asm__("lda %v+1", ceY);
	__asm__("sta (ptr1),y");
	__asm__("lda %v", cp);
	__asm__("clc");
	__asm__("adc #%b", (u8)(sizeof(GfxCel)));
	__asm__("sta %v", cp);
	__asm__("bcc %g", cl_cp);
	__asm__("inc %v+1", cp);
cl_cp:
	__asm__("inc %v", ncel);
cl_next:
	__asm__("inc %v", limb);
	__asm__("jmp %g", cl_limb);
cl_end:
	;
}
#pragma optimize(pop)
#endif
static u8 costume_limbs(Actor *a, u8 toRight) {
#ifndef __CC65__
	static u16 i;
#endif
	la = a, ceRight = toRight, ncel = 0, cp = gfx_actor.cel;
	dcEnd = dc.base + dc.size;
	actorX = la->x - xStart * 8;
	actorY = la->y - la->elevation;
	drawTop = 0x7FFF;
	drawBottom = 0;
	memset(la->usage, 0, sizeof(la->usage));
	/* GF_OLD_BUNDLE */
	xMove = -72;
	yMove = -100;
#ifdef __CC65__
	as_limbs();
#else
	for (limb = 0; limb < NUM_LIMBS; limb++) {
		/* drawLimb (limbs NUM_LIMBS-15: never animated, so never drawn) */
		if (la->cost.curpos[limb] == 0xFF || (la->cost.stopped & (1u << limb))) continue;
		i = la->cost.curpos[limb];
		frameptr = dc.frameOffsets + limb * 2;
		dcQ = frameptr;
		if (!dc_in(2)) continue;
		dcQ = dc.animCmds + i;
		if (!dc_in(1)) continue;
		frameptr = dc.base + RD16(frameptr);
		code = dc.animCmds[i] & 0x7F;
		if (code == 0x7B) continue;
		src = frameptr + code * 2;
		dcQ = src;
		if (!dc_in(2)) continue;
		src = dc.base + RD16(src);
		dcQ = src;
		if (!dc_in(CEL_REC_SPAN(dc.compact))) continue;
		dc_cel_info();
		xmoveCur = xMove + cRelX;
		ymoveCur = yMove + cRelY;
		xMove += cMoveX;
		yMove -= cMoveY;
		if (ceRight) ceX = actorX + xmoveCur;
		else ceX = actorX - xmoveCur;
		ceY = actorY + ymoveCur, ceW = cW, ceH = cH;
		celExtent();
		cp->record = (u16)(src - dc.base), cp->x0 = ceX, cp->y0 = ceY;
		cp++, ncel++;
	}
#endif
	return ncel;
}
#ifdef __CC65__
#pragma codesize(pop)
#endif

#ifdef __CC65__
#pragma codesize(push, 100) /* (as -O: its bank's functions fit with -Oi) */
#endif
#if defined(CTIME) && defined(__CC65__) /* (a measurement: src/gfx/compose.c cte) */
void __fastcall__ ce(u8 i);
#define CE(i) ce(i);
#else
#define CE(i)
#endif
static Actor *cdA; /* (costume_draw's: statics, which cc65 reaches without its stack helpers, and
                    * cd_setup too) */
static u8 cdRight, cdZbuf;
#ifdef __CC65__
#define CD_A(f) ((u8)offsetof(Actor, f))
#pragma optimize(push, off)
/* costume_draw's setup in assembly (the C under #else: the PC's): the palette, cdRight (setFacing),
 * cdZbuf; A 1: a box out of range, the C's to do (getMaskFromBox's fatal error) */
static u8 cd_setup(void) {
	__asm__("lda %v", cdA);
	__asm__("sta ptr1");
	__asm__("lda %v+1", cdA);
	__asm__("sta ptr1+1");
	/* the palette: the actor's (LIGHTMODE_actor_use_colors), else all 8 but 12 (0) */
	__asm__("lda %v+%w", G, (unsigned)(offsetof(Engine, vars) + 2 * VAR_CURRENT_LIGHTS));
	__asm__("and #8");
	__asm__("beq %g", cs_dark);
	__asm__("ldy #%b", (u8)(offsetof(Actor, palette) + 15));
	__asm__("ldx #15");
cs_pc:
	__asm__("lda (ptr1),y");
	__asm__("sta %v,x", gfx_actor);
	__asm__("dey");
	__asm__("dex");
	__asm__("bpl %g", cs_pc);
	__asm__("bmi %g", cs_p2);
cs_dark:
	__asm__("lda #8");
	__asm__("ldx #15");
cs_pd:
	__asm__("sta %v,x", gfx_actor);
	__asm__("dex");
	__asm__("bpl %g", cs_pd);
	__asm__("lda #0");
	__asm__("sta %v+12", gfx_actor);
cs_p2:
	/* palette[dc.palette[0] & 15] = palette[0] */
	__asm__("lda %v+%b", dc, (u8)offsetof(Costume, palette));
	__asm__("sta ptr2");
	__asm__("lda %v+%b", dc, (u8)(offsetof(Costume, palette) + 1));
	__asm__("sta ptr2+1");
	__asm__("ldy #0");
	__asm__("lda (ptr2),y");
	__asm__("and #15");
	__asm__("tax");
	__asm__("lda %v", gfx_actor);
	__asm__("sta %v,x", gfx_actor);
	/* cdRight: newDirToOldDir(facing) != 0 (facing not 251-289) || dc.mirror */
	__asm__("ldx #1");
	__asm__("ldy #%b", (u8)(CD_A(facing) + 1));
	__asm__("lda (ptr1),y");
	__asm__("bmi %g", cs_r);
	__asm__("beq %g", cs_f0);
	__asm__("cmp #1");
	__asm__("bne %g", cs_r);
	__asm__("dey");
	__asm__("lda (ptr1),y");
	__asm__("cmp #34");
	__asm__("bcs %g", cs_r);
	__asm__("bcc %g", cs_mir);
cs_f0:
	__asm__("dey");
	__asm__("lda (ptr1),y");
	__asm__("cmp #251");
	__asm__("bcc %g", cs_r);
cs_mir:
	__asm__("ldx %v+%b", dc, (u8)offsetof(Costume, mirror));
cs_r:
	__asm__("stx %v", cdRight);
	/* cdZbuf: forceClip, else 0 with the NeverClip class, else the walkbox's mask, at most 1 */
	__asm__("ldy #%b", CD_A(forceClip));
	__asm__("lda (ptr1),y");
	__asm__("bne %g", cs_z);
	__asm__("ldy #%b", CD_A(number));
	__asm__("lda (ptr1),y");
	__asm__("tax");
	__asm__("lda %v+%w,x", G, (unsigned)offsetof(Engine, actorClass));
	__asm__("and #%b", (u8)(1 << (kObjectClassNeverClip - 17)));
	__asm__("bne %g", cs_z0);
	__asm__("lda %v+%w", G, (unsigned)offsetof(Engine, boxesSize));
	__asm__("ora %v+%w", G, (unsigned)offsetof(Engine, boxesSize) + 1);
	__asm__("beq %g", cs_z);
	__asm__("ldy #%b", CD_A(walkbox));
	__asm__("lda (ptr1),y");
	__asm__("cmp #$FF");
	__asm__("beq %g", cs_z0);
	__asm__("sta tmp1");
	__asm__("lda %v+%w", G, (unsigned)offsetof(Engine, boxes));
	__asm__("sta ptr2");
	__asm__("lda %v+%w", G, (unsigned)offsetof(Engine, boxes) + 1);
	__asm__("sta ptr2+1");
	__asm__("ldy #0");
	__asm__("lda (ptr2),y");
	__asm__("cmp tmp1");
	__asm__("bne %g", cs_b1);
	__asm__("dec tmp1");
cs_b1:
	__asm__("lda tmp1");
	__asm__("cmp (ptr2),y");
	__asm__("bcc %g", cs_b2);
	__asm__("lda #1"); /* (out of range: the C's) */
	__asm__("rts");
cs_b2:
	/* boxes[b * 18 + 17]: ptr2 += b * 16 + b * 2 */
	__asm__("lda #0");
	__asm__("sta tmp2");
	__asm__("lda tmp1");
	__asm__("asl a");
	__asm__("asl a");
	__asm__("asl a");
	__asm__("rol tmp2");
	__asm__("asl a");
	__asm__("rol tmp2");
	__asm__("sta tmp3"); /* (b * 16, low; tmp2 its high) */
	__asm__("lda tmp1");
	__asm__("asl a"); /* (b * 2 < 256: b < MAX_BOXES) */
	__asm__("clc");
	__asm__("adc tmp3");
	__asm__("bcc %g", cs_b3);
	__asm__("inc tmp2");
	__asm__("clc");
cs_b3:
	__asm__("adc ptr2");
	__asm__("sta ptr2");
	__asm__("lda tmp2");
	__asm__("adc ptr2+1");
	__asm__("sta ptr2+1");
	__asm__("ldy #17");
	__asm__("lda (ptr2),y");
	__asm__("cmp #2");
	__asm__("bcc %g", cs_z);
	__asm__("lda #1");
	__asm__("bne %g", cs_z);
cs_z0:
	__asm__("lda #0");
cs_z:
	__asm__("sta %v", cdZbuf);
	__asm__("lda #0");
	return (u8)__AX__;
}
#pragma optimize(pop)
#endif
void costume_draw(Actor *a_, int xstartStrip, int mainHeight, u8 masked) {
#define a cdA
#define toRight cdRight
	static u8 b;
	a = a_;
	CE(12)
	if (!a->costume || costume_load_draw(a->costume)) { CE(15) return; }
	CE(15)
	mainH = mainHeight;
	xStart = xstartStrip;
#ifdef __CC65__
	if (cd_setup()) { /* (a box out of range: getMaskFromBox's fatal error) */
		cdZbuf = getMaskFromBox(a->walkbox);
		if (cdZbuf > 1) cdZbuf = 1;
	}
	(void)b;
#else
	/* setPalette, GF_OLD_BUNDLE */
	if (VAR(VAR_CURRENT_LIGHTS) & 8) { /* LIGHTMODE_actor_use_colors */
		memcpy(gfx_actor.palette, a->palette, 16);
	} else {
		memset(gfx_actor.palette, 8, 16);
		gfx_actor.palette[12] = 0;
	}
	gfx_actor.palette[dc.palette[0] & 15] = gfx_actor.palette[0];
	/* setFacing */
	toRight = newDirToOldDir(a->facing) != 0 || dc.mirror;
#ifndef __CC65__ /* (the PC build's check) */
	if (!(G.actorClass[a->number] & 1 << (kObjectClassNeverClip - 17)) != !getClass(a->number, kObjectClassNeverClip))
		abort();
#endif
	/* cdZbuf: forceClip, NeverClip class, else the walkbox mask (clamped to _numZBuffer - 1 = 1) */
	if (a->forceClip) {
		cdZbuf = a->forceClip;
	} else if (G.actorClass[a->number] & 1 << (kObjectClassNeverClip - 17)) {
		/* (getClass(a->number, kObjectClassNeverClip), as object.c's class_bit finds it, here: on the C64
		 * a call would load another overlay bank, then this one again, for each actor) */
		cdZbuf = 0;
	} else {
		/* (getMaskFromBox(a->walkbox), here: on the C64 a call would load the boxes' bank, then this one
		 * again, for each actor; a box out of range is its fatal error) */
		b = a->walkbox;
		cdZbuf = 0;
		if (G.boxesSize && b != INVALID_BOX) {
			if (G.boxes[0] == b) b--; /* (version <= 4 quirk) */
			if (b < G.boxes[0]) cdZbuf = G.boxes[b * 18 + 17];
			else cdZbuf = getMaskFromBox(a->walkbox);
		}
#ifndef __CC65__ /* (the PC build's check) */
		if (cdZbuf != getMaskFromBox(a->walkbox)) abort();
#endif
		if (cdZbuf > 1) cdZbuf = 1;
	}
#endif
	CE(16)
	gfx_actor.n = costume_limbs(a, toRight);
	CE(17)
	gfx_actor.xstartStrip = xstartStrip, gfx_actor.mainHeight = mainHeight;
	gfx_actor.masked = masked, gfx_actor.costume = a->costume, gfx_actor.zbuf = cdZbuf;
	gfx_actor.dir = 1;
	if (!toRight) gfx_actor.dir = -1;
	gfx_actor_draw();
	CE(18)
	/* (int16_t)0x7fffffff, loomrt's top when no cel was drawn */
	if (drawTop == 0x7FFF) a->top = -1;
	else a->top = drawTop;
	a->bottom = drawBottom;
#undef a
#undef toRight
}
#ifdef __CC65__
#pragma codesize(pop)
#endif
