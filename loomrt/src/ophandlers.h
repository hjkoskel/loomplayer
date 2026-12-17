/* loomrt - opcode handler ids shared by disasm.c and opcodes.c. GPLv2+. */
#ifndef LOOMRT_OPHANDLERS_H
#define LOOMRT_OPHANDLERS_H

enum {
	H_NONE = 0,
	H_stopObjectCode, H_putActor, H_startMusic, H_getActorRoom, H_isGreaterEqual,
	H_drawObject, H_getActorElevation, H_setState, H_isNotEqual, H_faceActor,
	H_startScript, H_getVerbEntrypoint, H_resourceRoutines, H_walkActorToActor,
	H_putActorAtObject, H_ifState, H_getObjectOwner, H_animateActor, H_panCameraTo,
	H_actorOps, H_print, H_actorFromPos, H_getRandomNr, H_and, H_jumpRelative,
	H_doSentence, H_move, H_multiply, H_startSound, H_ifClassOfIs, H_walkActorTo,
	H_isActorInBox, H_stopMusic, H_saveLoadGame, H_getActorY, H_loadRoomWithEgo,
	H_setVarRange, H_stringOps, H_equalZero, H_setOwnerOf, H_delayVariable,
	H_cursorCommand, H_putActorInRoom, H_delay, H_ifNotState, H_setBoxFlags,
	H_getInventoryCount, H_setCameraAt, H_roomOps, H_getDist, H_findObject,
	H_walkActorToObject, H_startObject, H_isLessEqual, H_subtract, H_waitForActor,
	H_stopSound, H_findInventory, H_drawBox, H_cutscene, H_chainScript, H_getActorX,
	H_isLess, H_increment, H_isEqual, H_waitForSentence, H_pickupObject,
	H_actorFollowCamera, H_setObjectName, H_getActorMoving, H_or, H_beginOverride,
	H_add, H_divide, H_oldRoomEffect, H_setClass, H_freezeScripts, H_stopScript,
	H_getActorFacing, H_getClosestObjActor, H_getStringWidth, H_isScriptRunning,
	H_debug, H_getActorWidth, H_stopObjectScript, H_lights, H_getActorCostume,
	H_loadRoom, H_isGreater, H_verbOps, H_getActorWalkBox, H_isSoundRunning,
	H_breakHere, H_systemOps, H_saveLoadVars, H_notEqualZero, H_expression,
	H_wait, H_endCutscene, H_decrement, H_pseudoRoom, H_printEgo,
	H_COUNT
};

/* dis_handler(0xab) returns H_COUNT: saveRestoreVerbs */
#define H_saveRestoreVerbs H_COUNT

#endif
