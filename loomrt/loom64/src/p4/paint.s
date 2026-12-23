; loom64 phase 4: paint_px, compose_paint's pixels of a cell (src/gfx/compose.c, whose C does the same on
; the PC build). Written as cc65 writes a module, so tools/ovl/ovlsplit.py puts it in a bank with its
; caller (src/p4/overlays.extra). GPLv2+.
;   u8 paint_px(void): pixel i = y * 4 + x of the cell: keep[i] = bit i of pm (the cover); where it is 0
;   and y is in cy0 .. cy1 and x in cx0 .. cx1, the sprite's pixel rp[x * 21] (rp: line cy0's, advanced by
;   1 a line) unless PX_T: px[i] = it, keep[i] = 1. Returns 1 if one was painted.
; Its places in W: compose.c checks them (pp_places).

	.importzp	ptr1, tmp1, tmp2, tmp3, tmp4
	.import		_compose_W
	.export		_paint_px

px	= _compose_W + 12
keep	= _compose_W + 44
pm	= _compose_W + 76
rp	= _compose_W + 80
cy0	= _compose_W + 82
cy1	= _compose_W + 83
cx0	= _compose_W + 84
cx1	= _compose_W + 85
PX_T	= 16

q	= ptr1		; the sprite's pixels of the line
line	= tmp1
bits	= tmp2		; the cover's bits left of this line pair
e	= tmp3		; painted
xc	= tmp4

.segment	"CODE"

.proc	_paint_px: near

	lda	rp
	sta	q
	lda	rp+1
	sta	q+1
	lda	#0
	sta	e
	sta	line
	tax			; (x: the pixel)
lline:	lda	line		; (an even line: the cover's next byte)
	lsr	a
	bcs	inr
	tay
	lda	pm,y
	sta	bits
inr:	lda	line
	cmp	cy0
	bcc	outl
	lda	cy1
	cmp	line
	bcc	outl
	ldy	#0		; (a line of the sprite: y the column)
lx:	lsr	bits
	bcs	kept
	cpy	cx0
	bcc	none
	sty	xc
	lda	cx1
	cmp	xc
	bcc	none
	lda	col21,y
	tay
	lda	(q),y
	ldy	xc
	cmp	#PX_T
	beq	none
	sta	px,x
	lda	#1
	sta	keep,x
	sta	e
	bne	nx
kept:	lda	#1
	.byte	$2c		; (bit abs: skips the lda #0)
none:	lda	#0
	sta	keep,x
nx:	inx
	iny
	cpy	#4
	bne	lx
	inc	q		; (the sprite's next line)
	bne	next
	inc	q+1
	bne	next		; (always)
outl:	ldy	#4		; (a line without the sprite: the cover's bits only)
lo:	lda	#0
	lsr	bits
	rol	a
	sta	keep,x
	inx
	dey
	bne	lo
next:	inc	line
	lda	line
	cmp	#8
	bne	lline
	lda	e
	ldx	#0
	rts
col21:	.byte	0, 21, 42, 63

.endproc
