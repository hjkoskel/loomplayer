// c64conv converts the source file written by c64export (game graphics in EGA colours, 320-wide pixels)
// into a C64 pack for loomrt's C64 mode: multicolour bitmap cells (4x8 pixels, background + 3 colours)
// for rooms, objects and verb images, a narrow font, and half-width costume cels. Formats:
// src/c64pack.h. Rooms, objects and verb images are converted by mc64convert.
//
//	c64conv [-palette NAME] [-dither NAME] [-preview DIR] [-font FILE] IN.c64src OUT.c64pak
//
// The pack is derived from your game data: keep it local. GPLv2+.
package main

import (
	"bufio"
	"bytes"
	"encoding/binary"
	"errors"
	"flag"
	"fmt"
	"image"
	"image/color"
	"image/png"
	"io"
	"os"
	"path/filepath"
	"runtime"
	"sort"
	"strings"
	"sync"

	"mc64convert"
)

const (
	sourceMagic   = "LOOMC64S"
	packMagic     = "LOOMC64P"
	formatVersion = 1
)

var ega = [16][3]uint8{
	{0x00, 0x00, 0x00}, {0x00, 0x00, 0xAA}, {0x00, 0xAA, 0x00}, {0x00, 0xAA, 0xAA},
	{0xAA, 0x00, 0x00}, {0xAA, 0x00, 0xAA}, {0xAA, 0x55, 0x00}, {0xAA, 0xAA, 0xAA},
	{0x55, 0x55, 0x55}, {0x55, 0x55, 0xFF}, {0x55, 0xFF, 0x55}, {0x55, 0xFF, 0xFF},
	{0xFF, 0x55, 0x55}, {0xFF, 0x55, 0xFF}, {0xFF, 0xFF, 0x55}, {0xFF, 0xFF, 0xFF},
}

type section struct {
	tag  string
	data []byte
}

type room struct {
	id, w, h int
	pix      []byte
	bg       int
	cells    []byte
}

type object struct {
	room, nr       int
	x, y, w, h     int
	cx, cy, cw, ch int
	pix            []byte
	cells          []byte
}

type verbImage struct {
	hash  uint32
	w, h  int
	pix   []byte
	cells []byte
}

type cel struct {
	cost   int
	off    uint32
	w, h   int
	pix    []byte
	w2     int
	narrow []byte
}

type font struct {
	n, height int
	widths    []byte
	rows      []byte // 8 per glyph
}

func readSource(path string) ([]section, error) {
	data, err := os.ReadFile(path)
	if err != nil {
		return nil, err
	}
	if len(data) < 12 || string(data[:8]) != sourceMagic {
		return nil, errors.New("not a c64export source file")
	}
	if v := binary.LittleEndian.Uint32(data[8:]); v != formatVersion {
		return nil, fmt.Errorf("source format version %d, expected %d", v, formatVersion)
	}
	var secs []section
	for p := 12; ; {
		if p+4 > len(data) {
			return nil, errors.New("truncated source file")
		}
		tag := string(data[p : p+4])
		if tag == "END\x00" {
			break
		}
		if p+8 > len(data) {
			return nil, errors.New("truncated section")
		}
		n := int(binary.LittleEndian.Uint32(data[p+4:]))
		if p+8+n > len(data) {
			return nil, fmt.Errorf("section %q overruns the file", tag)
		}
		secs = append(secs, section{tag, data[p+8 : p+8+n]})
		p += 8 + n
	}
	return secs, nil
}

func u16(b []byte, i int) int { return int(binary.LittleEndian.Uint16(b[i:])) }

// halve turns 320-wide EGA pixels into a 160-wide RGBA raster: each multicolour pixel is the average of
// the two game pixels it covers (EGA dither patterns become the mixed colour, which the converter matches)
func halve(pix []byte, w, h int) mc64convert.Raster {
	r := mc64convert.Raster{Width: w / 2, Height: h, RGBA: make([]uint8, w/2*h*4)}
	for y := 0; y < h; y++ {
		for x := 0; x < w/2; x++ {
			a, b := ega[pix[y*w+2*x]&15], ega[pix[y*w+2*x+1]&15]
			o := (y*(w/2) + x) * 4
			for k := 0; k < 3; k++ {
				r.RGBA[o+k] = uint8((int(a[k]) + int(b[k]) + 1) / 2)
			}
			r.RGBA[o+3] = 255
		}
	}
	return r
}

