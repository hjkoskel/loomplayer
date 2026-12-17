/* loomrt - engine state shared by the VM, rooms, objects, actors and text.
 * Structure mirrors ScummEngine (v3old path) so code can be checked against
 * ScummVM engines/scumm (GPLv2+). Single global instance `G`. */
#ifndef LOOMRT_ENGINE_H
#define LOOMRT_ENGINE_H

#include <stdint.h>

#include "gfx.h"
#include "res.h"

/* ---- sizes (resource_v4.cpp readIndexFile for GF_OLD_BUNDLE, script.h) ---- */
#define NUM_SCRIPT_SLOT 80
#define NUM_SCRIPT_LOCAL 25
#define NUM_VARS 800
#define NUM_LOCAL_OBJECTS 200
#define NUM_ACTORS 13
#define NUM_VERBS 100
#define NUM_NEWNAMES 50
#define NUM_STRINGS 50
#define NUM_SENTENCE 6
#define NUM_INVENTORY 80
#define NUM_GLOBAL_SCRIPTS 200
#define MAX_NEST 15
#define MAX_CUTSCENE 5
#define CHARSET_BUF 512

#define SCRIPT_ENCD 10002
#define SCRIPT_EXCD 10001

enum { ssDead = 0, ssPaused = 1, ssRunning = 2 };
enum { WIO_NOT_FOUND = -1, WIO_INVENTORY = 0, WIO_ROOM = 1, WIO_GLOBAL = 2, WIO_LOCAL = 3, WIO_FLOBJECT = 4 };
enum { CAM_NORMAL = 1, CAM_FOLLOW = 2, CAM_PANNING = 3 };
enum { kVerbClickArea = 1, kSceneClickArea = 2, kInventoryClickArea = 3, kKeyClickArea = 4, kSentenceClickArea = 5 };
enum { MBS_LEFT_CLICK = 0x8000, MBS_RIGHT_CLICK = 0x4000, MBS_MOUSE_MASK = 0xC000, MBS_MAX_KEY = 0x0200 };
enum { MF_NEW_LEG = 1, MF_IN_LEG = 2, MF_TURN = 4, MF_LAST_LEG = 8 };
#define OF_OWNER_ROOM 0x0F
#define INVALID_BOX 255

/* class ids (object.h) and their small-header remapping in getClass/putClass */
enum {
	kObjectClassNeverClip = 20, kObjectClassAlwaysClip = 21, kObjectClassIgnoreBoxes = 22,
	kObjectClassYFlip = 29, kObjectClassXFlip = 30, kObjectClassPlayer = 31, kObjectClassUntouchable = 32
};

/* ---- scumm variables (vars.cpp setupScummVars + v5 additions) ---- */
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
	uint32_t offs;
	int32_t delay;
	uint16_t number;
	uint16_t delayFrameCount;
	uint8_t status, where, freezeResistant, recursive, freezeCount, didexec, cutsceneOverride, cycle;
} ScriptSlot;

typedef struct {
	uint16_t number;
	uint8_t where, slot;
} NestedScript;

typedef struct {
	uint8_t verb, preposition;
	uint16_t objectA, objectB;
	uint8_t freezeCount;
} SentenceTab;

typedef struct {
	int objNr;
	int x, y, width, height;
	int walkX, walkY;
	int parent, parentState, actorDir;
	int state;
	uint16_t obim, obcd;
	int hasImage;
} ObjectData;

typedef struct { int16_t x, y; } Point16;
typedef struct { Point16 ul, ur, lr, ll; } BoxCoords;

typedef struct {
	uint16_t animCounter;
	uint8_t soundCounter, soundPos;
	uint16_t stopped;
	uint16_t curpos[16], start[16], end[16], frame[16];
} CostumeData;

typedef struct {
	Point16 dest;
	int destbox;            /* byte in ScummVM */
	int destdir;
	Point16 cur;
	int curbox;
	Point16 next;
	Point16 point3;
	int32_t deltaXFactor, deltaYFactor;
	uint16_t xfrac, yfrac, xAdd, yAdd;
	int facing;
} WalkData;

