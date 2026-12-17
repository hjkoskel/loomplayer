; loom64 phase 4: cell_encode, the best multicolour cell for 32 pixels (src/gfx/compose.c, whose C does
; the same on the PC build), and its copy cell_encode_p in compose_paint's bank (the same code). Written
; as cc65 writes a module, so tools/ovl/ovlsplit.py puts each in its bank (src/p4/overlays.extra). GPLv2+.
;   u8 cell_encode(Cell *c, u8 bg, const u8 px[32], const u8 *keep): background + the 3 colours that
;   matter most (slots: the most-kept colours first, then the most-used, ties to the lower colour); the
;   other colours present go to the nearest of background and slots (cdist, ties to the earlier):
;   returns 1 if there was such a colour (a clash). The cell: bm[8], scr = slot 1 << 4 | slot 2, col =
;   slot 3 (0 for none).

	.importzp	sp, ptr1, ptr2, ptr3, ptr4
	.import		incsp5, _cdist
	.export		_cell_encode
	.export		_cell_encode_p

NONE	= $FF
px	= ptr1
keep	= ptr2
cp	= ptr3		; the cell
dp	= ptr4		; a colour's distances

.segment	"BSS"

count:	.res	16
kcount:	.res	16
map:	.res	16	; each colour's code, NONE until it has one
slot:	.res	3
bg:	.res	1
ns:	.res	1	; the slots
clash:	.res	1
src:	.res	1	; slots chosen from kcount (0), then count (1)
best:	.res	1
bv:	.res	1
bd:	.res	1
mv:	.res	1
kk:	.res	1
t:	.res	1
row:	.res	1
pi:	.res	1

.macro	CENC
	.local	zl, c, k, kn, nok, m, sl, sc, usec, cmpv, sn, nob, sld, n, s, sx, sd, nn, b, zf, zs, out
	sta	keep
	stx	keep+1
	ldy	#0
	lda	(sp),y
	sta	px
	iny
	lda	(sp),y
	sta	px+1
	iny
	lda	(sp),y
	sta	bg
	iny
	lda	(sp),y
	sta	cp
	iny
	lda	(sp),y
	sta	cp+1
	ldx	#15
	lda	#0
zl:	sta	count,x
	sta	kcount,x
	dex
	bpl	zl
	ldy	#31		; (the counts)
c:	lda	(px),y
	tax
	inc	count,x
	dey
	bpl	c
	lda	keep
	ora	keep+1
	beq	nok
	ldy	#31
k:	lda	(keep),y
	beq	kn
	lda	(px),y
	tax
	inc	kcount,x
kn:	dey
	bpl	k
nok:	ldx	#15
	lda	#NONE
m:	sta	map,x
	dex
	bpl	m
	ldx	bg
	lda	#0
	sta	map,x
	sta	ns
	sta	clash
	sta	src
sl:	lda	ns		; (a slot: the colour without one that has the most, strictly)
	cmp	#3
	bcs	sld
	lda	#NONE
	sta	best
	lda	#0
	sta	bv
	ldx	#0
sc:	lda	map,x
	cmp	#NONE
	bne	sn
	lda	src
	bne	usec
	lda	kcount,x
	jmp	cmpv
usec:	lda	count,x
cmpv:	cmp	bv
	beq	sn
	bcc	sn
	sta	bv
	stx	best
sn:	inx
	cpx	#16
	bne	sc
	ldx	best
	cpx	#NONE
	beq	nob
	ldy	ns
	txa
	sta	slot,y
	iny
	sty	ns
	tya
	sta	map,x		; (its code: the slot's number from 1)
	jmp	sl
nob:	lda	src
	bne	sld
	inc	src
	jmp	sl
sld:	ldx	#0		; (each colour present without a code: the nearest that has one)
n:	lda	map,x
	cmp	#NONE
	bne	nn
	lda	count,x
	beq	nn
	lda	#1
	sta	clash
	stx	kk
	txa
	asl	a
	asl	a
	asl	a
	asl	a
	clc
	adc	#<_cdist
	sta	dp
	lda	#>_cdist
	adc	#0
	sta	dp+1
	ldy	bg
	lda	(dp),y
	sta	bd
	lda	#0
	sta	mv
	ldx	#0
s:	cpx	ns
	bcs	sd
	ldy	slot,x
	lda	(dp),y
	cmp	bd
	bcs	sx
	sta	bd
	inx
	stx	mv
	jmp	s
sx:	inx
	jmp	s
sd:	ldx	kk
	lda	mv
	sta	map,x
nn:	inx
	cpx	#16
	bne	n
	ldy	#0		; (the bitmap: 4 pixels a byte, the first the highest)
	sty	row
b:	lda	(px),y
	tax
	lda	map,x
	asl	a
	asl	a
	sta	t
	iny
	lda	(px),y
	tax
	lda	map,x
	ora	t
	asl	a
	asl	a
	sta	t
	iny
	lda	(px),y
	tax
	lda	map,x
	ora	t
	asl	a
	asl	a
	sta	t
	iny
	lda	(px),y
	tax
	lda	map,x
	ora	t
	iny
	sty	pi
	ldy	row
	sta	(cp),y
	inc	row
	ldy	pi
	cpy	#32
	bne	b
	ldx	ns		; (the slots without a colour: 0)
	lda	#0
zf:	cpx	#3
	bcs	zs
	sta	slot,x
	inx
	bne	zf
zs:	lda	slot
	asl	a
	asl	a
	asl	a
	asl	a
	ora	slot+1
	ldy	#8
	sta	(cp),y
	lda	slot+2
	iny
	sta	(cp),y
	lda	clash
	ldx	#0
	jmp	incsp5
.endmacro

.segment	"CODE"

.proc	_cell_encode: near
	CENC
.endproc

.proc	_cell_encode_p: near
	CENC
.endproc
