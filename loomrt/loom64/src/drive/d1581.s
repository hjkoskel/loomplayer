; loom64 fast loader, drive side: runs in the 1581 at $0500 (uploaded with M-W, started with M-E).
; GPLv2+.
;
; It reads sectors with the ROM's job routine ($FF54: A = job code, X = job number; job 0 has its
; track/sector at $0B/$0C and its buffer at $0300) and sends them to the C64, which clocks every
; transfer itself, so the C64's badlines, sprites and interrupts can never break a byte.
;
; Bus lines ($4001): bit 0 DATA in, 1 DATA out, 2 CLK in, 3 CLK out, 4 ATN acknowledge, 7 ATN in
; (an input bit is 1 while the line is low; an output bit of 1 pulls the line low).
;
; Protocol (the C64 side: src/lib/fastload.s):
; 1. Command, C64 -> drive, 1 bit per CLK edge: the C64 puts the bit on DATA (pulled = 1), then
;    flips CLK; the drive reads DATA at each edge. Bytes go LSB first; every byte starts and ends
;    with CLK released. A command is 2 bytes, track and sector:
;      track 1-80: read that sector;  track 0: leave the loader (back to DOS); track with bit 7
;      set (FL_FRESH): read it from the disk even if it was prefetched (the first read of a disk
;      that may have been changed).
;    Prefetch: after a reply the drive reads the sector the sent one links to (bytes 0-1, a chain's
;    next) while the C64 works, and sends it at once if the next command asks for it. Only the next
;    command may use it; anything else reads from the disk. The C64's handshake waits for the drive
;    meanwhile (its interrupts stay off until the read is done).
;    Before the bits, a handshake: the C64 asserts CLK; the drive (interrupts now off) pulls DATA;
;    the C64 releases CLK; the drive releases DATA. Only then do the timed bits start, so a DOS
;    interrupt in the drive can never make it miss one.
; 2. The drive pulls DATA while it works; releasing it means "ready".
; 3. Reply, drive -> C64, 2 bits per ATN edge: the C64 flips ATN, waits, and reads CLK and DATA.
;    Bit pairs go low pair first; a pulled line is a 1 bit. The reply is the job's status byte (1 =
;    fine), the 256 bytes of the sector, and their EOR (the C64 checks it and asks again). Then
;    one more ATN assert/release: only then may the drive release the lines it holds.
; ATN acknowledge (bit 4) stays clear, so the bus hardware never pulls DATA on its own (see nib_lo). Interrupts are off while the C64 drives ATN; the CIA's ATN flag is cleared
; before they come back on, so DOS never sees those edges.

PORT  = $4001
ICR   = $400D
JOBTS = $0B         ; job 0: track, sector
BUF   = $0300       ; job 0's buffer
JOB   = $FF54       ; execute a job: A = code, X = job number; returns the status in A
READ  = $80

        .org $0500

start:  sei
idle:   lda #0              ; release everything (the last reply left bits on the lines)
        sta PORT
        bit ICR             ; forget ATN edges seen while the C64 clocked us
        cli                 ; let DOS run its timers (motor off) while waiting
@att:   lda PORT            ; the C64 asserts CLK: a command comes
        and #$04
        beq @att
        sei
        lda #$02            ; acknowledge: pull DATA
        sta PORT
@rel:   lda PORT            ; until the C64 releases CLK
        and #$04
        bne @rel
        lda #0              ; release DATA: the bits may come
        sta PORT
        jsr getbyte
        sta JOBTS
        jsr getbyte
        sta JOBTS+1
        lda #$02            ; busy: pull DATA
        sta PORT
        lda JOBTS
        bne :+
        jmp quit
:       ldx pt              ; the prefetched sector (pt 0: none; never bit 7, so FL_FRESH misses)
        lda #0
        sta pt              ; (it serves the next command only)
        cpx JOBTS
        bne @read
        ldx ps
        cpx JOBTS+1
        bne @read
        jmp @have           ; (A = 0: the read was fine; the sector is in BUF)
@read:  lda JOBTS
        and #$7F
        sta JOBTS
        ldx #0
        lda #READ
        jsr JOB             ; (keeps the interrupt flag as it found it)
        sei
