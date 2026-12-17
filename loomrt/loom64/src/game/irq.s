; loom64 game: the display interrupt (LOOM64PLAYABLE.md step 1). One raster interrupt walks the frame's
; display program, the compose's (src/gfx/compose.c gfx_irq_table): sprite entries (a hardware sprite's
; colour, block, position, then $D010 and $D01C whole), background splits ($D021), and the frame's end
; (line 252: the frame count; the music in step 3). The handler is the phase 0 spike's
; (src/spike/display.s), whose timing loomrt's C64 mode models, with its table's columns at fixed
; places (NDP entries apart) and $01 set to $35 for its time: the game reads the RAM under the I/O area
; with $01 = $34, interrupts on (src/gfx/iofont.s, src/p4/spr.s).
;
; The program shown is in irq_tab. A new one is made in RAM after a compose, put into the REU at
; IRQ_STAGE, and irq_swap fetches it into irq_tab just after a frame's end, where the program is not
; read until its first line.
;
;   void irq_start(void): VIC bank 3, bitmap mode, the interrupt on; the screen blank until irq_swap
;   void irq_swap(void): the program at IRQ_STAGE in the REU into irq_tab at the next frame's end
;   u8 irq_frames: counts frames
;
; The input (LOOM64PLAYABLE.md step 2), at each frame's end: the joysticks in ports 2 and 1 move the
; cursor (game pixels, 0-319 x 0-199) STEP pixels a frame, at a constant speed (no acceleration); each
; press of fire counts a click. The cursor's sprite follows at
; once when the frame's program gives it a hardware sprite of its own (the header's entry: then nothing
; else depends on where it is): its entry and the registers are set from the cursor, not the compose.
;   u16 irq_curx; u8 irq_cury: the cursor; u8 irq_clicks: fire presses (counts up, wraps)
;   u8 irq_live: 0 = the cursor's sprite where the compose put it (a replay's test build)
; The keyboard, scanned when no stick is pressed (the sticks share its lines): the cursor keys move the
; cursor (with shift: left, up) and Return is fire, as a stick's; a key newly pressed is the game's key
; (ScummVM's codes: ASCII; shift: capitals, < and >; ctrl: letters 1-26; Run/Stop 27 (Esc); F1 F3 F5 F7
; as $F1 $F3 $F5 $F7, with shift $F2 .. $F8, for the game's F1-F8, 315-322).
;   u8 irq_key: the last key (0: none; the game takes it)
; GPLv2+.
        .export _irq_start, _irq_swap, _irq_frames, _irq_tab
        .import sid_play
        .export _irq_curx, _irq_cury, _irq_clicks, _irq_live, _irq_key

NDP     = 49                    ; (compose.c NDP: MAX_VS + 8)
TAB_SIZE = 8 + 9 * NDP          ; d015, mc1, mc2, the count, bg0, the cursor's entry, hotspot x, y; the columns
STEP    = 2                     ; the cursor's speed: game pixels a frame, the same however long a direction is held
SPRX0   = 24                    ; (compose.c: sprite registers of screen pixel 0)
SPRY0   = 50
IRQ_STAGE_BANK = $1f            ; IRQ_STAGE = $1F0000 (src/game/main.c)
FRAME_END = 252
REU     = $df00

        .segment "BSS"
_irq_tab: .res TAB_SIZE
H_CUR   = _irq_tab + 5
H_HX    = _irq_tab + 6
H_HY    = _irq_tab + 7
T_LINE  = _irq_tab + 8
T_KIND  = T_LINE + NDP
T_HW    = T_KIND + NDP
T_X     = T_HW + NDP
T_D010  = T_X + NDP
T_D01C  = T_D010 + NDP
T_Y     = T_D01C + NDP
T_COL   = T_Y + NDP
T_PTR   = T_COL + NDP
idx:    .res 1
_irq_frames: .res 1
_irq_curx: .res 2
_irq_cury: .res 1
_irq_clicks: .res 1
_irq_live: .res 1
_irq_key: .res 1
mat:    .res 8                  ; the keyboard's columns now (0 = pressed), and before
prev:   .res 8
kmod:   .res 1                  ; bit 6 shift, bit 7 ctrl
dirs:   .res 1
ktmp:   .res 1
joy:    .res 1                  ; the sticks' lines, 1 = pressed (bits 0 up, 1 down, 2 left, 3 right, 4 fire)
step:   .res 1                  ; (the cursor's step; then a scratch byte)
sx:     .res 2                  ; the cursor sprite's x (9 bits), y
sy:     .res 1

        .segment "CODE"
_irq_start:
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
        lda #$2b                ; bitmap, 25 rows, blank (raster bit 8 clear)
        sta $d011
        lda #0
        sta $d020
        sta $d021
        sta $d015
        sta $d017
        sta $d01b
        sta $d01d
        sta idx
        sta _irq_frames
        sta T_COL               ; the program until the first swap: the background black at the
        lda #FRAME_END          ; frame's end, then the end
        sta T_LINE
        sta T_LINE+1
        lda #2
        sta T_KIND
        lda #3
        sta T_KIND+1
        lda #$ff
        sta H_CUR               ; (no cursor to move)
        lda #160                ; the cursor in the middle
        sta _irq_curx
        lda #100
        sta _irq_cury
        lda #<irq
        sta $fffe
        lda #>irq
        sta $ffff
        lda #<nmi
        sta $fffa
        lda #>nmi
        sta $fffb
        lda #FRAME_END
        sta $d012
        lda #1
        sta $d01a
        lda #$ff
        sta $d019
        cli
        rts

_irq_swap:
        lda _irq_frames
@wait:  cmp _irq_frames
        beq @wait
        sei
        lda #<_irq_tab
        sta REU+2
        lda #>_irq_tab
        sta REU+3
        lda #0
        sta REU+4
        sta REU+5
        sta REU+$a
        lda #IRQ_STAGE_BANK
        sta REU+6
        lda #<TAB_SIZE
        sta REU+7
        lda #>TAB_SIZE
        sta REU+8
        lda #$91                ; REU to C64, at once
        sta REU+1
        lda _irq_tab
        sta $d015
        lda _irq_tab+1
        sta $d025
        lda _irq_tab+2
        sta $d026
        lda _irq_tab+4          ; (the background at the top: a frame may have no entry for it)
        sta $d021
        lda #0
        sta idx
        lda T_LINE
        sta $d012
        lda #$3b                ; the screen on
        sta $d011
        jsr cursor              ; (the program has the cursor where the tick read it: where it is now)
        cli
        rts

nmi:    rti

irq:    sta ra+1
        stx rx+1
        sty ry+1
        lda $01
        sta r01+1
        lda #$35
        sta $01
        asl $d019
        ldx idx
entry:  lda T_KIND,x
        bne other
        ldy T_HW,x
        lda T_COL,x
        sta $d027,y
        lda T_PTR,x
        sta $c3f8,y
        tya
        asl
        tay
        lda T_Y,x
        sta $d001,y
        lda T_X,x
        sta $d000,y
        lda T_D010,x
        sta $d010
        lda T_D01C,x
        sta $d01c
; the next entry: due (the raster at its line or past it) or the interrupt at its line. The raster's low
; byte is read before its bit 8: a line 255 that turns 256 between the two reads is then due (bit 8
; set), where the other order read line 256 as 0 and waited a whole frame (the spike's handler)
next:   inx
        ldy $d012
        bit $d011               ; past line 255: every entry left is due (all lines < 256)
        bmi entry
        tya
        cmp T_LINE,x            ; the raster less the line
        bcs entry
        lda T_LINE,x
        sta $d012
        stx idx
exit:
r01:    lda #$35
        sta $01
ra:     lda #0
rx:     ldx #0
ry:     ldy #0
        rti
other:  cmp #2
        beq back
        bcs frame
        lda T_HW,x              ; (kind 1, a sprite's y alone: the compose makes none)
        asl
        tay
        lda T_Y,x
        sta $d001,y
        jmp next
back:   lda T_COL,x
        sta $d021
        jmp next
frame:  lda #0
        sta idx
        inc _irq_frames
        lda T_LINE
        sta $d012
        jsr input
        jsr sid_play            ; the sounds (src/game/sid.s), 50 Hz
        jmp exit

; --- the input, at a frame's end ---
input:  lda #$ff                ; (no keyboard column driven: port 1 reads its stick alone)
        sta $dc00
        lda $dc00
        and $dc01
        eor #$ff
        and #$1f
        bne :+
        jsr keys                ; (no stick: the keyboard, as lines)
:       tay                     ; (the lines, kept in y)
        and #$10                ; fire: a press counts a click
        beq :+
        bit joy
        bne :+
        inc _irq_clicks
:       sty joy
        tya
        and #$0f
        bne :+
        rts                     ; (no direction: the cursor stays)
:       lda #STEP
        sta step
        tya
        lsr                     ; up
        bcc @nup
        pha
        lda _irq_cury
        sec
        sbc step
        bcs :+
        lda #0
:       sta _irq_cury
        pla
@nup:   lsr                     ; down
        bcc @ndn
        pha
        lda _irq_cury
        clc
        adc step
        cmp #200
        bcc :+
        lda #199
:       sta _irq_cury
        pla
@ndn:   lsr                     ; left
        bcc @nlt
        pha
        lda _irq_curx
        sec
        sbc step
        sta _irq_curx
        lda _irq_curx+1
        sbc #0
        bpl :+
        lda #0
        sta _irq_curx
:       sta _irq_curx+1
        pla
@nlt:   lsr                     ; right
        bcc @nrt
        lda _irq_curx
        clc
        adc step
        sta _irq_curx
        lda _irq_curx+1
        adc #0
        sta _irq_curx+1
        beq @nrt
        lda _irq_curx           ; (at most 319: $13F)
        cmp #$40
        bcc @nrt
        lda #$3f
        sta _irq_curx
@nrt:
; the cursor's sprite where the cursor is, if it has a hardware sprite of its own
cursor: lda _irq_live
        beq @done
        ldx H_CUR
        cpx #$ff
        beq @done
        clc                     ; x = SPRX0 + cursor - hotspot (9 bits)
        lda _irq_curx
        adc #SPRX0
        sta sx
        lda _irq_curx+1
        adc #0
        sta sx+1
        sec
        lda sx
        sbc H_HX
        sta sx
        sta T_X,x
        lda sx+1
        sbc #0
        and #1
        sta sx+1
        clc                     ; y = SPRY0 + cursor - hotspot
        lda _irq_cury
        adc #SPRY0
        sec
        sbc H_HY
        sta sy
        sta T_Y,x
        lda T_HW,x
        tay
        asl
        tax
        lda sx
        sta $d000,x
        lda sy
        sta $d001,x
        lda bits,y              ; $D010's bit in every entry and the register
        ldy sx+1
        bne @set
        eor #$ff
        sta step
        and $d010
        sta $d010
        ldx #NDP - 1
:       lda T_D010,x
        and step
        sta T_D010,x
        dex
        bpl :-
@done:  rts
@set:   sta step
        ora $d010
        sta $d010
        ldx #NDP - 1
:       lda T_D010,x
        ora step
        sta T_D010,x
        dex
        bpl :-
        rts
bits:   .byte 1, 2, 4, 8, 16, 32, 64, 128

; --- the keyboard: A = the lines the cursor keys and Return make (as a stick's); irq_key set by a new key
keys:   ldx #7
@col:   lda bits,x
        eor #$ff
        sta $dc00
        lda $dc01
        sta mat,x
        dex
        bpl @col
        lda #$ff
        sta $dc00
        lda #0
        sta kmod
        sta dirs
        lda mat+1               ; shift: left (column 1 row 7) or right (column 6 row 4)
        bpl @sh
        lda mat+6
        and #$10
        bne @nsh
@sh:    lda #$40
        sta kmod
@nsh:   lda mat+7               ; ctrl: column 7 row 2
        and #$04
        bne :+
        lda kmod
        ora #$80
        sta kmod
:       lda mat+0               ; Return (row 1): fire
        and #$02
        bne :+
        lda #$10
        sta dirs
:       lda mat+0               ; cursor right (row 2): right, with shift left
        and #$04
        bne @nlr
        lda #$08
        bit kmod
        bvc :+
        lda #$04
:       ora dirs
        sta dirs
@nlr:   lda mat+0               ; cursor down (row 7): down, with shift up
        bmi @nud
        lda #$02
        bit kmod
        bvc :+
        lda #$01
:       ora dirs
        sta dirs
@nud:   ldx #7                  ; a key pressed now and not before
@nk:    lda mat,x
        eor #$ff
        and prev,x
        beq @nx
        ldy #0
:       lsr
        bcs :+
        iny
        bne :-
:       sty ktmp
        txa
        asl
        asl
        asl
        ora ktmp
        tay
        lda ktab,y
        beq @nx
        jsr kcode
        sta _irq_key
@nx:    dex
        bpl @nk
        ldx #7
:       lda mat,x
        sta prev,x
        dex
        bpl :-
        lda dirs
        rts
; the key A with the modifiers
kcode:  cmp #$f1
        bcc @ch
        bit kmod                ; F1 F3 F5 F7, with shift the next
        bvc :+
        adc #0                  ; (C set: + 1)
:       rts
@ch:    cmp #$61
        bcc @sym
        cmp #$7b
        bcs @sym
        bit kmod
        bpl :+
        and #$1f                ; ctrl: 1-26
        rts
:       bvc :+
        and #$df                ; shift: a capital
:       rts
@sym:   bit kmod
        bvc @r
        cmp #$2c                ; shift , and .: < and >
        bne :+
        lda #$3c
        rts
:       cmp #$2e
        bne @r
        lda #$3e
@r:     rts
; ScummVM's key codes by the matrix (column * 8 + row): 0 none (modifiers, cursor keys, Return)
ktab:
        .byte $08, $00, $00, $f7, $f1, $f3, $f5, $00
        .byte $33, $77, $61, $34, $7a, $73, $65, $00
        .byte $35, $72, $64, $36, $63, $66, $74, $78
        .byte $37, $79, $67, $38, $62, $68, $75, $76
        .byte $39, $69, $6a, $30, $6d, $6b, $6f, $6e
        .byte $2b, $70, $6c, $2d, $2e, $3a, $40, $2c
        .byte $00, $2a, $3b, $00, $00, $3d, $5e, $2f
        .byte $31, $00, $00, $32, $20, $00, $71, $1b
