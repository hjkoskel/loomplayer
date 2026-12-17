#!/usr/bin/env python3
"""loom64: the heap size of a build (src/lib/heap.s) from its ld65 map: the end of MAIN minus the C
stack, minus the end of BSS.

usage: heapsize.py BUILD.map
GPLv2+."""
import re
import sys

text = open(sys.argv[1]).read()


def sym(name):
    m = re.search(r'\b' + re.escape(name) + r'\s+([0-9A-F]{6})\b', text)
    return int(m.group(1), 16)


main_end = sym('__MAIN_START__') + sym('__MAIN_SIZE__')
print(main_end - sym('__STACKSIZE__') - (sym('__BSS_RUN__') + sym('__BSS_SIZE__')))