// cells packs a converted bitmap (or a rectangle of it, in cells) in the pack's cell format
func cells(bm *mc64convert.MCBitmap, x0, y0, wc, hc int) []byte {
	out := make([]byte, 0, wc*hc*10)
	for cy := y0; cy < y0+hc; cy++ {
		for cx := x0; cx < x0+wc; cx++ {
			i := cy*bm.TileCols + cx
			out = append(out, bm.Bitmap[i*8:i*8+8]...)
			out = append(out, bm.ScreenRAM[i], bm.ColorRAM[i]&15)
		}
	}
	return out
}

// narrowCel halves a costume cel: a pair of slots becomes one; transparent loses to a colour (thin
// outlines survive), and of two colours the rarer one in the cel wins (eyes and other details survive)
func narrowCel(c *cel) {
	var count [16]int
	for _, v := range c.pix {
		count[v&15]++
	}
	c.w2 = (c.w + 1) / 2
	c.narrow = make([]byte, c.w2*c.h)
	for y := 0; y < c.h; y++ {
		for x := 0; x < c.w2; x++ {
			a := c.pix[y*c.w+2*x] & 15
			b := byte(0)
			if 2*x+1 < c.w {
				b = c.pix[y*c.w+2*x+1] & 15
			}
			v := a
			switch {
			case a == 0:
				v = b
			case b == 0 || a == b:
				v = a
			case count[b] < count[a]:
				v = b
			}
			c.narrow[y*c.w2+x] = v
		}
	}
}

// narrowFont: a glyph w pixels wide becomes (w+1)/2 multicolour pixels (the text layout stays as it is).
// Candidates: every even column, every odd column (Loom's font is bold, strokes 2 pixels wide, so
// keeping every other column keeps the gaps), or each pair merged. The one that, drawn at double width
// as the C64 shows it, differs least from the original glyph wins. -font replaces glyphs by hand.
func narrowFont(f *font) (widths []byte, rows []byte) {
	widths = make([]byte, f.n)
	rows = make([]byte, f.n*8)
	for c := 0; c < f.n; c++ {
		w := int(f.widths[c])
		nw := (w + 1) / 2
		widths[c] = byte(nw)
		best, bestErr := [8]byte{}, 1<<30
		for mode := 0; mode < 3; mode++ {
			var g [8]byte
			diff := 0
			for y := 0; y < 8; y++ {
				src := f.rows[c*8+y]
				bit := func(x int) bool { return x >= 0 && x < w && x < 8 && src&(0x80>>x) != 0 }
				for x := 0; x < nw && x < 8; x++ {
					var on bool
					switch mode {
					case 0:
						on = bit(2 * x)
					case 1:
						on = bit(2*x + 1)
					default:
						on = bit(2*x) || bit(2*x+1)
					}
					if on {
						g[y] |= 0x80 >> x
					}
					for k := 0; k < 2; k++ { // shown as two game pixels
						if bit(2*x+k) != on && 2*x+k < w {
							diff++
						}
					}
				}
			}
			if diff < bestErr {
				best, bestErr = g, diff
			}
		}
		copy(rows[c*8:], best[:])
	}
	return
}

// font text format: "char N width W" then 8 lines of '#'/'.'; written by -font-out, read by -font
func writeFontText(path string, widths, rows []byte) error {
	var sb strings.Builder
	sb.WriteString("# loomrt C64 font: per glyph 'char N width W' and 8 rows ('#' = set), multicolour pixels\n")
	for c := range widths {
		fmt.Fprintf(&sb, "char %d width %d\n", c, widths[c])
		for y := 0; y < 8; y++ {
			for x := 0; x < 8; x++ {
				if x >= int(widths[c]) && rows[c*8+y]&(0x80>>x) == 0 {
					break
				}
				if rows[c*8+y]&(0x80>>x) != 0 {
					sb.WriteByte('#')
				} else {
					sb.WriteByte('.')
				}
			}
			sb.WriteByte('\n')
		}
	}
	return os.WriteFile(path, []byte(sb.String()), 0o644)
}

