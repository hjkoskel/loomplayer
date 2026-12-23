/* loom64: the engine state, ported by hand from loomrt's src/engine.h to C89 for cc65 (LOOM64PORT.md
 * 15). Names and order follow loomrt (and through it ScummVM's ScummEngine, v3old path), so the two
 * read side by side.
 *
 * Types: cc65's int is 16 bits. Scripts compute in `vint` (32 bits), as loomrt does. Variables and
 * local variables keep 16 bits (as the original 16-bit interpreter did): over both playthroughs no
 * script reads or writes a value outside them (checked 2026-12-04). The exceptions are the timers the
 * engine itself advances (variables 11, 12, 13 and 47), which keep 32 bits in G.timers (their low 16
 * bits are in G.vars too); bit variables 214-220 use bit 15, so their words read as negative here
 * (tools/p3/compare.py compares variables modulo 2^16). Storing a value outside 16 bits anywhere else
 * is a fatal error (F_VALUE). Everything else uses the smallest type that holds loomrt's values. The
 * same sources build on the PC (tools/p3host) for a quick check against loomrt.
 *
 * Table sizes are what Loom uses, measured over both playthroughs (loomrun --maxima): at most 53 room
 * objects, verb slot 53, script slot 14, local script 233, 2 nested cutscenes, 260 bytes of strings,
 * 2 new names, boxes 937 bytes, variable 221, local variable 15, no inventory, no actor names longer
 * than 0. Where loomrt's limit is higher, going past loom64's is a fatal error (never in Loom).
 * GPLv2+. */
#ifndef LOOM64_ENGINE_H
#define LOOM64_ENGINE_H

#ifdef __CC65__
typedef long vint;            /* a script value */
typedef unsigned long u32;
#else
typedef int vint;
typedef unsigned int u32;
#endif
typedef unsigned char u8;
typedef unsigned short u16;
typedef signed char s8;
typedef signed short s16;

/* ---- sizes ---- */
#define SCREEN_W 320
#define SCREEN_H 200
#define NUM_SCRIPT_SLOT 16      /* loomrt 80; Loom uses up to slot 14 */
#define NUM_SCRIPT_LOCAL 25     /* a script's parameter list */
#define NUM_LOCALVARS 16        /* the local variables kept (loomrt 21: up to 20); Loom uses up to 15 */
#define NUM_VARS 256            /* loomrt 800; Loom uses up to 221, bit variables up to 255 */
#define NUM_LOCAL_OBJECTS 56    /* loomrt 200; Loom's rooms have up to 53 */
#define NUM_ACTORS 13
#define NUM_LIMBS 9             /* loomrt 16; no animation in Loom's costumes uses a limb above 8 */
#define NUM_VERBS 56            /* loomrt 100; Loom uses up to slot 53 */
#define NUM_NEWNAMES 8          /* loomrt 50; Loom uses 2 */
#define NUM_STRINGS 50
#define NUM_SENTENCE 6
#define NUM_GLOBAL_SCRIPTS 200
#define NUM_LOCAL_SCRIPTS 56    /* local scripts 200-255 (Loom uses up to 233) */
#define NUM_GLOBAL_OBJECTS 1000
#define MAX_NEST 15
#define MAX_CUTSCENE 5
#define CHARSET_BUF 256         /* loomrt 512; Loom's messages need up to 227 */
#define VM_STACK 16             /* loomrt 150; o_expression's depth */
#define DRAW_QUEUE 32           /* loomrt 200 */
#define MAX_BOXES 56            /* a room's walk boxes: Loom's have up to 52 */

#define SCRIPT_ENCD 10002
#define SCRIPT_EXCD 10001

enum { ssDead = 0, ssPaused = 1, ssRunning = 2 };
#define WIO_NOT_FOUND 0xFF       /* (-1 in loomrt; a byte here) */
enum { WIO_INVENTORY = 0, WIO_ROOM = 1, WIO_GLOBAL = 2, WIO_LOCAL = 3, WIO_FLOBJECT = 4 };
enum { CAM_NORMAL = 1, CAM_FOLLOW = 2, CAM_PANNING = 3 };
enum { kVerbClickArea = 1, kSceneClickArea = 2, kInventoryClickArea = 3, kKeyClickArea = 4, kSentenceClickArea = 5 };
#define MBS_LEFT_CLICK 0x8000u
#define MBS_RIGHT_CLICK 0x4000u
#define MBS_MOUSE_MASK 0xC000u
#define MBS_MAX_KEY 0x0200u
enum { MF_NEW_LEG = 1, MF_IN_LEG = 2, MF_TURN = 4, MF_LAST_LEG = 8 };
#define OF_OWNER_ROOM 0x0F
#define INVALID_BOX 255

