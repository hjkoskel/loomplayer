/* loomrt - SID mode: the source file tools/sidexport writes (game data -> sidconv input) and the
 * interface of the sound driver inside the .sid that tools/sidconv writes (src/sidplay.c calls it).
 *
 * Source file: char magic[8] "LOOMSIDS" | u32 version | { char tag[4] | u32 length | bytes } ... | "END\0"
 * (little endian), one section per sound:
 *   MUS   u16 sound, the sound's AdLib music data (Player_AD's musicData: the AD block after its header)
 *   SFX   u16 sound, u8 priority, u8 loops (still playing when the capture ended), u16 frames,
 *         frames * 3 records of SID_SFX_REC bytes, one per 1/50 s and effect channel, taken from
 *         Player_AD and the emulated OPL after each frame:
 *         u8 playing, u8 key, u16 fnum, u8 block, u8 con, u8 fb, u16 carLevel, u16 modLevel,
 *         u8 carWf, u8 modWf, u8 carMult, u8 modMult  (levels: 0 loudest .. 511 silent, 0.1875 dB)
 *
 * The .sid (PSID v2, one tune per sound: subtune k plays sound sidTune[k]) loads at SID_LOAD and starts
 * with a jump table, so a game can drive it like a C64 game drives its music driver:
 *   SID_LOAD+0  init   A = subtune - 1: stop everything, start that tune's sound (the PSID init)
 *   SID_LOAD+3  play   once per frame, 50 Hz: a PAL C64's vertical blank (the PSID play; speed flag: VBI)
 * The SID runs at the PAL clock, 985248 Hz (PSID flags: PAL).
 *   SID_LOAD+6  start  A = Loom sound number: start it (music replaces music; an effect takes voices)
 *   SID_LOAD+9  stop   A = Loom sound number, 0 = everything
 *   SID_LOAD+12 status A = Loom sound number: returns A != 0 while it plays
 * GPLv2+. */
#ifndef LOOMRT_SIDPACK_H
#define LOOMRT_SIDPACK_H

#define SID_SOURCE_MAGIC "LOOMSIDS"
#define SID_FORMAT_VERSION 1
#define SID_SFX_REC 16
#define SID_LOAD 0x1000
#define SID_FRAME_HZ 50 /* a PAL C64: the driver plays once per vertical blank */
#define SID_ENTRY_INIT (SID_LOAD + 0)
#define SID_ENTRY_PLAY (SID_LOAD + 3)
#define SID_ENTRY_START (SID_LOAD + 6)
#define SID_ENTRY_STOP (SID_LOAD + 9)
#define SID_ENTRY_STATUS (SID_LOAD + 12)

#endif
