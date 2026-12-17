; loom64 phase 4: the sprite blocks under the I/O area ($D000 + 64 n, n < 41: cfg/loom64.cfg), written
; and read with I/O switched out for the copy (as src/gfx/iofont.s). GPLv2+.
;   void __fastcall__ spr_put(u8 n, const u8 *data): 63 bytes into block n
;   void __fastcall__ spr_get(u8 n, u8 *data): block n's 63 bytes
        .export _spr_put, _spr_get
        .import popa
        .importzp ptr1, ptr2

        .code
; ptr1 = the caller's buffer (A/X), ptr2 = $D000 + 64 n (n from the C stack)
setup:  sta ptr1
        stx ptr1+1
        jsr popa
        ldx #0
        stx ptr2
        lsr a           ; 64 n = n << 6: the high byte n >> 2, the low (n & 3) << 6
        ror ptr2
        lsr a
        ror ptr2
        clc
        adc #$d0
        sta ptr2+1
        rts

_spr_put:
        jsr setup
        ldx $01
        lda #$34
        sta $01
        ldy #62
:       lda (ptr1),y
        sta (ptr2),y
        dey
        bpl :-
        stx $01
        rts

_spr_get:
        jsr setup
        ldx $01
        lda #$34
        sta $01
        ldy #62
:       lda (ptr2),y
        sta (ptr1),y
        dey
        bpl :-
        stx $01
        rts
