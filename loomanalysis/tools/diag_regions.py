#!/usr/bin/env python3
"""diag_regions.py - print annotated raw/XOR views of 00.LFL index tail regions."""
import os
import struct
import sys

LOOM = sys.argv[1] if len(sys.argv) > 1 else r"C:\Users\neuro\Downloads\LOOM"
raw = open(os.path.join(LOOM, "00.LFL"), "rb").read()
x = bytes(b ^ 0xFF for b in raw)


def line(off):
    print(f"{off:05X} | " + " ".join(f"{b:02X}" for b in raw[off:off + 16]) +
          " || " + " ".join(f"{b:02X}" for b in x[off:off + 16]))


N = struct.unpack_from("<H", x, 2)[0]
p = 4 + 4 * N            # -> R byte
R = x[p]
print(f"N={N}  R byte @0x{p:X} = {R}")
line(p)                  # R + start of file-no bytes
for k in range(1, R // 8 + 2):
    line(p + 1 + (k - 1) * 8)

fnos = x[p + 1:p + 1 + R]
offstart = p + 1 + R
print("nonzero file-no bytes:", [(i, f"{v:02X}") for i, v in enumerate(fnos) if v])
offs = [struct.unpack_from("<H", x, offstart + 2 * i)[0] for i in range(R)]
print(f"room offsets start @0x{offstart:X}; nonzero/interesting:")
for i, o in enumerate(offs):
    if o != 0:
        print(f"   room {i}: 0x{o:04X}")
print("count of zero offsets:", sum(1 for o in offs if o == 0))

# costume / script / sound counts at successive positions
q = offstart + 2 * R
for label in ("costumes", "scripts", "sounds"):
    n = x[q]
    print(f"{label}: count byte @0x{q:X} = {n} (raw {raw[q]:02X})")
    line(q)
    q += 1 + 3 * n

print("total index end:", hex(q))

# object table: first and last non-zero entries detail
objs_p = 4
nz = []
for i in range(N):
    cls = x[objs_p] | (x[objs_p + 1] << 8) | (x[objs_p + 2] << 16)
    osb = x[objs_p + 3]
    if cls or osb:
        nz.append((i, cls, osb))
    objs_p += 4
print("nonzero object entries:", len(nz), "first:", nz[:8], "last:", nz[-4:])