enum {
	kObjectClassNeverClip = 20, kObjectClassAlwaysClip = 21, kObjectClassIgnoreBoxes = 22,
	kObjectClassYFlip = 29, kObjectClassXFlip = 30, kObjectClassPlayer = 31, kObjectClassUntouchable = 32
};

/* ---- scumm variables ---- */
enum {
	VAR_KEYPRESS = 0, VAR_EGO = 1, VAR_CAMERA_POS_X = 2, VAR_HAVE_MSG = 3, VAR_ROOM = 4, VAR_OVERRIDE = 5,
	VAR_MACHINE_SPEED = 6, VAR_ME = 7, VAR_NUM_ACTOR = 8, VAR_CURRENT_LIGHTS = 9, VAR_CURRENTDRIVE = 10,
	VAR_TMR_1 = 11, VAR_TMR_2 = 12, VAR_TMR_3 = 13, VAR_MUSIC_TIMER = 14, VAR_ACTOR_RANGE_MIN = 15,
	VAR_ACTOR_RANGE_MAX = 16, VAR_CAMERA_MIN_X = 17, VAR_CAMERA_MAX_X = 18, VAR_TIMER_NEXT = 19,
	VAR_VIRT_MOUSE_X = 20, VAR_VIRT_MOUSE_Y = 21, VAR_ROOM_RESOURCE = 22, VAR_LAST_SOUND = 23,
	VAR_CUTSCENEEXIT_KEY = 24, VAR_TALK_ACTOR = 25, VAR_CAMERA_FAST_X = 26, VAR_ENTRY_SCRIPT = 28,
	VAR_ENTRY_SCRIPT2 = 29, VAR_EXIT_SCRIPT = 30, VAR_EXIT_SCRIPT2 = 31, VAR_VERB_SCRIPT = 32,
	VAR_SENTENCE_SCRIPT = 33, VAR_INVENTORY_SCRIPT = 34, VAR_CUTSCENE_START_SCRIPT = 35,
	VAR_CUTSCENE_END_SCRIPT = 36, VAR_CHARINC = 37, VAR_WALKTO_OBJ = 38, VAR_HEAPSPACE = 40,
	VAR_RESTART_KEY = 42, VAR_PAUSE_KEY = 43, VAR_MOUSE_X = 44, VAR_MOUSE_Y = 45, VAR_TIMER = 46,
	VAR_TIMER_TOTAL = 47, VAR_SOUNDCARD = 48, VAR_VIDEOMODE = 49
};

typedef struct {
	u16 offs;               /* (u32 in loomrt; resources here are under 64 KB) */
	vint delay;
	u16 number;
	u16 delayFrameCount;
	u8 status, where, freezeResistant, recursive, freezeCount, didexec, cutsceneOverride, cycle;
} ScriptSlot;
#ifdef __CC65__
/* the running script's slot (G.currentScript, not 0xFF), without cc65's multiply: 18 * i as (9 * i) << 1 */
typedef char slot_18[sizeof(ScriptSlot) == 18 && NUM_SCRIPT_SLOT * 9 <= 256 ? 1 : -1];
#define CUR_SLOT ((ScriptSlot *)((u8 *)G.slot + ((u16)(u8)((u8)(G.currentScript << 3) + G.currentScript) << 1)))
#else
#define CUR_SLOT (&G.slot[G.currentScript])
#endif

typedef struct {
	u16 number;
	u8 where, slot;
} NestedScript;

typedef struct {
	u8 verb, preposition;
	u16 objectA, objectB;
	u8 freezeCount;
} SentenceTab;

typedef struct {
	u16 objNr;
	int x, y, width, height;
	int walkX, walkY;
	u8 parent, parentState, actorDir;
	u8 state;
	u16 obim, obcd;
} ObjectData;

typedef struct { int x, y; } Point16;
typedef struct { Point16 ul, ur, lr, ll; } BoxCoords;

