; loom64: the font's rows, kept in the RAM under the I/O area (segment IOBSS: cfg/loom64.cfg,
; LOOM64PORT.md 16.3.4), read and written with I/O switched out for the copy. Interrupts stay on: the
; interrupt handler sets $01 itself (and puts it back), so it may come in the middle. GPLv2+.
;   void __fastcall__ font_rows(u8 chr, u8 *dst): the 8 rows of character chr to dst
;   void __fastcall__ font_rows_put(u8 chr, const u8 *src): the 8 rows from src
        .export _font_rows, _font_rows_put
        .import popa
        .importzp ptr1, ptr2

FONT_MAX = 128

        .segment "IOBSS"
rows:   .res FONT_MAX * 8

        .code
; ptr2 = rows + chr * 8 (chr from the C stack), ptr1 = the caller's buffer (A/X)
setup:  sta ptr1
        stx ptr1+1
        jsr popa
        ldx #0
        stx ptr2+1
        asl a
        rol ptr2+1
        asl a
        rol ptr2+1
        asl a
        rol ptr2+1
        clc
        adc #<rows
        sta ptr2
        lda ptr2+1
        adc #>rows
        sta ptr2+1
        rts

_font_rows:
        jsr setup
        ldx $01
        lda #$34                ; RAM everywhere: the font under I/O is visible
        sta $01
        ldy #7
:       lda (ptr2),y
        sta (ptr1),y
        dey
        bpl :-
        stx $01
        rts

_font_rows_put:
        jsr setup
        ldx $01
        lda #$34
        sta $01
        ldy #7
:       lda (ptr1),y
        sta (ptr2),y
        dey
        bpl :-
        stx $01
        rts
