; loom64 phase 0 spike: the display interrupt. One raster IRQ walks a table of timed register
; writes built by tools/mkspike: background splits ($D021), sprite multiplexing, and at the
; end of the frame the SID driver's play call (50 Hz). Runs with the ROMs banked out ($01 = $35).
; GPLv2+.
        .export _display_start, _display_stop, _display_frames
        .import _irqtab

TP      = $f7                   ; pointers while setting up (2 bytes each; cc65 uses $02-$1b,
TP2     = $f9                   ; the SID driver $fb-$fc)
DRIVER_PLAY = $1003

        .segment "DATA"
_display_frames: .byte 0        ; counts frames (the C side waits on it)

        .segment "CODE"
; void display_start(void). _irqtab: u8 d015, mc1, mc2, bg0, n, then n entries as columns
; (n bytes each, in this order), sorted by line:
;   line, kind (0 sprite, 1 sprite y only, 2 background, 3 end of frame), hw, x, d010, d01c,
;   y, colour (kind 2: the background), pointer
; $d010 and $d01c are whole register values (tools/mkspike follows them through the frame).
NCOL    = 9
_display_start:
        sei
        lda #$35
        sta $01
        lda #<irq
        sta $fffe
        lda #>irq
        sta $ffff
        lda #<nmi
        sta $fffa
        lda #>nmi
        sta $fffb
        lda #$7f                ; CIA interrupts off
        sta $dc0d
        sta $dd0d
        lda $dc0d
        lda $dd0d
        lda _irqtab
        sta $d015
        lda _irqtab+1
        sta $d025
        lda _irqtab+2
        sta $d026
        lda _irqtab+3
        sta $d021
        ; the column addresses into the handler's code
        lda _irqtab+4
        sta count
        lda #<(_irqtab+5)
        sta TP
        lda #>(_irqtab+5)
        sta TP+1
        ldx #0
:       ldy patch_lo,x          ; the operand of every "lda column,x"
        lda patch_hi,x
        sta TP2+1
        sty TP2
        ldy #1
        lda TP
        sta (TP2),y
        iny
        lda TP+1
        sta (TP2),y
        inx
        cpx #npatch
        beq :+
        lda patch_col,x
        cmp patch_col-1,x
        beq :-
        clc
        lda TP
        adc count
        sta TP
        bcc :-
        inc TP+1
        jmp :-
:       lda #0
        sta idx
        lda c_line0+1           ; the first entry's line
        sta TP2
        lda c_line0+2
        sta TP2+1
        ldy #0
        lda (TP2),y
        sta $d012
        lda #$1b | $20          ; bitmap mode, display on, raster bit 8 = 0
        sta $d011
        lda #1
        sta $d01a
        sta $d019
        cli
        rts

_display_stop:
        sei
        lda #0
        sta $d01a
        sta $d015
        lda #$ff
        sta $d019
        lda #$0b                ; display off
        sta $d011
        lda #0                  ; silence
        sta $d418
        lda #$37
        sta $01
        lda #$81                ; the KERNAL's timer interrupt back
        sta $dc0d
        cli
        rts

nmi:    rti

irq:    sta ra+1
        stx rx+1
        sty ry+1
        asl $d019
        ldx idx
entry:
c_kind: lda $ffff,x
        bne other
c_hw:   ldy $ffff,x
c_col:  lda $ffff,x
        sta $d027,y
c_ptr:  lda $ffff,x
        sta $c3f8,y
        tya
        asl
        tay
c_y:    lda $ffff,x
        sta $d001,y
c_x:    lda $ffff,x
        sta $d000,y
c_d010: lda $ffff,x
        sta $d010
c_d01c: lda $ffff,x
        sta $d01c
next:   inx
c_line: lda $ffff,x
        bit $d011               ; past line 255: every entry left is due (all lines < 256)
        bmi entry
        cmp $d012
        bcc entry
        beq entry
setline:
        sta $d012
        stx idx
ra:     lda #0
rx:     ldx #0
ry:     ldy #0
        rti
other:  cmp #2
        beq back
        bcs frame
c_hw1:  lda $ffff,x             ; y only
        asl
        tay
c_y1:   lda $ffff,x
        sta $d001,y
        jmp next
back:
c_col1: lda $ffff,x
        sta $d021
        jmp next
frame:  lda #0
        sta idx
        inc _display_frames
c_line0:
        lda $ffff               ; the first entry's line, then the music
        sta $d012
        jsr DRIVER_PLAY
        jmp ra

; every "lda column,x" with its column number (columns follow each other, count bytes apart)
patch_lo:  .byte <c_line0, <c_line, <c_kind, <c_hw, <c_hw1, <c_x, <c_d010, <c_d01c, <c_y, <c_y1, <c_col, <c_col1, <c_ptr
patch_hi:  .byte >c_line0, >c_line, >c_kind, >c_hw, >c_hw1, >c_x, >c_d010, >c_d01c, >c_y, >c_y1, >c_col, >c_col1, >c_ptr
patch_col: .byte 0, 0, 1, 2, 2, 3, 4, 5, 6, 6, 7, 7, 8
npatch = * - patch_col

        .segment "BSS"
count:  .res 1
idx:    .res 1

        .segment "DRIVER"
        .incbin "driver.bin"            ; from ../build/loom64/spike (the Makefile)
