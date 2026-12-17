; loom64 game: the disk request's text (LOOM64PLAYABLE.md step 4). It is a function of the diskui bank
; (src/game/overlays.extra), so the text is in that bank in the REU and in the window only while the
; request's code runs: no resident RAM. src/game/main.c ui_say draws message n.
;   u8 __fastcall__ ui_msgc(u8 i): the text's byte i (the messages one after another, each ending in 0)
; GPLv2+.
        .export _ui_msgc

        .segment "CODE"
.proc _ui_msgc: near
        tax
        lda text,x
        ldx #0
        rts
text:   .byte "No LOOM disk in the drive.", 0       ; 0
        .byte "This is LOOM disk ", 0               ; 1 (then the disk's number and ".")
        .byte "Insert LOOM disk ", 0                ; 2 (then the number)
        .byte " and press fire.", 0                 ; 3
.endproc
