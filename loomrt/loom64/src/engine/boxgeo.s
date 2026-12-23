; loom64: the walk boxes' geometry (src/engine/boxes.c, whose C does the same on the PC build). Written as
; cc65 writes a module, so tools/ovl/ovlsplit.py puts it in its callers' banks (src/p4/overlays.extra:
; copied into each). GPLv2+.
;
; closestPtOnLine is the same sum for a line nearer x (major x) as for one nearer y, with the axes swapped.
; With s, e the line's ends, p the point, u and v the line's major and minor differences (/ truncates):
;	a = sM * v / u    b = pM * u / v    c = (a + b - sN + pN) * v * u / (u * u + v * v)
;	the point: major c, minor c * v / u - a + sN; past an end (by its major coordinate): that end
; b * v is pM * u less the division's remainder, so b itself is not needed; a and u * u + v * v are the line's
; (made once for all of getGates' points); the minor coordinate is only made for a point not past an end (15%
; of the playthroughs' are not). Exact for lines and points within +-2047 (the rooms' boxes: x 0-968, y 0-190).

	.importzp	ptr1, ptr2, ptr3, ptr4, tmp1, tmp2, tmp3, tmp4, sreg, regsave, c_sp
	.import		pushax, incsp4, incsp6, addysp
	.export		_closestPtsOnBox
	.export		_closestPtOnLine
	.export		_compareSlope
	.export		_boxTest
	.export		_isqrt

N	= ptr1		; (4) a product; a dividend, then its quotient
R	= ptr3		; (4) the remainder; a sum
D	= tmp1		; (3) the divisor
sg	= tmp4		; (bit 7) the sign
M	= regsave	; (4) the multiplicand
Q	= sreg		; (2) the multiplier
	.assert	ptr2 = ptr1 + 2 .and ptr3 = ptr2 + 2 .and ptr4 = ptr3 + 2, lderror, "zero page order"
	.assert	tmp2 = tmp1 + 1 .and tmp3 = tmp2 + 1, lderror, "zero page order"

.segment	"BSS"

bg:					; (pairs: major, minor; x at 0 or 2 is one of them)
s:	.res	4		; the line's start, end
e:	.res	4
p:	.res	4		; the point
r:	.res	4		; the nearest one
df:	.res	4		; |end - start| as x, y; |r - p|
u:	.res	4		; |major|, |minor| difference
su:	.res	4		; their signs (at 0 and 2)
an:	.res	2		; a
dd:	.res	3		; u * u + v * v
maj:	.res	1		; the major coordinate's offset in a point: 0 (x), 2 (y)
T:	.res	4
tt:	.res	1
ed:	.res	1		; the box's side (its corner's offset), the point, the points
pj:	.res	1
np:	.res	1
b0:	.res	4		; the points' least distances
b1:	.res	4
b2:	.res	4

.segment	"CODE"

; N = M * Q (32 bits; M and Q spent)
.segment	"CODE"
.proc	_bg_mul: near

	lda	#0
	sta	N
	sta	N+1
	sta	N+2
	sta	N+3
	beq	in
sh:	asl	M
	rol	M+1
	rol	M+2
	rol	M+3
in:	lsr	Q+1
	ror	Q
	bcc	no
	clc
	lda	N
	adc	M
	sta	N
	lda	N+1
	adc	M+1
	sta	N+1
	lda	N+2
	adc	M+2
	sta	N+2
	lda	N+3
	adc	M+3
	sta	N+3
no:	lda	Q
	ora	Q+1
	bne	sh
	rts

.endproc

; N = N / D, R the remainder (D under $800000, not 0): byte by byte from the top, a byte whose quotient is 0
; without its 8 steps; a shorter loop for a divisor under 128
.segment	"CODE"
.proc	_bg_div: near

	ldx	#3
	lda	#0
	sta	R
	sta	R+1
	sta	R+2
	sta	R+3
	ldy	D
	bmi	big
	ldy	D+1
	bne	big
	ldy	D+2
	bne	big

