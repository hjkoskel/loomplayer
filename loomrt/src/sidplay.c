/* loomrt - SID mode player (see sidplay.h). GPLv2+. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu6502.h"
#include "sid.h"
#include "sidpack.h"
#include "sidplay.h"

#define PAL_CLOCK 985248.0
#define MAX_INSTR 200000L /* per driver call: far more than it needs */

static struct {
	int active;
	Cpu6502 cpu;
	Sid sid;
	uint8_t started[128]; /* sounds started here, until the driver says they are over */
	int samplesPerFrame, untilFrame; /* the driver's play, at 50 Hz in the rendered sound */
} S;

static void io(void *ud, uint16_t addr, uint8_t v) {
	(void)ud;
	if (addr >= 0xD400 && addr < 0xD420) sid_write(&S.sid, addr - 0xD400, v);
}

int sidplay_load(const char *path, int sampleRate, char *err, int errLen) {
	FILE *f = fopen(path, "rb");
	if (!f) {
		snprintf(err, (size_t)errLen, "%s: cannot open", path);
		return -1;
	}
	static uint8_t b[0x10000 + 0x200];
	size_t n = fread(b, 1, sizeof(b), f);
	fclose(f);
	if (n < 0x7E || memcmp(b, "PSID", 4) != 0) {
		snprintf(err, (size_t)errLen, "%s: not a PSID file", path);
		return -1;
	}
	unsigned dataOff = (unsigned)(b[6] << 8 | b[7]), load = (unsigned)(b[8] << 8 | b[9]);
	if (dataOff + 2 > n) {
		snprintf(err, (size_t)errLen, "%s: truncated", path);
		return -1;
	}
	const uint8_t *data = b + dataOff;
	size_t len = n - dataOff;
	if (!load) {
		load = (unsigned)(data[0] | data[1] << 8);
		data += 2;
		len -= 2;
	}
	if (load != SID_LOAD || load + len > 0x10000 || len < 0x20 || memcmp(data + 0x0F, "LOOMSID", 7) != 0) {
		snprintf(err, (size_t)errLen, "%s: not a loomrt sound driver (make sid)", path);
		return -1;
	}
	memset(&S, 0, sizeof(S));
	memcpy(S.cpu.mem + load, data, len);
	S.cpu.io_write = io;
	sid_init(&S.sid, PAL_CLOCK, sampleRate);
	S.samplesPerFrame = sampleRate / SID_FRAME_HZ;
	S.active = 1;
	sidplay_reset();
	return 0;
}

int sidplay_active(void) { return S.active; }

void sidplay_reset(void) {
	if (!S.active) return;
	cpu_call(&S.cpu, SID_ENTRY_STOP, 0, 0, 0, MAX_INSTR);
	S.cpu.mem[0xD418] = 0x0F;
	sid_write(&S.sid, 0x18, 0x0F);
	memset(S.started, 0, sizeof(S.started));
}

void sidplay_start(int nr) {
	if (!S.active || nr <= 0 || nr >= 128) return;
	cpu_call(&S.cpu, SID_ENTRY_START, (uint8_t)nr, 0, 0, MAX_INSTR);
	S.started[nr] = 1;
}

void sidplay_stop(int nr) {
	if (!S.active || nr < 0 || nr >= 128) return;
	cpu_call(&S.cpu, SID_ENTRY_STOP, (uint8_t)nr, 0, 0, MAX_INSTR);
	if (nr) S.started[nr] = 0;
	else memset(S.started, 0, sizeof(S.started));
}

int sidplay_status(int nr) {
	if (!S.active || nr <= 0 || nr >= 128) return 0;
	return cpu_call(&S.cpu, SID_ENTRY_STATUS, (uint8_t)nr, 0, 0, MAX_INSTR) != 0;
}

/* the sound, with the driver's play called every 1/50 s of it (a PAL C64's frame), whatever the
 * caller's block size */
void sidplay_render(int16_t *out, int n) {
	if (!S.active) {
		memset(out, 0, sizeof(int16_t) * (size_t)n);
		return;
	}
	while (n > 0) {
		if (S.untilFrame <= 0) {
			cpu_call(&S.cpu, SID_ENTRY_PLAY, 0, 0, 0, MAX_INSTR);
			S.untilFrame = S.samplesPerFrame;
		}
		int k = n < S.untilFrame ? n : S.untilFrame;
		sid_render(&S.sid, out, k);
		out += k;
		n -= k;
		S.untilFrame -= k;
	}
}

int sidplay_playing(int *nrs, int max) {
	int k = 0;
	for (int i = 1; i < 128 && k < max; i++)
		if (S.started[i]) {
			if (sidplay_status(i)) nrs[k++] = i;
			else S.started[i] = 0;
		}
	return k;
}

const uint8_t *sidplay_regs(void) { return S.sid.reg; }