/* each limb's animation (u16s in loomrt). In Loom's costumes a loop starts at command byte 169 at
 * most and ends by 199, and a frame is at most the animation count, 111: bytes, 0xFF for none. The
 * high flag of loomrt's curpos is a bit of highflags. */
typedef struct {
	u16 animCounter;
	u8 soundCounter, soundPos;
	u16 stopped, highflags;
	u8 curpos[NUM_LIMBS], start[NUM_LIMBS], end[NUM_LIMBS], frame[NUM_LIMBS];
} CostumeData;

typedef struct {
	Point16 dest;
	u8 destbox;
	int destdir;
	Point16 cur;
	u8 curbox;
	Point16 next;
	Point16 point3;
	int deltaXFactor, deltaYFactor;
	u16 xfrac, yfrac, xAdd, yAdd;
	int facing;
} WalkData;

typedef struct {
	u8 number;
	u8 room;
	int x, y;
	int top, bottom;
	int elevation;
	int width;
	u8 costume;
	int facing, targetFacing;
	u8 moving;
	u8 visible;
	u8 walkbox;
	u8 ignoreBoxes, forceClip, ignoreTurns;
	u16 speedx, speedy;
	u8 talkColor;
	u8 scalex, scaley; /* (boxscale, talkPos: written, never read) */
	u8 charset;
	u8 initFrame, walkFrame, standFrame, talkStartFrame, talkStopFrame;
	u16 talkScript, walkScript;
	u8 animSpeed, animProgress;
	int lastValidX, lastValidY;
	u8 costumeNeedsInit;
	u8 needRedraw, needBgReset;
	u8 usage[26];           /* the strips its last drawing covered, 0-200 (getActorFromPos) */
	u8 frame;
	u16 stepX, stepThreshold;
	u8 shadowMode, layer;
	u8 palette[16];           /* (32 in loomrt: entries 16-31 are set by scripts, never drawn) */
	u8 sound[1];
	CostumeData cost;
	WalkData walk;
	u8 name[1];             /* (64 in loomrt; Loom names actors only with "": a longer name is fatal) */
	u8 hasName;
} Actor;

typedef struct {
	int xpos, ypos, right, height;
	u8 color, charset, center, overhead, noTalkAnim, wrapping;
} TextStyle;

typedef struct {
	TextStyle cur, def;
} StringTab;

typedef struct {
	u8 verbid;
	int x, y;
	int right, bottom;
	u8 color, hicolor, dimcolor, bkcolor;
	u8 type;
	u8 charsetNr, curmode, saveid, key, center;
	u16 imgindex;
	int oldLeft, oldTop, oldRight, oldBottom;
	/* the verb's data is arena item AR_VERB + slot (arena.h): its name, or for an image verb
	 * (type 1) 5 bytes: width (strips), height, room, u16 object; the picture is the platform's */
} VerbSlot;

/* the room as startScene parses it (loomrt RoomInfo, res.c room_parse) */
typedef struct {
	const u8 *p;            /* the room's logic resource in the heap (kept there while current) */
	u16 size;
	int width, height;
	u8 numObjects;
	u16 objTable;           /* offset of the OBIM/OBCD offset tables */
	u8 numLocal;
	u16 localTable;         /* offset of the local script table: [u8 id][u16 offs]..., 0 */
} RoomInfo;

