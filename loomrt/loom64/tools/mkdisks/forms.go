package main

import (
	"fmt"
	"sort"

	"loom64/tools/lz"
)

// loom64's resource types (the index's type byte; the engine's resource manager uses the same numbers)
const (
	rtRoomLogic = 1 // the room chunk without its images (l64export RLOG) and local scripts (roomSplit)
	rtRoomBG    = 2 // background cells + z-plane, in column blocks (roomBG)
	rtRoomObj   = 3 // object images, their z-planes, verb image numbers (roomObjects), in blocks (blocked)
	rtCostume   = 4 // tables (packed) + cel data (unpacked, first-draw order) (costumeForm)
	rtScript    = 5 // a global script, unchanged
	rtSound     = 6 // a relocatable SID sound (sidconv -l64); all on disk 1, unpacked into the REU at boot
	rtVerbImage = 7 // u8 wc, u8 hc, cells
	// rtResident: loaded once at boot: 0 font, 1 colours, 2 global objects, 3 SID driver, 4 the game
	// charset's widths (u8 n, u8 height, n widths); 5 its glyphs, n x 8 bytes (read when a script
	// makes a cursor from a character)
	rtResident = 8
	rtCelList    = 9  // a room's cels to read at room entry (roomCelList)
	rtRoomLocals = 10 // a room's local scripts, each packed by itself (roomSplit)
	rtLast       = rtRoomLocals
)

var typeNames = map[int]string{rtRoomLogic: "room logic", rtRoomBG: "room background", rtRoomObj: "room objects",
	rtCostume: "costume", rtScript: "script", rtSound: "sound", rtVerbImage: "verb image", rtResident: "resident",
	rtCelList: "cel list", rtRoomLocals: "local scripts"}

type resID struct{ typ, id int }

func (r resID) String() string { return fmt.Sprintf("%s %d", typeNames[r.typ], r.id) }

// resource: what goes on disk (stored), and what the engine ends up with (unpacked, its CRC)
type resource struct {
	resID
	unpacked []byte // the resource as the engine uses it (rtRoomBG: the cells, block after block)
	stored   []byte // on disk: LZ of unpacked; rtRoomBG: the block container as it is kept in memory
}

func (r *resource) blocks() int { return (chainHeader + len(r.stored) + 253) / 254 }

func packed(id resID, b []byte) *resource {
	return &resource{resID: id, unpacked: b, stored: lz.Pack(b)}
}

// cells of a rectangle, row-major as the pack stores them
func put16(b []byte, v int) []byte { return append(b, byte(v), byte(v>>8)) }

// roomBG: the background as column blocks, so scrolling decodes only what comes into view.
//
//	u8 wc, u8 hc, u8 bg, u8 columns per block, u8 blocks, u16 offset[blocks+1] (from the start),
//	then each block: LZ of its columns; a column is hc*8 bitmap bytes (cell by cell, top down),
//	hc screen bytes, hc colour bytes, then hc*8 z-plane bytes (one per line, bit 7 leftmost).
const bgColsPerBlock = 4

