/* loomrt - PC speaker music/sfx player. C port of ScummVM's
 * engines/scumm/players/player_v2base.cpp (sequencer, tables) and the
 * speaker half of player_v2.cpp (8253 square wave + low-pass filter).
 * Original code (C) the ScummVM Team. GPLv2+. */
#include <string.h>

#include "player_v2.h"

#define FREQ_HZ 236
#define SPK_DECAY 0xa000
#define FIXP_SHIFT 16

static const uint8_t note_lengths[] = {
	0,
	0,  0,  2,
	0,  3,  4,
	5,  6,  8,
	9, 12, 16,
	18, 24, 32,
	36, 48, 64,
	72, 96
};

static const uint16_t hull_offsets[] = {
	0, 12, 24, 36, 48, 60,
	72, 88, 104, 120, 136, 256,
	152, 164, 180
};

static const int16_t hulls[] = {
	// hull 0
	3, -1, 0, 0, 0, 0, 0, 0,
	0, -1, 0, 0,
	// hull 1 (staccato)
	3, -1, 0, 32, 0, -1, 0, 0,
	0, -1, 0, 0,
	// hull 2 (legato)
	3, -1, 0, 0, 0, 0, 0, 0,
	0, 0, 0, 0,
	// hull 3 (staccatissimo)
	3, -1, 0, 2, 0, -1, 0, 0,
	0, -1, 0, 0,
	// hull 4
	3, -1, 0, 6, 0, -1, 0, 0,
	0, -1, 0, 0,
	// hull 5
	3, -1, 0, 16, 0, -1, 0, 0,
	0, -1, 0, 0,
	// hull 6
	(int16_t) 60000, -1, -1000, 20, 0, 0, 0, 0,
	(int16_t) 40000, -1, -5000,  5, 0, -1, 0, 0,
	// hull 7
	(int16_t) 50000, -1, 0, 8, 30000, -1, 0, 0,
	28000, -1, -5000,  5, 0, -1, 0, 0,
	// hull 8
	(int16_t) 60000, -1, -2000, 16, 0, 0, 0, 0,
	28000, -1, -6000,  5, 0, -1, 0, 0,
	// hull 9
	(int16_t) 55000, -1,     0,  8, (int16_t) 35000, -1, 0, 0,
	(int16_t) 40000, -1, -2000, 10, 0, -1, 0, 0,
	// hull 10
	(int16_t) 60000, -1,     0,  4, -2000, 8, 0, 0,
	(int16_t) 40000, -1, -6000,  5, 0, -1, 0, 0,
	// hull 12
	0, -1,   150, 340, -150, 340, 0, -1,
	0, -1, 0, 0,
	// hull 13  == 164
	20000, -1,  4000,  7, 1000, 15, 0, 0,
	(int16_t) 35000, -1, -2000, 15, 0, -1, 0, 0,

	// hull 14  == 180
	(int16_t) 35000, -1,   500, 20, 0,  0, 0, 0,
	(int16_t) 45000, -1,  -500, 60, 0, -1, 0, 0,

	// hull misc = 196
	(int16_t) 44000, -1, -4400, 10, 0, -1, 0, 0,
	0, -1, 0, 0,

	(int16_t) 53000, -1, -5300, 10, 0, -1, 0, 0,
	0, -1, 0, 0,

	(int16_t) 63000, -1, -6300, 10, 0, -1, 0, 0,
	0, -1, 0, 0,

	(int16_t) 44000, -1, -1375, 32, 0, -1, 0, 0,
	0, -1, 0, 0,

	(int16_t) 53000, -1, -1656, 32, 0, -1, 0, 0,
	0, -1, 0, 0,

	// hull 11 == 256
	(int16_t) 63000, -1, -1968, 32, 0, -1, 0, 0,
	0, -1, 0, 0,

	(int16_t) 44000, -1, - 733, 60, 0, -1, 0, 0,
	0, -1, 0, 0,

	(int16_t) 53000, -1, - 883, 60, 0, -1, 0, 0,
	0, -1, 0, 0,

	(int16_t) 63000, -1, -1050, 60, 0, -1, 0, 0,
	0, -1, 0, 0,

	(int16_t) 44000, -1, - 488, 90, 0, -1, 0, 0,
	0, -1, 0, 0,

	(int16_t) 53000, -1, - 588, 90, 0, -1, 0, 0,
	0, -1, 0, 0,

	(int16_t) 63000, -1, - 700, 90, 0, -1, 0, 0,
	0, -1, 0, 0
};

