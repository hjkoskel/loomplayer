; loomrt SID driver: plays the sounds tools/sidconv converts from Loom (one .sid, all sounds).
; 3 voices; one music at a time; effects take voices from the music (the inner voice first,
; then the bass, then the melody) and give them back when they end. Called once per frame.
; Data formats: tools/sidconv/encode.go. Entry points: src/sidpack.h. GPLv2+.
; Build: 64tass -b -o driver.bin driver.asm (driver.bin is kept in the repository)

        .cpu "6502"
SID     = $d400
ZP      = $fb                   ; a pointer into the sound data ($fb/$fc)

        * = $1000
        jmp init                ; A = subtune - 1
        jmp play                ; once per frame
        jmp start               ; A = sound number
        jmp stop                ; A = sound number, 0 = everything
        jmp status              ; A = sound number -> A = 1 playing, 0 not

        .text "LOOMSID", 1      ; magic, version
; tables sidconv fills (fixed places: sidconv writes them by offset)
soundLo .fill 128, 0            ; sound number -> its header
soundHi .fill 128, 0
freqLo  .fill 96, 0             ; pitch -> SID frequency
freqHi  .fill 96, 0
instr   .fill 8*64, 0           ; 8 fields x 64 instruments: control, AD, SR, pulse lo, hi, sweep
tunes   .fill 128, 0            ; subtune -> sound number
        .cerror soundLo != $1017 || freqLo != $1117 || instr != $11d7 || tunes != $13d7, "table layout moved"

voff    .byte 0, 7, 14          ; voice -> its SID registers

init    pha
        lda #0
        jsr stop
        lda #$0f
        sta SID+$18
        pla
        tax
        lda tunes,x
        jmp start

; --- stop ---
stop    sta tmpSnd
        cmp #0
        bne _one
        sta curMusic
        ldx #2
_all    lda #0
        sta mActive,x
        sta sOwner,x
        jsr silence
        dex
        bpl _all
        rts
_one    cmp curMusic
        bne _sfx
        jsr stopMusic
_sfx    lda tmpSnd
        jmp stopSfx

stopMusic
        lda #0
        sta curMusic
        ldx #2
_l      lda #0
        sta mActive,x
        lda sOwner,x
        bne _n
        ldy voff,x
        lda mCtrl,x             ; stored with the gate clear: release
        sta SID+4,y
_n      dex
        bpl _l
        rts

; every voice effect A holds goes back to the music
stopSfx sta tmp2
        ldx #2
_l      lda sOwner,x
        beq _n
        cmp tmp2
        bne _n
        jsr freeVoice
_n      dex
        bpl _l
        rts

freeVoice                       ; X: the effect on voice X is over
        lda #0
        sta sOwner,x
silence ldy voff,x
        lda #0
        sta SID+4,y
        rts

; --- status ---
status  cmp #0
        beq _no
        cmp curMusic
        beq _yes
        ldx #2
_l      cmp sOwner,x
        beq _yes
        dex
        bpl _l
_no     lda #0
        rts
_yes    lda #1
        rts

; --- start ---
start   sta tmpSnd
        tax
        lda soundHi,x
        bne _have
        rts
_have   sta ZP+1
        lda soundLo,x
        sta ZP
        ldy #0
        lda (ZP),y
        beq startMusic
        jmp startSfx

startMusic
        jsr stopMusic
        lda tmpSnd
        sta curMusic
        ldy #2
        lda (ZP),y
        sta tmpN
        ldx #0
        ldy #3
_v      cpx tmpN
        bcs _off
        lda (ZP),y
        sta mPtrL,x
        iny
        lda (ZP),y
        sta mPtrH,x
        iny
        lda (ZP),y
        sta mLoopL,x
        iny
        lda (ZP),y
        sta mLoopH,x
        iny
        lda #1
        sta mActive,x
        sta mWait,x
        bne _nx
_off    lda #0
        sta mActive,x
_nx     inx
        cpx #3
        bne _v
        rts

startSfx
        lda tmpSnd
        jsr stopSfx             ; started again: from the beginning
        ldy #1
        lda (ZP),y
        sta tmpPrio
        iny
        lda (ZP),y
        sta tmpN
        lda #3
        sta tmpY
        lda #0
        sta tmpC
_ch     lda tmpC
        cmp tmpN
        bcs _done
        jsr findVoice
        cpx #$ff
        beq _done               ; no voice left: the rest is not heard
        ldy tmpY
        lda (ZP),y
        sta sPtrL,x
        iny
        lda (ZP),y
        sta sPtrH,x
        iny
        lda (ZP),y
        sta sLoopL,x
        iny
        lda (ZP),y
        sta sLoopH,x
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
        jmp _ch
_done   rts