func roomBG(room int, c *cells, m *mask) (*resource, error) {
	if m == nil || m.strips != c.wc || m.h != c.hc*8 {
		return nil, fmt.Errorf("room %d: z-plane does not match the cells", room)
	}
	col := func(x int) []byte {
		var b []byte
		for y := 0; y < c.hc; y++ {
			o := (y*c.wc + x) * cellBytes
			b = append(b, c.data[o:o+8]...)
		}
		for y := 0; y < c.hc; y++ {
			b = append(b, c.data[(y*c.wc+x)*cellBytes+8])
		}
		for y := 0; y < c.hc; y++ {
			b = append(b, c.data[(y*c.wc+x)*cellBytes+9])
		}
		for y := 0; y < m.h; y++ {
			b = append(b, m.data[y*m.strips+x])
		}
		return b
	}
	nb := (c.wc + bgColsPerBlock - 1) / bgColsPerBlock
	if c.wc > 255 || c.hc > 255 || nb > 255 {
		return nil, fmt.Errorf("room %d: too large", room)
	}
	hdr := []byte{byte(c.wc), byte(c.hc), byte(c.bg), bgColsPerBlock, byte(nb)}
	var unpacked, body []byte
	var offs []int
	start := len(hdr) + 2*(nb+1)
	for b := 0; b < nb; b++ {
		var u []byte
		for x := b * bgColsPerBlock; x < (b+1)*bgColsPerBlock && x < c.wc; x++ {
			u = append(u, col(x)...)
		}
		unpacked = append(unpacked, u...)
		offs = append(offs, start+len(body))
		body = append(body, lz.Pack(u)...)
	}
	offs = append(offs, start+len(body))
	for _, o := range offs {
		hdr = put16(hdr, o)
	}
	return &resource{resID: resID{rtRoomBG, room}, unpacked: unpacked, stored: append(hdr, body...)}, nil
}

// roomObjects: the room's object images (cells drawn over the room), their own z-planes, and which
// verb image each object becomes (setVerbObject).
//
//	u8 n, n x { u16 objNr, u8 xc, yc, wc, hc, u16 cells offset (0: no image),
//	            u8 mask x (strips), u8 mask w (strips), u8 mask y (lines), u8 mask h, u16 mask offset (0: none) }
//	u8 v, v x { u16 objNr, u8 verb image ($FF: this room's own, at the offset), u16 offset }
//	then the cells (row-major), masks (rows of w bytes) and own verb images (u8 wc, u8 hc, cells)
//
// A verb image several rooms share (the distaff's) is a resource of its own (rtVerbImage); one only
// this room has is kept here.
type verbRef struct {
	shared int    // rtVerbImage id, -1: own
	img    *cells // own
}

func roomObjects(room int, p *pack, g *logic, verbs map[int]verbRef) (*resource, error) {
	nrs := map[int]bool{}
	for k := range p.objs {
		if k[0] == room {
			nrs[k[1]] = true
		}
	}
	for k := range g.objMasks {
		if k[0] == room {
			nrs[k[1]] = true
		}
	}
	var list []int
	for n := range nrs {
		list = append(list, n)
	}
	sort.Ints(list)
	var vlist []int
	for n := range verbs {
		vlist = append(vlist, n)
	}
	sort.Ints(vlist)
	if len(list) > 255 || len(vlist) > 255 {
		return nil, fmt.Errorf("room %d: too many objects", room)
	}
	head := []byte{byte(len(list))}
	dataAt := 1 + 14*len(list) + 1 + 5*len(vlist)
	var data []byte
	for _, n := range list {
		head = put16(head, n)
		if c := p.objs[[2]int{room, n}]; c != nil {
			head = append(head, byte(c.xc), byte(c.yc), byte(c.wc), byte(c.hc))
			head = put16(head, dataAt+len(data))
			data = append(data, c.data...)
		} else {
			head = append(head, 0, 0, 0, 0, 0, 0)
		}
		if m := g.objMasks[[2]int{room, n}]; m != nil {
			if m.h > 255 {
				return nil, fmt.Errorf("room %d object %d: mask too tall", room, n)
			}
			head = append(head, byte(m.x0), byte(m.w), byte(m.y0), byte(m.h))
			head = put16(head, dataAt+len(data))
			data = append(data, m.data...)
		} else {
			head = append(head, 0, 0, 0, 0, 0, 0)
		}
	}
	head = append(head, byte(len(vlist)))
	var own [][]byte
	for _, n := range vlist {
		head = put16(head, n)
		if v := verbs[n]; v.shared >= 0 {
			head = append(head, byte(v.shared), 0, 0)
		} else {
			head = append(head, 0xFF)
			head = put16(head, -1) // patched below
			own = append(own, append([]byte{byte(v.img.wc), byte(v.img.hc)}, v.img.data...))
		}
	}
	if len(head) != dataAt {
		panic("roomObjects: layout")
	}
	k := 0
	for i := range vlist {
		e := 1 + 14*len(list) + 1 + 5*i
		if head[e+2] == 0xFF {
			o := dataAt + len(data)
			head[e+3], head[e+4] = byte(o), byte(o>>8)
			data = append(data, own[k]...)
			k++
		}
	}
	return blocked(resID{rtRoomObj, room}, append(head, data...))
}

