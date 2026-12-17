/* loomrt - AdLib player. Port of ScummVM's engines/scumm/players/player_ad.cpp
 * (Player_AD, the original AD driver as used by Loom and Indy3 DOS), driving an
 * emulated OPL2: Nuked-OPL3 (src/opl) behind a port of audio/chip.cpp's
 * EmulatedChip::readBuffer, which runs the 472 Hz player callback between
 * blocks of samples. Volumes are fixed at the maximum (ScummVM with
 * music_volume = sfx_volume = 255); resource locking is not needed here.
 *
 * Copyright (C) ScummVM Team (original Player_AD and EmulatedChip code).
 * GPLv2+. */
#include <stdlib.h>
#include <string.h>

#include "engine.h"
#include "opl/opl3.h"
#include "player_ad.h"

#define AD_CALLBACK_FREQUENCY 472
#define FIXP_SHIFT 16
#define MAX_VOLUME 255 /* Audio::Mixer::kMaxChannelVolume */

enum { kNoteStatePreInit = -1, kNoteStateAttack, kNoteStateDecay, kNoteStateSustain, kNoteStateRelease, kNoteStateOff };
enum { kChannelStateOff, kChannelStateParse, kChannelStatePlay };

typedef struct {
	int state, playTime, sustainTimer, instrumentValue, bias, preIncrease, adjust;
	struct { int stepIncrease, step, stepCounter, timer; } envelope;
} Note;

typedef struct {
	int state;
	const uint8_t *currentOffset, *startOffset;
	uint8_t instrumentData[7];
	Note notes[2];
	int hardwareChannel;
} Channel;

typedef struct SfxSlot {
	int resource, priority;
	Channel channels[3];
} SfxSlot;

static struct {
	opl3_chip chip;
	int rate, nextTick, samplesPerTick;

	int musicVolume, sfxVolume;
	int musicResource;
	int32_t engineMusicTimer;

	struct { int allocated, priority; SfxSlot *sfxOwner; } hw[9];
	int numHWChannels;
	uint8_t regs[256]; /* _registerBackUpTable */

	const uint8_t *musicData;
	unsigned timerLimit, musicTicks;
	uint32_t musicTimer, internalMusicTimer;
	int loopFlag;
	unsigned musicLoopStart;
	unsigned instrumentOffset[16];
	struct { unsigned lastEvent, frequency, b0Reg; } voice[9];
	int isSeeking;
	unsigned mdvdrState;
	uint32_t curOffset, nextEventTimer;

	SfxSlot sfx[3];
	int sfxTimer;
	uint8_t rndSeed;
} A;

static const int kOperatorOffsetToChannel[22] = { 0, 1, 2, 0, 1, 2, -1, -1, 3, 4, 5, 3, 4, 5, -1, -1, 6, 7, 8, 6, 7, 8 };
static const int kOperatorOffsetTable[18] = { 0, 3, 1, 4, 2, 5, 8, 11, 9, 12, 10, 13, 16, 19, 17, 20, 18, 21 };
static const unsigned kNoteFrequencies[12] = { 0x200, 0x21E, 0x23F, 0x261, 0x285, 0x2AB, 0x2D4, 0x300, 0x32E, 0x35E, 0x390, 0x3C7 };
static const unsigned kMdvdrTable[6] = { 0x00, 0x10, 0x08, 0x04, 0x02, 0x01 };
static const unsigned kRhythmOperatorTable[6] = { 0x00, 0x00, 0x14, 0x12, 0x15, 0x11 };
static const unsigned kRhythmChannelTable[6] = { 0x00, 0x00, 0x07, 0x08, 0x08, 0x07 };
static const unsigned kNoteBiasTable[7] = { 0x00, 0x00, 0x3F, 0x00, 0x3F, 0x00, 0x00 };
static const unsigned kNumStepsTable[16] = { 1, 4, 6, 8, 10, 14, 18, 24, 36, 64, 100, 160, 240, 340, 600, 1200 };
static const unsigned kNoteAdjustScaleTable[7] = { 255, 7, 63, 15, 63, 15, 63 };
static const unsigned kNoteAdjustTable[16] = { 0, 4369, 8738, 13107, 17476, 21845, 26214, 30583,
                                               34952, 39321, 43690, 48059, 52428, 56797, 61166, 65535 };
