#!/usr/bin/env python3
"""
parse_index00.py - Decode Loom (EGA) 00.LFL as ScummEngine_v3old sees it.

Model (from tools/ref/resource_v3.cpp, resource_v4.cpp, resource.cpp):
  * v3 without GF_OLD256 -> ScummEngine_v3old: _resourceHeaderSize=4,
    features |= GF_OLD_BUNDLE; and (via ScummEngine_v5 ctor) GF_USE_KEY
    is set because Loom EGA has no GF_OLD256.
  * getEncByte(room): GF_USE_KEY && version<=3 -> 0xFF  => every byte of
    every .LFL file is XORed with 0xFF on read ("engine view").
  * v3old::readIndexFile() (file position in engine view):
      [u16 magic 0x0100][u16 N objects]
      [N x {u24LE class, u8 owner/state}]          (v4::readGlobalObjects)
      [u8 numRooms][numRooms file-no bytes][numRooms x u16LE offs]
      [u8 numCostumes][per: 1 room byte + 2 off LE]
      [u8 numScripts ][per: 1 room byte + 2 off LE]
      [u8 numSounds  ][per: 1 room byte + 2 off LE]   <- end of index proper
  * Anything after that in 00.LFL is room-0 bundle data, addressed only via
    index entries whose "room" field == 0 (loadResource seeks to the offset
    and reads [u16 total-size][payload]).

Usage: python parse_index00.py [LOOM_DIR]
"""
import os
import struct
import sys

LOOM = sys.argv[1] if len(sys.argv) > 1 else r"C:\Users\neuro\Downloads\LOOM"


def lfl(name):
    path = os.path.join(LOOM, name)
    return open(path, "rb").read() if os.path.exists(path) else None


def xview(raw: bytes) -> bytes:
    """Engine view: raw file XOR 0xFF (GF_USE_KEY, version <= 3)."""
    return bytes(b ^ 0xFF for b in raw)