@have:  cmp #2              ; the 1581 reports 0 for a good read; the reply says 1 for it
        bcs :+
        lda #1
:       sta status
        lda #0              ; ready: release DATA
        sta PORT
        lda status
        jsr sendbyte
        ldy #0
        sty sum
; the sector, sendbyte inlined (src/lib/fastload.s sector: an edge every 14 of the C64's cycles, the
; pair read 10 after it; here each pair is on the lines at most 13 cycles (6.5 us) after its edge, and
; the next one ready at most 8 cycles (4 us) later: the byte's 4 port values come from 2 tables by its
; nibbles, worked out before its first edge)
send:   lda BUF,y
        tax
        eor sum
        sta sum
        txa
        lsr
        lsr
        lsr
        lsr
        sta hi
        txa
        and #15
        tax
        lda nib_lo,x
@p0:    bit PORT            ; ATN asserted
        bpl @p0
        sta PORT
        lda nib_hi,x
@p1:    bit PORT            ; released
        bmi @p1
        sta PORT
        ldx hi
        lda nib_lo,x
@p2:    bit PORT
        bpl @p2
        sta PORT
        lda nib_hi,x
@p3:    bit PORT
        bmi @p3
        sta PORT
        iny
        bne send
        lda sum
        jsr sendbyte
@end1:  bit PORT            ; a last ATN edge pair: the C64 has read the last bits
        bpl @end1
@end2:  bit PORT
        bmi @end2
        lda #0              ; release the lines (DATA held would look like the next handshake's answer)
        sta PORT
        lda BUF             ; prefetch: the chain's next sector, if any (BUF is sent; it may go)
        beq @none
        cmp #81
        bcs @none
        sta JOBTS
        lda BUF+1
        sta JOBTS+1
        ldx #0
        lda #READ
        jsr JOB
        sei
        cmp #2              ; a good read only
        bcs @none
        lda JOBTS
        sta pt
        lda JOBTS+1
        sta ps
@none:  jmp idle

quit:   lda #0
        sta PORT
        bit ICR
        cli
        rts                 ; back to DOS (M-E called us)

; one byte from the C64, LSB first, a bit per CLK edge (asserted, released, ...)
getbyte:
        ldx #4
gb1:    lda PORT            ; wait for CLK asserted
        and #$04
        beq gb1
        lda PORT            ; DATA was set up before the edge
        lsr                 ; bit 0 -> carry
        ror value
gb2:    lda PORT            ; wait for CLK released
        and #$04
        bne gb2
        lda PORT
        lsr
        ror value
        dex
        bne gb1
        lda value
        rts

; one byte to the C64, 2 bits per ATN edge (asserted, released, asserted, released), at the sector's
; pace (send, above)
sendbyte:
        tax
        lsr
        lsr
        lsr
        lsr
        sta hi
        txa
        and #15
        tax
        lda nib_lo,x
sb1:    bit PORT            ; wait for ATN asserted
        bpl sb1
        sta PORT
        lda nib_hi,x
sb2:    bit PORT            ; wait for ATN released
        bmi sb2
        sta PORT
        ldx hi
        lda nib_lo,x
sb3:    bit PORT
        bpl sb3
        sta PORT
        lda nib_hi,x
sb4:    bit PORT
        bmi sb4
        sta PORT
        rts

; a bit pair -> port value: the high bit on DATA (C64 bit 7), the low bit on CLK (C64 bit 6)
; The 1581's ATN acknowledge works the other way round from the 1541's: with bit 4 clear the bus
; hardware leaves DATA alone whatever ATN does (with it set while ATN is asserted, DATA is pulled).
; So bit 4 stays clear, and both phases use the same values.
; a nibble's two pairs: its low one (nib_lo) and its high one (nib_hi), as port values
nib_lo: .byte $00, $08, $02, $0a, $00, $08, $02, $0a, $00, $08, $02, $0a, $00, $08, $02, $0a
nib_hi: .byte $00, $00, $00, $00, $08, $08, $08, $08, $02, $02, $02, $02, $0a, $0a, $0a, $0a
hi:     .byte 0
value:  .byte 0
sum:    .byte 0
status: .byte 0
pt:     .byte 0             ; the prefetched sector in BUF (pt 0: none)
ps:     .byte 0
