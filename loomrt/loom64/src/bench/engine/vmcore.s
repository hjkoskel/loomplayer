; loom64: the interpreter's hot path in 6502 assembly: the opcode loop, operand fetch, variable
; access (words, bit variables, script locals) and the opcodes Loom executes most (moves,
; arithmetic, comparisons, jumps, breakHere). Every other opcode, and the rare operand forms
; (indexed result variables), go to the C handlers (ops.c: executeOpcodeC), which share _pc.
; Semantics: loomrt src/vm.c, src/opcodes.c. GPLv2+.
        .export _executeScript
        .exportzp _pc
        .import _vars, _localvar, _currentScript, _opcode, _slot
        .import _executeOpcodeC, _readVar, _updateScriptPtr, _stopObjectCode, _vm_fatal

NUM_VARS = 800
NUM_SCRIPT_LOCAL = 25
NUM_SCRIPT_SLOT = 20
SLOT_SIZE = 16                  ; sizeof(ScriptSlot), offsetof didexec: checked in vm.c
SLOT_DIDEXEC = 13

        .zeropage
_pc:    .res 2                  ; the script pointer (C: extern const unsigned char *pc)
VP:     .res 2                  ; a resolved variable: its address
VK:     .res 1                  ;   0 a word, $ff value already in VA (indexed, via C), else a bit mask
VA:     .res 2                  ; value a
VB:     .res 2                  ; value b (the operand)
RP:     .res 2                  ; the result variable (VP, VK saved)
RK:     .res 1
OPS:    .res 2                  ; where the current opcode's operands start (to hand over to C)
SP0:    .res 1                  ; the stack pointer at the handler's start

        .code
.macro FETCH                    ; the next script byte into A; Y = 0
        ldy #0
        lda (_pc),y
        inc _pc
        bne :+
        inc _pc+1
:
.endmacro

; void executeScript(void): runs the current script until it breaks or stops
_executeScript:
loop:   lda _currentScript
        cmp #$ff
        beq done
        asl                     ; slot[currentScript].didexec = 1
        asl
        asl
        asl
        tax
        lda #1
        sta _slot+SLOT_DIDEXEC,x
        tsx
        stx SP0
        FETCH
        sta _opcode
        ldx _pc
        stx OPS
        ldx _pc+1
        stx OPS+1
        tax
        lda optab_hi,x
        beq toC
        pha
        lda optab_lo,x
        pha
        rts                     ; to the handler (its address - 1)
done:   rts

; the C handlers: the opcode from its operands on (from anywhere in a handler)
toC:    ldx SP0
        txs
        lda OPS
        sta _pc
        lda OPS+1
        sta _pc+1
        lda _opcode
        jsr _executeOpcodeC
        jmp loop

; --- operands ---
fetchw: FETCH                   ; a word into A (lo) / X (hi)
        pha
        FETCH
        tax
        pla
        rts

; getvar: fetch a variable number and resolve it into VP/VK
getvar: jsr fetchw
        cpx #$10
        bcc plain
        cpx #$80
        bcs bitvar
        cpx #$40
        beq local
        cpx #$20
        bcc bad
        cpx #$40
        bcs bad
        jsr _readVar            ; indexed (0x2000): C reads it, fetching the index word itself
        sta VA
        stx VA+1
        lda #$ff
        sta VK
        rts
bad:    jmp toC                 ; C reports the bad variable

plain:  cpx #>NUM_VARS          ; A/X < 800
        bcc :+
        bne bad
        cmp #<NUM_VARS
        bcs bad
:       asl
        sta VP
        txa
        rol
        tax
        lda VP
        adc #<_vars             ; (carry clear: var * 2 < $10000)
        sta VP
        txa
        adc #>_vars
        sta VP+1
        lda #0
        sta VK
        rts

local:  cmp #21                 ; 0x4000 | n, n <= 20
        bcs bad
        asl
        ldx _currentScript
        adc localLo,x
        sta VP
        lda localHi,x
        adc #0
        sta VP+1
        lda #0
        sta VK
        rts

