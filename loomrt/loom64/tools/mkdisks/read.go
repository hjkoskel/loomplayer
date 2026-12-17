package main

import (
	"bufio"
	"encoding/binary"
	"fmt"
	"os"
	"strconv"
	"strings"
)

var le = binary.LittleEndian

type section struct {
	tag  string
	data []byte
}

// sections reads the framing shared by loomrt's source files and packs:
// magic[8] | u32 version | { tag[4] | u32 length | data } ... | "END\0"
func sections(path, magic string) ([]section, error) {
	b, err := os.ReadFile(path)
	if err != nil {
		return nil, err
	}
	if len(b) < 12 || string(b[:len(magic)]) != magic {
		return nil, fmt.Errorf("%s: not a %s file", path, magic)
	}
	var out []section
	for p := 12; ; {
		if p+4 > len(b) {
			return nil, fmt.Errorf("%s: no END", path)
		}
		tag := string(b[p : p+4])
		if tag == "END\x00" {
			return out, nil
		}
		if p+8 > len(b) {
			return nil, fmt.Errorf("%s: truncated at %d", path, p)
		}
		n := int(le.Uint32(b[p+4:]))
		if p+8+n > len(b) {
			return nil, fmt.Errorf("%s: section %q runs past the end", path, tag)
		}
		out = append(out, section{tag, b[p+8 : p+8+n]})
		p += 8 + n
	}
}

// ---- the game's logic and z-planes (loomrt tools/l64export.c) ----

type roomLogic struct {
	w, h int
	data []byte
}

type mask struct {
	strips, h int
	data      []byte // h rows of strips bytes
}

type objMask struct {
	x0, y0, w, h int // strips, lines
	data         []byte
}

type celRef struct {
	pos, cel int
	header   []byte // 12 bytes
}

type costume struct {
	structure []byte
	refs      []celRef
}

type logic struct {
	objects  []byte // 4 bytes per global object
	rooms    map[int]*roomLogic
	masks    map[int]*mask
	objMasks map[[2]int]*objMask // room, objNr
	hashes   map[[2]int]uint32   // room, objNr -> verb image hash
	scripts  map[int][]byte
	costumes map[int]*costume
	charW    []byte // the game charset: u8 characters n, u8 height, n widths (l64export CHRW)
	charRows []byte // its glyphs, 8 bytes each
}

func readLogic(path string) (*logic, error) {
	ss, err := sections(path, "LOOM64S")
	if err != nil {
		return nil, err
	}
	g := &logic{rooms: map[int]*roomLogic{}, masks: map[int]*mask{}, objMasks: map[[2]int]*objMask{},
		hashes: map[[2]int]uint32{}, scripts: map[int][]byte{}, costumes: map[int]*costume{}}
	for _, s := range ss {
		d := s.data
		u16 := func(o int) int { return int(le.Uint16(d[o:])) }
		switch s.tag {
		case "INDX":
			g.objects = d[2 : 2+4*u16(0)]
		case "RLOG":
			g.rooms[u16(0)] = &roomLogic{u16(2), u16(4), d[6:]}
		case "MASK":
			g.masks[u16(0)] = &mask{u16(2), u16(4), d[6:]}
		case "OMSK":
			g.objMasks[[2]int{u16(0), u16(2)}] = &objMask{u16(4), u16(6), u16(8), u16(10), d[12:]}
		case "VHSH":
			for o := 2; o+6 <= len(d); o += 6 {
				g.hashes[[2]int{u16(0), u16(o)}] = le.Uint32(d[o+2:])
			}
		case "SCRP":
			g.scripts[u16(0)] = d[2:]
		case "CHRW":
			if len(d) < 2 || len(d) < 2+9*int(d[0]) {
				return nil, fmt.Errorf("CHRW: short")
			}
			g.charW, g.charRows = d[:2+int(d[0])], d[2+int(d[0]):2+9*int(d[0])]
		case "COST":
			L, n := u16(2), u16(4)
			c := &costume{}
			o := 6
			for i := 0; i < n; i++ {
				c.refs = append(c.refs, celRef{u16(o), u16(o + 2), d[o+4 : o+16]})
				o += 16
			}
			c.structure = d[o : o+L]
			g.costumes[u16(0)] = c
		}
	}
	return g, nil
}

// ---- the converted graphics (loomrt C64 pack, src/c64pack.h) ----

const cellBytes = 10

type cells struct {
	xc, yc, wc, hc int
	bg             int
	data           []byte // row-major cells of 10 bytes: 8 bitmap, screen, colour
}

type cel struct {
	w, h  int
	slots []byte
}

type pack struct {
	pal, ega []byte
	font     []byte
	rooms    map[int]*cells
	objs     map[[2]int]*cells
	vimgs    map[uint32]*cells
	cels     map[[2]int]*cel // costume, original offset
}

