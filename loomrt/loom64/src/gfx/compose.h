/* loom64: the frame composer's platform interface (LOOM64PORT.md 16.1). compose.c builds the
 * VIC-II state loomrt's C64 mode builds (src/c64.c); the platform gives it memory and takes the result.
 * The C64 build implements these with the REU and the real bitmap; the PC build (tools/p3/host.c)
 * with arrays. GPLv2+. */
#ifndef LOOM64_COMPOSE_H
#define LOOM64_COMPOSE_H

#include "../engine/engine.h"

/* a multicolour cell as the VIC-II shows it: 8 bitmap bytes, screen byte (%01 high nibble, %10
 * low), colour byte (%11); %00 is the background colour */
typedef struct {
	u8 bm[8], scr, col;
} Cell;

/* "big memory": what does not fit beside the engine (the REU on the C64) */
/* (64 KB from 0x00000, 0x10000, 0x30000 and 0x80000: the last rooms' backgrounds and objects: compose.c room_ready) */
#define RM_N 4
#define RM_BANKS { 0, 1, 3, 8 }
#define BIG_WIN 0x20000UL   /* the room's cells under the camera: rows of 40 cells */
#define BIG_WMASK 0x22800UL  /* its z-plane under the camera: 40 columns of 256 lines */
#define BIG_VCELLS 0x25000UL /* verb image cells, by screen cell (25 x 40) */
#define BIG_COVOLD 0x27800UL /* the last compose's covMask (rows not composed again keep theirs) */
#define BIG_VSHOWN 0x27C00UL /* the verb cells the last compose showed (vbits then: 25 rows of 5 bytes) */
#define BIG_RECTS 0x27C80UL  /* the rectangles the paint lists were last made from: nrects, then rects */
#define BIG_PL 0x28000UL     /* each screen row's paint list from the last compose: 1280 bytes a row */
#define BIG_APIC 0x40000UL  /* the actors' pictures: two buffers of 32 KB (this compose's, the last's), */
#define BIG_APIC_SIZE 0x8000UL /* then each one's actors' keys (compose_sprites) */
#define BIG_APKEYS (BIG_APIC + 2 * BIG_APIC_SIZE)
#define BIG_CALLS (BIG_APKEYS + 0x2000UL) /* the tick's gfx_actor_draw calls, until gfx_actors_done */
#define BIG_CALLS_SIZE 0x800UL
#define BIG_PCKEYS (BIG_CALLS + BIG_CALLS_SIZE) /* the actor picture cache's keys (compose.c pics_find): 64 of 256 bytes, */
#define BIG_PCIDX (BIG_PCKEYS + 0x4000UL)       /* then its index */
#define BIG_UNFIX (BIG_PCIDX + 0x200UL) /* the rows the background splits fix, as composed (25 rows of 40 cells) */
#define BIG_UNPAINT (BIG_UNFIX + 0x2800UL) /* the rows compose_paint paints in, as they were (25 rows of 40 cells) */
#define BIG_PAINTSIG (BIG_UNPAINT + 0x2800UL) /* the leftover sprites compose_paint painted (MAX_VS records) */
#define BIG_PAINTSIG_SIZE 0x2A00UL
#define BIG_LAST (BIG_PAINTSIG + BIG_PAINTSIG_SIZE) /* the last compose's inputs (compose.c key_make) */
#define BIG_LAST_SIZE 0x800UL
#define BIG_CRCT (BIG_LAST + BIG_LAST_SIZE) /* the CRC's table for big_load (src/p4/plat.c): 256 low bytes, 256 high */
#define BIG_MUXKEY (BIG_CRCT + 0x200UL) /* the multiplexer's last inputs (compose.c mux_same): MUX_KEY bytes */
#define BIG_TLAY (BIG_MUXKEY + 0x80UL) /* the last text layout (compose.c layout_text): order, then runs */
#define TLAY_SIZE 0x1000U /* (the PC build's Run, Glyph: larger) */
#define BIG_PCACHE 0x60000UL /* the actor picture cache's pictures: 64 of 2 KB (each in one 64 KB) */
#define BIG_CCACHE 0x90000UL /* the cell cache (compose.c cc_find): 128 entries of 64 bytes */
#define BIG_VOBJ (BIG_CCACHE + 0x2000UL) /* another room's objects resource (a verb image from there) */
#define BIG_VOBJ_SIZE 0x7000UL /* (the largest is 28,506 bytes: tools/mkdisks checks it) */
#define BIG_SIZE (BIG_VOBJ + BIG_VOBJ_SIZE)
typedef char big_below_pcache[BIG_TLAY + TLAY_SIZE <= BIG_PCACHE ? 1 : -1];
typedef char big_under_16m[BIG_SIZE <= 0x1000000UL ? 1 : -1]; /* (src/p4/big.s reads 24 address bits) */
void big_get(u32 addr, void *dst, u16 len);
void big_put(u32 addr, const void *src, u16 len);
/* the same at an offset in one 64 KB of big memory (its address bits 16-23 in bigBank): BIG_GET16 and
 * BIG_PUT16 with a region that stays in its 64 KB (no 32-bit address made: cc65's helpers for those) */
