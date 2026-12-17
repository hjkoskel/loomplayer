/* loom64 resource manager (LOOM64PORT.md 4.5, 13): the disk index, disk requests, byte ranges of
 * a resource read straight from disk (D81 chains are consecutive sectors), and a heap of whole
 * resources with least-recently-used eviction. Uses the fast loader (fastload.h). GPLv2+.
 *
 * The caller provides the user interface:
 *   void ui_ask(unsigned char want, unsigned char found)  show "insert disk want" (found: the disk
 *                                                          that is in, 0 none or not loom64)
 *   void ui_wait(void)                                     wait a moment (or for the player) before
 *                                                          the drive is looked at again
 *   void ui_progress(void)                                 a sector was read (res_sectors counts); also
 *                                                          when a chain's copy into the REU starts and
 *                                                          ends (res_load_total: its bytes, 0 at the end;
 *                                                          res_load_done: those stored so far) */
#ifndef RES_H
#define RES_H

enum {
	RT_ROOM_LOGIC = 1, RT_ROOM_BG, RT_ROOM_OBJ, RT_COSTUME, RT_SCRIPT, RT_SOUND, RT_VERB_IMAGE, RT_RESIDENT,
	RT_CEL_LIST, RT_ROOM_LOCALS,
	/* heap blocks only (not in the index): a local script of the room in use (id: its number), and one
	 * of a room left while it ran (res_forget) */
	RT_LOCAL_SCRIPT, RT_LOCAL_OLD
};

/* index entry: u8 type, id, track, sector (where its chain starts; track 0: on another disk, and
 * sector is that disk). A chain starts with u16 stored length, u16 unpacked length, u16 CRC-16. */

extern unsigned char res_disk, res_disks; /* the disk in the drive (0: none known), of how many */
extern unsigned res_sectors;               /* sectors read so far */
extern unsigned char res_refused;          /* disks refused (wrong or none) */
extern unsigned res_load_total, res_load_done; /* the chain being copied into the REU (ui_progress) */
/* the REU area for a chain when the cache is full (0: none, then such a chain cannot be unpacked if it is
 * bigger than the scratch buffer); RES_SPILL_MAX bytes: the largest chain is 17,652 with its header */
extern unsigned long res_spill;
#define RES_SPILL_MAX 0x4800u
/* the times the REU cache was cleared (it is when a chain does not fit): REU addresses from before are stale */
extern unsigned char res_flushes;

/* idx: room for the index (up to max bytes); heap: the arena for whole resources; scratch: where
 * a resource's stored bytes go before they are unpacked into the heap (as big as the largest; with
 * an REU it can be smaller, at least 258 bytes: bigger ones are unpacked from the REU through it) */
void res_init(unsigned char *idx, unsigned max, unsigned char *heap, unsigned heapSize, unsigned char *scratch,
              unsigned scratchSize);
/* reads the index of the disk in the drive; returns its number, 0 if it is not a loom64 disk */
unsigned char res_mount(void);
/* waits until disk `want` is in (asking for it; every other disk is refused) */
void res_insert(unsigned char want);
/* the index entry of a resource on the disk in the drive, or 0 */
const unsigned char *res_entry(unsigned char type, unsigned char id);
/* the disk to read a resource from: the one in the drive if it has it (or the REU does); 0 if no
 * disk has it */
unsigned char res_where(unsigned char type, unsigned char id);
/* the entry of a resource, asking for a disk that has it when the drive's disk does not; 0 if no
 * disk has it (res_want_type, res_want_id: the last one asked for) */
extern unsigned char res_want_type, res_want_id;
const unsigned char *res_need(unsigned char type, unsigned char id);
/* bytes [off, off+len) of a resource's stored form into dst (off counts from after the chain's
 * header); 1 = fine */
unsigned char res_read(const unsigned char *e, unsigned off, unsigned len, unsigned char *dst);
/* where res_read's offset 0 is in the REU (copied there now if it is not yet: it stays there, at that
 * address, while the disk is in); 0 if it cannot be in the REU */
unsigned long res_reu_at(const unsigned char *e);
/* len bytes at REU address at (res_reu_at's, plus an offset) into dst */
#ifdef __CC65__
#include "reu.h"
#define res_fetch(at, len, dst) reu_fetch((dst), (at), (len))
#else
void res_fetch(unsigned long at, unsigned len, unsigned char *dst);
#endif
/* a resource's chain header (u16 stored length, u16 unpacked length, u16 CRC-16) into h; 1 = fine */
unsigned char res_head(const unsigned char *e, unsigned char *h);
/* stored bytes from off (as res_read counts) LZ-unpacked into dst, unpacked of them; 1 = they were
 * exactly the packed stream (bigger than the scratch buffer: unpacked from the REU through it) */
unsigned char res_unpack(const unsigned char *e, unsigned off, unsigned stored, unsigned char *dst, unsigned unpacked);
/* a resource whose unpacked bytes have passed their CRC once (src/p4/plat.c big_load) while its chain
 * was in the REU: unpacking it from there again gives the same bytes. With set 0: 1 if it is so (and
 * the chain still in the REU); with set 1 it is marked so (nothing without an REU). Not for resources
 * res_get keeps (their entry in the unpacked copies' table is this mark's). */
unsigned char res_checked(const unsigned char *e, unsigned char set);
/* a whole resource in the heap, unpacked and its CRC checked (loads it if needed, evicting the least
 * recently used); 0 when it does not fit or fails. For a costume: its tables only (structure and cel
 * records), not its cels. Backgrounds are not loaded whole (res_read). */
unsigned char *res_get(unsigned char type, unsigned char id);
/* keeps a resource res_get returned in the heap until released (on = 0): the current room's logic,
 * which scripts and objects point into */
void res_keep(const unsigned char *p, unsigned char on);
/* keeps one, moved first as far up (up = 1: a room's logic) or down (a running global script) as it
 * goes, past what is not kept (which may move, as in an allocation): where it is now. The caller holds
 * the only pointer into it. */
unsigned char *res_keep_moved(unsigned char *p, unsigned char up);
/* a part of a resource as a heap block of its own, keyed (key, keyId): at off in the stored form, u16 its
 * length, u16 its packed length, u16 its CRC-16, then packed (a room's local scripts: tools/mkdisks
 * roomSplit); found in the heap first; 0 when it does not fit or fails */
unsigned char *res_get_part(unsigned char type, unsigned char id, unsigned off, unsigned char key,
                            unsigned char keyId);
/* heap blocks of type `type` are no longer what they were: freed, or, when kept, given type `dead` */
void res_forget(unsigned char type, unsigned char dead);
extern unsigned char res_crc_failed; /* res_get: CRC mismatches */
extern unsigned res_size;            /* res_get: the resource's unpacked length */

/* the development route (LOOM64PORT.md 14): an REU of `banks` 64 KB banks (reu_detect) caches every
 * chain read; 0: none. res_reu_hits / misses count reads from it and chains copied into it. */
void res_use_reu(unsigned banks);
extern unsigned res_reu_hits, res_reu_misses;

#endif
