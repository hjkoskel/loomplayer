/* loom64: what the engine asks of the platform (the C64 build, or the PC test build tools/p3host).
 * In phase 3 there is no picture and no sound: the replay supplies what loomrt's trace says.
 * GPLv2+. */
#ifndef LOOM64_HOOKS_H
#define LOOM64_HOOKS_H

#include "engine.h"

/* isSoundRunning: the platform's answer (computed: what the logic's queue says) */
u8 hook_sound_running(u8 id, u8 computed);
/* the music timer (VAR_MUSIC_TIMER) when G.forcedMusicTimer is -1 */
int hook_music_timer(void);
/* a sound to start or stop (0: all) */
void hook_sound_start(u8 id);
void hook_sound_stop(u8 id);
/* a message printed (decodeParseString's text slot 0-3), for the trace */
void hook_text(u8 slot, const u8 *msg);
/* a random number taken (for the trace) */
void hook_random(u16 max, u16 value);

#endif
