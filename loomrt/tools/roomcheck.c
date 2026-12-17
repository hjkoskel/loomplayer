/* roomcheck - decode every room background, z-plane and object image headless.
 * Optionally compare backgrounds to reference PNGs and export PNGs. GPLv2+.
 *
 * Usage: roomcheck <datadir> [--ref <dir with room_NNN.png>] [--export <outdir>]
 * Exported images are derived from your game data: keep them local.
 */
#include "../src/gfx.h"
#include "../src/res.h"

#include <raylib.h>
#include <stdio.h>
#include <string.h>

static Image canvas_to_image(const RoomCanvas *c, int withMask) {
	Image img = GenImageColor(c->width, c->height, BLACK);
	Color *px = (Color *)img.data;
	for (int y = 0; y < c->height; y++)
		for (int x = 0; x < c->width; x++) {
			const uint8_t *rgb = kEgaPalette[c->pix[y * c->width + x] & 15];
			Color col = { rgb[0], rgb[1], rgb[2], 255 };
			if (withMask && (c->mask[y * c->numStrips + x / 8] & (0x80 >> (x & 7)))) {
				col.r = (unsigned char)(col.r / 3 + 170);
				col.g = (unsigned char)(col.g / 3);
				col.b = (unsigned char)(col.b / 3 + 85);
			}
			px[y * c->width + x] = col;
		}
	return img;
}

int main(int argc, char **argv) {
	if (argc < 2) {
		fprintf(stderr, "usage: %s <datadir> [--ref <pngdir>] [--export <outdir>]\n", argv[0]);
		return 2;
	}
	const char *refDir = NULL, *outDir = NULL;
	for (int i = 2; i + 1 < argc; i++) {
		if (!strcmp(argv[i], "--ref")) refDir = argv[++i];
		else if (!strcmp(argv[i], "--export")) outDir = argv[++i];
	}
	SetTraceLogLevel(LOG_WARNING);

	static LoomRes r;
	char err[256];
	if (res_load(&r, argv[1], err, sizeof(err)) != 0) {
		fprintf(stderr, "load: %s\n", err);
		return 1;
	}
	uint8_t pal[16];
	for (int i = 0; i < 16; i++) pal[i] = (uint8_t)i;

	int objNoImage = 0, rooms = 0, bgErr = 0, objErr = 0, objDrawn = 0, objTotal = 0, refCompared = 0, refMismatch = 0, maskRooms = 0;
	for (int room = 0; room < r.num[RT_ROOM]; room++) {
		if (!res_get(&r, RT_ROOM, room, NULL)) continue;
		RoomInfo ri;
		if (room_parse(&r, room, &ri) != 0) { printf("room %d: parse error\n", room); bgErr++; continue; }
		RoomCanvas c;
		if (canvas_init(&c, ri.width, ri.height) != 0) { printf("room %d: bad size %dx%d\n", room, ri.width, ri.height); bgErr++; continue; }
		rooms++;
		if (gfx_draw_room_background(&c, &ri, pal) != 0) { printf("room %d: background decode error\n", room); bgErr++; }

		int maskBits = 0;
		for (int i = 0; i < c.numStrips * c.height; i++) maskBits += c.mask[i] != 0;
		if (maskBits) maskRooms++;

		/* compare background to the reference render before objects are drawn */
		if (refDir) {
			char path[1024];
			snprintf(path, sizeof(path), "%s/room_%03d.png", refDir, room);
			if (FileExists(path)) {
				Image ref = LoadImage(path);
				ImageFormat(&ref, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
				if (ref.width != c.width || ref.height != c.height) {
					printf("room %d: reference size %dx%d vs %dx%d\n", room, ref.width, ref.height, c.width, c.height);
					refMismatch++;
				} else {
					int diff = 0;
					const Color *rp = (const Color *)ref.data;
					for (int i = 0; i < c.width * c.height; i++) {
						const uint8_t *rgb = kEgaPalette[c.pix[i] & 15];
						if (rp[i].r != rgb[0] || rp[i].g != rgb[1] || rp[i].b != rgb[2]) diff++;
					}
					if (diff) { printf("room %d: %d pixels differ from reference\n", room, diff); refMismatch++; }
				}
				refCompared++;
				UnloadImage(ref);
			}
		}

		if (outDir) {
			char path[1024];
			Image img = canvas_to_image(&c, 0);
			snprintf(path, sizeof(path), "%s/room_%03d_bg.png", outDir, room);
			ExportImage(img, path);
			UnloadImage(img);
		}

		/* objects in their initial global state, then every object forced on */
		static LocalObject objs[ROOM_MAX_OBJ + 1];
		int n = gfx_room_objects(&ri, r.objState, r.numGlobalObjects, objs, ROOM_MAX_OBJ + 1);
		objTotal += n;
		for (int i = 1; i <= n; i++) {
			if (!objs[i].hasImage) { objNoImage++; continue; }
			if (gfx_draw_object(&c, &ri, &objs[i], pal) != 0) {
				printf("room %d: object %d (#%d) decode error\n", room, objs[i].objNr, i);
				objErr++;
			}
		}
		/* redraw properly: background + objects by engine rules */
		gfx_draw_room_background(&c, &ri, pal);
		objDrawn += gfx_draw_room_objects(&c, &ri, objs, n, pal, 0);

		if (outDir) {
			char path[1024];
			Image img = canvas_to_image(&c, 0);
			snprintf(path, sizeof(path), "%s/room_%03d_objs.png", outDir, room);
			ExportImage(img, path);
			UnloadImage(img);
			img = canvas_to_image(&c, 1);
			snprintf(path, sizeof(path), "%s/room_%03d_mask.png", outDir, room);
			ExportImage(img, path);
			UnloadImage(img);
		}
		canvas_free(&c);
	}

	printf("rooms %d: background errors %d, rooms with z-plane data %d\n", rooms, bgErr, maskRooms);
	printf("objects %d: with own image %d, image-less (hotspots) %d, image decode errors %d, drawn in initial state %d\n",
	       objTotal, objTotal - objNoImage, objNoImage, objErr, objDrawn);
	printf("decoder: copy-from-left at strip column 0: %d, runs past strip end: %d\n",
	       gfx_stat_copyleft_col0, gfx_stat_overrun);
	if (refDir) printf("reference PNGs compared %d, mismatching %d\n", refCompared, refMismatch);
	res_free(&r);
	return (bgErr || objErr || refMismatch) ? 1 : 0;
}
