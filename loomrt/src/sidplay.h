/* loomrt - SID mode: plays the .sid tools/sidconv makes (src/sidpack.h) on an emulated 6502 and
 * SID, as the game's sound output. The game logic keeps running the AdLib player (src/player_ad.c)
 * for its timing; sound.c starts and stops the same sounds here. GPLv2+. */
#ifndef LOOMRT_SIDPLAY_H
#define LOOMRT_SIDPLAY_H

#include <stdint.h>

int sidplay_load(const char *path, int sampleRate, char *err, int errLen); /* 0 on success */
int sidplay_active(void);
void sidplay_reset(void);       /* everything stopped */
void sidplay_start(int nr);
void sidplay_stop(int nr);      /* 0: everything */
int sidplay_status(int nr);
/* n samples of sound; the driver's play runs every 1/50 s of it (PAL frames, src/sidpack.h) */
void sidplay_render(int16_t *out, int n);
/* sound numbers started here that the driver still plays (for keeping in step with the game) */
int sidplay_playing(int *nrs, int max);
/* for tools: the SID registers after the last frame */
const uint8_t *sidplay_regs(void);

#endif
