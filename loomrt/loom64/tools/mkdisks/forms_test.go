package main

import (
	"bytes"
	"math/rand"
	"testing"

	"loom64/tools/d64"
	"loom64/tools/lz"
)

func TestRLE(t *testing.T) {
	r := rand.New(rand.NewSource(2))
	for k := 0; k < 100; k++ {
		s := make([]byte, r.Intn(2000)+1)
		for i := range s {
			if i > 0 && r.Intn(10) > 0 {
				s[i] = s[i-1]
			} else {
				s[i] = byte(r.Intn(16))
			}
		}
		if got := unrle(rle(s), len(s)); !bytes.Equal(got, s) {
			t.Fatalf("case %d: round trip differs", k)
		}
	}
}

// the background container unpacks, block by block, to the cells and z-plane column by column
func TestRoomBG(t *testing.T) {
	r := rand.New(rand.NewSource(3))
	c := &cells{wc: 13, hc: 3, bg: 6}
	c.data = make([]byte, c.wc*c.hc*cellBytes)
	for i := range c.data {
		c.data[i] = byte(r.Intn(4))
	}
	m := &mask{strips: 13, h: 24, data: make([]byte, 13*24)}
	for i := range m.data {
		m.data[i] = byte(r.Intn(3))
	}
	res, err := roomBG(5, c, m)
	if err != nil {
		t.Fatal(err)
	}
	s := res.stored
	if s[0] != 13 || s[1] != 3 || s[2] != 6 || int(s[3]) != bgColsPerBlock || s[4] != 4 {
		t.Fatalf("header % x", s[:5])
	}
	var all []byte
	for b := 0; b < int(s[4]); b++ {
		from, to := int(le.Uint16(s[5+2*b:])), int(le.Uint16(s[7+2*b:]))
		cols := min(bgColsPerBlock, c.wc-b*bgColsPerBlock)
		u, err := lz.Unpack(s[from:to], cols*c.hc*18)
		if err != nil {
			t.Fatal(err)
		}
		all = append(all, u...)
	}
	if !bytes.Equal(all, res.unpacked) {
		t.Fatal("blocks differ from the unpacked form")
	}
	// column 5: bitmap of cell (5,1), then screen and colour bytes, then the z-plane
	col := all[5*c.hc*18:]
	if !bytes.Equal(col[8:16], c.data[(1*13+5)*10:][:8]) || col[24+2] != c.data[(2*13+5)*10+8] ||
		col[27+1] != c.data[(1*13+5)*10+9] || col[30+7] != m.data[7*13+5] {
		t.Fatal("column layout")
	}
}

