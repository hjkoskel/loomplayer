; loom64: moveCamera each tick (camera.c, whose C runs alone on the PC build): is there anything for the C to do?
; In 98 of 100 ticks it only makes again what is there. This reads and changes nothing: either no byte of the
; Engine would change and it returns, or the C (camera_move, in a bank of its own) does it all. What it does not
; know (a room's edge past 2,047, a negative place) goes to the C too. GPLv2+.
;   void moveCamera(void)

	.autoimport	on		; (the split's names of functions in banks)
	.importzp	ptr1, tmp1, tmp2, tmp3, tmp4
	.import		_G
	.export		_moveCamera

; the Engine's fields (cc65's layout; checked in camera.c: camstill_offsets)
G_MIN		= _G + $038C + 2 * 17	; s16 vars[VAR_CAMERA_MIN_X], and VAR_CAMERA_MAX_X
G_MAX		= G_MIN + 2
G_FAST		= _G + $038C + 2 * 26	; vars[VAR_CAMERA_FAST_X]
G_ROOMW		= _G + $12F9	; int roomWidth
G_START		= _G + $13DA	; int screenStartStrip, screenEndStrip, screenTop
G_END		= G_START + 2
G_TOP		= G_START + 4
G_CURX		= _G + $13E4	; camera: int curX, curY, destX
G_CURY		= G_CURX + 2
G_DESTX		= G_CURX + 4
G_LEFT		= G_CURX + 12	; int leftTrigger, rightTrigger
G_RIGHT		= G_CURX + 14
G_MODE		= G_CURX + 16	; u8 mode, follows, movingToActor
G_FOLLOWS	= G_CURX + 17
G_MOVING	= G_CURX + 18
CAM_FOLLOW	= 2
G_ACTORS	= _G + $13F7	; Actor actors[13]: 181 bytes each, int x at 2
NUM_ACTORS	= 13

XS	= tmp2			; curX's strip

.segment	"CODE"

.proc	_moveCamera: near

	lda	G_CURX		; cameraMoved's: the strips and the top are curX's and curY's
	ldx	G_CURX+1
	jsr	strip
	bcs	slow
	sta	XS
	sec
	sbc	#20
	bcc	slow
	cmp	G_START
	bne	slow
	ldx	G_START+1
	bne	slow
	clc
	adc	#39
	bcs	slow
	cmp	G_END
	bne	slow
	ldx	G_END+1
	bne	slow
	sec
	lda	G_CURY
	sbc	#100
	tax
	lda	G_CURY+1
	sbc	#0
	cpx	G_TOP
	bne	slow
	cmp	G_TOP+1
	bne	slow
	lda	G_CURX		; curX at a strip
	and	#7
	bne	slow
	lda	G_ROOMW+1	; the room goes on 160 to the right of it: curX + 159 < roomWidth
	bmi	slow
	clc
	lda	G_CURX
	adc	#159
	tax
	lda	G_CURX+1
	adc	#0
	cpx	G_ROOMW
	sbc	G_ROOMW+1
	bcs	slow
	sec			; destX - curX: 0, or 1-7 (a step there and one back) if the camera is not fast
	lda	G_DESTX
	sbc	G_CURX
	tax
	lda	G_DESTX+1
	sbc	G_CURX+1
	bne	slow
	cpx	#8
	bcs	slow
	txa
	beq	lim
	lda	G_FAST
	ora	G_FAST+1
	beq	lim
slow:	jmp	_camera_move

lim:	lda	G_MIN+1		; the script's limits: 0 <= MIN <= curX (<= destX), destX <= MAX
	ora	G_MAX+1
	bmi	slow
	lda	G_CURX
	cmp	G_MIN
	lda	G_CURX+1
	sbc	G_MIN+1
	bcc	slow
	lda	G_MAX
	cmp	G_DESTX
	lda	G_MAX+1
	sbc	G_DESTX+1
	bcc	slow

	lda	G_MOVING	; the actor it follows, or still goes to
	bne	actor
	lda	G_MODE
	cmp	#CAM_FOLLOW
	bne	still
actor:	ldy	G_FOLLOWS
	cpy	#NUM_ACTORS
	bcs	slow
	lda	xs_lo,y
	sta	ptr1
	lda	xs_hi,y
	sta	ptr1+1
	ldy	#1
	lda	(ptr1),y
	sta	tmp4		; tmp3, tmp4: its x
	tax
	dey
	lda	(ptr1),y
	sta	tmp3
	jsr	strip
	bcs	slow
	ldx	G_MOVING
	bne	going
	sec			; followed: its column on the screen is leftTrigger to rightTrigger
	sbc	G_START
	bcc	slow
	tax
	lda	G_LEFT+1	; (10 and 30: loop.c)
	ora	G_RIGHT+1
	bne	slow
	cpx	G_LEFT
	bcc	slow
	cpx	G_RIGHT
	beq	still
	bcs	slow
still:	rts

going:	cmp	XS		; on the way: not there yet
	beq	slow
	ldy	#0		; destX is its x, or the limit on that side: MIN right of it, MAX left of it
	lda	tmp3
	cmp	G_DESTX
	lda	tmp4
	sbc	G_DESTX+1
	bcc	side
	lda	tmp3
	cmp	G_DESTX
	bne	left
	lda	tmp4
	cmp	G_DESTX+1
	beq	still
left:	ldy	#2
side:	lda	G_MIN,y
	cmp	G_DESTX
	bne	slow2
	lda	G_MIN+1,y
	cmp	G_DESTX+1
	beq	still
slow2:	jmp	_camera_move

; each actor's x
xs_lo:	.repeat	::NUM_ACTORS, i
	.byte	<(G_ACTORS + 181 * i + 2)
	.endrepeat
xs_hi:	.repeat	::NUM_ACTORS, i
	.byte	>(G_ACTORS + 181 * i + 2)
	.endrepeat

.endproc

; A = (A + 256 X) >> 3, carry clear; from 2,048 (or negative) carry set. (No .segment: it stays in moveCamera's bank)
.proc	strip: near

	cpx	#8
	bcs	r
	stx	tmp1
	lsr	tmp1
	ror	a
	lsr	tmp1
	ror	a
	lsr	tmp1
	ror	a
	clc
r:	rts

.endproc
