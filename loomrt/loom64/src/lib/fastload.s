; loom64 fast loader, C64 side (the drive side and the protocol: src/drive/d1581.s). GPLv2+.
;
; The C64 clocks every transfer: it sends command bits on DATA with a CLK edge each, and gets 2 bits
; per ATN edge, reading CLK and DATA a fixed time after the edge. Badlines, sprite DMA and
; interrupts only make a transfer slower, never wrong, so it runs with the display on and
; interrupts enabled. Nothing else may use the serial bus once the drive code runs (no KERNAL I/O);
; fl_quit gives the drive back to DOS.
;
;   void fl_init(void)               remember the VIC bank bits of $DD00 (call after setting the bank)
;   unsigned char fl_read(void)      read sector fl_t/fl_s into fl_buf; returns the drive's status
;                                    (1 = fine; 2-15 = DOS job errors, e.g. no disk; $FF = the
;                                    transfer failed its checksum 4 times)
;   void fl_quit(void)               the drive returns to DOS

        .export _fl_init, _fl_read, _fl_quit, _fl_buf
        .exportzp _fl_t, _fl_s

CIA2 = $DD00

        .segment "ZEROPAGE"
_fl_t:  .res 1
_fl_s:  .res 1
bank:   .res 1          ; $DD00 with all lines released (the VIC bank bits)
atn:    .res 1          ; ... with ATN asserted
clk:    .res 1          ; CLK out bit while sending ($10 = asserted)
tmp:    .res 1
sum:    .res 1
tries:  .res 1

        .segment "FLBUF"    ; (page aligned in every cfg: the sector loop stores through a self-modified
_fl_buf: .res 256       ; address and ends when its low byte wraps)

        .segment "CODE"

_fl_init:
        lda CIA2
        and #$03
        sta bank
        ora #$08
        sta atn
        lsr                 ; the sector loop's constant: what the reads' other bits add (below)
        lsr
        eor bank
        eor #$FF
        sta fix+1
        rts

_fl_quit:
        lda #0
        sta _fl_t
        sta _fl_s
        jsr command
        lda bank
        sta CIA2
        rts

_fl_read:
        lda #4
        sta tries
@again: jsr command
        ldx #20             ; the drive pulls DATA (busy) within ~10 us of the last bit
@w:     dex
        bne @w
@busy:  bit CIA2            ; DATA released = ready
        bpl @busy
        ldx #4              ; let the drive reach its send loop
@w2:    dex
        bne @w2
        lda #0
        sta sum
        ldx atn
        ldy bank
        lda #$FF            ; the job's status: into fl_buf's last byte (the sector comes after)
        sta store+1
        jsr sector
        lda _fl_buf+$FF
        pha
        lda #>_fl_buf       ; the sector
        sta store+2
        jsr sector          ; (store+1 has wrapped to 0)
        lda #$FF            ; the drive's EOR of the sector: into $00FF (outside every cfg's zero page)
        sta store+1
        lda #0
        sta store+2
        jsr sector
        lda #>_fl_buf
        sta store+2
        stx CIA2            ; one more edge pair: the drive may let go of the lines
        nop
        nop
        nop
        nop
        nop
        nop
        sty CIA2
        pla                 ; sum is the EOR of all 258 bytes: the status when the sector is right
        cmp sum
        bne @bad
        ldx #0
        rts
@bad:   dec tries
        bne @again
        lda #$FF
        ldx #0
        rts

; bytes from the drive into store's address on, until its low byte wraps (the sector: 256 into fl_buf).
; A byte is 4 bit pairs, low pair first, one per ATN edge (asserted, released, ...): the pairs are
; read 10 cycles after their edge (the drive's answer takes at most 6.5 us), every 14 cycles (the drive
; is ready for the next edge in 10.5): the shifts of what came before fill the wait. The four reads are
; combined with shifts and EORs, unmasked:
;   byte = r3 ^ r2 >> 2 ^ r1 >> 4 ^ r0 >> 6 ^ fix
; bits 0-5 of each read are $DD00's outputs (r0 and r2 with ATN asserted, r1 and r3 released), the
; same each time, and the data lines read 0 for a 1 bit: fix (fl_init) is $FF ^ bank ^ atn >> 2
; (bank's bits 4 and up are 0). X = atn, Y = bank; badlines and interrupts only stretch the waits.
sector:
sbyte:  stx CIA2            ; pair 0
        nop
        nop
        nop
        lda CIA2
        sty CIA2            ; pair 1
        lsr
        lsr
        nop
        eor CIA2
        stx CIA2            ; pair 2
        lsr
        lsr
        nop
        eor CIA2
        sty CIA2            ; pair 3
        lsr
        lsr
        nop
        eor CIA2
fix:    eor #$00            ; (fl_init)
store:  sta _fl_buf         ; (its low byte counts the bytes)
        eor sum
        sta sum
        inc store+1
        bne sbyte
        rts

; the 2-byte command: track, sector
command:
        lda bank            ; handshake: assert CLK ...
        ora #$10
        sta CIA2
@ack:   bit CIA2            ; ... until the drive pulls DATA (its interrupts are off now)
        bmi @ack
        lda bank            ; release CLK ...
        sta CIA2
@go:    bit CIA2            ; ... until the drive releases DATA
        bpl @go
        ldx #4
@w:     dex
        bne @w
        lda #0
        sta clk
        lda _fl_t
        jsr sendbyte
        lda _fl_s
        jsr sendbyte
        lda bank            ; release everything
        sta CIA2
        rts

; a byte, LSB first: DATA set up first, then a CLK edge; the drive reads DATA at the edge
sendbyte:
        sta tmp
        ldx #8
@bit:   lda bank
        lsr tmp
        bcc :+
        ora #$20            ; a 1 pulls DATA
:       ora clk
        sta CIA2            ; DATA, CLK as it was
        nop                 ; DATA settles
        nop
        nop
        nop
        eor #$10            ; the edge
        sta CIA2
        and #$10
        sta clk
        nop                 ; the drive samples within ~6 us; keep DATA until then
        nop
        nop
        nop
        nop
        nop
        dex
        bne @bit
        rts
