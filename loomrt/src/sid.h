/* loomrt - a SID chip (MOS 6581/8580), written for loomrt. Oscillators, noise, ring modulation and
 * hard sync are stepped every clock cycle and averaged per output sample; the envelope follows the
 * chip's rate and exponential counters; the filter is a state-variable approximation (8580-like
 * cutoff curve). Not cycle-exact like reSID, but it is a SID. GPLv2+. */
#ifndef LOOMRT_SID_H
#define LOOMRT_SID_H

#include <stdint.h>

typedef struct {
	uint32_t acc, freq, noise;
	uint16_t pw;
	uint8_t ctrl, ad, sr;
	int state; /* 0 attack, 1 decay/sustain, 2 release */
	int env, rateCounter, expCounter, expPeriod;
	int prevMsb;
	int out; /* last waveform output, 12 bits */
} SidVoice;

typedef struct {
	SidVoice v[3];
	uint8_t reg[32];
	double cyclesPerSample, cycleFrac;
	double lp, bp, hpOut, dcIn, dcOut; /* filter and output stage */
	int rate;
} Sid;

void sid_init(Sid *s, double clock, int sampleRate);
void sid_write(Sid *s, int reg, uint8_t v);
void sid_render(Sid *s, int16_t *out, int n);

#endif