typedef struct {
	int number;
	int room;
	int x, y;               /* _pos (int16 in ScummVM) */
	int top, bottom;
	int elevation;
	int width;
	int costume;
	int facing, targetFacing;
	int moving;             /* MF_* (byte) */
	int visible;
	int walkbox;            /* byte */
	int ignoreBoxes, forceClip, ignoreTurns;
	unsigned speedx, speedy;
	int talkColor, talkPosX, talkPosY;
	int scalex, scaley, boxscale;
	int charset;
	int initFrame, walkFrame, standFrame, talkStartFrame, talkStopFrame;
	int talkScript, walkScript;
	int animSpeed, animProgress; /* bytes */
	int lastValidX, lastValidY;
	int costumeNeedsInit;
	int needRedraw, needBgReset;
	int frame;
	unsigned stepX, stepThreshold;  /* Actor_v3 */
	int shadowMode, layer;
	uint8_t palette[32];
	uint8_t sound[1];
	CostumeData cost;
	WalkData walk;
	uint8_t usage[32];      /* gfx usage bits: room strips (0..255) this actor was drawn into */
	uint8_t name[64];
	int hasName;
} Actor;

typedef struct {
	int16_t xpos, ypos, right, height;
	uint8_t color, charset, center, overhead, noTalkAnim, wrapping;
} TextStyle;

typedef struct {
	TextStyle cur, def;     /* _string[i] fields and _string[i]._default */
} StringTab;

typedef struct {
	int verbid;
	int x, y;               /* curRect.left/top */
	int right, bottom;      /* curRect */
	int origLeft;
	int color, hicolor, dimcolor, bkcolor;
	int type;               /* 0 text, 1 image */
	int charsetNr, curmode, saveid, key, center, imgindex;
	uint8_t *data;          /* rtVerb resource (name or image) */
	int dataSize;
	int oldLeft, oldTop, oldRight, oldBottom; /* oldRect, oldLeft == -1: none */
} VerbSlot;

typedef struct {
	/* resources */
	LoomRes res;
	int haveRes;

	/* VM */
	ScriptSlot slot[NUM_SCRIPT_SLOT];
	int32_t localvar[NUM_SCRIPT_SLOT][NUM_SCRIPT_LOCAL + 1];
	NestedScript nest[MAX_NEST];
	int numNestedScripts;
	int cutSceneStackPointer;
	int cutSceneScriptIndex;
	uint32_t cutScenePtr[MAX_CUTSCENE];
	uint8_t cutSceneScript[MAX_CUTSCENE];
	int32_t cutSceneData[MAX_CUTSCENE];
	int currentScript;           /* 0xFF = none */
	const uint8_t *scriptOrg;    /* _scriptOrgPointer */
	uint32_t scriptOrgSize;
	uint32_t pc;                 /* _scriptPointer - _scriptOrgPointer */
	uint8_t opcode;
	int resultVarNumber;
	int32_t vmStack[150];
	int stackPos;
	int32_t vars[NUM_VARS];
	SentenceTab sentence[NUM_SENTENCE];
	int sentenceNum;

	/* objects */
	uint8_t objState[1000], objOwner[1000];
	uint32_t classData[1000];
	int numGlobalObjects;
	ObjectData objs[NUM_LOCAL_OBJECTS];
	int numObjectsInRoom;
	int newNames[NUM_NEWNAMES];
	uint8_t *newNameData[NUM_NEWNAMES];
	int inventory[NUM_INVENTORY];

	/* room */
	int currentRoom, roomResource;
	RoomInfo ri;
	int roomWidth, roomHeight;
	uint16_t localScriptOffsets[1024 - NUM_GLOBAL_SCRIPTS];
	uint16_t ENCD_offs, EXCD_offs;
	uint8_t *boxes;              /* rtMatrix 2 copy: [n][n*18] */
	int boxesSize;
	uint8_t *boxMatrix;          /* rtMatrix 1 copy */
	int boxMatrixSize;
	int egoPositioned;
	int fullRedraw, bgNeedsRedraw;
	uint8_t roomPalette[16], shadowPalette[16];
	int switchRoomEffect, switchRoomEffect2, newEffect, doEffect;
	int shakeEnabled;
	int screenStartStrip, screenEndStrip, screenTop;
	int screenB, screenH;        /* initScreens(b, h) */
	int drawObjectQue[200];
	int drawObjectQueNr;

	/* camera */
	struct {
		int curX, curY, destX, destY, lastX, lastY;
		int leftTrigger, rightTrigger;
		int mode, follows, movingToActor;
	} camera;

	/* actors */
	Actor actors[NUM_ACTORS];

	/* verbs, strings, text */
	VerbSlot verbs[NUM_VERBS];
	int verbMouseOver;
	uint8_t *strings[NUM_STRINGS];
	int stringSize[NUM_STRINGS];
	StringTab string[6];
	uint8_t charsetBuffer[CHARSET_BUF];
	int charsetBufPos;
	int haveMsg;
	int talkDelay;
	int keepText;
	int msgCount;
	int useTalkAnims;
	int actorToPrintStrFor;
	int charsetColor;
	int nextLeft, nextTop;
	int charsetCurId;
	int haveActorSpeechMsg;
	int defaultTextSpeed;

	/* input / cursor */
	int mouseX, mouseY, virtMouseX, virtMouseY;
	int leftBtnPressed, rightBtnPressed;
	int keyPressed;              /* pending key (ScummVM keycode), 0 = none */
	int mouseAndKeyboardStat;
	int cursorState, userPut, currentCursor;
	int cursorAnimate;
	int paused;                  /* pause key: frontend shows the banner, waits for a key, clears it */
	int restartQuery;            /* restart key: frontend asks, then restarts */

	/* timing */
	int saveLoadFlag;
	int completeScreenRedraw;
	int screenEffectFlag;        /* a fadeIn happened since the last fadeOut */
	uint32_t randSeed;           /* Common::RandomSource */    /* set by a load; handled at the start of the next scummLoop */
	int frame;

	/* replay/injection hooks */
	int (*randomHook)(int max, void *user);
	void *randomUser;
	int forcedMusicTimer;   /* -1 = none */
	int fastMode;           /* ScummVM _fastMode: suppresses actor (walk) sounds; set when replaying fast references */
	int (*soundRunningHook)(int snd, int running, void *user); /* replay: override isSoundRunning */
	void *soundRunningUser;
	int copyProtection;     /* 0: skip copy protection (decision #2) */

	/* hooks for tracing */
	void (*opHook)(int slot, int number, uint32_t offs, uint8_t opcode);
	void (*textHook)(int slot, const uint8_t *msg);
	void (*randHook)(int max, int value);
	void (*soundHook)(int snd, int running);
	void (*musicTimerHook)(int value); /* updateMusicTimer's value, each frame (loom64's replay) */

	/* errors */
	int fatal;
	char fatalMsg[256];
} Engine;

