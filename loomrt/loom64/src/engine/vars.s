; loom64: the script's bytes and variables for the opcodes in C (vm.c, opcodes.c, whose C does the same on the
; PC build; vmcore.s has its own). Resident (setResult apart): each was a call into another bank and back, one or
; more an operand. The rare cases (an indexed variable, an error, a value over 16 bits) go to vm.c's C. GPLv2+.
;   u8 fetchScriptByte(void); u16 fetchScriptWord(void)
;   vint vm_read_var(u16 var); vint var_value(u8 var)
;   void setResult(vint value): variable G.resultVarNumber = value
;   u8 newDirToOldDir(int dir): 71-109 1, 110-251 2, 252-289 0, else 3

	.autoimport	on		; (the split's names of functions in banks)
	.importzp	ptr1, ptr2, tmp1, tmp2, tmp3, sreg
	.import		_G
	.import		pushax
	.import		axlong
	.export		_fetchScriptByte
	.export		_fetchScriptWord
	.export		_vm_read_var
	.export		_var_value
	.export		_setResult
	.export		_newDirToOldDir

; the Engine's fields (cc65's layout; checked in vm.c: vmcore_offsets)
G_LOCALVAR	= _G + $0120	; s16 localvar[16][16]
G_CUR		= _G + $0382	; u8 currentScript ($FF: none)
G_ORG		= _G + $0383	; const u8 *scriptOrg
G_ORGSIZE	= _G + $0385	; u16 scriptOrgSize
G_PC		= _G + $0387	; u16 pc
G_RESVAR	= _G + $038A	; u16 resultVarNumber
G_VARS		= _G + $038C	; s16 vars[256]
G_TIMERS	= _G + $058C	; s32 timers[4]: variables 11, 12, 13, 47 in full
G_FATAL		= _G + $264B	; u8 fatal
F_SCRIPT_BOUNDS	= 1		; (fatal.h; checked in vm.c)

.segment	"CODE"

.proc	_fetchScriptWord: near

	jsr	_fetchScriptByte
	pha
	jsr	_fetchScriptByte
	tax
	pla
	rts

.endproc

.segment	"CODE"

.proc	_fetchScriptByte: near

	lda	G_FATAL
	bne	bad
	lda	G_ORG
	ora	G_ORG+1
	beq	bad
	lda	G_PC
	cmp	G_ORGSIZE
	lda	G_PC+1
	sbc	G_ORGSIZE+1
	bcs	bad
	lda	G_ORG
	sta	ptr1
	clc
	lda	G_ORG+1
	adc	G_PC+1
	sta	ptr1+1
	ldy	G_PC
	inc	G_PC
	bne	nc
	inc	G_PC+1
nc:	ldx	#0
	lda	(ptr1),y
	rts
bad:	lda	#F_SCRIPT_BOUNDS
	ldx	#0
	jsr	_vm_fatal
	lda	#$FF
	ldx	#0
	rts

.endproc

.segment	"CODE"

.proc	_vm_read_var: near

	sta	tmp1
	stx	tmp2
	txa
	beq	plain
	bmi	bit15
	and	#$60		; (indexed, or neither a bit nor a local: C's)
	cmp	#$40
	bne	slow
	jsr	_local_at
	bcs	slow
	iny
	lda	(ptr1),y
	tax
	dey
	lda	(ptr1),y
	jmp	axlong
plain:	lda	tmp1
	jmp	_var_value
bit15:	and	#$20
	bne	slow
	lda	tmp2		; a bit: variable (var >> 4) & $FF, bit var & 15
	asl	a
	asl	a
	asl	a
	asl	a
	sta	tmp3
	lda	tmp1
	lsr	a
	lsr	a
	lsr	a
	lsr	a
	ora	tmp3
	jsr	_var_at
	lda	tmp1
	and	#7
	tax
	lda	tmp1
	and	#8
	beq	low
	iny
low:	lda	(ptr1),y
sh:	dex
	bmi	got
	lsr	a
	bpl	sh		; (always)
got:	and	#1
	ldx	#0
	stx	sreg
	stx	sreg+1
	rts
slow:	lda	tmp1
	ldx	tmp2
	jmp	_vm_read_slow

.endproc

; ptr1, y = &G.vars[A] (its low byte)
.segment	"CODE"

.proc	_var_at: near

	ldx	#>G_VARS
	asl	a
	tay
	bcc	c0
	inx
c0:	stx	ptr1+1
	lda	#<G_VARS
	sta	ptr1
	rts

.endproc

; ptr1, y = &G.localvar[G.currentScript][number tmp1/tmp2 & $FFF]; carry set: no script, or out of range
.segment	"CODE"

.proc	_local_at: near

	lda	tmp2
	and	#$0F
	bne	no
	lda	tmp1
	cmp	#16
	bcs	no2
	asl	a
	tay
	lda	G_CUR		; (16 scripts of 32 bytes)
	cmp	#16
	bcs	no2
	asl	a
	asl	a
	asl	a
	asl	a
	ldx	#>G_LOCALVAR
	asl	a
	bcc	c0
	inx
	clc
c0:	adc	#<G_LOCALVAR
	sta	ptr1
	bcc	c1
	inx
	clc
c1:	stx	ptr1+1
	rts
no:	sec
no2:	rts

.endproc

.segment	"CODE"

.proc	_var_value: near

	cmp	#47
	beq	t3
	cmp	#11
	bcc	var
	cmp	#14
	bcs	var
	sbc	#10		; (carry clear: less 11)
	.byte	$2C		; (bit: skips the lda)
t3:	lda	#3
	asl	a
	asl	a
	tay
	lda	G_TIMERS+3,y
	sta	sreg+1
	lda	G_TIMERS+2,y
	sta	sreg
	ldx	G_TIMERS+1,y
	lda	G_TIMERS,y
	rts
var:	jsr	_var_at
	iny
	lda	(ptr1),y
	tax
	dey
	lda	(ptr1),y
	jmp	axlong

.endproc

; (a copy in each of its callers' banks: src/game/overlays.extra)
.segment	"CODE"

.proc	_setResult: near

	sta	ptr2
	stx	ptr2+1
	txa			; 16 bits?
	asl	a
	lda	#0
	bcc	pos
	lda	#$FF
pos:	cmp	sreg
	bne	slow
	cmp	sreg+1
	bne	slow
	lda	G_RESVAR
	ldx	G_RESVAR+1
	sta	tmp1
	stx	tmp2
	beq	plain
	txa
	and	#$F0
	cmp	#$40
	bne	slow
	jsr	_local_at
	bcs	slow
put:	lda	ptr2
	sta	(ptr1),y
	iny
	lda	ptr2+1
	sta	(ptr1),y
	rts
plain:	cmp	#47		; (not a timer)
	beq	slow
	cmp	#11
	bcc	var
	cmp	#14
	bcc	slow
var:	jsr	_var_at
	jmp	put
slow:	lda	G_RESVAR
	ldx	G_RESVAR+1
	jsr	pushax
	lda	ptr2
	ldx	ptr2+1
	jmp	_vm_write_var

.endproc

.segment	"CODE"

.proc	_newDirToOldDir: near

	ldy	#3
	cpx	#1
	bcs	hi
	cmp	#71
	bcc	r
	ldy	#1
	cmp	#110
	bcc	r
	iny
	cmp	#252
	bcc	r
r0:	ldy	#0
	beq	r
hi:	bne	r
	cmp	#<290
	bcc	r0
r:	tya
	ldx	#0
	rts

.endproc