bitvar: ; the variable (var >> 4) & 0xFF, its bit var & 15: VP = &vars[v] (+1 for bits 8-15)
        sta VA
        and #$0f
        tay
        lda bitmask,y
        sta VK
        txa
        asl
        asl
        asl
        asl
        sta VA+1
        lda VA
        lsr
        lsr
        lsr
        lsr
        ora VA+1                ; v
        asl
        sta VP
        lda #0
        rol
        sta VP+1
        cpy #8
        bcc :+
        inc VP                  ; (even, so no carry)
:       lda VP
        clc
        adc #<_vars
        sta VP
        lda VP+1
        adc #>_vars
        sta VP+1
        rts

; readv: the resolved variable's value into VA
readv:  lda VK
        beq @word
        cmp #$ff
        beq @done
        ldy #0
        and (VP),y
        beq :+
        lda #1
:       sta VA
        lda #0
        sta VA+1
@done:  rts
@word:  ldy #0
        lda (VP),y
        sta VA
        iny
        lda (VP),y
        sta VA+1
        rts

; writev: VA into the resolved variable
writev: lda VK
        beq @word
        ldy #0
        lda VA
        ora VA+1
        beq @clr
        lda (VP),y
        ora VK
        sta (VP),y
        rts
@clr:   lda VK
        eor #$ff
        and (VP),y
        sta (VP),y
        rts
@word:  ldy #0
        lda VA
        sta (VP),y
        iny
        lda VA+1
        sta (VP),y
        rts

; operand: getVarOrDirectWord(PARAM_1) into VB (VA kept)
operand:
        bit _opcode
        bmi @var
        jsr fetchw
        sta VB
        stx VB+1
        rts
@var:   lda VA
        pha
        lda VA+1
        pha
        jsr getvar
        jsr readv
        lda VA
        sta VB
        lda VA+1
        sta VB+1
        pla
        sta VA+1
        pla
        sta VA
        rts

; result: getResultPos (indexed result variables: C), kept in RP/RK
result: jsr getvar
        lda VK
        cmp #$ff
        beq @c
        sta RK
        lda VP
        sta RP
        lda VP+1
        sta RP+1
        rts
@c:     jmp toC
setres: lda RP                  ; VA into the result variable
        sta VP
        lda RP+1
        sta VP+1
        lda RK
        sta VK
        jmp writev
getres: lda RP                  ; the result variable's value into VA
        sta VP
        lda RP+1
        sta VP+1
        lda RK
        sta VK
        jmp readv

; jumpRelative: carry set = the condition holds (no jump)
jumpc:  bcs nojump
jump:   jsr fetchw
        clc
        adc _pc
        sta _pc
        txa
        adc _pc+1
        sta _pc+1
        jmp loop
nojump: lda _pc
        clc
        adc #2
        sta _pc
        bcc :+
        inc _pc+1
:       jmp loop

; --- the opcodes ---
o_move: jsr result
        jsr operand
        lda VB
        sta VA
        lda VB+1
        sta VA+1
        jsr setres
        jmp loop

o_add:  jsr result
        jsr operand
        jsr getres
        clc
        lda VA
        adc VB
        sta VA
        lda VA+1
        adc VB+1
        sta VA+1
        jsr setres
        jmp loop

o_subtract:
        jsr result
        jsr operand
        jsr getres
        sec
        lda VA
        sbc VB
        sta VA
        lda VA+1
        sbc VB+1
        sta VA+1
        jsr setres
        jmp loop

o_increment:
        jsr result
        jsr getres
        inc VA
        bne :+
        inc VA+1
:       jsr setres
        jmp loop

o_decrement:
        jsr result
        jsr getres
        lda VA
        bne :+
        dec VA+1
:       dec VA
        jsr setres
        jmp loop

o_equalZero:                    ; jumpRelative(a == 0)
        jsr getvar
        jsr readv
        lda VA
        ora VA+1
        cmp #1                  ; carry clear: zero
        bcc jumptrue
        clc
        jmp jumpc
