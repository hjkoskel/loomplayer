; loom64: CRC-16/CCITT-FALSE (polynomial $1021), as tools/mkdisks/write.go computes it, four bits at a
; time from a 32-byte table (a byte table took 512 bytes of RAM). GPLv2+.
;   void crc16_init(void): nothing to do (kept for the callers);
;   crc16_ptr: where to read (C: extern unsigned char *crc16_ptr; #pragma zpsym), crc16: the CRC so far
;   (start: $FFFF); void __fastcall__ crc16_add(unsigned len): adds len bytes, advancing crc16_ptr.
        .exportzp _crc16_ptr
        .export _crc16, _crc16_init, _crc16_add

        .zeropage
_crc16_ptr: .res 2
n:      .res 2
b:      .res 1
t:      .res 1

        .bss
_crc16: .res 2

        .rodata
; T[i] = i << 12 shifted through the polynomial four times
tlo:    .byte $00,$21,$42,$63,$84,$a5,$c6,$e7,$08,$29,$4a,$6b,$8c,$ad,$ce,$ef
thi:    .byte $00,$10,$20,$30,$40,$50,$60,$70,$81,$91,$a1,$b1,$c1,$d1,$e1,$f1

        .code
_crc16_init:
        rts

; crc = crc << 4 ^ T[X]
step:   lda _crc16+1
        asl a
        asl a
        asl a
        asl a
        sta t
        lda _crc16
        lsr a
        lsr a
        lsr a
        lsr a
        ora t
        eor thi,x
        sta _crc16+1
        lda _crc16
        asl a
        asl a
        asl a
        asl a
        eor tlo,x
        sta _crc16
        rts

; X = crc >> 12 ^ A (A: a nibble)
index:  sta t
        lda _crc16+1
        lsr a
        lsr a
        lsr a
        lsr a
        eor t
        tax
        rts

_crc16_add:
        sta n
        stx n+1
        ora n+1
        beq @done
        ldy #0
@loop:  lda (_crc16_ptr),y      ; the high nibble, then the low one
        sta b
        lsr a
        lsr a
        lsr a
        lsr a
        jsr index
        jsr step
        lda b
        and #$0f
        jsr index
        jsr step
        iny
        bne :+
        inc _crc16_ptr+1
:       lda n                   ; n--
        bne :+
        dec n+1
:       dec n
        lda n
        ora n+1
        bne @loop
        tya                     ; crc16_ptr += what is left in Y
        clc
        adc _crc16_ptr
        sta _crc16_ptr
        bcc @done
        inc _crc16_ptr+1
@done:  rts