def main():
    raw = lfl("00.LFL")
    print(f"== 00.LFL == size={len(raw)} (0x{len(raw):X})  [raw file, on-disk view]")

    x = xview(raw)

    print("\n-- v3old::readIndexFile (engine view = raw XOR 0xFF) --")
    magic = struct.unpack_from("<H", x, 0)[0]
    N = struct.unpack_from("<H", x, 2)[0]
    print(f"magic @0x00     : {magic:04X}   (expect 0100) {'OK' if magic == 0x0100 else 'MISMATCH'}")
    print(f"numObjects @0x02: {N}")

    p = 4
    objs = []
    for i in range(N):
        cls = x[p] | (x[p + 1] << 8) | (x[p + 2] << 16)
        osb = x[p + 3]
        objs.append((cls, osb))
        p += 4
    nz = [(i, c, o) for i, (c, o) in enumerate(objs) if c or o]
    print(f"object table @0x{4:X}..0x{p:X} ({N}*4 bytes); non-zero entries: {len(nz)}")
    show = nz[:25] + ([("...", 0, 0)] if len(nz) > 30 else []) + (nz[-5:] if len(nz) > 30 else [])
    for i, c, o in show:
        if isinstance(i, str):
            print(f"   ...")
        else:
            print(f"   obj {i:4d}: class=0x{c:06X} owner/state={o:02X} (owner={o & 0xF}, state={(o >> 4) & 0xF})")

    def read_dir(p, label):
        num = x[p]
        p += 1
        rooms = list(x[p:p + num])
        p += num
        offs = [struct.unpack_from("<H", x, p + 2 * i)[0] for i in range(num)]
        p += 2 * num
        print(f"{label}: count={num} (dir @0x{p - 3*num:X})")
        return p, num, rooms, offs

    R = x[p]; p += 1
    room_filenos = list(x[p:p + R]); p += R          # skipped by v3old (rtRoom hard-codes _roomno=idx)
    room_offs = [struct.unpack_from("<H", x, p + 2 * i)[0] for i in range(R)]; p += 2 * R
    print(f"numRooms @0x{p - 1 - 2*R - R:X}: {R}   (file-no bytes: all zero = {all(b == 0 for b in room_filenos)})")

    p, C, cost_rooms, cost_offs = read_dir(p, "costumes")
    p, S, scr_rooms, scr_offs = read_dir(p, "scripts")
    p, ND, snd_rooms, snd_offs = read_dir(p, "sounds")
    print(f"\nindex proper ends @0x{p:X}")

    # ---------- room table ----------
    print("\n-- rooms (room N lives in file %02d.LFL at the listed offset) --" % 0)
    for i in range(R):
        off = room_offs[i]
        fn = f"{i:02d}.LFL" if i else "00.LFL"
        data = lfl(fn)
        tag = ""
        xv = xview(data) if data is not None else b""
        if off == 0xFFFF:
            tag = "INVALID (unused)" + (" [file absent]" if data is None else "")
        elif data is None:
            tag = f"off=0x{off:X} but FILE MISSING"
        elif off + 2 <= len(xv):
            sz = struct.unpack_from("<H", xv, off)[0]
            ok = sz <= len(xv) - off
            tag = f"file={len(data):6d}B chunk-size@off=0x{sz:X}" + ("" if ok else " [TOO BIG]")
        else:
            tag = "? bad offset past EOF"
        print(f"   room {i:3d}: file={fn}  offs=0x{off:04X}  {tag}")

    # ---------- costumes / scripts / sounds ----------
    for label, rooms, offs in (("costumes", cost_rooms, cost_offs),
                               ("scripts", scr_rooms, scr_offs),
                               ("sounds", snd_rooms, snd_offs)):
        print(f"\n-- {label} ({len(offs)}) --")
        by_file = {}
        for i, (r, o) in enumerate(zip(rooms, offs)):
            fn = f"{r:02d}.LFL"
            by_file.setdefault(fn, []).append((i, o))
        for fn in sorted(by_file):
            items = by_file[fn]
            data = lfl(fn)
            desc = []
            for i, o in items[:12]:
                if data is None:
                    desc.append(f"#{i}@0x{o:X}(no file)")
                elif o + 2 <= len(xview(data)):
                    sz = struct.unpack_from("<H", xview(data), o)[0]
                    desc.append(f"#{i}@0x{o:X} size={sz}")
                else:
                    desc.append(f"#{i}@0x{o:X}(BAD)")
            print(f"   in {fn}: " + ", ".join(desc) + (" ..." if len(items) > 12 else ""))

    # ---------- tail of 00.LFL (room-0 bundle data) ----------
    tail = x[p:]
    print(f"\n-- 00.LFL tail after index: 0x{p:X}..0x{len(x):X} ({len(tail)} bytes, engine view) --")
    q = 0
    nchunks = 0
    clean = False
    while q < len(tail):
        if q + 2 > len(tail):
            print(f"   @+0x{q:03X}: leftover {len(tail)-q} bytes (cannot read u16)")
            break
        sz = struct.unpack_from("<H", tail, q)[0]
        rawsz = struct.unpack_from("<H", raw, p + q)[0]
        print(f"   chunk @file 0x{p+q:04X}: size={sz} (raw 0x{rawsz:04X}) payload-head={tail[q+2:q+18].hex(' ')}")
        if sz < 2 or q + sz > len(tail):
            print(f"      -> does NOT tile cleanly to EOF")
            break
        q += sz
        nchunks += 1
    else:
        clean = (q == len(tail))
    if clean:
        print(f"   tail tiles cleanly into {nchunks} chunk(s), ends exactly at EOF")

    # ---------- charsets (v3::loadCharset: file "99-no".LFL) ----------
    print("\n-- v3 charsets: loadCharset(no) opens '%02d.LFL' % (99-no) --")
    for no in (0, 1):
        fn = f"{99 - no:02d}.LFL"
        data = lfl(fn)
        if data is None:
            print(f"   charset {no}: {fn} MISSING")
        else:
            sz = struct.unpack_from("<H", xview(data), 0)[0]
            print(f"   charset {no}: {fn} len={len(data)} size-field@0={sz} (fits={sz <= len(data)})")

    # ---------- whole-file chunk walk of sample room files (engine view) ----------
    print("\n-- sanity: full [u16-size] chain in sample room files --")
    for fn in ("00.LFL", "01.LFL", "99.LFL"):
        data = lfl(fn)
        if not data:
            continue
        d = xview(data)
        start = 4 + 4 * N + (1 + 3 * R) + (1 + 3 * C) + (1 + 3 * S) + (1 + 3 * ND) if fn == "00.LFL" else 0
        chain, q = [], start
        while q + 2 <= len(d):
            sz = struct.unpack_from("<H", d, q)[0]
            if sz < 2 or q + sz > len(d):
                break
            chain.append((q, sz))
            q += sz
        end_ok = (q == len(d))
        print(f"   {fn}: from 0x{start:X}: {len(chain)} chunks, ends at EOF: {end_ok}")
        for s, e in chain[:24]:
            print(f"      [0x{s:05X} size={e}]")


if __name__ == "__main__":
    main()

