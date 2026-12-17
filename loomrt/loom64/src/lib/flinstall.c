/* loom64 fast loader: uploads the drive code to the 1581 at $0500 with M-W and starts it with M-E.
 * After this nothing may use the KERNAL's serial routines (not even closing the command channel):
 * the drive only speaks the fast loader's protocol until fl_quit. GPLv2+. */
#include <cbm.h>
#include <string.h>

#define DRIVE_AT 0x0500u
extern const unsigned char fl_drive[];
extern const unsigned fl_drive_size;
void fl_init(void);

/* 0: the drive runs the loader; 1: no drive; 2: upload failed */
unsigned char fl_install(void) {
	static unsigned char cmd[6 + 32];
	unsigned o, n;
	if (cbm_open(15, 8, 15, "")) return 1;
	cmd[0] = 'm', cmd[1] = '-', cmd[2] = 'w'; /* (cc65 makes these PETSCII "M-W") */
	for (o = 0; o < fl_drive_size; o += n) {
		n = fl_drive_size - o > 32 ? 32 : fl_drive_size - o;
		cmd[3] = (unsigned char)(DRIVE_AT + o), cmd[4] = (unsigned char)((DRIVE_AT + o) >> 8), cmd[5] = (unsigned char)n;
		memcpy(cmd + 6, fl_drive + o, n);
		if (cbm_write(15, cmd, 6 + n) != (int)(6 + n)) return 2;
	}
	cmd[2] = 'e', cmd[3] = (unsigned char)DRIVE_AT, cmd[4] = DRIVE_AT >> 8;
	if (cbm_write(15, cmd, 5) != 5) return 2;
	fl_init();
	return 0;
}
