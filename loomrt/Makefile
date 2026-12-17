CC ?= cc
CFLAGS ?= -std=c99 -O2 -g -Wall -Wextra -Wpedantic -Wshadow -Wno-unused-parameter
BUILD := build
DATA ?= ../originalLoom

CORE := src/res.c src/disasm.c
RAYLIB_CFLAGS := $(shell pkg-config --cflags raylib)
RAYLIB_LIBS := $(shell pkg-config --libs raylib) -lm

ENGINE := src/vm.c src/opcodes.c src/object.c src/boxes.c src/actor.c src/camera.c src/room.c src/text.c \
	src/charset.c src/costume.c src/render.c src/verbs.c src/sound.c src/player_v2.c src/player_ad.c src/opl/opl3.c src/c64.c src/sidplay.c src/sid.c src/cpu6502.c src/save.c src/loop.c src/trace.c src/gfx.c $(CORE)
ENGINE_H := $(wildcard src/*.h src/opl/*.h)

TOOLS := $(BUILD)/lfl_dump $(BUILD)/opscan $(BUILD)/loomdis $(BUILD)/roomcheck $(BUILD)/roomview $(BUILD)/loomrun $(BUILD)/loomplay \
	$(BUILD)/c64export $(BUILD)/l64export $(BUILD)/sidexport $(BUILD)/sidrender

all: $(TOOLS)

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/lfl_dump: tools/lfl_dump.c $(CORE) | $(BUILD)
	$(CC) $(CFLAGS) -o $@ tools/lfl_dump.c src/res.c

$(BUILD)/opscan: tools/opscan.c tools/scripts.c $(CORE) | $(BUILD)
	$(CC) $(CFLAGS) -o $@ tools/opscan.c tools/scripts.c $(CORE)

$(BUILD)/loomdis: tools/loomdis.c tools/scripts.c $(CORE) | $(BUILD)
	$(CC) $(CFLAGS) -o $@ tools/loomdis.c tools/scripts.c $(CORE)

$(BUILD)/roomcheck: tools/roomcheck.c src/gfx.c src/res.c src/gfx.h src/res.h | $(BUILD)
	$(CC) $(CFLAGS) $(RAYLIB_CFLAGS) -o $@ tools/roomcheck.c src/gfx.c src/res.c $(RAYLIB_LIBS)

$(BUILD)/roomview: tools/roomview.c src/gfx.c src/res.c src/gfx.h src/res.h | $(BUILD)
	$(CC) $(CFLAGS) $(RAYLIB_CFLAGS) -o $@ tools/roomview.c src/gfx.c src/res.c $(RAYLIB_LIBS)

$(BUILD)/c64export: tools/c64export.c src/gfx.c $(CORE) src/gfx.h src/res.h src/c64pack.h | $(BUILD)
	$(CC) $(CFLAGS) -o $@ tools/c64export.c src/gfx.c $(CORE)

$(BUILD)/sidexport: tools/sidexport.c src/player_ad.c src/opl/opl3.c src/res.c src/player_ad.h src/sidpack.h | $(BUILD)
	$(CC) $(CFLAGS) -o $@ tools/sidexport.c src/player_ad.c src/opl/opl3.c src/res.c -lm

$(BUILD)/sidrender: tools/sidrender.c src/sidplay.c src/sid.c src/cpu6502.c src/sidplay.h src/sid.h src/cpu6502.h | $(BUILD)
	$(CC) $(CFLAGS) -o $@ tools/sidrender.c src/sidplay.c src/sid.c src/cpu6502.c -lm

$(BUILD)/loomrun: tools/loomrun.c $(ENGINE) $(ENGINE_H) | $(BUILD)
	$(CC) $(CFLAGS) -o $@ tools/loomrun.c $(ENGINE) -lm

$(BUILD)/loomplay: src/main.c $(ENGINE) $(ENGINE_H) | $(BUILD)
	$(CC) $(CFLAGS) $(RAYLIB_CFLAGS) -o $@ src/main.c $(ENGINE) $(RAYLIB_LIBS)

check: all
	$(BUILD)/lfl_dump $(DATA)
	$(BUILD)/opscan $(DATA) > $(BUILD)/opcoverage.md; status=$$?; tail -n 3 $(BUILD)/opcoverage.md; [ $$status -eq 0 ] || exit $$status
	$(BUILD)/roomcheck $(DATA)
	$(BUILD)/loomrun $(DATA) --frames 1200 --input tests/practice.input --trace $(BUILD)/practice.trace
	# save in room 70, walk away, load: Bobbin must be back on the cliff top (x=828 y=60)
	rm -rf $(BUILD)/check-saves
	$(BUILD)/loomrun $(DATA) --frames 2700 --input tests/saveload.input --savedir $(BUILD)/check-saves --trace $(BUILD)/saveload.trace
	test -f $(BUILD)/check-saves/loom.s01
	grep '^A 1 ' $(BUILD)/saveload.trace | tail -n 1 | grep -q 'x=828 y=60' && echo "save/load round trip ok"
	rm -rf $(BUILD)/check-saves
	$(BUILD)/loomrun $(DATA) --sound adlib --frames 2700 --input tests/saveload.input --savedir $(BUILD)/check-saves --trace $(BUILD)/saveload.trace
	grep '^A 1 ' $(BUILD)/saveload.trace | tail -n 1 | grep -q 'x=828 y=60' && echo "save/load round trip ok (AdLib)"
	$(MAKE) --no-print-directory playthrough

# Full playthroughs (Phase 7), Practice and Expert, from the title screen to the end credits.
#   make playthrough           strict: replays the frozen inputs tests/play/{practice,expert}.input with the
#                              PC speaker and with AdLib; every checkpoint must be in its room on its frame
#                              (part of `make check`)
#   make playthrough-adaptive  recompiles tests/play/*.play against the current build (waits adapt to new
#                              timing) and plays that: "can the game still be finished?"
#   make playthrough-update    after an intended timing change: freeze the adaptive inputs as the new strict ones
#   make playthrough-video     records both frozen playthroughs as videos for review (needs ffmpeg):
#                              build/video/{practice,expert}-SOUND.mkv; VIDEO_SOUND=speaker for the PC speaker
PLAY := $(sort $(wildcard tests/play/[0-9]*.play))
LEVELS := practice expert
SOUNDS := speaker adlib
CHECKPLAY = python3 tools/checkplay.py --data $(DATA) --expect 'All rights reserved'

$(BUILD)/%.play: tests/play/difficulty/%.play $(PLAY) | $(BUILD)
	cat $^ > $@

$(BUILD)/%.input: $(BUILD)/%.play tools/playscript.py $(BUILD)/loomrun
	python3 tools/playscript.py --limit 8000 --data $(DATA) $< -o $@

playthrough: $(BUILD)/loomrun
	for d in $(LEVELS); do for s in $(SOUNDS); do $(CHECKPLAY) --sound $$s tests/play/$$d.input || exit 1; done; done

playthrough-adaptive: $(foreach d,$(LEVELS),$(BUILD)/$(d).input)
	for d in $(LEVELS); do for s in $(SOUNDS); do $(CHECKPLAY) --sound $$s $(BUILD)/$$d.input || exit 1; done; done

VIDEO_SOUND ?= adlib
playthrough-video: $(BUILD)/loomrun
	for d in $(LEVELS); do python3 tools/playvideo.py --data $(DATA) --sound $(VIDEO_SOUND) tests/play/$$d.input || exit 1; done

# the C64 look and the SID sound: build/video/LEVEL-sid-c64.mkv
playthrough-video-c64: $(BUILD)/loomrun $(C64PACK) $(SIDFILE)
	for d in $(LEVELS); do python3 tools/playvideo.py --data $(DATA) --c64 $(C64PACK) --sid $(SIDFILE) tests/play/$$d.input || exit 1; done

# the C64 look with the per-scene sprite colour rule (a variant, LOOM64PORT.md 13.4), for comparing by
# eye: build/video/LEVEL-sid-c64-scenes.mkv. The table comes from a run under the usual rule.
$(BUILD)/c64/scenes.txt: $(BUILD)/loomrun $(C64PACK)
	$(BUILD)/loomrun $(DATA) --frames 70160 --input tests/play/practice.input --c64 $(C64PACK) --video /dev/null \
		--c64-scenes-out $@ >/dev/null
playthrough-video-c64-scenes: $(BUILD)/loomrun $(C64PACK) $(SIDFILE) $(BUILD)/c64/scenes.txt
	for d in $(LEVELS); do python3 tools/playvideo.py --data $(DATA) --c64 $(C64PACK) --c64-scenes $(BUILD)/c64/scenes.txt \
		--sid $(SIDFILE) tests/play/$$d.input || exit 1; done

# C64 mode (src/c64.h): export the game's graphics, convert them with tools/c64conv (Go, needs
# ../mc64convert next to this project, see README). The pack is derived from your game data: keep it local.
#   make c64                   build/c64/loom.c64pak with the C64 font tools/c64conv/font-c64.txt (from mkfont.py), previews in build/c64/preview
#   C64CONV_FLAGS='-palette "Colodore (PAL)" -font tools/c64conv/font-c64.txt'   another palette (keep -font, or the game font is narrowed)
C64PACK := $(BUILD)/c64/loom.c64pak
C64CONV_FLAGS ?= -font tools/c64conv/font-c64.txt
$(BUILD)/c64conv: $(wildcard tools/c64conv/*.go) tools/c64conv/go.mod | $(BUILD)
	cd tools/c64conv && go build -o ../../$@ .

# loom64: the rest of the game data (logic, z-planes, costume structure) for loom64/tools/mkdisks
$(BUILD)/l64export: tools/l64export.c src/gfx.c $(CORE) src/gfx.h src/res.h | $(BUILD)
	$(CC) $(CFLAGS) -o $@ tools/l64export.c src/gfx.c $(CORE)

$(BUILD)/loom64/loom.l64src: $(BUILD)/l64export
	mkdir -p $(BUILD)/loom64
	$(BUILD)/l64export $(DATA) $@

$(BUILD)/c64/loom.c64src: $(BUILD)/c64export
	mkdir -p $(BUILD)/c64
	$(BUILD)/c64export $(DATA) $@

$(C64PACK): $(BUILD)/c64/loom.c64src $(BUILD)/c64conv tools/c64conv/font-c64.txt
	$(BUILD)/c64conv -preview $(BUILD)/c64/preview -font-out $(BUILD)/c64/font.txt $(C64CONV_FLAGS) $< $@

c64: $(C64PACK)

# SID mode (src/sidplay.h): Loom's AdLib sounds as one PSID .sid (a 6502 driver, tools/sidconv/driver.asm,
# and every sound within the SID's 3 voices), played by loomrt's own 6502 and SID emulation.
#   make sid      build/sid/loom.sid (also plays in sidplayfp or VICE's vsid: one subtune per sound, in order)
# Derived from your game data: keep it local. driver.bin is committed; with 64tass installed,
# `make sid-driver` assembles it again.
SIDFILE := $(BUILD)/sid/loom.sid
$(BUILD)/sidconv: $(wildcard tools/sidconv/*.go) tools/sidconv/go.mod tools/sidconv/driver.bin | $(BUILD)
	cd tools/sidconv && go build -o ../../$@ .

$(BUILD)/sid/loom.sidsrc: $(BUILD)/sidexport
	mkdir -p $(BUILD)/sid
	$(BUILD)/sidexport $(DATA) $@

$(SIDFILE): $(BUILD)/sid/loom.sidsrc $(BUILD)/sidconv
	$(BUILD)/sidconv $< $@

sid: $(SIDFILE)

sid-driver:
	cd tools/sidconv && 64tass -q -b -o driver.bin driver.asm

# the whole Practice playthrough in SID mode with sound rendered: the same game as with AdLib
check-sid: $(BUILD)/loomrun $(SIDFILE)
	$(BUILD)/loomrun $(DATA) --frames 70160 --input tests/play/practice.input --sound adlib --trace $(BUILD)/adlib.trace >/dev/null
	$(BUILD)/loomrun $(DATA) --frames 70160 --input tests/play/practice.input --sid $(SIDFILE) --pcm /dev/null --trace $(BUILD)/sid.trace >/dev/null
	cmp $(BUILD)/adlib.trace $(BUILD)/sid.trace && echo "SID mode: same game as AdLib"

# the whole Practice playthrough with every C64 frame composed: the game must run exactly as in EGA
# (identical trace), and the statistics show how often sprites flicker and text clashes
# Loom's scripts as pseudocode, with how often each line runs in the whole-game playthrough
# (tools/pseudoscript.py; PSEUDO: where, default ../pseudoscript)
PSEUDO ?= ../pseudoscript
pseudoscript: $(BUILD)/loomrun $(BUILD)/loomdis
	$(BUILD)/loomrun $(DATA) --frames 70160 --input tests/play/practice.input --profile $(BUILD)/script.prof >/dev/null
	python3 tools/pseudoscript.py --profile $(BUILD)/script.prof $(BUILD)/loomdis $(DATA) $(PSEUDO)

check-c64: $(BUILD)/loomrun $(C64PACK)
	$(BUILD)/loomrun $(DATA) --frames 70160 --input tests/play/practice.input --trace $(BUILD)/ega.trace >/dev/null
	$(BUILD)/loomrun $(DATA) --frames 70160 --input tests/play/practice.input --trace $(BUILD)/c64.trace --c64 $(C64PACK) --video /dev/null | grep C64
	cmp $(BUILD)/ega.trace $(BUILD)/c64.trace && echo "C64 mode: same game as EGA"

playthrough-update: playthrough-adaptive
	for d in $(LEVELS); do cp $(BUILD)/$$d.input tests/play/$$d.input; done

.PRECIOUS: $(BUILD)/%.play $(BUILD)/%.input

clean:
	rm -rf $(BUILD)

.PHONY: all check clean playthrough playthrough-adaptive playthrough-update playthrough-video playthrough-video-c64 playthrough-video-c64-scenes c64 check-c64 pseudoscript sid sid-driver check-sid