b8:	ldy	#8
	cmp	#0
	bne	l8
	ldy	N,x
	cpy	D
	bcs	g8
	sta	N,x
	tya
	bcc	e8
g8:	ldy	#8
l8:	asl	N,x
	rol	a
	cmp	D
	bcc	n8
	sbc	D
	inc	N,x
n8:	dey
	bne	l8
e8:	dex
	bpl	b8
	sta	R
	rts

big:	lda	R+2
	bne	g24
	lda	N,x
	cmp	D
	lda	R
	sbc	D+1
	lda	R+1
	sbc	D+2
	bcs	g24
	lda	R+1
	sta	R+2
	lda	R
	sta	R+1
	lda	N,x
	sta	R
	lda	#0
	sta	N,x
	beq	e24
g24:	ldy	#8
l24:	asl	N,x
	rol	R
	rol	R+1
	rol	R+2
	lda	R
	cmp	D
	lda	R+1
	sbc	D+1
	lda	R+2
	sbc	D+2
	bcc	n24
	sta	R+2
	lda	R
	sbc	D
	sta	R
	lda	R+1
	sbc	D+1
	sta	R+1
	inc	N,x
n24:	dey
	bne	l24
e24:	dex
	bpl	big
	rts

.endproc

; M = |A/X|, sg its sign
.segment	"CODE"
.proc	_bg_abs: near

	stx	sg
	cpx	#$80
	bcc	pos
	eor	#$FF
	adc	#0		; (carry set: + 1)
	tay
	txa
	eor	#$FF
	adc	#0
	tax
	tya
pos:	sta	M
	stx	M+1
	lda	#0
	sta	M+2
	sta	M+3
	rts

.endproc

; N (x: 0) or R (x: 4), 4 bytes, negated
.segment	"CODE"
.proc	_bg_neg: near

	ldy	#4
	sec
l:	lda	#0
	sbc	N,x
	sta	N,x
	inx
	dey
	bne	l
	rts

.endproc

; M = N (x: 3) or R (x: 7)
.segment	"CODE"
.proc	_bg_tom: near

	ldy	#3
l:	lda	N,x
	sta	M,y
	dex
	dey
	bpl	l
	rts

.endproc

; Q and D = u (x: 0) or v (x: 2)
.segment	"CODE"
.proc	_bg_uv: near

	lda	u,x
	sta	Q
	sta	D
	lda	u+1,x
	sta	Q+1
	sta	D+1
	lda	#0
	sta	D+2
	rts

.endproc

; bg[x] = M (its sign sg) * v / u
.segment	"CODE"
.proc	_bg_scale: near

	txa
	pha
	ldx	#2
	jsr	_bg_uv
	jsr	_bg_mul
	ldx	#0
	jsr	_bg_uv
	jsr	_bg_div
	pla
	tax
	lda	sg
	eor	su
	eor	su+2
	sta	sg
	jmp	_bg_putn

.endproc

; bg[x] = N's low 16 bits, sg its sign
.segment	"CODE"
.proc	_bg_putn: near

	bit	sg
	bpl	pos
	txa
	pha
	ldx	#0
	jsr	_bg_neg
	pla
	tax
pos:	lda	N
	sta	bg,x
	lda	N+1
	sta	bg+1,x
	rts

.endproc

; N (3 bytes; carry: over) = bg[x] squared + bg[x + 2] squared (each under $1000)
.segment	"CODE"
.proc	_bg_ss: near

	jsr	_bg_sq
	ldy	#3
c:	lda	N-1,y
	sta	R-1,y
	dey
	bne	c
	inx
	inx
	jsr	_bg_sq
	ldx	#0
	ldy	#3
	clc
add:	lda	N,x
	adc	R,x
	sta	N,x
	inx
	dey
	bne	add
	rts

.endproc

; N (3 bytes) = bg[x] squared (x kept)
.segment	"CODE"
.proc	_bg_sq: near

	lda	bg,x
	sta	M
	sta	Q
	lda	bg+1,x
	bne	big
	sta	N+2
	ldy	#8
	lsr	Q