static const uint16_t freqmod_lengths[] = {
	0x1000, 0x1000, 0x20, 0x2000, 0x1000
};

static const uint16_t freqmod_offsets[] = {
	0, 0x100, 0x200, 0x302, 0x202
};

static const int8_t freqmod_table[0x502] = {
     0,   3,   6,   9,  12,  15,  18,  21,
    24,  27,  30,  33,  36,  39,  42,  45,
    48,  51,  54,  57,  59,  62,  65,  67,
    70,  73,  75,  78,  80,  82,  85,  87,
    89,  91,  94,  96,  98, 100, 102, 103,
   105, 107, 108, 110, 112, 113, 114, 116,
   117, 118, 119, 120, 121, 122, 123, 123,
   124, 125, 125, 126, 126, 126, 126, 126,
   126, 126, 126, 126, 126, 126, 125, 125,
   124, 123, 123, 122, 121, 120, 119, 118,
   117, 116, 114, 113, 112, 110, 108, 107,
   105, 103, 102, 100,  98,  96,  94,  91,
    89,  87,  85,  82,  80,  78,  75,  73,
    70,  67,  65,  62,  59,  57,  54,  51,
    48,  45,  42,  39,  36,  33,  30,  27,
    24,  21,  18,  15,  12,   9,   6,   3,
     0,  -3,  -6,  -9, -12, -15, -18, -21,
   -24, -27, -30, -33, -36, -39, -42, -45,
   -48, -51, -54, -57, -59, -62, -65, -67,
   -70, -73, -75, -78, -80, -82, -85, -87,
   -89, -91, -94, -96, -98,-100,-102,-103,
  -105,-107,-108,-110,-112,-113,-114,-116,
  -117,-118,-119,-120,-121,-122,-123,-123,
  -124,-125,-125,-126,-126,-126,-126,-126,
  -126,-126,-126,-126,-126,-126,-125,-125,
  -124,-123,-123,-122,-121,-120,-119,-118,
  -117,-116,-114,-113,-112,-110,-108,-107,
  -105,-103,-102,-100, -98, -96, -94, -91,
   -89, -87, -85, -82, -80, -78, -75, -73,
   -70, -67, -65, -62, -59, -57, -54, -51,
   -48, -45, -42, -39, -36, -33, -30, -27,
   -24, -21, -18, -15, -12,  -9,  -6,  -3,

     0,   1,   2,   3,   4,   5,   6,   7,
     8,   9,  10,  11,  12,  13,  14,  15,
    16,  17,  18,  19,  20,  21,  22,  23,
    24,  25,  26,  27,  28,  29,  30,  31,
    32,  33,  34,  35,  36,  37,  38,  39,
    40,  41,  42,  43,  44,  45,  46,  47,
    48,  49,  50,  51,  52,  53,  54,  55,
    56,  57,  58,  59,  60,  61,  62,  63,
    64,  65,  66,  67,  68,  69,  70,  71,
    72,  73,  74,  75,  76,  77,  78,  79,
    80,  81,  82,  83,  84,  85,  86,  87,
    88,  89,  90,  91,  92,  93,  94,  95,
    96,  97,  98,  99, 100, 101, 102, 103,
   104, 105, 106, 107, 108, 109, 110, 111,
   112, 113, 114, 115, 116, 117, 118, 119,
   120, 121, 122, 123, 124, 125, 126, 127,
  -128,-127,-126,-125,-124,-123,-122,-121,
  -120,-119,-118,-117,-116,-115,-114,-113,
  -112,-111,-110,-109,-108,-107,-106,-105,
  -104,-103,-102,-101,-100, -99, -98, -97,
   -96, -95, -94, -93, -92, -91, -90, -89,
   -88, -87, -86, -85, -84, -83, -82, -81,
   -80, -79, -78, -77, -76, -75, -74, -73,
   -72, -71, -70, -69, -68, -67, -66, -65,
   -64, -63, -62, -61, -60, -59, -58, -57,
   -56, -55, -54, -53, -52, -51, -50, -49,
   -48, -47, -46, -45, -44, -43, -42, -41,
   -40, -39, -38, -37, -36, -35, -34, -33,
   -32, -31, -30, -29, -28, -27, -26, -25,
   -24, -23, -22, -21, -20, -19, -18, -17,
   -16, -15, -14, -13, -12, -11, -10,  -9,
    -8,  -7,  -6,  -5,  -4,  -3,  -2,  -1,

  -120, 120,

  -120,-120,-120,-120,-120,-120,-120,-120,
  -120,-120,-120,-120,-120,-120,-120,-120,
  -120,-120,-120,-120,-120,-120,-120,-120,
  -120,-120,-120,-120,-120,-120,-120,-120,
  -120,-120,-120,-120,-120,-120,-120,-120,
  -120,-120,-120,-120,-120,-120,-120,-120,
  -120,-120,-120,-120,-120,-120,-120,-120,
  -120,-120,-120,-120,-120,-120,-120,-120,
  -120,-120,-120,-120,-120,-120,-120,-120,
  -120,-120,-120,-120,-120,-120,-120,-120,
  -120,-120,-120,-120,-120,-120,-120,-120,
  -120,-120,-120,-120,-120,-120,-120,-120,
  -120,-120,-120,-120,-120,-120,-120,-120,
  -120,-120,-120,-120,-120,-120,-120,-120,
  -120,-120,-120,-120,-120,-120,-120,-120,
  -120,-120,-120,-120,-120,-120,-120,-120,
   120, 120, 120, 120, 120, 120, 120, 120,
   120, 120, 120, 120, 120, 120, 120, 120,
   120, 120, 120, 120, 120, 120, 120, 120,
   120, 120, 120, 120, 120, 120, 120, 120,
   120, 120, 120, 120, 120, 120, 120, 120,
   120, 120, 120, 120, 120, 120, 120, 120,
   120, 120, 120, 120, 120, 120, 120, 120,
   120, 120, 120, 120, 120, 120, 120, 120,
   120, 120, 120, 120, 120, 120, 120, 120,
   120, 120, 120, 120, 120, 120, 120, 120,
   120, 120, 120, 120, 120, 120, 120, 120,
   120, 120, 120, 120, 120, 120, 120, 120,
   120, 120, 120, 120, 120, 120, 120, 120,
   120, 120, 120, 120, 120, 120, 120, 120,
   120, 120, 120, 120, 120, 120, 120, 120,
   120, 120, 120, 120, 120, 120, 120, 120,

    41,  35, -66,-124, -31, 108, -42, -82,
    82,-112,  73, -15, -15, -69, -23, -21,
   -77, -90, -37,  60,-121,  12,  62,-103,
    36,  94,  13,  28,   6, -73,  71, -34,
   -77,  18,  77, -56,  67, -69,-117, -90,
    31,   3,  90, 125,   9,  56,  37,  31,
    93, -44, -53,  -4,-106, -11,  69,  59,
    19,  13,-119,  10,  28, -37, -82,  50,
    32,-102,  80, -18,  64, 120,  54,  -3,
    18,  73,  50, -10, -98, 125,  73, -36,
   -83,  79,  20, -14,  68,  64, 102, -48,
   107, -60,  48, -73,  50,  59, -95,  34,
   -10,  34,-111, -99, -31,-117,  31, -38,
   -80, -54,-103,   2, -71, 114, -99,  73,
    44,-128, 126, -59,-103, -43, -23,-128,
   -78, -22, -55, -52,  83, -65, 103, -42,
   -65,  20, -42, 126,  45, -36,-114, 102,
  -125, -17,  87,  73,  97,  -1, 105,-113,
    97, -51, -47,  30, -99,-100,  22, 114,
   114, -26,  29, -16,-124,  79,  74, 119,
     2, -41, -24,  57,  44,  83, -53, -55,
    18,  30,  51, 116, -98,  12, -12, -43,
   -44, -97, -44, -92,  89, 126,  53, -49,
    50,  34, -12, -52, -49, -45,-112,  45,
    72, -45,-113, 117, -26, -39,  29,  42,
   -27, -64,  -9,  43, 120,-127,-121,  68,
    14,  95,  80,   0, -44,  97,-115, -66,
   123,   5,  21,   7,  59,  51,-126,  31,
    24, 112,-110, -38, 100,  84, -50, -79,
  -123,  62, 105,  21,  -8,  70, 106,   4,
  -106, 115,  14, -39,  22,  47, 103, 104,
   -44,  -9,  74,  74, -48,  87, 104, 118,
    -6,  22, -69,  17, -83, -82,  36,-120,
   121,  -2,  82, -37,  37,  67, -27,  60,
   -12,  69, -45, -40,  40, -50,  11, -11,
   -59,  96,  89,  61,-105,  39,-118,  89,
   118,  45, -48, -62, -55, -51, 104, -44,
    73, 106, 121,  37,   8,  97,  64,  20,
   -79,  59, 106, -91,  17,  40, -63,-116,
   -42, -87,  11,-121,-105,-116,  47, -15,
    21,  29,-102,-107, -63,-101, -31, -64,
   126, -23, -88,-102, -89,-122, -62, -75,
    84, -65,-102, -25, -39,  35, -47,  85,
  -112,  56,  40, -47, -39, 108, -95, 102,
    94,  78, -31,  48,-100,  -2, -39, 113,
   -97, -30, -91, -30,  12,-101, -76,  71,
   101,  56,  42,  70,-119, -87,-126, 121,
   122, 118, 120, -62,  99, -79,  38, -33,
   -38,  41, 109,  62,  98, -32,-106,  18,
    52, -65,  57, -90,  63,-119,  94, -15,
   109,  14, -29, 108,  40, -95,  30,  32,
    29, -53, -62,   3,  63,  65,   7,-124,
    15,  20,   5, 101,  27,  40,  97, -55,
   -59, -25,  44,-114,  70,  54,   8, -36,
   -13, -88,-115,  -2, -66, -14, -21, 113,
    -1, -96, -48,  59, 117,   6,-116, 126,
  -121, 120, 115,  77, -48, -66,-126, -66,
   -37, -62,  70,  65,  43,-116,  -6,  48,
   127, 112, -16, -89,  84,-122,  50,-107,
   -86,  91, 104,  19,  11, -26,  -4, -11,
   -54, -66, 125, -97,-119,-118,  65,  27,
    -3, -72,  79, 104, -10, 114, 123,  20,
  -103, -51, -45,  13, -16,  68,  58, -76,
   -90, 102,  83,  51,  11, -53, -95,  16
};