func readFontText(path string, widths, rows []byte) error {
	f, err := os.Open(path)
	if err != nil {
		return err
	}
	defer f.Close()
	sc := bufio.NewScanner(f)
	ch, y := -1, 0
	for sc.Scan() {
		line := sc.Text()
		if strings.HasPrefix(line, "# ") { // a comment (glyph rows never contain a space)
			continue
		}
		var c, w int
		if n, _ := fmt.Sscanf(line, "char %d width %d", &c, &w); n == 2 {
			if c < 0 || c >= len(widths) || w < 0 || w > 8 {
				return fmt.Errorf("%s: bad line %q", path, line)
			}
			ch, y = c, 0
			widths[c] = byte(w)
			continue
		}
		if ch < 0 || y >= 8 {
			continue
		}
		var b byte
		for x := 0; x < len(line) && x < 8; x++ {
			if line[x] == '#' {
				b |= 0x80 >> x
			}
		}
		rows[ch*8+y] = b
		y++
	}
	return sc.Err()
}

func nearest(pal mc64convert.Palette, rgb [3]uint8) int {
	best, bd := 0, 1<<30
	for i, c := range pal {
		dr, dg, db := int(c.R)-int(rgb[0]), int(c.G)-int(rgb[1]), int(c.B)-int(rgb[2])
		// weighted for the eye: green counts most
		d := 3*dr*dr + 4*dg*dg + 2*db*db
		if d < bd {
			best, bd = i, d
		}
	}
	return best
}

type packWriter struct{ buf bytes.Buffer }

func (p *packWriter) section(tag string, f func(w io.Writer)) {
	var b bytes.Buffer
	f(&b)
	p.buf.WriteString(tag)
	binary.Write(&p.buf, binary.LittleEndian, uint32(b.Len()))
	p.buf.Write(b.Bytes())
}

func le(w io.Writer, vs ...any) {
	for _, v := range vs {
		binary.Write(w, binary.LittleEndian, v)
	}
}

func parallel(n, workers int, f func(i int) error) error {
	var wg sync.WaitGroup
	var mu sync.Mutex
	var first error
	next := 0
	for k := 0; k < workers; k++ {
		wg.Add(1)
		go func() {
			defer wg.Done()
			for {
				mu.Lock()
				i := next
				next++
				stop := first != nil
				mu.Unlock()
				if i >= n || stop {
					return
				}
				if err := f(i); err != nil {
					mu.Lock()
					if first == nil {
						first = err
					}
					mu.Unlock()
				}
			}
		}()
	}
	wg.Wait()
	return first
}

func savePNG(path string, img image.Image) error {
	f, err := os.Create(path)
	if err != nil {
		return err
	}
	if err := png.Encode(f, img); err != nil {
		f.Close()
		return err
	}
	return f.Close()
}

// preview: the room's cells with every object image patched in, as the C64 shows it (pixels doubled)
func roomPreview(r *room, objs []*object, pal mc64convert.Palette) image.Image {
	wc, hc := r.w/8, r.h/8
	cl := append([]byte(nil), r.cells...)
	for _, o := range objs {
		ow, oh := o.w/8, o.h/8
		for y := 0; y < oh; y++ {
			copy(cl[((o.y/8+y)*wc+o.x/8)*10:], o.cells[y*ow*10:(y+1)*ow*10])
		}
	}
	img := image.NewRGBA(image.Rect(0, 0, r.w, r.h))
	for cy := 0; cy < hc; cy++ {
		for cx := 0; cx < wc; cx++ {
			c := cl[(cy*wc+cx)*10:]
			cols := [4]int{r.bg, int(c[8] >> 4), int(c[8] & 15), int(c[9] & 15)}
			for y := 0; y < 8; y++ {
				for x := 0; x < 4; x++ {
					v := cols[(c[y]>>(6-2*x))&3]
					rgb := pal[v]
					img.Set(cx*8+2*x, cy*8+y, color.RGBA{rgb.R, rgb.G, rgb.B, 255})
					img.Set(cx*8+2*x+1, cy*8+y, color.RGBA{rgb.R, rgb.G, rgb.B, 255})
				}
			}
		}
	}
	return img
}

