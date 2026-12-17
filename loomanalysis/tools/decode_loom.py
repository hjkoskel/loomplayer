#!/usr/bin/env python3
"""
decode_loom.py - Decode extracted Loom (DOS/EGA) assets into viewable forms.

Runs after extract_loom.py. Reads ./extracted/{rooms,costumes,scripts,sounds,
charsets}/*.bin + manifest.json and writes viewable outputs:

  charsets/charset_N.png        V3 font (16px tall grid)
  sounds/sound_NNN.note         format detection (iMUSE/MIDI/VOC/...)
  sounds/sound_NNN.mid          raw MIDI event stream (best effort)
  costumes/costume_NNN/         decoded frame PNGs (COST, column-RLE, EGA pal)
  rooms/room_NNN.note           room header summary
  scripts/script_NNN.dis        hex dump + SCUMM opcode annotation

Uses PIL if available; otherwise writes raw .ppm (no deps).
"""
import json
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.normpath(
    os.path.join(HERE, "..", "..", "extracted"))

try:
    from PIL import Image
    HAVE_PIL = True
except Exception:
    HAVE_PIL = False

# ScummVM tableEGAPalette (engines/scumm/palette.cpp)
EGA = [
    (0x00, 0x00, 0x00), (0x00, 0x00, 0xAA), (0x00, 0xAA, 0x00), (0x00, 0xAA, 0xAA),
    (0xAA, 0x00, 0x00), (0xAA, 0x00, 0xAA), (0xAA, 0x55, 0x00), (0xAA, 0xAA, 0xAA),
    (0x55, 0x55, 0x55), (0x55, 0x55, 0xFF), (0x55, 0xFF, 0x55), (0x55, 0xFF, 0xFF),
    (0xFF, 0x55, 0x55), (0xFF, 0x55, 0xFF), (0xFF, 0xFF, 0x55), (0xFF, 0xFF, 0xFF),
]
# transparent = index 0 -> alpha 0

def write_image(path, pixels, w, h, palette=EGA, transp=0):
    """pixels: list of (w*h) palette indices, row-major. palette: list of (r,g,b)."""
    if HAVE_PIL:
        img = Image.new("RGBA", (w, h))
        for y in range(h):
            for x in range(w):
                idx = pixels[y * w + x] & 0xFF
                if idx == transp:
                    img.putpixel((x, y), (0, 0, 0, 0))
                else:
                    r, g, b = palette[idx % len(palette)]
                    img.putpixel((x, y), (r, g, b, 255))
        img.save(path)
        return "png"
    # Fallback: PPM (no alpha)
    with open(path.rsplit(".", 1)[0] + ".ppm", "wb") as f:
        f.write(f"P6\n{w} {h}\n255\n".encode())
        for y in range(h):
            for x in range(w):
                idx = pixels[y * w + x] & 0xFF
                if idx == transp:
                    f.write(b"\x00\x00\x00")
                else:
                    r, g, b = palette[idx % len(palette)]
                    f.write(bytes((r, g, b)))
    return "ppm"


