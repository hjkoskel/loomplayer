/* loomrt - sound. Port of the parts of ScummVM's engines/scumm/sound.cpp that
 * a v3 DOS game uses: the sound queue (startSound, processSoundQueues,
 * triggerSound), isSoundRunning, stopSound, stopAllSounds and
 * updateMusicTimer. The music engine is player_v2.c (PC speaker: each sound's
 * WA block) or player_ad.c (AdLib: its AD block), chosen before engine_init.
 *
 * Timing is deterministic: every scummLoop(delta) first renders exactly
 * delta * SOUND_RATE / 60 samples (sound_advance). The sequencer, and with it
 * VAR_MUSIC_TIMER and isSoundRunning, therefore follows game time, and the
 * frontend only plays the rendered samples out of a ring buffer.
 *
 * SID mode (sound_set_sid): the game logic runs the AdLib player as always (same timing, same
 * isSoundRunning); every sound it starts or stops is started or stopped in the SID driver too
 * (src/sidplay.c), and what one hears is the SID. Sounds the AdLib player ends by itself are
 * stopped there each jiffy.
 * GPLv2+. */
#include <string.h>

#include "engine.h"
#include "player_ad.h"
#include "player_v2.h"
#include "sidplay.h"
#include "sound.h"

#define QUEUE_SIZE 10 /* Sound::_soundQueue[10] */
#define RING_SIZE (1 << 16)

static struct {
	int queue[QUEUE_SIZE];
	int queuePos;
	int lastSound;
	/* ring of rendered samples; written by the engine thread, read by
	 * the frontend (one producer, one consumer) */
	int16_t ring[RING_SIZE];
	volatile unsigned wpos, rpos;
	int enabled;
} S;

static int device = SOUND_SPEAKER;
static int output = 1;
static int sidOut; /* SID mode: 1 the SID is heard, 0 the AdLib player (F10 in loomplay) */

int sound_set_sid(const char *path, char *err, int errLen) {
	if (sidplay_load(path, SOUND_RATE, err, errLen) != 0) return -1;
	device = SOUND_ADLIB; /* the sounds are the AdLib arrangement: its timing */
	sidOut = 1;
	return 0;
}

int sound_sid_active(void) { return sidplay_active(); }
void sound_sid_output(int on) { sidOut = on && sidplay_active(); }
int sound_sid_output_on(void) { return sidOut; }

void sound_set_output(int on) { output = on; }

void sound_set_device(int dev) {
	if (sidplay_active()) return; /* SID mode runs with AdLib timing */
	device = dev == SOUND_ADLIB ? SOUND_ADLIB : SOUND_SPEAKER;
}
int sound_device(void) { return device; }

void sound_init(void) {
	memset(&S, 0, sizeof(S));
	if (device == SOUND_ADLIB) pad_init(SOUND_RATE);
	else pv2_init(SOUND_RATE, 1);
	sidplay_reset();
	S.enabled = 1;
}

int sound_last_started(void) { return S.lastSound; }

/* Sound::startSound + addSoundToQueue */
void sound_start(int id) {
	VAR(VAR_LAST_SOUND) = id;
	S.lastSound = id;
	if (S.queuePos >= QUEUE_SIZE) {
		vm_fatal("sound queue overflow");
		return;
	}
	S.queue[S.queuePos++] = id;
}

/* a sound's AD data (the AD block after its 4-byte header), or NULL */
static const uint8_t *adlib_data(int id) {
	const uint8_t *p = res_get(&G.res, RT_SOUND, id, NULL);
	if (!p) return NULL;
	const uint8_t *ad = p + rd16(p);
	return rd16(ad) < 4 + 3 ? NULL : ad + 4;
}

int sound_save_state(int32_t st[SOUND_STATE_WORDS]) {
	if (device != SOUND_ADLIB) return 0; /* ScummVM's Player_V2 saves nothing */
	pad_save(st);
	return 1;
}

void sound_load_state(const int32_t st[SOUND_STATE_WORDS]) {
	if (device != SOUND_ADLIB) return;
	pad_load(st, adlib_data);
	/* the SID starts what the save had playing, from its beginning (Loom's save screen
	 * stops the music, so this is rarely anything) */
	sidplay_stop(0);
	for (int i = 0; i < 4; i++)
		if (st[i] > 0 && pad_status(st[i])) sidplay_start(st[i]);
}

