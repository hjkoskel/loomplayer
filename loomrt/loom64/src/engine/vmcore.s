; loom64: the script interpreter's loop and its most run opcodes in 6502 assembly (the C64 builds; the
; PC build runs src/engine/vm.c executeScript). The same as vm.c's executeScript and opcodes.c's
; handlers: each opcode's byte is fetched as fetchScriptByte does, its slot marked as run (didexec),
; then one of these handlers runs it, or the C table (executeOpcode) does:
;   breakHere, jumpRelative, equalZero, notEqualZero, isEqual, isNotEqual, isGreater, isGreaterEqual,
;   isLess, isLessEqual, move, increment, decrement, wait (for a message, for an actor's walk),
;   isScriptRunning, isSoundRunning (its answer from C: sound_is_running), getRandomNr (loop.c rng_next:
;   the generator's step and its number here, then hook_random), and two odd opcodes, getActorWalkBox
;   and ifClassOfIs (object.c getClass's bits) (about 95% of them).
; A handler only reads until it knows it can finish: an operand it does not take (an indexed variable,
; a timer kept in 32 bits, a variable number out of range, a local without a script, a value that
; would leave 16 bits, the script's end) sends the opcode to its C handler, with G.pc just after the
; opcode's byte as C's loop leaves it; nothing was written then, so C does all of it, its errors too.
; Written as cc65 writes a module: tools/ovl/ovlsplit.py puts _executeScript in its bank (the
; overlay plan's, executeOpcode's), so the C handlers' calls go through their stubs. GPLv2+.
	.autoimport	on
	.importzp	ptr1, ptr2, ptr3, ptr4, tmp1, tmp2, tmp3, tmp4, sreg, regsave
	.import		_G
	.import		_executeOpcode
	.import		_fetchScriptByte
	.import		_sound_is_running
	.import		_hook_random
	.export		_executeScript

; the Engine's fields (cc65's layout; checked in vm.c: vmcore_offsets)
G_SLOT		= _G + $0000	; ScriptSlot slot[16]: 18 bytes each
SLOT_DIDEXEC	= 15		; (u16 offs at 0)
G_LOCALVAR	= _G + $0120	; s16 localvar[16][16]
G_CUR		= _G + $0382	; u8 currentScript (0xFF: none)
G_ORG		= _G + $0383	; const u8 *scriptOrg
G_ORGSIZE	= _G + $0385	; u16 scriptOrgSize
G_PC		= _G + $0387	; u16 pc
G_OPCODE	= _G + $0389	; u8 opcode
G_RESVAR	= _G + $038A	; u16 resultVarNumber
G_VARS		= _G + $038C	; s16 vars[256]
G_FATAL		= _G + $264B	; u8 fatal
G_SEED		= _G + $2642	; u32 randSeed
G_CLASSDATA	= _G + $09F0	; u8 classData[1000]: classes 1-4, 8 as bits 0-3, 7; 24 as bit 4
G_ACTORCLASS	= _G + $0DD8	; u8 actorClass[13]: classes 17-23 as bits 0-6
G_NUMOBJ	= _G + $0DE5	; u16 numGlobalObjects
VAR_TMR_1	= 11		; the timers kept in 32 bits (vm.c timer_slot): C's
VAR_TMR_2	= 12
VAR_TMR_3	= 13
VAR_TIMER_TOTAL	= 47
VAR_HAVE_MSG	= 3
G_ACTORS	= _G + $13F7	; Actor actors[13]: 181 bytes each
ACTOR_MOVING	= 19
ACTOR_WALKBOX	= 21
NUM_ACTORS	= 13
SLOT_NUMBER	= 6		; (ScriptSlot: u16 number, u8 status, where)
SLOT_STATUS	= 10
SLOT_WHERE	= 11
WIO_GLOBAL	= 2
WIO_LOCAL	= 3

P	= ptr1		; the opcode's byte: scriptOrg + pc
VA	= ptr2		; a local variable's address
AV	= ptr3		; value a (s16)
BV	= ptr4		; value b (s16); a jump's offset
VN	= sreg		; a variable's number
RV	= regsave	; the result variable's number
SP0	= regsave+2	; the 6502 stack at the opcode's start (to leave a handler from a subroutine)
LIM	= tmp1		; the bytes of the script from P on (at most 255)
OP	= tmp2		; the opcode
T	= tmp3
YS	= tmp4		; (y kept)

.segment	"CODE"

.proc	_executeScript: near

loop:	lda	G_CUR		; while (currentScript != 0xFF && !fatal)
	cmp	#$ff
	beq	done
	lda	G_FATAL
	beq	fetch
done:	rts

fetch:	lda	G_ORG		; fetchScriptByte's checks: else C's (its error)
	ora	G_ORG+1
	beq	cfetch
	sec			; LIM = scriptOrgSize - pc, at most 255
	lda	G_ORGSIZE
	sbc	G_PC
	tax
	lda	G_ORGSIZE+1
	sbc	G_PC+1
	bcc	cfetch
	bne	far
	txa
	beq	cfetch
	bne	lim
far:	ldx	#$ff
lim:	stx	LIM
	clc
	lda	G_ORG
	adc	G_PC
	sta	P
	lda	G_ORG+1
	adc	G_PC+1
	sta	P+1
	ldy	#0
	lda	(P),y
	sta	G_OPCODE
	sta	OP
	inc	G_PC
	bne	:+
	inc	G_PC+1
:	jsr	didexec
	tsx
	stx	SP0
	lda	OP		; its handler (0: C's; the even opcodes by hidx, two odd ones at odd)
	lsr
	bcs	odd
	tax
	ldy	hidx,x
	beq	toC
	lda	hhi-1,y
	pha
	lda	hlo-1,y
	pha
	ldy	#1		; (the operands from P + 1)
	rts
odd:	ldy	#1
	lda	OP
	and	#$7f
	cmp	#$1D
	bne	:+
	jmp	h_icls
:	cmp	#$7B
	bne	toC
	jmp	h_wbox

cfetch:	jsr	_fetchScriptByte
	sta	G_OPCODE
	sta	OP
	jsr	didexec
toC:	lda	OP		; executeOpcode(opcode): G.pc after the opcode's byte (G.opcode it: ifClassOfIs
	sta	G_OPCODE	; changes it)
	jsr	_executeOpcode
	jmp	loop

; a handler that cannot finish: the 6502 stack as at the opcode's start, then C's handler
bail:	ldx	SP0
	txs
	jmp	toC

; slot[currentScript].didexec = 1 (none if no script: vm_fatal leaves 0xFF)
didexec:
	jsr	slotx
	bcs	:+
	lda	#1
	bcc	dx
:	rts
dx:	cpy	#0
	bne	:+
	sta	G_SLOT+SLOT_DIDEXEC,x
	rts
:	sta	G_SLOT+256+SLOT_DIDEXEC,x
	rts
; x, y: slot[currentScript]'s offset (low byte, 0/1 high); C set if no script
slotx:	lda	G_CUR
	cmp	#$ff
	bcs	sx9
	asl			; * 18 = * 16 + * 2
	sta	T
	asl
	asl
	asl
	clc
	adc	T
	tax
	ldy	#0
	bcc	:+
	iny
:	clc
sx9:	rts

; --- operands: y the next byte's index from P ---
; A = the next byte
fb:	cpy	LIM
	bcs	bail
	lda	(P),y
	iny
	rts
; A (low), x (high) = the next word
fw:	jsr	fb
	pha
	jsr	fb
	tax
	pla
	rts

; AV = the variable whose number is the next word (vm_read_var)
rdw:	jsr	fw
; AV = variable A (low), x (high)
rdv:	sta	VN
	stx	VN+1
	txa
	and	#$20		; indexed: C's
	bne	bail
	txa
	and	#$f0
	bne	rnp
	txa			; a variable: below 256 and not a timer
	bne	bail
	lda	VN
	jsr	timer
	beq	bail
	asl
	tax
	bcs	:+
	lda	G_VARS,x
	sta	AV
	lda	G_VARS+1,x
	sta	AV+1
	rts
:	lda	G_VARS+256,x
	sta	AV
	lda	G_VARS+257,x
	sta	AV+1
	rts
rnp:	txa
	bmi	rbit
	and	#$40
	beq	bail2
	jsr	local		; a script local
	sty	YS
	ldy	#0
	lda	(VA),y
	sta	AV
	iny
	lda	(VA),y
	sta	AV+1
	ldy	YS
	rts
rbit:	jsr	bitvar		; a bit: 0 or 1
	sty	YS
	ldy	#0
	and	(VA),y
	beq	:+
	lda	#1
:	ldy	YS
	sta	AV
	lda	#0
	sta	AV+1
	rts
bail2:	jmp	bail

; Z set if variable A is a timer (A kept)
timer:	cmp	#VAR_TMR_1
	beq	:+
	cmp	#VAR_TMR_2
	beq	:+
	cmp	#VAR_TMR_3
	beq	:+
	cmp	#VAR_TIMER_TOTAL
:	rts

; bit variable VN (C: (VN >> 4) & 0xFF its variable, VN & 15 its bit): VA = the address of its bit's
; byte in G.vars, A = the bit's mask there; T = the variable's number (y kept)
bitvar:	lda	VN
	lsr
	lsr
	lsr
	lsr
	sta	T
	lda	VN+1
	asl
	asl
	asl
	asl
	ora	T
	sta	T
	asl			; VA = G_VARS + 2 * var (+ 1: bits 8-15)
	sta	VA
	lda	#0
	rol
	sta	VA+1
	lda	VN
	and	#8
	beq	:+
	inc	VA		; (2 * var is even: no carry)
:	clc
	lda	VA
	adc	#<G_VARS
	sta	VA
	lda	VA+1
	adc	#>G_VARS
	sta	VA+1
	lda	VN
	and	#7
	sty	YS
	tay
	lda	bits,y
	ldy	YS
	rts

; VA = &localvar[currentScript][VN & 0xFFF] (C's if none, or out of range)
local:	lda	VN+1
	and	#$0f
	bne	bail3
	lda	VN
	cmp	#16
	bcs	bail3
	asl
	sta	T
	lda	G_CUR
	cmp	#$ff
	beq	bail3
	lsr			; * 32: high byte cur >> 3, low (cur << 5) | idx * 2
	lsr
	lsr
	sta	VA+1
	lda	G_CUR
	asl
	asl
	asl
	asl
	asl
	ora	T
	clc
	adc	#<G_LOCALVAR
	sta	VA
	lda	VA+1
	adc	#>G_LOCALVAR
	sta	VA+1
	rts
bail3:	jmp	bail

; variable RV = AV (setResult: a variable, a bit, a local; else C's)
wr:	lda	RV+1
	and	#$20
	bne	bail3
	lda	RV+1
	and	#$f0
	bne	wnp
	lda	RV+1
	bne	bail3
	lda	RV
	jsr	timer
	beq	bail3
	asl
	tax
	bcs	:+
	lda	AV
	sta	G_VARS,x
	lda	AV+1
	sta	G_VARS+1,x
	rts
:	lda	AV
	sta	G_VARS+256,x
	lda	AV+1
	sta	G_VARS+257,x
	rts
wnp:	lda	RV
	sta	VN
	lda	RV+1
	sta	VN+1
	bmi	wbit
	and	#$40
	beq	bail3
	jsr	local
	sty	YS
	ldy	#0
	lda	AV
	sta	(VA),y
	iny
	lda	AV+1
	sta	(VA),y
	ldy	YS
	rts
wbit:	jsr	bitvar		; (a timer's bits: C's)
	sta	BV
	lda	T
	jsr	timer
	beq	bail3
	sty	YS
	ldy	#0
	lda	AV
	ora	AV+1
	beq	:+
	lda	BV		; set
	ora	(VA),y
	sta	(VA),y
	ldy	YS
	rts
:	lda	BV		; clear
	eor	#$ff
	and	(VA),y
	sta	(VA),y
	ldy	YS
	rts

; the result variable from the next word (getResultPos; indexed: C's)
resvar:	jsr	fw
	sta	RV
	stx	RV+1
	txa
	and	#$20
	bne	bail5
	rts
bail5:	jmp	bail

; G.pc after the bytes read (y of them from P; G.pc is already P + 1)
commit:	dey
	tya
	clc
	adc	G_PC
	sta	G_PC
	bcc	:+
	inc	G_PC+1
:	rts
; jumpRelative(cond), the offset in BV: G.pc after it, plus the offset if C clear (cond false)
jump:	php
	jsr	commit
	plp
	bcs	:+
	clc
	lda	G_PC
	adc	BV
	sta	G_PC
	lda	G_PC+1
	adc	BV+1
	sta	G_PC+1
:	jmp	loop

; --- the handlers ---
h_wait:	jsr	fb		; wait: its sub-opcode (G.opcode then), kept in BV
	sta	BV
	and	#$1f
	cmp	#2
	beq	wmsg
	cmp	#1
	bne	bail6
	lda	BV		; for an actor's walk: derefActorSafe(BYTE(PARAM_1)) and it moves
	bpl	:+
	jsr	rdw
	jmp	wact
:	jsr	fb
	sta	AV
	lda	#0
	sta	AV+1
wact:	lda	AV+1		; (not an actor: no wait)
	bne	nowait
	ldx	AV
	cpx	#NUM_ACTORS
	bcs	nowait
	lda	actlo,x
	sta	VA
	lda	acthi,x
	sta	VA+1
	sty	YS
	ldy	#0
	lda	(VA),y
	ldy	YS
	tax
	bne	dowait
	beq	nowait
wmsg:	lda	G_VARS+2*VAR_HAVE_MSG ; for a message: VAR(VAR_HAVE_MSG)
	ora	G_VARS+2*VAR_HAVE_MSG+1
	bne	dowait
nowait:	lda	BV
	sta	G_OPCODE
	jsr	commit
	jmp	loop
dowait:	lda	BV		; G.pc = the opcode's place, breakHere
	sta	G_OPCODE
	lda	G_PC
	bne	:+
	dec	G_PC+1
:	dec	G_PC
	jmp	h_break
bail6:	jmp	bail

h_iscr:	jsr	resvar		; isScriptRunning: getResultPos; setResult(isScriptRunning(BYTE(PARAM_1)))
	jsr	byte1
	lda	#<G_SLOT	; any slot of that number, a global or local script's, not dead
	sta	VA
	lda	#>G_SLOT
	sta	VA+1
	lda	#16
	sta	T
	sty	YS
isl:	ldy	#SLOT_NUMBER
	lda	(VA),y
	cmp	AV
	bne	isn
	iny
	lda	(VA),y
	cmp	AV+1
	bne	isn
	ldy	#SLOT_STATUS
	lda	(VA),y
	beq	isn
	iny
	lda	(VA),y
	cmp	#WIO_GLOBAL
	beq	isy
	cmp	#WIO_LOCAL
	beq	isy
isn:	clc
	lda	VA
	adc	#18
	sta	VA
	bcc	:+
	inc	VA+1
:	dec	T
	bne	isl
	lda	#0
	beq	is9
isy:	lda	#1
is9:	ldy	YS
	sta	AV
	lda	#0
	sta	AV+1
	jmp	setres

h_isnd:	jsr	resvar		; isSoundRunning: getResultPos; snd = BYTE(PARAM_1); setResult(snd ? its answer
	lda	RV+1		; : 0). The answer is C's (sound_is_running, its hooks): only for a result
	bne	bail6		; variable stored here as it is (nothing may go to C's handler after it)
	lda	RV
	jsr	timer
	beq	bail6
	jsr	byte1
	lda	AV
	ora	AV+1
	bne	:+
	jmp	setres		; (0: no sound)
:	tya			; (y, RV over the call)
	pha
	lda	RV
	pha
	lda	AV
	jsr	_sound_is_running
	sta	AV
	lda	#0
	sta	AV+1
	pla
	sta	RV
	lda	#0
	sta	RV+1
	pla
	tay
	jmp	setres

; getRandomNr: getResultPos; setResult(getRandomNr(BYTE(PARAM_1))): rng_next (loop.c: the step, then
; (u32)(randSeed * 0xDEADBF03) % ((u32)max + 1)), then hook_random(max, it). Only for a result variable
; wr can store (wrchk): nothing may go to C's handler once the generator has stepped.
h_rand:	jsr	resvar
	jsr	wrchk
	jsr	byte1		; AV = max
	sty	YS
	lda	AV
	ldx	AV+1
	jsr	pushax		; (hook_random's first argument)
	; the step: s ^= s >> 13; s ^= s << 21; s ^= s >> 11 (P, P+1, VA: the shifted bytes)
	ldx	#5		; s >> 13
	jsr	rx3
	lda	G_SEED		; s << 21: (s1 s0) << 5 into bytes 2, 3
	sta	P
	lda	G_SEED+1
	sta	P+1
	ldx	#5
:	asl	P
	rol	P+1
	dex
	bne	:-
	lda	G_SEED+2
	eor	P
	sta	G_SEED+2
	lda	G_SEED+3
	eor	P+1
	sta	G_SEED+3
	ldx	#3		; s >> 11
	jsr	rx3
	; p = s * $DEADBF03 (its low 32 bits: P, P+1, VA, VA+1), the constant's bits high first
	lda	#0
	sta	P
	sta	P+1
	sta	VA
	sta	VA+1
	tax
rmb:	lda	kmul,x
	sta	T
	lda	#8
	sta	LIM
rmi:	asl	P
	rol	P+1
	rol	VA
	rol	VA+1
	asl	T
	bcc	rmn
	clc
	lda	P
	adc	G_SEED
	sta	P
	lda	P+1
	adc	G_SEED+1
	sta	P+1
	lda	VA
	adc	G_SEED+2
	sta	VA
	lda	VA+1
	adc	G_SEED+3
	sta	VA+1
rmn:	dec	LIM
	bne	rmi
	inx
	cpx	#4
	bne	rmb
	; p % d, d = max + 1 (17 bits: OP, LIM, VN+1); the remainder in BV, BV+1, VN
	clc
	lda	AV
	adc	#1
	sta	OP
	lda	AV+1
	adc	#0
	sta	LIM
	lda	#0
	rol	a
	sta	VN+1
	lda	#0
	sta	BV
	sta	BV+1
	sta	VN
	ldx	#32
rd1:	asl	P
	rol	P+1
	rol	VA
	rol	VA+1
	rol	BV
	rol	BV+1
	rol	VN
	sec
	lda	BV
	sbc	OP
	sta	T
	lda	BV+1
	sbc	LIM
	tay
	lda	VN
	sbc	VN+1
	bcc	rd2
	sta	VN
	sty	BV+1
	lda	T
	sta	BV
rd2:	dex
	bne	rd1
	ldy	YS
	lda	BV
	sta	AV
	lda	BV+1
	sta	AV+1
	lda	RV		; setResult (no bail: checked above), G.pc, then the hook
	sta	G_RESVAR
	lda	RV+1
	sta	G_RESVAR+1
	jsr	wr
	jsr	commit
	lda	AV
	ldx	AV+1
	jsr	_hook_random
	jmp	loop
; bail as wr would for variable RV (its checks, nothing written): for a handler that may not go to C
; once it has changed something
wrchk:	lda	RV+1
	and	#$f0
	bne	wck1
	lda	RV+1
	bne	bail9
	lda	RV
	jsr	timer
	beq	bail9
	rts
wck1:	lda	RV
	sta	VN
	lda	RV+1
	sta	VN+1
	bmi	wck2
	and	#$40
	beq	bail9
	jmp	local
wck2:	jsr	bitvar
	lda	T
	jsr	timer
	beq	bail9
	rts
bail9:	jmp	bail
; s ^= s >> (8 + x): (s3 s2 s1) >> x into P, P+1, VA, then into bytes 0-2
rx3:	lda	G_SEED+3
	sta	VA
	lda	G_SEED+2
	sta	P+1
	lda	G_SEED+1
	sta	P
:	lsr	VA
	ror	P+1
	ror	P
	dex
	bne	:-
	lda	G_SEED
	eor	P
	sta	G_SEED
	lda	G_SEED+1
	eor	P+1
	sta	G_SEED+1
	lda	G_SEED+2
	eor	VA
	sta	G_SEED+2
	rts
kmul:	.byte	$DE, $AD, $BF, $03

; AV = BYTE(PARAM_1) (the opcode's): the variable, or the next byte
byte1:	lda	OP
	bpl	:+
	jmp	rdw
:	jsr	fb
	sta	AV
	lda	#0
	sta	AV+1
	rts

h_break:			; breakHere: slot[cur].offs = pc; no script runs
	jsr	slotx
	lda	G_PC
	cpy	#0
	bne	:+
	sta	G_SLOT,x
	lda	G_PC+1
	sta	G_SLOT+1,x
	jmp	hb9
:	sta	G_SLOT+256,x
	lda	G_PC+1
	sta	G_SLOT+257,x
hb9:	lda	#$ff
	sta	G_CUR
	jmp	loop

h_jump:	jsr	fw		; jumpRelative
	sta	BV
	stx	BV+1
	clc
	jmp	jump

h_eqz:	jsr	rdw		; equalZero: jumpRelative(a == 0)
	jsr	fw
	sta	BV
	stx	BV+1
	lda	AV
	ora	AV+1
	cmp	#1		; (C set: a != 0, the condition false)
	bcc	:+
	clc
	jmp	jump
:	sec
	jmp	jump
h_nez:	jsr	rdw		; notEqualZero: jumpRelative(a != 0)
	jsr	fw
	sta	BV
	stx	BV+1
	lda	AV
	ora	AV+1
	cmp	#1
	jmp	jump		; (C set: a != 0, the condition true)

; the comparisons: a = the variable, b = the variable or word (PARAM_1), jumpRelative(b R a); T the
; relations that make the condition true (1: b < a, 2: b == a, 4: b > a)
h_ieq:	lda	#2
	bne	compare
h_ine:	lda	#5
	bne	compare
h_igt:	lda	#4
	bne	compare
h_ige:	lda	#6
	bne	compare
h_ilt:	lda	#1
	bne	compare
h_ile:	lda	#3
compare: pha
	jsr	rdw		; a
	lda	AV
	pha
	lda	AV+1
	pha
	lda	OP
	bpl	:+
	jsr	rdw		; b, a variable
	jmp	cmp2
:	jsr	fw		; b, a word
	sta	AV
	stx	AV+1
cmp2:	jsr	fw		; the offset
	sta	BV
	stx	BV+1
	pla			; AV = b; T = a's high, VN = a's low
	sta	T
	pla
	sta	VN
	lda	AV		; b - a, signed
	cmp	VN
	bne	ne
	lda	AV+1
	cmp	T
	bne	ne
	lda	#2		; b == a
	bne	rel
ne:	lda	AV
	sec
	sbc	VN
	lda	AV+1
	sbc	T
	bvc	:+
	eor	#$80
:	bmi	lt
	lda	#4		; b > a
	bne	rel
lt:	lda	#1
rel:	sta	T
	pla
	and	T
	cmp	#1		; (C set: true)
	jmp	jump

h_move:	jsr	resvar		; move: getResultPos, setResult(the variable or word)
	lda	OP
	bpl	:+
	jsr	rdw
	jmp	setres
:	jsr	fw
	sta	AV
	stx	AV+1
setres:	lda	RV
	sta	G_RESVAR
	lda	RV+1
	sta	G_RESVAR+1
	jsr	wr
	jsr	commit
	jmp	loop

h_inc:				; increment ($46), decrement ($C6): setResult(the variable +/- 1): leaving
	jsr	resvar		; 16 bits, C's
	lda	RV
	ldx	RV+1
	jsr	rdv
	ldx	#1		; + 1, or + $FFFF
	lda	#0
	bit	OP
	bpl	:+
	ldx	#$ff
	txa
:	sta	T
	clc
	txa
	adc	AV
	sta	AV
	lda	T
	adc	AV+1
	sta	AV+1
	bvs	bail4
	jmp	setres
bail4:	jmp	bail

; getActorWalkBox ($7B, $FB): getResultPos; setResult(derefActor(BYTE(PARAM_1))->walkbox) (not an actor:
; C's, derefActor's error)
h_wbox:	jsr	resvar
	jsr	byte1
	ldx	AV
	lda	AV+1
	bne	bail8
	cpx	#NUM_ACTORS
	bcs	bail8
	lda	actlo,x
	sta	VA
	lda	acthi,x
	sta	VA+1
	sty	YS
	ldy	#ACTOR_WALKBOX - ACTOR_MOVING
	lda	(VA),y
	ldy	YS
	sta	AV		; (AV+1 is 0)
	jmp	setres
bail8:	jmp	bail

; ifClassOfIs ($1D, $9D): obj = WORD(PARAM_1); for each class word up to $FF (G.opcode each sub-opcode,
; PARAM_1 its): b = getClass(obj, cls), the condition false if b is not cls's bit 7; jumpRelative(cond).
; An object out of range or a class not 1-32: C's (getClass's error). BV = &classData[obj] in the loop,
; RV+1 the actor (obj < 13, else $FF), RV the condition.
h_icls:	jsr	word1
	lda	AV		; (u16) obj < numGlobalObjects
	cmp	G_NUMOBJ
	lda	AV+1
	sbc	G_NUMOBJ+1
	bcs	bail8
	clc
	lda	AV
	adc	#<G_CLASSDATA
	sta	BV
	lda	AV+1
	adc	#>G_CLASSDATA
	sta	BV+1
	ldx	#$ff
	lda	AV+1
	bne	:+
	lda	AV
	cmp	#NUM_ACTORS
	bcs	:+
	tax
:	stx	RV+1
	lda	#1
	sta	RV
icl:	jsr	fb
	sta	G_OPCODE
	cmp	#$ff
	beq	ice
	jsr	word1		; cls
	lda	AV
	and	#$7f
	beq	bail8
	cmp	#33
	bcs	bail8
	cmp	#29		; remap_class: 29-32 to 18, 19, 23, 24
	bcc	:+
	tax
	lda	remap-29,x
:	cmp	#24		; class_bit: 24 is classData's bit 4
	beq	ic24
	cmp	#5		; 1-4, 8: classData's bit cls - 1
	bcc	icd
	cmp	#8
	beq	icd
	cmp	#17		; 17-23 of an actor: actorClass's bit cls - 17 (else none: 0)
	bcc	icn0
	cmp	#24
	bcs	icn0
	ldx	RV+1
	bmi	icn0
	sec
	sbc	#17
	tax
	lda	bits,x
	ldx	RV+1
	and	G_ACTORCLASS,x
	jmp	icb
ic24:	lda	#5
icd:	tax
	lda	bits-1,x
	sty	YS
	ldy	#0
	and	(BV),y
	ldy	YS
	cmp	#0		; (Z from the bit, not from ldy)
icb:	beq	icn
	lda	#$80
	bne	icn
icn0:	lda	#0
icn:	eor	AV		; (b == 0: A = 0) bit 7 set: b is not cls's bit 7
	bpl	icl
	lda	#0
	sta	RV
	beq	icl
ice:	jsr	fw		; the offset
	sta	BV
	stx	BV+1
	lda	RV
	lsr			; (C: the condition)
	jmp	jump
remap:	.byte	18, 19, 23, 24
; AV = WORD(PARAM_1) of G.opcode (the opcode's, or ifClassOfIs's sub-opcode's): the variable, or the next word
word1:	lda	G_OPCODE
	bpl	:+
	jmp	rdw
:	jsr	fw
	sta	AV
	stx	AV+1
	rts

bits:	.byte	1, 2, 4, 8, 16, 32, 64, 128

; each opcode's handler (its number in hlo/hhi, 0: C's)
H_BREAK	= 1
H_JUMP	= 2
H_EQZ	= 3
H_NEZ	= 4
H_IEQ	= 5
H_INE	= 6
H_IGT	= 7
H_IGE	= 8
H_ILT	= 9
H_ILE	= 10
H_MOVE	= 11
H_INC	= 12		; (and decrement)
H_WAIT	= 13
H_ISCR	= 14
H_ISND	= 15
H_RAND	= 16
hlo:	.byte	<(h_break-1), <(h_jump-1), <(h_eqz-1), <(h_nez-1), <(h_ieq-1), <(h_ine-1), <(h_igt-1)
	.byte	<(h_ige-1), <(h_ilt-1), <(h_ile-1), <(h_move-1), <(h_inc-1), <(h_wait-1), <(h_iscr-1)
	.byte	<(h_isnd-1), <(h_rand-1)
hhi:	.byte	>(h_break-1), >(h_jump-1), >(h_eqz-1), >(h_nez-1), >(h_ieq-1), >(h_ine-1), >(h_igt-1)
	.byte	>(h_ige-1), >(h_ilt-1), >(h_ile-1), >(h_move-1), >(h_inc-1), >(h_wait-1), >(h_iscr-1)
	.byte	>(h_isnd-1), >(h_rand-1)
; each actor's moving flag
actlo:
	.repeat	13, k		; (NUM_ACTORS)
	.byte	<(G_ACTORS + k * 181 + ACTOR_MOVING)
	.endrepeat
acthi:
	.repeat	13, k		; (NUM_ACTORS)
	.byte	>(G_ACTORS + k * 181 + ACTOR_MOVING)
	.endrepeat
hidx:				; (by opcode / 2: the odd ones are C's)
	.repeat	128, half
	op	.set	half * 2
	.if	op = $80
	.byte	H_BREAK
	.elseif	op = $18
	.byte	H_JUMP
	.elseif	op = $28
	.byte	H_EQZ
	.elseif	op = $A8
	.byte	H_NEZ
	.elseif	op = $48 .or op = $C8
	.byte	H_IEQ
	.elseif	op = $08 .or op = $88
	.byte	H_INE
	.elseif	op = $78 .or op = $F8
	.byte	H_IGT
	.elseif	op = $04 .or op = $84
	.byte	H_IGE
	.elseif	op = $44 .or op = $C4
	.byte	H_ILT
	.elseif	op = $38 .or op = $B8
	.byte	H_ILE
	.elseif	op = $1A .or op = $9A
	.byte	H_MOVE
	.elseif	op = $46
	.byte	H_INC
	.elseif	op = $C6
	.byte	H_INC
	.elseif	op = $AE
	.byte	H_WAIT
	.elseif	op = $68 .or op = $E8
	.byte	H_ISCR
	.elseif	op = $7C .or op = $FC
	.byte	H_ISND
	.elseif	op = $16 .or op = $96
	.byte	H_RAND
	.else
	.byte	0
	.endif
	.endrepeat

.endproc
