; the 1581 drive code (src/drive/d1581.s, assembled for $0500), uploaded by fl_install. GPLv2+.
        .export _fl_drive, _fl_drive_size
.ifdef IN_ONCE
        .segment "ONCE"         ; (the p3 build: only the install reads it)
.else
        .segment "RODATA"
.endif
_fl_drive:
        .incbin "d1581.bin"
_fl_drive_size:
        .word _fl_drive_size - _fl_drive
