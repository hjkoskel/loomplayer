/* lfl_dump - list Loom's resources and verify the LFL chunk chains. GPLv2+.
 * Usage: lfl_dump <datadir> [--rooms] */
#include "../src/res.h"

#include <stdio.h>
#include <string.h>

int main(int argc, char **argv) {
	if (argc < 2) {
		fprintf(stderr, "usage: %s <datadir> [--rooms]\n", argv[0]);
		return 2;
	}
	int showRooms = argc > 2 && !strcmp(argv[2], "--rooms");
	static LoomRes r;
	char err[256];
	if (res_load(&r, argv[1], err, sizeof(err)) != 0) {
		fprintf(stderr, "load: %s\n", err);
		return 1;
	}
	int problems = 0;

	int nfiles = 0;
	for (int i = 1; i < RES_MAX_FILES; i++) {
		const LflFile *f = &r.files[i];
		if (!f->data) continue;
		nfiles++;
		if (!f->chainOk) {
			printf("file %02d.LFL: chunk chain does not tile the file\n", i);
			problems++;
		}
	}
	printf("files: %d data LFLs + 00.LFL + 99.LFL (charset %u bytes)\n", nfiles, r.charsetSize);
	printf("global objects: %d\n\n", r.numGlobalObjects);

	for (int t = 0; t < RT_COUNT; t++) {
		int st[4] = { 0, 0, 0, 0 };
		for (int i = 0; i < r.num[t]; i++) {
			int s = res_status(&r, t, i);
			st[s]++;
			if (s == 3)
				printf("  stale index entry: %s %d -> file %d offs %u (not a chunk start)\n",
				       res_type_name(t), i, r.dir[t][i].file, r.dir[t][i].offs);
		}
		printf("%-8s %3d slots: %3d present, %3d unused, %2d in missing files, %2d stale\n",
		       res_type_name(t), r.num[t], st[0], st[1], st[2], st[3]);
		if (st[2]) {
			printf("         missing files:");
			int seen[RES_MAX_FILES] = { 0 };
			for (int i = 0; i < r.num[t]; i++)
				if (res_status(&r, t, i) == 2 && !seen[r.dir[t][i].file]) {
					seen[r.dir[t][i].file] = 1;
					printf(" %02d.LFL", r.dir[t][i].file);
				}
			printf("\n");
		}
	}

	if (showRooms) {
		printf("\nroom  w    h   objs locals snd scr  im00  encd  excd\n");
		for (int i = 0; i < r.num[RT_ROOM]; i++) {
			RoomInfo ri;
			if (!res_get(&r, RT_ROOM, i, NULL)) continue;
			if (room_parse(&r, i, &ri) != 0) {
				printf("%3d  parse error\n", i);
				problems++;
				continue;
			}
			printf("%3d %4d %4d %4d %5d %4d %3d %5u %5u %5u\n", i, ri.width, ri.height, ri.numObjects,
			       ri.numLocal, ri.numSounds, ri.numScripts, ri.im00, ri.encd, ri.excd);
		}
	}
	res_free(&r);
	return problems ? 1 : 0;
}
