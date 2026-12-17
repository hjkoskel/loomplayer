/* loomrt - save games (own format). GPLv2+. */
#ifndef LOOMRT_SAVE_H
#define LOOMRT_SAVE_H

void save_set_dir(const char *dir); /* default: $LOOMRT_SAVEDIR, else the user data dir + /loomrt */
const char *save_dir(void);
int save_write(int slot, const char *name); /* 0 = ok */
int save_read(int slot);                    /* 0 = ok; restores the whole engine state */
int save_exists(int slot);
int save_get_name(int slot, char *out, int n); /* 0 = ok */
int save_rename(int slot, const char *name);

#endif
