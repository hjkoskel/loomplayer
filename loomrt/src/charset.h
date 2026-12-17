/* loomrt - CharsetRendererV3 (Loom EGA font in 99.LFL). GPLv2+. */
#ifndef LOOMRT_CHARSET_H
#define LOOMRT_CHARSET_H

#include <stdint.h>

enum { SHADOW_NONE = 0, SHADOW_NORMAL = 1, SHADOW_OUTLINE = 2 };

typedef struct {
	int curId;
	const uint8_t *font;      /* glyph data: 8 bytes per char */
	const uint8_t *widthTable;
	int numChars, fontHeight;
	int color, shadowType;
	int left, top, right, startLeft;
	int center, firstChar, disableOffsX, hasMask;
	int textScreen; /* virtual screen of the masked text: 0 text, 1 main, 2 verb */
	int strLeft, strTop, strRight, strBottom; /* _str */
} Charset;

extern Charset CS;

void charset_init(const uint8_t *data, int size);
void charset_set_cur(int id);
int charset_char_width(int chr);
int charset_font_height(void);
void charset_set_color(int color, int shadowModeSpecialFlag);
/* ignoreCharsetMask: 1 = draw straight into the screen (drawString), 0 = text surface (talk) */
void charset_print_char(int chr, int ignoreCharsetMask);
int charset_get_string_width(int arg, const uint8_t *text);

#endif