static const uint16_t  spk_freq_table[12] = {
	36484, 34436, 32503, 30679, 28957, 27332,
	25798, 24350, 22983, 21693, 20476, 19326
};


/* channel_data: 25 uint16 fields, also addressed as an array by the
 * "set parameter" and "loop" commands (byte offset / 2). */
enum {
	CH_TIME_LEFT, CH_NEXT_CMD, CH_BASE_FREQ, CH_FREQ_DELTA, CH_FREQ, CH_VOLUME, CH_VOLUME_DELTA, CH_TEMPO,
	CH_INTER_NOTE_PAUSE, CH_TRANSPOSE, CH_NOTE_LENGTH, CH_HULL_CURVE, CH_HULL_OFFSET, CH_HULL_COUNTER,
	CH_FREQMOD_TABLE, CH_FREQMOD_OFFSET, CH_FREQMOD_INCR, CH_FREQMOD_MULTIPLIER, CH_FREQMOD_MODULO,
	CH_UNKNOWN0, CH_UNKNOWN1, CH_UNKNOWN2, CH_UNKNOWN3, CH_MUSIC_TIMER, CH_MUSIC_SCRIPT_NR, CH_COUNT
};
typedef struct { uint16_t a[CH_COUNT]; } Channel;

static struct {
	int headerLen;
	int currentNr, nextNr;
	const uint8_t *currentData, *nextData;
	const uint8_t *retaddr;
	Channel ch[5];
	int musicTimer, musicTimerCtr, ticksPerMusicTimer;
	/* Player_V2 */
	unsigned updateStep, decay;
	int level;
	unsigned volumetable[16];
	int timerCount[4];
	int timerOutput;
	uint32_t nextTick, tickLen;
} P;

