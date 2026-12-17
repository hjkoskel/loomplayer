/* loomrt - AdLib player (port of ScummVM's Player_AD with an emulated OPL2, Nuked-OPL3). GPLv2+. */
#ifndef LOOMRT_PLAYER_AD_H
#define LOOMRT_PLAYER_AD_H

#include <stdint.h>

void pad_init(int sampleRate);
/* data: the sound's AD resource (the AD block after its 4-byte header), kept alive by the caller */
void pad_start(int nr, const uint8_t *data);
void pad_stop(int nr);
void pad_stop_all(void);
int pad_status(int nr);
int pad_music_timer(void);
/* mono s16 samples at the init rate: the chip's left channel (an OPL2 is mono; Nuked's OPL3 stereo
 * differs only by a one-sample delay of some operators on one side);
 * runs the 472 Hz player callback in between, as ScummVM's EmulatedChip::readBuffer does.
 * out NULL: only the callbacks (the game sees the same state; no synthesis) */
void pad_render(int16_t *out, int numSamples);

/* for tools/sidexport: what an effect's channel ch (0..2) sounds like now, from the emulated chip
 * (levels are the operators' attenuation, 0 loudest .. 511 silent, 0.1875 dB steps). 0: not playing */
typedef struct {
	int key, fnum, block, con, fb;
	int carLevel, modLevel, carWf, modWf, carMult, modMult;
} PadVoiceProbe;
int pad_probe_sfx(int nr, int ch, PadVoiceProbe *p);

/* save games (Player_AD::saveLoadWithSerializer): playing resources and the music position.
 * pad_load restarts them; resource() gives a sound's AD data, or NULL */
#define PAD_STATE_WORDS 9
void pad_save(int32_t st[PAD_STATE_WORDS]);
void pad_load(const int32_t st[PAD_STATE_WORDS], const uint8_t *(*resource)(int nr));

#endif
