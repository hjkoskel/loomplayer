#!/usr/bin/env python3
"""loom64: a check for a cc65 (2.19) optimizer bug that this code must avoid.

A conditional expression whose value is stored through a pointer, an array element or a struct
reached by a pointer, with locals (C stack) as its results, comes out wrong with -O: the optimizer
keeps the target's address in ptr1 instead of on the C stack, corrects the stack offsets of the
comparison, but not those of the two results, so the store gets the wrong local:

    a->stepThreshold = t1 > t2 ? t1 : t2;    /* stores t1 when t2 is bigger */

Write such an assignment as if/else. This lists every statement that assigns a ?: through ->, [ ]
or *; each one is either rewritten or marked safe with a comment containing `cc65-ok` (results that
are constants or globals, or a target that is a plain global, do not hit it).

usage: cc65lint.py FILE.c ...   (exit 1 if any is found)
GPLv2+."""
import re
import sys

ASSIGN = re.compile(r'(->|\]|^\s*\*)[^=;?]*?[-+|&^]?=(?!=)[^;]*\?')


def statements(text):
    """(line, statement) pairs, comments removed, a statement ending at ; { or }"""
    def blank(m):  # (keeps the newlines, and a cc65-ok mark)
        c = m.group(0)
        return ('cc65-ok' if 'cc65-ok' in c else '') + re.sub(r'[^\n]', '', c)
    text = re.sub(r'/\*.*?\*/', blank, text, flags=re.S)
    text = re.sub(r'//[^\n]*', '', text)
    start, line = 0, 1
    for i, c in enumerate(text):
        if c in ';{}':
            st = text[start:i + 1]
            yield line + st[:len(st) - len(st.lstrip())].count('\n'), st.strip()
            line += st.count('\n')
            start = i + 1


bad = 0
for path in sys.argv[1:]:
    for line, st in statements(open(path).read()):
        flat = ' '.join(st.split())
        if '?' in flat and 'cc65-ok' not in flat and not flat.startswith(('#', 'return', 'if', 'while', 'for')) \
                and ASSIGN.search(flat):
            print(f'{path}:{line}: ?: stored through a pointer (cc65 -O bug, see tools/cc65lint.py): {flat}')
            bad += 1
sys.exit(1 if bad else 0)
