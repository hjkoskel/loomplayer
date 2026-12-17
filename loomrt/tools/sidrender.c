/* sidrender - play one sound of a loomrt .sid with loomrt's own 6502 and SID: raw s16 mono 44100 Hz,
 * and optionally the SID registers after every 1/50 s frame (for comparing with another player).
 * usage: sidrender FILE.sid SOUND SECONDS OUT.raw [REGS.txt]   GPLv2+ */
#include <stdio.h>
#include <stdlib.h>

#include "../src/sidpack.h"
#include "../src/sidplay.h"

int main(int argc, char **argv) {
	if (argc < 5) {
		fprintf(stderr, "usage: %s FILE.sid SOUND SECONDS OUT.raw [REGS.txt]\n", argv[0]);
		return 2;
	}
	char err[256];
	if (sidplay_load(argv[1], 44100, err, sizeof(err)) != 0) {
		fprintf(stderr, "%s\n", err);
		return 1;
	}
	int nr = atoi(argv[2]), frames = atoi(argv[3]) * SID_FRAME_HZ;
	FILE *o = fopen(argv[4], "wb"), *r = argc > 5 ? fopen(argv[5], "w") : NULL;
	if (!o) return 1;
	sidplay_start(nr);
	static int16_t buf[44100 / SID_FRAME_HZ];
	for (int f = 0; f < frames; f++) {
		sidplay_render(buf, 44100 / SID_FRAME_HZ); /* one PAL frame: play, then its sound */
		if (r) {
			const uint8_t *g = sidplay_regs();
			fprintf(r, "%d", f);
			for (int i = 0; i < 25; i++) fprintf(r, " %02x", g[i]);
			fprintf(r, "\n");
		}
		fwrite(buf, 2, 44100 / SID_FRAME_HZ, o);
	}
	fclose(o);
	if (r) fclose(r);
	printf("sound %d: %s after %s s\n", nr, sidplay_status(nr) ? "still playing" : "ended", argv[3]);
	return 0;
}
