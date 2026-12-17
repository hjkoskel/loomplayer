; loom64 room browser: the display (phase 2). GPLv2+.
; Multicolour bitmap in VIC bank 3: screen RAM $C000, bitmap $E000 (under the KERNAL, which is
; switched out: $01 = $35). A raster interrupt sets $D021 to the room's background colour for the
; room area (screen lines 16 .. 16 + room height) and back to black below it; it counts frames.
; Each interrupt comes two lines early and waits for its line to begin, so the colour changes in
; the border, before the line is drawn. Both lines are badlines: the write must land before cycle
; 15, when the VIC stops the CPU (measured in VICE: cycles 3-9). The spare line absorbs a late start
; (another interrupt, or a long instruction in the program).
;
;   void display_init(void)       VIC set up, interrupt on (the KERNAL must be out already)
;   display_bg, display_lines     the room's background colour and height in lines (0: no room)
;   display_frames                frames since display_init (u16, 50 Hz: the PAL port's only clock;
;                                 the game tick will be 5 frames)

        .export _display_init, _display_bg, _display_lines, _display_frames

RASTER0 = 51                    ; raster line of screen line 0
TOP     = RASTER0 + 16          ; the room's first line

        .segment "DATA"
_display_bg:     .byte 0
_display_lines:  .byte 0
_display_frames: .word 0
state:           .byte 0
below:           .byte 0

        .segment "CODE"

_display_init:
        sei
        lda #$7f                ; no CIA interrupts
        sta $dc0d
        sta $dd0d
        lda $dc0d
        lda $dd0d
        lda $dd00               ; VIC bank 3 ($C000-$FFFF)
        and #$fc
        sta $dd00
        lda #$08                ; screen $C000, bitmap $E000
        sta $d018
        lda #$18                ; multicolour, 40 columns
        sta $d016
        lda #$3b                ; bitmap, 25 rows, display on (raster bit 8 clear)
        sta $d011
        lda #0
        sta $d020
        sta $d021
        sta $d015               ; no sprites
        sta state
        lda #<irq
        sta $fffe
        lda #>irq
        sta $ffff
        lda #<nmi
        sta $fffa
        lda #>nmi
        sta $fffb
        lda #TOP - 2
        sta $d012
        lda #1
        sta $d01a
        sta $d019
        cli
        rts

irq:    pha
        txa
        pha
        lda state
        bne @bottom
        ; the room's top: its background colour, then wait for its bottom
        lda _display_lines
        beq @frame              ; no room shown
        ldx _display_bg
        lda #TOP                ; the change must come between lines, not along the one above
@w1:    cmp $d012
        bne @w1
        stx $d021
        lda _display_lines
        clc
        adc #TOP
        sta below               ; the first line below the room
        sec
        sbc #2
        sta $d012
        inc state
        bne @done
@bottom:
        ldx #0
        lda below
@w2:    cmp $d012
        bne @w2
        stx $d021
        stx state
@frame: lda #TOP - 2
        sta $d012
        inc _display_frames
        bne @done
        inc _display_frames+1
@done:  lda #1
        sta $d019
        pla
        tax
        pla
nmi:    rti