#ifdef __CC65__
extern u8 bigBank;
void big_getb(u16 off, void *dst, u16 len);
void big_putb(u16 off, const void *src, u16 len);
#define BIG_GET16(region, off, dst, len) (bigBank = (u8)((region) >> 16), big_getb((u16)(region) + (off), dst, len))
#define BIG_PUT16(region, off, src, len) (bigBank = (u8)((region) >> 16), big_putb((u16)(region) + (off), src, len))
/* 1: the len bytes there are p's (the REU compares) */
u8 big_sameb(u16 off, const void *p, u16 len);
#define BIG_SAME16(region, off, p, len) (bigBank = (u8)((region) >> 16), big_sameb((u16)(region) + (off), p, len))
#else
/* (the PC build: the address, checked to stay in the region's 64 KB) */
u32 big16(u32 region, u32 off);
#define BIG_GET16(region, off, dst, len) big_get(big16(region, off), dst, len)
#define BIG_PUT16(region, off, src, len) big_put(big16(region, off), src, len)
u8 big_same(u32 addr, const void *p, u16 len);
#define BIG_SAME16(region, off, p, len) big_same(big16(region, off), p, len)
#endif
/* a resource in blocks (RT_ROOM_BG, RT_ROOM_OBJ), unpacked, into big memory at addr (in one 64 KB); its length,
 * 0 if there is none. buf (size bytes, at least a block and 16, 1,296) and crcLo, crcHi (256 bytes each) are the
 * caller's, free until it returns: the C64 unpacks through buf and has the CRC's table and the blocks' offsets
 * in the others */
u32 big_load(u8 type, u8 id, u32 addr, u8 *buf, u16 size, u8 *crcLo, u8 *crcHi);

/* the picture: rows of 40 cells */
void disp_get(u8 row, Cell *cells);
void disp_put(u8 row, const Cell *cells);
/* sprite n's data (63 bytes, as the VIC-II reads them), n < 64 */
void spr_put(u8 n, const u8 *data);
void spr_get(u8 n, u8 *data);

/* reads the C64 font and colours (resident 0 and 1); 1 = fine */
u8 gfx_load(void);
/* the last composed frame in loomrt's LOOMVIC2 form (c64.h c64_vic_dump), through out */
void gfx_vic_dump(void (*out)(const void *p, u16 len));
#ifdef GAME
/* the game's display program (src/game/irq.s), made in the compose's scratch after a compose */
#define GFX_IRQ_TAB_SIZE (8 + 9 * 49)
const u8 *gfx_irq_table(void);
#endif
/* a test's compose starting mid-replay (the ticks before it not composed): the sprite rotation as
 * it would be (it counts the ticks that drop sprites: gfx_st.dropFrames of a full run), every row
 * changed */
extern u8 gfx_motion; /* every second compose skipped while only things move (the game: 1) */
u8 gfx_composes(void); /* this tick's gfx_compose composes (not: the display stays) */
void gfx_resume(u32 state); /* the compose from a tick on: the sprite rotation (low 16 bits), the kept shared
                             * colours (bits 16-19, 20-23) and their room (24-31), as gfx_resume_state gave them */
#ifndef __CC65__
u32 gfx_resume_state(void);
#endif

/* statistics of the run (as loomrt's c64_stats) and limits met, for the checks */
typedef struct {
	u16 sprites, dropped, clashes;
	u16 maxSprites, maxWanted, dropFrames, clashFrames, splitBad, frames;
	u16 maxGlyphs, maxRects, maxVcells, maxCov, maxCelBytes, maxActorW, maxCels, maxRuns;
	u16 overflow; /* a limit loomrt does not have was reached: the frame may differ */
	u16 missing;  /* loomrt's C64 mode would have converted something at run time */
	u16 actorBegins, actorCels, celsKept, actorsKept, actorsReused; /* the actor calls: how many, how many kept */
	u16 picHits; /* actor pictures found in the cache */
} GfxStats;
extern GfxStats gfx_st;

#endif
