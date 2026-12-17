; loom64 phase 4: compose_bitmap's pixels of a cell (src/gfx/compose.c, whose C does the same on the PC
; build). Written as cc65 writes a module, so tools/ovl/ovlsplit.py puts it in compose_bitmap's bank
; (src/p4/overlays.extra). GPLv2+.
;   u8 bm_gather(u8 c): cell c's 32 pixels of the band (pixel k = y * 4 + x: band[y][c * 4 + x]) into
;   raw[k]; keep[k] 1 where drawn (not TRANSP), else 0; mb: bit k & 7 of byte k >> 3 where drawn; any:
;   one drawn, all: every one (returned: any).
;   void bm_merge(void): px[k] = fr.pal[raw[k] & 15] where keep[k].
; Its places in W: compose.c checks them (bm_places).

	.importzp	ptr1, tmp1, tmp2
	.import		_compose_W
	.export		_bm_gather
	.export		_bm_merge

pal	= _compose_W + 2262
px	= _compose_W + 2278
keep	= _compose_W + 2310
raw	= _compose_W + 2342
mb	= _compose_W + 2374
any	= _compose_W + 2383
all	= _compose_W + 2384
MCW	= 160
TRANSP	= $FF

bp	= ptr1		; the band line's first pixel of the cell
cur	= tmp1		; the mask byte being made
ys	= tmp2

.segment	"CODE"

.proc	_bm_gather: near

	asl	a
	asl	a
	clc
	adc	#<_compose_W
	sta	bp
	lda	#>_compose_W
	adc	#0
	sta	bp+1
	lda	#0
	sta	any
	lda	#1
	sta	all
	ldx	#0		; (x: the pixel)
ly:	ldy	#0		; (y: its column in the cell)
lx:	lda	(bp),y
	sta	raw,x
	cmp	#TRANSP
	beq	tr
	lda	#1
	sta	keep,x
	sta	any
	sec
	bcs	sh
tr:	lda	#0
	sta	keep,x
	sta	all
	clc
sh:	ror	cur		; (the first of 8 ends in bit 0)
	txa
	and	#7
	cmp	#7
	bne	nx
	sty	ys
	txa
	lsr	a
	lsr	a
	lsr	a
	tay
	lda	cur
	sta	mb,y
	ldy	ys
nx:	inx
	iny
	cpy	#4
	bne	lx
	clc			; (the band's next line)
	lda	bp
	adc	#MCW
	sta	bp
	bcc	nl
	inc	bp+1
nl:	cpx	#32
	bne	ly
	lda	any
	ldx	#0
	rts

.endproc

.proc	_bm_merge: near

	ldx	#31
l:	lda	keep,x
	beq	n
	lda	raw,x
	and	#15
	tay
	lda	pal,y
	sta	px,x
n:	dex
	bpl	l
	rts

.endproc