static void clear_channel(int i) { memset(&P.ch[i], 0, sizeof(Channel)); }

static void chainSound(int nr, const uint8_t *data) {
	int offset = P.headerLen + 2;
	P.currentNr = nr;
	P.currentData = data;
	for (int i = 0; i < 4; i++) {
		clear_channel(i);
		P.ch[i].a[CH_MUSIC_SCRIPT_NR] = (uint16_t)nr;
		if (data) {
			P.ch[i].a[CH_NEXT_CMD] = (uint16_t)(data[offset + 2 * i] | data[offset + 2 * i + 1] << 8);
			if (P.ch[i].a[CH_NEXT_CMD]) P.ch[i].a[CH_TIME_LEFT] = 1;
		}
	}
	P.musicTimer = 0;
}

static void chainNextSound(void) {
	if (P.nextNr) {
		chainSound(P.nextNr, P.nextData);
		P.nextNr = 0;
		P.nextData = NULL;
	}
}

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static void execute_cmd(Channel *channel) {
	uint16_t value;
	int16_t offset;
	const uint8_t *script_ptr;
	Channel *current_channel = channel, *dest_channel;
	int i;

	if (channel->a[CH_NEXT_CMD] == 0) goto check_stopped;
	script_ptr = &P.currentData[channel->a[CH_NEXT_CMD]];

	for (;;) {
		uint8_t opcode = *script_ptr++;
		if (opcode >= 0xf8) {
			switch (opcode) {
			case 0xf8: /* set hull curve */
				channel->a[CH_HULL_CURVE] = hull_offsets[*script_ptr / 2];
				script_ptr++;
				break;
			case 0xf9: /* set freqmod curve */
				channel->a[CH_FREQMOD_TABLE] = freqmod_offsets[*script_ptr / 4];
				channel->a[CH_FREQMOD_MODULO] = freqmod_lengths[*script_ptr / 4];
				script_ptr++;
				break;
			case 0xfd: /* clear other channel */
				value = (uint16_t)(le16(script_ptr) / (CH_COUNT * 2));
				script_ptr += 2;
				if (value >= 5) value = 4; /* the unused 5th channel absorbs out-of-range clears */
				channel = &P.ch[value];
				/* fall through */
			case 0xfa: /* clear current channel */
				channel->a[CH_NEXT_CMD] = 0;
				channel->a[CH_BASE_FREQ] = 0;
				channel->a[CH_FREQ_DELTA] = 0;
				channel->a[CH_FREQ] = 0;
				channel->a[CH_VOLUME] = 0;
				channel->a[CH_VOLUME_DELTA] = 0;
				channel->a[CH_INTER_NOTE_PAUSE] = 0;
				channel->a[CH_TRANSPOSE] = 0;
				channel->a[CH_HULL_CURVE] = 0;
				channel->a[CH_HULL_OFFSET] = 0;
				channel->a[CH_HULL_COUNTER] = 0;
				channel->a[CH_FREQMOD_TABLE] = 0;
				channel->a[CH_FREQMOD_OFFSET] = 0;
				channel->a[CH_FREQMOD_INCR] = 0;
				channel->a[CH_FREQMOD_MULTIPLIER] = 0;
				channel->a[CH_FREQMOD_MODULO] = 0;
				break;
			case 0xfb: /* return from subroutine */
				script_ptr = P.retaddr;
				break;
			case 0xfc: /* call subroutine */
				offset = (int16_t)le16(script_ptr);
				script_ptr += 2;
				P.retaddr = script_ptr;
				script_ptr = P.currentData + (uint16_t)offset;
				break;
			case 0xfe: /* loop */
				opcode = *script_ptr++;
				offset = (int16_t)le16(script_ptr);
				script_ptr += 2;
				if (opcode / 2 >= CH_COUNT) break; /* out of range in the original too: ignore */
				if (!channel->a[opcode / 2] || --channel->a[opcode / 2]) script_ptr += offset;
				break;
			case 0xff: /* set parameter */
				opcode = *script_ptr++;
				value = le16(script_ptr);
				if (opcode / 2 < CH_COUNT) channel->a[opcode / 2] = value;
				script_ptr += 2;
				if (opcode == 14) P.ticksPerMusicTimer = 125; /* tempo */
				if (opcode == 0) goto end;
				break;
			default:
				break;
			}
		} else {
			for (;;) {
				int16_t note, octave;
				int is_last_note;
				dest_channel = &P.ch[(opcode >> 5) & 3];
				if (!(opcode & 0x80)) {
					int tempo = channel->a[CH_TEMPO];
					if (!tempo) tempo = 1;
					channel->a[CH_TIME_LEFT] = (uint16_t)(tempo * note_lengths[opcode & 0x1f]);
					note = *script_ptr++;
					is_last_note = note & 0x80;
					note &= 0x7f;
					if (note == 0x7f) goto end; /* pause */
				} else {
					channel->a[CH_TIME_LEFT] = (uint16_t)(((opcode & 7) << 8) | *script_ptr++);
					if (opcode & 0x10) goto end; /* pause */
					is_last_note = 0;
					note = (*script_ptr++) & 0x7f;
				}
				dest_channel->a[CH_TIME_LEFT] = channel->a[CH_TIME_LEFT];
				dest_channel->a[CH_NOTE_LENGTH] =
					(uint16_t)(channel->a[CH_TIME_LEFT] - dest_channel->a[CH_INTER_NOTE_PAUSE]);
				note = (int16_t)(note + (int16_t)dest_channel->a[CH_TRANSPOSE]);
				while (note < 0) note += 12;
				octave = note / 12;
				note = note % 12;
				dest_channel->a[CH_HULL_OFFSET] = 0;
				dest_channel->a[CH_HULL_COUNTER] = 1;
				uint16_t myfreq = (uint16_t)(spk_freq_table[note] >> octave);
				dest_channel->a[CH_FREQ] = dest_channel->a[CH_BASE_FREQ] = myfreq;
				if (is_last_note) goto end;
				opcode = *script_ptr++;
			}
		}
	}

end:
	channel = current_channel;
	if (channel->a[CH_TIME_LEFT]) {
		channel->a[CH_NEXT_CMD] = (uint16_t)(script_ptr - P.currentData);
		return;
	}
	channel->a[CH_NEXT_CMD] = 0;

check_stopped:
	for (i = 0; i < 4; i++)
		if (P.ch[i].a[CH_TIME_LEFT]) return;
	P.currentNr = 0;
	P.currentData = NULL;
	chainNextSound();
}

