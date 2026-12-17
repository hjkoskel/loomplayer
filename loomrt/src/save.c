/* loomrt - save games. Own format, not ScummVM's: the state ScummVM's
 * saveLoadWithSerializer keeps for a v3 game, written as named sections.
 *
 *   "LOOMRT" 0x1A 0x00 | u32 layout | char name[32] | sections... | "END\0"
 *   section: char tag[4] | u32 length | bytes
 *
 * Flat engine structs are stored as they are in memory; `layout` is a hash of
 * their sizes, so a save from a build with a different layout is refused
 * instead of misread. Pointer data (strings, verb resources, new names, box
 * data) is stored as length-prefixed blobs. Sound: ScummVM stops all sounds
 * on load; with AdLib, Player_AD then restarts the saved music at its position
 * and the saved effects (section SNDA); the PC speaker player saves nothing. GPLv2+. */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#endif

#include "charset.h"
#include "render.h"
#include "save.h"
#include "sound.h"
#include "vm_internal.h"

static char saveDir[1024];

static int make_dir(const char *p) {
#ifdef _WIN32
	return _mkdir(p) == 0 || errno == EEXIST ? 0 : -1;
#else
	return mkdir(p, 0755) == 0 || errno == EEXIST ? 0 : -1;
#endif
}

static void mkdirs(const char *path) {
	char tmp[1024];
	snprintf(tmp, sizeof(tmp), "%s", path);
	for (char *q = tmp + 1; *q; q++)
		if (*q == '/' || *q == '\\') {
			char c = *q;
			*q = 0;
			make_dir(tmp);
			*q = c;
		}
	make_dir(tmp);
}

void save_set_dir(const char *dir) { snprintf(saveDir, sizeof(saveDir), "%s", dir); }

const char *save_dir(void) {
	if (!saveDir[0]) {
		const char *e;
		if ((e = getenv("LOOMRT_SAVEDIR")) && *e)
			snprintf(saveDir, sizeof(saveDir), "%s", e);
#ifdef _WIN32
		else if ((e = getenv("APPDATA")) && *e)
			snprintf(saveDir, sizeof(saveDir), "%s\\loomrt", e);
#endif
		else if ((e = getenv("XDG_DATA_HOME")) && *e)
			snprintf(saveDir, sizeof(saveDir), "%s/loomrt", e);
		else if ((e = getenv("HOME")) && *e)
			snprintf(saveDir, sizeof(saveDir), "%s/.local/share/loomrt", e);
		else
			snprintf(saveDir, sizeof(saveDir), "saves");
	}
	return saveDir;
}

static void slot_path(int slot, char *out, size_t n) { snprintf(out, n, "%s/loom.s%02d", save_dir(), slot); }

static uint32_t layout_hash(void) {
	const uint32_t sizes[] = {
		sizeof(ScriptSlot), sizeof(NestedScript), sizeof(SentenceTab), sizeof(ObjectData), sizeof(Actor),
		sizeof(VerbSlot), sizeof(StringTab), sizeof(G.camera), NUM_VARS, NUM_SCRIPT_SLOT, NUM_LOCAL_OBJECTS,
		NUM_ACTORS, NUM_VERBS, NUM_STRINGS, NUM_NEWNAMES, NUM_INVENTORY, CHARSET_BUF, 2 /* format revision */,
	};
	uint32_t h = 2166136261u;
	for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
		h ^= sizes[i];
		h *= 16777619u;
	}
	return h;
}

static const char kMagic[8] = { 'L', 'O', 'O', 'M', 'R', 'T', 0x1A, 0 };

/* ---- writing ---- */

typedef struct { FILE *f; int err; } W;

