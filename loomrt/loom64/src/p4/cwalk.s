; loom64 phase 4: cel_walk, actor_band's walk of a cel column (src/gfx/compose.c, whose C does the same
; on the PC build). Written as cc65 writes a module, so tools/ovl/ovlsplit.py puts it in a bank with
; its callers (src/p4/overlays.extra). GPLv2+.
;   void cel_walk(u8 stop): column i's runs from line bR to line stop (the run: bV, bLen lines left;
;   bLen 0: the next is read at bS), its lines in the band painted (bCbad: the data ended). A run byte:
;   v << 4 | len; len 0: the next byte is len. A segment (a run's lines from bR on, before stop) is
;   painted where it is in the cel rows bRlo .. bRhi - 1 and bV and bColOk are nonzero: its band rows
;   from brow = ra + bBoff, at rowAt[brow] + bPx, bPwb a row; the first nm of them under the mask
;   (rows below bMrow): kept where mbuf[row] AND bBit, or, out of the window (bOutWin), painted and
;   counted in gfx_st.overflow; the mask is fetched (cel_mask) the first time it is wanted.
; Its places in W and gfx_st: compose.c checks them (cw_places).

	.autoimport	on
	.importzp	ptr1, ptr2, ptr3, tmp1, tmp2, tmp3, tmp4, sreg
	.import		_bS, _bEnd, _bV, _bLen, _bR, _bColOk, _bRlo, _bRhi, _bBoff, _bPx
	.import		_bMrow, _bOutWin, _bHaveMask, _bBit, _bPwb, _bCbad, _gfx_st, _compose_W
	.export		_cel_walk

mbuf	= _compose_W + 2242
pcol	= _compose_W + 2275
rowAt	= _compose_W + 2291
overflow = _gfx_st + 34

s	= ptr1		; the run data (bS while walking)
d	= ptr2		; the pixel
col	= ptr3		; its colour
stop	= tmp1
seg	= tmp2
ra	= tmp3		; the first row painted, then the masked rows left
nl	= tmp4		; the rows painted, then the ones not masked
brow	= sreg

.segment	"CODE"

.proc	_cel_walk: near

	sta	stop
	lda	_bS
	sta	s
	lda	_bS+1
	sta	s+1
	jmp	top

bad:	lda	#1		; (the data ended)
	sta	_bCbad
out:	lda	s
	sta	_bS
	lda	s+1
	sta	_bS+1
	rts

run:	ldy	#0		; the next run (its length 0: the next byte)
	lda	s
	cmp	_bEnd
	lda	s+1
	sbc	_bEnd+1
	bcs	bad
	lda	(s),y
	inc	s
	bne	:+
	inc	s+1
:	tax
	and	#$0F
	sta	_bLen
	txa
	lsr	a
	lsr	a
	lsr	a
	lsr	a
	sta	_bV
	lda	_bLen
	bne	top
	lda	s
	cmp	_bEnd
	lda	s+1
	sbc	_bEnd+1
	bcs	bad
	lda	(s),y
	sta	_bLen
	inc	s
	bne	top
	inc	s+1
	bne	top		; (always)
adv:	lda	_bLen		; len -= seg, r += seg
	sec
	sbc	seg
	sta	_bLen
	lda	_bR
	clc
	adc	seg
	sta	_bR

top:	lda	_bR
	cmp	stop
	bcs	out
	lda	_bLen
	beq	run
	lda	stop		; seg = min(stop - r, len)
	sec
	sbc	_bR
	cmp	_bLen
	bcc	:+
	lda	_bLen
:	sta	seg
	lda	_bV
	beq	adv
	lda	_bColOk
	beq	adv
	lda	_bR		; rows max(r, rlo) .. min(r + seg, rhi) - 1
	clc
	adc	seg
	cmp	_bRhi
	bcc	:+
	lda	_bRhi
:	sta	nl
	lda	_bR
	cmp	_bRlo
	bcs	:+
	lda	_bRlo
:	sta	ra
	cmp	nl
	bcs	adv
	clc
	adc	_bBoff
	sta	brow
	lda	nl
	sec
	sbc	ra
	sta	nl
	lda	#0		; ra: the masked rows, min(mrow - brow, nl) if mrow > brow
	sta	ra
	lda	_bMrow
	sec
	sbc	brow
	bcc	place
	beq	place
	cmp	nl
	bcc	:+
	lda	nl
:	sta	ra
	lda	_bOutWin
	beq	inwin
	lda	ra		; (the z-plane was built for another camera: painted, counted)
	clc
	adc	overflow
	sta	overflow
	bcc	:+
	inc	overflow+1
:	lda	#0
	sta	ra
	beq	place		; (always)
inwin:	lda	_bHaveMask
	bne	place
	lda	s		; the mask, then the segment again (C calls take the zero page)
	sta	_bS
	lda	s+1
	sta	_bS+1
	lda	stop
	pha
	jsr	_cel_mask
	pla
	sta	stop
	lda	_bS
	sta	s
	lda	_bS+1
	sta	s+1
	jmp	top

place:	ldy	_bV		; d = rowAt[brow] + px; col; nl: the rows not masked
	lda	pcol,y
	sta	col
	lda	brow
	asl	a
	tay
	lda	rowAt,y
	clc
	adc	_bPx
	sta	d
	lda	rowAt+1,y
	adc	#0
	sta	d+1
	lda	nl
	sec
	sbc	ra
	sta	nl
	ldy	#0
	ldx	brow
	lda	ra
	beq	plain
mrow:	lda	mbuf,x		; the masked rows
	and	_bBit
	bne	:+
	lda	col
	sta	(d),y
:	lda	d
	clc
	adc	_bPwb
	sta	d
	bcc	:+
	inc	d+1
:	inx
	dec	ra
	bne	mrow
plain:	ldx	nl
	beq	pdone
prow:	lda	col
	sta	(d),y
	lda	d
	clc
	adc	_bPwb
	sta	d
	bcc	:+
	inc	d+1
:	dex
	bne	prow
pdone:	jmp	adv

.endproc

; void cel_cols(void): actor_band's columns of a slice, kept in the cel's walk states (kbuf: 5 bytes a
; column, as cst_put writes them), each walked to bRhi as compose.c's loop does with cel_col, cel_walk
; and cst_put. The first column's hx and px are bHx and bPx (cel_col); each next one's are hx + step,
; px + step / 2. compose.c puts in kold: the columns, the cel's masked flag, the band's masked rows,
; the step, and for c = hx >> 3 the bounds of its z-plane strip (xstart + c) in the room and in the
; window, and winX0 - xstart as a byte (bMcol, the strip in the window, is c less it); the cel's x0
; (x0 - 1 if mirrored) and px of its column 0 (cel_col). Every column is in the slice. Its own state
; is in the register bank (saved: C may keep values there).
; void cel_col(void): column bI's hx, px, inS and what colset sets, as compose.c's cel_col.

	.importzp	regbank
	.import		_bHx, _bI, _bInS
	.export		_cel_cols
	.export		_cst_put
	.export		_cl_clamp
	.export		_cel_col

kbuf	= _compose_W + 1952
kold	= _compose_W + 2208
celBuf	= _compose_W + 128
clN	= kold
clM	= kold + 1
clMrow	= kold + 2
clStep	= kold + 3
clLo	= kold + 4
clHi	= kold + 5
clWlo	= kold + 6
clWhi	= kold + 7
bMcol	= kold + 8
clWb	= kold + 9
clX0	= kold + 10
clPx0	= kold + 12
q	= regbank	; the column's state
left	= regbank + 2	; the columns left

.segment	"CODE"

.proc	_cel_cols: near

	lda	q		; (the caller's)
	pha
	lda	q+1
	pha
	lda	left
	pha
	lda	#<kbuf
	sta	q
	lda	#>kbuf
	sta	q+1
	lda	clN
	sta	left

col:	ldy	#0		; the column's walk state
	lda	(q),y
	clc
	adc	#<celBuf
	sta	_bS
	iny
	lda	(q),y
	adc	#>celBuf
	sta	_bS+1
	iny
	lda	(q),y
	sta	_bV
	iny
	lda	(q),y
	sta	_bLen
	iny
	lda	(q),y
	sta	_bR
	jsr	colset
	lda	_bRhi
	jsr	_cel_walk
	lda	q		; its state again
	ldx	q+1
	jsr	_cst_put
	lda	q		; the next column: q + 5, hx + step, px + step / 2
	clc
	adc	#5
	sta	q
	bcc	:+
	inc	q+1
:	ldx	#0
	lda	clStep
	bpl	:+
	dex
:	clc
	adc	_bHx
	sta	_bHx
	txa
	adc	_bHx+1
	sta	_bHx+1
	lda	clStep
	bmi	pdec
	inc	_bPx
	bne	next
	inc	_bPx+1
	bne	next		; (always: px < 256)
pdec:	lda	_bPx
	bne	:+
	dec	_bPx+1
:	dec	_bPx
next:	dec	left
	bne	col
	pla
	sta	left
	pla
	sta	q+1
	pla
	sta	q
	rts

.endproc

; (column bHx's colok, and if it is and the cel is masked, its strip's: outwin, bMcol, bit, mrow;
; haveMask 0)
.proc	colset: near

	lda	#0
	sta	_bHaveMask
	sta	_bMrow
	sta	_bColOk
	lda	_bHx+1		; colok: 0 <= hx < 320
	bmi	no
	beq	ok
	cmp	#1
	bne	no
	lda	_bHx
	cmp	#$40
	bcs	no
ok:	inc	_bColOk
	lda	clM
	beq	no
	lda	_bHx+1		; c = hx >> 3
	lsr	a
	lda	_bHx
	ror	a
	lsr	a
	lsr	a
	cmp	clLo		; its strip in the room?
	bcc	no
	cmp	clHi
	bcs	no
	ldx	#1		; out of the window?
	cmp	clWlo
	bcc	ow
	cmp	clWhi
	bcs	ow
	dex
ow:	stx	_bOutWin
	sec
	sbc	clWb
	sta	bMcol
	lda	_bHx
	and	#7
	tax
	lda	bits,x
	sta	_bBit
	lda	clMrow
	sta	_bMrow
no:	rts

bits:	.byte	$80, $40, $20, $10, $08, $04, $02, $01

.endproc

.segment	"CODE"

.proc	_cel_col: near

	lda	#0		; tmp1:A = 2 bI
	sta	tmp1
	lda	_bI
	asl	a
	rol	tmp1
	ldx	clStep
	bmi	neg
	clc			; hx = x0 + 2i, px = px0 + i
	adc	clX0
	sta	_bHx
	lda	tmp1
	adc	clX0+1
	sta	_bHx+1
	lda	_bI
	clc
	adc	clPx0
	sta	_bPx
	lda	#0
	adc	clPx0+1
	sta	_bPx+1
	jmp	ins
neg:	sta	tmp2		; hx = x0 - 1 - 2i, px = px0 - i
	lda	clX0
	sec
	sbc	tmp2
	sta	_bHx
	lda	clX0+1
	sbc	tmp1
	sta	_bHx+1
	lda	clPx0
	sec
	sbc	_bI
	sta	_bPx
	lda	clPx0+1
	sbc	#0
	sta	_bPx+1
ins:	ldx	#0		; inS: 0 <= px < pw
	lda	_bPx+1
	bne	out
	lda	_bPx
	cmp	_bPwb
	bcs	out
	inx
	stx	_bInS
	jmp	colset
out:	stx	_bInS
	stx	_bColOk
	stx	_bHaveMask
	stx	_bMrow
	rts

.endproc

; void __fastcall__ cst_put(u8 *q): the column's walk state at q (5 bytes: bS's place in celBuf, bV,
; bLen, bR)
.segment	"CODE"

.proc	_cst_put: near

	sta	ptr1
	stx	ptr1+1
	ldy	#0
	lda	_bS
	sec
	sbc	#<celBuf
	sta	(ptr1),y
	iny
	lda	_bS+1
	sbc	#>celBuf
	sta	(ptr1),y
	iny
	lda	_bV
	sta	(ptr1),y
	iny
	lda	_bLen
	sta	(ptr1),y
	iny
	lda	_bR
	sta	(ptr1),y
	rts

.endproc

; u8 __fastcall__ cl_clamp(int v): v clamped to 0 .. 40 (COLS)
.segment	"CODE"

.proc	_cl_clamp: near

	cpx	#0
	bmi	zero
	bne	most
	cmp	#41
	bcc	done
most:	lda	#40
	bne	done		; (always)
zero:	lda	#0
done:	ldx	#0
	rts

.endproc