static void next_freqs(Channel *c) {
	c->a[CH_VOLUME] = (uint16_t)(c->a[CH_VOLUME] + c->a[CH_VOLUME_DELTA]);
	c->a[CH_BASE_FREQ] = (uint16_t)(c->a[CH_BASE_FREQ] + c->a[CH_FREQ_DELTA]);
	if (c->a[CH_FREQMOD_MODULO] > 0)
		c->a[CH_FREQMOD_OFFSET] = (uint16_t)((c->a[CH_FREQMOD_OFFSET] + c->a[CH_FREQMOD_INCR]) % c->a[CH_FREQMOD_MODULO]);
	else
		c->a[CH_FREQMOD_OFFSET] = 0;
	c->a[CH_FREQ] = (uint16_t)((int)freqmod_table[c->a[CH_FREQMOD_TABLE] + (c->a[CH_FREQMOD_OFFSET] >> 4)] *
	                           (int)c->a[CH_FREQMOD_MULTIPLIER] / 256 + c->a[CH_BASE_FREQ]);
	if (c->a[CH_NOTE_LENGTH] && !--c->a[CH_NOTE_LENGTH]) {
		c->a[CH_HULL_OFFSET] = 16;
		c->a[CH_HULL_COUNTER] = 1;
	}
	if (!--c->a[CH_TIME_LEFT]) execute_cmd(c);
	if (c->a[CH_HULL_COUNTER] && !--c->a[CH_HULL_COUNTER]) {
		for (;;) {
			const int16_t *hull_ptr = hulls + c->a[CH_HULL_CURVE] + c->a[CH_HULL_OFFSET] / 2;
			if (hull_ptr[1] == -1) {
				c->a[CH_VOLUME] = (uint16_t)hull_ptr[0];
				if (hull_ptr[0] == 0) c->a[CH_VOLUME_DELTA] = 0;
				c->a[CH_HULL_OFFSET] = (uint16_t)(c->a[CH_HULL_OFFSET] + 4);
			} else {
				c->a[CH_VOLUME_DELTA] = (uint16_t)hull_ptr[0];
				c->a[CH_HULL_COUNTER] = (uint16_t)hull_ptr[1];
				c->a[CH_HULL_OFFSET] = (uint16_t)(c->a[CH_HULL_OFFSET] + 4);
				break;
			}
		}
	}
}

