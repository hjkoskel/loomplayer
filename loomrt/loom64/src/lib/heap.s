; loom64: the heap is what the memory map leaves between the end of BSS and the C stack
; (cfg/loom64.cfg). GPLv2+.
;   extern unsigned char heap_start[];  extern const unsigned heap_size;
        .export _heap_start, _heap_size
        .import __BSS_RUN__, __BSS_SIZE__, __MAIN_START__, __MAIN_SIZE__, __STACKSIZE__

_heap_start = __BSS_RUN__ + __BSS_SIZE__

        .segment "RODATA"
_heap_size:
        .word __MAIN_START__ + __MAIN_SIZE__ - __STACKSIZE__ - (__BSS_RUN__ + __BSS_SIZE__)