typedef struct {
	/* VM */
	ScriptSlot slot[NUM_SCRIPT_SLOT];
	s16 localvar[NUM_SCRIPT_SLOT][NUM_LOCALVARS];
	NestedScript nest[MAX_NEST];
	u8 numNestedScripts;
	u8 cutSceneStackPointer;
	u8 cutSceneScriptIndex;
	u16 cutScenePtr[MAX_CUTSCENE];
	u8 cutSceneScript[MAX_CUTSCENE];
	vint cutSceneData[MAX_CUTSCENE];
	u8 currentScript;            /* 0xFF = none */
	const u8 *scriptOrg;
	u16 scriptOrgSize;
	u16 pc;                      /* offset from scriptOrg */
	u8 opcode;
	u16 resultVarNumber;
	s16 vars[NUM_VARS];
	vint timers[4];              /* variables 11, 12, 13, 47 in full (vm.c var_value) */
	vint vmStack[VM_STACK];
	u8 stackPos;
	SentenceTab sentence[NUM_SENTENCE];
	u8 sentenceNum;

	/* objects */
	u8 objOwnerState[NUM_GLOBAL_OBJECTS]; /* owner | state << 4 (object.c) */
	u8 classData[NUM_GLOBAL_OBJECTS];  /* (loomrt: u32 class bits) classes 1-4, 24, 8 as bits 0-4, 7
	                                    * (object.c): after the remap Loom uses classes 1-4, 8 and
	                                    * 18-24, and 18-23 only on actors (both playthroughs) */
	u8 actorClass[NUM_ACTORS];         /* the actors' classes 17-23, bits 0-6; setting a class loom64
	                                    * does not keep is fatal */
	u16 numGlobalObjects;
	ObjectData objs[NUM_LOCAL_OBJECTS];
	u8 numObjectsInRoom;
	u16 newNames[NUM_NEWNAMES];
	u8 drawObjectQue[DRAW_QUEUE];
	u8 drawObjectQueNr;

	/* room */
	u8 currentRoom, roomResource;
	RoomInfo ri;
	int roomWidth, roomHeight;
	u16 localScriptOffsets[NUM_LOCAL_SCRIPTS];
	u16 ENCD_offs, EXCD_offs;
	const u8 *boxes;             /* in the room resource: u8 n, n x 18 bytes */
	u8 boxFlags[MAX_BOXES];      /* their flags (setBoxFlags changes them) */
	u16 boxesSize;
	const u8 *boxMatrix;         /* in the room resource */
	u16 boxMatrixSize;
	u8 roomPalette[16], shadowPalette[16];
	u8 egoPositioned;
	u8 fullRedraw, bgNeedsRedraw, completeScreenRedraw;
	u8 switchRoomEffect, switchRoomEffect2, newEffect, doEffect;
	u8 shakeEnabled;
	int screenStartStrip, screenEndStrip, screenTop;
	int screenB, screenH;

	/* camera */
	struct {
		int curX, curY, destX, destY, lastX, lastY;
		int leftTrigger, rightTrigger;
		u8 mode, follows, movingToActor;
	} camera;

	/* actors */
	Actor actors[NUM_ACTORS];

	/* verbs, strings, text */
	VerbSlot verbs[NUM_VERBS];
	u8 verbMouseOver;
	StringTab string[6];
	u16 stringSize[NUM_STRINGS];
	u8 charsetBuffer[CHARSET_BUF];
	int charsetBufPos;
	u8 haveMsg;
	int talkDelay;
	u8 keepText;
	int msgCount;
	u8 useTalkAnims;
	u8 actorToPrintStrFor;
	u8 charsetColor;
	int nextLeft, nextTop;
	u8 charsetCurId;
	u8 haveActorSpeechMsg;
	u8 defaultTextSpeed;

	/* input / cursor */
	int mouseX, mouseY, virtMouseX, virtMouseY;
	u8 leftBtnPressed, rightBtnPressed;
	u16 keyPressed;
	u16 mouseAndKeyboardStat;
	int cursorState;
	int userPut;
	u8 currentCursor;
	u8 cursorAnimate;
	u8 cursorAnimateIndex;
	u8 cursorColor;
	u8 cursorHotspots[8];
	u16 cursorImages[4][16]; /* rows, bit 15 leftmost */
	u8 paused, restartQuery, restartRequested, quitRequested;

	/* timing */
	u8 screenEffectFlag;
	u32 randSeed;
	u16 frame;
	int forcedMusicTimer;   /* -1 = none */
	u8 fastMode;

	/* errors */
	u8 fatal;
	u16 fatalCode;
	u16 fatalScript, fatalPc;    /* the running script's number and pc then */
	u8 fatalOpcode;
} Engine;

extern Engine G;

#define VAR(i) (G.vars[(i)])

/* the little-endian reads loomrt's rd16 does */
#define RD16(p) ((u16)(p)[0] | (u16)(p)[1] << 8)
#define RDS16(p) ((int)(s16)RD16(p))