l:	bcc	n
	clc
	adc	M
n:	ror	a
	ror	Q
	dey
	bne	l
	sta	N+1
	lda	Q
	sta	N
	rts
big:	sta	M+1
	sta	Q+1
	lda	#0
	sta	M+2
	sta	M+3
	jmp	_bg_mul

.endproc

; the line ptr1 -> ptr2: s, e, u, su, a, dd
.segment	"CODE"
.proc	_bg_edge: near

	ldx	#2
	ldy	#2
d:	sec
	lda	(ptr2),y
	sbc	(ptr1),y
	sta	df,x
	iny
	lda	(ptr2),y
	sbc	(ptr1),y
	sta	df+1,x
	sta	T,x		; (their signs)
	bpl	dp
	sec
	lda	#0
	sbc	df,x
	sta	df,x
	lda	#0
	sbc	df+1,x
	sta	df+1,x
dp:	ldy	#0
	dex
	dex
	bpl	d
	inx
	inx			; (x: 0)
	lda	df+2		; major x: |dy| < |dx|
	cmp	df
	lda	df+3
	sbc	df+1
	bcc	mx
	ldy	#2
mx:	sty	maj
m:	lda	T,y
	sta	su,x
	lda	df,y
	sta	u,x
	lda	df+1,y
	sta	u+1,x
	lda	(ptr1),y
	sta	s,x
	lda	(ptr2),y
	sta	e,x
	iny
	lda	(ptr1),y
	sta	s+1,x
	lda	(ptr2),y
	sta	e+1,x
	tya			; (1, 3 to 2, 0)
	eor	#3
	tay
	inx
	inx
	cpx	#4
	bne	m
	lda	u+2
	ora	u+3
	beq	done
	lda	s		; a = sM * v / u
	ldx	s+1
	jsr	_bg_abs
	ldx	#an-bg
	jsr	_bg_scale
	ldx	#u-bg
	jsr	_bg_ss
	ldx	#2
c:	lda	N,x
	sta	dd,x
	dex
	bpl	c
done:	rts

.endproc

; r = the line's nearest point to p
.segment	"CODE"
.proc	_bg_point: near

	lda	u+2
	ora	u+3
	bne	gen
	ldx	#1		; along an axis: p's major, the line's minor
c0:	lda	p,x
	sta	r,x
	lda	s+2,x
	sta	r+2,x
	dex
	bpl	c0
	jmp	_bg_past

gen:	lda	p		; R = pM * u, less its remainder by v
	ldx	p+1
	jsr	_bg_abs
	ldx	#0
	jsr	_bg_uv
	jsr	_bg_mul
	ldx	#3
c1:	lda	N,x
	sta	T,x
	dex
	bpl	c1
	ldx	#2
	jsr	_bg_uv
	jsr	_bg_div
	ldx	#0
	ldy	#4
	sec
c2:	lda	T,x
	sbc	R,x
	sta	R,x
	inx
	dey
	bne	c2
	lda	sg
	eor	su
	bpl	k
	ldx	#4
	jsr	_bg_neg
k:	clc			; R += (a + pN - sN) * v
	lda	an
	adc	p+2
	tay
	lda	an+1
	adc	p+3
	tax
	sec
	tya
	sbc	s+2
	tay
	txa
	sbc	s+3
	tax
	tya
	jsr	_bg_abs
	ldx	#2
	jsr	_bg_uv
	jsr	_bg_mul
	lda	sg
	eor	su+2
	bpl	k1
	ldx	#0
	jsr	_bg_neg
k1:	ldx	#0
	ldy	#4
	clc
c3:	lda	N,x
	adc	R,x
	sta	R,x
	inx
	dey
	bne	c3
	eor	su		; c = R * u / dd
	sta	sg
	lda	R+3
	bpl	w
	ldx	#4
	jsr	_bg_neg
w:	ldx	#7
	jsr	_bg_tom
	ldx	#0
	jsr	_bg_uv
	jsr	_bg_mul
	ldx	#2
