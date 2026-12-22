/* loom64 phase 4: the compose's platform on the C64 (src/gfx/compose.h): big memory in the REU, the
 * picture in the real bitmap, screen and colour RAM (VIC bank 3: cfg/loom64.cfg), the sprite blocks
 * under the I/O area (src/p4/spr.s). LOOM64PORT.md 16.4. GPLv2+. */
#include <string.h>
#include "../gfx/compose.h"
#include "../lib/res.h"
#include "../lib/reu.h"

extern unsigned char *crc16_ptr;
#pragma zpsym("crc16_ptr")
extern unsigned crc16;
void __fastcall__ crc16_add(unsigned len);

#define BIG_REU 0x100000ul /* big memory's place in the REU (after the resource cache, up to the overlays) */
#ifdef GAME
#define BIG_REU2 0x180000ul /* the game's 2 MB REU (src/game/main.c): after the overlay banks */
typedef char big_fits_below_stage[BIG_REU2 + BIG_SIZE - BIG_APIC <= 0x1e0000ul ? 1 : -1];
#else
#define BIG_REU2 0xf90000ul /* its part from BIG_APIC on: below gfx_st, after the VIC-II states (src/p3/main.c) */
typedef char big_fits_below_gfx_st[BIG_REU2 + BIG_SIZE - BIG_APIC <= 0xff0000ul ? 1 : -1];
#endif
/* (big memory below BIG_APIC ends before the overlay banks at $140000: src/p3/main.c) */
typedef char big_fits_below_overlays[BIG_REU + BIG_APIC <= 0x140000ul ? 1 : -1];
#define BITMAP ((u8 *)0xE000)
#define SCREEN ((u8 *)0xC000)
#define COLRAM ((volatile u8 *)0xD800)

/* (a transfer may not cross a 64 KB boundary of the REU: src/lib/reu.c) */
/* (big_get, big_put: src/p4/big.s, with these as bank numbers) */
#ifdef GAME
typedef char big_s_banks[BIG_REU == 0x100000ul && BIG_APIC == 0x40000ul && BIG_REU2 - BIG_APIC == 0x140000ul ? 1 : -1];
#else
typedef char big_s_banks[BIG_REU == 0x100000ul && BIG_APIC == 0x40000ul && BIG_REU2 - BIG_APIC == 0xf50000ul ? 1 : -1];
#endif

#define U16(p) ((u16)(p)[0] | (u16)(p)[1] << 8)

/* crc16 (CRC-16/CCITT-FALSE, src/lib/crc16.s) over cn bytes from cp, a byte at a time from a table:
 * crc = crc << 8 ^ T[crc >> 8 ^ byte], T's low bytes at ctl, high at cth (their addresses written into the
 * loop: about 32 cycles a byte; the resident crc16_add, without a table, about 76). As crc16_add, the first
 * run is the short one: Y counts up to 0, the pointer goes back by as much. The operands
 * written are at @byte + 8 and + 13: cc65 drops a label no branch names (volatile: and leaves the code as it is). */
static const u8 *cp;
static u8 *ctl, *cth;
static u16 cn;
static void crc_block(void) {
	__asm__("lda %v", ctl);
	__asm__ volatile("sta @byte+13");
	__asm__("lda %v+1", ctl);
	__asm__ volatile("sta @byte+14");
	__asm__("lda %v", cth);
	__asm__ volatile("sta @byte+8");
	__asm__("lda %v+1", cth);
	__asm__ volatile("sta @byte+9");
	__asm__("lda %v", crc16);
	__asm__("sta tmp2");
	__asm__("lda %v+1", crc16);
	__asm__("sta tmp3");
	__asm__("lda %v+1", cp);
	__asm__("sta ptr1+1");
	__asm__("lda %v+1", cn);   /* (tmp1: the 256-byte runs) */
	__asm__("sta tmp1");
	__asm__("lda %v", cp);
	__asm__("ldy %v", cn);
	__asm__("beq @whole");
	__asm__("inc tmp1");
	__asm__("clc");
	__asm__("adc %v", cn);     /* ptr1 = cp + the short run - 256 */
	__asm__("bcs @back");
	__asm__("dec ptr1+1");
	__asm__("@back: sta ptr1");
	__asm__("tya");
	__asm__("eor #$ff");
	__asm__("tay");
	__asm__("iny");
	__asm__("jmp @byte");
	__asm__("@whole: sta ptr1");
	__asm__("lda tmp1");
	__asm__("beq @done");
	__asm__("@byte: lda (ptr1),y");
	__asm__("eor tmp3");
	__asm__("tax");
	__asm__("lda tmp2");
	__asm__ volatile("eor $ffff,x");
	__asm__("sta tmp3");
	__asm__ volatile("lda $ffff,x");
	__asm__("sta tmp2");
	__asm__("iny");
	__asm__("bne @byte");
	__asm__("inc ptr1+1");
	__asm__("dec tmp1");
	__asm__("bne @byte");
	__asm__("lda tmp2");
	__asm__("sta %v", crc16);
	__asm__("lda tmp3");
	__asm__("sta %v+1", crc16);
	__asm__("@done:");
}

