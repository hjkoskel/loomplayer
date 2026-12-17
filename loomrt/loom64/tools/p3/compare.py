#!/usr/bin/env python3
"""loom64 phase 3: compares the engine's trace with loomrt's, frame by frame (LOOM64PORT.md 15).

usage: compare.py LOOM.l64src REF.trace OURS.trace [FRAMES] [--all]

Records compared each frame: F (room, camera), V, S, A, O, C, T, R, N. Variables are compared modulo
2^16 (loom64 keeps 16 bits, engine.h), except the timers 11, 12, 13 and 47. A script slot's offset in a
room (where 1, 3, 4) is mapped to loomrt's room chunk through the RCUT section (loom64's room logic
has its images cut out). Prints the first frame that differs and how; exit status 1 if one does.
GPLv2+."""
import struct
import sys

def cuts(path):
    d = open(path, 'rb').read()
    p, out = 12, {}
    while p + 8 <= len(d) and d[p:p + 3] != b'END':
        tag, n = d[p:p + 4], struct.unpack_from('<I', d, p + 4)[0]
        s = d[p + 8:p + 8 + n]
        if tag == b'RCUT':
            room = struct.unpack_from('<H', s)[0]
            out[room] = [struct.unpack_from('<II', s, o) for o in range(2, len(s), 8)]
        p += 8 + n
    return out

def frames(path, limit):
    cur, recs, room = None, [], 0
    for line in open(path):
        k = line[0]
        if k == 'F':
            if cur is not None:
                yield cur, room, recs
                if limit and cur >= limit:
                    return
            f = line.split()
            cur, recs = int(f[1]), [line.rstrip('\n')]
            room = int(f[3].split('=')[1])
        elif k in 'VSAOCTRN' and cur is not None:
            recs.append(line.rstrip('\n'))
    if cur is not None:
        yield cur, room, recs

def to_old(cutlist, off):
    """loom64's offset in a room -> the original's"""
    for start, length in cutlist:
        if start <= off:
            off += length
        else:
            break
    return off

def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    show_all = '--all' in sys.argv
    src, ref, ours = args[:3]
    limit = int(args[3]) if len(args) > 3 else 0
    cut = cuts(src)

    visited = set()

    def norm(recs, mine):
        """S records of a room script: the offset becomes the set of offsets it may be in loomrt's
        terms (a slot can start and stop between two records, so the room is not always known: every
        room visited so far is a candidate)"""
        out = []
        for r in recs:
            if r.startswith('S '):
                f = r.split()
                kv = dict(x.split('=') for x in f[2:])
                offs = {int(kv['offs'])}
                if mine and kv['where'] in ('1', '3', '4'):
                    offs = {to_old(cut[room], int(kv['offs'])) for room in visited if room in cut}
                key = 'S %s ' % f[1] + ' '.join('%s=%s' % (k, kv[k]) for k in ('num', 'st', 'where', 'delay', 'freeze', 'cso'))
                out.append((key, frozenset(offs)))
            elif r.startswith('V '):
                f = r.split()
                v = int(f[2])
                if f[1] not in ('11', '12', '13', '47'):
                    v &= 0xFFFF
                out.append(('V %s %d' % (f[1], v), None))
            else:
                out.append((r, None))
        return out

    def same(x, y):
        return x[0] == y[0] and (x[1] is None and y[1] is None or x[1] is not None and y[1] is not None and x[1] & y[1])

    diffs = 0
    it = frames(ours, limit)
    for (fr, rroom, rrecs) in frames(ref, limit):
        try:
            of, oroom, orecs = next(it)
        except StopIteration:
            print(f'ours ends before frame {fr}')
            return 1
        # the room the frame ends in: the last V 4 record of loomrt's frame, else its start room
        end_room = rroom
        for r in rrecs:
            if r.startswith('V 4 '):
                end_room = int(r.split()[2])
        visited.add(rroom)
        visited.add(end_room)
        a = norm(rrecs, False)
        b = norm(orecs, True)
        if len(a) != len(b) or not all(same(x, y) for x, y in zip(a, b)):
            only_ref = [rrecs[i] for i, x in enumerate(a) if not any(same(x, y) for y in b)]
            only_ours = [orecs[i] for i, y in enumerate(b) if not any(same(x, y) for x in a)]
            if not only_ref and not only_ours:
                only_ref, only_ours = ['(order)'] + rrecs, orecs
            print(f'frame {fr} differs (room {end_room}):')
            for r in only_ref[:20]:
                print('  loomrt:', r)
            for r in only_ours[:20]:
                print('  loom64:', r)
            diffs += 1
            if not show_all or diffs >= 10:
                return 1
    print(f'equal through frame {fr}')
    return 1 if diffs else 0

sys.exit(main())