/* vm.c */
void vm_fatal(u16 code);
vint var_value(u8 var);              /* variable var as loomrt has it (the timers in full) */
void timers_advance(int delta);      /* the engine's timers (11, 12, 13, 47) */
u8 fetchScriptByte(void);
u16 fetchScriptWord(void);
int fetchScriptWordSigned(void);
vint vm_read_var(u16 var);
void vm_write_var(u16 var, vint value);
void runScript(u16 script, u8 freezeResistant, u8 recursive, const vint *lvarptr);
void runObjectScript(u16 object, u8 entry, u8 freezeResistant, u8 recursive, const vint *vars);
void stopScript(u16 script);
void stopObjectScript(u16 script);
void stopObjectCode(void);
u8 getScriptSlot(void);
void runScriptNested(u8 slot);
void runAllScripts(void);
void runExitScript(void);
void runEntryScript(void);
void killScriptsAndResources(void);
void freezeScripts(u8 flag);
void unfreezeScripts(void);
void decreaseScriptDelay(int amount);
u8 isScriptInUse(u16 script);
u8 isScriptRunning(u16 script);
void beginCutscene(const vint *args);
void endCutscene(void);
void abortCutscene(void);
void beginOverride(void);
void endOverride(void);
void checkAndRunSentenceScript(void);
void doSentence(u8 verb, u16 a, u16 b);
void runInputScript(int clickArea, int val, int mode);
void runInventoryScript(int i);
u16 getVerbEntrypoint(u16 obj, u8 entry);
void updateScriptPtr(void);
void getScriptBaseAddress(void);
void vm_follow_heap(void); /* (engine_init: the heap tells the VM when it moves the running script) */
int resStrLen(const u8 *src);
void executeScript(void);

/* opcodes.c */
void executeOpcode(u8 op);

/* object.c */
u8 getState(u16 obj);
void putState(u16 obj, u8 state);
u8 getOwner(u16 obj);
void putOwner(u16 obj, u8 owner);
u8 getClass(u16 obj, u8 cls);
u32 getClassData(u16 obj);
void clearClassData(u16 obj);
void putClass(u16 obj, u8 cls, u8 set);
u8 whereIsObject(u16 object);
int getObjectIndex(u16 object);
void getObjectXYPos(u16 object, int *x, int *y, int *dir);
int getObjectOrActorXY(u16 object, int *x, int *y);
int getObjectOrActorWidth(u16 object, int *width);
int getObjActToObjActDist(u16 a, u16 b);
u16 findObject(int x, int y);
int getObjX(u16 obj);
int getObjY(u16 obj);
void updateObjectStates(void);
void clearRoomObjects(void);
void resetRoomObjects(void);
void setObjectName(u16 obj);
const u8 *getObjOrActorName(u16 obj);
const u8 *getOBCDFromObject(u16 obj);
void addObjectToDrawQue(u8 idx);
void clearDrawObjectQueue(void);
void markObjectRectAsDirty(u16 obj);
int getDist(int x, int y, int x2, int y2);
#define objIsActor(obj) ((obj) < NUM_ACTORS)

/* room.c */
void startScene(u8 room);
void setupRoomSubBlocks(void);
void initScreens(int b, int h);
u8 room_parse(u8 room, RoomInfo *ri);

/* boxes.c */
u8 getNumBoxes(void);
u8 getBoxFlags(u8 box);
void setBoxFlags(u8 box, u8 val);
void getBoxCoordinates(u8 box, BoxCoords *b);
u8 checkXYInBoxBounds(u8 box, int x, int y);
void closestPtsOnBox(const BoxCoords *box, const Point16 *pts, Point16 *out, u16 *distance, u8 n);
u8 boxTest(const BoxCoords *b, int x, int y, u8 threshold);
u16 isqrt(u16 n);
u8 getMaskFromBox(u8 box);
int getNextBox(u8 from, u8 to);
void getGates(const BoxCoords *box1, const BoxCoords *box2, Point16 gateA[2], Point16 gateB[2]);
u8 compareSlope(const Point16 *p1, const Point16 *p2, const Point16 *p3);
void closestPtOnLine(const Point16 *lineStart, const Point16 *lineEnd, const Point16 *p, Point16 *result);

