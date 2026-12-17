/* loom64: sound, the logic side. Ported by hand from loomrt src/sound.c (ScummVM
 * engines/scumm/sound.cpp: the sound queue, startSound, processSoundQueues, isSoundRunning, stopSound,
 * stopAllSounds) to C89. Playing is the platform's (hooks.h; the SID driver in P5). GPLv2+. */
#include <string.h>

#include "engine.h"
#include "fatal.h"
#include "hooks.h"

#define QUEUE_SIZE 10 /* Sound::_soundQueue[10] */

static u8 queue[QUEUE_SIZE];
static u8 queuePos;

void sound_init(void) {
	memset(queue, 0, sizeof(queue));
	queuePos = 0;
}

/* Sound::startSound + addSoundToQueue */
void sound_start(u8 id) {
	VAR(VAR_LAST_SOUND) = id;
	if (queuePos >= QUEUE_SIZE) {
		vm_fatal(F_SOUND);
		return;
	}
	queue[queuePos++] = id;
}

/* Sound::processSoundQueues: newest first */
void sound_process(void) {
	u8 snd;
	while (queuePos) {
		snd = queue[--queuePos];
		if (snd) hook_sound_start(snd);
	}
}

static u8 inQueue(u8 id) {
	u8 i;
	for (i = queuePos; i--;)
		if (queue[i] == id) return 1;
	return 0;
}

/* Sound::isSoundRunning: queued, or what the player says */
u8 sound_is_running(u8 id) {
	return hook_sound_running(id, inQueue(id));
}

void sound_stop(u8 id) {
	u8 i;
	hook_sound_stop(id);
	for (i = 0; i < QUEUE_SIZE; i++)
		if (queue[i] == id) queue[i] = 0;
}

void sound_stop_all(void) {
	queuePos = 0;
	memset(queue, 0, sizeof(queue));
	hook_sound_stop(0);
}
