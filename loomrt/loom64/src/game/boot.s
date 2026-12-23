; loom64 game: the start-up's checks and the overlay banks' load, as a constructor in the ONCE segment
; (after the fast loader's install, src/lib/flonce.s: a lower priority runs later). BSS lies over ONCE,
; so none of this costs RAM once main runs (LOOM64PLAYABLE.md step 1).
;   1. the fast loader runs in the drive (fl_status 0), else a message;
;   2. an REU of at least 2 MB (a byte at $1F0000 that is not the one at $000000), else a message;
;   3. the file "LOOM64.OVL" from disk 1's directory (track 40 from sector 3, the 1581's), read with the
;      fast loader: the overlay banks' REU image (the build's .ovl) as tools/ovlpack packs it: a byte,
;      the pieces; each piece a word unpacked, a word packed, then that many bytes of loom64 LZ
;      (src/lib/unlz.s, a copy of its own here: the game's is in a bank); piece k is unpacked to
;      OVL_REU + k * $800 (2 KB: never across 64 KB).
; Interrupts stay off from here to main's irq_start: fl_buf ($0300) covers the KERNAL's vectors. A
; message stops the machine (with the KERNAL, before main). GPLv2+.
        .constructor ovl_boot, 6
        .import _fl_status, _fl_read, _fl_buf, _once_unlz, _heap_start
        .importzp _fl_t, _fl_s, _lz_src, _lz_dst, ptr1, ptr2, tmp1, tmp2, tmp3, tmp4

CHROUT  = $ffd2
REU     = $df00
OVL_REU_BANK = $14              ; OVL_REU ($140000) >> 16 (Makefile)
FL_FRESH = $80
PK      = _heap_start           ; a packed piece (at most 4 KB: tools/ovlpack)
UNP     = _heap_start + $1000   ; and unpacked (2 KB)

        .segment "ONCE"
pos:    .res 1                  ; the next byte in fl_buf
last:   .res 1                  ; its last data byte
pieces: .res 1
ulen:   .res 2
plen:   .res 2
reuhi:  .res 2                  ; the piece's REU address >> 8

ovl_boot:
        sei                     ; (the loader's buffer, $0300, holds the KERNAL's vectors: its interrupt
        lda _fl_status          ; must not run again; main's own starts in irq_start)
        beq :+
        ldx #m_drive - msgs
        jmp fail
:       jsr reu_check
        bcc :+
        ldx #m_reu - msgs
        jmp fail
:       ; the directory
        lda #40 | FL_FRESH
        sta _fl_t
        lda #3
        sta _fl_s
@dsec:  jsr _fl_read
        cmp #1
        bne @nofile
        ldx #2                  ; the entries at 2, 34, ... 226
@entry: lda _fl_buf,x
        and #$07
        cmp #$02                ; a PRG
        bne @skip
        ldy #0
@name:  lda _fl_buf+3,x
        cmp name,y
        bne @skip
        inx
        iny
        cpy #16
        bne @name
        txa                     ; found: x is 16 on
        sec
        sbc #16
        tax
        lda _fl_buf+1,x
        sta _fl_t
        lda _fl_buf+2,x
        sta _fl_s
        jmp load
@skip:  txa
        and #$e0
        clc
        adc #34
        tax
        bcc @entry
        lda _fl_buf
        beq @nofile
        sta _fl_t
        lda _fl_buf+1
        sta _fl_s
        jmp @dsec
@nofile:
        ldx #m_file - msgs
        jmp fail

load:   jsr first
        jsr getb
        sta pieces
        lda #0
        sta reuhi
        sta reuhi+1
@piece: jsr getb
        sta ulen
        jsr getb
        sta ulen+1
        jsr getb
        sta plen
        jsr getb
        sta plen+1
        lda #<PK
        sta ptr1
        lda #>PK
        sta ptr1+1
@copy:  lda plen                ; the packed bytes into PK
        ora plen+1
        beq @unp
        jsr getb
        ldy #0
        sta (ptr1),y
        inc ptr1
        bne :+
        inc ptr1+1
:       lda plen
        bne :+
        dec plen+1
:       dec plen
        jmp @copy
@unp:   lda #<PK
        sta _lz_src
        lda #>PK
        sta _lz_src+1
        lda #<UNP
        sta _lz_dst
        lda #>UNP
        sta _lz_dst+1
        lda ulen
        ldx ulen+1
        jsr _once_unlz
        lda #<UNP               ; into the REU
        sta REU+2
        lda #>UNP
        sta REU+3
        lda #0
        sta REU+4
        lda reuhi
        sta REU+5
        clc
        lda reuhi+1
        adc #OVL_REU_BANK
        sta REU+6
        lda ulen
        sta REU+7
        lda ulen+1
        sta REU+8
        lda #0
        sta REU+$a
        lda #$90                ; C64 to REU, at once
        sta REU+1
        clc                     ; the next 2 KB
        lda reuhi
        adc #8
        sta reuhi
        bcc :+
        inc reuhi+1
:       inc $d020
        dec pieces
        beq :+
        jmp @piece
:       lda #0
        sta $d020
        rts

; the file's first sector (_fl_t/_fl_s) read
first:  jsr _fl_read
        cmp #1
        bne rderr
        jmp setsec
; the next byte of the file in A (x and y kept)
getb:   stx tmp3
        sty tmp4
        ldx pos
        beq @next               ; (past 255: pos wrapped)
        cpx last
        bcc @have
        beq @have
@next:  lda _fl_buf             ; the next sector
        beq rderr               ; (past the end)
        sta _fl_t
        lda _fl_buf+1
        sta _fl_s
        jsr _fl_read
        cmp #1
        bne rderr
        jsr setsec
        ldx pos
@have:  lda _fl_buf,x
        inc pos
        ldx tmp3
        ldy tmp4
        rts
setsec: lda #2
        sta pos
        lda #255
        ldx _fl_buf
        bne :+
        lda _fl_buf+1           ; the last sector: its last byte
:       sta last
        rts
rderr:  ldx #m_read - msgs
        jmp fail

; C set: no REU of 2 MB. $DF02 must keep what is written; then $55 at $000000, $AA at $1F0000, and
; $000000 must still hold $55 (a smaller REU wraps its addresses)
reu_check:
        lda #$a5
        sta REU+2
        lda REU+2
        cmp #$a5
        bne @no
        lda #$55
        ldx #$00
        jsr poke
        lda #$aa
        ldx #$1f
        jsr poke
        ldx #$00
        jsr peek
        cmp #$55
        bne @no
        ldx #$1f
        jsr peek
        cmp #$aa
        bne @no
        clc
        rts
@no:    sec
        rts
; A to REU address x << 16, or (peek) from it into A, through tmp1
poke:   sta tmp1
        ldy #$90
        bne xfer
peek:   ldy #$91
xfer:   lda #<tmp1
        sta REU+2
        lda #>tmp1
        sta REU+3
        lda #0
        sta REU+4
        sta REU+5
        stx REU+6
        sta REU+8
        sta REU+$a
        lda #1
        sta REU+7
        sty REU+1
        lda tmp1
        rts

; the message at msgs + x (ending in 0), then stop (lower case in the source: ca65 -t c64 makes it PETSCII
; that the start-up's character set shows as capitals)
fail:   lda msgs,x
        beq @stop
        jsr CHROUT
        inx
        bne fail
@stop:  jmp @stop

name:   .byte $4c, $4f, $4f, $4d, $36, $34, $2e, $4f, $56, $4c, $a0, $a0, $a0, $a0, $a0, $a0 ; "LOOM64.OVL"
msgs:
m_drive: .byte 13, "loom64 needs a 1581 drive as device 8.", 13, 0
m_reu:  .byte 13, "loom64 needs a ram expansion unit", 13, "(reu) of at least 2 mb.", 13, 0
m_file: .byte 13, "loom64.ovl is not on this disk.", 13, "please insert loom64 disk 1.", 13, 0
m_read: .byte 13, "disk read error.", 13, 0
