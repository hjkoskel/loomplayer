/* loomrt - CharsetRendererV3 / CharsetRendererPC::drawBits1.
 * Port of ScummVM engines/scumm/charset.cpp for Loom DOS/EGA. GPLv2+. */
#include "charset.h"

#include <string.h>

#include "c64.h"
#include "engine.h"
#include "render.h"

Charset CS;
static const uint8_t *fontData;
static int fontSize;

void charset_init(const uint8_t *data, int size) {
	fontData = data;
	fontSize = size;
	memset(&CS, 0, sizeof(CS));
	CS.right = SCREEN_W - 1;
	charset_set_cur(0);
}

void charset_set_cur(int id) {
	if (id == -1) return;
	/* this release ships one charset (99.LFL = charset 0) */
	CS.curId = id;
	if (!fontData || fontSize < 6) return;
	CS.numChars = fontData[4];
	CS.fontHeight = fontData[5];
	CS.widthTable = fontData + 6;
	CS.font = fontData + 6 + CS.numChars;
}

int charset_font_height(void) { return CS.fontHeight; }

int charset_char_width(int chr) {
	if (!CS.widthTable || chr < 0 || chr >= CS.numChars) return 0;
	return CS.widthTable[chr];
}

void charset_set_color(int color, int shadowModeSpecialFlag) {
	/* Loom v3: bit 6 = outline (unless the special flag), bit 7 = shadow */
	CS.color = color;
	CS.shadowType = (color & 0x40) ? (shadowModeSpecialFlag ? SHADOW_NONE : SHADOW_OUTLINE)
	                               : ((color & 0x80) ? SHADOW_NORMAL : SHADOW_NONE);
	CS.color &= 0x0F;
}

static int revBitMask(int x) { return 0x80 >> x; }

/* drawBits1 into a 320x200 layer; layer pixels 0xFF are transparent */
static void drawBits1(uint8_t *layer, int x, int y, const uint8_t *src, int drawTop, int width, int height) {
	const int pitch = SCREEN_W;
	if (CS.shadowType == SHADOW_OUTLINE) {
		x++;
		y++;
	}
	uint8_t bits = 0, prevBits = 0;
	int leftShadePixel = 0;
#define PUT(px, py, c) do { int px_ = (px), py_ = (py); \
		if (px_ >= 0 && px_ < SCREEN_W && py_ >= 0 && py_ < SCREEN_H) layer[py_ * pitch + px_] = (uint8_t)(c); } while (0)
	for (int yy = 0; yy < height && yy + drawTop < SCREEN_H; yy++) {
		for (int xx = 0; xx < width; xx++) {
			if ((xx % 8) == 0) {
				prevBits = (uint8_t)~bits;
				bits = *src++;
				leftShadePixel = 1;
			}
			int dx = x + xx, dy = y + yy;
			if ((bits & revBitMask(xx % 8)) && yy + drawTop >= 0) {
				if (CS.shadowType == SHADOW_NORMAL) {
					PUT(dx + 1, dy, 0);
					PUT(dx + 1, dy + 1, 0);
					PUT(dx, dy + 1, 0);
				} else if (CS.shadowType == SHADOW_OUTLINE) {
					PUT(dx + 1, dy, 0);
					PUT(dx, dy + 1, 0);
					PUT(dx + 1, dy + 1, 0);
					if (leftShadePixel) {
						PUT(dx - 1, dy, 0);
						leftShadePixel = 0;
					}
					if (prevBits & revBitMask(xx % 8)) PUT(dx, dy - 1, 0);
				}
				PUT(dx, dy, CS.color);
			} else if (!(bits & revBitMask(xx % 8))) {
				leftShadePixel = 1;
			}
		}
	}
#undef PUT
}

void charset_print_char(int chr, int ignoreCharsetMask) {
	if (chr == '@') return;
	if (!CS.font || chr < 0 || chr >= CS.numChars) return;
	/* findVirtScreen(_top): text (0..b-1), main (b..h-1), verb (h..199) for initScreens(b, h) */
	if (CS.top < 0 || CS.top >= SCREEN_H) return;
	int vsNum = CS.top < G.screenB ? 0 : (CS.top < G.screenH ? 1 : 2);

	const uint8_t *charPtr = CS.font + chr * 8;
	int width = charset_char_width(chr);
	int height = 8;
	int origWidth = width;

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
	int isMain = vsNum == 1;
	int drawTop = CS.top - (vsNum == 0 ? 0 : vsNum == 1 ? G.screenB : G.screenH);
	if (!ignoreCharsetMask) {
		CS.hasMask = 1;
		CS.textScreen = vsNum;
	}

	if (ignoreCharsetMask || !isMain)
		drawBits1(render_screen_layer(), CS.left, CS.top, charPtr, drawTop, origWidth, 8);
	else
		drawBits1(render_text_layer(), CS.left, CS.top, charPtr, drawTop, origWidth, 8);
	if (c64_active()) c64_layer_glyph(!(ignoreCharsetMask || !isMain), chr, CS.left, CS.top, drawTop, CS.color, CS.shadowType);

	if (CS.strLeft > CS.left) CS.strLeft = CS.left;
	CS.left += origWidth;
	if (CS.strRight < CS.left) {
		CS.strRight = CS.left;
		if (CS.shadowType != SHADOW_NONE) CS.strRight++;
	}
	if (CS.strBottom < CS.top + height) CS.strBottom = CS.top + height;
}

int charset_get_string_width(int arg, const uint8_t *text) {
	int pos = 0, width = 0, chr;
	int oldID = CS.curId;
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