static void w_raw(W *w, const void *p, size_t n) {
	if (n && fwrite(p, 1, n, w->f) != n) w->err = 1;
}
static void w_u32(W *w, uint32_t v) {
	uint8_t b[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) };
	w_raw(w, b, 4);
}
static void w_sec(W *w, const char tag[4], const void *p, size_t n) {
	w_raw(w, tag, 4);
	w_u32(w, (uint32_t)n);
	w_raw(w, p, n);
}
/* a blob section: count, then (len, bytes) per entry */
static void w_blobs(W *w, const char tag[4], uint8_t *const *ptrs, const int *sizes, int count) {
	size_t total = 4;
	for (int i = 0; i < count; i++) total += 4 + (size_t)(ptrs[i] ? sizes[i] : 0);
	w_raw(w, tag, 4);
	w_u32(w, (uint32_t)total);
	w_u32(w, (uint32_t)count);
	for (int i = 0; i < count; i++) {
		int n = ptrs[i] ? sizes[i] : 0;
		w_u32(w, ptrs[i] ? (uint32_t)n : 0xFFFFFFFFu);
		if (ptrs[i]) w_raw(w, ptrs[i], (size_t)n);
	}
}

/* the scalar engine state, in a fixed order */
#define SCALARS(X)                                                                                                   \
	X(numNestedScripts) X(cutSceneStackPointer) X(cutSceneScriptIndex) X(currentScript) X(sentenceNum)              \
	X(numObjectsInRoom) X(currentRoom) X(roomResource) X(egoPositioned) X(fullRedraw) X(bgNeedsRedraw)            \
	X(switchRoomEffect) X(switchRoomEffect2) X(newEffect) X(doEffect) X(shakeEnabled) X(screenStartStrip)           \
	X(screenEndStrip) X(screenTop) X(screenB) X(screenH) X(verbMouseOver) X(charsetBufPos) X(haveMsg)              \
	X(talkDelay) X(keepText) X(msgCount) X(useTalkAnims) X(actorToPrintStrFor) X(charsetColor) X(nextLeft)       \
	X(nextTop) X(charsetCurId) X(haveActorSpeechMsg) X(defaultTextSpeed) X(cursorState) X(userPut)                 \
	X(currentCursor) X(cursorAnimate) X(screenEffectFlag)

int save_write(int slot, const char *name) {
	char path[1100];
	mkdirs(save_dir());
	slot_path(slot, path, sizeof(path));
	char tmpPath[1110];
	snprintf(tmpPath, sizeof(tmpPath), "%s.tmp", path);
	W w = { fopen(tmpPath, "wb"), 0 };
	if (!w.f) return -1;

	char nm[32] = { 0 };
	snprintf(nm, sizeof(nm), "%s", name ? name : "");
	w_raw(&w, kMagic, 8);
	w_u32(&w, layout_hash());
	w_raw(&w, nm, 32);

	int32_t sc[64];
	int n = 0;
#define X(f) sc[n++] = G.f;
	SCALARS(X)
#undef X
	w_sec(&w, "SCAL", sc, sizeof(int32_t) * (size_t)n);
	w_sec(&w, "SLOT", G.slot, sizeof(G.slot));
	w_sec(&w, "LVAR", G.localvar, sizeof(G.localvar));
	w_sec(&w, "NEST", G.nest, sizeof(G.nest));
	w_sec(&w, "CUTP", G.cutScenePtr, sizeof(G.cutScenePtr));
	w_sec(&w, "CUTS", G.cutSceneScript, sizeof(G.cutSceneScript));
	w_sec(&w, "CUTD", G.cutSceneData, sizeof(G.cutSceneData));
	w_sec(&w, "VARS", G.vars, sizeof(G.vars));
	w_sec(&w, "SENT", G.sentence, sizeof(G.sentence));
	w_sec(&w, "OSTA", G.objState, sizeof(G.objState));
	w_sec(&w, "OOWN", G.objOwner, sizeof(G.objOwner));
	w_sec(&w, "OCLS", G.classData, sizeof(G.classData));
	w_sec(&w, "OBJS", G.objs, sizeof(G.objs));
	w_sec(&w, "NNAM", G.newNames, sizeof(G.newNames));
	w_sec(&w, "INVE", G.inventory, sizeof(G.inventory));
	w_sec(&w, "RPAL", G.roomPalette, sizeof(G.roomPalette));
	w_sec(&w, "SPAL", G.shadowPalette, sizeof(G.shadowPalette));
	w_sec(&w, "CAMR", &G.camera, sizeof(G.camera));
	w_sec(&w, "ACTR", G.actors, sizeof(G.actors));
	w_sec(&w, "STRT", G.string, sizeof(G.string));
	w_sec(&w, "CBUF", G.charsetBuffer, sizeof(G.charsetBuffer));
	{
		size_t cs = cursor_state_size();
		uint8_t *buf = malloc(cs);
		if (buf) {
			cursor_state_get(buf);
			w_sec(&w, "CURS", buf, cs);
			free(buf);
		}
	}
	/* verbs: the flat part (data pointer cleared) and the resources */
	{
		VerbSlot v[NUM_VERBS];
		uint8_t *d[NUM_VERBS];
		int ds[NUM_VERBS];
		memcpy(v, G.verbs, sizeof(v));
		for (int i = 0; i < NUM_VERBS; i++) {
			d[i] = v[i].data;
			ds[i] = v[i].dataSize;
			v[i].data = NULL;
		}
		w_sec(&w, "VERB", v, sizeof(v));
		w_blobs(&w, "VDAT", d, ds, NUM_VERBS);
	}
	w_blobs(&w, "STRS", G.strings, G.stringSize, NUM_STRINGS);
	{
		int sz[NUM_NEWNAMES];
		for (int i = 0; i < NUM_NEWNAMES; i++) sz[i] = G.newNameData[i] ? (int)strlen((char *)G.newNameData[i]) + 1 : 0;
		w_blobs(&w, "NNDA", G.newNameData, sz, NUM_NEWNAMES);
	}
	{
		uint8_t *b[2] = { G.boxes, G.boxMatrix };
		int bs[2] = { G.boxesSize, G.boxMatrixSize };
		w_blobs(&w, "BOXS", b, bs, 2);
	}
	{
		int32_t snd[SOUND_STATE_WORDS];
		if (sound_save_state(snd)) w_sec(&w, "SNDA", snd, sizeof(snd));
	}
	w_raw(&w, "END", 4);
	if (fclose(w.f) != 0) w.err = 1;
	if (w.err) {
		remove(tmpPath);
		return -1;
	}
	remove(path);
	if (rename(tmpPath, path) != 0) return -1;
	return 0;
}

