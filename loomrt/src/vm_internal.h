/* loomrt - VM internals shared by vm.c and opcodes.c. GPLv2+. */
#ifndef LOOMRT_VM_INTERNAL_H
#define LOOMRT_VM_INTERNAL_H

#include <stdlib.h>

#include "engine.h"

uint8_t fetchScriptByte(void);
unsigned fetchScriptWord(void);
int fetchScriptWordSigned(void);

#endif
