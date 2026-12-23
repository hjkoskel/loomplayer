; loom64: the actors' pictures (src/gfx/compose.c, whose C does the same on the PC build). A picture is in
; big memory (BIG_APIC's 64 KB): its w columns, h pixels each from the top (C64 colours, PX_T
; transparent), then its sprites' blocks, row after row (16 colour counts, then the record). Written as
; cc65 writes a module, so tools/ovl/ovlsplit.py puts each function in a bank (src/p4/overlays.extra).
; GPLv2+.
;   void pic_fill(void): all of the picture transparent; pd.end: the place just past its columns
;   void __fastcall__ pic_cel(const CelRef *c): a cel painted (its runs in celBuf): column after column
;     in cb, in the cel's own rows, then its rows in the picture to big memory by one transfer. A column
;     something may be painted in already (not pd.first) comes from there first. Under the z-plane, the
;     column's pixels whose mask bit is set get back what was there (ob).
;   void pic_count(void): each sprite's colours counted, into its block; their sums in pic_sum
;   void spc_add(void): pic_sum added to spCount
;   void spx_block(void): a sprite's pixels (blk.nx columns of blk.ny, the first at blk.at) into pic, 21
;     bytes a column
;   void __fastcall__ pic_copy(u16 n): n bytes of big memory from mv.src to mv.dst (each in one 64 KB)
;   u8 pc_rel(void): the picture cache's key, in kbuf (an ActorRef up to cel0, then its CelRefs: kl bytes),
;     made one of the picture alone if nothing in that depends on its place (no cel under the z-plane, none
;     cut at an edge): its cels' places from its corner, the actor's 0; else the z-plane's generation (gen)
;     at its end (else 0). Its hash in h0, h1; kl, the result: with those 2 bytes
;   u8 __fastcall__ pc_look(u8 from): the last entry of the cache's index (in pic) before from with kl, h0, h1
; Its places in W and the structures': compose.c checks them (ap_places).

	.autoimport	on
	.importzp	ptr1, ptr2, ptr3, ptr4, tmp1, tmp2, tmp3, tmp4, sreg
	.import		_compose_W, _spCount
	.importzp	bigapic, bigwmask, bigdelta	; (their values: bytes)
	.export		_pic_fill
	.export		_pic_cel
	.export		_pic_count
	.export		_spc_add
	.export		_spx_block
	.export		_pic_copy
	.export		_pc_rel
	.export		_pc_look

REC	= $DF00
SPR_W	= 12
SPR_H	= 21
SPR_BLK	= 81		; (16 counts, 65 bytes of record)
PX_T	= 16
WMASK	= $2800		; BIG_WMASK in its 64 KB