jumptrue:
        sec
        jmp jumpc

o_notEqualZero:                 ; jumpRelative(a != 0)
        jsr getvar
        jsr readv
        lda VA
        ora VA+1
        cmp #1
        jmp jumpc               ; carry set: not zero

; compare: a = var, b = operand; N (after) = b < a signed, Z = b == a
cmpab:  jsr getvar
        jsr readv
        jsr operand
        lda VB
        cmp VA
        bne @ne
        lda VB+1
        cmp VA+1
        bne @ne
        lda #0                  ; equal: Z set, N clear
        rts
@ne:    lda VB
        cmp VA
        lda VB+1
        sbc VA+1
        bvc :+
        eor #$80
:       ora #1                  ; Z clear, N = b < a
        rts

o_isEqual:
        jsr cmpab
        beq jumptrue
        clc
        jmp jumpc
o_isNotEqual:
        jsr cmpab
        bne jumptrue
        clc
        jmp jumpc
o_isLess:                       ; b < a
        jsr cmpab
        bmi jumptrue
        clc
        jmp jumpc
o_isLessEqual:                  ; b <= a
        jsr cmpab
        beq jumptrue
        bmi jumptrue
        clc
        jmp jumpc
o_isGreater:                    ; b > a
        jsr cmpab
        beq :+
        bpl jumptrue
:       clc
        jmp jumpc
o_isGreaterEqual:               ; b >= a
        jsr cmpab
        bpl jumptrue
        clc
        jmp jumpc

o_jumpRelative:
        jmp jump

o_breakHere:
        jsr _updateScriptPtr
        lda #$ff
        sta _currentScript
        jmp loop

o_stopObjectCode:
        jsr _stopObjectCode
        jmp loop

        .rodata
bitmask: .byte 1, 2, 4, 8, 16, 32, 64, 128, 1, 2, 4, 8, 16, 32, 64, 128
localLo:
        .repeat NUM_SCRIPT_SLOT, I
        .byte <(_localvar + I * NUM_SCRIPT_LOCAL * 2)
        .endrepeat
localHi:
        .repeat NUM_SCRIPT_SLOT, I
        .byte >(_localvar + I * NUM_SCRIPT_LOCAL * 2)
        .endrepeat

; opcode -> handler - 1 (hi byte 0: the C handlers)
.macro HANDLER I, part
        .if I = $1a .or I = $9a
                part (o_move - 1)
        .elseif I = $5a .or I = $da
                part (o_add - 1)
        .elseif I = $3a .or I = $ba
                part (o_subtract - 1)
        .elseif I = $46
                part (o_increment - 1)
        .elseif I = $c6
                part (o_decrement - 1)
        .elseif I = $28
                part (o_equalZero - 1)
        .elseif I = $a8
                part (o_notEqualZero - 1)
        .elseif I = $48 .or I = $c8
                part (o_isEqual - 1)
        .elseif I = $08 .or I = $88
                part (o_isNotEqual - 1)
        .elseif I = $44 .or I = $c4
                part (o_isLess - 1)
        .elseif I = $38 .or I = $b8
                part (o_isLessEqual - 1)
        .elseif I = $78 .or I = $f8
                part (o_isGreater - 1)
        .elseif I = $04 .or I = $84
                part (o_isGreaterEqual - 1)
        .elseif I = $18
                part (o_jumpRelative - 1)
        .elseif I = $80
                part (o_breakHere - 1)
        .elseif I = $00 .or I = $a0
                part (o_stopObjectCode - 1)
        .else
                .byte 0
        .endif
.endmacro
.macro LO addr
        .byte <addr
.endmacro
.macro HI addr
        .byte >addr
.endmacro
optab_lo:
        .repeat 256, I
        HANDLER I, LO
        .endrepeat
optab_hi:
        .repeat 256, I
        HANDLER I, HI
        .endrepeat
