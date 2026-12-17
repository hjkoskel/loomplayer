/* loom64: a costume's cel records (tools/mkdisks costumeForm). Compact (bit 2 of the format byte,
 * p[5], set): 10 bytes, u8 width, u8 height, s8 relX, u8 relY+64, s8 moveX, s8 moveY, u8 w, u8 h
 * (C64), u16 offset, its data ending at the next record's offset (a last record holds the end).
 * Wide: 18 bytes, the original 12-byte header (s16 each), u8 w, u8 h, u16 offset, u16 length. GPLv2+. */
#ifndef LOOM64_CELREC_H
#define LOOM64_CELREC_H

#define CEL_COMPACT(p) (((p)[5] & 0x04) != 0)
/* the bytes a record needs readable (a compact one reads the next one's offset) */
#define CEL_REC_SPAN(compact) ((compact) ? 20u : 18u)
#define CEL_REC_SIZE(compact) ((compact) ? 10u : 18u)

/* the original header's values */
#define CEL_WIDTH(compact, r) ((compact) ? (int)(r)[0] : (int)RD16(r))
#define CEL_HEIGHT(compact, r) ((compact) ? (int)(r)[1] : (int)RD16((r) + 2))
#define CEL_RELX(compact, r) ((compact) ? (int)(signed char)(r)[2] : RDS16((r) + 4))
#define CEL_RELY(compact, r) ((compact) ? (int)(r)[3] - 64 : RDS16((r) + 6))
#define CEL_MOVEX(compact, r) ((compact) ? (int)(signed char)(r)[4] : RDS16((r) + 8))
#define CEL_MOVEY(compact, r) ((compact) ? (int)(signed char)(r)[5] : RDS16((r) + 10))
#define CEL_W(compact, r) ((compact) ? (r)[6] : (r)[12])
#define CEL_H(compact, r) ((compact) ? (r)[7] : (r)[13])
#define CEL_OFF(compact, r) ((compact) ? RD16((r) + 8) : RD16((r) + 14))
#define CEL_LEN(compact, r) ((compact) ? RD16((r) + 18) - RD16((r) + 8) : RD16((r) + 16))

#endif