func readPack(path string) (*pack, error) {
	ss, err := sections(path, "LOOMC64P")
	if err != nil {
		return nil, err
	}
	p := &pack{rooms: map[int]*cells{}, objs: map[[2]int]*cells{}, vimgs: map[uint32]*cells{}, cels: map[[2]int]*cel{}}
	for _, s := range ss {
		d := s.data
		u16 := func(o int) int { return int(le.Uint16(d[o:])) }
		switch s.tag {
		case "PAL ":
			p.pal = d
		case "EGA ":
			p.ega = d
		case "FONT":
			p.font = d
		case "ROOM":
			p.rooms[u16(0)] = &cells{wc: u16(2), hc: u16(4), bg: int(d[6]), data: d[7:]}
		case "OBJ ":
			p.objs[[2]int{u16(0), u16(2)}] = &cells{xc: u16(4), yc: u16(6), wc: u16(8), hc: u16(10), data: d[12:]}
		case "VIMG":
			p.vimgs[le.Uint32(d)] = &cells{wc: u16(4), hc: u16(6), data: d[8:]}
		case "CEL ":
			p.cels[[2]int{u16(0), int(le.Uint32(d[2:]))}] = &cel{u16(6), u16(8), d[10:]}
		}
	}
	return p, nil
}

// ---- sounds (loomrt sidconv -l64) ----

type sounds struct {
	driver []byte
	blobs  map[int][]byte
}

func readSounds(path string) (*sounds, error) {
	b, err := os.ReadFile(path)
	if err != nil {
		return nil, err
	}
	if len(b) < 11 || string(b[:8]) != "LOOMSND1" {
		return nil, fmt.Errorf("%s: not a LOOMSND1 file", path)
	}
	n := int(le.Uint16(b[8:]))
	s := &sounds{driver: b[10 : 10+n], blobs: map[int][]byte{}}
	p := 10 + n
	count := int(b[p])
	p++
	for i := 0; i < count; i++ {
		id, l := int(b[p]), int(le.Uint16(b[p+1:]))
		s.blobs[id] = b[p+3 : p+3+l]
		p += 3 + l
	}
	return s, nil
}

// ---- which room uses what (loomrun --resuse) ----

type visit struct {
	room  int
	uses  map[[2]int]bool // (type, id) used during this visit
	verbs map[int]bool    // objects whose image became a verb image during it
}

type usage struct {
	visits []*visit                // in playing order
	uses   map[int]map[[2]int]bool // room -> (type, id), all visits
	verbs  map[int]map[int]bool    // room -> objects whose image became a verb image
	cels   map[int][][2]int        // room -> (costume, original cel offset), in first-draw order
	celAt  map[int]map[[2]int]bool
	order  [][2]int // every cel, in first-draw order over the whole game
}

const (
	tRoom = iota
	tCostume
	tScript
	tSound
)

func readUsage(path string) (*usage, error) {
	f, err := os.Open(path)
	if err != nil {
		return nil, err
	}
	defer f.Close()
	u := &usage{uses: map[int]map[[2]int]bool{}, verbs: map[int]map[int]bool{}, cels: map[int][][2]int{},
		celAt: map[int]map[[2]int]bool{}}
	seenCel := map[[2]int]bool{}
	types := map[string]int{"room": tRoom, "costume": tCostume, "script": tScript, "sound": tSound}
	sc := bufio.NewScanner(f)
	for sc.Scan() {
		w := strings.Fields(sc.Text())
		if len(w) == 0 {
			continue
		}
		num := func(i int) int { n, _ := strconv.Atoi(w[i]); return n }
		switch w[0] {
		case "R":
			u.visits = append(u.visits, &visit{room: num(1), uses: map[[2]int]bool{}, verbs: map[int]bool{}})
		case "U":
			r := num(1)
			if u.uses[r] == nil {
				u.uses[r] = map[[2]int]bool{}
			}
			k := [2]int{types[w[2]], num(3)}
			u.uses[r][k] = true
			if len(u.visits) == 0 || u.visits[len(u.visits)-1].room != r {
				return nil, fmt.Errorf("%s: %q outside a visit of room %d", path, sc.Text(), r)
			}
			u.visits[len(u.visits)-1].uses[k] = true
		case "C":
			r, k := num(1), [2]int{num(2), num(3)}
			if u.celAt[r] == nil {
				u.celAt[r] = map[[2]int]bool{}
			}
			if !u.celAt[r][k] {
				u.celAt[r][k] = true
				u.cels[r] = append(u.cels[r], k)
			}
			if !seenCel[k] {
				seenCel[k] = true
				u.order = append(u.order, k)
			}
		case "V":
			r := num(1)
			if r != num(2) {
				return nil, fmt.Errorf("%s: a verb image from another room (%s): not supported", path, sc.Text())
			}
			if u.verbs[r] == nil {
				u.verbs[r] = map[int]bool{}
			}
			u.verbs[r][num(3)] = true
			if len(u.visits) > 0 && u.visits[len(u.visits)-1].room == r {
				u.visits[len(u.visits)-1].verbs[num(3)] = true
			}
		}
	}
	return u, sc.Err()
}