static void nextTick(void) {
	for (int i = 0; i < 4; i++) {
		if (!P.ch[i].a[CH_TIME_LEFT]) continue;
		next_freqs(&P.ch[i]);
	}
	if (P.musicTimerCtr++ >= P.ticksPerMusicTimer) {
		P.musicTimerCtr = 0;
		P.musicTimer++;
	}
}

/* ---- Player_V2 (speaker) ---- */

static void setMusicVolume(int vol) {
	if (vol > 255) vol = 255;
	double out = vol * 128.0 / 3.0;
	for (int i = 0; i < 15; i++) {
		P.volumetable[i] = out > 0xffff ? 0xffff : (unsigned)(int)out;
		out /= 1.258925412; /* 2 dB per step */
	}
	P.volumetable[15] = 0;
}

void pv2_init(int sampleRate, int oldBundle) {
	memset(&P, 0, sizeof(P));
	P.headerLen = oldBundle ? 4 : 6;
	for (int i = 0; i < 4; i++) clear_channel(i);
	P.ticksPerMusicTimer = 65535;
	P.tickLen = (uint32_t)(((uint32_t)sampleRate << FIXP_SHIFT) / FREQ_HZ);
	P.decay = SPK_DECAY;
	P.updateStep = (unsigned)(((uint32_t)sampleRate << FIXP_SHIFT) / (1193000 * 2));
	for (int i = 0; (sampleRate << i) < 30000; i++) P.decay = P.decay * P.decay / 65536;
	setMusicVolume(255);
}