; X = a voice for an effect of priority tmpPrio, or $ff
findVoice
        ldx #2
_free   lda sOwner,x
        beq _ok
        dex
        bpl _free
        lda #$ff                ; all held by effects: the lowest priority, if not above ours
        sta tmpBest
        lda tmpPrio
        sta tmpMin
        ldx #2
_l      lda sPrio,x
        cmp tmpMin
        beq _cand
        bcs _nx
_cand   sta tmpMin
        stx tmpBest
_nx     dex
        bpl _l
        ldx tmpBest
        cpx #$ff
        beq _ok
        lda sOwner,x
        jsr stopSfx
        ldx tmpBest
_ok     rts

; --- play ---
play    ldx #2
_v      jsr musicVoice
        lda sOwner,x
        beq _n
        jsr sfxVoice
_n      dex
        bpl _v
        rts

; music voice X: runs even under an effect (silently), so it is in place when it gets the voice back
musicVoice
        lda mActive,x
        bne _on
        rts
_on     dec mWait,x
        beq _due
        jsr arp
        jmp sweep
_due    lda mRel,x              ; a note's built-in release frame
        beq _read
        lda #0
        sta mRel,x
        lda #1
        sta mWait,x
        lda sOwner,x
        bne _r0
        ldy voff,x
        lda mCtrl,x
        sta SID+4,y
_r0     rts
_read   lda mPtrL,x
        sta ZP
        lda mPtrH,x
        sta ZP+1
        ldy #0
_cmd    lda (ZP),y
        iny
        cmp #$60
        bcs _ctl
        jmp _noteRel
_ctl    cmp #$80
        bcc _ctl2
        and #$7f
        jmp _note
_ctl2   cmp #$60
        beq _gateoff
        cmp #$61
        beq _wait
        cmp #$62
        beq _instr
        cmp #$64
        beq _loop
        cmp #$65
        bcc _end
        jmp chord
_end    lda #0                  ; $63: this voice is done
        sta mActive,x
        lda mActive
        ora mActive+1
        ora mActive+2
        bne _r
        sta curMusic
_r      rts
_loop   lda mLoopL,x
        sta ZP
        lda mLoopH,x
        sta ZP+1
        ldy #0
        beq _cmd
_instr  lda (ZP),y
        iny
        sty tmpY
        tay
        lda instr+0*64,y
        sta mCtrl,x
        lda instr+1*64,y
        sta mAD,x
        lda instr+2*64,y
        sta mSR,x
        lda instr+3*64,y
        sta mPwInL,x
        lda instr+4*64,y
        sta mPwInH,x
        lda instr+5*64,y
        sta mSweepIn,x
        ldy tmpY
        jmp _cmd
_wait   lda (ZP),y              ; (a chord keeps turning through waits)
        iny
        sta mWait,x
        jsr storePtr
        jmp arp
_gateoff
        lda (ZP),y
        iny
        sta mWait,x
        lda #0
        sta mArpN,x
        jsr storePtr
        lda sOwner,x
        bne _r2
        ldy voff,x
        lda mCtrl,x
        sta SID+4,y
_r2     rts
_noteRel
        sta tmpP
        lda #1
        bne _notec
_note   sta tmpP
        lda #0
_notec  sta mRel,x
        lda #0
        sta mArpN,x
        lda (ZP),y
        iny
        sta mWait,x
        jsr storePtr
        lda sOwner,x
        bne _r2
        jmp noteOn

; chord: $65 (attack) / $66 (no attack) n p1..pn dur
chord   sta tmpCmd
        lda (ZP),y
        iny
        sta mArpN,x
        lda #0
        sta tmpI
        stx tmpX
_p      lda (ZP),y              ; pitch i -> mArpP[i*3 + voice]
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
        bcc _p
        lda (ZP),y
        iny
        sta mWait,x
        lda #0
        sta mRel,x
        sta mArpI,x
        jsr storePtr
        lda sOwner,x
        bne _r
        lda mArpP,x             ; the first pitch (i = 0)
        sta tmpP
        lda tmpCmd
        cmp #$65
        bne _legato
        jmp noteOn
_legato ldy voff,x
        jsr setFreq
        lda mCtrl,x
        ora #1
        sta SID+4,y
_r      rts

; the next pitch of a chord, every frame
arp     lda mArpN,x
        cmp #2
        bcc _r
        lda sOwner,x
        bne _r
        inc mArpI,x
        lda mArpI,x
        cmp mArpN,x
        bcc _i
        lda #0
        sta mArpI,x
_i      stx tmpX
        sta tmpA
        asl
        adc tmpA
        adc tmpX
        tay
        lda mArpP,y
        sta tmpP
        ldy voff,x
        jmp setFreq
_r      rts