/* actor.c */
Actor *derefActor(int id);
Actor *derefActorSafe(int id);
u8 isValidActor(int id);
void actors_init(void);
void initActor(Actor *a, s8 mode);
void putActor(Actor *a, int x, int y, u8 room);
void putActorHere(Actor *a);
void showActor(Actor *a);
void hideActor(Actor *a);
void showActors(void);
void setActorCostume(Actor *a, u8 c);
void setDirection(Actor *a, int dir);
void turnToDirection(Actor *a, int dir);
void faceToObject(Actor *a, u16 obj);
void animateActor(Actor *a, u8 anim);
void startAnimActor(Actor *a, u8 frame);
void stopActorMoving(Actor *a);
void setActorWalkSpeed(Actor *a, u16 sx, u16 sy);
void startWalkActor(Actor *a, int x, int y, int dir);
void walkActorToActor(u8 actor, u8 toActor, u8 dist);
void walkActors(void);
void adjustActorPos(Actor *a);
void adjustXYToBeInBox(Actor *a, int dstX, int dstY, int *outX, int *outY, u8 *outBox);
void runActorTalkScript(Actor *a, u8 frame);
void setActorPalette(Actor *a, u8 idx, u8 val);
void setElevation(Actor *a, int elev);
void classChanged(Actor *a, u8 cls, u8 set);
#define isInCurrentRoom(a) ((a)->room == G.currentRoom)
u8 newDirToOldDir(int dir);
int oldDirToNewDir(u8 dir);
void setTalkingActor(u8 i);
#define getTalkingActor() ((u8)VAR(VAR_TALK_ACTOR))
void workaroundLoomHetchelDoubleHead(Actor *a, u8 act);
void processActors(void);
u8 getActorFromPos(int x, int y);

/* costume.c (the animation part of loomrt's costume.c) */
void resetActorCostume(Actor *a);
void costumeDecodeData(Actor *a, u8 frame, u16 usemask);
u8 costume_increaseAnims(Actor *a);
void costume_draw(Actor *a, int xstartStrip, int mainHeight, u8 masked);

/* camera.c */
void setCameraAtEx(int at);
void setCameraAt(int x, int y);
void setCameraFollows(Actor *a);
void moveCamera(void);
void cameraMoved(void);
void panCameraTo(int x, int y);
void actorFollowCamera(u8 act);

/* render.c: the drawing decisions (loomrt render.c); the picture is gfx.h's */
void render_init(void);
void render_begin_actors(void);
void render_clear_text(void);
void render_clear_main_screen_layer(void);
void render_clear_rect(int x1, int y1, int x2, int y2);
void render_fill_rows(int y0, int y1, u8 color);
void render_room_changed(void);
void render_handle_drawing(void);
extern u8 render_deferN, render_pend;
void render_settle(u8 now);
void render_draw_box(int x, int y, int x2, int y2, u8 color);
void render_draw_actors(Actor **sorted, u8 n);

/* text.c */
void printString(u8 m, const u8 *msg);
void actorTalk(const u8 *msg);
void stopTalk(void);
void displayDialog(void);
void drawString(u8 a, const u8 *msg);
int convertMessageToString(const u8 *msg, u8 *dst, int dstSize);
void loadPtrToString(u8 idx, const u8 *src); /* 0 src = from script */
void restoreCharsetBg(void);
u8 *string_ptr(int idx);

/* verbs.c */
u8 getVerbSlot(u8 id, u8 mode);
void killVerb(u8 slot);
void setVerbObject(u8 room, u16 object, u8 verb);
void drawVerb(u8 slot, u8 mode);
void verbMouseOver(u8 verb);
void checkExecVerbs(void);
void handleMouseOver(void);
void redrawVerbs(void);
u8 findVerbAtPos(int x, int y);
void verbs_reset(void);

/* sound.c (the logic side: the queue) */
void sound_start(u8 id);
void sound_stop(u8 id);
void sound_stop_all(void);
u8 sound_is_running(u8 id);
void sound_process(void);
void sound_init(void);

/* loop.c */
void cursor_define_from_char(u8 idx, u8 chr);
void cursor_set_hotspot(u8 idx, u8 x, u8 y);
u8 cursor_get(const u16 **rows, u8 *hotX, u8 *hotY, u8 *color);
void rng_seed(u32 seed);
u16 rng_next(u16 max);
void fadeIn(u8 effect);
void fadeOut(u8 effect);
u8 engine_init(void);
void engine_boot(void);
int engine_frame_delta(void);
void scummLoop(int delta);

#endif