/* ---- reading ---- */

typedef struct {
	uint8_t *data;
	size_t size;
} FileBuf;

static int read_file(const char *path, FileBuf *fb) {
	FILE *f = fopen(path, "rb");
	if (!f) return -1;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (n < 44 || n > (64L << 20)) {
		fclose(f);
		return -1;
	}
	fb->data = malloc((size_t)n);
	fb->size = (size_t)n;
	if (!fb->data || fread(fb->data, 1, (size_t)n, f) != (size_t)n) {
		fclose(f);
		free(fb->data);
		return -1;
	}
	fclose(f);
	return 0;
}

static uint32_t rd32(const uint8_t *p) { return (uint32_t)(p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24); }

static int check_header(const FileBuf *fb) {
	return fb->size >= 44 && !memcmp(fb->data, kMagic, 8) && rd32(fb->data + 8) == layout_hash();
}

/* find section `tag`; returns its bytes and length, NULL if absent */
static const uint8_t *find_sec(const FileBuf *fb, const char *tag, size_t *len) {
	size_t pos = 44;
	while (pos + 8 <= fb->size) {
		if (!memcmp(fb->data + pos, "END", 4)) break;
		uint32_t n = rd32(fb->data + pos + 4);
		if (pos + 8 + n > fb->size) break;
		if (!memcmp(fb->data + pos, tag, 4)) {
			*len = n;
			return fb->data + pos + 8;
		}
		pos += 8 + n;
	}
	return NULL;
}

static int get_sec(const FileBuf *fb, const char *tag, void *dst, size_t want) {
	size_t n;
	const uint8_t *p = find_sec(fb, tag, &n);
	if (!p || n != want) return -1;
	memcpy(dst, p, want);
	return 0;
}

