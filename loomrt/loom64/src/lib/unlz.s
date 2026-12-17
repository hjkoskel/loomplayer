; loom64: the LZ decoder (format: tools/lz/lz.go). GPLv2+.
;   lz_src, lz_dst: where to read and write (C: extern unsigned char *lz_src, *lz_dst; #pragma zpsym);
;   void __fastcall__ unlz(unsigned len): writes len bytes; lz_src and lz_dst end past what was used.
;   void __fastcall__ unlz_stream(unsigned len): the same, reading from a buffer that the function
;     lz_refill points to (void (*lz_refill)(void), the caller's: res.c) fills again whenever lz_src
;     reaches lz_limit; a token reads at most 129 bytes, so the refill sets lz_limit 129 bytes before
;     the end of what the buffer holds.
        .exportzp _lz_src, _lz_dst, _lz_limit, _lz_refill
        .export _unlz, _unlz_stream

        .zeropage
_lz_src: .res 2
_lz_dst: .res 2
_lz_limit: .res 2
_lz_refill: .res 2              ; (in zero page: "jmp (v)" fails across a page)
end:    .res 2
cp:     .res 2
cnt:    .res 1

        .code
call:   jmp (_lz_refill)

_unlz:  ldy #$ff                ; no refills
        sty _lz_limit
        sty _lz_limit+1
_unlz_stream:
        clc
        adc _lz_dst
        sta end
        txa
        adc _lz_dst+1
        sta end+1
token:  lda _lz_dst
        cmp end
        bne :+
        lda _lz_dst+1
        cmp end+1
        bne :+
        rts
:       lda _lz_src+1           ; the buffer's end near: refill it
        cmp _lz_limit+1
        bcc :+
        bne refill
        lda _lz_src
        cmp _lz_limit
        bcc :+
refill: jsr call
:       ldy #0
        lda (_lz_src),y
        bmi match
        ; literals: t+1 of them
        tax
        inx
        stx cnt
        inc _lz_src             ; past the token
        bne :+
        inc _lz_src+1
:       ldy #0
:       lda (_lz_src),y
        sta (_lz_dst),y
        iny
        cpy cnt
        bne :-
        tya
        clc
        adc _lz_src
        sta _lz_src
        bcc :+
        inc _lz_src+1
:       jmp advance

match:  cmp #$c0
        bcs far
        and #$3f                ; near: length (t&$3f)+2, one offset byte
        adc #2                  ; (carry clear)
        sta cnt
        iny
        lda (_lz_src),y         ; o: the copy starts o+1 back, at dst + ~o
        eor #$ff
        clc
        adc _lz_dst
        sta cp
        lda _lz_dst+1
        adc #$ff
        sta cp+1
        lda #2
        bne copy
far:    and #$3f                ; far: length (t&$3f)+3, a 16-bit offset
        clc
        adc #3
        sta cnt
        iny
        lda (_lz_src),y
        eor #$ff
        clc
        adc _lz_dst
        sta cp
        iny
        lda (_lz_src),y
        eor #$ff
        adc _lz_dst+1
        sta cp+1
        lda #3
copy:   clc                     ; past the token and its offset
        adc _lz_src
        sta _lz_src
        bcc :+
        inc _lz_src+1
:       ldy #0                  ; forwards, byte by byte: an overlapping copy repeats
:       lda (cp),y
        sta (_lz_dst),y
        iny
        cpy cnt
        bne :-
advance:
        tya                     ; dst += the bytes written
        clc
        adc _lz_dst
        sta _lz_dst
        bcc :+
        inc _lz_dst+1
:       jmp token