extern Engine G;

#define VAR(i) (G.vars[(i)])

/* vm.c */
void vm_fatal(const char *fmt, ...);
extern unsigned vm_maxVar, vm_maxLocal;
int vm_read_var(unsigned var);
void vm_write_var(unsigned var, int value);
void runScript(int script, int freezeResistant, int recursive, const int *lvarptr);
void runObjectScript(int object, int entry, int freezeResistant, int recursive, const int *vars);
void stopScript(int script);
void stopObjectScript(int script);
void stopObjectCode(void);
int getScriptSlot(void);
void runScriptNested(int slot);
void runAllScripts(void);
void runExitScript(void);
void runEntryScript(void);
void killScriptsAndResources(void);
void freezeScripts(int flag);
void unfreezeScripts(void);
void decreaseScriptDelay(int amount);
int isScriptInUse(int script);
int isScriptRunning(int script);
void beginCutscene(const int *args);
void endCutscene(void);
void abortCutscene(void);
void beginOverride(void);
void endOverride(void);
void checkAndRunSentenceScript(void);
void doSentence(int verb, int a, int b);
void runInputScript(int clickArea, int val, int mode);
void runInventoryScript(int i);
int getVerbEntrypoint(int obj, int entry);
void updateScriptPtr(void);
void getScriptBaseAddress(void);
int resStrLen(const uint8_t *src);
void executeScript(void);

/* opcodes.c */
void executeOpcode(uint8_t op);

/* object.c */
int getState(int obj);
void putState(int obj, int state);
int getOwner(int obj);
void putOwner(int obj, int owner);
int getClass(int obj, int cls);
void putClass(int obj, int cls, int set);
int whereIsObject(int object);
int getObjectIndex(int object);
void getObjectXYPos(int object, int *x, int *y, int *dir);
int getObjectOrActorXY(int object, int *x, int *y);
int getObjectOrActorWidth(int object, int *width);
int getObjActToObjActDist(int a, int b);
int findObject(int x, int y);
int getObjX(int obj);
int getObjY(int obj);
void updateObjectStates(void);
void clearRoomObjects(void);
void resetRoomObjects(void);
void setObjectName(int obj);
const uint8_t *getObjOrActorName(int obj);
const uint8_t *getOBCDFromObject(int obj);
void addObjectToDrawQue(int idx);
void clearDrawObjectQueue(void);
void markObjectRectAsDirty(int obj);
static inline int objIsActor(int obj) { return obj < NUM_ACTORS; }
int getDist(int x, int y, int x2, int y2);

/* room.c */
void startScene(int room);
void setupRoomSubBlocks(void); /* (re)parse the current room resource */
void initScreens(int b, int h);

