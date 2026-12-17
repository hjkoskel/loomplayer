/* loom64: the engine's arena (arena.h). GPLv2+. */
#include <string.h>

#include "arena.h"
#include "fatal.h"

static u8 arena[ARENA_SIZE];
static u16 len[AR_ITEMS]; /* the items lie in item order: an item's offset is the length of those before */
static u16 used;
u16 arena_peak;

#ifdef __CC65__
/* (on the C64 in assembly: the C below's sum; the item's place in len in tmp1, the sum in ptr1) */
typedef char ar_items_byte[AR_ITEMS <= 128 ? 1 : -1];
#pragma optimize(push, off)
static u16 offset(u8 item) {
	(void)item;
	__asm__("ldy #0");
	__asm__("lda (c_sp),y");
	__asm__("asl a");
	__asm__("sta tmp1");
	__asm__("sty ptr1");
	__asm__("sty ptr1+1");
ao_loop:
	__asm__("cpy tmp1");
	__asm__("beq %g", ao_done);
	__asm__("clc");
	__asm__("lda ptr1");
	__asm__("adc %v,y", len);
	__asm__("sta ptr1");
	__asm__("iny");
	__asm__("lda ptr1+1");
	__asm__("adc %v,y", len);
	__asm__("sta ptr1+1");
	__asm__("iny");
	__asm__("jmp %g", ao_loop);
ao_done:
	__asm__("lda ptr1");
	__asm__("ldx ptr1+1");
	return __AX__;
}
#pragma optimize(pop)
#else
static u16 offset(u8 item) {
	u16 o = 0;
	u8 i;
	for (i = 0; i < item; i++) o += len[i];
	return o;
}
#endif

u8 *arena_ptr(u8 item) { return len[item] ? arena + offset(item) : 0; }
u16 arena_len(u8 item) { return len[item]; }

void arena_free(u8 item) {
	u16 o, n = len[item];
	if (!n) return;
	o = offset(item);
	memmove(arena + o, arena + o + n, used - o - n);
	used -= n;
	len[item] = 0;
}

u8 *arena_alloc(u8 item, u16 n) {
	u16 o;
	arena_free(item);
	if (!n) return 0;
	if (used + n > ARENA_SIZE) {
		vm_fatal(F_ARENA);
		return 0;
	}
	o = offset(item);
	memmove(arena + o + n, arena + o, used - o);
	len[item] = n;
	used += n;
	if (used > arena_peak) arena_peak = used;
	memset(arena + o, 0, n);
	return arena + o;
}

void arena_reset(void) {
	used = 0;
	memset(len, 0, sizeof(len));
}