c4:	lda	dd,x
	sta	D,x
	dex
	bpl	c4
	jsr	_bg_div
	ldx	#3
	jsr	_bg_tom
	ldx	#r-bg		; rM = c
	jsr	_bg_putn
	jsr	_bg_past
	bcs	done
	ldx	#r+2-bg		; rN = c * v / u - a + sN
	jsr	_bg_scale
	sec
	lda	r+2
	sbc	an
	tax
	lda	r+3
	sbc	an+1
	tay
	clc
	txa
	adc	s+2
	sta	r+2
	tya
	adc	s+3
	sta	r+3
done:	rts

.endproc

; r past an end of the line: that end, carry set
.segment	"CODE"
.proc	_bg_past: near

	ldx	#r-bg
	ldy	#s-bg
	jsr	lt
	ldx	#0
	bcs	end
	ldx	#e-bg
	ldy	#r-bg
	jsr	lt
	ldx	#e-s
	bcc	no
end:	ldy	#0
c:	lda	s,x
	sta	r,y
	inx
	iny
	cpy	#4
	bne	c		; (carry set)
no:	rts
lt:	lda	su		; carry: bg[x] < bg[y] on a line up, > on a line down
	bpl	up
	txa
	pha
	tya
	tax
	pla
	tay
up:	lda	bg,x
	cmp	bg,y
	lda	bg+1,x
	sbc	bg+1,y
	bvc	v0
	eor	#$80
v0:	asl	a
	rts

.endproc

; p = the point at pj of those at y on the C stack
.segment	"CODE"
.proc	_bg_getp: near

	jsr	_bg_arg
	ldx	#0
	ldy	maj
l:	lda	(ptr1),y
	sta	p,x
	iny
	lda	(ptr1),y
	sta	p+1,x
	tya
	eor	#3
	tay
	inx
	inx
	cpx	#4
	bne	l
	rts

.endproc

; that point = r
.segment	"CODE"
.proc	_bg_putr: near

	jsr	_bg_arg
	ldx	#0
	ldy	maj
l:	lda	r,x
	sta	(ptr1),y
	iny
	lda	r+1,x
	sta	(ptr1),y
	tya
	eor	#3
	tay
	inx
	inx
	cpx	#4
	bne	l
	rts

.endproc

; ptr1 = the pointer at y on the C stack, plus pj points
.segment	"CODE"
.proc	_bg_arg: near

	lda	pj
	asl	a
	asl	a
	adc	(c_sp),y
	sta	ptr1
	iny
	lda	(c_sp),y
	adc	#0
	sta	ptr1+1
	rts

.endproc

; ptr1, ptr2 = the ends of side ed (0, 4, 8, 12) of the box whose pointer is at y on the C stack
.segment	"CODE"
.proc	_bg_side: near

	lda	ed
	clc
	adc	(c_sp),y
	sta	ptr1
	iny
	lda	(c_sp),y
	pha
	adc	#0
	sta	ptr1+1
	dey
	lda	ed
	adc	#4		; (carry clear)
	and	#15
	adc	(c_sp),y
	sta	ptr2
	pla
	adc	#0
	sta	ptr2+1
	rts

.endproc

; void closestPtOnLine(const Point16 *start, const Point16 *end, const Point16 *p, Point16 *result)
.segment	"CODE"
.proc	_closestPtOnLine: near

	jsr	pushax
	ldy	#7
	lda	(c_sp),y
	sta	ptr1+1
	dey
	lda	(c_sp),y
	sta	ptr1
	dey
	lda	(c_sp),y
	sta	ptr2+1
	dey
	lda	(c_sp),y
	sta	ptr2
	jsr	_bg_edge
	ldy	#0
	sty	pj
	ldy	#2
	jsr	_bg_getp
	jsr	_bg_point
	ldy	#0
	jsr	_bg_putr
	ldy	#8
	jmp	addysp

.endproc

