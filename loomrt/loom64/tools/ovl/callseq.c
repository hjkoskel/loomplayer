/* loom64: records the call sequence of a program built with -finstrument-functions, for ovlplan.py:
 * a function's address (8 bytes) on entry, 0 on return, into the file $CALLSEQ. GPLv2+. */
#include <stdio.h>
#include <stdlib.h>
typedef unsigned char u8;

static FILE *out;

__attribute__((no_instrument_function)) static void put(unsigned long long v) {
	if (!out && !(out = fopen(getenv("CALLSEQ"), "wb"))) exit(1);
	fwrite(&v, sizeof v, 1, out);
}

/* callseq_quiet (vm.c's executeScript, built with -DCALLSEQ_QUIET): the opcode is one the C64 does in
 * src/engine/vmcore.s, with no C call, so its calls are left out; but for sound_is_running, which the
 * assembly calls too (and what that calls) */
int callseq_quiet;
static int loud; /* (sound_is_running's calls, while quiet) */
u8 sound_is_running(u8 id);

__attribute__((no_instrument_function)) void __cyg_profile_func_enter(void *fn, void *site) {
	(void)site;
	if (callseq_quiet && !loud) {
		if (fn != (void *)sound_is_running) return;
	}
	if (callseq_quiet) loud++;
	put((unsigned long long)(unsigned long)fn);
}

__attribute__((no_instrument_function)) void __cyg_profile_func_exit(void *fn, void *site) {
	(void)fn;
	(void)site;
	if (callseq_quiet && !loud) return;
	if (callseq_quiet) loud--;
	put(0);
}
