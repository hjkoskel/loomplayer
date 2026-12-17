/* loom64 fast loader (src/lib/fastload.s, flinstall.c, drive side src/drive/d1581.s). GPLv2+. */
#ifndef FASTLOAD_H
#define FASTLOAD_H
extern unsigned char fl_t, fl_s;
#pragma zpsym("fl_t")
#pragma zpsym("fl_s")
extern unsigned char fl_buf[256];
unsigned char fl_install(void); /* 0 = fine */
extern unsigned char fl_status; /* builds that install from ONCE (src/lib/flonce.s): fl_install's result */
void fl_init(void);
unsigned char fl_read(void); /* sector fl_t/fl_s -> fl_buf; 1 = fine */
/* fl_t | FL_FRESH: from the disk, not the sector the drive read ahead (the one the last one sent links
 * to): for the first read of a disk that may have been changed meanwhile */
#define FL_FRESH 0x80
void fl_quit(void);
#endif
