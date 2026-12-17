// mkspike builds loom64's phase 0 test disk: frames of the game as loomrt's C64 mode composed
// them (loomrun --vic dumps: cells, sprites and the raster interrupt's program, background
// splits and multiplexed sprites), turned into what the C64 viewer (src/spike) loads, as sector
// chains listed in an index at 17/0, plus the viewer PRG and the SID driver with test sounds.
//
//	mkspike -sid TEST.sid -driver OUT.bin                  the driver image for the viewer's build
//	mkspike -sid TEST.sid -tune N -prg VIEWER.prg -d64 OUT.d64 FRAME.vic...
//
// GPLv2+.
package main

import (
	"encoding/binary"
	"flag"
	"fmt"
	"os"

	"loom64/tools/d64"
)

const (
	frameEnd  = 252 // the end-of-frame entries (src/c64.c FRAME_END)
	firstBlk  = 16  // sprite block of $C400 in VIC bank 3
	maxBlocks = 48
)

// frame is a loomrun --vic dump (LOOMVIC2, src/c64.h): the VIC-II state and the raster
// interrupt's program, as loomrt's C64 mode decided them
type frame struct {
	bg0, mc1, mc2 byte
	cells         []byte // 1000 x (8 bitmap bytes, screen, colour)
	sprites       [][]byte
	entries       [][8]byte // line, kind, hw, x lo, x hi | mc << 1, y, colour, sprite
}

func readVic(path string) (*frame, error) {
	b, err := os.ReadFile(path)
	if err != nil {
		return nil, err
	}
	if len(b) < 16+10000 || string(b[:8]) != "LOOMVIC2" {
		return nil, fmt.Errorf("%s: not a loomrun --vic dump (version 2)", path)
	}
	f := &frame{bg0: b[8], mc1: b[9], mc2: b[10], cells: b[16 : 16+10000]}
	ns, ne := int(b[11]), int(b[12])
	p := 16 + 10000
	if len(b) != p+ns*64+ne*8 {
		return nil, fmt.Errorf("%s: %d bytes, want %d", path, len(b), p+ns*64+ne*8)
	}
	for k := 0; k < ns; k++ {
		f.sprites = append(f.sprites, b[p:p+64])
		p += 64
	}
	for k := 0; k < ne; k++ {
		f.entries = append(f.entries, [8]byte(b[p:p+8]))
		p += 8
	}
	return f, nil
}

// buildFrame turns the dump into what the viewer loads: the display data (header, the program as
// columns, sprite data), screen, colour and bitmap
func buildFrame(f *frame) (display, screen, colour, bitmap []byte, report string, err error) {
	if len(f.sprites) > maxBlocks {
		return nil, nil, nil, nil, "", fmt.Errorf("%d sprites, the viewer holds %d", len(f.sprites), maxBlocks)
	}
	es := f.entries
	if len(es) > 255 || len(es) == 0 || es[len(es)-1][1] != 3 {
		return nil, nil, nil, nil, "", fmt.Errorf("bad display program (%d entries)", len(es))
	}
	// $d010 and $d01c as whole values: the last writes of a frame (the first uses, at its end)
	// are what the next frame starts with
	var msb, mc [8]byte
	d015 := byte(0)
	for _, e := range es {
		if e[1] == 0 {
			msb[e[2]], mc[e[2]] = e[4]&1, e[4]>>1&1
			d015 |= 1 << e[2]
		}
	}
	cols := make([][]byte, 9)
	for _, e := range es {
		var d010, d01c byte
		if e[1] == 0 {
			msb[e[2]], mc[e[2]] = e[4]&1, e[4]>>1&1
		}
		for h := 0; h < 8; h++ {
			d010 |= msb[h] << h
			d01c |= mc[h] << h
		}
		row := []byte{e[0], e[1], e[2], e[3], d010, d01c, e[5], e[6], byte(firstBlk + int(e[7]))}
		for c := range cols {
			cols[c] = append(cols[c], row[c])
		}
	}
	tab := []byte{d015, f.mc1, f.mc2, f.bg0, byte(len(es))}
	for _, c := range cols {
		tab = append(tab, c...)
	}
	var sprData []byte
	for _, s := range f.sprites {
		sprData = append(sprData, s...)
	}
	display = binary.LittleEndian.AppendUint16(nil, uint16(len(tab)))
	display = binary.LittleEndian.AppendUint16(display, uint16(len(sprData)))
	display = append(append(display, tab...), sprData...)
	bitmap = make([]byte, 8000)
	for i := 0; i < 1000; i++ {
		c := f.cells[i*10:]
		copy(bitmap[i*8:], c[:8])
		screen = append(screen, c[8])
		colour = append(colour, c[9])
	}
	report = fmt.Sprintf("%d sprites, %d display entries", len(f.sprites), len(es))
	return
}