static const int kUseOperatorTable[7] = { 0, 0, 1, 1, 1, 1, 0 };
static const unsigned kChannelOffsetTable[11] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 8, 7 };
static const unsigned kChannelOperatorOffsetTable[7] = { 0, 0, 1, 1, 0, 0, 0 };
static const unsigned kBaseRegisterTable[7] = { 0xA0, 0xC0, 0x40, 0x20, 0x40, 0x20, 0x00 };
static const unsigned kRegisterMaskTable[7] = { 0xFF, 0x0E, 0x3F, 0x0F, 0x3F, 0x0F, 0x00 };
static const unsigned kRegisterShiftTable[7] = { 0, 1, 0, 0, 0, 0, 0 };

static void stopSfx(SfxSlot *sfx);

/* --- registers --- */

static uint8_t readReg(int r) { return (r >= 0 && r < 256) ? A.regs[r] : 0; }

static void writeReg(int r, int v) {
	if (r >= 0 && r < 256) A.regs[r] = (uint8_t)v;

	/* volume scaling by sound type */
	if (r >= 0x40 && r <= 0x55) {
		const int operatorOffset = r - 0x40;
		const int channel = kOperatorOffsetToChannel[operatorOffset];
		if (channel != -1) {
			const int twoOPOutput = (readReg(0xC0 + channel) & 0x01) != 0;
			int scale = MAX_VOLUME;
			if (twoOPOutput || operatorOffset == kOperatorOffsetTable[channel * 2 + 1])
				scale = A.hw[channel].sfxOwner ? A.sfxVolume : A.musicVolume;
			int vol = 0x3F - (v & 0x3F);
			vol = vol * scale / MAX_VOLUME;
			v &= 0xC0;
			v |= (0x3F - vol);
		}
	}

	/* no key on when muted, or for music while seeking */
	if (r >= 0xB0 && r <= 0xB8) {
		const int channel = r - 0xB0;
		int mute;
		if (A.hw[channel].sfxOwner) mute = !A.sfxVolume;
		else mute = !A.musicVolume ? 1 : A.isSeeking;
		if (mute) v &= ~0x20;
	}

	OPL3_WriteRegBuffered(&A.chip, (uint16_t)r, (uint8_t)v);
}

static void setupOperator(unsigned opr, const uint8_t **instr) {
	writeReg(0x20 + opr, *(*instr)++);
	writeReg(0x40 + opr, *(*instr)++);
	writeReg(0x60 + opr, *(*instr)++);
	writeReg(0x80 + opr, *(*instr)++);
	writeReg(0xE0 + opr, *(*instr)++);
}

static void setupChannel(unsigned channel, const uint8_t *instr) {
	instr += 2;
	writeReg(0xC0 + channel, *instr++);
	setupOperator(kOperatorOffsetTable[channel * 2 + 0], &instr);
	setupOperator(kOperatorOffsetTable[channel * 2 + 1], &instr);
}

static void setupVolume(void) {
	A.musicVolume = A.sfxVolume = MAX_VOLUME;
	for (int i = 0; i < 18; ++i) {
		const int reg = 0x40 + kOperatorOffsetTable[i];
		writeReg(reg, readReg(reg));
	}
	for (int i = 0; i < 9; ++i) {
		const int reg = 0xB0 + i;
		writeReg(reg, readReg(reg));
	}
}

/* --- hardware channels --- */

static int allocateHWChannel(int priority, SfxSlot *owner) {
	int channel = -1, minPrio = priority;
	for (int i = 0; i < A.numHWChannels; ++i) {
		if (!A.hw[i].allocated) {
			channel = i;
			break;
		}
		if (A.hw[i].priority <= minPrio && A.hw[i].sfxOwner != owner) {
			minPrio = A.hw[i].priority;
			channel = i;
		}
	}
	if (channel != -1) {
		if (A.hw[channel].allocated && A.hw[channel].sfxOwner) stopSfx(A.hw[channel].sfxOwner);
		A.hw[channel].allocated = 1;
		A.hw[channel].priority = priority;
		A.hw[channel].sfxOwner = owner;
	}
	return channel;
}