func main() {
	paletteName := flag.String("palette", mc64convert.DefaultPaletteName, "C64 palette (see -list-palettes)")
	dither := flag.String("dither", "off", "ordered dither pattern of mc64convert (off, bayer4, ...)")
	ditherStrength := flag.Int("dither-strength", 65, "dither strength 0..150")
	preview := flag.String("preview", "", "write PNG previews of the converted rooms here")
	fontIn := flag.String("font", "", "hand-edited font (text, as written by -font-out) replacing the narrowed one")
	fontOut := flag.String("font-out", "", "write the font as text, to edit and pass back with -font")
	listPalettes := flag.Bool("list-palettes", false, "list the palettes and exit")
	workers := flag.Int("j", runtime.NumCPU(), "parallel conversions")
	flag.Usage = func() {
		fmt.Fprintf(os.Stderr, "usage: c64conv [options] IN.c64src OUT.c64pak\n")
		flag.PrintDefaults()
	}
	flag.Parse()
	if *listPalettes {
		for _, n := range mc64convert.PaletteNames() {
			fmt.Println(n)
		}
		return
	}
	if flag.NArg() != 2 {
		flag.Usage()
		os.Exit(2)
	}
	if err := run(flag.Arg(0), flag.Arg(1), *paletteName, *dither, *ditherStrength, *preview, *fontIn, *fontOut, *workers); err != nil {
		fmt.Fprintln(os.Stderr, "c64conv:", err)
		os.Exit(1)
	}
}

