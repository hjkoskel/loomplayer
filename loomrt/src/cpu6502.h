/* loomrt - a 6502 CPU (documented instructions, binary arithmetic) for playing .sid files.
 * Memory is 64 KB of RAM; writes to $D400-$D7FF go to the io callback. GPLv2+. */
#ifndef LOOMRT_CPU6502_H
#define LOOMRT_CPU6502_H

#include <stdint.h>

typedef struct Cpu6502 {
	uint8_t a, x, y, sp, p;
	uint16_t pc;
	uint8_t mem[65536];
	void (*io_write)(void *ud, uint16_t addr, uint8_t v);
	void *ud;
	int jammed; /* an illegal opcode was met */
} Cpu6502;

/* JSR to addr with A, X and Y set; runs until it returns (or maxInstr instructions); returns A */
int cpu_call(Cpu6502 *c, uint16_t addr, uint8_t a, uint8_t x, uint8_t y, long maxInstr);

#endif
