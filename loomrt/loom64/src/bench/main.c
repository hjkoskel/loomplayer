/* loom64 phase 0: interpreter speed. Runs a loop of Loom's most common opcodes (move, add,
 * increment, bit and local variables, equalZero, isLess with its jump) 1001 times and counts
 * the 6510 cycles with CIA 2's timers. Results at $02E0: u32 cycles, u16 opcodes, then the
 * variables it computed (u16 var100, var101, var10, local 0) and the fatal code. GPLv2+. */
#include <stdio.h>
#include <string.h>
#include "engine/vm.h"

static const unsigned char script[] = {
	0x1A, 100, 0x00, 0, 0,               /* move var100, 0 */
	/* loop: */
	0x5A, 100, 0x00, 1, 0,               /* add var100, 1 */
	0x9A, 101, 0x00, 100, 0x00,          /* move var101, var100 */
	0x1A, 0x00, 0x40, 5, 0,              /* move local0, 5 */
	0x46, 0x00, 0x40,                    /* increment local0 */
	0x1A, 0xA3, 0x80, 1, 0,              /* move bit variable (var 10, bit 3), 1 */
	0x28, 101, 0x00, 0, 0,               /* equalZero var101 (falls through) */
	0x44, 100, 0x00, 0xE8, 0x03, 0xDD, 0xFF, /* isLess var100 < 1000: back to loop while 1000 >= var100 */
	0x80,                                /* breakHere */
	0x00                                 /* stopObjectCode */
};

#define OUT ((unsigned char *)0x02e0)

int main(void) {
	unsigned long t;
	unsigned ta, tb;
	*(unsigned char *)0xdd0e = 0; /* CIA 2 timers: A counts cycles, B counts A's underflows */
	*(unsigned char *)0xdd0f = 0;
	*(unsigned *)0xdd04 = 0xffff;
	*(unsigned *)0xdd06 = 0xffff;
	__asm__("sei");
	*(unsigned char *)0xdd0f = 0x51;
	*(unsigned char *)0xdd0e = 0x11;
	runCode(script, 1);
	*(unsigned char *)0xdd0e = 0;
	__asm__("cli");
	ta = *(unsigned *)0xdd04;
	tb = *(unsigned *)0xdd06;
	t = (unsigned long)(0xffffu - tb) * 65536ul + (0xffffu - ta);
	memcpy(OUT, &t, 4);
	*(unsigned *)(OUT + 4) = 1 + 1001u * 7 + 1;
	*(unsigned *)(OUT + 6) = (unsigned)vars[100];
	*(unsigned *)(OUT + 8) = (unsigned)vars[101];
	*(unsigned *)(OUT + 10) = (unsigned)vars[10];
	*(unsigned *)(OUT + 12) = (unsigned)localvar[1][0];
	OUT[14] = fatal;
	printf("%lu cycles, %u opcodes: %lu per opcode\n", t, 1 + 1001u * 7 + 1, t / (1 + 1001u * 7 + 1));
	printf("var100 %d var101 %d var10 %d local0 %d fatal %u\n", vars[100], vars[101], vars[10], localvar[1][0], fatal);
	return 0;
}
