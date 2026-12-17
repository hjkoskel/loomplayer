#!/usr/bin/env python3
"""The overlay banks' loads weighed by their sizes: which banks' copying costs the most.

  loadbytes.py LOADS.txt P4.map BANKS.txt [N]

LOADS.txt: p3.py's (bank, loads a line; counted from the run's start), P4.map: the program's map (the
banks' sizes: its OVLn segments), BANKS.txt: tools/ovl/ovlsplit.py's functions and their banks.
GPLv2+."""
import re
import sys

loads = {int(b): int(n) for b, n in (l.split() for l in open(sys.argv[1]))}
size = {int(b): int(s, 16) for b, s in re.findall(r'^OVL(\d+)\s+\S+\s+\S+\s+([0-9A-F]+)', open(sys.argv[2]).read(), re.M)}
names = {}
for line in open(sys.argv[3]):
    n, b = line.split()
    names.setdefault(int(b), []).append(n[3:])
top = int(sys.argv[4]) if len(sys.argv) > 4 else 20
rows = sorted(((n * size.get(b, 0), b, n) for b, n in loads.items()), reverse=True)
total = sum(r[0] for r in rows)
print(f'{sum(loads.values())} loads, {total} bytes copied')
for byt, b, n in rows[:top]:
    print(f'  {100 * byt / total:5.1f}%  bank {b} ({size.get(b, 0)} bytes, {n} loads): {" ".join(sorted(names.get(b, []))[:6])}')