static void freeHWChannel(int channel) {
	A.hw[channel].allocated = 0;
	A.hw[channel].sfxOwner = NULL;
}

static void limitHWChannels(int newCount) {
	for (int i = newCount; i < 9; ++i)
		if (A.hw[i].allocated) freeHWChannel(i);
	A.numHWChannels = newCount;
}

/* --- music --- */

static void freeVoiceChannel(unsigned channel) {
	freeHWChannel((int)channel);
	A.voice[channel].lastEvent = 0;
	A.voice[channel].b0Reg = 0;
	A.voice[channel].frequency = 0;
}

static void noteOff(unsigned channel) {
	writeReg(0xB0 + channel, A.voice[channel].b0Reg & 0xDF);
	freeVoiceChannel(channel);
}

static void setupFrequency(unsigned channel, int8_t frequency) {
	frequency = (int8_t)(frequency - 31);
	if (frequency < 0) frequency = 0;
	unsigned octave = 0;
	while (frequency >= 12) {
		frequency = (int8_t)(frequency - 12);
		++octave;
	}
	const unsigned noteFrequency = kNoteFrequencies[frequency];
	octave <<= 2;
	octave |= noteFrequency >> 8;
	octave |= 0x20;
	writeReg(0xA0 + channel, noteFrequency & 0xFF);
	A.voice[channel].b0Reg = octave;
	writeReg(0xB0 + channel, octave);
}

static void setupRhythm(unsigned rhythmInstr, unsigned instrOffset) {
	if (rhythmInstr == 1) {
		setupChannel(6, A.musicData + instrOffset);
		writeReg(0xA6, A.musicData[instrOffset++]);
		writeReg(0xB6, A.musicData[instrOffset] & 0xDF);
		A.mdvdrState |= 0x10;
		writeReg(0xBD, A.mdvdrState);
	} else if (rhythmInstr < 6) {
		const uint8_t *secondOperatorOffset = A.musicData + instrOffset + 8;
		setupOperator(kRhythmOperatorTable[rhythmInstr], &secondOperatorOffset);
		writeReg(0xA0 + kRhythmChannelTable[rhythmInstr], A.musicData[instrOffset++]);
		writeReg(0xB0 + kRhythmChannelTable[rhythmInstr], A.musicData[instrOffset++] & 0xDF);
		writeReg(0xC0 + kRhythmChannelTable[rhythmInstr], A.musicData[instrOffset]);
		A.mdvdrState |= kMdvdrTable[rhythmInstr];
		writeReg(0xBD, A.mdvdrState);
	}
}

static void startMusic(void) {
	memset(A.instrumentOffset, 0, sizeof(A.instrumentOffset));
	int hasRhythmData = 0;
	const unsigned instruments = A.musicData[10];
	for (unsigned i = 0; i < instruments; ++i) {
		const int instrIndex = A.musicData[11 + i] - 1;
		if (0 <= instrIndex && instrIndex < 16) {
			A.instrumentOffset[instrIndex] = i * 16 + 16 + 3;
			hasRhythmData |= (A.musicData[A.instrumentOffset[instrIndex] + 13] != 0);
		}
	}
	if (hasRhythmData) {
		A.mdvdrState = 0x20;
		limitHWChannels(6);
	} else {
		A.mdvdrState = 0;
		limitHWChannels(9);
	}

	A.curOffset = 0x93;
	A.nextEventTimer = 40;
	A.engineMusicTimer = 0;
	A.internalMusicTimer = 0;
	A.musicTimer = 0;

	writeReg(0xBD, A.mdvdrState);

	/* Loom */
	A.timerLimit = 473;
	A.musicTicks = A.musicData[3] * 2;
	A.loopFlag = (A.musicData[4] == 0);
	A.musicLoopStart = A.curOffset + (A.musicData[5] | A.musicData[6] << 8);
}

static void stopMusic(void) {
	if (A.musicResource == -1) return;
	A.musicResource = -1;
	A.curOffset = 0;
	for (unsigned i = 0; i < 9; ++i)
		if (A.voice[i].lastEvent) noteOff(i);
	writeReg(0xBD, 0x00);
	limitHWChannels(9);
}