// objBlock: the unpacked bytes in one block of a blocked resource
const objBlock = 1024

// blocked: b packed in blocks of objBlock bytes, each by itself, so the C64 can unpack it into the REU
// through a small buffer (src/p4/plat.c big_load; LOOM64PORT.md 16.4). Stored: u8 blocks, u16 offset
// of each block and of the end (from the start of the stored form), the blocks.
func blocked(id resID, b []byte) (*resource, error) {
	nb := (len(b) + objBlock - 1) / objBlock
	if nb > 255 {
		return nil, fmt.Errorf("%v: %d bytes, too many blocks", id, len(b))
	}
	var blocks [][]byte
	for i := 0; i < nb; i++ {
		end := (i + 1) * objBlock
		if end > len(b) {
			end = len(b)
		}
		blocks = append(blocks, lz.Pack(b[i*objBlock:end]))
	}
	st := []byte{byte(nb)}
	at := 1 + 2*(nb+1)
	for _, k := range blocks {
		st = put16(st, at)
		at += len(k)
	}
	st = put16(st, at)
	if at > 0xFFFF {
		return nil, fmt.Errorf("%v: too big", id)
	}
	for _, k := range blocks {
		st = append(st, k...)
	}
	return &resource{resID: id, unpacked: b, stored: st}, nil
}

