#!/usr/bin/env python3
"""
extract_loom.py - Extract all assets from the DOS/EGA version of Loom.

The game data (NN.LFL) is SCUMM v3-old ("v3old") resource files. Per
ScummVM (engines/scumm/resource_v3.cpp + scumm_v3.h) with GF_USE_KEY set
(Loom EGA has no GF_OLD256), EVERY byte of the room/costume/script/sound
files is XORed with 0xFF on read ("engine view"). The charset files
(99.LFL / 98.LFL) are read through a raw Common::File (loadCharset), so
they are NOT XORed.

Layout (engine view):
  * 00.LFL  = index only:
        u16 magic (0x0100)
        u16 numObjects
        numObjects * 4 bytes   (u24LE class, u8 owner/state)  [global objects]
        u8  numRooms           ; room N lives in file N (file bytes are skipped)
        numRooms * u8          ; (skipped) room file bytes
        numRooms * u16LE       ; room offsets (0xFFFF = unused)
        u8  numCostumes
        numCostumes * u8       ; file byte
        numCostumes * u16LE    ; offsets
        u8  numScripts
        numScripts * u8
        numScripts * u16LE
        u8  numSounds
        numSounds * u8
        numSounds * u16LE
  * Every other NN.LFL is a sequence of [u16LE size][payload] chunks that
    tile the file exactly. A resource at (file, offset) is the chunk
    data[offset : offset+size] where size = u16LE(data[offset]).

Usage:
    python3 extract_loom.py [LOOM_DIR] [OUT_DIR]
    defaults: LOOM_DIR=../originalLoom  OUT_DIR=../../extracted  (relative to this file)
"""
import json
import os
import struct
import sys

KEY = 0xFF  # GF_USE_KEY, version <= 3 -> XOR 0xFF on read


def xor_view(raw: bytes) -> bytes:
    return bytes(b ^ KEY for b in raw)


class LoomIndex:
    def __init__(self):
        self.magic = 0
        self.num_objects = 0
        self.objects = []          # (class24, owner_state8)
        self.num_rooms = 0
        self.room_file = []        # file byte (ignored by engine)
        self.room_offs = []
        self.num_costumes = 0
        self.costume_file = []
        self.costume_offs = []
        self.num_scripts = 0
        self.script_file = []
        self.script_offs = []
        self.num_sounds = 0
        self.sound_file = []
        self.sound_offs = []
        self.index_end = 0

    def parse(self, x: bytes):
        p = 0
        self.magic = struct.unpack_from("<H", x, p)[0]; p += 2
        if self.magic != 0x0100:
            raise ValueError(f"bad index magic 0x{self.magic:04X} (want 0x0100)")
        self.num_objects = struct.unpack_from("<H", x, p)[0]; p += 2
        for i in range(self.num_objects):
            cls = x[p] | (x[p + 1] << 8) | (x[p + 2] << 16)
            osb = x[p + 3]
            self.objects.append((cls, osb))
            p += 4

        def read_dir():
            nonlocal p
            num = x[p]; p += 1
            fbytes = list(x[p:p + num]); p += num
            offs = [struct.unpack_from("<H", x, p + 2 * i)[0] for i in range(num)]
            p += 2 * num
            return num, fbytes, offs

        self.num_rooms, self.room_file, self.room_offs = read_dir()
        self.num_costumes, self.costume_file, self.costume_offs = read_dir()
        self.num_scripts, self.script_file, self.script_offs = read_dir()
        self.num_sounds, self.sound_file, self.sound_offs = read_dir()
        self.index_end = p
        return self


def lfl_name(n: int) -> str:
    return f"{n:02d}.LFL"