static unsigned parseVLQ(void) {
	unsigned vlq = A.musicData[A.curOffset++];
	if (vlq & 0x80) {
		vlq -= 0x80;
		vlq <<= 7;
		vlq |= A.musicData[A.curOffset++];
	}
	return vlq;
}

/* 1 at the end of the track */
static int parseCommand(void) {
	unsigned command = A.musicData[A.curOffset++];
	if (command == 0xFF) {
		command = A.musicData[A.curOffset++];
		if (command == 47) { /* end of track */
			if (A.loopFlag) {
				A.curOffset = A.musicLoopStart;
				A.nextEventTimer = 0;
			} else {
				stopMusic();
			}
			return 1;
		} else if (command == 88) {
			A.curOffset += 5;
		} else if (command == 81) { /* tempo (Loom only) */
			const unsigned timing = A.musicData[A.curOffset + 2] | (A.musicData[A.curOffset + 1] << 8);
			A.musicTicks = 0x73000 / timing;
			command = A.musicData[A.curOffset++];
			A.curOffset += command;
		} else {
			command = A.musicData[A.curOffset++];
			A.curOffset += command;
		}
	} else {
		if (command >= 0x90) { /* note on */
			command -= 0x90;
			const unsigned instrOffset = A.instrumentOffset[command];
			if (instrOffset) {
				if (A.musicData[instrOffset + 13] != 0) {
					setupRhythm(A.musicData[instrOffset + 13], instrOffset);
				} else {
					const int channel = allocateHWChannel(256, NULL);
					if (channel != -1) {
						setupChannel(channel, A.musicData + instrOffset);
						A.voice[channel].lastEvent = command + 0x90;
						A.voice[channel].frequency = A.musicData[A.curOffset];
						setupFrequency(channel, (int8_t)A.musicData[A.curOffset]);
					}
				}
			}
		} else { /* note off */
			const unsigned note = A.musicData[A.curOffset];
			command += 0x10;
			unsigned channel = 0xFF;
			for (unsigned i = 0; i < 9; ++i) {
				if (A.voice[i].frequency == note && A.voice[i].lastEvent == command) {
					channel = i;
					break;
				}
			}
			if (channel != 0xFF) {
				noteOff(channel);
			} else {
				command -= 0x90;
				const unsigned instrOffset = A.instrumentOffset[command];
				if (instrOffset && A.musicData[instrOffset + 13] != 0) {
					const unsigned rhythmInstr = A.musicData[instrOffset + 13];
					if (rhythmInstr < 6) {
						A.mdvdrState &= kMdvdrTable[rhythmInstr] ^ 0xFF;
						writeReg(0xBD, A.mdvdrState);
					}
				}
			}
		}
		A.curOffset += 2;
	}
	return 0;
}

static void updateMusic(void) {
	A.musicTimer += A.musicTicks;
	if (A.musicTimer < A.timerLimit) return;
	A.musicTimer -= A.timerLimit;

	++A.internalMusicTimer;
	if (A.internalMusicTimer > 120) {
		A.internalMusicTimer = 0;
		++A.engineMusicTimer;
	}

	--A.nextEventTimer;
	if (A.nextEventTimer) return;

	for (;;) {
		if (parseCommand()) {
			if (A.musicResource == -1) return;
			continue;
		}
		if (A.musicData[A.curOffset] != 0) break;
		++A.curOffset;
	}

	A.nextEventTimer = parseVLQ();
	A.nextEventTimer >>= 2; /* Loom */
	if (!A.nextEventTimer) A.nextEventTimer = 1;
}

/* --- sound effects --- */

static uint8_t getRnd(void) {
	if (A.rndSeed & 1) {
		A.rndSeed >>= 1;
		A.rndSeed ^= 0xB8;
	} else {
		A.rndSeed >>= 1;
	}
	return A.rndSeed;
}

static SfxSlot *allocateSfxSlot(int priority) {
	SfxSlot *sfx = NULL;
	int minPrio = priority;
	for (int i = 0; i < 3; ++i) {
		if (A.sfx[i].resource == -1) return &A.sfx[i];
		if (A.sfx[i].priority <= minPrio) {
			minPrio = A.sfx[i].priority;
			sfx = &A.sfx[i];
		}
	}
	if (sfx) stopSfx(sfx);
	return sfx;
}