// costumeForm: a costume as loom64 keeps it, in two parts, so that one cel can be read from disk
// alone (LOOM64PORT.md 13.5):
//   - tables (kept in memory while the costume is in use): the costume's structure (header, tables,
//     animation commands) with each frame-table entry pointing at a cel record instead of a cel,
//     then the records. Compact (bit 2 of the format byte, structure[5], set), 10 bytes each: u8
//     width, u8 height, s8 relX, u8 relY+64, s8 moveX, s8 moveY (the original cel header's values),
//     u8 w, u8 h (0, 0: a cel the C64 pack lacks, drawn as nothing), u16 offset of its data in the
//     cel area; its length is up to the next record's offset (a last record holds the area's end).
//     Wide, when a value does not fit (one costume), 18 bytes each: the 12-byte original header,
//     u8 w, u8 h, u16 offset, u16 length;
//   - the cel area: each cel's slots column by column, RLE (slot<<4|count; count 0: the next byte is
//     the count), in the order the game first draws them (order: (costume, original offset) ->
//     rank; cels never drawn follow in their original order).
//
// Unpacked it is tables + cel area. On disk: u16 tables length, u16 packed tables length, the
// tables LZ-packed, then the cel area as it is, so a cel at offset o of the cel area is at byte
// 4 + packed length + o of the chain. Returns the resource, the cels missing from the pack, and each
// cel's record index (by original offset).
func costumeForm(id int, c *costume, p *pack, order map[[2]int]int) (*resource, int, map[int]int, error) {
	// the cels, each once, in first-draw order
	var cels []int
	idx := map[int]int{}
	for _, r := range c.refs {
		if _, ok := idx[r.cel]; !ok {
			idx[r.cel] = -1
			cels = append(cels, r.cel)
		}
	}
	rank := func(cel int) int {
		if v, ok := order[[2]int{id, cel}]; ok {
			return v
		}
		return 1 << 30
	}
	sort.SliceStable(cels, func(i, j int) bool { return rank(cels[i]) < rank(cels[j]) })
	if len(cels) > 255 {
		return nil, 0, nil, fmt.Errorf("costume %d: %d cels, a cel list holds 255", id, len(cels))
	}
	hdr := map[int][]byte{}
	for _, r := range c.refs {
		hdr[r.cel] = r.header
	}
	tables := append([]byte(nil), c.structure...)
	recAt := len(tables)
	s16 := func(b []byte, i int) int { return int(int16(uint16(b[i]) | uint16(b[i+1])<<8)) }
	compact := len(tables) > 5 && tables[5]&0x04 == 0
	for _, h := range hdr {
		w, ht, rx, ry, mx, my := s16(h, 0), s16(h, 2), s16(h, 4), s16(h, 6), s16(h, 8), s16(h, 10)
		if w < 0 || w > 255 || ht < 0 || ht > 255 || rx < -128 || rx > 127 || ry < -64 || ry > 191 ||
			mx < -128 || mx > 127 || my < -128 || my > 127 {
			compact = false
		}
	}
	recSize := celRecord
	if compact {
		recSize = celRecordCompact
		tables[5] |= 0x04
	}
	var area []byte
	missing := 0
	for i, cel := range cels {
		idx[cel] = i
		h := hdr[cel]
		rec := append([]byte(nil), h...)
		if compact {
			rec = []byte{byte(s16(h, 0)), byte(s16(h, 2)), byte(s16(h, 4)), byte(s16(h, 6) + 64), byte(s16(h, 8)), byte(s16(h, 10))}
		}
		var data []byte
		if pc := p.cels[[2]int{id, cel}]; pc != nil && pc.w > 0 && pc.h > 0 {
			if pc.w > 255 || pc.h > 255 {
				return nil, 0, nil, fmt.Errorf("costume %d: cel at %d too large", id, cel)
			}
			col := make([]byte, 0, len(pc.slots))
			for x := 0; x < pc.w; x++ {
				for y := 0; y < pc.h; y++ {
					col = append(col, pc.slots[y*pc.w+x])
				}
			}
			data = rle(col)
			rec = append(rec, byte(pc.w), byte(pc.h))
		} else {
			rec = append(rec, 0, 0)
			missing++
		}
		rec = put16(rec, len(area))
		if !compact {
			rec = put16(rec, len(data))
		}
		tables = append(tables, rec...)
		area = append(area, data...)
		celSizes[[2]int{id, cel}] = len(data)
	}
	if compact {
		end := make([]byte, celRecordCompact)
		tables = append(tables, put16(end[:celRecordCompact-2], len(area))...)
	}
	for _, r := range c.refs {
		if r.pos+2 > len(c.structure) {
			return nil, 0, nil, fmt.Errorf("costume %d: frame entry at %d outside the structure", id, r.pos)
		}
		o := recAt + recSize*idx[r.cel]
		tables[r.pos], tables[r.pos+1] = byte(o), byte(o>>8)
	}
	if len(tables)+len(area) > 0xFFFF {
		return nil, 0, nil, fmt.Errorf("costume %d: %d bytes", id, len(tables)+len(area))
	}
	pt := lz.Pack(tables)
	stored := put16(put16(nil, len(tables)), len(pt))
	stored = append(append(stored, pt...), area...)
	unpacked := append(append([]byte(nil), tables...), area...)
	return &resource{resID: resID{rtCostume, id}, unpacked: unpacked, stored: stored}, missing, idx, nil
}

const celRecord, celRecordCompact = 18, 10

// celSizes: each cel's data size in the cel area (costume, original offset), for mkdisks -sizes
var celSizes = map[[2]int]int{}

// roomCelList: the cels a room's visits draw, in first-draw order: u16 count, then
// (u8 costume, u8 record index) each. The engine reads them at room entry as far as its heap holds.
func roomCelList(room int, cels [][2]int, records map[int]map[int]int) (*resource, error) {
	b := put16(nil, 0)
	n := 0
	for _, k := range cels {
		rec, ok := records[k[0]][k[1]]
		if !ok {
			continue // a cel no costume frame table names (not drawn by loom64 either)
		}
		if k[0] > 255 {
			return nil, fmt.Errorf("room %d: costume %d in a cel list", room, k[0])
		}
		b = append(b, byte(k[0]), byte(rec))
		n++
	}
	b[0], b[1] = byte(n), byte(n>>8)
	return packed(resID{rtCelList, room}, b), nil
}

