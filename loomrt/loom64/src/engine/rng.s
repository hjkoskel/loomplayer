; loom64: the engine's random generator, n steps (src/engine/loop.c rng_step: Common::RandomSource's
; xorshift, Marsaglia 13/21/11, on 32 bits). cc65 shifts a long one bit at a time through its helpers,
; about 3,400 cycles a step; here the shifts are byte moves and at most 5 bit shifts, about 250.
; The PC build keeps loop.c's C, so the checks against it test this.
; 1,439 steps (loop.c dissolveRandom's 8x4 blocks: each room change with effect 128) at once: the
; generator is linear over GF(2) (xor and shifts), so n steps are a 32x32 bit matrix, jcols: about
; 1,500 cycles instead of 360,000. GPLv2+.
;
;   void __fastcall__ rng_steps(unsigned n)   n steps of rng_s (n 0: none)
	.export _rng_steps
	.import _rng_s
	.importzp ptr1, ptr2, ptr3, ptr4, tmp1, tmp2

s0 = ptr1                       ; the state, low byte first
s1 = ptr1 + 1
s2 = ptr2
s3 = ptr2 + 1
t0 = ptr3                       ; a shifted copy
t1 = ptr3 + 1
t2 = ptr4
t3 = ptr4 + 1

	.segment	"CODE"

.proc	_rng_steps: near
	sta tmp1
	stx tmp2
	ora tmp2
	bne :+
	rts
:	lda _rng_s
	sta s0
	lda tmp1        ; (1,439: the jump)
	cmp #<1439
	bne :+
	lda tmp2
	cmp #>1439
	bne :+
	jmp jump
:	lda _rng_s
	sta s0
	lda _rng_s+1
	sta s1
	lda _rng_s+2
	sta s2
	lda _rng_s+3
	sta s3
step:
; s ^= s >> 13: (s3 s2 s1) >> 5 into bytes 0-2
	lda s3
	sta t2
	lda s2
	sta t1
	lda s1
	sta t0
	ldy #5
:	lsr t2
	ror t1
	ror t0
	dey
	bne :-
	lda s0
	eor t0
	sta s0
	lda s1
	eor t1
	sta s1
	lda s2
	eor t2
	sta s2
; s ^= s << 21: (s1 s0) << 5 into bytes 2-3
	lda s0
	sta t2
	lda s1
	sta t3
	ldy #5
:	asl t2
	rol t3
	dey
	bne :-
	lda s2
	eor t2
	sta s2
	lda s3
	eor t3
	sta s3
; s ^= s >> 11: (s3 s2 s1) >> 3 into bytes 0-2
	lda s3
	sta t2
	lda s2
	sta t1
	lda s1
	sta t0
	ldy #3
:	lsr t2
	ror t1
	ror t0
	dey
	bne :-
	lda s0
	eor t0
	sta s0
	lda s1
	eor t1
	sta s1
	lda s2
	eor t2
	sta s2
; the count
	lda tmp1
	bne :+
	dec tmp2
:	dec tmp1
	lda tmp1
	ora tmp2
	bne step
	lda s0
	sta _rng_s
	lda s1
	sta _rng_s+1
	lda s2
	sta _rng_s+2
	lda s3
	sta _rng_s+3
	rts
; rng_s = jcols * rng_s: the columns of its set bits xored (t0-t3), bit 0 first
jump:	lda _rng_s+1
	sta s1
	lda _rng_s+2
	sta s2
	lda _rng_s+3
	sta s3
	lda #0
	sta t0
	sta t1
	sta t2
	sta t3
	tax
jbit:	lsr s3
	ror s2
	ror s1
	ror s0
	bcc jnext
	lda t0
	eor jcols,x
	sta t0
	lda t1
	eor jcols+1,x
	sta t1
	lda t2
	eor jcols+2,x
	sta t2
	lda t3
	eor jcols+3,x
	sta t3
jnext:	inx
	inx
	inx
	inx
	cpx #128
	bne jbit
	lda t0
	sta _rng_s
	lda t1
	sta _rng_s+1
	lda t2
	sta _rng_s+2
	lda t3
	sta _rng_s+3
	rts
jcols:	; xorshift 13/21/11 (rng_s), 1,439 steps as a GF(2) matrix: column j (4 bytes, low first) = 1,439 steps of bit j alone
; (made and checked against stepping by a script: column j = 1,439 steps of 1 << j)
	.byte $97, $be, $fa, $1f
	.byte $30, $99, $55, $33
	.byte $c5, $0d, $57, $49
	.byte $de, $d3, $25, $d8
	.byte $74, $fe, $76, $b2
	.byte $9b, $72, $67, $81
	.byte $a2, $df, $85, $c8
	.byte $37, $a5, $c5, $e5
	.byte $3d, $f0, $65, $83
	.byte $6e, $69, $a4, $ed
	.byte $48, $47, $c1, $9c
	.byte $b5, $57, $e9, $f7
	.byte $4f, $b3, $5a, $b3
	.byte $c3, $90, $66, $29
	.byte $b9, $df, $6f, $47
	.byte $52, $dc, $9e, $8c
	.byte $b8, $4e, $d0, $82
	.byte $09, $ae, $03, $64
	.byte $7f, $59, $7f, $e9
	.byte $c2, $32, $62, $95
	.byte $98, $32, $38, $e2
	.byte $d5, $4f, $87, $b4
	.byte $99, $d7, $60, $84
	.byte $5f, $27, $ec, $5c
	.byte $8f, $95, $70, $77
	.byte $63, $0e, $0b, $ff
	.byte $06, $7b, $8c, $b8
	.byte $e5, $2a, $41, $f3
	.byte $75, $50, $54, $07
	.byte $6d, $66, $27, $8b
	.byte $81, $df, $c9, $1c
	.byte $26, $44, $6a, $ca
.endproc
