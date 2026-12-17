/* loomrt - a SID chip (see sid.h). GPLv2+. */
#include <math.h>
#include <string.h>

#include "sid.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* cycles per envelope step for the 16 attack/decay/release settings */
static const int ratePeriod[16] = { 9, 32, 63, 95, 149, 220, 267, 313, 392, 977, 1954, 3126, 3907, 11720, 19532, 31251 };

void sid_init(Sid *s, double clock, int sampleRate) {
	memset(s, 0, sizeof(*s));
	s->rate = sampleRate;
	s->cyclesPerSample = clock / sampleRate;
	for (int i = 0; i < 3; i++) {
		s->v[i].noise = 0x7FFFF8;
		s->v[i].state = 2;
		s->v[i].expPeriod = 1;
	}
}

static int voiceRate(const SidVoice *v) {
	switch (v->state) {
	case 0: return ratePeriod[v->ad >> 4];
	case 1: return ratePeriod[v->ad & 15];
	default: return ratePeriod[v->sr & 15];
	}
}

void sid_write(Sid *s, int reg, uint8_t val) {
	reg &= 31;
	s->reg[reg] = val;
	if (reg >= 21) return;
	SidVoice *v = &s->v[reg / 7];
	switch (reg % 7) {
	case 0: v->freq = (v->freq & 0xFF00) | val; break;
	case 1: v->freq = (v->freq & 0x00FF) | (uint32_t)val << 8; break;
	case 2: v->pw = (uint16_t)((v->pw & 0xF00) | val); break;
	case 3: v->pw = (uint16_t)((v->pw & 0x0FF) | (val & 15) << 8); break;
	case 4:
		if ((val & 1) && !(v->ctrl & 1)) v->state = 0; /* gate on: attack */
		else if (!(val & 1) && (v->ctrl & 1)) v->state = 2; /* gate off: release */
		if (val & 8) { /* test bit: oscillator held at zero, noise reset */
			v->acc = 0;
			v->noise = 0x7FFFF8;
		}
		v->ctrl = val;
		break;
	case 5: v->ad = val; break;
	case 6: v->sr = val; break;
	}
}

static void envelope(SidVoice *v) {
	if (++v->rateCounter < voiceRate(v)) return;
	v->rateCounter = 0;
	if (v->state == 0) {
		if (++v->env >= 0xFF) {
			v->env = 0xFF;
			v->state = 1;
		}
	} else {
		if (++v->expCounter < v->expPeriod) return;
		v->expCounter = 0;
		if (v->state == 1) {
			if (v->env != (v->sr >> 4) * 17 && v->env > 0) v->env--;
		} else if (v->env > 0) {
			v->env--;
		}
	}
	switch (v->env) { /* the exponential decay's steps */
	case 0xFF: v->expPeriod = 1; break;
	case 0x5D: v->expPeriod = 2; break;
	case 0x36: v->expPeriod = 4; break;
	case 0x1A: v->expPeriod = 8; break;
	case 0x0E: v->expPeriod = 16; break;
	case 0x06: v->expPeriod = 30; break;
	case 0x00: v->expPeriod = 1; break;
	}
}

static int noiseOut(uint32_t n) {
	return (int)(((n >> 9) & 0x800) | ((n >> 8) & 0x400) | ((n >> 5) & 0x200) | ((n >> 3) & 0x100) |
	             ((n >> 2) & 0x080) | ((n << 1) & 0x040) | ((n << 3) & 0x020) | ((n << 4) & 0x010));
}

static int waveform(const SidVoice *v, const SidVoice *src) {
	int sel = v->ctrl >> 4;
	if (!sel) return v->out; /* no waveform: the output holds */
	int out = 0xFFF;
	if (sel & 1) { /* triangle (ring modulation: the source's top bit flips it) */
		uint32_t msb = v->acc & 0x800000;
		if (v->ctrl & 4) msb ^= src->acc & 0x800000;
		out &= (int)(((msb ? ~v->acc : v->acc) >> 11) & 0xFFF);
	}
	if (sel & 2) out &= (int)(v->acc >> 12);
	if (sel & 4) out &= (v->ctrl & 8) || (int)(v->acc >> 12) >= v->pw ? 0xFFF : 0;
	if (sel & 8) out &= noiseOut(v->noise);
	return out;
}

void sid_render(Sid *s, int16_t *out, int n) {
	/* filter: cutoff and resonance from the registers, once per call */
	int cutoff = (s->reg[21] & 7) | s->reg[22] << 3;
	double fc = 30.0 + cutoff * 5.8;
	if (fc > s->rate * 0.45) fc = s->rate * 0.45;
	double f = 2.0 * sin(M_PI * fc / s->rate);
	double q = 1.0 / (0.707 + (s->reg[23] >> 4) / 15.0 * 1.5);
	int filt = s->reg[23] & 7, mode = s->reg[24] & 0x70, off3 = s->reg[24] & 0x80, vol = s->reg[24] & 15;
	for (int i = 0; i < n; i++) {
		s->cycleFrac += s->cyclesPerSample;
		int cycles = (int)s->cycleFrac;
		s->cycleFrac -= cycles;
		double acc[3] = { 0, 0, 0 };
		for (int k = 0; k < cycles; k++) {
			for (int j = 0; j < 3; j++) {
				SidVoice *v = &s->v[j];
				if (!(v->ctrl & 8)) {
					uint32_t prev = v->acc;
					v->acc = (v->acc + v->freq) & 0xFFFFFF;
					if (!(prev & 0x080000) && (v->acc & 0x080000)) { /* clock the noise */
						uint32_t bit = ((v->noise >> 22) ^ (v->noise >> 17)) & 1;
						v->noise = ((v->noise << 1) | bit) & 0x7FFFFF;
					}
				}
			}
			for (int j = 0; j < 3; j++) { /* hard sync: the source's top bit rising */
				SidVoice *v = &s->v[j];
				const SidVoice *src = &s->v[(j + 2) % 3];
				int msb = (src->acc >> 23) & 1;
				if ((v->ctrl & 2) && msb && !src->prevMsb) v->acc = 0;
			}
			for (int j = 0; j < 3; j++) {
				SidVoice *v = &s->v[j];
				v->prevMsb = (v->acc >> 23) & 1;
				v->out = waveform(v, &s->v[(j + 2) % 3]);
				envelope(v);
				acc[j] += (double)(v->out - 0x800) * v->env;
			}
		}
		double dry = 0, wet = 0;
		for (int j = 0; j < 3; j++) {
			double x = cycles ? acc[j] / cycles : 0;
			if (filt & (1 << j)) wet += x;
			else if (!(j == 2 && off3)) dry += x;
		}
		/* state-variable filter */
		double hp = wet - s->lp - q * s->bp;
		s->bp += f * hp;
		s->lp += f * s->bp;
		double fo = 0;
		if (mode & 0x10) fo += s->lp;
		if (mode & 0x20) fo += s->bp;
		if (mode & 0x40) fo += hp;
		double y = (dry + fo) * vol / 15.0 / 160.0; /* about as loud as the AdLib output */
		/* the output stage's high-pass (about 16 Hz) */
		double dc = y - s->dcIn + 0.9977 * s->dcOut;
		s->dcIn = y;
		s->dcOut = dc;
		if (dc > 32767) dc = 32767;
		if (dc < -32768) dc = -32768;
		out[i] = (int16_t)dc;
	}
}
