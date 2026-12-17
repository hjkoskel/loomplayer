; loom64 phase 4: a screen row's 40 cells (src/gfx/compose.h Cell: 8 bitmap bytes, screen byte,
; colour byte) to and from the display: the bitmap at $E000, the screen at $C000, colour RAM at $D800
; (src/p4/plat.c; the KERNAL switched out, the I/O in). GPLv2+.
;   void __fastcall__ disp_put(u8 row, const Cell *cells)
;   void __fastcall__ disp_get(u8 row, Cell *cells): the colours' high nibbles cleared
        .export _disp_put, _disp_get
        .import popa
        .importzp ptr1, ptr2, ptr3, ptr4, tmp1

        .rodata
r40lo:  .repeat 25, I
        .byte <(I * 40)
        .endrep
r40hi:  .repeat 25, I
        .byte >(I * 40)
        .endrep
r320lo: .repeat 25, I
        .byte <(I * 320)
        .endrep
r320hi: .repeat 25, I
        .byte >(I * 320)
        .endrep

        .code
; ptr1 = the cells (A/X), ptr2 = the row's bitmap, ptr3 its screen, ptr4 its colours (the row from the
; C stack), tmp1 = 0 (the cell)
setup:  sta ptr1
        stx ptr1+1
        jsr popa
        tax
        lda r40lo,x
        sta ptr3
        sta ptr4
        lda r40hi,x
        clc
        adc #$c0
        sta ptr3+1
        lda r40hi,x
        clc
        adc #$d8
        sta ptr4+1
        lda r320lo,x
        sta ptr2
        lda r320hi,x
        clc
        adc #$e0
        sta ptr2+1
        lda #0
        sta tmp1
        rts

; the next cell: ptr1 += 10, ptr2 += 8, tmp1 + 1; Z set after the last
next:   clc
        lda ptr1
        adc #10
        sta ptr1
        bcc :+
        inc ptr1+1
        clc
:       lda ptr2
        adc #8
        sta ptr2
        bcc :+
        inc ptr2+1
:       inc tmp1
        lda tmp1
        cmp #40
        rts

_disp_put:
        jsr setup
@cell:  ldy #0
        .repeat 8
        lda (ptr1),y
        sta (ptr2),y
        iny
        .endrep
        lda (ptr1),y    ; (y = 8) the screen byte
        tax
        iny
        lda (ptr1),y    ; the colour
        ldy tmp1
        sta (ptr4),y
        txa
        sta (ptr3),y
        jsr next
        bne @cell
        rts

_disp_get:
        jsr setup
@cell:  ldy #0
        .repeat 8
        lda (ptr2),y
        sta (ptr1),y
        iny
        .endrep
        ldy tmp1
        lda (ptr3),y
        tax
        lda (ptr4),y
        and #$0f
        ldy #9
        sta (ptr1),y
        dey
        txa
        sta (ptr1),y
        jsr next
        bne @cell
        rts
