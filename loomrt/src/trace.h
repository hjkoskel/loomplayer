/* loomrt - loomtrace v1 writer (docs/TRACE_FORMAT.md). GPLv2+. */
#ifndef LOOMRT_TRACE_H
#define LOOMRT_TRACE_H
#include <stdio.h>

void trace_open(FILE *f, int ops);
void trace_close(void);
void trace_frame_begin(int delta, int lbtn, int rbtn);
void trace_frame_end(void);
#endif