// frame-table entries point at cel records; the cel data follows the packed tables unpacked, in
// first-draw order
func TestCostumeForm(t *testing.T) {
	st := make([]byte, 40)
	hdr := []byte{6, 0, 2, 0, 1, 0, 2, 0, 3, 0, 4, 0}
	c := &costume{structure: st, refs: []celRef{{10, 500, hdr}, {20, 500, hdr}, {30, 900, hdr}, {32, 700, hdr}}}
	p := &pack{cels: map[[2]int]*cel{{7, 500}: {3, 2, []byte{1, 2, 3, 4, 5, 6}}, {7, 700}: {1, 1, []byte{9}}}}
	order := map[[2]int]int{{7, 700}: 0, {7, 500}: 1} // 700 is drawn first; 900 never
	r, missing, rec, err := costumeForm(7, c, p, order)
	if err != nil {
		t.Fatal(err)
	}
	if missing != 1 || rec[700] != 0 || rec[500] != 1 || rec[900] != 2 {
		t.Fatalf("missing %d, records %v", missing, rec)
	}
	b := r.unpacked
	if b[5]&0x04 == 0 {
		t.Fatal("not compact")
	}
	tl := 40 + 4*celRecordCompact
	at := func(pos int) []byte { return b[int(le.Uint16(b[pos:])):][:2*celRecordCompact] }
	if int(le.Uint16(b[10:])) != 40+celRecordCompact || int(le.Uint16(b[20:])) != 40+celRecordCompact || int(le.Uint16(b[32:])) != 40 {
		t.Fatalf("entries % x", b[:40])
	}
	r500 := at(10)
	if !bytes.Equal(r500[:6], []byte{6, 2, 1, 2 + 64, 3, 4}) || r500[6] != 3 || r500[7] != 2 {
		t.Fatal("cel record")
	}
	off := int(le.Uint16(r500[8:]))
	n := int(le.Uint16(r500[celRecordCompact+8:])) - off
	if off != int(le.Uint16(at(32)[celRecordCompact+8:])) { // after cel 700's data
		t.Fatalf("cel 500 at %d", off)
	}
	if got := unrle(b[tl+off:tl+off+n], 6); !bytes.Equal(got, []byte{1, 4, 2, 5, 3, 6}) {
		t.Fatalf("cel slots %v", got)
	}
	if r900 := at(30); r900[12] != 0 || r900[13] != 0 || le.Uint16(r900[16:]) != 0 {
		t.Fatal("a missing cel must be 0x0, no data")
	}
	// stored: u16 tables, u16 packed, the packed tables, the cel area as it is
	s := r.stored
	if int(le.Uint16(s)) != tl {
		t.Fatal("tables length")
	}
	pl := int(le.Uint16(s[2:]))
	tables, err := lz.Unpack(s[4:4+pl], tl)
	if err != nil || !bytes.Equal(tables, b[:tl]) || !bytes.Equal(s[4+pl:], b[tl:]) {
		t.Fatal("stored form")
	}
	cl, err := roomCelList(3, [][2]int{{7, 500}, {7, 700}, {7, 123}}, map[int]map[int]int{7: rec})
	if err != nil || !bytes.Equal(cl.unpacked, []byte{2, 0, 7, 1, 7, 0}) {
		t.Fatalf("cel list % x", cl.unpacked)
	}
}

// the index lists each chain where it is, and the chain holds the stored bytes
func TestIndex(t *testing.T) {
	res := map[resID]*resource{}
	for i := 0; i < 30; i++ {
		b := bytes.Repeat([]byte{byte(i)}, 100+i*97)
		res[resID{rtScript, i}] = packed(resID{rtScript, i}, b)
	}
	l := &layout{res: res}
	d := l.newDisk(600)
	for _, id := range sortedIDs(keys(res)) {
		d.add(res[id])
	}
	where := map[resID]uint16{}
	for id := range res {
		where[id] = 1
	}
	// one resource on disk 2 only: its entry names the disk
	res[resID{rtSound, 7}] = packed(resID{rtSound, 7}, []byte("elsewhere"))
	where[resID{rtSound, 7}] = 2
	img := d64.New("TEST", "L1")
	img.Reserve(d64.Pos{T: 17, S: 0})
	if err := writeDisk(img, d, l, where, 24); err != nil {
		t.Fatal(err)
	}
	raw := img.Bytes()
	chain := func(tr, s int) []byte {
		var out []byte
		for {
			o := sectorOffset(tr, s)
			if raw[o] == 0 {
				return append(out, raw[o+2:o+int(raw[o+1])+1]...)
			}
			out = append(out, raw[o+2:o+256]...)
			tr, s = int(raw[o]), int(raw[o+1])
		}
	}
	idx := chain(17, 0)
	if string(idx[:4]) != "L64I" || idx[4] != 3 || idx[5] != 1 || idx[6] != 1 {
		t.Fatalf("header % x", idx[:8])
	}
	// the entries, with their type and id
	var ents [][4]int
	at := 8 + 3*int(idx[7])
	for k := 0; k < int(idx[7]); k++ {
		ty, first, n := int(idx[8+3*k]), int(idx[9+3*k]), int(idx[10+3*k])
		for i := 0; i < n; i++ {
			e := idx[at:]
			at += 2
			if e[0] == 0 && e[1] == 0 {
				if _, ok := res[resID{ty, first + i}]; ok {
					t.Fatalf("%d/%d: missing", ty, first+i)
				}
				continue
			}
			ents = append(ents, [4]int{ty, first + i, int(e[0]), int(e[1])})
		}
	}
	if len(ents) != 31 || len(idx) != at {
		t.Fatalf("%d entries, %d bytes", len(ents), len(idx))
	}
	for i, e := range ents {
		id := resID{e[0], e[1]}
		r := res[id]
		if id == (resID{rtSound, 7}) {
			if e[2] != 0 || e[3] != 2 {
				t.Fatalf("entry %d: %v, not on disk 2", i, e)
			}
			continue
		}
		got := chain(e[2], e[3])
		if !bytes.Equal(got[chainHeader:], r.stored) || int(le.Uint16(got)) != len(r.stored) ||
			int(le.Uint16(got[2:])) != len(r.unpacked) || le.Uint16(got[4:]) != crc16(r.unpacked) {
			t.Fatalf("entry %d", i)
		}
	}
	if crc16([]byte("123456789")) != 0x29B1 {
		t.Fatal("crc16: not CCITT-FALSE")
	}
}