celBuf	= _compose_W + 128
pic	= _compose_W + 1448
cb	= pic		; a cel's column being painted
mb	= pic + 256	; the z-plane's bytes beside it
ob	= pic + 512	; what was in the picture there
sum	= _compose_W + 2208 ; (pic_sum: 16 words)
pd	= _compose_W + 2242
pdAt	= pd		; the picture's address
pdEnd	= pd + 2
pdOx	= pd + 4	; the actor's ox, miny
pdMiny	= pd + 6
pdW	= pd + 8
pdH	= pd + 9
pdMask	= pd + 10	; its masked cels are under the z-plane
pdMlo	= pd + 11	; the screen cells (hx >> 3) with a z-plane column: mlo <= c < mhi,
pdMhi	= pd + 12
pdMwb	= pd + 13	; whose number is c - mwb
pdMl	= pd + 14	; the z-plane's lines
pdFirst	= pd + 15	; 1: nothing is painted yet
ch	= pd + 16	; (pic_cel's) the cel's rows,
rlo	= pd + 17	; its first in the picture,
rhi	= pd + 18	; the one past its last,
n	= pd + 19	; their number
ncol	= pd + 20	; the columns left
step	= pd + 21	; 0 to the right, $FF to the left
nskip	= pd + 22	; the columns left of (right of) the screen: walked only
nm	= pd + 23	; the rows under the z-plane
strip	= pd + 24	; the z-plane column in mb ($FF: none)
sor	= pd + 25	; its rows' bits, ORed
line0	= pd + 26	; the room line of row rlo
px	= pd + 27
prow	= pd + 28	; the picture's row of row rlo
mtop	= pd + 29	; rlo + nm
blk	= pd + 30
blkAt	= blk		; (spx_block's)
blkNx	= blk + 2
blkNy	= blk + 3
blkH	= blk + 4
mv	= blk + 5
mvSrc	= mv		; (pic_copy's: offsets, banks: big memory's address bits 16-23)
mvSb	= mv + 2
mvDst	= mv + 3
mvDb	= mv + 5
pcol	= pd + 42 + 12	; (after sn and mxs)

; the CelRef's fields
C_W	= 1
C_H	= 2
C_ZBUF	= 3
C_X0	= 8
C_Y0	= 10
C_DIR	= 12

runs	= ptr1		; the runs
dst	= ptr2		; the column's place in big memory
hx	= ptr3		; its game x
left	= tmp1		; (decode's) the column's rows left
len	= tmp2		; the run's
col	= tmp3		; its colour ($80: transparent, over what is there)
byte	= tmp4
sy	= sreg		; the runs' next byte's place at runs
mbit	= sreg + 1

.segment	"CODE"

.proc	_pic_fill: near

	lda	pdW		; ptr1 = w * h
	sta	ptr1
	lda	#0
	ldx	#8
	lsr	ptr1
ml:	bcc	:+
	clc
	adc	pdH
:	ror	a
	ror	ptr1
	dex
	bne	ml
	sta	ptr1+1
	lda	pdAt
	sta	ptr2
	clc
	adc	ptr1
	sta	pdEnd
	lda	pdAt+1
	sta	ptr2+1
	adc	ptr1+1
	sta	pdEnd+1
	; (8 pages a transfer at most: the display's interrupt waits for each)
part:	lda	ptr1+1
	cmp	#8
	bcc	last
	lda	#0
	ldy	#8
	jsr	fill
	lda	ptr2+1
	clc
	adc	#8
	sta	ptr2+1
	lda	ptr1+1
	sec
	sbc	#8
	sta	ptr1+1
	jmp	part
last:	tay
	lda	ptr1
	bne	fill
	cpy	#0
	bne	fill
	rts

fill:	php			; A + 256 Y bytes from ptr2 on (the C64's address stays)
	sei
	sta	REC+7
	sty	REC+8
	lda	#<pxt
	sta	REC+2
	lda	#>pxt
	sta	REC+3
	lda	ptr2
	sta	REC+4
	lda	ptr2+1
	sta	REC+5
	lda	#<bigapic
	sta	REC+6
	lda	#$80
	sta	REC+10
	lda	#$90
	sta	REC+1
	plp
	rts

pxt:	.byte	PX_T

.endproc

.segment	"CODE"

.proc	_pic_cel: near

	sta	ptr1
	stx	ptr1+1
	; its rows in the picture: b = y0 - miny is row 0's
	ldy	#C_H
	lda	(ptr1),y
	sta	ch
	sta	rhi
	ldy	#C_Y0
	lda	(ptr1),y
	sec
	sbc	pdMiny
	tax
	iny
	lda	(ptr1),y
	sbc	pdMiny+1
	beq	pos
	cmp	#$FF
	bne	none0
	txa			; b < 0: from row -b on, at the picture's row 0
	beq	none0
	eor	#$FF
	clc
	adc	#1
	sta	rlo
	cmp	ch
	bcs	none0
	lda	#0
	sta	prow
	lda	pdH
	clc
	adc	rlo
	bcs	rows
	cmp	ch
	bcs	rows
	sta	rhi
	bcc	rows		; (always)
none0:	rts
pos:	stx	prow
	sta	rlo		; (0)
	lda	pdH
	sec
	sbc	prow
	beq	none0
	bcc	none0
	cmp	ch
	bcs	rows
	sta	rhi
rows:	lda	rhi
	sec
	sbc	rlo
	sta	n

	; its columns: hx = x0 + 2 i, or x0 - 1 - 2 i mirrored; px = (hx - ox) / 2
	ldx	#0
	ldy	#C_X0
	lda	(ptr1),y
	sta	hx
	iny
	lda	(ptr1),y
	sta	hx+1
	ldy	#C_DIR
	lda	(ptr1),y
	beq	mir
	bpl	dir
mir:	dex
	lda	hx
	bne	:+
	dec	hx+1
:	dec	hx
dir:	stx	step
	lda	hx
	sec
	sbc	pdOx
	sta	px
	lda	hx+1
	sbc	pdOx+1
	lsr	a
	ror	px
	; those on the screen: nskip before them, then ncol: at most byte
	lda	#0
	sta	nskip
	cpx	#0
	bne	lmir
	lda	hx+1
	bpl	ron
	lda	#1		; from hx 0 or 1: (1 - hx) / 2 before
	sec
	sbc	hx
	sta	nskip
	lda	#0
	sbc	hx+1
	lsr	a
	tax
	ror	nskip
	txa
	bne	none0
	lda	hx
	and	#1
	sta	hx
	lda	#0
	sta	hx+1
	lda	px
	clc
	adc	nskip
	sta	px
ron:	lda	#<319		; (319 - hx) / 2 + 1 of them
	sec
	sbc	hx
	sta	byte
	lda	#>319
	sbc	hx+1
	bcc	none1
	lsr	a
	ror	byte
	inc	byte
	bne	cnt		; (always)
none1:	rts
lmir:	lda	hx+1
	bmi	none1
	lda	hx
	cmp	#<320
	lda	hx+1
	sbc	#>320
	bcc	lon
	lda	hx		; from hx 318 or 319: (hx - 318) / 2 before
	sec
	sbc	#<318
	sta	nskip
	lda	hx+1
	sbc	#>318
	lsr	a
	tax
	ror	nskip
	txa
	bne	none1
	lda	hx
	and	#1
	ora	#<318
	sta	hx
	lda	#>318
	sta	hx+1
	lda	px
	sec
	sbc	nskip
	sta	px
lon:	lda	hx+1		; hx / 2 + 1 of them
	lsr	a
	lda	hx
	ror	a
	sta	byte
	inc	byte
cnt:	ldy	#C_W
	lda	(ptr1),y
	sec
	sbc	nskip
	beq	none1
	bcc	none1
	cmp	byte
	bcc	:+
	lda	byte
:	sta	ncol

	; the rows under the z-plane
	lda	#0
	sta	nm
	ldy	#C_ZBUF
	lda	(ptr1),y
	beq	place
	lda	pdMask
	beq	place
	lda	pdMiny
	clc
	adc	prow
	sta	line0
	lda	pdMl
	sec
	sbc	line0
	beq	place
	bcc	place
	cmp	n
	bcc	:+
	lda	n
:	sta	nm
	clc
	adc	rlo
	sta	mtop
	lda	#$FF
	sta	strip
	lda	pdFirst
	beq	place
	ldx	mtop		; (nothing was there)
	lda	#PX_T
obt:	sta	ob-1,x
	dex
	cpx	rlo
	bne	obt

	; the first column's place: at + px * h + prow
place:	lda	px
	sta	dst
	lda	#0
	ldx	#8
	lsr	dst
ml:	bcc	:+
	clc
	adc	pdH
:	ror	a
	ror	dst
	dex
	bne	ml
	tax
	lda	dst
	clc
	adc	prow
	bcc	:+
	inx
	clc
:	adc	pdAt
	sta	dst
	txa
	adc	pdAt+1
	sta	dst+1

	lda	#<celBuf
	sta	runs
	lda	#>celBuf
	sta	runs+1
	lda	#0
	sta	sy
	sta	len
	lda	nskip
	beq	column
skip:	jsr	decode
	dec	nskip
	bne	skip

column:	lda	pdFirst
	bne	paint
	ldy	#$91		; (what is there)
	ldx	#0
	jsr	move
	lda	nm
	beq	paint
	ldy	#$91
	ldx	#1
	jsr	move
paint:	jsr	decode
	lda	nm
	beq	store
	lda	hx+1		; the z-plane's column there
	lsr	a
	lda	hx
	ror	a
	lsr	a
	lsr	a
	cmp	strip
	beq	bits1
	jsr	plane
bits1:	lda	hx
	and	#7
	tax
	lda	bits,x
	sta	mbit
	and	sor
	beq	store
	ldx	mtop
back:	lda	mb-1,x
	and	mbit
	beq	:+
	lda	ob-1,x
	sta	cb-1,x
:	dex
	cpx	rlo
	bne	back
store:	ldy	#$90
	ldx	#0
	jsr	move
	dec	ncol
	beq	done
	lda	step		; the next column
	bmi	tleft
	lda	hx
	clc
	adc	#2
	sta	hx
	bcc	:+
	inc	hx+1
	clc
:	lda	dst
	adc	pdH
	sta	dst
	bcc	column
	inc	dst+1
	bcs	column		; (always)
tleft:	lda	hx
	sec
	sbc	#2
	sta	hx
	bcs	:+
	dec	hx+1
	sec
:	lda	dst
	sbc	pdH
	sta	dst
	bcs	:+
	dec	dst+1
:	jmp	column
done:	rts

; the n rows from rlo on between cb (X 0) or ob (X 1) and the picture, command Y
move:	php
	sei
	lda	baslo,x
	clc
	adc	rlo
	sta	REC+2
	lda	bashi,x
	adc	#0
	sta	REC+3
	lda	dst
	sta	REC+4
	lda	dst+1
	sta	REC+5
	lda	#<bigapic
	sta	REC+6
	lda	n
	sta	REC+7
	lda	#0
	sta	REC+8
	sta	REC+10
	sty	REC+1
	plp
	rts
baslo:	.byte	<cb, <ob
bashi:	.byte	>cb, >ob

; the z-plane's column at screen cell A: its nm rows into mb, their bits into sor
plane:	sta	strip
	ldx	#0
	stx	sor
	cmp	pdMlo
	bcc	pout
	cmp	pdMhi
	bcs	pout
	sec
	sbc	pdMwb
	clc
	adc	#>WMASK
	tax
	php
	sei
	stx	REC+5
	lda	line0
	sta	REC+4
	lda	#<bigwmask
	sta	REC+6
	lda	#<mb
	clc
	adc	rlo
	sta	REC+2
	lda	#>mb
	adc	#0
	sta	REC+3
	lda	nm
	sta	REC+7
	lda	#0
	sta	REC+8
	sta	REC+10
	lda	#$91
	sta	REC+1
	plp
	ldx	mtop
	lda	#0
por:	ora	mb-1,x
	dex
	cpx	rlo
	bne	por
	sta	sor
pout:	rts
bits:	.byte	$80, $40, $20, $10, $08, $04, $02, $01

; the next column's runs into cb: a run byte v << 4 | length, length 0: the next byte is it; a run may go
; on in the next column (len, col)
bump1:	inc	runs+1
	bne	got1		; (always)
long:	lda	(runs),y
	iny
	bne	got2
	inc	runs+1
	bne	got2		; (always)
decode:	ldx	#0
	lda	ch
	sta	left
	lda	len
	bne	go
	ldy	sy
fetch:	lda	(runs),y
	iny
	beq	bump1
got1:	sta	byte
	and	#$0F
	beq	long
got2:	sta	len
	sty	sy
	lda	byte
	lsr	a
	lsr	a
	lsr	a
	lsr	a
	tay
	lda	pcol,y
	sta	col
go:	lda	left
	sec
	sbc	len
	bcc	last
	beq	last
	sta	left
	ldy	len
	lda	col
	bmi	over
pix:	sta	cb,x
	inx
	dey
	bne	pix
	ldy	sy
	jmp	fetch
over:	txa
	clc
	adc	len
	tax
	ldy	sy
	jmp	fetch
last:	eor	#$FF		; (the run reaches the column's end: len -= left)
	clc
	adc	#1
	sta	len
	ldy	left
	lda	col
	bmi	dout
lpix:	sta	cb,x
	inx
	dey
	bne	lpix
dout:	rts

.endproc

.segment	"CODE"

.proc	_pic_count: near

cnt	= pic + 256	; (17 bytes: the sprite's)
rec	= pic + 280	; the block's place,
base	= pic + 282	; the sprite row's first pixel's,
hleft	= pic + 284	; the picture's rows and columns left
wleft	= pic + 285
t	= pic + 286

	ldx	#31
	lda	#0
:	sta	sum,x
	dex
	bpl	:-
	lda	pdEnd
	sta	rec
	lda	pdEnd+1
	sta	rec+1
	lda	pdAt
	sta	base
	lda	pdAt+1
	sta	base+1
	lda	pdH
	sta	hleft
	sta	blkH
row:	lda	hleft
	cmp	#SPR_H
	bcc	:+
	lda	#SPR_H
:	sta	blkNy
	lda	base
	sta	blkAt
	lda	base+1
	sta	blkAt+1
	lda	pdW
	sta	wleft
spr:	lda	wleft
	cmp	#SPR_W
	bcc	:+
	lda	#SPR_W
:	sta	blkNx
	jsr	_spx_block	; (blkAt then the next sprite's)
	ldx	#PX_T
	lda	#0
:	sta	cnt,x
	dex
	bpl	:-
	lda	blkNx
	cmp	#SPR_W
	bne	part
	lda	blkNy
	cmp	#SPR_H
	bne	part
	ldy	#63		; a whole sprite: its 252 pixels, 4 at a time
full:	ldx	pic-1,y
	inc	cnt,x
	ldx	pic+62,y
	inc	cnt,x
	ldx	pic+125,y
	inc	cnt,x
	ldx	pic+188,y
	inc	cnt,x
	dey
	bne	full
	beq	counted		; (always)
part:	lda	blkNx
	sta	t
	lda	#0
pcol1:	sta	tmp1
	clc
	adc	blkNy
	tay
prow1:	ldx	pic-1,y
	inc	cnt,x
	dey
	cpy	tmp1
	bne	prow1
	tya
	clc
	adc	#SPR_H
	dec	t
	bne	pcol1
counted:
	php			; to its block
	sei
	lda	#<cnt
	sta	REC+2
	lda	#>cnt
	sta	REC+3
	lda	rec
	sta	REC+4
	lda	rec+1
	sta	REC+5
	lda	#<bigapic
	sta	REC+6
	lda	#16
	sta	REC+7
	lda	#0
	sta	REC+8
	sta	REC+10
	lda	#$90
	sta	REC+1
	plp
	ldx	#0		; and to the sums
	ldy	#0
add:	lda	cnt,x
	beq	:+
	clc
	adc	sum,y
	sta	sum,y
	bcc	:+
	lda	sum+1,y
	adc	#0
	sta	sum+1,y
:	iny
	iny
	inx
	cpx	#16
	bne	add
	lda	rec
	clc
	adc	#SPR_BLK
	sta	rec
	bcc	:+
	inc	rec+1
:	lda	wleft
	sec
	sbc	blkNx
	sta	wleft
	beq	:+
	jmp	spr
:	lda	base
	clc
	adc	#SPR_H
	sta	base
	bcc	:+
	inc	base+1
:	lda	hleft
	sec
	sbc	blkNy
	sta	hleft
	beq	:+
	jmp	row
:	rts

.endproc

.segment	"CODE"

.proc	_spc_add: near

	ldx	#0
add:	lda	sum,x
	clc
	adc	_spCount,x
	sta	_spCount,x
	lda	sum+1,x
	adc	_spCount+1,x
	sta	_spCount+1,x
	inx
	inx
	cpx	#32
	bne	add
	rts

.endproc

.segment	"CODE"

.proc	_spx_block: near

	lda	#<pic
	sta	ptr1
	lda	#>pic
	sta	ptr1+1
	lda	blkAt
	sta	ptr2
	lda	blkAt+1
	sta	ptr2+1
	ldx	blkNx
group:	ldy	#4		; (4 columns with the interrupt off)
	php
	sei
	lda	#<bigapic
	sta	REC+6
	lda	#0
	sta	REC+8
	sta	REC+10
column:	lda	ptr1
	sta	REC+2
	clc
	adc	#SPR_H
	sta	ptr1
	lda	ptr1+1
	sta	REC+3
	adc	#0
	sta	ptr1+1
	lda	ptr2
	sta	REC+4
	clc
	adc	blkH
	sta	ptr2
	lda	ptr2+1
	sta	REC+5
	adc	#0
	sta	ptr2+1
	lda	blkNy
	sta	REC+7
	lda	#$91
	sta	REC+1
	dex
	beq	done
	dey
	bne	column
	plp
	jmp	group
done:	plp
	lda	ptr2
	sta	blkAt
	lda	ptr2+1
	sta	blkAt+1
	rts

.endproc

.segment	"CODE"

.proc	_pic_copy: near

	sta	ptr1
	stx	ptr1+1
	; (through W from celBuf on, 7 pages at a time)
part:	lda	ptr1+1
	cmp	#7
	bcc	last
	lda	#0
	ldy	#7
	jsr	both
	lda	ptr1+1
	sec
	sbc	#7
	sta	ptr1+1
	lda	mvSrc+1
	clc
	adc	#7
	sta	mvSrc+1
	lda	mvDst+1
	clc
	adc	#7
	sta	mvDst+1
	jmp	part
last:	tay
	lda	ptr1
	bne	both
	cpy	#0
	beq	done
both:	sta	tmp1		; A + 256 Y bytes in, and out
	sty	tmp2
	ldx	#0
	lda	#$91
	jsr	one
	ldx	#3
	lda	#$90
one:	sta	tmp3
	php
	sei
	lda	#<celBuf
	sta	REC+2
	lda	#>celBuf
	sta	REC+3
	lda	mvSrc,x
	sta	REC+4
	lda	mvSrc+1,x
	sta	REC+5
	lda	mvSb,x
	clc
	adc	#<bigdelta
	sta	REC+6
	lda	tmp1
	sta	REC+7
	lda	tmp2
	sta	REC+8
	lda	#0
	sta	REC+10
	lda	tmp3
	sta	REC+1
	plp
done:	rts

.endproc

kbuf	= _compose_W + 1952
gen	= _compose_W + 4	; (W.a.sx.pc's)
kl	= _compose_W + 6
kb	= _compose_W + 8
kh0	= _compose_W + 9
kh1	= _compose_W + 10
kc	= kbuf + 36		; the first CelRef
A_MASK	= 16			; the ActorRef's fields
A_MAINH	= 20
A_OX	= 24
A_MINY	= 32
CELREF	= 13
PC_N	= 64

.segment	"CODE"

.proc	_pc_rel: near

	lda	kl
	sec
	sbc	#36
	sta	kl		; (the cels' bytes)
	ldx	#0
	stx	kb
	lda	kbuf+A_OX+1
	bmi	tofix
test:	cpx	kl
	beq	free
	lda	kc+C_ZBUF,x
	beq	:+
	lda	kbuf+A_MASK
	bne	tofix
:	lda	kc+C_Y0+1,x	; 0 <= y0, y0 + h <= mainH
	bmi	tofix
	lda	kc+C_Y0,x
	clc
	adc	kc+C_H,x
	sta	tmp1
	lda	kc+C_Y0+1,x
	adc	#0
	sta	tmp2
	lda	kbuf+A_MAINH
	cmp	tmp1
	lda	kbuf+A_MAINH+1
	sbc	tmp2
	bcc	tofix
	lda	kc+C_DIR,x	; its last column (x0 + 2 w - 2, or x0 - 1) < 320
	beq	mir
	bmi	mir
	lda	#0
	sta	tmp2
	lda	kc+C_W,x
	asl	a
	rol	tmp2
	sec
	sbc	#2
	sta	tmp1
	bcs	right
	dec	tmp2
	bcc	right		; (always)
mir:	lda	#$FF
	sta	tmp1
	sta	tmp2
right:	clc
	lda	kc+C_X0,x
	adc	tmp1
	sta	tmp1
	lda	kc+C_X0+1,x
	adc	tmp2
	bmi	next
	beq	next
	cmp	#>320
	bne	tofix
	lda	tmp1
	cmp	#<320
	bcs	tofix
next:	txa
	clc
	adc	#CELREF
	tax
	bne	test		; (always)
tofix:	jmp	fixed

free:	inc	kb		; the picture alone
	ldx	#0
rel:	cpx	kl
	beq	zero
	sec
	lda	kc+C_X0,x
	sbc	kbuf+A_OX
	sta	kc+C_X0,x
	lda	kc+C_X0+1,x
	sbc	kbuf+A_OX+1
	sta	kc+C_X0+1,x
	sec
	lda	kc+C_Y0,x
	sbc	kbuf+A_MINY
	sta	kc+C_Y0,x
	lda	kc+C_Y0+1,x
	sbc	kbuf+A_MINY+1
	sta	kc+C_Y0+1,x
	txa
	clc
	adc	#CELREF
	tax
	bne	rel		; (always)
zero:	lda	kbuf+A_MASK	; (keys with places and without differ)
	ora	#2
	sta	kbuf+A_MASK
	lda	#0
	ldx	#9		; xstart, mainH, screenB, ox, oy
:	sta	kbuf+A_MASK+2,x
	dex
	bpl	:-
	sta	kbuf+A_MINY	; miny, maxy
	sta	kbuf+A_MINY+1
	sta	kbuf+A_MINY+2
	sta	kbuf+A_MINY+3
	sta	gen
	sta	gen+1
fixed:	ldx	kl
	lda	gen
	sta	kc,x
	lda	gen+1
	sta	kc+1,x
	txa
	clc
	adc	#38
	sta	kl
	tax			; the hash
	lda	#0
	sta	tmp1
	sta	tmp2
hash:	lda	kbuf-1,x
	clc
	adc	tmp1
	sta	tmp1
	clc
	adc	tmp2
	sta	tmp2
	dex
	bne	hash
	lda	tmp1
	sta	kh0
	lda	tmp2
	sta	kh1
	lda	kl		; (X: 0)
	rts

.endproc

.segment	"CODE"

.proc	_pc_look: near

	tax
	lda	kh0
next:	dex
	bmi	none
	cmp	pic+PC_N,x
	bne	next
	lda	kh1
	cmp	pic+2*PC_N,x
	bne	other
	lda	kl
	cmp	pic,x
	bne	other
	txa
	ldx	#0
	rts
other:	lda	kh0
	jmp	next
none:	lda	#$FF
	ldx	#0
	rts

.endproc