void pv2_stop_all(void) {
	for (int i = 0; i < 4; i++) clear_channel(i);
	P.nextNr = P.currentNr = 0;
	P.nextData = P.currentData = NULL;
}

void pv2_stop(int nr) {
	if (P.nextNr == nr) {
		P.nextNr = 0;
		P.nextData = NULL;
	}
	if (P.currentNr == nr) {
		for (int i = 0; i < 4; i++) clear_channel(i);
		P.currentNr = 0;
		P.currentData = NULL;
		chainNextSound();
	}
}

void pv2_start(int nr, const uint8_t *data) {
	int cprio = P.currentData ? P.currentData[P.headerLen] : 0;
	int prio = data[P.headerLen];
	int nprio = P.nextData ? P.nextData[P.headerLen] : 0;
	int restartable = data[P.headerLen + 1];

	if (!P.currentNr || cprio <= prio) {
		int tnr = P.currentNr, tprio = cprio;
		const uint8_t *tdata = P.currentData;
		chainSound(nr, data);
		nr = tnr;
		prio = tprio;
		data = tdata;
		restartable = data ? data[P.headerLen + 1] : 0;
	}
	if (!P.currentNr) {
		nr = 0;
		P.nextNr = 0;
		P.nextData = NULL;
	}
	if (nr != P.currentNr && restartable && (!P.nextNr || nprio <= prio)) {
		P.nextNr = nr;
		P.nextData = data;
	}
}