func readSid(path string) ([]byte, map[int]int, error) {
	b, err := os.ReadFile(path)
	if err != nil {
		return nil, nil, err
	}
	if len(b) < 0x7E || string(b[:4]) != "PSID" {
		return nil, nil, fmt.Errorf("%s: not a PSID file", path)
	}
	img := b[0x7C+2:]
	if b[0x7C] != 0 || b[0x7D] != 0x10 {
		return nil, nil, fmt.Errorf("%s: not loaded at $1000", path)
	}
	tunes := map[int]int{} // sound -> subtune - 1
	for i := 0; i < 128; i++ {
		if s := int(img[0x13D7-0x1000+i]); s != 0 {
			tunes[s] = i
		}
	}
	return img, tunes, nil
}

func main() {
	sidPath := flag.String("sid", "", "the test .sid (sidconv -only ...): driver and sounds at $1000")
	driverOut := flag.String("driver", "", "write the driver image for the viewer's build")
	tune := flag.Int("tune", 0, "sound number the viewer plays")
	prg := flag.String("prg", "", "the viewer PRG")
	out := flag.String("d64", "", "the disk image to write")
	flag.Parse()
	fail := func(err error) {
		fmt.Fprintln(os.Stderr, "mkspike:", err)
		os.Exit(1)
	}
	img, tunes, err := readSid(*sidPath)
	if err != nil {
		fail(err)
	}
	if *driverOut != "" {
		if len(img) > 0x1C00 {
			fail(fmt.Errorf("driver image %d bytes, the viewer leaves $1C00", len(img)))
		}
		if err := os.WriteFile(*driverOut, img, 0o644); err != nil {
			fail(err)
		}
		return
	}
	sub, ok := tunes[*tune]
	if !ok {
		fail(fmt.Errorf("sound %d is not in %s", *tune, *sidPath))
	}
	p, err := os.ReadFile(*prg)
	if err != nil {
		fail(err)
	}
	disk := d64.New("loom64 spike", "l0")
	disk.Reserve(d64.Pos{T: 17, S: 0})
	if _, err := disk.AddPRG("loom64 spike", p); err != nil {
		fail(err)
	}
	var index []byte
	for _, path := range flag.Args() {
		f, err := readVic(path)
		if err != nil {
			fail(err)
		}
		display, screen, colour, bitmap, rep, err := buildFrame(f)
		if err != nil {
			fail(fmt.Errorf("%s: %v", path, err))
		}
		fmt.Printf("%s: %s\n", path, rep)
		for i, r := range []struct {
			data []byte
			addr int
		}{{display, 0x8000}, {screen, 0xC000}, {colour, 0x8800}, {bitmap, 0xE000}} {
			if i == 0 && len(r.data) > 0x800 {
				fail(fmt.Errorf("%s: display data %d bytes", path, len(r.data)))
			}
			pos, _, err := disk.Chain(r.data, d64.Pos{})
			if err != nil {
				fail(err)
			}
			index = append(index, byte(pos.T), byte(pos.S), byte(len(r.data)), byte(len(r.data)>>8), byte(r.addr), byte(r.addr>>8))
		}
	}
	idx := make([]byte, 254)
	idx[0] = byte(len(index) / 6)
	if len(index)+1 > 253 {
		fail(fmt.Errorf("too many frames"))
	}
	copy(idx[1:], index)
	idx[253] = byte(sub)
	if _, _, err := disk.Chain(idx, d64.Pos{T: 17, S: 0}); err != nil {
		fail(err)
	}
	if err := disk.Write(*out); err != nil {
		fail(err)
	}
	fmt.Printf("%s: %d frames, %d blocks free\n", *out, len(flag.Args()), disk.Free())
}
