/* loom64: the RAM Expansion Unit (1700/1764/1750 and larger, as VICE and the Ultimate boards offer
 * them), for the development route (LOOM64PORT.md 14). DMA through the registers at $DF00, so I/O
 * must be switched in. GPLv2+. */
#ifndef REU_H
#define REU_H

/* the REU's size in 64 KB banks (0: none); its memory is overwritten while it is measured */
unsigned reu_detect(void);

/* one transfer: len bytes (1-65535) between C64 memory and REU address addr (24 bits) */
void reu_fetch(void *c64, unsigned long addr, unsigned len); /* REU -> C64 */
void reu_stash(const void *c64, unsigned long addr, unsigned len); /* C64 -> REU */
/* len zero bytes into the REU */
void reu_clear(unsigned long addr, unsigned len);
/* the first byte (0..len-1) where C64 memory and the REU differ, len if they do not (the REU's verify
 * command); reu_compare_calibrate measures how the REU reports it, with 8 bytes of REU scratch at addr
 * (1 = fine, 0 = no difference found where there is one) */
unsigned reu_compare(const void *c64, unsigned long addr, unsigned len);
unsigned char reu_compare_calibrate(unsigned long scratch);

#endif
