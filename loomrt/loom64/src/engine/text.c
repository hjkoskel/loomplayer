/* loom64: messages and strings, the logic side. Ported by hand from loomrt src/text.c (ScummVM
 * engines/scumm/string.cpp printString, displayDialog, handleNextCharsetCode, convertMessageToString,
 * and actor.cpp actorTalk, stopTalk, version 3) to C89. What the logic sees is kept: the message
 * state, the talk delay (VAR_CHARINC per character), talk animations, strings; each character goes
 * to the platform (charset.c). GPLv2+. */
#include <string.h>

#include "arena.h"
#include "charset.h"
#include "engine.h"
#include "fatal.h"
#include "hooks.h"

u8 *string_ptr(int idx) {
	if (idx < 0 || idx >= NUM_STRINGS) return 0;
	return arena_ptr(AR_STRING + idx);
}

void loadPtrToString(u8 idx, const u8 *src) {
	u8 fromScript = src == 0;
	int len;
	u8 *p;
	if (fromScript) src = G.scriptOrg + G.pc;
	len = resStrLen(src) + 1;
	if (idx >= NUM_STRINGS) { vm_fatal(F_STRING); return; }
	/* ScummVM permits accesses up to SAFETY_AREA bytes past the end */
	p = arena_alloc(AR_STRING + idx, len + 2);
	if (!p) return;
	memcpy(p, src, len);
	G.stringSize[idx] = len;
	if (fromScript) G.pc += len;
}

/* "%d" */
static int convertIntMessage(u8 *dst, int dstSize, u16 var) {
	static char buf[12];
	vint v = vm_read_var(var);
	u32 u;
	int n = 0, i;
	u8 neg = v < 0;
	u = neg ? (u32)0 - (u32)v : (u32)v;
	do {
		buf[n++] = (char)('0' + u % 10);
		u /= 10;
	} while (u);
	if (neg) buf[n++] = '-';
	if (n >= dstSize) n = dstSize - 1;
	for (i = 0; i < n; i++) dst[i] = buf[n - 1 - i];
	dst[n] = 0;
	return n;
}

static int convertVerbMessage(u8 *dst, int dstSize, u16 var) {
	vint num = vm_read_var(var);
	u8 k;
	const u8 *ptr;
	if (num) {
		for (k = 1; k < NUM_VERBS; k++) {
			if (num == G.verbs[k].verbid && !G.verbs[k].type && !G.verbs[k].saveid) {
				ptr = arena_ptr(AR_VERB + k);
				return ptr ? convertMessageToString(ptr, dst, dstSize) : 0;
			}
		}
	}
	return 0;
}

static int convertNameMessage(u8 *dst, int dstSize, u16 var) {
	vint num = vm_read_var(var);
	const u8 *ptr;
	if (num) {
		ptr = getObjOrActorName((u16)num);
		if (ptr) return convertMessageToString(ptr, dst, dstSize);
	}
	return 0;
}

static int convertStringMessage(u8 *dst, int dstSize, u16 var) {
	vint v = vm_read_var(var); /* version 3 */
	const u8 *p = string_ptr((int)v);
	if (v >= 0 && v < NUM_STRINGS && p) return convertMessageToString(p, dst, dstSize);
	return 0;
}

int convertMessageToString(const u8 *msg, u8 *dst, int dstSize) {
	u8 *start = dst, *end = dst + dstSize;
	u16 num = 0, val;
	u8 chr;
	if (!msg) return 0;
	for (;;) {
		chr = msg[num++];
		if (chr == 0) break;
		if (chr == 0xFF) {
			chr = msg[num++];
			if (chr == 1 || chr == 2 || chr == 3 || chr == 8) {
				*dst++ = 0xFF;
				*dst++ = chr;
			} else {
				val = msg[num] | (msg[num + 1] << 8);
				switch (chr) {
				case 4: dst += convertIntMessage(dst, (int)(end - dst), val); break;
				case 5: dst += convertVerbMessage(dst, (int)(end - dst), val); break;
				case 6: dst += convertNameMessage(dst, (int)(end - dst), val); break;
				case 7: dst += convertStringMessage(dst, (int)(end - dst), val); break;
				case 9: case 10: case 12: case 13: case 14:
					*dst++ = 0xFF;
					*dst++ = chr;
					*dst++ = msg[num + 0];
					*dst++ = msg[num + 1];
					break;
				default:
					num -= 2;
				}
				num += 2;
			}
		} else {
			if (chr != '@') *dst++ = chr;
		}
		if (dst >= end - 4) {
			vm_fatal(F_STRING);
			break;
		}
	}
	*dst = 0;
	return (int)(dst - start);
}