/* boxes.c */
int getNumBoxes(void);
int getBoxFlags(int box);
void setBoxFlags(int box, int val);
BoxCoords getBoxCoordinates(int box);
int checkXYInBoxBounds(int box, int x, int y);
int getClosestPtOnBox(BoxCoords box, int x, int y, int16_t *outX, int16_t *outY);
void createBoxMatrix(void);
int getMaskFromBox(int box);
int getNextBox(int from, int to);
void getGates(BoxCoords box1, BoxCoords box2, Point16 gateA[2], Point16 gateB[2]);
int compareSlope(Point16 p1, Point16 p2, Point16 p3);
Point16 closestPtOnLine(Point16 lineStart, Point16 lineEnd, Point16 p);

/* actor.c */
Actor *derefActor(int id, const char *who);
Actor *derefActorSafe(int id, const char *who);
int isValidActor(int id);
void actors_init(void);
void initActor(Actor *a, int mode);
void putActor(Actor *a, int x, int y, int room);
void putActorHere(Actor *a);
void showActor(Actor *a);
void hideActor(Actor *a);
void showActors(void);
void setActorCostume(Actor *a, int c);
void setDirection(Actor *a, int dir);
void turnToDirection(Actor *a, int dir);
void faceToObject(Actor *a, int obj);
void animateActor(Actor *a, int anim);
void startAnimActor(Actor *a, int frame);
void stopActorMoving(Actor *a);
void setActorWalkSpeed(Actor *a, int sx, int sy);
void startWalkActor(Actor *a, int x, int y, int dir);
void walkActorToActor(int actor, int toActor, int dist);
void walkActors(void);
void adjustActorPos(Actor *a);
void adjustXYToBeInBox(Actor *a, int dstX, int dstY, int *outX, int *outY, int *outBox);
void runActorTalkScript(Actor *a, int frame);
void setActorPalette(Actor *a, int idx, int val);
void setElevation(Actor *a, int elev);
void classChanged(Actor *a, int cls, int set);
int isInCurrentRoom(const Actor *a);
int newDirToOldDir(int dir);
int oldDirToNewDir(int dir);
void setTalkingActor(int i);
int getTalkingActor(void);
void workaroundLoomHetchelDoubleHead(Actor *a, int act);
void processActors(void);
int getActorFromPos(int x, int y);
void resetActorCostume(Actor *a);

/* camera.c */
void setCameraAtEx(int at);
void setCameraAt(int x, int y);
void setCameraFollows(Actor *a);
void moveCamera(void);
void cameraMoved(void);
void panCameraTo(int x, int y);
void actorFollowCamera(int act);

/* text.c */
void printString(int m, const uint8_t *msg);
void actorTalk(const uint8_t *msg);
void stopTalk(void);
void displayDialog(void);
void drawString(int a, const uint8_t *msg);
int convertMessageToString(const uint8_t *msg, uint8_t *dst, int dstSize);
void loadPtrToString(int idx, const uint8_t *src); /* NULL src = from script */
void restoreCharsetBg(void);
int charset_string_width(const uint8_t *s);
void string_load_default(int slot);
void string_save_default(int slot);

/* verbs.c */
int getVerbSlot(int id, int mode);
void killVerb(int slot);
void setVerbObject(int room, int object, int verb);
void drawVerb(int slot, int mode);
void verbMouseOver(int verb);
void checkExecVerbs(void);
void handleMouseOver(void);
void redrawVerbs(void);
int findVerbAtPos(int x, int y);
void verbs_reset(void);

/* sound.c (sound.h has the output side) */
void sound_start(int id);
void sound_stop(int id);
void sound_stop_all(void);
int sound_is_running(int id);

/* cursor (loop.c) */
void cursor_define_from_char(int idx, int chr);
void cursor_set_hotspot(int idx, int x, int y);
/* rows[y] bit (15 - x) = pixel; returns 1 while the cursor is shown */
int cursor_get(uint16_t rows[16], int *hotX, int *hotY, int *color);
void rng_seed(uint32_t seed);
unsigned rng_next(unsigned max);
void fadeIn(int effect);
void fadeOut(int effect);
size_t cursor_state_size(void);
void cursor_state_get(uint8_t *out);
void cursor_state_set(const uint8_t *in);

/* loop.c */
void engine_request_restart(void);
void engine_request_quit(void);
int engine_quit_requested(void);
int engine_restart_requested(void);
int engine_init(const char *dataDir, char *err, int errLen);
void engine_shutdown(void);
void engine_boot(void);
int engine_frame_delta(void);
void scummLoop(int delta);

#endif
