/* loom64: the RAM Expansion Unit (reu.h). GPLv2+.
 *
 * Registers: $DF01 command (bit 7 execute, bit 4 at once (no $FF00 trigger), bits 0-1: 00 C64 to REU,
 * 01 REU to C64), $DF02/3 C64 address, $DF04/5/6 REU address, $DF07/8 length, $DF0A address
 * control (bit 7: the C64 address stays fixed). The CPU stops while the transfer runs.
 *
 * The display interrupt makes transfers of its own (the SID driver, src/game/sid.s), so every transfer
 * here sets all the registers and starts with the interrupt off from the first register to the
 * command: the registers cannot be saved and given back (VICE reads the bank register's unused bits as
 * 1s, the 512 KB REC's, where the transfer used them). */
#include "reu.h"

#define REG ((volatile unsigned char *)0xdf00)

/* A transfer must not cross a 64 KB boundary in the REU: the REC counts only 19 address bits, so
 * past a 512 KB boundary its address wraps (VICE's bigger REUs too), and nothing here needs more
 * than a bank at a time. Each call is cut at the boundaries. (The transfer's addresses and length
 * are in statics, the REU address's bytes read as they lie: cc65 shifts a long slowly.) */
static unsigned char *rc64;
static unsigned long raddr;
static unsigned rlen;

/* the registers for rlen bytes (at most to the next boundary) from rc64 and raddr; the length */
static unsigned setup(unsigned char fix) {
	static unsigned n, room;
	n = rlen;
	room = 0u - (unsigned)raddr; /* (to the next 64 KB boundary; 0: a whole bank) */
	if (room && room < n) n = room;
	REG[2] = (unsigned char)(unsigned)rc64;
	REG[3] = (unsigned char)((unsigned)rc64 >> 8);
	REG[4] = ((unsigned char *)&raddr)[0];
	REG[5] = ((unsigned char *)&raddr)[1];
	REG[6] = ((unsigned char *)&raddr)[2];
	REG[7] = (unsigned char)n;
	REG[8] = (unsigned char)(n >> 8);
	REG[10] = fix;
	return n;
}

static void moves(unsigned char cmd, unsigned char fix) {
	static unsigned n;
	while (rlen) { /* (a length of 0 would move 64 KB) */
		__asm__("php");
		__asm__("sei");
		n = setup(fix);
		REG[1] = cmd;
		__asm__("plp");
		if (!fix) rc64 += n;
		raddr += n, rlen -= n;
	}
}

void reu_fetch(void *c64, unsigned long addr, unsigned len) {
	rc64 = (unsigned char *)c64, raddr = addr, rlen = len;
	moves(0x91, 0);
}

void reu_stash(const void *c64, unsigned long addr, unsigned len) {
	rc64 = (unsigned char *)c64, raddr = addr, rlen = len;
	moves(0x90, 0);
}

void reu_clear(unsigned long addr, unsigned len) {
	static const unsigned char zero = 0;
	rc64 = (unsigned char *)&zero, raddr = addr, rlen = len;
	moves(0x90, 0x80);
}

/* the verify command stops at the first difference with the fault bit (status bit 5) set and the C64
 * address register past it: by reu_verify_past bytes (measured by reu_verify_calibrate) */
static unsigned char past = 1;

unsigned reu_compare(const void *c64, unsigned long addr, unsigned len) {
	static unsigned n, at;
	rc64 = (unsigned char *)c64, raddr = addr, rlen = len;
	while (rlen) {
		/* (the interrupt off from the status cleared to the fault bit and the address read) */
		__asm__("php");
		__asm__("sei");
		(void)REG[0]; /* (reading the status clears it) */
		n = setup(0);
		REG[1] = 0x93;
		if (REG[0] & 0x20) {
			at = (REG[2] | REG[3] << 8) - (unsigned)rc64 - past;
			__asm__("plp");
			if (at >= n) at = n - 1;
			return len - rlen + at;
		}
		__asm__("plp");
		rc64 += n, raddr += n, rlen -= n;
	}
	return len;
}

unsigned char reu_compare_calibrate(unsigned long scratch) {
	static unsigned char a[8] = { 1, 2, 3, 4, 5, 6, 7, 8 }, b[8] = { 1, 2, 3, 4, 5, 9, 7, 8 };
	reu_stash(a, scratch, 8);
	past = 0;
	if (reu_compare(b, scratch, 8) == 5) return 1;
	past = 1;
	if (reu_compare(b, scratch, 8) == 5) return 1;
	return 0;
}

unsigned reu_detect(void) {
	static unsigned char b;
	unsigned n;
	/* the address registers keep what is written; with no REU, $DF00-$DFFF is open */
	REG[2] = 0x55, REG[3] = 0xaa;
	if (REG[2] != 0x55 || REG[3] != 0xaa) return 0;
	REG[2] = 0xaa, REG[3] = 0x55;
	if (REG[2] != 0xaa || REG[3] != 0x55) return 0;
	/* a smaller REU repeats itself: write each bank's number into it, highest first; reading them
	 * back, the first bank that shows another number is past the end */
	n = 256;
	do {
		--n;
		b = (unsigned char)n;
		reu_stash(&b, (unsigned long)n << 16, 1);
	} while (n);
	for (n = 0; n < 256; ++n) {
		reu_fetch(&b, (unsigned long)n << 16, 1);
		if (b != (unsigned char)n) break;
	}
	return n;
}
