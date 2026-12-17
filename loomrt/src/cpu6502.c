/* loomrt - a 6502 CPU (see cpu6502.h). GPLv2+. */
#include "cpu6502.h"

enum { FC = 1, FZ = 2, FI = 4, FD = 8, FB = 16, FU = 32, FV = 64, FN = 128 };

static uint8_t rd(Cpu6502 *c, uint16_t a) { return c->mem[a]; }
static void wr(Cpu6502 *c, uint16_t a, uint8_t v) {
	if (a >= 0xD400 && a < 0xD800 && c->io_write) c->io_write(c->ud, a, v);
	c->mem[a] = v;
}
static uint16_t rd16(Cpu6502 *c, uint16_t a) { return (uint16_t)(rd(c, a) | rd(c, (uint16_t)(a + 1)) << 8); }
/* the indirect JMP's page wrap */
static uint16_t rd16wrap(Cpu6502 *c, uint16_t a) {
	return (uint16_t)(rd(c, a) | rd(c, (uint16_t)((a & 0xFF00) | ((a + 1) & 0xFF))) << 8);
}
static void push(Cpu6502 *c, uint8_t v) { c->mem[0x100 + c->sp--] = v; }
static uint8_t pull(Cpu6502 *c) { return c->mem[0x100 + ++c->sp]; }
static void nz(Cpu6502 *c, uint8_t v) { c->p = (uint8_t)((c->p & ~(FN | FZ)) | (v & FN) | (v ? 0 : FZ)); }

static void adc(Cpu6502 *c, uint8_t v) {
	unsigned s = c->a + v + (c->p & FC);
	c->p = (uint8_t)((c->p & ~(FC | FV)) | (s > 0xFF ? FC : 0) | ((~(c->a ^ v) & (c->a ^ s) & 0x80) ? FV : 0));
	c->a = (uint8_t)s;
	nz(c, c->a);
}
static void cmp(Cpu6502 *c, uint8_t r, uint8_t v) {
	c->p = (uint8_t)((c->p & ~FC) | (r >= v ? FC : 0));
	nz(c, (uint8_t)(r - v));
}

/* the effective address of an operand; mode: 0 imm, 1 zp, 2 zp,x, 3 zp,y, 4 abs, 5 abs,x, 6 abs,y, 7 (zp,x), 8 (zp),y */
static uint16_t ea(Cpu6502 *c, int mode) {
	uint16_t a;
	switch (mode) {
	case 0: return c->pc++;
	case 1: return rd(c, c->pc++);
	case 2: return (uint8_t)(rd(c, c->pc++) + c->x);
	case 3: return (uint8_t)(rd(c, c->pc++) + c->y);
	case 4: a = rd16(c, c->pc); c->pc += 2; return a;
	case 5: a = rd16(c, c->pc); c->pc += 2; return (uint16_t)(a + c->x);
	case 6: a = rd16(c, c->pc); c->pc += 2; return (uint16_t)(a + c->y);
	case 7: {
		uint8_t z = (uint8_t)(rd(c, c->pc++) + c->x);
		return (uint16_t)(rd(c, z) | rd(c, (uint8_t)(z + 1)) << 8);
	}
	default: {
		uint8_t z = rd(c, c->pc++);
		return (uint16_t)((rd(c, z) | rd(c, (uint8_t)(z + 1)) << 8) + c->y);
	}
	}
}

/* the 8 addressing modes of the "group 1" instructions (ORA AND EOR ADC STA LDA CMP SBC), by bbb */
static const int g1mode[8] = { 7, 1, 0, 4, 8, 2, 6, 5 };

static void branch(Cpu6502 *c, int cond) {
	int8_t d = (int8_t)rd(c, c->pc++);
	if (cond) c->pc = (uint16_t)(c->pc + d);
}

/* read-modify-write: ASL ROL LSR ROR (shift by op), INC DEC */
static uint8_t rmw(Cpu6502 *c, int op, uint8_t v) {
	unsigned carry = c->p & FC;
	switch (op) {
	case 0: c->p = (uint8_t)((c->p & ~FC) | (v >> 7)); v = (uint8_t)(v << 1); break;
	case 1: c->p = (uint8_t)((c->p & ~FC) | (v >> 7)); v = (uint8_t)(v << 1 | carry); break;
	case 2: c->p = (uint8_t)((c->p & ~FC) | (v & 1)); v >>= 1; break;
	case 3: c->p = (uint8_t)((c->p & ~FC) | (v & 1)); v = (uint8_t)(v >> 1 | carry << 7); break;
	case 6: v--; break;
	default: v++; break;
	}
	nz(c, v);
	return v;
}

