/* loom64: one arena for the engine's variable-length data, which loomrt keeps with malloc: strings,
 * new object names and verb data. Each item has a fixed number; an item's bytes move when an item
 * before it is allocated or freed, so pointers from arena_ptr hold only until the next arena_alloc or
 * arena_free.
 * Loom uses at most 549 bytes of it at once (both playthroughs). GPLv2+. */
#ifndef LOOM64_ARENA_H
#define LOOM64_ARENA_H

#include "engine.h"

#define AR_STRING 0                          /* + string number */
#define AR_NAME (AR_STRING + NUM_STRINGS)     /* + new name slot */
#define AR_VERB (AR_NAME + NUM_NEWNAMES)      /* + verb slot */
#define AR_ITEMS (AR_VERB + NUM_VERBS)
#define ARENA_SIZE 768 /* Loom uses up to 549 bytes (both playthroughs, to the end) */

/* the item's bytes, 0 if it has none */
u8 *arena_ptr(u8 item);
u16 arena_len(u8 item);
/* (re)allocates the item with len zeroed bytes; 0 if the arena is full (vm_fatal F_ARENA) */
u8 *arena_alloc(u8 item, u16 len);
void arena_free(u8 item);
void arena_reset(void);
extern u16 arena_peak; /* the most in use at once */

#endif
