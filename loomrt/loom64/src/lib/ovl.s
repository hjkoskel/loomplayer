; loom64: the overlay trampoline (LOOM64PORT.md 15). Code that does not stay resident is in banks kept
; in the REU; one bank at a time is in the window (cfg: OVL_WINDOW), copied in by DMA. A call into a
; bank from outside it goes through the function's stub (tools/ovl/ovlsplit.py):
;       _name:  jsr ovl_call
;               .byte bank, offset
; where offset is that of the function's address in the table at the start of the bank (in the window
; once it is loaded).
; ovl_call loads the bank if another is in the window, calls the function, and on return loads again
; the bank of the innermost stub call still active, if it was replaced (none active: only resident
; code is on the stack). A, X and Y pass through both ways (cc65 passes the last argument in A/X and
; returns in A/X/sreg; sreg is left alone), and on return the flags are A's, as the function left them:
; cc65 may branch on a char result straight after the jsr. Not for interrupt code.
; Every bank starts at the window's start, so a call spoils only the caller's bank's first bytes, as many as the
; longest bank copied in since: on return only those are copied again (ovl_ext, in 16 bytes, since the innermost
; call; the callers' are in ovl_exts: not on the 6502 stack, of which the deepest scripts, 33 calls, leave 58 bytes).
; GPLv2+.
        .export ovl_call, ovl_call0, _ovl_load, _ovl_cur, _ovl_loads
.ifdef OVL_WHY
; (a test build's log of each load's cause, engine-only runs: 8 bytes a load into the REU from $200000, where
; the VIC-II states are when composing: the bank, the bank before, 1 a call / 2 a return, 0, the stub (calls),
; the stub's caller's return address; a ring of 8 MB, _ovl_why_at the next record's offset. Read from VICE's
; REU image.)
        .export _ovl_why_at
.endif
.ifdef OVL_COUNT
        .export _ovl_count      ; (the phase 4 test build: loads per bank, 24 bits: lo, mid, hi arrays of 96, banks 1-96)
.endif
        .import ovl_reu_mid, ovl_reu_hi, ovl_len_lo, ovl_len_hi, ovl_len_16 ; (a bank's address: its low byte 0)
        .import __OVL_WINDOW_START__
        .assert <__OVL_WINDOW_START__ = 0, lderror, "the overlay window: not at a page's start"

REU = $df00

        .zeropage
ovl_p:  .res 2          ; the stub's data (minus 1)
        .bss
ovl_a:  .res 1
ovl_x:  .res 1
ovl_y:  .res 1
_ovl_cur: .res 1        ; the bank in the window (0: none). (tools/vice/p3.py --sample: ovl_sp and ovl_stk follow it)
ovl_sp: .res 1          ; active stub calls
ovl_stk: .res 64        ; their banks
_ovl_loads: .res 2      ; banks copied in (a count, for the tests)
ovl_exts: .res 64       ; (the calls' own counts, as ovl_stk)
ovl_ext: .res 1         ; the longest bank copied in since the innermost stub call (ovl_len_16; 0: none)
.ifdef OVL_WHY
why_rec: .res 8
_ovl_why_at:
why_at: .res 3
.endif
.ifdef OVL_COUNT
_ovl_count:
ovl_cnt_lo: .res 96
ovl_cnt_mid: .res 96
ovl_cnt_hi: .res 96
.endif

        .code
ovl_call:
        sta ovl_a
        stx ovl_x
        sty ovl_y
        pla             ; the stub's return address: its last byte of "jsr ovl_call"
        sta ovl_p
        pla
        sta ovl_p+1
        ldx ovl_sp
        lda ovl_ext     ; (the caller's own count so far)
        sta ovl_exts,x
        ldy #1
        lda (ovl_p),y   ; the bank
        sta ovl_stk,x
        inc ovl_sp
        ldx #0
        cmp _ovl_cur
        beq :+
.ifdef OVL_WHY
        ldy #1
        jsr why
.endif
        jsr load        ; (X the bank)
        lda ovl_len_16,x
        tax
:       stx ovl_ext
        ldy #2
        lda (ovl_p),y   ; the entry's offset
        tay
        lda __OVL_WINDOW_START__,y
        sta jump+1
        lda __OVL_WINDOW_START__+1,y
        sta jump+2
go:     lda ovl_a
        ldx ovl_x
        ldy ovl_y
        jsr jump
        sta ovl_a
        stx ovl_x
        sty ovl_y
        dec ovl_sp
        ldx ovl_sp
        beq @done       ; only resident code is on the stack
        lda ovl_stk-1,x ; the caller's frame is in this bank's code (or resident code it called)
        beq @done       ; (0: a driver's, ovl_call0: resident code)
        cmp _ovl_cur
        beq @done
.ifdef OVL_WHY
        ldy #2
        jsr why
.endif
        jsr again
@done:  ldx ovl_sp      ; the caller's count: at least this call's
        lda ovl_exts,x
        cmp ovl_ext
        bcc :+
        sta ovl_ext
:       ldy ovl_y
        ldx ovl_x
        lda ovl_a       ; (last: cc65 tests the flags of a function's result in A right after the jsr)
        rts             ; to the stub's caller

jump:   jmp $ffff

.ifdef OVL_WHY
; A the bank (kept), Y the kind; the stub's caller's return address is above this call's
why:    sta why_rec
        sty why_rec+2
        lda _ovl_cur
        sta why_rec+1
        lda #0
        sta why_rec+3
        lda ovl_p
        sta why_rec+4
        lda ovl_p+1
        sta why_rec+5
        tsx
        lda $0103,x
        sta why_rec+6
        lda $0104,x
        sta why_rec+7
        php
        sei
        lda #<why_rec
        sta REU+2
        lda #>why_rec
        sta REU+3
        lda why_at
        sta REU+4
        lda why_at+1
        sta REU+5
        lda why_at+2
        and #$7f
        clc
        adc #$20
        sta REU+6
        lda #8
        sta REU+7
        lda #0
        sta REU+8
        sta REU+10
        lda #$90        ; execute now, C64 to REU
        sta REU+1
        plp
        lda why_at
        clc
        adc #8
        sta why_at
        bcc :+
        inc why_at+1
        bne :+
        inc why_at+2
:       lda why_rec
        rts
.endif

; a call from banked code into a driver: resident code that calls into banks many times (the main
; loop; tools/ovl/ovlsplit.py). Its stub:
;       _R_name: jsr ovl_call0
;                .addr name
; As ovl_call, with no bank on the stack (0): the calls the driver makes return to it without loading
; its caller's bank again; that is loaded once, when the driver returns.
ovl_call0:
        sta ovl_a
        stx ovl_x
        sty ovl_y
        pla
        sta ovl_p
        pla
        sta ovl_p+1
        ldy #1
        lda (ovl_p),y
        sta jump+1
        iny
        lda (ovl_p),y
        sta jump+2
        ldx ovl_sp
        lda ovl_ext
        sta ovl_exts,x
        lda #0
        sta ovl_ext
        sta ovl_stk,x
        inc ovl_sp
        jmp go

; bank A into the window again, after a call from it: the bytes that were copied over it (ovl_ext is not 0 here:
; another bank is in the window)
again:  tax
        lda ovl_ext
        cmp ovl_len_16,x
        bcs all         ; (all of it, or as good as)
        lsr a
        lsr a
        lsr a
        lsr a
        tay
        lda ovl_ext
        asl a
        asl a
        asl a
        asl a
        jmp copy

; void __fastcall__ ovl_load(unsigned char bank): bank A into the window
_ovl_load:
        ldx #$ff                ; (nothing of the callers' is counted on after it)
        stx ovl_ext
load:   tax
all:    ldy ovl_len_hi,x
        lda ovl_len_lo,x
copy:   stx _ovl_cur            ; (the first A + 256 Y bytes of bank X)
        php                     ; (the interrupt off from the first register to the command: it makes
        sei                     ; transfers of its own, src/lib/reu.c)
        sta REU+7
        sty REU+8
        lda #0                  ; (the window and the banks start at a page's start)
        sta REU+2
        sta REU+4
        sta REU+10
        lda #>__OVL_WINDOW_START__
        sta REU+3
        lda ovl_reu_mid,x
        sta REU+5
        lda ovl_reu_hi,x
        sta REU+6
        lda #$91        ; execute now, REU to C64
        sta REU+1
        plp
.ifdef OVL_COUNT
        inc ovl_cnt_lo-1,x
        bne :+
        inc ovl_cnt_mid-1,x
        bne :+
        inc ovl_cnt_hi-1,x
:
.endif
        inc _ovl_loads
        bne :+
        inc _ovl_loads+1
:       rts
