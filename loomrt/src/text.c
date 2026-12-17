/* loomrt - messages and strings.
 * Port of ScummVM engines/scumm/string.cpp (printString, displayDialog,
 * handleNextCharsetCode, newLine, drawString, convertMessageToString) and
 * actor.cpp (actorTalk, stopTalk) for version 3. GPLv2+. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "charset.h"
#include "render.h"
#include "vm_internal.h"

void string_load_default(int slot) { G.string[slot].cur = G.string[slot].def; }
void string_save_default(int slot) { G.string[slot].def = G.string[slot].cur; }

int charset_string_width(const uint8_t *s) { return charset_get_string_width(0, s); }

void loadPtrToString(int idx, const uint8_t *src) {
	int fromScript = src == NULL;
	if (fromScript) src = G.scriptOrg + G.pc;
	int len = resStrLen(src) + 1;
	if (idx < 0 || idx >= NUM_STRINGS) {
		vm_fatal("string index %d out of range", idx);
		return;
	}
	free(G.strings[idx]);
	/* ScummVM permits accesses up to SAFETY_AREA bytes past the end */
	G.strings[idx] = calloc((size_t)len + 2, 1);
	memcpy(G.strings[idx], src, (size_t)len);
	G.stringSize[idx] = len;
	if (fromScript) G.pc += len;
}

static int convertIntMessage(uint8_t *dst, int dstSize, int var) {
	return snprintf((char *)dst, (size_t)dstSize, "%d", vm_read_var(var));
}

static int convertVerbMessage(uint8_t *dst, int dstSize, int var) {
	int num = vm_read_var(var);
	if (num) {
		for (int k = 1; k < NUM_VERBS; k++) {
			if (num == G.verbs[k].verbid && !G.verbs[k].type && !G.verbs[k].saveid) {
				const uint8_t *ptr = G.verbs[k].data;
				return ptr ? convertMessageToString(ptr, dst, dstSize) : 0;
			}
		}
	}
	return 0;
}

static int convertNameMessage(uint8_t *dst, int dstSize, int var) {
	int num = vm_read_var(var);
	if (num) {
		const uint8_t *ptr = getObjOrActorName(num);
		if (ptr) return convertMessageToString(ptr, dst, dstSize);
	}
	return 0;
}

static int convertStringMessage(uint8_t *dst, int dstSize, int var) {
	var = vm_read_var(var); /* version 3 */
	if (var >= 0 && var < NUM_STRINGS && G.strings[var])
		return convertMessageToString(G.strings[var], dst, dstSize);
	return 0;
}