func rle(s []byte) []byte {
	var out []byte
	for i := 0; i < len(s); {
		j := i
		for j < len(s) && s[j] == s[i] && j-i < 255 {
			j++
		}
		n := j - i
		if n < 16 {
			out = append(out, s[i]<<4|byte(n))
		} else {
			out = append(out, s[i]<<4, byte(n))
		}
		i = j
	}
	return out
}

// unrle: rle's inverse (for the tests)
func unrle(b []byte, n int) []byte {
	var out []byte
	for i := 0; len(out) < n && i < len(b); i++ {
		v, c := b[i]>>4, int(b[i]&15)
		if c == 0 {
			i++
			c = int(b[i])
		}
		for k := 0; k < c; k++ {
			out = append(out, v)
		}
	}
	return out
}

// roomSplit: a room's logic without its local scripts, and the local scripts as a resource of their own
// (nil if the room has none), so a local script is in memory only while it runs (LOOM64PORT.md 16.3.6).
//
// The logic: the room chunk up to its first local script (they are its last part: checked), then u16 per
// entry of the local script table, in its order: where the script is in the locals' stored form. The
// table keeps each script's offset in the room (the VM goes on counting from there).
//
// The locals: unpacked, the scripts one after another (what the chain header's CRC covers); stored, for
// each entry in the table's order u16 its length, u16 its packed length, u16 its CRC-16, then the packed
// bytes. A script runs to the next thing in the room (the next local script or the chunk's end).
func roomSplit(room int, data []byte) ([]byte, *resource, error) {
	n := len(data)
	if n < 29 {
		return nil, nil, fmt.Errorf("room %d: logic of %d bytes", room, n)
	}
	u16 := func(i int) int { return int(data[i]) | int(data[i+1])<<8 }
	nobj := int(data[20])
	lt := 29 + nobj*4 + int(data[23]) + int(data[24])
	var offs []int
	q := lt
	for ; q+3 <= n && data[q] != 0; q += 3 {
		offs = append(offs, u16(q+1))
	}
	if q >= n {
		return nil, nil, fmt.Errorf("room %d: the local script table has no end", room)
	}
	if len(offs) == 0 {
		return data, nil, nil
	}
	first := n
	for _, o := range offs {
		if o < first {
			first = o
		}
	}
	// everything else the chunk holds must lie before the first local script
	others := []int{u16(0x15), u16(0x19), u16(0x1B)}
	for i := 0; i < nobj; i++ {
		others = append(others, u16(29+2*nobj+2*i)-2)
	}
	for _, o := range others {
		if o >= first && o < n {
			return nil, nil, fmt.Errorf("room %d: offset %d lies among the local scripts (from %d)", room, o, first)
		}
	}
	if first <= q {
		return nil, nil, fmt.Errorf("room %d: a local script at %d, inside the tables", room, first)
	}
	starts := append([]int(nil), offs...)
	sort.Ints(starts)
	core := append([]byte(nil), data[:first]...)
	var unpacked, stored []byte
	for _, o := range offs {
		end := n
		for _, st := range starts {
			if st > o {
				end = st
				break
			}
		}
		if len(stored) > 0xFFFF {
			return nil, nil, fmt.Errorf("room %d: local scripts too big", room)
		}
		core = put16(core, len(stored))
		b := data[o:end]
		pk := lz.Pack(b)
		unpacked = append(unpacked, b...)
		stored = put16(stored, len(b))
		stored = put16(stored, len(pk))
		stored = put16(stored, int(crc16(b)))
		stored = append(stored, pk...)
	}
	return core, &resource{resID: resID{rtRoomLocals, room}, unpacked: unpacked, stored: stored}, nil
}
