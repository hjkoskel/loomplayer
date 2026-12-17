/* loom64: the game charset's logic. Ported by hand from loomrt src/charset.c (ScummVM
 * engines/scumm/charset.cpp CharsetRendererV3) to C89, without the drawing: each character is
 * handed to the platform (gfx_glyph), which lays the line out in the C64 font. GPLv2+. */
#include "charset.h"

#include <string.h>

#include "gfx.h"
#include "../lib/res.h"

Charset CS;
static u8 widthBuf[2 + 256];
static const u8 *widthTable; /* resident 4: n, height, widths */

u8 charset_load(void) {
	const u8 *p = res_get(RT_RESIDENT, 4);
	if (!p || res_size < 2 || res_size > sizeof(widthBuf) || res_size < 2u + p[0]) return 0;
	memcpy(widthBuf, p, res_size);
	widthTable = widthBuf;
	return 1;
}

void charset_init(void) {
	memset(&CS, 0, sizeof(CS));
	CS.right = SCREEN_W - 1;
	charset_set_cur(0);
}

void charset_set_cur(int id) {
	if (id == -1) return;
	/* this release ships one charset (99.LFL = charset 0) */
	CS.curId = (u8)id;
	if (!widthTable) return;
	CS.numChars = widthTable[0];
	CS.fontHeight = widthTable[1];
}

u8 charset_font_height(void) { return CS.fontHeight; }

u8 charset_char_width(u8 chr) {
	if (!widthTable || chr >= CS.numChars) return 0;
	return widthTable[2 + chr];
}

void charset_set_color(u8 color, u8 shadowModeSpecialFlag) {
	/* Loom v3: bit 6 = outline (unless the special flag), bit 7 = shadow */
	CS.color = color;
	if (color & 0x40) {
		if (shadowModeSpecialFlag) CS.shadowType = SHADOW_NONE;
		else CS.shadowType = SHADOW_OUTLINE;
	} else if (color & 0x80) {
		CS.shadowType = SHADOW_NORMAL;
	} else {
		CS.shadowType = SHADOW_NONE;
	}
	CS.color &= 0x0F;
}

void charset_print_char(u8 chr, u8 ignoreCharsetMask) {
	u8 vsNum, width, height, origWidth, isMain;
	int drawTop;
	if (chr == '@') return;
	if (!widthTable || chr >= CS.numChars) return;
	/* findVirtScreen(_top): text (0..b-1), main (b..h-1), verb (h..199) for initScreens(b, h) */
	if (CS.top < 0 || CS.top >= SCREEN_H) return;
	if (CS.top < G.screenB) vsNum = 0;
	else if (CS.top < G.screenH) vsNum = 1;
	else vsNum = 2;

	width = charset_char_width(chr);
	height = 8;
	origWidth = width;

	if (CS.left + origWidth > CS.right + 1) return;
	if (CS.shadowType == SHADOW_NORMAL) {
		width++;
		height++;
	} else if (CS.shadowType == SHADOW_OUTLINE) {
		width += 2;
		height += 2;
	}
	if (CS.firstChar) {
		CS.strLeft = CS.left;
		CS.strTop = CS.top;
		CS.strRight = CS.left;
		CS.strBottom = CS.top;
		CS.firstChar = 0;
	}
	isMain = vsNum == 1;
	drawTop = CS.top;
	if (vsNum == 1) drawTop -= G.screenB;
	else if (vsNum == 2) drawTop -= G.screenH;
	if (!ignoreCharsetMask) {
		CS.hasMask = 1;
		CS.textScreen = vsNum;
	}

	gfx_glyph(!(ignoreCharsetMask || !isMain), chr, CS.left, CS.top, drawTop, CS.color, CS.shadowType);

	if (CS.strLeft > CS.left) CS.strLeft = CS.left;
	CS.left += origWidth;
	if (CS.strRight < CS.left) {
		CS.strRight = CS.left;
		if (CS.shadowType != SHADOW_NONE) CS.strRight++;
	}
	if (CS.strBottom < CS.top + height) CS.strBottom = CS.top + height;
}

int charset_get_string_width(u8 arg, const u8 *text) {
	int pos = 0, width = 0;
	u8 chr, oldID = CS.curId;
	while ((chr = text[pos++]) != 0) {
		if (chr == '\n' || chr == '\r') break;
		if (chr == '@') continue;
		if (chr == 255 || chr == 254) {
			chr = text[pos++];
			if (chr == 3) break;
			if (chr == 8) {
				if (arg == 1) break;
				while (text[pos++] == ' ') {}
				continue;
			}
			if (chr == 10 || chr == 21 || chr == 12 || chr == 13) {
				pos += 2;
				continue;
			}
			if (chr == 9 || chr == 1 || chr == 2) break;
			if (chr == 14) {
				int set = text[pos] | (text[pos + 1] << 8);
				pos += 2;
				charset_set_cur(set);
				continue;
			}
		}
		width += charset_char_width(chr);
	}
	charset_set_cur(oldID);
	return width;
}
