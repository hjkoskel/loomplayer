; loom64 phase 4: big memory's transfers (src/gfx/compose.h big_get, big_put), straight to the REU's
; registers (src/lib/reu.c): big memory below BIG_APIC is at BIG_REU in the REU, from BIG_APIC on at
; BIG_REU2 (src/p4/plat.c). A transfer is cut at the REU's 64 KB boundaries, as reu.c's are (its
; address counts 19 bits). GPLv2+.
;
; void big_get(u32 addr, void *dst, u16 len);
; void big_put(u32 addr, const void *src, u16 len);
; void big_getb(u16 off, void *dst, u16 len); void big_putb(u16 off, const void *src, u16 len): at
; bigBank's 64 KB of big memory (address bits 16-23), offset off (no 32-bit address made by the caller)
; u8 big_sameb(u16 off, const void *p, u16 len): 1 if the len bytes there are p's (the REU's verify command:
; its fault bit; the display's interrupt leaves that as it is)
; bigapic, bigwmask: the REU banks of BIG_APIC and BIG_WMASK; bigdelta: what a bank of big memory from BIG_APIC
; on is less than its REU bank (src/p4/apic.s, src/p4/spx.s)

	.importzp	sp, ptr1, ptr2, ptr3, ptr4, tmp1, tmp2
	.import		incsp2, incsp4
	.export		_big_get
	.export		_big_put
	.export		_big_getb
	.export		_big_putb
	.export		_big_sameb
	.export		_bigBank
	.export		bigapic, bigwmask, bigdelta

REC	= $DF00
APIC2	= $04		; BIG_APIC ($40000) >> 16
REU1	= $10		; BIG_REU ($100000) >> 16
.ifdef GAME
REU2	= $14		; (BIG_REU2 - BIG_APIC) ($180000 - $40000) >> 16: the game's 2 MB REU
.else
REU2	= $F5		; (BIG_REU2 - BIG_APIC) ($F90000 - $40000) >> 16
.endif
bigapic	= <(APIC2 + REU2)
bigwmask = REU1 + 2
bigdelta = <REU2

len	= ptr1
c64	= ptr2
ra	= ptr3		; the REU address's low 16 bits; its bank is in tmp2
n	= ptr4
cmd	= tmp1

.segment	"BSS"
_bigBank:	.res	1

.segment	"CODE"

; bigBank's bank in the REU into tmp2; the low 16 bits (at 2-3 on the stack) into ra, the C64 address
; (at 0-1) into c64
args:	lda	_bigBank
	cmp	#APIC2
	bcs	a2
	adc	#REU1		; (C clear)
	bcc	a3		; (always)
a2:	adc	#REU2-1		; (C set)
a3:	sta	tmp2
	ldy	#3
	lda	(sp),y
	sta	ra+1
	dey
	lda	(sp),y
	sta	ra
	dey
	lda	(sp),y
	sta	c64+1
	dey
	lda	(sp),y
	sta	c64
	rts

_big_sameb:
	bit	REC		; (reading the status clears it)
	ldy	#$93		; (verify)
	jsr	_big_getb+2
	lda	REC
	and	#$20
	eor	#$20		; (the fault bit: a byte differs)
	beq	:+
	lda	#1
:	ldx	#0
	rts

_big_put:
	ldy	#$90		; (execute at once, C64 to REU)
	.byte	$2C		; (bit abs: skips the next ldy)
_big_get:
	ldy	#$91		; (REU to C64)
	sty	cmd
	sta	len
	stx	len+1
	ldy	#4		; addr's bank (its top byte is 0: big memory is under 1 MB, compose.h)
	lda	(sp),y
	sta	_bigBank
	jsr	args
	jsr	incsp2		; (6 bytes: then as big_getb's 4)
	jmp	pop4

_big_putb:
	ldy	#$90		; (C64 to REU)
	.byte	$2C		; (bit abs: skips the next ldy)
_big_getb:
	ldy	#$91		; (REU to C64)
	sty	cmd
	sta	len
	stx	len+1
	jsr	args
pop4:	jsr	incsp4
	lda	len		; (most transfers stay in one 64 KB (big_getb's and big_putb's always, compose.h's BIG_GET16):
	ora	len+1		; then one transfer, set up at once; one that would reach the next 64 KB, or
	beq	done		; none (len 0: the REU's 0 is 64 KB), takes the loop below)
	clc
	lda	ra
	adc	len
	lda	ra+1
	adc	len+1
	bcs	next
	lda	len
	sta	n
	lda	len+1
	sta	n+1
	jmp	regs		; (its rts returns)
done:	rts

next:	lda	len
	ora	len+1
	bne	more
	rts
more:
	sec			; n: to the next 64 KB boundary (0: a whole bank), at most len
	lda	#0
	sbc	ra
	sta	n
	lda	#0
	sbc	ra+1
	sta	n+1
	ora	n
	beq	all
	lda	n+1
	cmp	len+1
	bcc	set
	bne	all
	lda	n
	cmp	len
	bcc	set
all:	lda	len
	sta	n
	lda	len+1
	sta	n+1
set:	jsr	regs
	clc			; c64 += n, ra += n, len -= n
	lda	c64
	adc	n
	sta	c64
	lda	c64+1
	adc	n+1
	sta	c64+1
	clc
	lda	ra
	adc	n
	sta	ra
	lda	ra+1
	adc	n+1
	sta	ra+1
	bcc	:+
	inc	tmp2
:	sec
	lda	len
	sbc	n
	sta	len
	lda	len+1
	sbc	n+1
	sta	len+1
	jmp	next

; the transfer of n bytes, c64 <-> ra in bank tmp2, command cmd
regs:	php			; (the interrupt off from the first register to the command: it makes
	sei			; transfers of its own, src/lib/reu.c)
	lda	c64
	sta	REC+2
	lda	c64+1
	sta	REC+3
	lda	ra
	sta	REC+4
	lda	ra+1
	sta	REC+5
	lda	tmp2
	sta	REC+6
	lda	n
	sta	REC+7
	lda	n+1
	sta	REC+8
	lda	#0
	sta	REC+10		; (both addresses count)
	lda	cmd
	sta	REC+1
	plp
	rts