; Y = the voice's SID registers, tmpP = pitch (X is kept)
setFreq stx tmpX
        ldx tmpP
        lda freqLo,x
        sta SID+0,y
        lda freqHi,x
        sta SID+1,y
        ldx tmpX
        rts

; a new note on voice X, pitch tmpP: the instrument's settings and the attack
noteOn  lda mPwInL,x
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

storePtr
        tya
        clc
        adc ZP
        sta mPtrL,x
        lda ZP+1
        adc #0
        sta mPtrH,x
        rts

; pulse-width sweep, between $200 and $e00
sweep   lda sOwner,x
        bne _r
        lda mSweep,x
        beq _r
        lda mCtrl,x
        and #$40
        beq _r
        lda mSweep,x
        bmi _neg
        clc
        adc mPwL,x
        sta mPwL,x
        lda mPwH,x
        adc #0
        sta mPwH,x
        cmp #$0e
        bcc _w
        bcs _turn
_neg    clc
        adc mPwL,x
        sta mPwL,x
        lda mPwH,x
        adc #$ff
        sta mPwH,x
        cmp #$02
        bcs _w
_turn   lda mSweep,x
        eor #$ff
        clc
        adc #1
        sta mSweep,x
_w      ldy voff,x
        lda mPwL,x
        sta SID+2,y
        lda mPwH,x
        sta SID+3,y
_r      rts

; effect voice X: one record (and how many frames it lasts)
sfxVoice
        dec sWait,x
        beq _read
        rts
_read   lda sPtrL,x
        sta ZP
        lda sPtrH,x
        sta ZP+1
        ldy #0
_rec    lda (ZP),y
        iny
        cmp #$fe
        bcc _mask
        beq _loop
        jmp freeVoice           ; $ff: this voice of the effect is over
_loop   lda sLoopL,x
        sta ZP
        lda sLoopH,x
        sta ZP+1
        ldy #0
        beq _rec
_mask   sta tmpM
        stx tmpX
        lda voff,x
        tax                     ; X = the voice's SID registers while reading the record
        lda #0
        sta tmpHas
        lsr tmpM
        bcc +
        lda (ZP),y
        iny
        sta SID+0,x
        lda (ZP),y
        iny
        sta SID+1,x
+       lsr tmpM
        bcc +
        lda (ZP),y
        iny
        sta tmpCtl
        inc tmpHas
+       lsr tmpM
        bcc +
        lda (ZP),y
        iny
        sta SID+5,x
+       lsr tmpM
        bcc +
        lda (ZP),y
        iny
        sta SID+6,x
+       lsr tmpM
        bcc +
        lda (ZP),y
        iny
        sta SID+2,x
        lda (ZP),y
        iny
        sta SID+3,x
+       lda #1
        sta tmpW
        lsr tmpM
        bcc +
        lda (ZP),y
        iny
        clc
        adc #1
        sta tmpW
+       lsr tmpM
        bcc +
        lda tmpCtl              ; retrigger: gate off first
        and #$fe
        sta SID+4,x
+       lda tmpHas
        beq +
        lda tmpCtl
        sta SID+4,x
+       ldx tmpX
        lda tmpW
        sta sWait,x
        tya
        clc
        adc ZP
        sta sPtrL,x
        lda ZP+1
        adc #0
        sta sPtrH,x
        rts

; --- state ---
curMusic .byte 0
mActive .fill 3, 0
mPtrL   .fill 3, 0
mPtrH   .fill 3, 0
mLoopL  .fill 3, 0
mLoopH  .fill 3, 0
mWait   .fill 3, 0
mCtrl   .fill 3, 0
mAD     .fill 3, 0
mSR     .fill 3, 0
mPwL    .fill 3, 0
mPwH    .fill 3, 0
mPwInL  .fill 3, 0
mPwInH  .fill 3, 0
mSweep  .fill 3, 0
mSweepIn .fill 3, 0
mRel    .fill 3, 0
mArpN   .fill 3, 0
mArpI   .fill 3, 0
mArpP   .fill 9, 0
tmpCmd  .byte 0
tmpI    .byte 0
tmpA    .byte 0
sOwner  .fill 3, 0
sPrio   .fill 3, 0
sPtrL   .fill 3, 0
sPtrH   .fill 3, 0
sLoopL  .fill 3, 0
sLoopH  .fill 3, 0
sWait   .fill 3, 0
tmpSnd  .byte 0
tmp2    .byte 0
tmpN    .byte 0
tmpY    .byte 0
tmpC    .byte 0
tmpPrio .byte 0
tmpBest .byte 0
tmpMin  .byte 0
tmpX    .byte 0
tmpP    .byte 0
tmpM    .byte 0
tmpW    .byte 0
tmpHas  .byte 0
tmpCtl  .byte 0
driverEnd