/* blobs: (re)allocates ptrs[i] (freeing the old ones) and sets sizes */
static int get_blobs(const FileBuf *fb, const char *tag, uint8_t **ptrs, int *sizes, int count) {
	size_t n;
	const uint8_t *p = find_sec(fb, tag, &n), *end;
	if (!p || n < 4 || rd32(p) != (uint32_t)count) return -1;
	end = p + n;
	p += 4;
	for (int i = 0; i < count; i++) {
		if (p + 4 > end) return -1;
		uint32_t len = rd32(p);
		p += 4;
		free(ptrs[i]);
		ptrs[i] = NULL;
		if (sizes) sizes[i] = 0;
		if (len == 0xFFFFFFFFu) continue;
		if (p + len > end) return -1;
		ptrs[i] = malloc(len ? len : 1);
		if (!ptrs[i]) return -1;
		memcpy(ptrs[i], p, len);
		if (sizes) sizes[i] = (int)len;
		p += len;
	}
	return 0;
}

int save_exists(int slot) {
	char path[1100];
	slot_path(slot, path, sizeof(path));
	FileBuf fb;
	if (read_file(path, &fb) != 0) return 0;
	int ok = check_header(&fb);
	free(fb.data);
	return ok;
}

int save_get_name(int slot, char *out, int n) {
	char path[1100];
	slot_path(slot, path, sizeof(path));
	FileBuf fb;
	if (read_file(path, &fb) != 0) return -1;
	int ok = check_header(&fb);
	if (ok) snprintf(out, (size_t)n, "%.31s", (const char *)fb.data + 12);
	free(fb.data);
	return ok ? 0 : -1;
}

int save_rename(int slot, const char *name) {
	char path[1100];
	slot_path(slot, path, sizeof(path));
	FILE *f = fopen(path, "r+b");
	if (!f) return -1;
	char nm[32] = { 0 };
	snprintf(nm, sizeof(nm), "%s", name);
	int ok = fseek(f, 12, SEEK_SET) == 0 && fwrite(nm, 1, 32, f) == 32;
	if (fclose(f) != 0) ok = 0;
	return ok ? 0 : -1;
}