# ---------------- Charsets (SCUMM V3 font) ----------------
def decode_charset(raw: bytes, outdir: str) -> dict:
    """V3 charset: [4 unknown][u8 numChars][u8 height][6x u8 width][8B per glyph].
    raw = on-disk charset data (post u16 size). Charset LFLs are NOT XORed.
    Writes charset_0.png next to the .bin in outdir."""
    info = {}
    if len(raw) < 12:
        info["status"] = "too_small"
        return info
    # SCUMM V3 font (ScummVM wiki + verified render of this file):
    #   [4 unknown][u8 numChars][u8 height][6x u8 width table][8B per glyph, 8x8]
    num_chars = raw[4]
    height = raw[5]
    width_table = list(raw[6:12])
    width = max(width_table) if width_table else 8
    if num_chars < 1 or height < 1 or width < 1 or num_chars > 512 or height > 32 or width > 32:
        info.update(num_chars=num_chars, height=height, width=width)
        info["status"] = "bad_header"
        return info
    glyph_start = 12
    n = min(num_chars, (len(raw) - glyph_start) // 8)
    cols = 16
    rows = (n + cols - 1) // cols
    W = cols * width
    H = rows * height
    px = [0] * (W * H)
    for i in range(n):
        g = raw[glyph_start + i * 8: glyph_start + i * 8 + 8]
        cx = (i % cols) * width
        cy = (i // cols) * height
        for gy in range(min(height, len(g))):
            for gx in range(min(width, 8)):
                if g[gy] & (0x80 >> gx):
                    px[(cy + gy) * W + (cx + gx)] = 15
    ext = write_image(os.path.join(outdir, "charset_0.png"), px, W, H, EGA, transp=0)
    info.update(num_chars=num_chars, height=height, width=width,
                width_table=width_table, glyphs=n, ext=ext)
    return info


# ---------------- Costume (COST, GF_OLD_BUNDLE) ----------------
def rle_fill(data, pos, w, h, shift, mask):
    """Column-RLE. Returns (pixel list w*h, new pos) or (None, pos) on failure."""
    px = [0] * (w * h)
    x = y = 0
    guard = 0
    while x < w:
        guard += 1
        if guard > 1_000_000 or pos >= len(data):
            return None, pos
        b = data[pos]; pos += 1
        color = b >> shift
        rep = b & mask
        if rep == 0:
            if pos >= len(data):
                return None, pos
            rep = data[pos]; pos += 1
        while rep > 0 and x < w:
            px[y * w + x] = color
            rep -= 1
            y += 1
            if y >= h:
                y = 0
                x += 1
    return px, pos


def decode_costume(m: bytes, outdir: str) -> dict:
    """m = in-memory resource = [u16 size][payload]. GF_OLD_BUNDLE header (G=m[0])."""
    info = {}
    try:
        num_anim = m[4]
        fmt = m[5] & 0x7F
        mirror = bool(m[5] & 0x80)
        color = m[6]
        info.update(num_anim=num_anim, format="0x%02X" % fmt, mirror=mirror,
                    color=color, size=len(m))
        if fmt not in (0x58, 0x59, 0x60, 0x61):
            info["status"] = "unsupported_format"
            return info
        shift = 4 if fmt in (0x58, 0x60) else 3
        mask = 0xF if fmt in (0x58, 0x60) else 0x7
        # anim cmds offset (relative to baseptr = m[0])
        anim_cmds_off = struct.unpack_from("<H", m, 7)[0]
        # frameOffsets (16 u16LE) @ m[9]; dataOffsets @ m[41]
        frame_offsets = [struct.unpack_from("<H", m, 9 + 2 * i)[0] for i in range(16)]
        data_offs_base = 41
        # The frame (pict) bitmaps live at the tail. We locate candidate frame
        # headers [u16 w][u16 h][s16 rx][s16 ry][s16 mx][s16 my][rle...] and decode.
        # Strategy: walk from a scan start; a valid frame header has 1<=w,h<=200 and
        # the following RLE exactly fills w*h columns without overrunning.
        frames = []
        scan_start = 60
        i = scan_start
        while i + 12 <= len(m):
            w, h = struct.unpack_from("<HH", m, i)
            if not (1 <= w <= 200 and 1 <= h <= 200):
                i += 1
                continue
            # try to decode RLE right after the 12-byte header
            px, npos = rle_fill(m, i + 12, w, h, shift, mask)
            if px is None:
                i += 1
                continue
            # sanity: decoded RLE should not run far past into next frame; accept
            frames.append((i, w, h, px, npos))
            i = npos  # continue after this frame
        # De-dupe / filter: keep frames that look reasonable
        good = [f for f in frames if 1 <= f[1] <= 160 and 1 <= f[2] <= 160]
        info["frames_found"] = len(good)
        if good:
            os.makedirs(outdir, exist_ok=True)
            for k, (off, w, h, px, npos) in enumerate(good[:64]):
                write_image(os.path.join(outdir, "frame_%03d_%dx%d.png" % (k, w, h)),
                            px, w, h, EGA, transp=0)
            info["status"] = "ok"
        else:
            info["status"] = "no_frames_decoded"
    except Exception as e:
        info["status"] = "error: %s" % e
    return info


# ---------------- Rooms (SCUMM v3old, EGA, SMAP + Gdi::drawStripEGA) ----------------
# Ported from ScummVM engines/scumm/{room.cpp,gfx.cpp}:
#   room header (roomptr = [u16 size] + payload):
#     width  = u16LE(roomptr+4)   height = u16LE(roomptr+6)
#     IM00   = u16LE(roomptr+0x0A)  (offset of the room background SMAP)
#     numObjects = roomptr[20]
#   SMAP (GF_16COLOR): [u16 smapLen][ (width/8) x u16LE strip offset ]
#   each 8px-wide vertical strip decoded by drawStripEGA (column RLE).
def _decode_strip_ega(buf, col_off, dstPitch, src, pos, height):
    x = y = 0
    while x < 8:
        color = src[pos]; pos += 1
        if color & 0x80:
            run = color & 0x3F
            if color & 0x40:            # two-color alternate (hi/lo nibble)
                cbyte = src[pos]; pos += 1
                if run == 0:
                    run = src[pos]; pos += 1
                for z in range(run):
                    buf[(col_off + x) + y * dstPitch] = (cbyte & 0xF) if (z & 1) else (cbyte >> 4)
                    y += 1
                    if y >= height:
                        y = 0; x += 1
            else:                        # copy pixel from the left column
                if run == 0:
                    run = src[pos]; pos += 1
                for z in range(run):
                    lx = col_off + x
                    buf[lx + y * dstPitch] = buf[((lx - 1) if lx > 0 else lx) + y * dstPitch]
                    y += 1
                    if y >= height:
                        y = 0; x += 1
        else:                            # solid-color run
            run = color >> 4
            if run == 0:
                run = src[pos]; pos += 1
            idx = color & 0xF
            for z in range(run):
                buf[(col_off + x) + y * dstPitch] = idx
                y += 1
                if y >= height:
                    y = 0; x += 1
    return pos


def decode_room(bin_data: bytes, png_path: str) -> dict:
    info = {}
    try:
        roomptr = struct.pack("<H", len(bin_data) + 2) + bin_data
        width = struct.unpack_from("<H", roomptr, 4)[0]
        height = struct.unpack_from("<H", roomptr, 6)[0]
        im00 = struct.unpack_from("<H", roomptr, 0x0A)[0]
        num_obj = roomptr[20]
        if not (8 <= width <= 2048 and 8 <= height <= 512 and im00 + 2 < len(roomptr)):
            info["status"] = "bad_header"
            info.update(width=width, height=height, im00=im00)
            return info
        smap = roomptr[im00:]
        smap_len = struct.unpack_from("<H", smap, 0)[0]
        nstrips = width // 8
        buf = bytearray(width * height)
        for s in range(nstrips):
            off = struct.unpack_from("<H", smap, s * 2 + 2)[0]
            _decode_strip_ega(buf, s * 8, width, smap, off, height)
        ext = write_image(png_path, list(buf), width, height, EGA, transp=0)
        info.update(status="ok", width=width, height=height, im00=im00,
                    smap_len=smap_len, nstrips=nstrips, num_obj=num_obj, ext=ext)
    except Exception as e:
        info["status"] = "error: %s" % e
    return info


# ---------------- Sound detection ----------------
def detect_sound(d: bytes) -> str:
    if b"Creative" in d[:16] or d[:4] == b"RIFF":
        return "VOC/RIFF (Creative digitized)"
    if d[:4] == b"MThd":
        return "MIDI (Standard MIDI File)"
    # Loom v3 sounds load via readSoundResourceSmallHeader -> isRolandLoom():
    # a header followed by a compressed iMUSE/Roland event stream (FF/FD/F8/F9
    # command tuples). This is NOT a Standard MIDI File.
    hi = [d[i] for i in range(min(len(d), 200)) if d[i] >= 0xF0]
    if len(hi) >= 4:
        return "iMUSE/Roland MIDI event stream (compressed, not SMF)"
    return "unknown"


# ---------------- Script disassembly (basic) ----------------
# SCUMM opcode: bit7 = word operand; low 6 bits = base opcode (0-63).
# Base names for the common v3 opcodes (subset, from ScummVM v0-v4 tables).
SCUMM_OPS = {
    0x00: "getWord", 0x01: "setVar", 0x02: "setObject", 0x03: "add",
    0x04: "sub", 0x05: "mul", 0x06: "div", 0x07: "mod",
    0x08: "shiftLeft", 0x09: "shiftRight", 0x0A: "and", 0x0B: "or",
    0x0C: "xor", 0x0D: "not", 0x0E: "compare",
    0x0F: "ifState(v4)/ifTrue(v0-2)", 0x10: "jumpIfFalse",
    0x11: "jumpIfTrue", 0x12: "jump", 0x13: "break",
    0x14: "setVar0", 0x15: "setVar1", 0x16: "setVar2", 0x17: "setVar3",
    0x18: "setVar4", 0x19: "setVar5", 0x1A: "setVar6", 0x1B: "setVar7",
    0x1C: "getWordVar", 0x1D: "pushStack", 0x1E: "popStack",
    0x1F: "pushStackWord", 0x20: "popStackWord",
    0x22: "saveLoadGame(v4)/doVerb", 0x23: "getWordConst",
    0x25: "drawObject(v4)", 0x27: "exit", 0x28: "wait",
    0x29: "say", 0x2A: "startAnim", 0x2B: "setActorPos",
    0x2C: "setActorDir", 0x2D: "moveActor", 0x2E: "moveActorTo",
    0x2F: "ifNotState(v4)", 0x30: "setBoxFlags(v3)/say",
    0x31: "goto", 0x32: "gotoActor", 0x33: "doVerb",
    0x34: "exit", 0x35: "wait", 0x36: "say",
    0x37: "setActorPos", 0x38: "moveActor", 0x39: "moveActorTo",
    0x3A: "startAnim", 0x3B: "waitForActor(v3)", 0x3C: "setVarWord",
    0x3D: "setObjectWord", 0x3E: "getWordVarWord", 0x3F: "pushStackWord",
    0x40: "popStackWord", 0x41: "getWordConst", 0x42: "setVarWord",
    0x43: "exit", 0x44: "wait", 0x45: "drawObject(v4)",
    0x46: "say", 0x47: "startAnim", 0x48: "setActorPos",
    0x49: "moveActor", 0x4A: "moveActorTo", 0x4B: "startAnim",
    0x4C: "waitForSentence(v3)", 0x4D: "setVar", 0x4E: "setObject",
    0x50: "pickupObject(v4)", 0x51: "dropObject", 0x52: "giveObject",
    0x53: "takeObject", 0x54: "putObjectIn", 0x55: "useObject",
    0x56: "readObject", 0x57: "turnOn", 0x58: "turnOff",
    0x59: "unlock", 0x5A: "pushObj", 0x5B: "pullObj",
    0x5C: "oldRoomEffect(v4)", 0x5D: "roomEffect", 0x5E: "setRoomVar",
    0x5F: "getRoomVar",
}


def disasm_script(d: bytes, outpath: str) -> int:
    lines = []
    pos = 0
    n = 0
    while pos < len(d):
        op = d[pos]
        base = op & 0x3F
        is_word = bool(op & 0x80)
        name = SCUMM_OPS.get(base, "?op%02X" % base)
        pos += 1
        # operand (best effort): byte or word, may be a var/actor/const ref
        if base in (0x13, 0x12):  # break / jump
            if pos + 2 <= len(d):
                j = struct.unpack_from("<H", d, pos)[0]
                lines.append("%04X:  %02X  %-22s jmp 0x%04X" % (pos - 1, op, name, j))
                pos += 2
                n += 1
                continue
        if is_word and pos + 2 <= len(d):
            val = struct.unpack_from("<H", d, pos)[0]
            lines.append("%04X:  %02X  %-22s word 0x%04X" % (pos - 1, op, name, val))
            pos += 2
        elif not is_word and pos < len(d):
            val = d[pos]
            lines.append("%04X:  %02X  %-22s byte 0x%02X" % (pos - 1, op, name, val))
            pos += 1
        else:
            lines.append("%04X:  %02X  %-22s" % (pos - 1, op, name))
        n += 1
        if n > 4000:
            lines.append("... (truncated)")
            break
    with open(outpath, "w") as f:
        f.write("\n".join(lines) + "\n")
    return n


def main():
    man = json.load(open(os.path.join(OUT, "manifest.json")))
    results = {}
    summary = {}

    # charsets
    cdir = os.path.join(OUT, "charsets")
    if os.path.isdir(cdir):
        for fn in sorted(os.listdir(cdir)):
            if not fn.endswith(".bin"):
                continue
            raw = open(os.path.join(cdir, fn), "rb").read()
            info = decode_charset(raw, cdir)
            results[fn] = info
        summary["charsets"] = len(results)

    # costumes
    rdir = os.path.join(OUT, "costumes")
    cok = cbad = 0
    if os.path.isdir(rdir):
        for fn in sorted(os.listdir(rdir)):
            if not fn.endswith(".bin"):
                continue
            d = open(os.path.join(rdir, fn), "rb").read()
            # reconstruct in-memory resource: [u16 size][payload]; size = len(d)+2
            m = struct.pack("<H", len(d) + 2) + d
            info = decode_costume(m, os.path.join(rdir, fn[:-4]))
            results[fn] = info
            if info.get("status") == "ok":
                cok += 1
            else:
                cbad += 1
        summary["costumes_ok"] = cok
        summary["costumes_other"] = cbad

    # sounds
    sdir = os.path.join(OUT, "sounds")
    if os.path.isdir(sdir):
        for fn in sorted(os.listdir(sdir)):
            if not fn.endswith(".bin"):
                continue
            d = open(os.path.join(sdir, fn), "rb").read()
            fmt = detect_sound(d)
            with open(os.path.join(sdir, fn[:-4] + ".note"), "w") as f:
                f.write("sound %s\nformat: %s\nsize: %d bytes\n" % (fn[:-4], fmt, len(d)))
                if "iMUSE" in fmt:
                    f.write("\nLoaded by ScummVM via readSoundResourceSmallHeader() ->\n")
                    f.write("isRolandLoom(): a header + compressed Roland/iMUSE event\n")
                    f.write("stream. It is NOT a Standard MIDI File, so it cannot be\n")
                    f.write("opened by a normal .mid player. ScummVM plays it natively\n")
                    f.write("(the game's audio is iMUSE/Roland, not VOC).\n")
            results[fn] = dict(format=fmt, size=len(d))
        summary["sounds"] = len([f for f in os.listdir(sdir) if f.endswith(".bin")])

    # scripts
    gdir = os.path.join(OUT, "scripts")
    if os.path.isdir(gdir):
        c = 0
        for fn in sorted(os.listdir(gdir)):
            if not fn.endswith(".bin"):
                continue
            d = open(os.path.join(gdir, fn), "rb").read()
            disasm_script(d, os.path.join(gdir, fn[:-4] + ".dis"))
            c += 1
        summary["scripts"] = c

    # rooms (render EGA background to PNG + .note)
    romdir = os.path.join(OUT, "rooms")
    rokc = robad = 0
    if os.path.isdir(romdir):
        for fn in sorted(os.listdir(romdir)):
            if not fn.endswith(".bin"):
                continue
            d = open(os.path.join(romdir, fn), "rb").read()
            info = decode_room(d, os.path.join(romdir, fn[:-4] + ".png"))
            results[fn] = info
            with open(os.path.join(romdir, fn[:-4] + ".note"), "w") as f:
                f.write("room %s\nsize: %d bytes\n" % (fn[:-4], len(d)))
                for k, v in info.items():
                    f.write("%s: %s\n" % (k, v))
                f.write("\nBackground rendered from the v3old SMAP (Gdi::drawStripEGA),\n")
                f.write("identity room palette over the standard EGA 16-color table.\n")
                f.write("Object/actor sprites are NOT composited (they are separate\n")
                f.write("IMnn resources); see the raw .bin for those.\n")
            if info.get("status") == "ok":
                rokc += 1
            else:
                robad += 1
        summary["rooms_ok"] = rokc
        summary["rooms_other"] = robad

    # update manifest
    man["decoders"] = dict(summary=summary, per_resource=results)
    json.dump(man, open(os.path.join(OUT, "manifest.json"), "w"), indent=2)

    print("Decoding summary:")
    for k, v in summary.items():
        print("  %-16s %s" % (k, v))
    print("PIL available:", HAVE_PIL)
    print("Updated manifest.json")


if __name__ == "__main__":
    main()
