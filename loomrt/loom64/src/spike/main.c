/* loom64 phase 0 spike: shows frames of the game as loomrt's C64 mode composes them, loaded from
 * a D64 through loom64's own index of sector chains, with the SID driver playing.
 *   disk: the index is the chain at 17/0: u8 count, then per resource u8 track, sector,
 *   u16 length, u16 load address; byte 253: the SID subtune to play. Frame k is resources
 *   4k..4k+3: display data ($8000: u16 table length, u16 sprite bytes, the table, the sprites), screen
 *   ($C000), colour ($8800, copied to $D800), bitmap ($E000).
 * Space shows the next frame. For tests (tools/vice/spikeshots.py): $02FC counts the frames shown,
 * and a non-zero $02FB asks for the next one; $02F0/$02F2 hold the jiffy clock ($A1/$A2) before and
 * after loading the frame. GPLv2+. */
#include <cbm.h>
#include <stdio.h>
#include <string.h>

#define INDEX_T 17
#define INDEX_S 0

void display_start(void);
void display_stop(void);
extern volatile unsigned char display_frames;

unsigned char irqtab[0x800]; /* filled from the frame's display table */

static unsigned char sec[256];
static unsigned char idx[256];
static char cmd[20];

static unsigned char read_sector(unsigned char t, unsigned char s) {
	unsigned char n;
	n = (unsigned char)sprintf(cmd, "u1 2 0 %u %u", t, s);
	if (cbm_write(15, cmd, n) != n) return 1;
	return cbm_read(2, sec, 256) != 256;
}

/* follows a chain, storing its data from dst on */
static unsigned char load_chain(unsigned char t, unsigned char s, unsigned char *dst) {
	unsigned char n;
	for (;;) {
		*(unsigned char *)0xd020 = t; /* border: where the drive is */
		if (read_sector(t, s)) return 1;
		n = sec[0] ? 254 : sec[1] - 1;
		memcpy(dst, sec + 2, n);
		dst += n;
		if (!sec[0]) return 0;
		t = sec[0], s = sec[1];
	}
}

static unsigned char load_res(unsigned char r) {
	const unsigned char *e = idx + 1 + r * 6;
	return load_chain(e[0], e[1], (unsigned char *)(e[4] | e[5] << 8));
}

static unsigned char space_down(void) {
	*(unsigned char *)0xdc00 = 0x7f;
	return !(*(unsigned char *)0xdc01 & 0x10);
}

int main(void) {
	unsigned char f, nframes, i;
	unsigned int len;
	*(unsigned char *)0xd011 = 0x0b; /* display off while loading */
	*(unsigned char *)0xd020 = 0;
	*(unsigned char *)0x02fb = *(unsigned char *)0x02fc = 0;
	if (cbm_open(15, 8, 15, "") || cbm_open(2, 8, 2, "#")) {
		puts("disk error");
		return 1;
	}
	if (read_sector(INDEX_T, INDEX_S)) return 1;
	memcpy(idx, sec + 2, 254);
	nframes = idx[0] / 4;
	for (f = 0;; f = (unsigned char)((f + 1) % nframes)) {
		*(unsigned int *)0x02f0 = *(unsigned int *)0xa1; /* the jiffy clock: how long loading takes */
		for (i = 0; i < 4; i++)
			if (load_res((unsigned char)(f * 4 + i))) {
				cbm_close(2), cbm_close(15);
				*(unsigned char *)0xd011 = 0x1b;
				puts("read error");
				return 1;
			}
		*(unsigned int *)0x02f2 = *(unsigned int *)0xa1;
		memcpy((void *)0xd800, (void *)0x8800, 1000);
		len = *(unsigned int *)0x8000;
		memcpy(irqtab, (void *)0x8004, len);
		memcpy((void *)0xc400, (void *)(0x8004 + len), *(unsigned int *)0x8002);
		*(unsigned char *)0xdd02 |= 3;
		*(unsigned char *)0xdd00 &= 0xfc; /* VIC bank 3 */
		*(unsigned char *)0xd018 = 0x08;  /* screen $C000, bitmap $E000 */
		*(unsigned char *)0xd016 = 0x18;  /* multicolour */
		*(unsigned char *)0xd020 = 0;
		/* the SID driver: init with the music (its subtune number in the index's last byte) */
		__asm__("lda %v+253", idx);
		__asm__("jsr $1000");
		display_start();
		++*(unsigned char *)0x02fc;
		while (space_down()) ;
		while (!space_down() && !*(volatile unsigned char *)0x02fb) ;
		*(unsigned char *)0x02fb = 0;
		display_stop();
	}
}
