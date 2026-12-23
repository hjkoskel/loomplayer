; loom64: actor_sprites' pixels (src/gfx/compose.c, whose C does the same on the PC build). Written as
; cc65 writes a module, so tools/ovl/ovlsplit.py puts it in a bank with its caller (src/p4/overlays.extra).
; GPLv2+.
;   void __fastcall__ spx_tables(u8 own): each colour's 2 bits as a sprite with this own colour shows it: 2
;     where own is nearer than the nearer shared colour (cdist[c][own] < baseD[c]), else that one's
;     (baseB[c]); in a table for each of the 4 places in a byte, at the colour; PX_T: 0
;   void spx_pack(void): the sprite in pic (blk.nx columns of blk.ny pixels, 21 bytes a column) as its 63
;     bytes, sdata: 3 a line, 4 pixels each, the first highest
;   void __fastcall__ spr_fetch(u16 at): sprite block sn's 63 bytes ($D000 + 64 sn, under the I/O area) from at
;     in BIG_APIC's 64 KB. The REU's transfer waits for a store to $FF00, made with the I/O area out: it
;     then writes the RAM there.
; Its places in W: compose.c checks them (ap_places, pd_places).

	.importzp	ptr1, tmp1, tmp2
	.importzp	bigapic		; (its value: a byte)
	.import		_compose_W, _cdist
	.export		_spx_tables
	.export		_spx_pack
	.export		_spr_fetch

REC	= $DF00
SPR_W	= 12
SPR_H	= 21
PX_T	= 16

t6	= _compose_W	; (W.a.sx.spxt: actor_sprites' while it runs)
t4	= _compose_W + 17
t2	= _compose_W + 34
t0	= _compose_W + 51
pic	= _compose_W + 1448
sdata	= pic + 282	; (srec's 63 bytes)
blkNx	= _compose_W + 2242 + 32
blkNy	= _compose_W + 2242 + 33
sn	= _compose_W + 2242 + 41
baseB	= _compose_W + 2312
baseD	= _compose_W + 2328

.segment	"CODE"

.proc	_spx_tables: near

	tay			; (cdist's row c, column own)
	ldx	#0
color:	lda	_cdist,y
	cmp	baseD,x
	lda	#2
	bcc	:+
	lda	baseB,x
:	sta	t0,x
	asl	a
	asl	a
	sta	t2,x
	asl	a
	asl	a
	sta	t4,x
	asl	a
	asl	a
	sta	t6,x
	tya
	clc
	adc	#16
	tay
	inx
	cpx	#16
	bne	color
	lda	#0
	sta	t0+PX_T
	sta	t2+PX_T
	sta	t4+PX_T
	sta	t6+PX_T
	rts

.endproc

; a line's 4 pixels from column c on, the lines from the last
.macro	quad	c
	.local	line
	ldy	blkNy
	dey
line:	ldx	pic + (c) * SPR_H,y
	lda	t6,x
	ldx	pic + (c + 1) * SPR_H,y
	ora	t4,x
	ldx	pic + (c + 2) * SPR_H,y
	ora	t2,x
	ldx	pic + (c + 3) * SPR_H,y
	ora	t0,x
	ldx	line3,y
	sta	sdata + (c) / 4,x
	dey
	bpl	line
.endmacro

.segment	"CODE"

.proc	_spx_pack: near

	lda	blkNx
	cmp	#SPR_W
	bne	part
	lda	blkNy
	cmp	#SPR_H
	beq	whole
part:	ldx	#62		; (a part of a sprite: the rest of it 0,
	lda	#0
:	sta	sdata,x
	dex
	bpl	:-
	ldx	blkNx		; and the columns past it in its last byte transparent)
more:	txa
	and	#3
	beq	whole
	ldy	col21,x
	lda	blkNy
	sta	tmp1
	lda	#PX_T
:	sta	pic,y
	iny
	dec	tmp1
	bne	:-
	inx
	bne	more		; (always)
whole:	quad	0
	lda	blkNx
	cmp	#5
	bcs	:+
	rts
:	quad	4
	lda	blkNx
	cmp	#9
	bcs	:+
	rts
:	quad	8
	rts

line3:	.byte	0, 3, 6, 9, 12, 15, 18, 21, 24, 27, 30, 33, 36, 39, 42, 45, 48, 51, 54, 57, 60
col21:	.byte	0, 21, 42, 63, 84, 105, 126, 147, 168, 189, 210, 231

.endproc

.segment	"CODE"

.proc	_spr_fetch: near

	sta	ptr1
	stx	ptr1+1
	php
	sei
	lda	#0
	sta	REC+8
	sta	REC+10
	sta	tmp1
	lda	sn		; $D000 + 64 sn
	lsr	a
	ror	tmp1
	lsr	a
	ror	tmp1
	clc
	adc	#$D0
	sta	REC+3
	lda	tmp1
	sta	REC+2
	lda	ptr1
	sta	REC+4
	lda	ptr1+1
	sta	REC+5
	lda	#<bigapic
	sta	REC+6
	lda	#63
	sta	REC+7
	lda	#$81		; (REU to C64, at the store to $FF00)
	sta	REC+1
	ldx	$01
	lda	#$34
	sta	$01
	lda	$FF00
	sta	$FF00
	stx	$01
	plp
	rts

.endproc
