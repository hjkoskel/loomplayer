/* sidexport - write Loom's AdLib sounds into one source file (format: src/sidpack.h) for
 * tools/sidconv, which turns it into a .sid: music as its data (sidconv reads the note events),
 * effects as a capture of what Player_AD and the emulated OPL play, frame by frame (50 Hz) (effects are
 * small programs that bend registers; capturing them is exact and simple).
 *
 * usage: sidexport DATA_DIR OUT.sidsrc
 * The output is derived from your game data: keep it local. GPLv2+. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/player_ad.h"
#include "../src/res.h"
#include "../src/sidpack.h"

#define CAPTURE_SECONDS 40

static FILE *out;
static long secStart;

static void w8(int v) { fputc(v & 0xFF, out); }
static void w16(int v) { w8(v); w8(v >> 8); }
static void w32(uint32_t v) { w16((int)(v & 0xFFFF)); w16((int)(v >> 16)); }

static void begin(const char tag[4]) {
	fwrite(tag, 1, 4, out);
	secStart = ftell(out);
	w32(0);
}

static void end(void) {
	long here = ftell(out);
	fseek(out, secStart, SEEK_SET);
	w32((uint32_t)(here - secStart - 4));
	fseek(out, here, SEEK_SET);
}

void vm_fatal(const char *fmt, ...) { fprintf(stderr, "player: %s\n", fmt); }

int main(int argc, char **argv) {
	if (argc != 3) {
		fprintf(stderr, "usage: %s DATA_DIR OUT.sidsrc\n", argv[0]);
		return 2;
	}
	static LoomRes r;
	char err[256];
	if (res_load(&r, argv[1], err, sizeof(err)) != 0) {
		fprintf(stderr, "load: %s\n", err);
		return 1;
	}
	if (!(out = fopen(argv[2], "wb"))) {
		perror(argv[2]);
		return 1;
	}
	fwrite(SID_SOURCE_MAGIC, 1, 8, out);
	w32(SID_FORMAT_VERSION);
	int nmus = 0, nsfx = 0;
	static int16_t buf[44100 / SID_FRAME_HZ];
	static uint8_t rec[CAPTURE_SECONDS * SID_FRAME_HZ][3][SID_SFX_REC];
	for (int id = 1; id < r.num[RT_SOUND]; id++) {
		uint32_t size = 0;
		const uint8_t *p = res_get(&r, RT_SOUND, id, &size);
		if (!p || size < 4) continue;
		/* [WA block: u16 size ...][AD block: u16 size, 2 bytes, data] (res_get's size is the WA block's) */
		uint32_t adOff = rd16(p);
		if (rd16(p + adOff) < 4 + 7) continue;
		const uint8_t *ad = p + adOff + 4;
		uint32_t adSize = rd16(p + adOff) - 4u;
		if (ad[2] == 0x80) {
			begin("MUS ");
			w16(id);
			fwrite(ad, 1, adSize, out);
			end();
			nmus++;
			continue;
		}
		pad_init(44100);
		pad_start(id, ad);
		int frames = 0;
		while (pad_status(id) && frames < CAPTURE_SECONDS * SID_FRAME_HZ) {
			pad_render(buf, 44100 / SID_FRAME_HZ);
			for (int ch = 0; ch < 3; ch++) {
				PadVoiceProbe v;
				uint8_t *q = rec[frames][ch];
				memset(q, 0, SID_SFX_REC);
				if (!pad_probe_sfx(id, ch, &v)) continue;
				q[0] = 1;
				q[1] = (uint8_t)v.key;
				q[2] = (uint8_t)v.fnum;
				q[3] = (uint8_t)(v.fnum >> 8);
				q[4] = (uint8_t)v.block;
				q[5] = (uint8_t)v.con;
				q[6] = (uint8_t)v.fb;
				q[7] = (uint8_t)v.carLevel;
				q[8] = (uint8_t)(v.carLevel >> 8);
				q[9] = (uint8_t)v.modLevel;
				q[10] = (uint8_t)(v.modLevel >> 8);
				q[11] = (uint8_t)v.carWf;
				q[12] = (uint8_t)v.modWf;
				q[13] = (uint8_t)v.carMult;
				q[14] = (uint8_t)v.modMult;
			}
			frames++;
		}
		begin("SFX ");
		w16(id);
		w8(ad[0]);
		w8(pad_status(id) ? 1 : 0);
		w16(frames);
		fwrite(rec, 1, (size_t)frames * 3 * SID_SFX_REC, out);
		end();
		nsfx++;
	}
	fwrite("END", 1, 4, out);
	if (fclose(out) != 0) {
		perror(argv[2]);
		return 1;
	}
	printf("%s: %d music, %d effects\n", argv[2], nmus, nsfx);
	res_free(&r);
	return 0;
}