int pv2_status(int nr) { return P.currentNr == nr || P.nextNr == nr; }
int pv2_music_timer(void) { return P.musicTimer; }

static void lowPassFilter(int16_t *s, unsigned len) {
	for (unsigned i = 0; i < len; i++) {
		P.level = (int)(P.level * P.decay + s[i] * (0x10000 - P.decay)) >> 16;
		s[i] = (int16_t)P.level;
	}
}

static void squareGenerator(int channel, int freq, int vol, int16_t *sample, unsigned len) {
	int32_t period = (int32_t)(P.updateStep * (unsigned)freq);
	if (period == 0) period = (int32_t)P.updateStep;
	for (unsigned i = 0; i < len; i++) {
		uint32_t duration = 0;
		if (P.timerOutput & (1 << channel)) duration += (uint32_t)P.timerCount[channel];
		P.timerCount[channel] -= (1 << FIXP_SHIFT);
		while (P.timerCount[channel] <= 0) {
			P.timerOutput ^= (1 << channel);
			if (P.timerOutput & (1 << channel)) duration += (uint32_t)period;
			P.timerCount[channel] += period;
		}
		if (P.timerOutput & (1 << channel)) duration -= (uint32_t)P.timerCount[channel];
		int32_t nsample = sample[i] +
		                  (((int32_t)(duration - (1 << (FIXP_SHIFT - 1))) * (int32_t)P.volumetable[vol]) >> FIXP_SHIFT);
		if (nsample > 0x7fff) nsample = 0x7fff;
		if (nsample < -0x8000) nsample = -0x8000;
		sample[i] = (int16_t)nsample;
	}
}

static void generateSpkSamples(int16_t *data, unsigned len) {
	int win = -1;
	for (int i = 0; i < 4; i++)
		if (win == -1 && P.ch[i].a[CH_VOLUME] && P.ch[i].a[CH_TIME_LEFT]) win = i;
	memset(data, 0, sizeof(int16_t) * len);
	if (win != -1)
		squareGenerator(0, P.ch[win].a[CH_FREQ], 0, data, len);
	else if (P.level == 0)
		return; /* silence */
	lowPassFilter(data, len);
}

/* Player_V2::readBuffer, mono: the stream is stereo with equal channels. */
void pv2_render(int16_t *data, int numSamples) {
	unsigned len = (unsigned)numSamples, step;
	if (!len) return;
	do {
		if (!(P.nextTick >> FIXP_SHIFT)) {
			P.nextTick += P.tickLen;
			nextTick();
		}
		step = len;
		if (step > (P.nextTick >> FIXP_SHIFT)) step = P.nextTick >> FIXP_SHIFT;
		generateSpkSamples(data, step);
		data += step;
		P.nextTick -= step << FIXP_SHIFT;
	} while (len -= step);
}
