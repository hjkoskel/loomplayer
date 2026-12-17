; loom64 phase 4: actor_sprites' pixel loops (src/gfx/compose.c, whose C does the same on the PC): a
; sprite's part of an actor's slice, rows of spx_nx pixels (C64 colours, $FF transparent) spx_stride
; apart from spx_p, spx_ny rows. GPLv2+.
;   u8 spx_count(void): spx_cnt[c] = the pixels of colour c; the result: nonzero if there are any
;   void spx_tables(void): after spx_bits is set: its tables for spx_pack
;   void spx_pack(void): each row as 3 bytes at spx_d (4 pixels a byte, the first highest; a pixel:
;     spx_bits[its colour], transparent and past spx_nx 0). A full row (12 pixels): 3 unrolled bytes, a
;     pixel's 2 bits from a table for its place in the byte, at its colour AND 31 ($FF, transparent:
;     entry 31, 0).
; (spx_p and spx_d are moved by both.)
        .exportzp _spx_p, _spx_d
        .export _spx_stride, _spx_nx, _spx_ny, _spx_cnt, _spx_bits, _spx_count, _spx_pack, _spx_tables

        .zeropage
_spx_p: .res 2
_spx_d: .res 2

        .bss
_spx_stride: .res 1
_spx_nx: .res 1
_spx_ny: .res 1
_spx_cnt: .res 16
_spx_bits: .res 16
rows:   .res 1
xb:     .res 1
pk:     .res 1
k:      .res 1
ysave:  .res 1
q0:     .res 1
q1:     .res 1

; spx_bits << 6, << 4, << 2, << 0; entry 31 (transparent) 0: in compose's scratch union, whose start
; (W.a.spxt, 128 bytes) is actor_sprites' alone while it runs
        .import _compose_W
t6 = _compose_W
t4 = _compose_W + 32
t2 = _compose_W + 64
t0 = _compose_W + 96

        .code
; spx_p += spx_stride
nextrow:
        lda _spx_p
        clc
        adc _spx_stride
        sta _spx_p
        bcc :+
        inc _spx_p+1
:       rts

_spx_count:
        ldx #15
        lda #0
:       sta _spx_cnt,x
        dex
        bpl :-
        lda _spx_ny
        sta rows
@row:   ldy _spx_nx
        dey
@px:    lda (_spx_p),y
        cmp #$ff
        beq @skip
        tax
        inc _spx_cnt,x
@skip:  dey
        bpl @px
        jsr nextrow
        dec rows
        bne @row
        lda #0          ; any: the counts ORed
        ldx #15
:       ora _spx_cnt,x
        dex
        bpl :-
        ldx #0
        rts

_spx_tables:
        ldx #15
:       lda _spx_bits,x
        sta t0,x
        asl
        asl
        sta t2,x
        asl
        asl
        sta t4,x
        asl
        asl
        sta t6,x
        dex
        bpl :-
        lda #0
        sta t0+31
        sta t2+31
        sta t4+31
        sta t6+31
        rts

; a pixel's bits from table tbl, ORed with pk unless first; y to the next
.macro PIX tbl, first
        lda (_spx_p),y
        and #31
        tax
        lda tbl,x
.ifblank first
        ora pk
.endif
        iny
.endmacro
; 4 pixels from y on: their byte in a
quad:   PIX t6, 1
        sta pk
        PIX t4
        sta pk
        PIX t2
        sta pk
        PIX t0
        rts

_spx_pack:
        lda _spx_ny
        sta rows
        lda _spx_nx
        cmp #12
        beq @full
        jmp @row
@full:  ldy #0
        jsr quad
        sta q0
        jsr quad
        sta q1
        jsr quad
        ldy #2
        sta (_spx_d),y
        dey
        lda q1
        sta (_spx_d),y
        dey
        lda q0
        sta (_spx_d),y
        jsr nextrow
        lda _spx_d      ; spx_d += 3
        clc
        adc #3
        sta _spx_d
        bcc :+
        inc _spx_d+1
:       dec rows
        beq :+
        jmp @full
:       rts
@row:
        ldy #0          ; y: the pixel in the row
        sty xb
@byte:  lda #0
        sta pk
        lda #4
        sta k
@pix:   asl pk
        asl pk
        cpy _spx_nx
        bcs @none
        lda (_spx_p),y
        cmp #$ff
        beq @none
        tax
        lda _spx_bits,x
        ora pk
        sta pk
@none:  iny
        dec k
        bne @pix
        sty ysave
        ldy xb
        lda pk
        sta (_spx_d),y
        ldy ysave
        inc xb
        lda xb
        cmp #3
        bne @byte
        jsr nextrow
        lda _spx_d      ; spx_d += 3
        clc
        adc #3
        sta _spx_d
        bcc :+
        inc _spx_d+1
:       dec rows
        bne @row
        rts
