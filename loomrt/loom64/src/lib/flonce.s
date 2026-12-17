; loom64: the fast loader's install as a constructor in the ONCE segment (GPLv2+), the same as
; src/lib/flinstall.c (fl_install) through the KERNAL directly, so no library code stays behind.
; cc65's startup runs the constructors, then clears BSS, which lies over ONCE: the install (the drive
; code with it, src/lib/d1581bin.s built into ONCE) costs no RAM afterwards. Its result is in fl_status
; (in DATA, which BSS does not clear): 0 = the drive runs the loader, 1 = no drive, 2 = upload failed.
; After it nothing may use the KERNAL's serial routines: the drive speaks only the loader's protocol.
        .export _fl_status
        .import _fl_drive, _fl_drive_size, _fl_init
        .constructor fl_once

SETLFS = $ffba
SETNAM = $ffbd
OPEN   = $ffc0
CHKOUT = $ffc9
CLRCHN = $ffcc
CHROUT = $ffd2
DRIVE_AT = $0500

        .zeropage
ptr:    .res 2

        .data
_fl_status: .byte $ff

        .segment "ONCE"
off:    .res 2                  ; (ONCE is RAM: the install's own variables)
n:      .res 1
ysave:  .res 1

fl_once:
        lda #15                 ; open 15,8,15,""
        ldx #8
        ldy #15
        jsr SETLFS
        lda #0
        jsr SETNAM
        jsr OPEN
        bcc :+
        lda #1
        sta _fl_status
        rts
:       lda #0
        sta off
        sta off+1
@chunk: sec                     ; n = what is left, at most 32
        lda _fl_drive_size
        sbc off
        sta n
        lda _fl_drive_size+1
        sbc off+1
        bne @full
        lda n
        beq @exec
        cmp #32
        bcc @write
@full:  lda #32
        sta n
@write: ldx #15                 ; "M-W", the address, n, the bytes
        jsr CHKOUT
        bcc :+
        jmp @err
:       lda #$4d
        jsr CHROUT
        lda #$2d
        jsr CHROUT
        lda #$57
        jsr CHROUT
        lda off
        clc
        adc #<DRIVE_AT
        jsr CHROUT
        lda off+1
        adc #>DRIVE_AT
        jsr CHROUT
        lda n
        jsr CHROUT
        clc
        lda #<_fl_drive
        adc off
        sta ptr
        lda #>_fl_drive
        adc off+1
        sta ptr+1
        ldy #0
@byte:  lda (ptr),y
        sty ysave
        jsr CHROUT
        ldy ysave
        iny
        cpy n
        bne @byte
        jsr CLRCHN
        clc
        lda off
        adc n
        sta off
        bcc :+
        inc off+1
:       jmp @chunk
@exec:  ldx #15                 ; "M-E", the address
        jsr CHKOUT
        bcc :+
        jmp @err
:       lda #$4d
        jsr CHROUT
        lda #$2d
        jsr CHROUT
        lda #$45
        jsr CHROUT
        lda #<DRIVE_AT
        jsr CHROUT
        lda #>DRIVE_AT
        jsr CHROUT
        jsr CLRCHN
        jsr _fl_init
        lda #0
        sta _fl_status
        rts
@err:   jsr CLRCHN
        lda #2
        sta _fl_status
        rts