static void clearChannel(const Channel *channel) {
	writeReg(0xA0 + channel->hardwareChannel, 0x00);
	writeReg(0xB0 + channel->hardwareChannel, 0x00);
}

/* 0: no hardware channel available */
static int startSfx(SfxSlot *sfx, const uint8_t *resource) {
	writeReg(0xBD, 0x00);
	sfx->channels[0].state = sfx->channels[1].state = sfx->channels[2].state = kChannelStateOff;

	sfx->channels[0].hardwareChannel = allocateHWChannel(sfx->priority, sfx);
	if (sfx->channels[0].hardwareChannel == -1) return 0;
	sfx->channels[0].currentOffset = sfx->channels[0].startOffset = resource + 2;
	sfx->channels[0].state = kChannelStateParse;

	int curChannel = 1;
	const uint8_t *pos = resource + 2;
	uint8_t command;
	while ((command = *pos) != 0xFF) {
		switch (command) {
		case 1: pos += 15; break;   /* instrument definition */
		case 2: pos += 11; break;   /* note definition */
		case 0x80: pos += 1; break; /* loop */
		default:                    /* start of a channel */
			pos += 1;
			if (curChannel >= 3) {
				vm_fatal("AD SFX resource %d uses more than 3 channels", sfx->resource);
				return 0;
			}
			sfx->channels[curChannel].hardwareChannel = allocateHWChannel(sfx->priority, sfx);
			if (sfx->channels[curChannel].hardwareChannel == -1) return 0;
			sfx->channels[curChannel].currentOffset = pos;
			sfx->channels[curChannel].startOffset = pos;
			sfx->channels[curChannel].state = kChannelStateParse;
			++curChannel;
			break;
		}
	}
	return 1;
}

static void stopSfx(SfxSlot *sfx) {
	if (sfx->resource == -1) return;
	for (int i = 0; i < 3; ++i) {
		if (sfx->channels[i].state) {
			clearChannel(&sfx->channels[i]);
			sfx->channels[i].state = kChannelStateOff;
		}
		if (sfx->channels[i].hardwareChannel != -1) {
			freeHWChannel(sfx->channels[i].hardwareChannel);
			sfx->channels[i].hardwareChannel = -1;
		}
	}
	sfx->resource = -1;
}

static void noteOffOn(int channel) {
	const uint8_t regValue = readReg(0xB0 | channel);
	writeReg(0xB0 | channel, regValue & 0xDF);
	writeReg(0xB0 | channel, regValue | 0x20);
}

static void writeRegisterSpecial(int channel, uint8_t value, int offset) {
	if (offset == 6) return;
	uint8_t regNum;
	if (kUseOperatorTable[offset]) regNum = (uint8_t)kOperatorOffsetTable[kChannelOperatorOffsetTable[offset] + channel * 2];
	else regNum = (uint8_t)kChannelOffsetTable[channel];
	regNum = (uint8_t)(regNum + kBaseRegisterTable[offset]);
	uint8_t regValue = readReg(regNum) & (uint8_t)~kRegisterMaskTable[offset];
	regValue = (uint8_t)(regValue | (value << kRegisterShiftTable[offset]));
	writeReg(regNum, regValue);
}

static uint8_t readRegisterSpecial(int channel, uint8_t defaultValue, int offset) {
	if (offset == 6) return 0;
	uint8_t regNum;
	if (kUseOperatorTable[offset]) regNum = (uint8_t)kOperatorOffsetTable[kChannelOperatorOffsetTable[offset] + channel * 2];
	else regNum = (uint8_t)kChannelOffsetTable[channel];
	regNum = (uint8_t)(regNum + kBaseRegisterTable[offset]);
	uint8_t regValue = defaultValue ? defaultValue : readReg(regNum);
	regValue &= kRegisterMaskTable[offset];
	regValue >>= kRegisterShiftTable[offset];
	return regValue;
}

