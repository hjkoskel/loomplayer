/* loomrt - PC speaker player (port of ScummVM Player_V2Base / Player_V2). GPLv2+. */
#ifndef LOOMRT_PLAYER_V2_H
#define LOOMRT_PLAYER_V2_H

#include <stdint.h>

void pv2_init(int sampleRate, int oldBundle);
/* data: the sound resource ([u16 size] ... priority at byte 4), kept alive by the caller */
void pv2_start(int nr, const uint8_t *data);
void pv2_stop(int nr);
void pv2_stop_all(void);
int pv2_status(int nr);
int pv2_music_timer(void);
/* mono s16 samples at the init rate; advances the 236 Hz sequencer */
void pv2_render(int16_t *out, int numSamples);

#endif
