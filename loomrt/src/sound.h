/* loomrt - sound queue and PC speaker output. GPLv2+. */
#ifndef LOOMRT_SOUND_H
#define LOOMRT_SOUND_H

#include <stdint.h>

#define SOUND_RATE 44100 /* 735 samples per 1/60 s jiffy */

enum { SOUND_SPEAKER = 0, SOUND_ADLIB = 3 }; /* the values of VAR_SOUNDCARD */
void sound_set_device(int dev);     /* before engine_init; default SOUND_SPEAKER */
int sound_device(void);
void sound_set_output(int on);
/* SID mode: load the .sid (make sid) before engine_init; the game then runs with AdLib timing and
 * the SID is heard. sound_sid_output switches between hearing the SID and the AdLib player. */
int sound_set_sid(const char *path, char *err, int errLen);
int sound_sid_active(void);
void sound_sid_output(int on);
int sound_sid_output_on(void);      /* 0: nobody listens (AdLib then skips the synthesis); default 1 */
void sound_init(void);
void sound_process(void);           /* Sound::processSound, end of scummLoop */
int sound_music_timer(void);        /* value for VAR_MUSIC_TIMER */
void sound_advance(int delta);      /* render delta jiffies of output; start of scummLoop */
int sound_read(int16_t *out, int n); /* frontend: take up to n rendered samples */
int sound_buffered(void);
void sound_discard(void);
int sound_last_started(void);
/* save games: the music engine's state (AdLib only; 0 when there is none to save) */
#define SOUND_STATE_WORDS 9
int sound_save_state(int32_t st[SOUND_STATE_WORDS]);
void sound_load_state(const int32_t st[SOUND_STATE_WORDS]);

#endif