static void setupNoteEnvelopeState(Note *note, int steps, int adjust) {
	note->preIncrease = 0;
	if (abs(adjust) > steps) {
		note->preIncrease = 1;
		note->adjust = adjust / steps;
		note->envelope.stepIncrease = abs(adjust % steps);
	} else {
		note->adjust = adjust;
		note->envelope.stepIncrease = abs(adjust);
	}
	note->envelope.step = steps;
	note->envelope.stepCounter = 0;
	note->envelope.timer = steps;
}

static int processNoteEnvelope(Note *note) {
	if (note->preIncrease) note->instrumentValue += note->adjust;
	note->envelope.stepCounter += note->envelope.stepIncrease;
	if (note->envelope.stepCounter >= note->envelope.step) {
		note->envelope.stepCounter -= note->envelope.step;
		if (note->adjust < 0) --note->instrumentValue;
		else ++note->instrumentValue;
	}
	return --note->envelope.timer ? 0 : 1;
}

/* 1 when the note is over */
static int processNote(Note *note, const Channel *channel, const uint8_t *offset) {
	if (++note->state == kNoteStateOff) return 1;

	const int instrumentDataOffset = *offset & 0x07;
	note->bias = (int)kNoteBiasTable[instrumentDataOffset];

	uint8_t instrumentDataValue = 0;
	if (note->state == kNoteStateAttack) instrumentDataValue = channel->instrumentData[instrumentDataOffset];

	uint8_t noteInstrumentValue = readRegisterSpecial(channel->hardwareChannel, instrumentDataValue, instrumentDataOffset);
	if (note->bias) noteInstrumentValue = (uint8_t)(note->bias - noteInstrumentValue);
	note->instrumentValue = noteInstrumentValue;

	if (note->state == kNoteStateSustain) {
		note->sustainTimer = (int)kNumStepsTable[*(offset + 3) >> 4];
		if (*offset & 0x40) note->sustainTimer = (((getRnd() << 8) * note->sustainTimer) >> 16) + 1;
	} else {
		int timer1, timer2;
		if (note->state == kNoteStateRelease) {
			timer1 = *(offset + 3) & 0x0F;
			timer2 = 0;
		} else {
			timer1 = *(offset + note->state + 1) >> 4;
			timer2 = *(offset + note->state + 1) & 0x0F;
		}
		const int adjustValue = (int)((kNoteAdjustTable[timer2] * kNoteAdjustScaleTable[instrumentDataOffset]) >> 16) - noteInstrumentValue;
		setupNoteEnvelopeState(note, (int)kNumStepsTable[timer1], adjustValue);
	}
	return 0;
}

static void parseNote(Note *note, const Channel *channel, const uint8_t *offset) {
	if (*offset & 0x80) {
		note->state = kNoteStatePreInit;
		processNote(note, channel, offset);
		note->playTime = 0;
		if (*offset & 0x20) {
			note->playTime = (*(offset + 4) >> 4) * 118;
			note->playTime += (*(offset + 4) & 0x0F) * 8;
		}
	}
}

static void parseSlot(Channel *channel) {
	for (;;) {
		const uint8_t *cur = channel->currentOffset;
		switch (*cur) {
		case 1: /* instrument definition */
			++cur;
			channel->instrumentData[0] = cur[0];
			channel->instrumentData[1] = cur[2];
			channel->instrumentData[2] = cur[9];
			channel->instrumentData[3] = cur[8];
			channel->instrumentData[4] = cur[4];
			channel->instrumentData[5] = cur[3];
			channel->instrumentData[6] = 0;
			setupChannel(channel->hardwareChannel, cur);
			writeReg(0xA0 + channel->hardwareChannel, cur[0]);
			writeReg(0xB0 + channel->hardwareChannel, cur[1] & 0xDF);
			channel->currentOffset += 15;
			break;
		case 2: /* note definition */
			++cur;
			channel->state = kChannelStatePlay;
			noteOffOn(channel->hardwareChannel);
			parseNote(&channel->notes[0], channel, cur + 0);
			parseNote(&channel->notes[1], channel, cur + 5);
			return;
		case 0x80: /* loop */
			channel->currentOffset = channel->startOffset;
			break;
		default: /* the start of another channel: this one is done */
			clearChannel(channel);
			channel->state = kChannelStateOff;
			return;
		}
	}
}

