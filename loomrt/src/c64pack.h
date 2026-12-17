/* loomrt - C64 mode: the formats shared by tools/c64export (game data -> source file),
 * tools/c64conv (Go: source file -> converted pack) and src/c64.c (loads the pack).
 *
 * Both files are a magic followed by sections, all little endian:
 *   char magic[8] | u32 version | { char tag[4] | u32 length | bytes } ... | "END\0"
 *
 * Source file (magic "LOOMC64S"), EGA colour indices 0..15, 320-wide game pixels:
 *   ROOM  u16 room, u16 w, u16 h, w*h pixels                       the background (IM00)
 *   OBJ   u16 room, u16 objNr, u16 x, y, w, h (cell aligned, the cells the object covers),
 *         u16 cx, cy, cw, ch (crop, cells around it for context), cw*ch pixels: the room with the object drawn
 *   VIMG  u32 hash, u16 w, u16 h, w*h pixels                       an object image as a verb image (bg 0)
 *   FONT  u8 numChars, u8 height, numChars widths, numChars*8 rows  charset 0 (bit 7 = leftmost)
 *   CEL   u16 costume, u32 offset, u16 w, u16 h, w*h colour slots  a costume cel (slot 0 = transparent)
 *
 * Pack (magic "LOOMC64P"), C64 colours 0..15, cells as the VIC-II multicolour bitmap stores them:
 *   PAL   16*3 RGB                       the C64 palette the conversion used (loomrt draws with it)
 *   EGA   16 bytes                       EGA colour -> C64 colour, for text, boxes and actors
 *   ROOM  u16 room, u16 wc, u16 hc, u8 bg, cells
 *   OBJ   u16 room, u16 objNr, u16 xc, yc, wc, hc, cells     drawn over the room's cells (same bg)
 *   VIMG  u32 hash, u16 wc, u16 hc, cells                    background colour 0
 *   FONT  u8 numChars, u8 height, per char: u8 width (multicolour pixels), 8 rows (bit 7 = leftmost)
 *   CEL   u16 costume, u32 offset, u16 w, u16 h, w*h slots   half width: one slot per multicolour pixel
 * cell = 8 bitmap bytes (4 pixels of 2 bits each, bits 7-6 leftmost), screen byte (%01 high nibble,
 * %10 low nibble), colour byte (%11); %00 is the background colour. GPLv2+. */
#ifndef LOOMRT_C64PACK_H
#define LOOMRT_C64PACK_H

#include <stddef.h>
#include <stdint.h>

#define C64_SOURCE_MAGIC "LOOMC64S"
#define C64_PACK_MAGIC "LOOMC64P"
#define C64_FORMAT_VERSION 1
#define C64_CELL_BYTES 10

/* identifies a verb image by its content: the OBIM chunk the verb copied, and its size in strips/rows */
static inline uint32_t c64_image_hash(const uint8_t *img, size_t size, int widthStrips, int height) {
	uint32_t h = 2166136261u;
	for (size_t i = 0; i < size; i++) h = (h ^ img[i]) * 16777619u;
	h = (h ^ (uint32_t)widthStrips) * 16777619u;
	h = (h ^ (uint32_t)height) * 16777619u;
	return h;
}

#endif