; void closestPtsOnBox(const BoxCoords *box, const Point16 *pts, Point16 *out, u16 *dist, u8 n)
.segment	"CODE"
.proc	_closestPtsOnBox: near

	sta	np
	ldx	#11
	lda	#$FF
i:	sta	b0,x
	dex
	bpl	i
	lda	#0
	sta	ed
edge:	ldy	#6
	jsr	_bg_side
	jsr	_bg_edge
	lda	#0
	sta	pj
point:	ldy	#4
	jsr	_bg_getp
	jsr	_bg_point
	ldx	#2		; its distance: |r - p| (over 255: too far when b2 is 0)
di:	sec
	lda	r,x
	sbc	p,x
	sta	df,x
	lda	r+1,x
	sbc	p+1,x
	bpl	dp
	sec
	lda	p,x
	sbc	r,x
	sta	df,x
	lda	p+1,x
	sbc	r+1,x
dp:	sta	df+1,x
	cmp	#$10
	bcs	no
	dex
	dex
	bpl	di
	ora	df+3
	beq	close
	ldx	pj
	lda	b2,x
	beq	no
close:	ldx	#df-bg
	jsr	_bg_ss
	bcs	no
	ldx	pj
	lda	N
	cmp	b0,x
	lda	N+1
	sbc	b1,x
	lda	N+2
	sbc	b2,x
	bcs	no
	lda	N
	sta	b0,x
	lda	N+1
	sta	b1,x
	lda	N+2
	sta	b2,x
	ldy	#2
	jsr	_bg_putr
no:	inc	pj
	lda	pj
	cmp	np
	bne	point
	lda	ed
	adc	#3		; (carry set)
	sta	ed
	cmp	#16
	beq	out
	jmp	edge
out:	ldy	#0		; dist: 16 bits, at most $FFFF
	sty	pj
	jsr	_bg_arg
	ldx	#0
	ldy	#0
ds1:	lda	b2,x
	cmp	#1		; (carry: over)
	lda	b0,x
	bcc	ds2
	lda	#$FF
ds2:	sta	(ptr1),y
	iny
	lda	b1,x
	bcc	ds3
	lda	#$FF
ds3:	sta	(ptr1),y
	iny
	inx
	cpx	np
	bne	ds1
	ldy	#8
	jmp	addysp

.endproc

; A: (p2.y - p1.y) * (p3.x - p1.x) <= (p3.y - p1.y) * (p2.x - p1.x), the points at ptr1, ptr2, ptr3
.segment	"CODE"
.proc	_bg_slope: near

	ldy	#3		; s: p2 - p1 (x, y); e: p3 - p1
l:	dey
	sec
	lda	(ptr2),y
	sbc	(ptr1),y
	sta	s,y
	iny
	lda	(ptr2),y
	sbc	(ptr1),y
	sta	s,y
	dey
	sec
	lda	(ptr3),y
	sbc	(ptr1),y
	sta	e,y
	iny
	lda	(ptr3),y
	sbc	(ptr1),y
	sta	e,y
	dey
	dey
	bpl	l
	ldx	#s+2-bg
	ldy	#e-bg
	jsr	_bg_prod
	ldx	#3
c:	lda	N,x
	sta	R,x
	dex
	bpl	c
	ldx	#e+2-bg
	ldy	#s-bg
	jsr	_bg_prod
	ldx	#0		; N - R not negative
	ldy	#4
	sec
d:	lda	N,x
	sbc	R,x
	inx
	dey
	bne	d
	bvc	v0
	eor	#$80
v0:	asl	a
	tya
	rol	a
	eor	#1
	rts

.endproc

; N = bg[x] * bg[y], signed
.segment	"CODE"
.proc	_bg_prod: near

	tya
	pha
	lda	bg+1,x
	pha
	lda	bg,x
	tay
	pla
	tax
	tya
	jsr	_bg_abs
	pla
	tax
	lda	sg
	pha
	lda	M
	sta	Q
	lda	M+1
	sta	Q+1
	lda	bg+1,x
	pha
	lda	bg,x
	tay
	pla
	tax
	tya
	jsr	_bg_abs
	jsr	_bg_mul
	pla
	eor	sg
	bpl	pos
	ldx	#0
	jmp	_bg_neg