void restoreCharsetBg(void) {
	G.nextLeft = G.string[0].cur.xpos;
	G.nextTop = G.string[0].cur.ypos + G.screenTop;
	if (CS.hasMask) {
		CS.hasMask = 0;
		CS.strLeft = -1;
		CS.left = -1;
		/* the main screen has a back buffer: only the text surface goes; the
		 * single-buffered text and verb screens are cleared to black */
		if (CS.textScreen == 1)
			render_clear_text();
		else if (CS.textScreen == 0)
			render_fill_rows(0, G.screenB, 0);
		else
			render_fill_rows(G.screenH, SCREEN_H, 0);
	}
}

void stopTalk(void) {
	u8 act;
	Actor *a;
	G.haveMsg = 0;
	G.talkDelay = 0;
	act = getTalkingActor();
	if (act && act < 0x80) {
		a = derefActor(act);
		if (a && isInCurrentRoom(a) && G.useTalkAnims) {
			runActorTalkScript(a, a->talkStopFrame);
			G.useTalkAnims = 0;
		}
		setTalkingActor(0xFF);
	}
	G.keepText = 0;
	restoreCharsetBg();
}

/* handleNextCharsetCode: returns 0 on wait/end codes (2, 3) */
static u8 handleNextCharsetCode(Actor *a, u8 *code) {
	u8 c = 0, endLoop = 0;
	const u8 *buffer = G.charsetBuffer + G.charsetBufPos;
	while (!endLoop) {
		c = *buffer++;
		if (!(c == 0xFF || c == 0xFE)) break;
		c = *buffer++;
		switch (c) {
		case 1:
			c = 13;
			G.msgCount = SCREEN_W;
			endLoop = 1;
			break;
		case 2:
			G.haveMsg = 0;
			G.keepText = 1;
			endLoop = 1;
			break;
		case 3:
			G.haveMsg = 0xFF;
			G.keepText = 0;
			G.msgCount = 0;
			endLoop = 1;
			break;
		case 8:
			break;
		case 9:
			if (a) startAnimActor(a, (u8)RD16(buffer));
			buffer += 2;
			break;
		case 10:
			buffer += 14;
			break;
		case 12: {
			u16 color = RD16(buffer);
			buffer += 2;
			if (color == 0xFF) charset_set_color(G.charsetColor, 0);
			else charset_set_color((u8)color, 0);
			break;
		}
		case 13:
			buffer += 2;
			break;
		case 14: {
			u8 oldy = charset_font_height();
			charset_set_cur(*buffer++);
			buffer += 2;
			G.nextTop -= charset_font_height() - oldy;
			break;
		}
		default:
			vm_fatal(F_STRING);
			return 0;
		}
	}
	G.charsetBufPos = (int)(buffer - G.charsetBuffer);
	*code = c;
	return c != 2 && c != 3;
}

static void newLine(void) {
	G.nextLeft = G.string[0].cur.xpos;
	if (CS.center) {
		G.nextLeft -= charset_get_string_width(0, G.charsetBuffer + G.charsetBufPos) / 2;
		if (G.nextLeft < 0) G.nextLeft = 0;
	}
	if (G.string[0].cur.height)
		G.nextTop += G.string[0].cur.height;
	else
		G.nextTop += charset_font_height();
}

/* displayDialog's characters, until a wait or the end: a function of its own so that on the C64 it is in the
 * bank of charset_print_char (the plan's glyphclr) with handleNextCharsetCode, and a message copies that bank in
 * once, not that bank and displayDialog's back for each character */
static void dialog_chars(Actor *a) {
	u8 c = 0;
	while (handleNextCharsetCode(a, &c) && !G.fatal) {
		if (c == 0) {
			G.haveMsg = 1;
			G.keepText = 0;
			G.msgCount = 0;
			break;
		}
		if (c == 13) {
			newLine();
			continue;
		}
		if (G.nextLeft >= SCREEN_W) G.nextLeft = SCREEN_W; /* version 3 */
		CS.left = G.nextLeft;
		CS.top = G.nextTop;
		charset_print_char(c, 0);
		G.msgCount += 1;
		G.nextLeft = CS.left;
		G.nextTop = CS.top;
		G.talkDelay += (int)VAR(VAR_CHARINC);
	}
}

