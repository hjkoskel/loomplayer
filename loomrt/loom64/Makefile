# loom64: Loom on a PAL Commodore 64 (plan: ../LOOM64PORT.md). Needs cc65 (cl65/ca65/ld65), Go, and
# VICE (x64sc, c1541) for the tests. Everything built from the game data goes to ../build/loom64:
# keep it local.
LOOMRT := ..
BUILD := $(LOOMRT)/build/loom64
# cc65 built from source (LOOM64PORT.md 16.4): 2.18 compared an int with an unsigned char as unsigned,
# against C89's promotions; current cc65 follows them. Build it once with `make cc65`.
CC65_HOME := $(abspath $(LOOMRT)/build/cc65)
export CC65_HOME
export PATH := $(CC65_HOME)/bin:$(PATH)
ifeq ($(wildcard $(CC65_HOME)/bin/cc65),)
ifneq ($(MAKECMDGOALS),cc65)
$(error no cc65 in $(CC65_HOME): run `make cc65` first)
endif
endif
.DEFAULT_GOAL := all
cc65:
	test -d $(CC65_HOME) || git clone https://github.com/cc65/cc65.git $(CC65_HOME)
	$(MAKE) -C $(CC65_HOME)
DATA ?= ../../originalLoom
CL65 := cl65 -t c64 -O -Or
SPIKE := $(BUILD)/spike
OBJ := $(BUILD)/obj

# objects go to $(OBJ) (cl65 would leave them next to the sources; display.o holds the music)
$(OBJ)/%.o: src/%.c
	mkdir -p $(dir $@)
	$(CL65) -c -o $@ $<
$(OBJ)/spike/display.o: src/spike/display.s $(SPIKE)/driver.bin
	mkdir -p $(dir $@)
	$(CL65) --bin-include-dir $(SPIKE) -c -o $@ $<
$(OBJ)/%.o: src/%.s
	mkdir -p $(dir $@)
	$(CL65) -c -o $@ $<

all: disks