pos:	rts

.endproc

; u8 compareSlope(const Point16 *p1, const Point16 *p2, const Point16 *p3)
.segment	"CODE"
.proc	_compareSlope: near

	sta	ptr3
	stx	ptr3+1
	ldy	#3
	lda	(c_sp),y
	sta	ptr1+1
	dey
	lda	(c_sp),y
	sta	ptr1
	dey
	lda	(c_sp),y
	sta	ptr2+1
	dey
	lda	(c_sp),y
	sta	ptr2
	jsr	_bg_slope
	ldx	#0
	jmp	incsp4

.endproc

; carry set: p is out of the box (at 4 on the C stack) by more than A
.segment	"CODE"
.proc	_bg_out: near

	sta	tt
	ldy	#4
	lda	(c_sp),y
	sta	ptr1
	iny
	lda	(c_sp),y
	sta	ptr1+1
	ldx	#2
axis:	sec			; all four under p - A?
	lda	p,x
	sbc	tt
	sta	D
	lda	p+1,x
	sbc	#0
	sta	D+1
	txa
	tay
o1:	lda	(ptr1),y
	cmp	D
	iny
	lda	(ptr1),y
	sbc	D+1
	jsr	nx
	bcs	o1
	bmi	yes
	clc			; all four over p + A?
	lda	p,x
	adc	tt
	sta	D
	lda	p+1,x
	adc	#0
	sta	D+1
	txa
	tay
u1:	lda	D
	cmp	(ptr1),y
	iny
	lda	D+1
	sbc	(ptr1),y
	jsr	nx
	bcs	u1
	bmi	yes
	dex
	dex
	bpl	axis
	clc
	rts
yes:	sec
	rts
nx:	bvc	v0		; carry: under, more corners; else minus: all were
	eor	#$80
v0:	bpl	no
	iny
	iny
	iny
	cpy	#16
	bcs	all
	sec
	rts
all:	lda	#$80
no:	clc
	rts

.endproc

; u8 boxTest(const BoxCoords *b, int x, int y, u8 threshold): 0 x, y out of the box's bounds by more than
; threshold; 2 in the box; else 1
.segment	"CODE"
.proc	_boxTest: near

	pha
	ldy	#3		; p: x, y
c:	lda	(c_sp),y
	pha
	tya
	eor	#2
	tax
	pla
	sta	p,x
	dey
	bpl	c
	pla
	jsr	_bg_out
	lda	#0
	bcs	r0
	jsr	_bg_out
	lda	#1
	bcs	r0
	lda	#0
	sta	ed
l:	ldy	#4
	jsr	_bg_side
	lda	#<p
	sta	ptr3
	lda	#>p
	sta	ptr3+1
	jsr	_bg_slope
	cmp	#0
	beq	near1
	lda	ed
	clc
	adc	#4
	sta	ed
	cmp	#16
	bne	l
	lda	#2
	bne	r0
near1:	lda	#1
r0:	ldx	#0
	jmp	incsp6

.endproc

; u16 isqrt(u16 n): the floor of the square root
.segment	"CODE"
.proc	_isqrt: near

	sta	N
	stx	N+1
	lda	#0
	sta	R		; (the remainder: R, R+1; the root: Q)
	sta	R+1
	sta	Q
	ldy	#8
l:	ldx	#2
sh:	asl	N
	rol	N+1
	rol	R
	rol	R+1
	dex
	bne	sh
	lda	Q		; R - (4 * root + 1) (the root is under 128 here)
	asl	a
	sta	Q
	asl	a
	ora	#1
	sta	D
	txa
	rol	a
	sta	D+1
	sec
	lda	R
	sbc	D
	tax
	lda	R+1
	sbc	D+1
	bcc	n
	sta	R+1
	stx	R
	inc	Q
n:	dey
	bne	l
	lda	Q
	ldx	#0
	rts

.endproc
