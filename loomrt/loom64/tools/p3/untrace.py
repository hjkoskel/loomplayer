#!/usr/bin/env python3
"""loom64 phase 3: the C64 test build's packed trace (src/p3/main.c) as the text records of
tools/p3/host.c and loomrt's trace (F, V, S, A, O, C, T, R, N), for compare.py.

usage: untrace.py TRACE.bin OUT.trace
GPLv2+."""
import struct
import sys

T_F, T_V, T_VS, T_S, T_A, T_O, T_C, T_T, T_R, T_N, T_W, T_H = range(1, 13)
W_FIELDS = 19  # (debug records: -DP3_WALKDBG)
T_END = 0xff

def text(slot, msg):
    """host.c hook_text (msg without its terminating 0)"""
    m = bytes(msg) + b'\0\0\0'
    out = f'T {slot} '
    i = 0
    while m[i]:
        c = m[i]
        if c == 0xff and m[i + 1]:
            code = m[i + 1]
            out += '\\xFF%02X' % code
            i += 1
            if code not in (1, 2, 3, 8):
                if not m[i + 1] or not m[i + 2]:
                    break
                out += '%02X%02X' % (m[i + 1], m[i + 2])
                i += 2
        elif 32 <= c < 127 and c != 0x5c:
            out += chr(c)
        else:
            out += '\\x%02X' % c
        i += 1
    return out

def main():
    d = open(sys.argv[1], 'rb').read()
    out = open(sys.argv[2], 'w')
    p, frame = 0, 0
    while p < len(d):
        t = d[p]
        p += 1
        if t == T_END:
            break
        if t == T_F:
            delta, room, cam = struct.unpack_from('<BBh', d, p)
            p += struct.calcsize('<BBh')
            frame += 1
            out.write(f'F {frame} delta={delta} room={room} cam={cam}\n')
        elif t == T_V:
            i, v = struct.unpack_from('<Bi', d, p)
            p += struct.calcsize('<Bi')
            out.write(f'V {i} {v}\n')
        elif t == T_VS:
            i, v = struct.unpack_from('<Bh', d, p)
            p += struct.calcsize('<Bh')
            out.write(f'V {i} {v}\n')
        elif t == T_S:
            i, num, st, where, offs, delay, freeze, cso = struct.unpack_from('<BHBBHiBB', d, p)
            p += struct.calcsize('<BHBBHiBB')
            out.write(f'S {i} num={num} st={st} where={where} offs={offs} delay={delay} freeze={freeze} cso={cso}\n')
        elif t == T_A:
            i, room, x, y, cost, face, mov, vis, elev, box = struct.unpack_from('<BBhhBhBBhB', d, p)
            p += struct.calcsize('<BBhhBhBBhB')
            out.write(f'A {i} room={room} x={x} y={y} cost={cost} face={face} mov={mov} vis={vis} elev={elev} box={box}\n')
        elif t == T_O:
            i, state, owner = struct.unpack_from('<HBB', d, p)
            p += struct.calcsize('<HBB')
            out.write(f'O {i} state={state} owner={owner}\n')
        elif t == T_C:
            i, c = struct.unpack_from('<HI', d, p)
            p += struct.calcsize('<HI')
            out.write(f'C {i} {c}\n')
        elif t == T_W:
            w = struct.unpack_from('<%dh' % W_FIELDS, d, p)
            p += 2 * W_FIELDS
            out.write('W ' + ' '.join(str(v) for v in w) + '\n')
        elif t == T_H:
            kind, ty, i, ln, off = struct.unpack_from('<BBBHH', d, p)
            p += struct.calcsize('<BBBHH')
            out.write(f'H {kind} {ty}/{i} {ln} at {off}\n')
        elif t == T_T:
            slot = d[p]
            e = d.index(0, p + 1)
            out.write(text(slot, d[p + 1:e]) + '\n')
            p = e + 1
        elif t == T_R:
            mx, v = struct.unpack_from('<HH', d, p)
            p += struct.calcsize('<HH')
            out.write(f'R {mx} {v}\n')
        elif t == T_N:
            i, v = d[p], d[p + 1]
            p += 2
            out.write(f'N {i} {v}\n')
        else:
            sys.exit(f'bad record {t} at {p - 1} (frame {frame})')
    print(f'{frame} frames')

main()
