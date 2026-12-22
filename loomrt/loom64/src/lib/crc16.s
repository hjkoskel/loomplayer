; loom64: CRC-16/CCITT-FALSE (polynomial $1021), as tools/mkdisks/write.go computes it, a byte at a time
; without a table: about 76 cycles a byte (four bits at a time from a 32-byte table was about 230; a byte
; table takes 512 bytes of RAM: src/p4/plat.c crc_block has one, in the compose's scratch). GPLv2+.
;   void crc16_init(void): nothing to do (kept for the callers);
;   crc16_ptr: where to read (C: extern unsigned char *crc16_ptr; #pragma zpsym), crc16: the CRC so far
;   (start: $FFFF); void __fastcall__ crc16_add(unsigned len): adds len bytes, advancing crc16_ptr.
        .exportzp _crc16_ptr
        .export _crc16, _crc16_init, _crc16_add

        .zeropage
_crc16_ptr: .res 2
pages:  .res 1                  ; the 256-byte runs left, the first one short
lo:     .res 1                  ; the CRC in the loop
hi:     .res 1
t:      .res 1

        .bss
_crc16: .res 2

        .code
; With x = the CRC's high byte ^ the data byte and x' = x ^ x >> 4, the new CRC is
; (crc << 8) ^ (x' << 12) ^ (x' << 5) ^ x' (checked against the definition for every CRC and byte)
_crc16_add:
        stx pages
        tax                     ; the short run's length: Y counts up to 0 from its complement, and the
        beq @whole              ; pointer goes back by as much
        inc pages
        eor #$ff
        tay
        iny                     ; Y = 256 - the length
        txa
        clc
        adc _crc16_ptr          ; ptr += length - 256
        sta _crc16_ptr
        bcs :+
        dec _crc16_ptr+1
:       jmp @start
@whole: tay                     ; (0)
        lda pages
        beq _crc16_init         ; no bytes
@start: lda _crc16
        sta lo
        lda _crc16+1
        sta hi
@loop:  lda (_crc16_ptr),y
        eor hi
        sta hi                  ; x
        lsr a
        lsr a
        lsr a
        lsr a
        tax                     ; x >> 4
        asl a
        eor lo
        sta lo
        txa
        eor hi
        sta hi                  ; x'
        asl a
        asl a
        asl a
        tax
        asl a
        asl a                   ; (the carry: x' bit 3, for the rol)
        eor hi
        sta t                   ; the new low byte: x' << 5 ^ x'
        txa
        rol a                   ; x' << 4, the carry in bit 0
        eor lo
        sta hi
        lda t
        sta lo
        iny
        bne @loop
        inc _crc16_ptr+1
        dec pages
        bne @loop
        lda lo
        sta _crc16
        lda hi
        sta _crc16+1
_crc16_init:
        rts
