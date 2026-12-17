/* loom64: the resource heap (resheap.c), under res.c. GPLv2+. */
#ifndef RESHEAP_H
#define RESHEAP_H

void rh_init(unsigned char *heap, unsigned size);
/* a resource's bytes if its block is in the heap (and it counts as used now), else 0 */
unsigned char *rh_find(unsigned char type, unsigned char id);
/* a block for len bytes, evicting the least recently used blocks that are not kept; 0 if it cannot */
unsigned char *rh_alloc(unsigned char type, unsigned char id, unsigned len);
void rh_free(unsigned char *p);
/* the stamp when the engine's tick began (src/engine/loop.c sets it): blocks used since are spared
 * while others can be evicted */
extern unsigned rh_frame;
#ifdef __CC65__
#pragma zpsym("rh_frame")
#endif
/* kept: never evicted until released (on = 0) */
void rh_keep(const unsigned char *p, unsigned char on);
unsigned char *rh_keep_moved(unsigned char *p, unsigned char up);
/* called when compaction moves a kept global script (resheap.c MOVABLE_KEPT): its bytes' old and new
 * address (the old one is no longer valid) */
extern void (*rh_moved)(const unsigned char *from, unsigned char *to);
/* compaction's moves through a staging area when the platform has one (the C64's REU: two DMAs, two
 * cycles a byte, where the 6502 copies at 16): rh_stash copies n bytes from p to the area at off,
 * rh_fetch them back to p; rh_stageSize its bytes (0: none, the moves are the 6502's) */
extern void (*rh_stash)(const unsigned char *p, unsigned off, unsigned n);
extern void (*rh_fetch)(unsigned char *p, unsigned off, unsigned n);
extern unsigned rh_stageSize;
/* every block of type `type` freed; a kept one is given type `dead` instead (freed when released) */
void rh_forget(unsigned char type, unsigned char dead);
/* the length of a resource in the heap */
unsigned rh_len(const unsigned char *p);
#ifndef __CC65__
#include <stdio.h>
/* (the PC build: the blocks, one a line) */
void rh_dump(FILE *f);
#endif

#endif