static u8 crcMade; /* (the table is in big memory: BIG_CRCT) */

/* the table for crc_block */
static void crc_table(void) {
	static u8 i, k;
	static u16 c;
	i = 0;
	do {
		c = (u16)i << 8;
		for (k = 0; k < 8; k++) c = c & 0x8000 ? c << 1 ^ 0x1021 : c << 1;
		ctl[i] = (u8)c, cth[i] = (u8)(c >> 8);
	} while (++i);
}

/* a background (u8 wc, hc, bg, columns per block, blocks, u16 offsets[blocks+1], the blocks) or an
 * objects resource (u8 blocks, u16 offsets[blocks+1], blocks of 1,024 bytes: tools/mkdisks blocked),
 * block by block through buf; the CRC of the whole is checked (crc_block, its table in crcLo, crcHi) */
#if defined(CTIME) && defined(__CC65__) /* (a measurement: src/gfx/compose.c ctLoad) */
static u32 big_load_(u8 type, u8 id, u32 addr, u8 *buf, u16 size, u8 *crcLo, u8 *crcHi);
void __fastcall__ ct_load(u8 end);
u32 big_load(u8 type, u8 id, u32 addr, u8 *buf, u16 size, u8 *crcLo, u8 *crcHi) {
	u32 r;
	ct_load(0);
	r = big_load_(type, id, addr, buf, size, crcLo, crcHi);
	ct_load(1);
	return r;
}
#define big_load big_load_
static
#endif
u32 big_load(u8 type, u8 id, u32 addr, u8 *buf, u16 size, u8 *crcLo, u8 *crcHi) {
	static u8 h[6], hdr[5], o[4];
	const u8 *e;
	u16 unpacked, total = 0, n, head;
	u8 b, nb, checked;
	if (type != RT_ROOM_BG && type != RT_ROOM_OBJ) return 0;
	e = res_need(type, id);
	if (!e || !res_head(e, h)) return 0;
	/* (checked once from the REU's chain: the same bytes again, no CRC, no table for it) */
	checked = res_checked(e, 0);
	if (!checked) {
		ctl = crcLo, cth = crcHi;
		if (crcMade) { /* (made once, kept in big memory) */
			big_get(BIG_CRCT, ctl, 256);
			big_get(BIG_CRCT + 256, cth, 256);
		} else {
			crc_table();
			big_put(BIG_CRCT, ctl, 256);
			big_put(BIG_CRCT + 256, cth, 256);
			crcMade = 1;
		}
	}
	unpacked = U16(h + 2);
	if (type == RT_ROOM_BG) {
		if (!res_read(e, 0, 5, hdr)) return 0;
		big_put(addr, hdr, 5);
		addr += 5;
		nb = hdr[4], head = 5;
	} else {
		if (!res_read(e, 0, 1, hdr)) return 0;
		nb = hdr[0], head = 1;
	}
	crc16 = 0xFFFF;
	for (b = 0; b < nb; b++) {
		if (!res_read(e, head + 2 * b, 4, o)) return 0;
		if (type == RT_ROOM_BG) n = (hdr[0] - b * hdr[3] < hdr[3] ? hdr[0] - b * hdr[3] : hdr[3]) * hdr[1] * 18u;
		else n = unpacked - total < 1024 ? unpacked - total : 1024;
		if (n > size || !res_unpack(e, U16(o), U16(o + 2) - U16(o), buf, n)) return 0;
		if (!checked) {
			cp = buf, cn = n;
			crc_block();
		}
		big_put(addr + total, buf, n);
		total += n;
	}
	if (total != unpacked || (!checked && crc16 != U16(h + 4))) return 0;
	if (!checked) res_checked(e, 1);
	return type == RT_ROOM_BG ? 5ul + total : total;
}

/* disp_put, disp_get: src/p4/disp.s */