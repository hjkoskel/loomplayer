; loom64: rh_find of the resource heap (src/lib/resheap.c, whose C version the PC build and the room
; browser use; the phase 3 and 4 builds compile resheap.c with RH_FIND_ASM): the block of type/id, its
; last use the new stamp (unless kept). GPLv2+.
;   unsigned char * __fastcall__ rh_find(unsigned char type, unsigned char id): its data, else 0
; A block: u16 size (with the header), u8 type, u8 id, u16 last use (0: free, $FFFF: kept), u16 length.
        .export _rh_find
        .import _rh_heap, _rh_heapSize, _rh_stamp, popa
        .importzp ptr1, ptr2, tmp1, tmp2

        .code
_rh_find:
        sta tmp2        ; id
        jsr popa
        sta tmp1        ; type
        inc _rh_stamp   ; tick(): ++stamp, $FFFF (kept) -> 1
        bne :+
        inc _rh_stamp+1
:       lda _rh_stamp
        and _rh_stamp+1
        cmp #$ff
        bne :+
        lda #1
        sta _rh_stamp
        lda #0
        sta _rh_stamp+1
:       lda _rh_heap    ; ptr1: the block, ptr2: the heap's end
        sta ptr1
        clc
        adc _rh_heapSize
        sta ptr2
        lda _rh_heap+1
        sta ptr1+1
        adc _rh_heapSize+1
        sta ptr2+1
@loop:  lda ptr1+1
        cmp ptr2+1
        bcc @body
        bne @miss
        lda ptr1
        cmp ptr2
        bcs @miss
@body:  ldy #2
        lda (ptr1),y
        cmp tmp1
        bne @next
        iny
        lda (ptr1),y
        cmp tmp2
        bne @next
        iny             ; (y = 4) last use: 0 is a free block
        lda (ptr1),y
        iny
        ora (ptr1),y
        beq @next
        lda (ptr1),y    ; kept ($FFFF): not stamped
        dey
        and (ptr1),y
        cmp #$ff
        beq @found
        lda _rh_stamp
        sta (ptr1),y
        iny
        lda _rh_stamp+1
        sta (ptr1),y
@found: lda ptr1        ; the data: after the 8-byte header
        clc
        adc #8
        ldx ptr1+1
        bcc :+
        inx
:       rts
@next:  ldy #1          ; ptr1 += the block's size
        lda (ptr1),y
        tax
        dey
        lda (ptr1),y
        clc
        adc ptr1
        sta ptr1
        txa
        adc ptr1+1
        sta ptr1+1
        jmp @loop
@miss:  lda #0
        tax
        rts