static int step(Cpu6502 *c) {
	uint8_t op = rd(c, c->pc++);
	int aaa = op >> 5, bbb = (op >> 2) & 7, cc = op & 3;
	uint16_t a;
	if (cc == 1) { /* group 1 */
		if (op == 0x89) return 0;
		a = ea(c, g1mode[bbb]);
		switch (aaa) {
		case 0: c->a |= rd(c, a); nz(c, c->a); break;
		case 1: c->a &= rd(c, a); nz(c, c->a); break;
		case 2: c->a ^= rd(c, a); nz(c, c->a); break;
		case 3: adc(c, rd(c, a)); break;
		case 4: wr(c, a, c->a); break;
		case 5: c->a = rd(c, a); nz(c, c->a); break;
		case 6: cmp(c, c->a, rd(c, a)); break;
		default: adc(c, (uint8_t)~rd(c, a)); break;
		}
		return 1;
	}
	switch (op) {
	/* shifts and INC/DEC: accumulator and memory */
	case 0x0A: c->a = rmw(c, 0, c->a); return 1;
	case 0x2A: c->a = rmw(c, 1, c->a); return 1;
	case 0x4A: c->a = rmw(c, 2, c->a); return 1;
	case 0x6A: c->a = rmw(c, 3, c->a); return 1;
	case 0x06: case 0x16: case 0x0E: case 0x1E:
	case 0x26: case 0x36: case 0x2E: case 0x3E:
	case 0x46: case 0x56: case 0x4E: case 0x5E:
	case 0x66: case 0x76: case 0x6E: case 0x7E:
	case 0xC6: case 0xD6: case 0xCE: case 0xDE:
	case 0xE6: case 0xF6: case 0xEE: case 0xFE: {
		static const int m[8] = { 0, 1, 0, 4, 0, 2, 0, 5 };
		a = ea(c, m[bbb]);
		wr(c, a, rmw(c, aaa, rd(c, a)));
		return 1;
	}
	/* loads, stores, compares with X and Y */
	case 0xA2: c->x = rd(c, ea(c, 0)); nz(c, c->x); return 1;
	case 0xA6: c->x = rd(c, ea(c, 1)); nz(c, c->x); return 1;
	case 0xB6: c->x = rd(c, ea(c, 3)); nz(c, c->x); return 1;
	case 0xAE: c->x = rd(c, ea(c, 4)); nz(c, c->x); return 1;
	case 0xBE: c->x = rd(c, ea(c, 6)); nz(c, c->x); return 1;
	case 0xA0: c->y = rd(c, ea(c, 0)); nz(c, c->y); return 1;
	case 0xA4: c->y = rd(c, ea(c, 1)); nz(c, c->y); return 1;
	case 0xB4: c->y = rd(c, ea(c, 2)); nz(c, c->y); return 1;
	case 0xAC: c->y = rd(c, ea(c, 4)); nz(c, c->y); return 1;
	case 0xBC: c->y = rd(c, ea(c, 5)); nz(c, c->y); return 1;
	case 0x86: wr(c, ea(c, 1), c->x); return 1;
	case 0x96: wr(c, ea(c, 3), c->x); return 1;
	case 0x8E: wr(c, ea(c, 4), c->x); return 1;
	case 0x84: wr(c, ea(c, 1), c->y); return 1;
	case 0x94: wr(c, ea(c, 2), c->y); return 1;
	case 0x8C: wr(c, ea(c, 4), c->y); return 1;
	case 0xE0: cmp(c, c->x, rd(c, ea(c, 0))); return 1;
	case 0xE4: cmp(c, c->x, rd(c, ea(c, 1))); return 1;
	case 0xEC: cmp(c, c->x, rd(c, ea(c, 4))); return 1;
	case 0xC0: cmp(c, c->y, rd(c, ea(c, 0))); return 1;
	case 0xC4: cmp(c, c->y, rd(c, ea(c, 1))); return 1;
	case 0xCC: cmp(c, c->y, rd(c, ea(c, 4))); return 1;
	case 0x24: case 0x2C: {
		uint8_t v = rd(c, ea(c, op == 0x24 ? 1 : 4));
		c->p = (uint8_t)((c->p & ~(FN | FV | FZ)) | (v & (FN | FV)) | ((c->a & v) ? 0 : FZ));
		return 1;
	}
	/* branches */
	case 0x10: branch(c, !(c->p & FN)); return 1;
	case 0x30: branch(c, c->p & FN); return 1;
	case 0x50: branch(c, !(c->p & FV)); return 1;
	case 0x70: branch(c, c->p & FV); return 1;
	case 0x90: branch(c, !(c->p & FC)); return 1;
	case 0xB0: branch(c, c->p & FC); return 1;
	case 0xD0: branch(c, !(c->p & FZ)); return 1;
	case 0xF0: branch(c, c->p & FZ); return 1;
	/* jumps */
	case 0x4C: c->pc = rd16(c, c->pc); return 1;
	case 0x6C: c->pc = rd16wrap(c, rd16(c, c->pc)); return 1;
	case 0x20:
		a = rd16(c, c->pc);
		c->pc = (uint16_t)(c->pc + 1);
		push(c, (uint8_t)(c->pc >> 8));
		push(c, (uint8_t)c->pc);
		c->pc = a;
		return 1;
	case 0x60: c->pc = (uint16_t)(pull(c) | pull(c) << 8); c->pc++; return 1;
	case 0x40: c->p = (uint8_t)(pull(c) | FU); c->pc = (uint16_t)(pull(c) | pull(c) << 8); return 1;
	case 0x00:
		c->pc++;
		push(c, (uint8_t)(c->pc >> 8));
		push(c, (uint8_t)c->pc);
		push(c, (uint8_t)(c->p | FB | FU));
		c->p |= FI;
		c->pc = rd16(c, 0xFFFE);
		return 1;
	/* implied */
	case 0xEA: return 1;
	case 0xAA: c->x = c->a; nz(c, c->x); return 1;
	case 0x8A: c->a = c->x; nz(c, c->a); return 1;
	case 0xA8: c->y = c->a; nz(c, c->y); return 1;
	case 0x98: c->a = c->y; nz(c, c->a); return 1;
	case 0xBA: c->x = c->sp; nz(c, c->x); return 1;
	case 0x9A: c->sp = c->x; return 1;
	case 0xE8: c->x++; nz(c, c->x); return 1;
	case 0xCA: c->x--; nz(c, c->x); return 1;
	case 0xC8: c->y++; nz(c, c->y); return 1;
	case 0x88: c->y--; nz(c, c->y); return 1;
	case 0x48: push(c, c->a); return 1;
	case 0x68: c->a = pull(c); nz(c, c->a); return 1;
	case 0x08: push(c, (uint8_t)(c->p | FB | FU)); return 1;
	case 0x28: c->p = (uint8_t)(pull(c) | FU); return 1;
	case 0x18: c->p &= (uint8_t)~FC; return 1;
	case 0x38: c->p |= FC; return 1;
	case 0x58: c->p &= (uint8_t)~FI; return 1;
	case 0x78: c->p |= FI; return 1;
	case 0xB8: c->p &= (uint8_t)~FV; return 1;
	case 0xD8: c->p &= (uint8_t)~FD; return 1;
	case 0xF8: c->p |= FD; return 1;
	default: return 0;
	}
}

int cpu_call(Cpu6502 *c, uint16_t addr, uint8_t a, uint8_t x, uint8_t y, long maxInstr) {
	/* return to $0000 (a BRK there never runs: we stop when the PC gets there) */
	c->sp = 0xFF;
	push(c, 0xFF);
	push(c, 0xFF); /* RTS adds one: $FFFF + 1 = $0000 */
	c->a = a, c->x = x, c->y = y;
	c->p = FU | FI;
	c->pc = addr;
	while (c->pc != 0x0000 && maxInstr-- > 0) {
		if (!step(c)) {
			c->jammed = 1;
			break;
		}
	}
	return c->a;
}