def main(loom_dir: str, out_dir: str):
    os.makedirs(out_dir, exist_ok=True)

    # ---- load + decode all LFL files ----
    files = {}   # name -> (raw, engine_view)
    for fn in sorted(os.listdir(loom_dir)):
        if fn.upper().endswith(".LFL"):
            raw = open(os.path.join(loom_dir, fn), "rb").read()
            files[fn] = (raw, xor_view(raw))

    print(f"Loaded {len(files)} .LFL files from {loom_dir}")

    # ---- parse the 00.LFL index ----
    idx = LoomIndex().parse(files["00.LFL"][1])
    print(f"Index: magic=0x{idx.magic:04X} objects={idx.num_objects} "
          f"rooms={idx.num_rooms} costumes={idx.num_costumes} "
          f"scripts={idx.num_scripts} sounds={idx.num_sounds} "
          f"(index ends @0x{idx.index_end:X})")

    # ---- build resource list: (type, id, file, offset) ----
    resources = []   # dict per resource
    for i in range(idx.num_rooms):
        resources.append(dict(type="room", id=i, file=lfl_name(i),
                              off=idx.room_offs[i]))
    for i in range(idx.num_costumes):
        resources.append(dict(type="costume", id=i, file=lfl_name(idx.costume_file[i]),
                              off=idx.costume_offs[i]))
    for i in range(idx.num_scripts):
        resources.append(dict(type="script", id=i, file=lfl_name(idx.script_file[i]),
                              off=idx.script_offs[i]))
    for i in range(idx.num_sounds):
        resources.append(dict(type="sound", id=i, file=lfl_name(idx.sound_file[i]),
                              off=idx.sound_offs[i]))

    # ---- extract each resource ----
    counts = {}
    manifest = []
    for r in resources:
        t, rid, fn, off = r["type"], r["id"], r["file"], r["off"]
        r["status"] = "ok"
        r["size"] = 0
        r["path"] = ""
        if off == 0xFFFF:
            r["status"] = "unused"
            continue
        if fn not in files:
            r["status"] = "missing_file"
            continue
        x = files[fn][1]
        if off + 2 > len(x):
            r["status"] = "bad_offset"
            continue
        size = struct.unpack_from("<H", x, off)[0]
        if size < 2 or off + size > len(x):
            r["status"] = "bad_size"
            r["size"] = size
            continue
        payload = x[off + 2: off + size]
        sub = os.path.join(out_dir, t + "s")
        os.makedirs(sub, exist_ok=True)
        outfn = f"{t}_{rid:03d}.bin"
        outpath = os.path.join(sub, outfn)
        with open(outpath, "wb") as f:
            f.write(payload)
        r["size"] = size
        r["path"] = os.path.relpath(outpath, out_dir)
        counts[t] = counts.get(t, 0) + 1
    manifest.extend(resources)   # room/costume/script/sound entries

    # ---- charsets (NOT XORed) ----
    for no in (0, 1):
        fn = lfl_name(99 - no)
        cpath = os.path.join(out_dir, "charsets", f"charset_{no}.bin")
        os.makedirs(os.path.join(out_dir, "charsets"), exist_ok=True)
        entry = dict(type="charset", id=no, file=fn, off=0)
        if fn in files:
            raw = files[fn][0]
            size = struct.unpack_from("<H", raw, 0)[0]
            with open(cpath, "wb") as f:
                f.write(raw[2: 2 + size] if 2 + size <= len(raw) else raw[2:])
            entry.update(status="ok", size=size,
                         path=os.path.relpath(cpath, out_dir))
        else:
            entry.update(status="missing_file", size=0, path="")
        manifest.append(entry)
        counts["charset"] = counts.get("charset", 0) + (1 if entry["status"] == "ok" else 0)

    # ---- write decoded whole-file copies (engine view) for reference ----
    dec_dir = os.path.join(out_dir, "lfl_decoded")
    os.makedirs(dec_dir, exist_ok=True)
    for fn, (raw, x) in files.items():
        with open(os.path.join(dec_dir, fn), "wb") as f:
            f.write(x)

    # ---- sanity: verify each file's chunk chain tiles to EOF ----
    chain_report = {}
    for fn, (raw, x) in files.items():
        # 00.LFL is the index; 98/99.LFL are charsets (raw, not chunk chains)
        if fn in ("00.LFL", "98.LFL", "99.LFL"):
            continue
        pos, nch, ok = 0, 0, True
        while pos + 2 <= len(x):
            sz = struct.unpack_from("<H", x, pos)[0]
            if sz < 2 or pos + sz > len(x):
                ok = False
                break
            pos += sz
            nch += 1
        chain_report[fn] = dict(chunks=nch, tiles_to_eof=ok and pos == len(x))

    # ---- manifest ----
    manifest.sort(key=lambda e: (e["type"], e["id"]))
    man = dict(
        game="Loom (DOS / EGA, SCUMM v3old)",
        xor_key=KEY,
        source_dir=loom_dir,
        counts=counts,
        index=dict(
            magic=f"0x{idx.magic:04X}",
            num_objects=idx.num_objects,
            non_zero_objects=sum(1 for c, o in idx.objects if c or o),
            num_rooms=idx.num_rooms,
            num_costumes=idx.num_costumes,
            num_scripts=idx.num_scripts,
            num_sounds=idx.num_sounds,
            index_end=f"0x{idx.index_end:X}",
        ),
        chunk_chain=chain_report,
        resources=manifest,
    )
    with open(os.path.join(out_dir, "manifest.json"), "w") as f:
        json.dump(man, f, indent=2)

    # ---- human-readable index ----
    with open(os.path.join(out_dir, "index.txt"), "w") as f:
        f.write("Loom DOS/EGA - extracted resource index\n")
        f.write("=" * 60 + "\n\n")
        f.write(f"XOR key: 0x{KEY:02X}  (GF_USE_KEY, SCUMM v3old)\n")
        f.write(f"Global objects: {idx.num_objects} "
                f"({man['index']['non_zero_objects']} non-zero)\n\n")
        for t in ("room", "costume", "script", "sound", "charset"):
            rows = [e for e in manifest if e["type"] == t]
            f.write(f"---- {t}s ({len(rows)}) ----\n")
            for e in rows:
                f.write(f"  {t}_{e['id']:03d}: file={e['file']:<7} "
                        f"off=0x{e['off']:04X} size={e.get('size',0):6d} "
                        f"[{e['status']}]\n")
            f.write("\n")

    print(f"\nExtracted: " + ", ".join(f"{k}={v}" for k, v in sorted(counts.items())))
    bad = {}
    for e in manifest:
        if e["status"] not in ("ok", "unused"):
            bad[e["status"]] = bad.get(e["status"], 0) + 1
    if bad:
        print("Non-ok resources: " + ", ".join(f"{k}={v}" for k, v in sorted(bad.items())))
    print(f"Manifest: {os.path.join(out_dir, 'manifest.json')}")
    print(f"Index   : {os.path.join(out_dir, 'index.txt')}")
    print(f"Output  : {out_dir}")


if __name__ == "__main__":
    here = os.path.dirname(os.path.abspath(__file__))
    loom_dir = sys.argv[1] if len(sys.argv) > 1 else os.path.normpath(
        os.path.join(here, "..", "..", "originalLoom"))
    out_dir = sys.argv[2] if len(sys.argv) > 2 else os.path.normpath(
        os.path.join(here, "..", "..", "extracted"))
    main(loom_dir, out_dir)