// sectorOffset: where a track/sector lies in a D64
func sectorOffset(t, s int) int {
	o := 0
	for k := 1; k < t; k++ {
		o += d64.SectorsIn(k)
	}
	return (o + s) * 256
}

func TestRoomSplit(t *testing.T) {
	// a room with no objects: header (29 bytes), the local table (2 entries, 0), then two scripts
	d := make([]byte, 29)
	lt := 29
	s1, s2 := []byte{1, 2, 3, 4, 5}, []byte{9, 8, 7}
	at1 := lt + 7
	at2 := at1 + len(s1)
	d = append(d, 201, byte(at2), byte(at2>>8), 200, byte(at1), byte(at1>>8), 0)
	d = append(append(d, s1...), s2...)
	core, loc, err := roomSplit(5, d)
	if err != nil {
		t.Fatal(err)
	}
	if len(core) != at1+4 || !bytes.Equal(core[:at1], d[:at1]) {
		t.Fatalf("core %v", core)
	}
	o201, o200 := int(core[at1])|int(core[at1+1])<<8, int(core[at1+2])|int(core[at1+3])<<8
	if !bytes.Equal(loc.unpacked, append(append([]byte(nil), s2...), s1...)) {
		t.Fatalf("unpacked %v", loc.unpacked)
	}
	for _, c := range []struct {
		off  int
		want []byte
	}{{o201, s2}, {o200, s1}} {
		b := loc.stored[c.off:]
		ul, sl := int(b[0])|int(b[1])<<8, int(b[2])|int(b[3])<<8
		if ul != len(c.want) || uint16(int(b[4])|int(b[5])<<8) != crc16(c.want) {
			t.Fatalf("header at %d: %v", c.off, b[:6])
		}
		got, err := lz.Unpack(b[6:6+sl], ul)
		if err != nil || !bytes.Equal(got, c.want) {
			t.Fatalf("script at %d: %v %v", c.off, got, err)
		}
	}
	// no locals: unchanged
	e := append(make([]byte, 29), 0, 1)
	if c, l, err := roomSplit(6, e); err != nil || l != nil || !bytes.Equal(c, e) {
		t.Fatalf("no locals: %v %v %v", c, l, err)
	}
}

func TestBlocked(t *testing.T) {
	b := make([]byte, 2*objBlock+300)
	for i := range b {
		b[i] = byte(i * 7 / 5)
	}
	r, err := blocked(resID{rtRoomObj, 1}, b)
	if err != nil {
		t.Fatal(err)
	}
	st := r.stored
	nb := int(st[0])
	if nb != 3 {
		t.Fatalf("%d blocks", nb)
	}
	var got []byte
	for i := 0; i < nb; i++ {
		a, e := int(st[1+2*i])|int(st[2+2*i])<<8, int(st[3+2*i])|int(st[4+2*i])<<8
		n := objBlock
		if i == nb-1 {
			n = len(b) - i*objBlock
		}
		u, err := lz.Unpack(st[a:e], n)
		if err != nil {
			t.Fatal(err)
		}
		got = append(got, u...)
	}
	if !bytes.Equal(got, b) || int(st[1+2*nb])|int(st[2+2*nb])<<8 != len(st) {
		t.Fatal("blocks do not unpack to the bytes")
	}
}
