; loom64: the SID driver (LOOMPLAYABLE.md step 3). loomrt's tools/sidconv/driver.asm, the same sound logic
; (3 voices; one music at a time; effects take voices from the music, the inner voice first, then the
; bass, then the melody, and give them back when they end), with the sounds in the REU instead of RAM:
;   - main.c unpacks every sound (tools/sidconv -l64's blobs, mkdisks: all on disk 1) into the REU at
;     boot, at SND_REU, and puts each one's REU address in the table at SND_REU (3 bytes a sound);
;   - a stream's place is a 24-bit REU address; each time a voice reads, 32 bytes from there are copied
;     into one buffer (rd), which it reads as before (the main program's transfers are set up with the
;     interrupt off, src/lib/reu.c);
;   - a music's 4th stream is its music timer's steps (sidconv encodeTimer): VAR_MUSIC_TIMER as
;     Player_AD's timer would give it, counted as the notes play.
; play: from the display interrupt (src/game/irq.s), once a frame, 50 Hz, I/O in. sid_start, sid_stop,
; sid_status and sid_timer are for the main program (C, fastcall: A the sound): they run with the
; interrupt off. The pitch and instrument tables are in the REU too, put there at boot from the driver
; image (resident 3).
; GPLv2+.
        .export _sid_init, _sid_start, _sid_stop, _sid_status, _sid_timer, sid_play

SID     = $d400
REU     = $df00
ZP      = $fb                   ; a pointer into rd ($fb/$fc, as the original driver)
SND_REU = $0f0000               ; (src/game/main.c SND_REU: the sounds' table, then these two, then the sounds)
FREQ_MID = $02                  ; the pitches' SID frequencies at SND_REU + $200: 2 bytes a pitch (lo, hi)
INSTR_MID = $03                 ; the instruments at SND_REU + $300: 8 bytes each (6 used)
RDLEN   = 32                    ; bytes copied for one read: more than any record or command run

        .bss
fq:     .res 2                  ; a pitch's SID frequency (lo, hi), from the REU
ins:    .res 6                  ; an instrument (control, AD, SR, pulse lo, hi, sweep), from the REU
dst:    .res 2                  ; where dma copies to
rd:     .res RDLEN              ; what a read copied from the REU
hdr     = rd                    ; (start: the sound's header, 3 + 4 x 4 bytes)
rA:     .res 3                  ; the REU address to copy from

curMusic: .res 1
mActive: .res 3
mPtrL:  .res 3                  ; (stream places: REU addresses, 3 bytes)
mPtrM:  .res 3
mPtrH:  .res 3
mLoopL: .res 3
mLoopM: .res 3
mLoopH: .res 3
mWait:  .res 3
mCtrl:  .res 3
mAD:    .res 3
mSR:    .res 3
mPwL:   .res 3
mPwH:   .res 3
mPwInL: .res 3
mPwInH: .res 3
mSweep: .res 3
mSweepIn: .res 3
mRel:   .res 3
mArpN:  .res 3
mArpI:  .res 3
mArpP:  .res 9
sOwner: .res 3
sPrio:  .res 3
sPtrL:  .res 3
sPtrM:  .res 3
sPtrH:  .res 3
sLoopL: .res 3
sLoopM: .res 3
sLoopH: .res 3
sWait:  .res 3
tOn:    .res 1                  ; the music timer's stream: running, its place, the frames to wait, a step due
tPtrL:  .res 1
tPtrM:  .res 1
tPtrH:  .res 1
tWait:  .res 1
tStep:  .res 1
_sid_timer: .res 2              ; VAR_MUSIC_TIMER (u16; read it with the interrupt off)
base:   .res 3                  ; start: the sound's REU address
tmpCmd: .res 1
tmpI:   .res 1
tmpA:   .res 1
tmpSnd: .res 1
tmp2:   .res 1
tmpN:   .res 1
tmpY:   .res 1
tmpC:   .res 1
tmpPrio: .res 1
tmpBest: .res 1
tmpMin: .res 1
tmpX:   .res 1
tmpP:   .res 1
tmpM:   .res 1
tmpW:   .res 1
tmpHas: .res 1
tmpCtl: .res 1

        .rodata
voff:   .byte 0, 7, 14          ; voice -> its SID registers

        .code

; --- the main program's entry points (interrupt off while they run) ---
_sid_init:                      ; everything off, the volume up
        php
        sei
        lda #0
        jsr stop
        lda #0
        sta _sid_timer
        sta _sid_timer+1
        sta tOn
        lda #$0f
        sta SID+$18
        plp
        rts

_sid_start:
        php
        sei
        jsr start
        plp
        rts

_sid_stop:
        php
        sei
        jsr stop
        plp
        rts

_sid_status:
        php
        sei
        jsr status
        plp
        ldx #0
        cmp #0                  ; (cc65 tests the flags of a char result)
        rts

; --- the REU: A bytes from rA into rd (ZP, Y = 0 its first byte). Every transfer of the main program
; sets all the registers with the interrupt off (src/lib/reu.c), so these need not be given back ---
fetch:  ldy #<rd
        sty dst
        ldy #>rd
        sty dst+1
        jsr dma
        lda #<rd
        sta ZP
        lda #>rd
        sta ZP+1
        ldy #0
        rts

; A bytes from rA to dst (X and Y kept)
dma:    sta REU+7
        lda dst
        sta REU+2
        lda dst+1
        sta REU+3
        lda rA
        sta REU+4
        lda rA+1
        sta REU+5
        lda rA+2
        sta REU+6
        lda #0
        sta REU+8
        sta REU+10
        lda #$91                ; REU to C64, at once
        sta REU+1
        rts

; music voice X's stream into rd (ZP, Y = 0 its first byte)
readM:  lda mPtrL,x
        sta rA
        lda mPtrM,x
        sta rA+1
        lda mPtrH,x
        sta rA+2
        stx tmpX
        lda #RDLEN
        jsr fetch
        ldx tmpX
        rts

loopM:  lda mLoopL,x
        sta mPtrL,x
        lda mLoopM,x
        sta mPtrM,x
        lda mLoopH,x
        sta mPtrH,x
        jmp readM

readS:  lda sPtrL,x
        sta rA
        lda sPtrM,x
        sta rA+1
        lda sPtrH,x
        sta rA+2
        stx tmpX
        lda #RDLEN
        jsr fetch
        ldx tmpX
        rts

loopS:  lda sLoopL,x
        sta sPtrL,x
        lda sLoopM,x
        sta sPtrM,x
        lda sLoopH,x
        sta sPtrH,x
        jmp readS

; music voice X read Y bytes: its place on by Y
storePtr:
        tya
        clc
        adc mPtrL,x
        sta mPtrL,x
        bcc :+
        inc mPtrM,x
        bne :+
        inc mPtrH,x
:       rts

; --- stop ---
stop:   sta tmpSnd
        cmp #0
        bne @one
        sta curMusic
        sta tOn
        ldx #2
@all:   lda #0
        sta mActive,x
        sta sOwner,x
        jsr silence
        dex
        bpl @all
        rts
@one:   cmp curMusic
        bne @sfx
        jsr stopMusic
@sfx:   lda tmpSnd
        jmp stopSfx

stopMusic:
        lda #0
        sta curMusic
        sta tOn                 ; (the timer stays where it is, as Player_AD's)
        ldx #2
@l:     lda #0
        sta mActive,x
        lda sOwner,x
        bne @n
        ldy voff,x
        lda mCtrl,x             ; stored with the gate clear: release
        sta SID+4,y
@n:     dex
        bpl @l
        rts

; every voice effect A holds goes back to the music
stopSfx:
        sta tmp2
        ldx #2
@l:     lda sOwner,x
        beq @n
        cmp tmp2
        bne @n
        jsr freeVoice
@n:     dex
        bpl @l
        rts

freeVoice:                      ; X: the effect on voice X is over
        lda #0
        sta sOwner,x
silence:
        ldy voff,x
        lda #0
        sta SID+4,y
        rts

; --- status ---
status: cmp #0
        beq @no
        cmp curMusic
        beq @yes
        ldx #2
@l:     cmp sOwner,x
        beq @yes
        dex
        bpl @l
@no:    lda #0
        rts
@yes:   lda #1
        rts

; --- start ---
start:  sta tmpSnd
        cmp #128
        bcs @none
        sta tmpA                ; the table entry: SND_REU + 3 x sound
        asl
        adc tmpA                ; (carry clear: sound < 128)
        sta rA
        lda #0
        adc #>SND_REU
        sta rA+1
        lda #^SND_REU
        sta rA+2
        lda #3
        jsr fetch
        lda rd
        ora rd+1
        ora rd+2
        bne @have
@none:  rts
@have:  lda rd
        sta base
        sta rA
        lda rd+1
        sta base+1
        sta rA+1
        lda rd+2
        sta base+2
        sta rA+2
        lda #3+4*4              ; the header
        jsr fetch
        lda hdr
        beq startMusic
        jmp startSfx

; Y: a stream's 16-bit place in hdr (relative to the sound) -> rA = its REU address
place:  lda hdr,y
        clc
        adc base
        sta rA
        lda hdr+1,y
        adc base+1
        sta rA+1
        lda base+2
        adc #0
        sta rA+2
        rts

startMusic:
        jsr stopMusic
        lda tmpSnd
        sta curMusic
        lda hdr+2
        sta tmpN
        ldx #0
        ldy #3
@v:     cpx tmpN
        bcs @off
        jsr place
        lda rA
        sta mPtrL,x
        lda rA+1
        sta mPtrM,x
        lda rA+2
        sta mPtrH,x
        iny
        iny
        jsr place
        lda rA
        sta mLoopL,x
        lda rA+1
        sta mLoopM,x
        lda rA+2
        sta mLoopH,x
        iny
        iny
        lda #1
        sta mActive,x
        sta mWait,x
        bne @nx
@off:   lda #0
        sta mActive,x
@nx:    inx
        cpx #3
        bne @v
        lda #0                  ; the music timer, from 0 (Player_AD startMusic)
        sta _sid_timer
        sta _sid_timer+1
        sta tOn
        lda tmpN
        cmp #4
        bcc @r
        ldy #3+3*4              ; its 4th stream: the timer's steps
        jsr place
        lda rA
        sta tPtrL
        lda rA+1
        sta tPtrM
        lda rA+2
        sta tPtrH
        lda #1
        sta tOn
        sta tWait
        lda #0
        sta tStep
@r:     rts

startSfx:
        lda tmpSnd
        jsr stopSfx             ; started again: from the beginning
        lda hdr+1
        sta tmpPrio
        lda hdr+2
        sta tmpN
        lda #3
        sta tmpY
        lda #0
        sta tmpC
@ch:    lda tmpC
        cmp tmpN
        bcs @done
        jsr findVoice
        cpx #$ff
        beq @done               ; no voice left: the rest is not heard
        ldy tmpY
        jsr place
        lda rA
        sta sPtrL,x
        lda rA+1
        sta sPtrM,x
        lda rA+2
        sta sPtrH,x
        iny
        iny
        jsr place
        lda rA
        sta sLoopL,x
        lda rA+1
        sta sLoopM,x
        lda rA+2
        sta sLoopH,x
        iny
        iny
        sty tmpY
        lda tmpSnd
        sta sOwner,x
        lda tmpPrio
        sta sPrio,x
        lda #1
        sta sWait,x
        jsr silence
        inc tmpC
        jmp @ch
@done:  rts

; X = a voice for an effect of priority tmpPrio, or $ff
findVoice:
        ldx #2
@free:  lda sOwner,x
        beq @ok
        dex
        bpl @free
        lda #$ff                ; all held by effects: the lowest priority, if not above ours
        sta tmpBest
        lda tmpPrio
        sta tmpMin
        ldx #2
@l:     lda sPrio,x
        cmp tmpMin
        beq @cand
        bcs @nx
@cand:  sta tmpMin
        stx tmpBest
@nx:    dex
        bpl @l
        ldx tmpBest
        cpx #$ff
        beq @ok
        lda sOwner,x
        jsr stopSfx
        ldx tmpBest
@ok:    rts

; --- play: once a frame ---
sid_play:
        ldx #2
@v:     jsr musicVoice
        lda sOwner,x
        beq @n
        jsr sfxVoice
@n:     dex
        bpl @v
        lda tOn                 ; the music timer
        beq @r
        dec tWait
        bne @r
        lda tStep
        beq @read
        inc _sid_timer
        bne @read
        inc _sid_timer+1
@read:  lda tPtrL
        sta rA
        lda tPtrM
        sta rA+1
        lda tPtrH
        sta rA+2
        lda #1
        jsr fetch
        inc tPtrL
        bne :+
        inc tPtrM
        bne :+
        inc tPtrH
:       lda rd
        beq @end
        cmp #255
        beq @long
        sta tWait
        lda #1
        sta tStep
@r:     rts
@long:  lda #254
        sta tWait
        lda #0
        sta tStep
        rts
@end:   sta tOn
        rts

; music voice X: runs even under an effect (silently), so it is in place when it gets the voice back
musicVoice:
        lda mActive,x
        bne @on
        rts
@on:    dec mWait,x
        beq @due
        jsr arp
        jmp sweep
@due:   lda mRel,x              ; a note's built-in release frame
        beq @read
        lda #0
        sta mRel,x
        lda #1
        sta mWait,x
        lda sOwner,x
        bne @r0
        ldy voff,x
        lda mCtrl,x
        sta SID+4,y
@r0:    rts
@read:  jsr readM
@cmd:   lda (ZP),y
        iny
        cmp #$60
        bcs @ctl
        jmp @noteRel
@ctl:   cmp #$80
        bcc @ctl2
        and #$7f
        jmp @note
@ctl2:  cmp #$60
        bne :+
        jmp @gateoff
:
        cmp #$61
        beq @wait
        cmp #$62
        beq @instr
        cmp #$64
        beq @loop
        cmp #$65
        bcc @end
        jmp chord
@end:   lda #0                  ; $63: this voice is done
        sta mActive,x
        lda mActive
        ora mActive+1
        ora mActive+2
        bne @r
        sta curMusic
        sta tOn
@r:     rts
@loop:  jsr loopM
        jmp @cmd
@instr: lda (ZP),y              ; (instrument < 64: 8 x it < 512)
        iny
        asl
        asl
        asl
        sta rA
        lda #INSTR_MID
        adc #0
        sta rA+1
        lda #^SND_REU
        sta rA+2
        lda #<ins
        sta dst
        lda #>ins
        sta dst+1
        lda #6
        jsr dma
        lda ins+0
        sta mCtrl,x
        lda ins+1
        sta mAD,x
        lda ins+2
        sta mSR,x
        lda ins+3
        sta mPwInL,x
        lda ins+4
        sta mPwInH,x
        lda ins+5
        sta mSweepIn,x
        jmp @cmd
@wait:  lda (ZP),y              ; (a chord keeps turning through waits)
        iny
        sta mWait,x
        jsr storePtr
        jmp arp
@gateoff:
        lda (ZP),y
        iny
        sta mWait,x
        lda #0
        sta mArpN,x
        jsr storePtr
        lda sOwner,x
        bne @r2
        ldy voff,x
        lda mCtrl,x
        sta SID+4,y
@r2:    rts
@noteRel:
        sta tmpP
        lda #1
        bne @notec
@note:  sta tmpP
        lda #0
@notec: sta mRel,x
        lda #0
        sta mArpN,x
        lda (ZP),y
        iny
        sta mWait,x
        jsr storePtr
        lda sOwner,x
        bne @r2
        jmp noteOn

; chord: $65 (attack) / $66 (no attack) n p1..pn dur
chord:  sta tmpCmd
        lda (ZP),y
        iny
        sta mArpN,x
        lda #0
        sta tmpI
        stx tmpX
@p:     lda (ZP),y              ; pitch i -> mArpP[i*3 + voice]
        iny
        sta tmpA
        sty tmpY
        lda tmpI
        asl
        adc tmpI
        adc tmpX
        tay
        lda tmpA
        sta mArpP,y
        ldy tmpY
        inc tmpI
        lda tmpI
        cmp mArpN,x
        bcc @p
        lda (ZP),y
        iny
        sta mWait,x
        lda #0
        sta mRel,x
        sta mArpI,x
        jsr storePtr
        lda sOwner,x
        bne @r
        lda mArpP,x             ; the first pitch (i = 0)
        sta tmpP
        lda tmpCmd
        cmp #$65
        bne @legato
        jmp noteOn
@legato:
        ldy voff,x
        jsr setFreq
        lda mCtrl,x
        ora #1
        sta SID+4,y
@r:     rts

; the next pitch of a chord, every frame
arp:    lda mArpN,x
        cmp #2
        bcc @r
        lda sOwner,x
        bne @r
        inc mArpI,x
        lda mArpI,x
        cmp mArpN,x
        bcc @i
        lda #0
        sta mArpI,x
@i:     stx tmpX
        sta tmpA
        asl
        adc tmpA
        adc tmpX
        tay
        lda mArpP,y
        sta tmpP
        ldy voff,x
        jmp setFreq
@r:     rts

; Y = the voice's SID registers, tmpP = pitch < 128 (X and Y kept)
setFreq:
        lda tmpP
        asl
        sta rA
        lda #FREQ_MID
        sta rA+1
        lda #^SND_REU
        sta rA+2
        lda #<fq
        sta dst
        lda #>fq
        sta dst+1
        lda #2
        jsr dma
        lda fq
        sta SID+0,y
        lda fq+1
        sta SID+1,y
        rts

; a new note on voice X, pitch tmpP: the instrument's settings and the attack
noteOn: lda mPwInL,x
        sta mPwL,x
        lda mPwInH,x
        sta mPwH,x
        lda mSweepIn,x
        sta mSweep,x
        ldy voff,x
        lda mCtrl,x             ; gate off, so the gate on below starts the attack
        sta SID+4,y
        lda mAD,x
        sta SID+5,y
        lda mSR,x
        sta SID+6,y
        lda mPwL,x
        sta SID+2,y
        lda mPwH,x
        sta SID+3,y
        jsr setFreq
        lda mCtrl,x
        ora #1
        sta SID+4,y
        rts

; pulse-width sweep, between $200 and $e00
sweep:  lda sOwner,x
        bne @r
        lda mSweep,x
        beq @r
        lda mCtrl,x
        and #$40
        beq @r
        lda mSweep,x
        bmi @neg
        clc
        adc mPwL,x
        sta mPwL,x
        lda mPwH,x
        adc #0
        sta mPwH,x
        cmp #$0e
        bcc @w
        bcs @turn
@neg:   clc
        adc mPwL,x
        sta mPwL,x
        lda mPwH,x
        adc #$ff
        sta mPwH,x
        cmp #$02
        bcs @w
@turn:  lda mSweep,x
        eor #$ff
        clc
        adc #1
        sta mSweep,x
@w:     ldy voff,x
        lda mPwL,x
        sta SID+2,y
        lda mPwH,x
        sta SID+3,y
@r:     rts

; effect voice X: one record (and how many frames it lasts)
sfxVoice:
        dec sWait,x
        beq @read
        rts
@read:  jsr readS
@rec:   lda (ZP),y
        iny
        cmp #$fe
        bcc @mask
        beq @loop
        jmp freeVoice           ; $ff: this voice of the effect is over
@loop:  jsr loopS
        jmp @rec
@mask:  sta tmpM
        stx tmpX
        lda voff,x
        tax                     ; X = the voice's SID registers while reading the record
        lda #0
        sta tmpHas
        lsr tmpM
        bcc :+
        lda (ZP),y
        iny
        sta SID+0,x
        lda (ZP),y
        iny
        sta SID+1,x
:       lsr tmpM
        bcc :+
        lda (ZP),y
        iny
        sta tmpCtl
        inc tmpHas
:       lsr tmpM
        bcc :+
        lda (ZP),y
        iny
        sta SID+5,x
:       lsr tmpM
        bcc :+
        lda (ZP),y
        iny
        sta SID+6,x
:       lsr tmpM
        bcc :+
        lda (ZP),y
        iny
        sta SID+2,x
        lda (ZP),y
        iny
        sta SID+3,x
:       lda #1
        sta tmpW
        lsr tmpM
        bcc :+
        lda (ZP),y
        iny
        clc
        adc #1
        sta tmpW
:       lsr tmpM
        bcc :+
        lda tmpCtl              ; retrigger: gate off first
        and #$fe
        sta SID+4,x
:       lda tmpHas
        beq :+
        lda tmpCtl
        sta SID+4,x
:       ldx tmpX
        lda tmpW
        sta sWait,x
        tya                     ; its place on by the record's bytes
        clc
        adc sPtrL,x
        sta sPtrL,x
        bcc :+
        inc sPtrM,x
        bne :+
        inc sPtrH,x
:       rts
