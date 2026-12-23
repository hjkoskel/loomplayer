; loom64: the LZ decoder (format: tools/lz/lz.go). GPLv2+.
;   lz_src, lz_dst: where to read and write (C: extern unsigned char *lz_src, *lz_dst; #pragma zpsym);
;   void __fastcall__ unlz(unsigned len): writes len bytes; lz_src and lz_dst end past what was used.
;   void __fastcall__ unlz_stream(unsigned len): the same, reading from a buffer that the function
;     lz_refill points to (void (*lz_refill)(void), the caller's: res.c) fills again whenever lz_src
;     reaches lz_limit; a token reads at most 129 bytes, so the refill sets lz_limit 129 bytes before
;     the end of what the buffer holds.
; Assembled with LZ_REU (an REU address: 128 bytes there are its own), runs of LONG bytes and more are copied
; by the REU, out and back (about 80 cycles and 2 a byte; the loop: 18 a byte): the game and the p4 test build,
; where it is in res.c unpack's overlay bank (tools/ovl/ovlsplit.py: hence the .procs). Without it (the disk checks
; and the room browser run without an REU), by the loop. With LZ_ONCE: the game's start-up's own (src/game/boot.s
; unpacks the overlay banks with it; the Makefile renames it and puts it in the ONCE segment).
.ifdef LZ_ONCE
        .importzp _lz_src, _lz_dst, _lz_limit, _lz_refill, ptr3, ptr4
end     = ptr3
cp      = ptr4
.else
        .exportzp _lz_src, _lz_dst, _lz_limit, _lz_refill
.endif
        .export _unlz
        .export _unlz_stream

.ifndef LZ_ONCE
        .zeropage
_lz_src: .res 2
_lz_dst: .res 2
_lz_limit: .res 2
_lz_refill: .res 2              ; (in zero page: "jmp (v)" fails across a page)
end:    .res 2
cp:     .res 2
.endif
.ifdef LZ_REU
back:   .res 1                  ; how far back the match is, - 1 (255: that or more)
left:   .res 1
REC     = $df00
LONG    = 6
.endif

.segment        "CODE"
.proc   _unlz: near
        ldy #$ff                ; no refills
        sty _lz_limit
        sty _lz_limit+1
        jmp _unlz_stream
.endproc

.segment        "CODE"
.proc   _unlz_stream: near
        clc
        adc _lz_dst
        sta end
        txa
        adc _lz_dst+1
        sta end+1
token:  lda _lz_dst
        cmp end
        beq last
more:   lda _lz_src+1           ; the buffer's end near: refill it
        cmp _lz_limit+1
        bcs near
read:   ldy #0
        lda (_lz_src),y
        bmi match
        inc _lz_src             ; past the token
        bne :+
        inc _lz_src+1
:
.ifdef LZ_REU
        cmp #LONG-1
        bcs longlit
.endif
        tax                     ; literals: X+1 of them
:       lda (_lz_src),y
        sta (_lz_dst),y
        iny
        dex
        bpl :-
        tya
        clc
        adc _lz_src
        sta _lz_src
        bcc wrote
        inc _lz_src+1
wrote:  tya                     ; dst += the bytes written
wrotea: clc
        adc _lz_dst
        sta _lz_dst
        bcc token
        inc _lz_dst+1
        bne token               ; (always)

last:   lda _lz_dst+1
        cmp end+1
        bne more
        rts

call:   jmp (_lz_refill)

near:   bne :+                  ; (the high byte's)
        lda _lz_src
        cmp _lz_limit
        bcc read
:       jsr call
        jmp read

.ifdef LZ_REU
longlit:
        tax                     ; X = the count: from cp, src past them
        inx
        lda _lz_src
        sta cp
        lda _lz_src+1
        sta cp+1
        txa
        clc
        adc _lz_src
        sta _lz_src
        bcc apart
        inc _lz_src+1
apart:  jsr dma
        txa
        jmp wrotea
.endif

match:  cmp #$c0
        bcs far
        and #$3f                ; near: length (t&$3f)+2, one offset byte
        adc #2                  ; (carry clear)
        tax
        iny
        lda (_lz_src),y         ; o: the copy starts o+1 back, at dst + ~o
.ifdef LZ_REU
        sta back
.endif
        eor #$ff
        clc
        adc _lz_dst
        sta cp
        lda _lz_dst+1
        adc #$ff
        sta cp+1
        lda #2
        bne past                ; (always)
far:    and #$3f                ; far: length (t&$3f)+3, a 16-bit offset
        adc #2                  ; (carry set)
        tax
        iny
        lda (_lz_src),y
.ifdef LZ_REU
        sta back
.endif
        eor #$ff
        clc
        adc _lz_dst
        sta cp
        iny
        lda (_lz_src),y
.ifdef LZ_REU
        beq :+
        ldy #$ff
        sty back
:
.endif
        eor #$ff
        adc _lz_dst+1
        sta cp+1
        lda #3
past:   clc                     ; past the token and its offset
        adc _lz_src
        sta _lz_src
        bcc :+
        inc _lz_src+1
:
.ifdef LZ_REU
        cpx #LONG
        bcs long
.endif
loop:   ldy #0                  ; X bytes forwards, one by one: an overlapping copy repeats
:       lda (cp),y
        sta (_lz_dst),y
        iny
        dex
        bne :-
        jmp wrote

.ifdef LZ_REU
long:   txa                     ; a match of X: from more than X back?
        clc
        sbc back
        bcc apart
        beq apart
        lda back                ; no: it repeats back + 1 bytes
        beq fill
        cmp #7
        bcc loop
        stx left                ; as many as there are, then twice as many, ...
        tax
        inx
@more:  jsr dma
        txa
        clc
        adc _lz_dst
        sta _lz_dst
        bcc :+
        inc _lz_dst+1
:       txa
        eor #$ff
        sec
        adc left
        sta left
        beq @done
        txa
        asl a
        tax
        cpx left
        bcc @more
        ldx left
        bne @more               ; (always)
@done:  jmp token

fill:   php                     ; X times the byte before dst (cp): out, then in from that one address
        sei
        lda cp
        sta REC+2
        lda cp+1
        sta REC+3
        lda #<LZ_REU
        sta REC+4
        lda #>LZ_REU
        sta REC+5
        lda #^LZ_REU
        sta REC+6
        ldy #1
        sty REC+7
        dey
        sty REC+8
        sty REC+10
        lda #$b0                ; (the registers stay as they are set)
        sta REC+1
        lda _lz_dst
        sta REC+2
        lda _lz_dst+1
        sta REC+3
        stx REC+7
        lda #$40
        sta REC+10
        lda #$91
        sta REC+1
        sty REC+10
        plp
        txa
        jmp wrotea

; X bytes from cp to dst through the REU (X stays; the interrupt makes transfers of its own: off meanwhile)
dma:    php
        sei
        lda cp
        sta REC+2
        lda cp+1
        sta REC+3
        lda #<LZ_REU
        sta REC+4
        lda #>LZ_REU
        sta REC+5
        lda #^LZ_REU
        sta REC+6
        stx REC+7
        ldy #0
        sty REC+8
        sty REC+10
        lda #$b0
        sta REC+1
        lda _lz_dst
        sta REC+2
        lda _lz_dst+1
        sta REC+3
        lda #$91
        sta REC+1
        plp
        rts
.endif
.endproc
