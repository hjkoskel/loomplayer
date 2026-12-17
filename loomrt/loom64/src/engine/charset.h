/* loom64: the game charset's logic (loomrt src/charset.c, ScummVM CharsetRendererV3): where each
 * character goes, the string's extent, colour and shadow. The game's font is only measured here
 * (resident 4: its widths); the platform draws each character in its own font (gfx.h). GPLv2+. */
#ifndef LOOM64_CHARSET_H
#define LOOM64_CHARSET_H

#include "engine.h"

enum { SHADOW_NONE = 0, SHADOW_NORMAL = 1, SHADOW_OUTLINE = 2 };

typedef struct {
	u8 curId;
	u8 numChars, fontHeight;
	u8 color, shadowType;
	int left, top, right, startLeft;
	u8 center, firstChar, disableOffsX, hasMask;
	u8 textScreen; /* virtual screen of the masked text: 0 text, 1 main, 2 verb */
	int strLeft, strTop, strRight, strBottom; /* _str */
} Charset;

extern Charset CS;

/* reads the game charset's widths (resident 4) into a buffer of their own; 1 = fine */
u8 charset_load(void);
void charset_init(void);
void charset_set_cur(int id);
u8 charset_char_width(u8 chr);
u8 charset_font_height(void);
void charset_set_color(u8 color, u8 shadowModeSpecialFlag);
/* ignoreCharsetMask: 1 = straight into the screen (drawString), 0 = the text surface (talk) */
void charset_print_char(u8 chr, u8 ignoreCharsetMask);
int charset_get_string_width(u8 arg, const u8 *text);

#endif