func run(in, out, paletteName, dither string, ditherStrength int, preview, fontIn, fontOut string, workers int) error {
	pal, err := mc64convert.LookupPalette(paletteName)
	if err != nil {
		return err
	}
	secs, err := readSource(in)
	if err != nil {
		return err
	}
	var rooms []*room
	roomByID := map[int]*room{}
	var objs []*object
	var vimgs []*verbImage
	var cels []*cel
	var fnt *font
	for _, s := range secs {
		d := s.data
		switch s.tag {
		case "ROOM":
			r := &room{id: u16(d, 0), w: u16(d, 2), h: u16(d, 4)}
			r.pix = d[6:]
			if len(r.pix) != r.w*r.h {
				return fmt.Errorf("room %d: bad size", r.id)
			}
			rooms = append(rooms, r)
			roomByID[r.id] = r
		case "OBJ ":
			o := &object{room: u16(d, 0), nr: u16(d, 2), x: u16(d, 4), y: u16(d, 6), w: u16(d, 8), h: u16(d, 10),
				cx: u16(d, 12), cy: u16(d, 14), cw: u16(d, 16), ch: u16(d, 18)}
			o.pix = d[20:]
			if len(o.pix) != o.cw*o.ch {
				return fmt.Errorf("object %d: bad size", o.nr)
			}
			objs = append(objs, o)
		case "VIMG":
			v := &verbImage{hash: binary.LittleEndian.Uint32(d), w: u16(d, 4), h: u16(d, 6)}
			v.pix = d[8:]
			vimgs = append(vimgs, v)
		case "FONT":
			n := int(d[0])
			fnt = &font{n: n, height: int(d[1]), widths: d[2 : 2+n], rows: d[2+n : 2+n+8*n]}
		case "CEL ":
			c := &cel{cost: u16(d, 0), off: binary.LittleEndian.Uint32(d[2:]), w: u16(d, 6), h: u16(d, 8)}
			c.pix = d[10:]
			cels = append(cels, c)
		}
	}
	opt := mc64convert.DefaultEngineOptions()
	opt.Palette = pal
	opt.DitherPattern = dither
	opt.DitherStrength = ditherStrength

	fmt.Fprintf(os.Stderr, "converting %d rooms ...\n", len(rooms))
	if err := parallel(len(rooms), workers, func(i int) error {
		r := rooms[i]
		bm, err := mc64convert.Convert(halve(r.pix, r.w, r.h), opt)
		if err != nil {
			return fmt.Errorf("room %d: %w", r.id, err)
		}
		r.bg = int(bm.Background)
		r.cells = cells(bm, 0, 0, bm.TileCols, bm.TileRows)
		return nil
	}); err != nil {
		return err
	}
	fmt.Fprintf(os.Stderr, "converting %d object images ...\n", len(objs))
	if err := parallel(len(objs), workers, func(i int) error {
		o := objs[i]
		r := roomByID[o.room]
		if r == nil {
			return fmt.Errorf("object %d: room %d missing", o.nr, o.room)
		}
		// solved inside the whole room (the room with the object pasted in), so its colours agree with the
		// cells around it; only the object's own cells are kept
		full := append([]byte(nil), r.pix...)
		for y := 0; y < o.ch; y++ {
			copy(full[(o.cy+y)*r.w+o.cx:], o.pix[y*o.cw:(y+1)*o.cw])
		}
		oo := opt
		oo.BackgroundIndex = r.bg // the same background register as the room
		bm, err := mc64convert.Convert(halve(full, r.w, r.h), oo)
		if err != nil {
			return fmt.Errorf("object %d: %w", o.nr, err)
		}
		o.cells = cells(bm, o.x/8, o.y/8, o.w/8, o.h/8)
		return nil
	}); err != nil {
		return err
	}
	fmt.Fprintf(os.Stderr, "converting %d verb images ...\n", len(vimgs))
	if err := parallel(len(vimgs), workers, func(i int) error {
		v := vimgs[i]
		vo := opt
		vo.BackgroundIndex = 0 // the verb area is black
		bm, err := mc64convert.Convert(halve(v.pix, v.w, v.h), vo)
		if err != nil {
			return fmt.Errorf("verb image %08x: %w", v.hash, err)
		}
		v.cells = cells(bm, 0, 0, bm.TileCols, bm.TileRows)
		return nil
	}); err != nil {
		return err
	}
	for _, c := range cels {
		narrowCel(c)
	}
	var fw, fr []byte
	if fnt != nil {
		fw, fr = narrowFont(fnt)
		if fontIn != "" {
			if err := readFontText(fontIn, fw, fr); err != nil {
				return err
			}
		}
		if fontOut != "" {
			if err := writeFontText(fontOut, fw, fr); err != nil {
				return err
			}
		}
	}

	var p packWriter
	p.buf.WriteString(packMagic)
	le(&p.buf, uint32(formatVersion))
	p.section("PAL ", func(w io.Writer) {
		for _, c := range pal {
			w.Write([]byte{c.R, c.G, c.B})
		}
	})
	p.section("EGA ", func(w io.Writer) {
		for i := 0; i < 16; i++ {
			w.Write([]byte{byte(nearest(pal, ega[i]))})
		}
	})
	sort.Slice(rooms, func(i, j int) bool { return rooms[i].id < rooms[j].id })
	for _, r := range rooms {
		p.section("ROOM", func(w io.Writer) {
			le(w, uint16(r.id), uint16(r.w/8), uint16(r.h/8), uint8(r.bg))
			w.Write(r.cells)
		})
	}
	for _, o := range objs {
		p.section("OBJ ", func(w io.Writer) {
			le(w, uint16(o.room), uint16(o.nr), uint16(o.x/8), uint16(o.y/8), uint16(o.w/8), uint16(o.h/8))
			w.Write(o.cells)
		})
	}
	for _, v := range vimgs {
		p.section("VIMG", func(w io.Writer) {
			le(w, v.hash, uint16(v.w/8), uint16(v.h/8))
			w.Write(v.cells)
		})
	}
	if fnt != nil {
		p.section("FONT", func(w io.Writer) {
			le(w, uint8(fnt.n), uint8(fnt.height))
			for c := 0; c < fnt.n; c++ {
				w.Write([]byte{fw[c]})
				w.Write(fr[c*8 : c*8+8])
			}
		})
	}
	for _, c := range cels {
		p.section("CEL ", func(w io.Writer) {
			le(w, uint16(c.cost), c.off, uint16(c.w2), uint16(c.h))
			w.Write(c.narrow)
		})
	}
	p.buf.WriteString("END\x00")
	if err := os.WriteFile(out, p.buf.Bytes(), 0o644); err != nil {
		return err
	}
	fmt.Fprintf(os.Stderr, "%s: %d rooms, %d objects, %d verb images, %d cels, palette %s (%d KB)\n", out,
		len(rooms), len(objs), len(vimgs), len(cels), paletteName, p.buf.Len()/1024)

	if preview != "" {
		if err := os.MkdirAll(preview, 0o755); err != nil {
			return err
		}
		byRoom := map[int][]*object{}
		for _, o := range objs {
			byRoom[o.room] = append(byRoom[o.room], o)
		}
		for _, r := range rooms {
			if err := savePNG(filepath.Join(preview, fmt.Sprintf("room_%03d.png", r.id)), roomPreview(r, nil, pal)); err != nil {
				return err
			}
			if err := savePNG(filepath.Join(preview, fmt.Sprintf("room_%03d_objects.png", r.id)), roomPreview(r, byRoom[r.id], pal)); err != nil {
				return err
			}
		}
		fmt.Fprintf(os.Stderr, "previews in %s\n", preview)
	}
	return nil
}