static void updateSlot(Channel *channel) {
	const uint8_t *cur = channel->currentOffset + 1;
	for (int num = 0; num <= 1; ++num, cur += 5) {
		if (!(*cur & 0x80)) continue;
		Note *const note = &channel->notes[num];
		int updateNote = 0;

		if (note->state == kNoteStateSustain) {
			if (!--note->sustainTimer) updateNote = 1;
		} else {
			updateNote = processNoteEnvelope(note);
			if (note->bias) writeRegisterSpecial(channel->hardwareChannel, (uint8_t)(note->bias - note->instrumentValue), *cur & 0x07);
			else writeRegisterSpecial(channel->hardwareChannel, (uint8_t)note->instrumentValue, *cur & 0x07);
		}

		if (updateNote) {
			if (processNote(note, channel, cur)) {
				if (!(*cur & 0x08)) {
					channel->currentOffset += 11;
					channel->state = kChannelStateParse;
					continue;
				} else if (*cur & 0x10) {
					noteOffOn(channel->hardwareChannel);
				}
				note->state = kNoteStatePreInit;
				processNote(note, channel, cur);
			}
		}

		if ((*cur & 0x20) && !--note->playTime) {
			channel->currentOffset += 11;
			channel->state = kChannelStateParse;
		}
	}
}

static void updateChannel(Channel *channel) {
	if (channel->state == kChannelStateParse) parseSlot(channel);
	else updateSlot(channel);
}

static void updateSfx(void) {
	if (--A.sfxTimer) return;
	A.sfxTimer = 4;
	for (int i = 0; i < 3; ++i) {
		if (A.sfx[i].resource == -1) continue;
		int hasActiveChannel = 0;
		for (int j = 0; j < 3; ++j) {
			if (A.sfx[i].channels[j].state) {
				hasActiveChannel = 1;
				updateChannel(&A.sfx[i].channels[j]);
			}
		}
		if (!hasActiveChannel) stopSfx(&A.sfx[i]);
	}
}

static void onTimer(void) {
	if (A.curOffset) updateMusic();
	updateSfx();
}

/* --- public interface --- */

void pad_init(int sampleRate) {
	memset(&A, 0, sizeof(A));
	A.rate = sampleRate;
	OPL3_Reset(&A.chip, (uint32_t)sampleRate);

	writeReg(0x01, 0x00);
	writeReg(0xBD, 0x00);
	writeReg(0x08, 0x00);
	writeReg(0x01, 0x20);

	A.engineMusicTimer = 0;
	A.musicResource = -1;
	A.curOffset = 0;
	A.sfxTimer = 4;
	A.rndSeed = 1;
	for (int i = 0; i < 3; ++i) {
		A.sfx[i].resource = -1;
		for (int j = 0; j < 3; ++j) A.sfx[i].channels[j].hardwareChannel = -1;
	}
	A.numHWChannels = 9;
	A.musicVolume = A.sfxVolume = MAX_VOLUME;
	A.isSeeking = 0;

	/* EmulatedChip::setCallbackFrequency */
	const int d = sampleRate / AD_CALLBACK_FREQUENCY, r = sampleRate % AD_CALLBACK_FREQUENCY;
	A.samplesPerTick = (d << FIXP_SHIFT) + (r << FIXP_SHIFT) / AD_CALLBACK_FREQUENCY;
	A.nextTick = 0;
}

void pad_start(int nr, const uint8_t *res) {
	setupVolume();
	if (res[2] == 0x80) {
		stopMusic();
		A.musicResource = nr;
		A.musicData = res;
		startMusic();
	} else {
		const uint8_t priority = res[0];
		SfxSlot *sfx = allocateSfxSlot(priority);
		if (!sfx) return;
		sfx->resource = nr;
		sfx->priority = priority;
		if (!startSfx(sfx, res)) {
			sfx->resource = -1;
			for (int i = 0; i < 3; ++i) {
				sfx->channels[i].state = kChannelStateOff;
				if (sfx->channels[i].hardwareChannel != -1) {
					freeHWChannel(sfx->channels[i].hardwareChannel);
					sfx->channels[i].hardwareChannel = -1;
				}
			}
		}
	}
}

void pad_stop(int nr) {
	if (nr == A.musicResource) {
		stopMusic();
	} else {
		for (int i = 0; i < 3; ++i)
			if (A.sfx[i].resource == nr) stopSfx(&A.sfx[i]);
	}
}