void displayDialog(void) {
	Actor *a = 0;
	TextStyle *s = &G.string[0].cur;
	if (!G.haveMsg) return;

	if (getTalkingActor() != 0xFF) a = derefActorSafe(getTalkingActor());

	if (a && s->overhead) {
		s->xpos = a->x - G.screenStartStrip * 8;
		s->ypos = a->y - a->elevation - G.screenTop;
		/* version 3: VAR_V5_TALK_STRING_Y does not exist, so no adjustment */
		if (s->ypos < 1) s->ypos = 1;
		if (s->xpos < 80) s->xpos = 80;
		if (s->xpos > SCREEN_W - 80) s->xpos = SCREEN_W - 80;
	}

	CS.top = s->ypos + G.screenTop;
	CS.startLeft = CS.left = s->xpos;
	CS.right = s->right;
	CS.center = s->center;
	charset_set_color(G.charsetColor, 0);
	if (a && a->charset)
		charset_set_cur(a->charset);
	else
		charset_set_cur(s->charset);

	if (G.talkDelay) return;

	if (G.haveMsg == 1) {
		stopTalk();
		return;
	}

	/* LOOM: no talk animation for an empty message */
	if (a && !s->noTalkAnim && G.charsetBuffer[G.charsetBufPos]) {
		runActorTalkScript(a, a->talkStartFrame);
		G.useTalkAnims = 1;
	}

	G.talkDelay = 60; /* VAR_DEFAULT_TALK_DELAY does not exist in v3 */

	if (!G.keepText) {
		restoreCharsetBg();
		G.msgCount = 0;
	}

	if (CS.center) {
		G.nextLeft -= charset_get_string_width(0, G.charsetBuffer + G.charsetBufPos) / 2;
		if (G.nextLeft < 0) G.nextLeft = 0;
	}

	CS.disableOffsX = CS.firstChar = !G.keepText;

	dialog_chars(a);
}

void actorTalk(const u8 *msg) {
	u8 oldact;
	Actor *a;
	convertMessageToString(msg, G.charsetBuffer, sizeof(G.charsetBuffer));
	if (G.actorToPrintStrFor == 0xFF) {
		if (!G.keepText) stopTalk();
		setTalkingActor(0xFF);
	} else {
		a = derefActor(G.actorToPrintStrFor);
		if (!a) return;
		if (!isInCurrentRoom(a)) {
			oldact = 0xFF;
		} else {
			if (!G.keepText) stopTalk();
			setTalkingActor(a->number);
			if (!G.string[0].cur.noTalkAnim && G.charsetBuffer[0]) {
				runActorTalkScript(a, a->talkStartFrame);
				G.useTalkAnims = 1;
			}
			oldact = getTalkingActor();
		}
		if (oldact >= 0x80) return;
	}

	if (getTalkingActor() > 0x7F) {
		G.charsetColor = G.string[0].cur.color;
	} else {
		a = derefActor(getTalkingActor());
		G.charsetColor = a ? a->talkColor : 15;
	}
	G.charsetBufPos = 0;
	G.talkDelay = 0;
	G.haveMsg = 0xFF;
	VAR(VAR_HAVE_MSG) = 0xFF;
	G.haveActorSpeechMsg = 1;
	displayDialog();
}

void drawString(u8 a, const u8 *msg) {
	static u8 buf[270];
	u16 i;
	u8 c, shadowModeFlag, fontHeight;
	StringTab *st = &G.string[a];
	convertMessageToString(msg, buf, sizeof(buf));

	CS.top = st->cur.ypos + G.screenTop;
	CS.startLeft = CS.left = st->cur.xpos;
	CS.right = st->cur.right;
	CS.center = st->cur.center;
	charset_set_color(st->cur.color, 0);
	CS.disableOffsX = CS.firstChar = 1;
	charset_set_cur(st->cur.charset);

	shadowModeFlag = CS.top < G.screenH; /* main virtual screen */
	fontHeight = charset_font_height();

	if (CS.center) CS.left -= charset_get_string_width(a, buf) / 2;
	if (!buf[0]) {
		CS.strLeft = CS.left;
		CS.strTop = CS.top;
		CS.strRight = CS.left;
		CS.strBottom = CS.top;
	}
	for (i = 0; (c = buf[i++]) != 0;) {
		if (c == 0xFF || c == 0xFE) {
			c = buf[i++];
			switch (c) {
			case 9: case 10: case 13: case 14:
				i += 2;
				break;
			case 1: case 8:
				if (CS.center)
					CS.left = CS.startLeft - charset_get_string_width(a, buf + i);
				else
					CS.left = CS.startLeft;
				if (G.string[0].cur.height)
					G.nextTop += G.string[0].cur.height;
				else
					CS.top += fontHeight;
				break;
			case 12: {
				u16 color = buf[i] + (buf[i + 1] << 8);
				i += 2;
				if (color == 0xFF) charset_set_color(st->cur.color, shadowModeFlag);
				else charset_set_color((u8)color, shadowModeFlag);
				break;
			}
			default:
				break;
			}
		} else {
			charset_print_char(c, 1);
		}
	}
	if (a == 0) {
		G.nextLeft = CS.left;
		G.nextTop = CS.top;
	}
	st->cur.xpos = CS.strRight;
}

void printString(u8 m, const u8 *msg) {
	switch (m) {
	case 0: actorTalk(msg); break;
	case 1: drawString(1, msg); break;
	default: break; /* 2 debugMessage, 3 showMessageDialog: not used by Loom's scripts */
	}
}