int convertMessageToString(const uint8_t *msg, uint8_t *dst, int dstSize) {
	uint8_t *start = dst, *end = dst + dstSize;
	unsigned num = 0;
	if (!msg) return 0;
	for (;;) {
		uint8_t chr = msg[num++];
		if (chr == 0) break;
		if (chr == 0xFF) {
			chr = msg[num++];
			if (chr == 1 || chr == 2 || chr == 3 || chr == 8) {
				*dst++ = 0xFF;
				*dst++ = chr;
			} else {
				int val = msg[num] | (msg[num + 1] << 8);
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
			vm_fatal("convertMessageToString: buffer overflow");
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
	G.haveMsg = 0;
	G.talkDelay = 0;
	int act = getTalkingActor();
	if (act && act < 0x80) {
		Actor *a = derefActor(act, "stopTalk");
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
static int handleNextCharsetCode(Actor *a, int *code) {
	int c = 0;
	int endLoop = 0;
	uint8_t *buffer = G.charsetBuffer + G.charsetBufPos;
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
		case 9: {
			int frme = buffer[0] | (buffer[1] << 8);
			buffer += 2;
			if (a) startAnimActor(a, frme);
			break;
		}
		case 10:
			buffer += 14;
			break;
		case 12: {
			int color = buffer[0] | (buffer[1] << 8);
			buffer += 2;
			charset_set_color(color == 0xFF ? G.charsetColor : color, 0);
			break;
		}
		case 13:
			buffer += 2;
			break;
		case 14: {
			int oldy = charset_font_height();
			charset_set_cur(*buffer++);
			buffer += 2;
			G.nextTop -= charset_font_height() - oldy;
			break;
		}
		default:
			vm_fatal("handleNextCharsetCode: invalid code %d", c);
			return 0;
		}
	}
	G.charsetBufPos = (int)(buffer - G.charsetBuffer);
	*code = c;
	return c != 2 && c != 3;
}

static int newLine(void) {
	G.nextLeft = G.string[0].cur.xpos;
	if (CS.center) {
		int stringWidth = charset_get_string_width(0, G.charsetBuffer + G.charsetBufPos);
		G.nextLeft -= stringWidth / 2;
		if (G.nextLeft < 0) G.nextLeft = 0;
	}
	if (G.string[0].cur.height)
		G.nextTop += G.string[0].cur.height;
	else
		G.nextTop += charset_font_height();
	return 1;
}

void displayDialog(void) {
	Actor *a = NULL;
	if (!G.haveMsg) return;

	if (getTalkingActor() != 0xFF) a = derefActorSafe(getTalkingActor(), "displayDialog");

	if (a && G.string[0].cur.overhead) {
		G.string[0].cur.xpos = (int16_t)(a->x - G.screenStartStrip * 8);
		G.string[0].cur.ypos = (int16_t)(a->y - a->elevation - G.screenTop);
		/* version 3: VAR_V5_TALK_STRING_Y does not exist, so no adjustment */
		if (G.string[0].cur.ypos < 1) G.string[0].cur.ypos = 1;
		if (G.string[0].cur.xpos < 80) G.string[0].cur.xpos = 80;
		if (G.string[0].cur.xpos > SCREEN_W - 80) G.string[0].cur.xpos = SCREEN_W - 80;
	}

	CS.top = G.string[0].cur.ypos + G.screenTop;
	CS.startLeft = CS.left = G.string[0].cur.xpos;
	CS.right = G.string[0].cur.right;
	CS.center = G.string[0].cur.center;
	charset_set_color(G.charsetColor, 0);
	if (a && a->charset)
		charset_set_cur(a->charset);
	else
		charset_set_cur(G.string[0].cur.charset);

	if (G.talkDelay) return;

	if (G.haveMsg == 1) {
		stopTalk();
		return;
	}

	/* LOOM: no talk animation for an empty message */
	if (a && !G.string[0].cur.noTalkAnim && G.charsetBuffer[G.charsetBufPos]) {
		runActorTalkScript(a, a->talkStartFrame);
		G.useTalkAnims = 1;
	}

	G.talkDelay = 60; /* VAR_DEFAULT_TALK_DELAY does not exist in v3 */

	if (!G.keepText) {
		restoreCharsetBg();
		G.msgCount = 0;
	}

	if (CS.center) {
		int stringWidth = charset_get_string_width(0, G.charsetBuffer + G.charsetBufPos);
		G.nextLeft -= stringWidth / 2;
		if (G.nextLeft < 0) G.nextLeft = 0;
	}

	CS.disableOffsX = CS.firstChar = !G.keepText;

	int c = 0;
	while (handleNextCharsetCode(a, &c) && !G.fatal) {
		if (c == 0) {
			G.haveMsg = 1;
			G.keepText = 0;
			G.msgCount = 0;
			break;
		}
		if (c == 13) {
			if (!newLine()) break;
			continue;
		}
		if (G.nextLeft >= SCREEN_W) G.nextLeft = SCREEN_W; /* version 3 */
		CS.left = G.nextLeft;
		CS.top = G.nextTop;
		charset_print_char(c, 0);
		G.msgCount += 1;
		G.nextLeft = CS.left;
		G.nextTop = CS.top;
		G.talkDelay += VAR(VAR_CHARINC);
	}
}

void actorTalk(const uint8_t *msg) {
	convertMessageToString(msg, G.charsetBuffer, sizeof(G.charsetBuffer));
	if (G.actorToPrintStrFor == 0xFF) {
		if (!G.keepText) stopTalk();
		setTalkingActor(0xFF);
	} else {
		int oldact;
		Actor *a = derefActor(G.actorToPrintStrFor, "actorTalk");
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
		Actor *a = derefActor(getTalkingActor(), "actorTalk(2)");
		G.charsetColor = a ? a->talkColor : 15;
	}
	G.charsetBufPos = 0;
	G.talkDelay = 0;
	G.haveMsg = 0xFF;
	VAR(VAR_HAVE_MSG) = 0xFF;
	G.haveActorSpeechMsg = 1;
	displayDialog();
}

void drawString(int a, const uint8_t *msg) {
	uint8_t buf[270];
	int i, c;
	convertMessageToString(msg, buf, sizeof(buf));
	StringTab *st = &G.string[a];

	CS.top = st->cur.ypos + G.screenTop;
	CS.startLeft = CS.left = st->cur.xpos;
	CS.right = st->cur.right;
	CS.center = st->cur.center;
	charset_set_color(st->cur.color, 0);
	CS.disableOffsX = CS.firstChar = 1;
	charset_set_cur(st->cur.charset);

	int shadowModeFlag = CS.top < G.screenH; /* main virtual screen */
	int fontHeight = charset_font_height();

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
				int color = buf[i] + (buf[i + 1] << 8);
				i += 2;
				charset_set_color(color == 0xFF ? st->cur.color : color, shadowModeFlag);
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
	st->cur.xpos = (int16_t)CS.strRight;
}

void printString(int m, const uint8_t *msg) {
	switch (m) {
	case 0: actorTalk(msg); break;
	case 1: drawString(1, msg); break;
	case 2: break; /* debugMessage */
	case 3: break; /* showMessageDialog: not used by Loom scripts */
	default: break;
	}
}