$(BUILD)/tools/%: $(wildcard tools/*/*.go) tools/go.mod
	mkdir -p $(BUILD)/tools
	cd tools && go build -o ../$@ ./$*

# --- phase 0 spike: frames of the game from loomrt's C64 mode, loaded from a D64, SID playing ---
# SPIKE_FRAMES: playthrough frames of tests/play/practice.input to show; SPIKE_TUNE: the music
SPIKE_FRAMES ?= 2900 1300 700 12000
SPIKE_TUNE ?= 25
SPIKE_VICS := $(foreach f,$(SPIKE_FRAMES),$(SPIKE)/f$(f).vic)

$(SPIKE)/test.sid: $(LOOMRT)/build/sid/loom.sidsrc
	mkdir -p $(SPIKE)
	$(LOOMRT)/build/sidconv -only 1-8,$(SPIKE_TUNE) $< $@

$(SPIKE)/driver.bin: $(SPIKE)/test.sid $(BUILD)/tools/mkspike
	$(BUILD)/tools/mkspike -sid $< -driver $@

$(SPIKE)/f%.vic: $(LOOMRT)/build/loomrun $(LOOMRT)/build/c64/loom.c64pak
	mkdir -p $(SPIKE)
	$(LOOMRT)/build/loomrun $(DATA) --frames $$(($*+1)) --input $(LOOMRT)/tests/play/practice.input \
		--c64 $(LOOMRT)/build/c64/loom.c64pak --ppm $* $(SPIKE)/f$*.ppm --vic $@ >/dev/null

$(SPIKE)/viewer.prg: $(OBJ)/spike/main.o $(OBJ)/spike/display.o cfg/spike.cfg
	$(CL65) -C cfg/spike.cfg -m $(SPIKE)/viewer.map -o $@ $(OBJ)/spike/main.o $(OBJ)/spike/display.o

$(SPIKE)/spike.d64: $(SPIKE)/viewer.prg $(SPIKE_VICS) $(BUILD)/tools/mkspike
	$(BUILD)/tools/mkspike -sid $(SPIKE)/test.sid -tune $(SPIKE_TUNE) -prg $< -d64 $@ $(SPIKE_VICS)

spike: $(SPIKE)/spike.d64

# run it in VICE
spike-run: $(SPIKE)/spike.d64
	x64sc -pal -autostart $<

test: $(BUILD)/tools/mkspike
	cd tools && go test ./...

.PHONY: all spike spike-run spike-check test bench disks disks-check diskplan loader-check browser-check browser-check-reu p4-host-check \
	p3-host-check p3-heap-check p3-check ovlplan optab ovlplan-p4 p4-check p4-check-par
.PRECIOUS: $(SPIKE)/f%.vic

# phase 0 check: every spike frame in VICE equals loomrt's C64 render, pixel for pixel
spike-check: $(SPIKE)/spike.d64
	python3 tools/vice/spikeshots.py $< $(SPIKE) $(foreach f,$(SPIKE_FRAMES),$(SPIKE)/f$(f).ppm)

# phase 0: the interpreter core's size and speed (src/bench; its core in src/bench/engine, a subset
# that phase 3's full port in src/engine replaced)
ENGINE_SRC := src/bench/engine/vm.c src/bench/engine/ops.c
BENCH_OBJ := $(OBJ)/bench/main.o $(OBJ)/bench/engine/vm.o $(OBJ)/bench/engine/ops.o $(OBJ)/bench/engine/vmcore.o
$(BENCH_OBJ): src/bench/engine/vm.h src/bench/engine/optab.h
$(BUILD)/bench/bench.prg: $(BENCH_OBJ) cfg/bench.cfg
	mkdir -p $(BUILD)/bench
	$(CL65) -C cfg/bench.cfg -m $(BUILD)/bench/bench.map -o $@ $(BENCH_OBJ)

bench: $(BUILD)/bench/bench.prg
	@for f in $(ENGINE_SRC); do cc65 -t c64 -O -Or -o $(BUILD)/bench/$$(basename $$f .c).s $$f && \
		ca65 -t c64 -o $(BUILD)/bench/$$(basename $$f .c).o $(BUILD)/bench/$$(basename $$f .c).s && \
		printf "%-24s %5d lines  " $$f $$(grep -cv '^\s*$$' $$f) && \
		od65 --dump-segsize $(BUILD)/bench/$$(basename $$f .c).o | grep -E "CODE|RODATA|DATA|BSS" | tr -s ' ' | tr '\n' ' '; echo; done
	python3 tools/vice/vicemon.py $< 6 -- 'm 02e0 02ee'

# --- phase 1: the game on disks (tools/mkdisks), checked by a C64 program that reads all of it ---
DISKS := $(BUILD)/disks
DISK_FORMAT ?= d81
PLAYS := practice expert
LOGS := $(foreach p,$(PLAYS),$(BUILD)/$(p).resuse)
comma := ,
space := $(eval) $(eval)

# which room uses what, in playing order (both whole-game playthroughs)
$(BUILD)/%.resuse: $(LOOMRT)/build/loomrun $(LOOMRT)/tests/play/%.input
	mkdir -p $(BUILD)
	$(LOOMRT)/build/loomrun $(DATA) --frames 70160 --input $(LOOMRT)/tests/play/$*.input --sound adlib --fast \
		--resuse $@ >/dev/null

$(BUILD)/loom.l64src: $(LOOMRT)/build/l64export
	mkdir -p $(BUILD)
	$(LOOMRT)/build/l64export $(DATA) $@

$(BUILD)/loom.snd: $(LOOMRT)/build/sid/loom.sidsrc $(LOOMRT)/build/sidconv
	$(LOOMRT)/build/sidconv -l64 $< $@

P1CHECK_OBJ := $(OBJ)/p1check/main.o $(OBJ)/lib/unlz.o $(OBJ)/lib/crc16.o
$(BUILD)/p1check.prg: $(P1CHECK_OBJ) cfg/p1check.cfg
	$(CL65) -C cfg/p1check.cfg -m $(BUILD)/p1check.map -o $@ $(P1CHECK_OBJ)

# --- phase 2: the 1581 fast loader (drive code at $0500 in the drive) ---
$(BUILD)/d1581.bin: src/drive/d1581.s
	mkdir -p $(OBJ)/drive
	ca65 --cpu 6502 -o $(OBJ)/drive/d1581.o $<
	ld65 -t none -o $@ $(OBJ)/drive/d1581.o
$(OBJ)/lib/d1581bin.o: src/lib/d1581bin.s $(BUILD)/d1581.bin
	mkdir -p $(dir $@)
	$(CL65) --bin-include-dir $(BUILD) -c -o $@ $<
FASTLOAD_OBJ := $(OBJ)/lib/fastload.o $(OBJ)/lib/flinstall.o $(OBJ)/lib/d1581bin.o
P2LOAD_OBJ := $(OBJ)/p2load/main.o $(OBJ)/lib/unlz.o $(OBJ)/lib/crc16.o $(FASTLOAD_OBJ)
$(OBJ)/p2load/main.o: src/lib/fastload.h
$(BUILD)/p2load.prg: $(P2LOAD_OBJ) cfg/p2load.cfg
	$(CL65) -C cfg/p2load.cfg -m $(BUILD)/p2load.map -o $@ $(P2LOAD_OBJ)

# --- phase 2: the room browser (resource manager, display interrupt, disk requests) ---
BROWSER_OBJ := $(OBJ)/browser/main.o $(OBJ)/browser/display.o $(OBJ)/lib/res.o $(OBJ)/lib/resheap.o $(OBJ)/lib/reu.o $(OBJ)/lib/heap.o $(OBJ)/lib/unlz.o \
	$(OBJ)/lib/crc16.o $(FASTLOAD_OBJ)
$(OBJ)/browser/main.o $(OBJ)/lib/res.o: src/lib/fastload.h src/lib/res.h src/lib/reu.h
# (on the game's memory map)
$(BUILD)/browser.prg: $(BROWSER_OBJ) cfg/loom64.cfg
	$(CL65) -C cfg/loom64.cfg -m $(BUILD)/browser.map -o $@ $(BROWSER_OBJ)

# disk 1 keeps this many blocks free for the game's program and its packed overlay banks (LOOM64.OVL:
# 342 blocks in 2026-12; the game: about 50)
DISK1_ENGINE ?= 420
# disks.list: the images this build made, in order (older, higher-numbered images are not used)
$(DISKS)/disks.list: $(BUILD)/tools/mkdisks $(BUILD)/loom.l64src $(LOOMRT)/build/c64/loom.c64pak $(BUILD)/loom.snd \
		$(LOGS) $(BUILD)/p1check.prg
	mkdir -p $(DISKS)
	$(BUILD)/tools/mkdisks -logic $(BUILD)/loom.l64src -pack $(LOOMRT)/build/c64/loom.c64pak -sounds $(BUILD)/loom.snd \
		-uses $(subst $(space),$(comma),$(LOGS)) -boot $(BUILD)/p1check.prg -engine $(DISK1_ENGINE) -out $(DISKS) -format $(DISK_FORMAT) -plan diskplan.md -sizes $(BUILD)/sizes.txt -dump $(BUILD)/loom.l64res \
		| tee $(DISKS)/mkdisks.txt

disks: $(DISKS)/disks.list
# every resource unpacked and as stored, for the engine's PC build (written with the disks)
$(BUILD)/loom.l64res: $(DISKS)/disks.list

# diskplan.md: what each disk holds (D64), and how a D81 set would split the same files (written with the disks)
diskplan: $(DISKS)/disks.list
diskplan.md: $(DISKS)/disks.list

# phase 1 check: the C64 reads every resource on every disk (VICE's virtual drive; P1_TDE=--tde: an emulated 1581)
disks-check: disks
	python3 tools/vice/p1check.py $(P1_TDE) $$(cat $(DISKS)/disks.list)

# phase 2 check: the fast loader reads every resource on every disk (an emulated 1581), refuses the
# wrong disk and an empty drive, and reports its speed
loader-check: $(BUILD)/p2load.prg disks
	python3 tools/vice/p2load.py $< $$(cat $(DISKS)/disks.list)

# phase 2: the room browser shows every room from disk (an emulated 1581), scrolled end to end,
# asking for the other disk; screenshots of each room's start, middle and end in $(BUILD)/browser/
browser-check: $(BUILD)/browser.prg disks
	python3 tools/vice/browser.py $< $(BUILD)/browser $$(cat $(DISKS)/disks.list)

# the development route (LOOM64PORT.md 14): the same with a 2 MB REU; a second pass over every room
# must come from the REU alone (no sector read, no disk asked for)
browser-check-reu: $(BUILD)/browser.prg disks
	python3 tools/vice/browser.py --reu $< $(BUILD)/browser-reu $$(cat $(DISKS)/disks.list)

# --- phase 3: the interpreter (src/engine; LOOM64PORT.md 15) ---
# The engine's code runs from REU overlays: cc65's output is split by tools/ovl/ovlsplit.py after
# the plan src/engine/overlays.plan (which functions stay resident, which bank the others are in),
# made by `make ovlplan` from a replay's call sequence on the PC.
P3 := $(BUILD)/p3
P3_FRAMES ?= 7100
P3_INPUT := $(LOOMRT)/tests/play/practice.input
ENGINE_C := $(wildcard src/engine/*.c)
ENGINE_H := $(wildcard src/engine/*.h) src/lib/res.h
# the picture (phase 4): built with the engine on the PC
GFX_C := src/gfx/compose.c
GFX_H := src/gfx/compose.h
ENGINE_S := $(ENGINE_C:src/engine/%.c=$(OBJ)/p3/cc/%.s) src/engine/vmcore.s src/engine/rng.s \
	src/engine/boxgeo.s src/engine/vars.s src/engine/camstill.s # (the interpreter's loop: vm.c's on the PC; the random
	# steps: loop.c's; the boxes' geometry: boxes.c's; the variables: vm.c's; the camera's test: camera.c has none)
OVL_PLAN := src/engine/overlays.plan
OVL_WINDOW := 0xF000
OVL_SIZE := 3840
OVL_REU := 0x140000
OVL_RESIDENT ?= 1500
# the search leaves each bank this much room for code that grows a little before the next plan
OVL_MARGIN := 256
CC65 := cc65 -t c64 -Oirs
# (every source compiled with -O is checked for a cc65 optimizer bug first: tools/cc65lint.py)
CC65LINT := python3 tools/cc65lint.py

# the test build's own code and the resource manager are split too (src/p3/overlays.extra)
P3_EXTRA := src/p3/overlays.extra
P3_S := $(ENGINE_S) $(OBJ)/p3/cc/main.s $(OBJ)/p3/cc/res.s $(OBJ)/p3/cc/resheap.s $(OBJ)/p3/cc/reu.s \
	$(OBJ)/p3/cc/gfxstub.s

$(OBJ)/p3/cc/%.s: src/engine/%.c $(ENGINE_H)
	mkdir -p $(dir $@)
	$(CC65LINT) $<
	$(CC65) -o $@ $<
$(OBJ)/p3/cc/gfxstub.s: src/p3/gfxstub.c $(ENGINE_H)
	mkdir -p $(dir $@)
	$(CC65LINT) $<
	$(CC65) -o $@ $<
$(OBJ)/p3/cc/main.s: src/p3/main.c $(ENGINE_H) src/lib/fastload.h src/lib/reu.h src/lib/res.h
	mkdir -p $(dir $@)
	$(CC65LINT) $<
	$(CC65) -o $@ $<
# (the test build logs the last resources asked for at $02A7-$02BF: src/lib/res.c; these builds have an
# REU, so the index is there, IDX_REU)
$(OBJ)/p3/cc/res.s: src/lib/res.c src/lib/res.h src/lib/resheap.h src/lib/reu.h src/lib/fastload.h
	mkdir -p $(dir $@)
	$(CC65LINT) $<
	$(CC65) -DRES_LOG=0x02a7 -DIDX_REU=0xcc00ul -o $@ $<
$(OBJ)/p3/cc/resheap.s: src/lib/resheap.c src/lib/resheap.h
	mkdir -p $(dir $@)
	$(CC65LINT) $<
	$(CC65) -DRH_FIND_ASM -o $@ $<
$(OBJ)/p3/cc/reu.s: src/lib/reu.c src/lib/reu.h
	mkdir -p $(dir $@)
	$(CC65LINT) $<
	$(CC65) -o $@ $<
$(OBJ)/p3/split/stubs.s: $(P3_S) $(OVL_PLAN) $(P3_EXTRA) cfg/p3.cfg.in tools/ovl/ovlsplit.py
	mkdir -p $(OBJ)/p3/split
	python3 tools/ovl/ovlsplit.py $(OVL_PLAN),$(P3_EXTRA) cfg/p3.cfg.in $(OBJ)/p3/p3.cfg $@ $(OBJ)/p3/split \
		$(OVL_WINDOW) $(OVL_SIZE) $(OVL_REU) $(P3_S)
$(OBJ)/p3/split/%.s: $(OBJ)/p3/split/stubs.s ;
$(OBJ)/p3/split/%.o: $(OBJ)/p3/split/%.s
	ca65 -t c64 -o $@ $<
# (the loader's install runs once, before main, from the ONCE segment, which BSS then covers)
$(OBJ)/p3/once/d1581bin.o: src/lib/d1581bin.s $(BUILD)/d1581.bin
	mkdir -p $(dir $@)
	ca65 -t c64 --bin-include-dir $(BUILD) -D IN_ONCE -o $@ $<
$(OBJ)/p3/once/flonce.o: src/lib/flonce.s
	mkdir -p $(dir $@)
	ca65 -t c64 -o $@ $<
P3_OBJ := $(P3_S:$(OBJ)/p3/cc/%.s=$(OBJ)/p3/split/%.o) $(OBJ)/p3/split/stubs.o $(OBJ)/lib/ovl.o \
	$(OBJ)/lib/rhfind.o $(OBJ)/lib/heap.o $(OBJ)/lib/unlz.o $(OBJ)/lib/crc16.o $(OBJ)/lib/fastload.o \
	$(OBJ)/p3/once/d1581bin.o $(OBJ)/p3/once/flonce.o
.PRECIOUS: $(OBJ)/p3/split/%.s
$(BUILD)/p3.prg: $(P3_OBJ)
	$(CL65) -C $(OBJ)/p3/p3.cfg -m $(BUILD)/p3.map -o $@ $(P3_OBJ)

# loomrt's trace of the practice input (AdLib timing, as the SID mode), its music timer, the replay
$(P3)/ref.trace: $(LOOMRT)/build/loomrun $(P3_INPUT)
	mkdir -p $(P3)
	$(LOOMRT)/build/loomrun $(DATA) --frames $(P3_FRAMES) --input $(P3_INPUT) --sound adlib --trace $@ \
		--l64timer $(P3)/ref.timer >/dev/null
$(P3)/replay.bin: $(P3)/ref.trace tools/p3/replay.py
	python3 tools/p3/replay.py $(P3_INPUT) $< $(P3)/ref.timer $(P3_FRAMES) $@

# the engine on the PC: the quick check
P3HOST_CC := gcc -std=c89 -pedantic -Wall -Wextra -Wdeclaration-after-statement -Wno-unused-parameter -Wno-long-long
$(P3)/p3host: tools/p3/host.c $(ENGINE_C) $(ENGINE_H) $(GFX_C) $(GFX_H) src/lib/resheap.c src/lib/resheap.h
	mkdir -p $(P3)
	$(P3HOST_CC) -O1 -g -o $@ tools/p3/host.c $(ENGINE_C) $(GFX_C) src/lib/resheap.c
p3-host-check: $(P3)/p3host $(P3)/replay.bin $(BUILD)/loom.l64src $(BUILD)/loom.l64res
	$(P3)/p3host $(BUILD)/loom.l64res $(P3)/replay.bin $(P3)/host.trace
	python3 tools/p3/compare.py $(BUILD)/loom.l64src $(P3)/ref.trace $(P3)/host.trace $(P3_FRAMES)

# the same with the C64 build's heap size (from its map) and AddressSanitizer: the heap is the same code,
# so it must hold what the replay needs, and no resource may be read after it was evicted
$(P3)/p3asan: tools/p3/host.c $(ENGINE_C) $(ENGINE_H) $(GFX_C) $(GFX_H) src/lib/resheap.c src/lib/resheap.h
	mkdir -p $(P3)
	$(P3HOST_CC) -O1 -g -fsanitize=address -fno-omit-frame-pointer -o $@ tools/p3/host.c $(ENGINE_C) $(GFX_C) src/lib/resheap.c
p3-heap-check: $(P3)/p3asan $(P3)/replay.bin $(BUILD)/loom.l64src $(BUILD)/loom.l64res $(BUILD)/p3.prg
	P3_HEAP=$$(python3 tools/p3/heapsize.py $(BUILD)/p3.map) && echo "heap $$P3_HEAP bytes" && \
		P3_HEAP=$$P3_HEAP $(P3)/p3asan $(BUILD)/loom.l64res $(P3)/replay.bin $(P3)/asan.trace
	python3 tools/p3/compare.py $(BUILD)/loom.l64src $(P3)/ref.trace $(P3)/asan.trace $(P3_FRAMES)

# ---- phase 4: the picture (LOOM64PORT.md 16) ----
# loomrt's C64 mode composes every tick of the practice replay; every P4_EVERY-th frame's VIC-II state
# is the reference. The engine on the PC composes the same ticks with src/gfx/compose.c.
P4 := $(BUILD)/p4
P4_EVERY ?= 1
$(P4)/ref.vic: $(LOOMRT)/build/loomrun $(P3_INPUT) $(LOOMRT)/build/c64/loom.c64pak
	mkdir -p $(P4)
	$(LOOMRT)/build/loomrun $(DATA) --frames $(P3_FRAMES) --input $(P3_INPUT) --sound adlib \
		--c64 $(LOOMRT)/build/c64/loom.c64pak --vic-every $(P4_EVERY) $@ >/dev/null
# the game's compose (every 3rd tick, src/gfx/compose.c GFX_EVERY; gfx_motion: up to MOTION_RUN composes in a row
# skipped while only things move) has no loomrt
# reference: the PC build's, checked equal to ref.vic where it composes, but for the shared colours the
# skipped composes leave (LOOM64PLAYABLE.md)
$(P4)/refmotion.vic: $(P3)/p3host $(P3)/replay.bin $(BUILD)/loom.l64res
	P4_MOTION=1 P4_PACE=3 P4_CLICK=1 P4_VIC=$@ P4_VIC_EVERY=1 $(P3)/p3host $(BUILD)/loom.l64res $(P3)/replay.bin $(P4)/motion.trace | grep motion
p4-host-check: $(P3)/p3host $(P3)/replay.bin $(BUILD)/loom.l64res $(P4)/ref.vic
	P4_VIC=$(P4)/host.vic P4_VIC_EVERY=$(P4_EVERY) $(P3)/p3host $(BUILD)/loom.l64res $(P3)/replay.bin $(P4)/host.trace \
		| tail -1
	python3 tools/p4/viccmp.py $(P4)/ref.vic $(P4)/host.vic

# the opcode table, from loomrt's disassembler (src/engine/optab.h)
$(BUILD)/genoptab: tools/genoptab/genoptab.c $(LOOMRT)/src/disasm.c
	$(CC) -O1 -I$(LOOMRT)/src -o $@ $^
optab: $(BUILD)/genoptab
	$(BUILD)/genoptab > src/engine/optab.h

# the overlay plan: the call sequence of the replay on the PC (an instrumented p3host), the functions'
# cc65 sizes, and a search (tools/ovl/ovlsearch.c)
$(P3)/ovlsearch: tools/ovl/ovlsearch.c
	mkdir -p $(P3)
	$(CC) -O2 -o $@ $<
ovlplan: $(ENGINE_S) $(P3)/ovlsearch $(P3)/replay.bin $(BUILD)/loom.l64res
	mkdir -p $(P3)/lst
	for s in $(ENGINE_S); do ca65 -t c64 -l $(P3)/lst/$$(basename $$s .s).lst -o $(P3)/lst/x.o $$s; done
	$(P3HOST_CC) -O0 -no-pie -finstrument-functions -finstrument-functions-exclude-file-list=tools/p3/host.c \
		-finstrument-functions-exclude-function-list=getClassData -o $(P3)/p3seq tools/p3/host.c $(ENGINE_C) $(GFX_C) src/lib/resheap.c \
		tools/ovl/callseq.c
	CALLSEQ=$(P3)/callseq.bin $(P3)/p3seq $(BUILD)/loom.l64res $(P3)/replay.bin $(P3)/seq.trace
	nm $(P3)/p3seq > $(P3)/p3seq.nm
	python3 tools/ovl/ovlplan.py $(P3)/lst $(P3)/callseq.bin $(P3)/p3seq.nm $(P3)/ovl.in $(OVL_RESIDENT) \
		$$(($(OVL_SIZE) - $(OVL_MARGIN)))
	(echo "# loom64 overlay plan (make ovlplan; tools/ovl): bank and function, bank 0 resident"; \
		$(P3)/ovlsearch $(P3)/ovl.in) > $(OVL_PLAN)

# phase 3 check: the test build replays the practice input in VICE (2 MB REU); its trace must equal loomrt's
p3-check: $(BUILD)/p3.prg $(P3)/replay.bin $(BUILD)/loom.l64src disks
	python3 tools/vice/p3.py $< $(P3)/replay.bin $(P3)/ref.trace $(BUILD)/loom.l64src $(P3)/vice $(P3_FRAMES) \
		$$(cat $(DISKS)/disks.list)

# --- phase 4 on the C64 (LOOM64PORT.md 16.4): the phase 3 harness with the compose, in the game's memory
# map (cfg/p4.cfg.in). The overlay window is $C400-$CFFF, 3 KB, so it has its own plan, the compose in it.
P4_OVL_PLAN := src/engine/overlays-p4.plan
P4_OVL_WINDOW := 0xC400
P4_OVL_SIZE := 2816 # (the banks are at most 2,762 bytes; $CF00-$CFFF: WINBSS, cfg/p4.cfg.in)
P4_EVERY_C64 ?= 10
P4_PLAN_EVERY ?= 16 # (the plan from every 16th tick: all of them make a search of hours)
GFX_S := $(OBJ)/p3/cc/compose.s
$(OBJ)/p3/cc/compose.s: src/gfx/compose.c src/gfx/compose.h $(ENGINE_H)
	mkdir -p $(dir $@)
	$(CC65LINT) $<
	$(CC65) -o $@ $<
$(OBJ)/p4/cc/main.s: src/p3/main.c $(ENGINE_H) src/gfx/compose.h src/lib/fastload.h src/lib/reu.h src/lib/res.h
	mkdir -p $(dir $@)
	$(CC65LINT) $<
	$(CC65) -DP4 -DP4_EVERY=$(P4_EVERY_C64) -o $@ $<
$(OBJ)/p4/cc/plat.s: src/p4/plat.c src/gfx/compose.h src/lib/res.h src/lib/reu.h
	mkdir -p $(dir $@)
	$(CC65LINT) $<
	$(CC65) -o $@ $<
# (the assembly modules split into banks with their callers: the plan's search reads their sizes too)
P4_ASM := src/p4/apic.s src/p4/spx.s src/p4/big.s src/p4/paint.s src/p4/cenc.s src/p4/bmg.s
P4_S := $(ENGINE_S) $(GFX_S) $(OBJ)/p4/cc/main.s $(OBJ)/p3/cc/res.s $(OBJ)/p3/cc/resheap.s $(OBJ)/p3/cc/reu.s \
	$(OBJ)/p4/cc/plat.s $(P4_ASM) $(OBJ)/p4/unlz.s
# The search plans around src/p4/overlays.extra's placements. The heap pays for resident code and 5
# bytes a bank (the bank table): the search prices a resident byte at P4_OVL_LAMBDA bytes copied in its
# sample of ticks (10,000: the plan copies 8% less than the one before, and the heap is 264 bytes
# bigger), with at most P4_OVL_BANKS banks of its own (80 in all: src/lib/ovl.s counts loads for 80,
# and the extras name 20). P4_OVL_RESIDENT: a limit on the resident code alone, for a plan made without
# the price.
# P4_PLAN_MOTION: the calls as the game makes them (1: gfx_motion, every second compose skipped while
# only things move; 0: the test build's, every compose).
P4_PLAN_MOTION ?= 1
P4_OVL_RESIDENT ?= 4000
P4_OVL_LAMBDA ?= 14000
P4_OVL_BANKS ?= 60
ovlplan-p4: $(ENGINE_S) $(GFX_S) $(P3)/ovlsearch $(P3)/replay.bin $(BUILD)/loom.l64res
	mkdir -p $(P4)/lst
	for s in $(ENGINE_S) $(GFX_S) $(P4_ASM); do ca65 -t c64 -l $(P4)/lst/$$(basename $$s .s).lst -o $(P4)/lst/x.o $$s; done
	$(P3HOST_CC) -O0 -no-pie -finstrument-functions -finstrument-functions-exclude-file-list=tools/p3/host.c \
		-finstrument-functions-exclude-function-list=getClassData -DCALLSEQ_QUIET -o $(P4)/p4seq tools/p3/host.c $(ENGINE_C) $(GFX_C) \
		src/lib/resheap.c tools/ovl/callseq.c
	CALLSEQ=$(P4)/callseq.bin P4_MOTION=$(P4_PLAN_MOTION) $(P4)/p4seq $(BUILD)/loom.l64res $(P3)/replay.bin $(P4)/seq.trace
	nm $(P4)/p4seq > $(P4)/p4seq.nm
	python3 tools/ovl/ovlplan.py $(P4)/lst $(P4)/callseq.bin $(P4)/p4seq.nm $(P4)/ovl.in $(P4_OVL_RESIDENT) \
		$$(($(P4_OVL_SIZE) - $(OVL_MARGIN))) $(P4_PLAN_EVERY) $(P4_EXTRA)
	cp $(P4_OVL_PLAN) $(P4)/plan.start # (the search starts from the plan before)
	(echo "# loom64 overlay plan, phase 4 (make ovlplan-p4; tools/ovl): bank and function, bank 0 resident"; \
		$(P3)/ovlsearch $(P4)/ovl.in $(P4)/plan.start $(P4_OVL_LAMBDA) $(P4_OVL_BANKS)) > $(P4_OVL_PLAN)
P4_EXTRA := src/p4/overlays.extra
# the unpacker that copies through the REU (its 128 bytes there: after big memory, src/p3/main.c LZ_COPY)
$(OBJ)/p4/unlz.s: src/lib/unlz.s
	mkdir -p $(dir $@)
	(echo 'LZ_REU = $$FECC00'; cat $<) > $@
$(OBJ)/p4/split/stubs.s: $(P4_S) $(P4_OVL_PLAN) $(P4_EXTRA) cfg/p4.cfg.in tools/ovl/ovlsplit.py
	mkdir -p $(OBJ)/p4/split
	python3 tools/ovl/ovlsplit.py $(P4_OVL_PLAN),$(P4_EXTRA) cfg/p4.cfg.in $(OBJ)/p4/p4.cfg $@ $(OBJ)/p4/split \
		$(P4_OVL_WINDOW) $(P4_OVL_SIZE) $(OVL_REU) $(P4_S)
$(OBJ)/p4/split/%.s: $(OBJ)/p4/split/stubs.s ;
$(OBJ)/p4/split/%.o: $(OBJ)/p4/split/%.s
	ca65 -t c64 -o $@ $<
$(OBJ)/p4/asm/iofont.o: src/gfx/iofont.s
	mkdir -p $(dir $@)
	ca65 -t c64 -o $@ $<
$(OBJ)/p4/asm/ovl.o: src/lib/ovl.s
	mkdir -p $(dir $@)
	ca65 -t c64 -D OVL_COUNT $(OVL_DEFS) -o $@ $<
$(OBJ)/p4/asm/spr.o: src/p4/spr.s
	mkdir -p $(dir $@)
	ca65 -t c64 -o $@ $<
$(OBJ)/p4/asm/disp.o: src/p4/disp.s
	mkdir -p $(dir $@)
	ca65 -t c64 -o $@ $<
$(OBJ)/p4/asm/spx.o: src/p4/spx.s
	mkdir -p $(dir $@)
	ca65 -t c64 -o $@ $<
P4_OBJ := $(addprefix $(OBJ)/p4/split/,$(notdir $(P4_S:.s=.o))) $(OBJ)/p4/split/stubs.o $(OBJ)/p4/asm/ovl.o \
	$(OBJ)/lib/rhfind.o $(OBJ)/lib/heap.o $(OBJ)/lib/crc16.o $(OBJ)/lib/fastload.o $(OBJ)/p3/once/d1581bin.o \
	$(OBJ)/p3/once/flonce.o $(OBJ)/p4/asm/iofont.o $(OBJ)/p4/asm/spr.o $(OBJ)/p4/asm/disp.o
.PRECIOUS: $(OBJ)/p4/split/%.s
$(BUILD)/p4.prg: $(P4_OBJ)
	$(CL65) -C $(OBJ)/p4/p4.cfg -m $(BUILD)/p4.map -Ln $(BUILD)/p4.lbl -o $@ $(P4_OBJ)

# phase 4 check on the C64: the test build replays the practice input in VICE, with a 16 MB REU (the VIC-II
# states are kept there); every P4_EVERY_C64-th tick's state must equal loomrt's
p4-check: $(BUILD)/p4.prg $(P3)/replay.bin $(BUILD)/loom.l64src $(P4)/ref.vic disks
	python3 tools/vice/p3.py --p4 $< $(P3)/replay.bin $(P3)/ref.trace $(BUILD)/loom.l64src $(P4)/vice $(P3_FRAMES) \
		$$(cat $(DISKS)/disks.list)
	python3 tools/p4/viccmp.py --subset $(P4)/ref.vic $(P4)/vice/c64.vic

# the same in pieces, a VICE each, all at once (tools/vice/p4par.py): the sprite rotation at each tick
# from the PC build; the split from the last full run's progress where there is one (P4_COSTS)
P4_COSTS ?= $(firstword $(wildcard $(P4)/par/costs.log $(P4)/full.log))
P4_ENGINE ?= $(wildcard $(P4)/engine.log)
$(P4)/rots.bin: $(P3)/p3host $(P3)/replay.bin $(BUILD)/loom.l64res
	P4_ROTS=$@ $(P3)/p3host $(BUILD)/loom.l64res $(P3)/replay.bin $(P4)/rots.trace >/dev/null
p4-check-par: $(BUILD)/p4.prg $(P4)/rots.bin $(P3)/replay.bin $(BUILD)/loom.l64src $(P4)/ref.vic disks
	python3 tools/vice/p4par.py $(if $(P4_COSTS),--costs $(P4_COSTS)) $(if $(P4_ENGINE),--engine $(P4_ENGINE)) $(P4)/rots.bin $(P4)/ref.vic $< \
		$(P3)/replay.bin $(P3)/ref.trace $(BUILD)/loom.l64src $(P4)/par $(P3_FRAMES) $$(cat $(DISKS)/disks.list)

# ---- whole playthroughs to the credits (LOOM64PLAYABLE.md step 6) ----
# full-host-check: both playthroughs on the PC (loomrt's trace and C64-mode VIC-II states every 10th tick, then
# loom64's engine and compose, tools/p4/fullhost.sh): about 15 s. full-check-practice, full-check-expert: the
# same on the C64, the test build in 16 pieces at once (tools/vice/p4par.py, about 75 min each with 8 cores);
# they need full-host-check's references first.
FULL := $(BUILD)/full
FULL_JOBS ?= 16
full-host-check: $(P3)/p3host $(BUILD)/loom.l64res
	sh tools/p4/fullhost.sh practice $(LOOMRT)/tests/play/practice.input 70160 $(FULL)/practice
	sh tools/p4/fullhost.sh expert $(LOOMRT)/tests/play/expert.input 70071 $(FULL)/expert
	for n in practice expert; do P4_ROTS=$(FULL)/$$n/rots.bin $(P3)/p3host $(BUILD)/loom.l64res $(FULL)/$$n/replay.bin \
		$(FULL)/$$n/rots.trace >/dev/null; done
full-check-%: $(BUILD)/p4.prg $(BUILD)/loom.l64src disks
	python3 tools/vice/p4par.py --jobs $(FULL_JOBS) $(FULL)/$*/rots.bin $(FULL)/$*/ref.vic $< $(FULL)/$*/replay.bin \
		$(FULL)/$*/ref.trace $(BUILD)/loom.l64src $(FULL)/$*/par $$(grep -c '^F ' $(FULL)/$*/ref.trace) $$(cat $(DISKS)/disks.list)
.PHONY: full-host-check

# ---- the game (LOOM64PLAYABLE.md step 1) ----
# The phase 4 build's engine and compose in the game's program (src/game): the display interrupt, the
# overlay banks loaded from disk 1 at the start (src/game/boot.s), a 2 MB REU. Two builds: game (to
# play) and gametest (-DGAME_REPLAY: input from a replay in the REU, tools/vice/game.py). Their disk 1 is
# the build's disk 1 with the game as its boot file "LOOM64" and the banks as "LOOM64.OVL".
GAME_EXTRA := src/game/overlays.extra
$(OBJ)/game/cc/compose.s: src/gfx/compose.c src/gfx/compose.h $(ENGINE_H)
	mkdir -p $(dir $@)
	$(CC65LINT) $<
	$(CC65) -DGAME -o $@ $<
$(OBJ)/game/cc/plat.s: src/p4/plat.c src/gfx/compose.h src/lib/res.h src/lib/reu.h
	mkdir -p $(dir $@)
	$(CC65LINT) $<
	$(CC65) -DGAME -o $@ $<
$(OBJ)/game/big.s: src/p4/big.s
	mkdir -p $(dir $@)
	(echo "GAME = 1"; cat $<) > $@
# (its 128 bytes of the REU: src/game/main.c LZ_COPY)
$(OBJ)/game/unlz.s: src/lib/unlz.s
	mkdir -p $(dir $@)
	(echo 'LZ_REU = $$1DFC00'; cat $<) > $@
# (the start-up's own: src/game/boot.s)
$(OBJ)/game/asm/unlzonce.o: src/lib/unlz.s
	mkdir -p $(dir $@)
	(echo 'LZ_ONCE = 1'; sed -e 's/"CODE"/"ONCE"/' -e 's/_unlz/_once_unlz/g' $<) > $(OBJ)/game/unlzonce.s
	ca65 -t c64 -o $@ $(OBJ)/game/unlzonce.s
$(OBJ)/game/asm/%.o: src/game/%.s
	mkdir -p $(dir $@)
	ca65 -t c64 -o $@ $<
# $(1): the build's name, $(2): main.c's flags
define GAME_BUILD
$$(OBJ)/$(1)/cc/main.s: src/game/main.c $$(ENGINE_H) src/gfx/compose.h src/lib/fastload.h src/lib/reu.h src/lib/res.h
	mkdir -p $$(dir $$@)
	$$(CC65LINT) $$<
	$$(CC65) -DGAME $(2) -o $$@ $$<
$(1)_S := $$(ENGINE_S) $$(OBJ)/game/cc/compose.s $$(OBJ)/$(1)/cc/main.s $$(OBJ)/p3/cc/res.s $$(OBJ)/p3/cc/resheap.s \
	$$(OBJ)/p3/cc/reu.s $$(OBJ)/game/cc/plat.s src/p4/apic.s src/p4/spx.s $$(OBJ)/game/big.s src/p4/paint.s src/p4/cenc.s src/p4/bmg.s \
	src/game/diskmsg.s $$(OBJ)/game/unlz.s
$$(OBJ)/$(1)/split/stubs.s: $$($(1)_S) $$(P4_OVL_PLAN) $$(GAME_EXTRA) cfg/p4.cfg.in tools/ovl/ovlsplit.py
	mkdir -p $$(OBJ)/$(1)/split
	python3 tools/ovl/ovlsplit.py $$(P4_OVL_PLAN),$$(GAME_EXTRA) cfg/p4.cfg.in $$(OBJ)/$(1)/$(1).cfg $$@ \
		$$(OBJ)/$(1)/split $$(P4_OVL_WINDOW) $$(P4_OVL_SIZE) $$(OVL_REU) $$($(1)_S)
$$(OBJ)/$(1)/split/%.s: $$(OBJ)/$(1)/split/stubs.s ;
$$(OBJ)/$(1)/split/%.o: $$(OBJ)/$(1)/split/%.s
	ca65 -t c64 -o $$@ $$<
.PRECIOUS: $$(OBJ)/$(1)/split/%.s
$(1)_OBJ := $$(addprefix $$(OBJ)/$(1)/split/,$$(notdir $$($(1)_S:.s=.o))) $$(OBJ)/$(1)/split/stubs.o $$(OBJ)/lib/ovl.o \
	$$(OBJ)/lib/rhfind.o $$(OBJ)/lib/heap.o $$(OBJ)/lib/crc16.o $$(OBJ)/lib/fastload.o \
	$$(OBJ)/p3/once/d1581bin.o $$(OBJ)/p3/once/flonce.o $$(OBJ)/p4/asm/iofont.o $$(OBJ)/p4/asm/spr.o \
	$$(OBJ)/p4/asm/disp.o $$(OBJ)/game/asm/irq.o $$(OBJ)/game/asm/boot.o \
	$$(OBJ)/game/asm/sid.o $$(OBJ)/game/asm/unlzonce.o
$$(BUILD)/$(1)/$(1).prg: $$($(1)_OBJ)
	mkdir -p $$(dir $$@)
	$$(CL65) -C $$(OBJ)/$(1)/$(1).cfg -m $$(BUILD)/$(1)/$(1).map -Ln $$(BUILD)/$(1)/$(1).lbl -o $$@ $$($(1)_OBJ)
$$(BUILD)/$(1)/loom64.ovl: $$(BUILD)/$(1)/$(1).prg $$(BUILD)/tools/ovlpack
	$$(BUILD)/tools/ovlpack $$<.ovl $$@
$$(BUILD)/$(1)/loom64-1.d81: $$(BUILD)/$(1)/$(1).prg $$(BUILD)/$(1)/loom64.ovl $$(DISKS)/disks.list
	cp $$(DISKS)/loom64-1.d81 $$@.tmp
	c1541 -attach $$@.tmp -delete loom64 -write $$(BUILD)/$(1)/$(1).prg loom64 -write $$(BUILD)/$(1)/loom64.ovl loom64.ovl >/dev/null
	mv $$@.tmp $$@
	@c1541 -attach $$@ -list | tail -4
endef
$(eval $(call GAME_BUILD,game,))
$(eval $(call GAME_BUILD,gametest,-DGAME_REPLAY))

GAME := $(BUILD)/game
game: $(GAME)/loom64-1.d81
	@echo "free heap: $$(python3 tools/p3/heapsize.py $(GAME)/game.map) bytes"
# the game in VICE: PAL, a 1581 with disk 1 (disk 2 in VICE's fliplist), a 2 MB REU, a joystick in port 2
# GAME_JOY: VICE's device for port 2 (1: the numeric keypad, 8 4 6 2 and 0 for fire; 2, 3: keysets; 4 on:
# a real joystick or pad)
GAME_JOY ?= 1
game-run: $(GAME)/loom64-1.d81
	x64sc -pal -drive8type 1581 -drive8truedrive -reu -reusize 2048 -joydev2 $(GAME_JOY) \
		-autostart $(GAME)/loom64-1.d81
# the check: the test build from its own disk 1, a replay of the practice input to GAME_TICKS. Its VIC-II
# state then must equal loomrt's (tools/p4/viccmp.py), and its screen in VICE loomrt's picture of that
# tick, pixel for pixel (tools/vice/cmpshot.py). The picture from a loomrt run that composes every tick
# once, as the game (and the VIC-II reference) do: the sprite rotation counts composes (--video makes
# --rgb-frames compose once a tick; --ppm alone composes only its tick).
# (a tick that composes both in loomrt, every 2nd, and in the game, every 3rd, without a motion skip and with the
# same shared sprite colours: its picture equals loomrt's; 151 (a click's own tick), 355 and 1495 do)
GAME_TICKS ?= 355
$(BUILD)/gametest/ref%.rgb: $(LOOMRT)/build/loomrun $(P3_INPUT) $(LOOMRT)/build/c64/loom.c64pak
	mkdir -p $(dir $@)
	$(LOOMRT)/build/loomrun $(DATA) --frames $$(($* + 1)) --input $(P3_INPUT) --sound adlib \
		--c64 $(LOOMRT)/build/c64/loom.c64pak --video /dev/null --rgb-frames $* $* $@ >/dev/null
game-check: $(BUILD)/gametest/loom64-1.d81 $(P3)/replay.bin $(BUILD)/gametest/ref$(GAME_TICKS).rgb $(P4)/refmotion.vic
	python3 tools/vice/game.py $(BUILD)/gametest/loom64-1.d81 $(P3)/replay.bin $(GAME_TICKS) \
		$(BUILD)/gametest/ref$(GAME_TICKS).rgb $(BUILD)/gametest/vice $(DISKS)/loom64-2.d81
	python3 tools/p4/viccmp.py --subset $(P4)/refmotion.vic $(BUILD)/gametest/vice/c64.vic
# the disk request (LOOM64PLAYABLE.md step 4): at tick 100 the drive is emptied and the game asks for its disk
# again; an empty drive and disk 2 are refused, then disk 1 goes in, and the run must still equal loomrt at tick
# 200 (picture and VIC-II state). The requests' screenshots: $(BUILD)/gametest/disk/ask-*.png
game-disk-check: $(BUILD)/gametest/loom64-1.d81 $(P3)/replay.bin $(BUILD)/gametest/ref200.rgb $(P4)/refmotion.vic
	DISKTEST=100 PEEK=_res_refused:1 python3 tools/vice/game.py $(BUILD)/gametest/loom64-1.d81 $(P3)/replay.bin 200 \
		$(BUILD)/gametest/ref200.rgb $(BUILD)/gametest/disk $(DISKS)/loom64-2.d81 | tee $(BUILD)/gametest/disk.log
	grep -q '^PEEK _res_refused 02$$' $(BUILD)/gametest/disk.log
	python3 tools/p4/viccmp.py --subset $(P4)/refmotion.vic $(BUILD)/gametest/disk/c64.vic
# a video of the test build playing the practice replay in VICE, frame by frame as the C64 shows it, with the SID
# sound (tools/vice/gamevideo.py): $(BUILD)/video/practice-vice-GAME_VIDEO_TICKS.mkv. The game runs at the real
# speed for the sound (about 1.5x the C64 time; GAME_VIDEO_OPTS=--no-sound: in warp, silent). Its last frame must
# equal loomrt's C64 picture of that tick (cmpshot: only at a tick that composes in both, as game-check's 355,
# 1495). GAME_VIDEO_REPLAY: the replay (the default reaches tick 7,100;
# a whole game: $(FULL)/practice/replay.bin from full-host-check, with GAME_VIDEO_TICKS=0)
GAME_VIDEO_TICKS ?= 1495
GAME_VIDEO_REPLAY ?= $(P3)/replay.bin
GAME_VIDEO_OPTS ?=
game-video: $(BUILD)/gametest/loom64-1.d81 $(GAME_VIDEO_REPLAY) $(BUILD)/gametest/ref$(GAME_VIDEO_TICKS).rgb
	python3 tools/vice/gamevideo.py $(BUILD)/gametest/loom64-1.d81 $(GAME_VIDEO_REPLAY) $(GAME_VIDEO_TICKS) \
		$(BUILD)/video/practice-vice-$(GAME_VIDEO_TICKS).mkv --disk $(DISKS)/loom64-2.d81 --input $(P3_INPUT) \
		--last $(BUILD)/video/practice-vice-$(GAME_VIDEO_TICKS)-last.ppm $(GAME_VIDEO_OPTS)
	(printf 'P6\n320 200\n255\n'; tail -c +7 $(BUILD)/gametest/ref$(GAME_VIDEO_TICKS).rgb | head -c 192000) \
		> $(BUILD)/video/ref$(GAME_VIDEO_TICKS).ppm
	python3 tools/vice/cmpshot.py $(BUILD)/video/practice-vice-$(GAME_VIDEO_TICKS)-last.ppm \
		$(BUILD)/video/ref$(GAME_VIDEO_TICKS).ppm $(BUILD)/video/diff$(GAME_VIDEO_TICKS).ppm
.PHONY: game game-run game-check game-disk-check game-video