int save_read(int slot) {
	char path[1100];
	slot_path(slot, path, sizeof(path));
	FileBuf fb;
	if (read_file(path, &fb) != 0) return -1;
	if (!check_header(&fb)) {
		free(fb.data);
		return -1;
	}
	/* validate the fixed-size sections before touching the engine */
	static const struct { const char *tag; size_t size; } fixed[] = {
		{ "SLOT", sizeof(G.slot) }, { "LVAR", sizeof(G.localvar) }, { "NEST", sizeof(G.nest) },
		{ "CUTP", sizeof(G.cutScenePtr) }, { "CUTS", sizeof(G.cutSceneScript) }, { "CUTD", sizeof(G.cutSceneData) },
		{ "VARS", sizeof(G.vars) }, { "SENT", sizeof(G.sentence) }, { "OSTA", sizeof(G.objState) },
		{ "OOWN", sizeof(G.objOwner) }, { "OCLS", sizeof(G.classData) }, { "OBJS", sizeof(G.objs) },
		{ "NNAM", sizeof(G.newNames) }, { "INVE", sizeof(G.inventory) }, { "RPAL", sizeof(G.roomPalette) },
		{ "SPAL", sizeof(G.shadowPalette) }, { "CAMR", sizeof(G.camera) }, { "ACTR", sizeof(G.actors) },
		{ "STRT", sizeof(G.string) }, { "CBUF", sizeof(G.charsetBuffer) }, { "VERB", sizeof(G.verbs) },
	};
	for (size_t i = 0; i < sizeof(fixed) / sizeof(fixed[0]); i++) {
		size_t n;
		if (!find_sec(&fb, fixed[i].tag, &n) || n != fixed[i].size) {
			free(fb.data);
			return -1;
		}
	}
	int32_t sc[64];
	int nsc = 0;
#define X(f) nsc++;
	SCALARS(X)
#undef X
	size_t cs = cursor_state_size(), n;
	const uint8_t *curs = find_sec(&fb, "CURS", &n);
	if (get_sec(&fb, "SCAL", sc, sizeof(int32_t) * (size_t)nsc) != 0 || !curs || n != cs) {
		free(fb.data);
		return -1;
	}

	/* ScummEngine::loadState */
	sound_stop_all();

	int i = 0;
#define X(f) G.f = sc[i++];
	SCALARS(X)
#undef X
	get_sec(&fb, "SLOT", G.slot, sizeof(G.slot));
	get_sec(&fb, "LVAR", G.localvar, sizeof(G.localvar));
	get_sec(&fb, "NEST", G.nest, sizeof(G.nest));
	get_sec(&fb, "CUTP", G.cutScenePtr, sizeof(G.cutScenePtr));
	get_sec(&fb, "CUTS", G.cutSceneScript, sizeof(G.cutSceneScript));
	get_sec(&fb, "CUTD", G.cutSceneData, sizeof(G.cutSceneData));
	get_sec(&fb, "VARS", G.vars, sizeof(G.vars));
	get_sec(&fb, "SENT", G.sentence, sizeof(G.sentence));
	get_sec(&fb, "OSTA", G.objState, sizeof(G.objState));
	get_sec(&fb, "OOWN", G.objOwner, sizeof(G.objOwner));
	get_sec(&fb, "OCLS", G.classData, sizeof(G.classData));
	get_sec(&fb, "OBJS", G.objs, sizeof(G.objs));
	get_sec(&fb, "NNAM", G.newNames, sizeof(G.newNames));
	get_sec(&fb, "INVE", G.inventory, sizeof(G.inventory));
	get_sec(&fb, "RPAL", G.roomPalette, sizeof(G.roomPalette));
	get_sec(&fb, "SPAL", G.shadowPalette, sizeof(G.shadowPalette));
	get_sec(&fb, "CAMR", &G.camera, sizeof(G.camera));
	get_sec(&fb, "ACTR", G.actors, sizeof(G.actors));
	get_sec(&fb, "STRT", G.string, sizeof(G.string));
	get_sec(&fb, "CBUF", G.charsetBuffer, sizeof(G.charsetBuffer));
	cursor_state_set(curs);
	{
		uint8_t *d[NUM_VERBS];
		int ds[NUM_VERBS];
		for (int k = 0; k < NUM_VERBS; k++) d[k] = G.verbs[k].data;
		get_sec(&fb, "VERB", G.verbs, sizeof(G.verbs));
		if (get_blobs(&fb, "VDAT", d, ds, NUM_VERBS) != 0) {
			for (int k = 0; k < NUM_VERBS; k++) {
				free(d[k]);
				d[k] = NULL;
				ds[k] = 0;
			}
		}
		for (int k = 0; k < NUM_VERBS; k++) {
			G.verbs[k].data = d[k];
			G.verbs[k].dataSize = ds[k];
		}
	}
	get_blobs(&fb, "STRS", G.strings, G.stringSize, NUM_STRINGS);
	get_blobs(&fb, "NNDA", G.newNameData, NULL, NUM_NEWNAMES);
	{
		uint8_t *b[2] = { G.boxes, G.boxMatrix };
		int bs[2] = { 0, 0 };
		get_blobs(&fb, "BOXS", b, bs, 2);
		G.boxes = b[0];
		G.boxMatrix = b[1];
		G.boxesSize = bs[0];
		G.boxMatrixSize = bs[1];
	}
	int32_t snd[SOUND_STATE_WORDS];
	const int haveSnd = get_sec(&fb, "SNDA", snd, sizeof(snd)) == 0;
	free(fb.data);

	/* the room data comes from the resources again (setupRoomSubBlocks) */
	if (G.roomResource != 0) {
		int keepObjs = G.numObjectsInRoom;
		setupRoomSubBlocks();
		G.numObjectsInRoom = keepObjs;
	} else {
		memset(&G.ri, 0, sizeof(G.ri));
	}
	charset_set_cur(G.charsetCurId);

	/* rest of loadState: screens cleared, complete redraw next frame */
	G.camera.lastX = G.camera.curX;
	render_init();
	render_room_changed();
	G.completeScreenRedraw = 1;
	G.drawObjectQueNr = 0;
	G.verbMouseOver = 0;
	cameraMoved();
	/* the music engine last (Player_AD restarts the saved music and seeks to its position) */
	if (haveSnd) sound_load_state(snd);
	return G.fatal ? -1 : 0;
}