void pad_stop_all(void) {
	stopMusic();
	for (int i = 0; i < 3; ++i) stopSfx(&A.sfx[i]);
}

int pad_status(int nr) {
	if (nr == A.musicResource) return 1;
	for (int i = 0; i < 3; ++i)
		if (A.sfx[i].resource == nr) return 1;
	return 0;
}

int pad_music_timer(void) { return A.engineMusicTimer; }

/* EmulatedChip::readBuffer, stereo chip output reduced to its left channel */
void pad_render(int16_t *out, int len) {
	int16_t frame[2];
	do {
		int step = len;
		if (step > (A.nextTick >> FIXP_SHIFT)) step = A.nextTick >> FIXP_SHIFT;
		if (out) {
			for (int i = 0; i < step; i++) {
				OPL3_GenerateResampled(&A.chip, frame);
				*out++ = frame[0];
			}
		}
		A.nextTick -= step << FIXP_SHIFT;
		if (!(A.nextTick >> FIXP_SHIFT)) {
			onTimer();
			A.nextTick += A.samplesPerTick;
		}
		len -= step;
	} while (len);
}

int pad_probe_sfx(int nr, int ch, PadVoiceProbe *p) {
	memset(p, 0, sizeof(*p));
	for (int i = 0; i < 3; ++i) {
		const SfxSlot *s = &A.sfx[i];
		if (s->resource != nr || ch < 0 || ch > 2) continue;
		const Channel *c = &s->channels[ch];
		if (!c->state || c->hardwareChannel < 0) return 0;
		const opl3_channel *oc = &A.chip.channel[c->hardwareChannel];
		const opl3_slot *mod = oc->slotz[0], *car = oc->slotz[1];
		p->key = car->key != 0;
		p->fnum = oc->f_num;
		p->block = oc->block;
		p->con = oc->con;
		p->fb = oc->fb;
		p->carLevel = car->eg_out > 511 ? 511 : car->eg_out;
		p->modLevel = mod->eg_out > 511 ? 511 : mod->eg_out;
		p->carWf = car->reg_wf;
		p->modWf = mod->reg_wf;
		p->carMult = car->reg_mult;
		p->modMult = mod->reg_mult;
		return 1;
	}
	return 0;
}

/* --- save games: Player_AD::saveLoadWithSerializer (VER >= 96) --- */

void pad_save(int32_t st[PAD_STATE_WORDS]) {
	st[0] = A.musicResource;
	for (int i = 0; i < 3; ++i) st[1 + i] = A.sfx[i].resource;
	st[4] = A.engineMusicTimer;
	st[5] = (int32_t)A.musicTimer;
	st[6] = (int32_t)A.internalMusicTimer;
	st[7] = (int32_t)A.curOffset;
	st[8] = (int32_t)A.nextEventTimer;
}

/* Player_AD::musicSeekTo */
static void musicSeekTo(uint32_t position) {
	A.isSeeking = 1;
	while (A.curOffset != position) {
		if (parseCommand()) break; /* end of track: an illegal position */
		parseVLQ();
	}
	A.isSeeking = 0;
	for (int i = 0; i < 9; ++i) {
		if (A.voice[i].lastEvent != 0) {
			const int reg = 0xB0 + i;
			writeReg(reg, readReg(reg));
		}
	}
}

void pad_load(const int32_t st[PAD_STATE_WORDS], const uint8_t *(*resource)(int nr)) {
	const uint8_t *r;
	if (st[0] != -1 && (r = resource(st[0])) != NULL) pad_start(st[0], r);
	const uint32_t musicOffset = (uint32_t)st[7];
	A.engineMusicTimer = st[4];
	A.musicTimer = (uint32_t)st[5];
	A.internalMusicTimer = (uint32_t)st[6];
	A.nextEventTimer = (uint32_t)st[8];
	/* _curOffset stays where startMusic put it (0 without music); seek from there */
	musicSeekTo(musicOffset);
	for (int i = 1; i < 4; ++i)
		if (st[i] != -1 && (r = resource(st[i])) != NULL) pad_start(st[i], r);
}