/* Sound::triggerSound. A Loom sound resource is a WA block ([u16 size] ...: the PC speaker
 * data, played as stored) followed by an AD block ([u16 size][2 bytes] data), whose data
 * ScummVM loads as the resource when AdLib is selected (readSoundResourceSmallHeader). */
static void triggerSound(int id) {
	const uint8_t *p = res_get(&G.res, RT_SOUND, id, NULL);
	if (!p) return;
	if (device == SOUND_ADLIB) {
		const uint8_t *ad = adlib_data(id);
		if (ad) {
			pad_start(id, ad);
			if (pad_status(id)) sidplay_start(id); /* an effect may not have found a channel */
		}
	} else {
		pv2_start(id, p);
	}
}

/* Sound::processSoundQueues: newest first */
void sound_process(void) {
	while (S.queuePos) {
		int snd = S.queue[--S.queuePos];
		if (snd) triggerSound(snd);
	}
}

static int inQueue(int id) {
	for (int i = S.queuePos; i--;)
		if (S.queue[i] == id) return 1;
	return 0;
}

/* Sound::isSoundRunning. Sounds stay loaded once used: ScummVM's 550000 byte
 * heap only expires resources that are not in use, and an unused sound
 * reports "not running" either way. */
int sound_is_running(int id) {
	if (inQueue(id)) return 1;
	if (id > G.res.num[RT_SOUND]) return 0;
	return device == SOUND_ADLIB ? pad_status(id) : pv2_status(id);
}

void sound_stop(int id) {
	sidplay_stop(id);
	if (device == SOUND_ADLIB) pad_stop(id);
	else pv2_stop(id);
	for (int i = 0; i < QUEUE_SIZE; i++)
		if (S.queue[i] == id) S.queue[i] = 0;
}

void sound_stop_all(void) {
	S.lastSound = 0;
	S.queuePos = 0;
	memset(S.queue, 0, sizeof(S.queue));
	if (device == SOUND_ADLIB) pad_stop_all();
	else pv2_stop_all();
	sidplay_stop(0);
}

/* Sound::updateMusicTimer: musicTimer * getTimerFrequency() / 240, with the
 * v3 DOS timer at PIT 1193182 Hz / 5041 */
int sound_music_timer(void) {
	const int t = device == SOUND_ADLIB ? pad_music_timer() : pv2_music_timer();
	return (int)(t * (1193182.0 / 5041.0) / 240.0);
}

void sound_advance(int delta) {
	static int16_t buf[SOUND_RATE / 60 * 16];
	int n = delta * (SOUND_RATE / 60);
	if (n > (int)(sizeof(buf) / sizeof(buf[0]))) n = (int)(sizeof(buf) / sizeof(buf[0]));
	if (n <= 0) return;
	if (sidplay_active()) {
		/* per jiffy: the AdLib player (logic), then the SID in step with it */
		for (int j = 0; j * (SOUND_RATE / 60) < n; j++) {
			int16_t *b = buf + j * (SOUND_RATE / 60);
			pad_render(output && !sidOut ? b : NULL, SOUND_RATE / 60);
			if (!output) continue;
			int nrs[16], k = sidplay_playing(nrs, 16);
			for (int i = 0; i < k; i++)
				if (!pad_status(nrs[i])) sidplay_stop(nrs[i]);
			static int16_t sb[SOUND_RATE / 60];
			sidplay_render(sidOut ? b : sb, SOUND_RATE / 60); /* plays at 50 Hz inside */
		}
		if (!output) return;
	} else if (device == SOUND_ADLIB) {
		pad_render(output ? buf : NULL, n);
		if (!output) return;
	} else {
		pv2_render(buf, n);
	}
	if (!S.enabled) return;
	unsigned w = S.wpos;
	for (int i = 0; i < n; i++) {
		if (w - S.rpos >= RING_SIZE) break; /* nobody is reading fast enough: drop */
		S.ring[w % RING_SIZE] = buf[i];
		w++;
	}
	__atomic_store_n(&S.wpos, w, __ATOMIC_RELEASE);
}

int sound_read(int16_t *out, int n) {
	unsigned r = S.rpos, w = __atomic_load_n(&S.wpos, __ATOMIC_ACQUIRE);
	int got = 0;
	while (got < n && r != w) out[got++] = S.ring[r++ % RING_SIZE];
	__atomic_store_n(&S.rpos, r, __ATOMIC_RELEASE);
	return got;
}

int sound_buffered(void) { return (int)(__atomic_load_n(&S.wpos, __ATOMIC_ACQUIRE) - S.rpos); }

void sound_discard(void) { S.rpos = S.wpos; }
