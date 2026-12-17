// Package d64 writes Commodore disk images for loom64: D64 (1541, 35 tracks, 683 blocks) and D81
// (1581, 80 tracks, 3200 blocks). Besides ordinary PRG files with directory entries it writes
// "chains": sector chains without a directory entry, found through loom64's own index (a D64
// directory holds only 144 entries). GPLv2+.
package d64

import (
	"fmt"
	"os"
)

// D64 geometry (kept for the callers that use it directly)
const (
	Tracks    = 35
	DirTrack  = 18
	ImageSize = 174848
)

// SectorsIn returns the number of sectors on D64 track t (1..35).
func SectorsIn(t int) int {
	switch {
	case t <= 17:
		return 21
	case t <= 24:
		return 19
	case t <= 30:
		return 18
	}
	return 17
}

// Geometry: a disk format's shape
type Geometry struct {
	Name       string
	Tracks     int
	DirTrack   int // the header/BAM/directory track, never used for data
	sectors    func(t int) int
	interleave int
	// Contiguous: every chain takes consecutive sectors in Linear order, so a reader finds byte k of
	// a chain without following the links: sector k/254 after the first (loom64 reads single cels
	// of a costume that way).
	Contiguous bool
}

var (
	// D64: 1541. Interleave 10 suits the KERNAL's sector reads.
	D64 = Geometry{"D64", 35, 18, SectorsIn, 10, false}
	// D81: 1581, 40 sectors on every track. The drive reads a whole track into its cache, so a
	// chain's sectors follow each other (interleave 1), in ascending order: tracks 1-39, then 41-80.
	D81 = Geometry{"D81", 80, 40, func(int) int { return 40 }, 1, true}
)

// SectorsIn returns the number of sectors on track t.
func (g Geometry) SectorsIn(t int) int { return g.sectors(t) }

// Offset returns where track t, sector s lies in an image.
func (g Geometry) Offset(t, s int) int {
	o := 0
	for i := 1; i < t; i++ {
		o += g.sectors(i) * 256
	}
	return o + s*256
}

// Size returns the image size in bytes.
func (g Geometry) Size() int { return g.Offset(g.Tracks+1, 0) }

// Image is a disk being built.
type Image struct {
	geo      Geometry
	data     []byte
	used     [][]bool
	dir      [][32]byte
	name, id string
	// Interleave between the sectors of a chain.
	Interleave int
	reserved   map[Pos]bool
}

// New starts an empty D64 with a name (up to 16 chars) and a 2-character ID.
func New(name, id string) *Image { return NewImage(D64, name, id) }

// NewD81 starts an empty D81.
func NewD81(name, id string) *Image { return NewImage(D81, name, id) }

// NewImage starts an empty disk of the given geometry.
func NewImage(g Geometry, name, id string) *Image {
	d := &Image{geo: g, data: make([]byte, g.Size()), name: name, id: id, Interleave: g.interleave}
	d.used = make([][]bool, g.Tracks+1)
	for t := 1; t <= g.Tracks; t++ {
		d.used[t] = make([]bool, g.sectors(t))
	}
	for s := range d.used[g.DirTrack] { // the directory track holds no data
		d.used[g.DirTrack][s] = true
	}
	return d
}

// Geometry returns the image's format.
func (d *Image) Geometry() Geometry { return d.geo }

// Pos is a track and sector.
type Pos struct{ T, S int }

// Reserve keeps a sector free for a chain written later with Chain(data, p).
func (d *Image) Reserve(p Pos) {
	if d.reserved == nil {
		d.reserved = map[Pos]bool{}
	}
	d.used[p.T][p.S] = true
	d.reserved[p] = true
}

// Free returns the number of free blocks outside the directory track.
func (d *Image) Free() int {
	n := 0
	for t := 1; t <= d.geo.Tracks; t++ {
		if t == d.geo.DirTrack {
			continue
		}
		for _, u := range d.used[t] {
			if !u {
				n++
			}
		}
	}
	return n
}

// track order: outwards from the directory track (17, 19, 16, 20, ...), as the DOS does; for a
// contiguous geometry ascending (1, 2, ..., skipping the directory track)
func (d *Image) trackOrder() []int {
	var o []int
	if d.geo.Contiguous {
		for t := 1; t <= d.geo.Tracks; t++ {
			if t != d.geo.DirTrack {
				o = append(o, t)
			}
		}
		return o
	}
	for k := 1; k < d.geo.Tracks; k++ {
		if d.geo.DirTrack-k >= 1 {
			o = append(o, d.geo.DirTrack-k)
		}
		if d.geo.DirTrack+k <= d.geo.Tracks {
			o = append(o, d.geo.DirTrack+k)
		}
	}
	return o
}

// alloc finds the next free sector: the same track at the interleave first, then the next tracks.
func (d *Image) alloc(prev *Pos) (Pos, error) {
	if prev != nil {
		n := d.geo.sectors(prev.T)
		for k := 0; k < n; k++ {
			s := (prev.S + d.Interleave + k) % n
			if !d.used[prev.T][s] {
				d.used[prev.T][s] = true
				return Pos{prev.T, s}, nil
			}
		}
	}
	for _, t := range d.trackOrder() {
		for s := range d.used[t] {
			if !d.used[t][s] {
				d.used[t][s] = true
				return Pos{t, s}, nil
			}
		}
	}
	return Pos{}, fmt.Errorf("disk %q full", d.name)
}

// Linear: a contiguous geometry's data sectors in order (tracks ascending, the directory track left out).
func (d *Image) Linear() []Pos {
	var o []Pos
	for _, t := range d.trackOrder() {
		for s := 0; s < d.geo.sectors(t); s++ {
			o = append(o, Pos{t, s})
		}
	}
	return o
}

// chainRun: a contiguous geometry's chain, in the first n free consecutive sectors
func (d *Image) chainRun(data []byte) (Pos, int, error) {
	n := max((len(data)+253)/254, 1)
	lin := d.Linear()
	for i := 0; i+n <= len(lin); i++ {
		free := true
		for k := 0; k < n && free; k++ {
			free = !d.used[lin[i+k].T][lin[i+k].S]
		}
		if !free {
			continue
		}
		for k := 0; k < n; k++ {
			p := lin[i+k]
			d.used[p.T][p.S] = true
			m := min(len(data), 254)
			o := d.geo.Offset(p.T, p.S)
			copy(d.data[o+2:o+256], data[:m])
			data = data[m:]
			if k+1 < n {
				d.data[o], d.data[o+1] = byte(lin[i+k+1].T), byte(lin[i+k+1].S)
			} else {
				d.data[o], d.data[o+1] = 0, byte(m+1)
			}
		}
		return lin[i], n, nil
	}
	return Pos{}, 0, fmt.Errorf("disk %q: no %d consecutive free sectors", d.name, n)
}

// Chain writes data as a sector chain (2 link bytes + 254 data bytes per sector) and returns
// where it starts and how many blocks it takes. At places the chain's first sector (0,0 = anywhere).
// On a contiguous geometry a chain placed anywhere takes consecutive sectors (Linear).
func (d *Image) Chain(data []byte, at Pos) (Pos, int, error) {
	var first, cur Pos
	var err error
	if at.T == 0 && d.geo.Contiguous {
		return d.chainRun(data)
	}
	if at.T != 0 {
		if d.used[at.T][at.S] && !d.reserved[at] {
			return Pos{}, 0, fmt.Errorf("sector %d/%d in use", at.T, at.S)
		}
		delete(d.reserved, at)
		d.used[at.T][at.S] = true
		first = at
	} else if first, err = d.alloc(nil); err != nil {
		return Pos{}, 0, err
	}
	cur = first
	blocks := 0
	for {
		n := len(data)
		if n > 254 {
			n = 254
		}
		o := d.geo.Offset(cur.T, cur.S)
		copy(d.data[o+2:o+256], data[:n])
		data = data[n:]
		blocks++
		if len(data) == 0 {
			d.data[o], d.data[o+1] = 0, byte(n+1) // last sector: index of the last byte used
			return first, blocks, nil
		}
		next, err := d.alloc(&cur)
		if err != nil {
			return Pos{}, 0, err
		}
		d.data[o], d.data[o+1] = byte(next.T), byte(next.S)
		cur = next
	}
}

// AddPRG writes a file with a directory entry (data starts with the 2-byte load address).
func (d *Image) AddPRG(name string, data []byte) (Pos, error) {
	if len(d.dir) >= len(d.dirSectors())*8 {
		return Pos{}, fmt.Errorf("directory full")
	}
	p, blocks, err := d.Chain(data, Pos{})
	if err != nil {
		return Pos{}, err
	}
	var e [32]byte
	e[2] = 0x82 // PRG, closed
	e[3], e[4] = byte(p.T), byte(p.S)
	pad(e[5:21], name)
	e[30], e[31] = byte(blocks), byte(blocks>>8)
	d.dir = append(d.dir, e)
	return p, nil
}

func pad(dst []byte, s string) {
	for i := range dst {
		dst[i] = 0xA0
	}
	for i := 0; i < len(s) && i < len(dst); i++ {
		c := s[i]
		if c >= 'a' && c <= 'z' {
			c -= 32 // PETSCII upper case
		}
		dst[i] = c
	}
}

// the directory's sectors, in chain order
func (d *Image) dirSectors() []int {
	if d.geo.Name == "D81" {
		var s []int
		for k := 3; k < 40; k++ {
			s = append(s, k)
		}
		return s
	}
	return []int{1, 4, 7, 10, 13, 16, 2, 5, 8, 11, 14, 17, 3, 6, 9, 12, 15, 18}
}

// Bytes finishes the BAM and directory and returns the image.
func (d *Image) Bytes() []byte {
	dt := d.geo.DirTrack
	secs := d.dirSectors()
	nsec := max((len(d.dir)+7)/8, 1)
	for i := 0; i < nsec; i++ {
		o := d.geo.Offset(dt, secs[i])
		clear(d.data[o : o+256])
		if i+1 < nsec {
			d.data[o], d.data[o+1] = byte(dt), byte(secs[i+1])
		} else {
			d.data[o], d.data[o+1] = 0, 0xFF
		}
		for k := 0; k < 8 && i*8+k < len(d.dir); k++ {
			copy(d.data[o+k*32+2:o+k*32+32], d.dir[i*8+k][2:])
		}
	}
	if d.geo.Name == "D81" {
		d.bam81(secs[0], nsec)
	} else {
		d.bam64()
	}
	return d.data
}

func (d *Image) bam64() {
	b := d.geo.Offset(DirTrack, 0)
	d.data[b], d.data[b+1], d.data[b+2], d.data[b+3] = DirTrack, 1, 0x41, 0
	for t := 1; t <= Tracks; t++ {
		free, bits := 0, uint32(0)
		for s := 0; s < SectorsIn(t); s++ {
			// the directory track's BAM shows what DOS uses: BAM and directory sectors
			used := d.used[t][s]
			if t == DirTrack {
				used = s == 0 || d.isDirSector(s)
			}
			if !used {
				free++
				bits |= 1 << s
			}
		}
		e := b + 4*t
		d.data[e], d.data[e+1], d.data[e+2], d.data[e+3] = byte(free), byte(bits), byte(bits>>8), byte(bits>>16)
	}
	pad(d.data[b+0x90:b+0xA0], d.name)
	d.data[b+0xA0], d.data[b+0xA1] = 0xA0, 0xA0
	pad(d.data[b+0xA2:b+0xA4], d.id)
	d.data[b+0xA4] = 0xA0
	d.data[b+0xA5], d.data[b+0xA6] = '2', 'A'
	for i := b + 0xA7; i <= b+0xAA; i++ {
		d.data[i] = 0xA0
	}
}

func (d *Image) isDirSector(s int) bool {
	secs := d.dirSectors()
	n := max((len(d.dir)+7)/8, 1)
	for _, x := range secs[:n] {
		if x == s {
			return true
		}
	}
	return false
}

// 1581: header at 40/0, BAM for tracks 1-40 at 40/1 and 41-80 at 40/2 (6 bytes per track: free
// count and 40 bits, set = free), directory from 40/3. Track 40 is all in use for DOS.
func (d *Image) bam81(firstDir, nsec int) {
	dt := d.geo.DirTrack
	h := d.geo.Offset(dt, 0)
	clear(d.data[h : h+256])
	d.data[h], d.data[h+1], d.data[h+2] = byte(dt), byte(firstDir), 'D'
	pad(d.data[h+0x04:h+0x14], d.name)
	d.data[h+0x14], d.data[h+0x15] = 0xA0, 0xA0
	pad(d.data[h+0x16:h+0x18], d.id)
	d.data[h+0x18] = 0xA0
	d.data[h+0x19], d.data[h+0x1A] = '3', 'D'
	d.data[h+0x1B], d.data[h+0x1C] = 0xA0, 0xA0
	for side := 0; side < 2; side++ {
		b := d.geo.Offset(dt, 1+side)
		clear(d.data[b : b+256])
		if side == 0 {
			d.data[b], d.data[b+1] = byte(dt), 2
		} else {
			d.data[b], d.data[b+1] = 0, 0xFF
		}
		d.data[b+2], d.data[b+3] = 'D', 'D'^0xFF
		pad(d.data[b+4:b+6], d.id)
		d.data[b+6], d.data[b+7] = 0xC0, 0 // verify on, check header CRC; no auto-boot
		for k := 0; k < 40; k++ {
			t := side*40 + k + 1
			free, bits := 0, uint64(0)
			for s := 0; s < 40; s++ {
				used := d.used[t][s]
				if t == dt {
					used = s < 3 || d.isDirSector(s)
				}
				if !used {
					free++
					bits |= 1 << s
				}
			}
			e := b + 0x10 + 6*k
			d.data[e] = byte(free)
			for i := 0; i < 5; i++ {
				d.data[e+1+i] = byte(bits >> (8 * i))
			}
		}
	}
}

// Write saves the image.
func (d *Image) Write(path string) error { return os.WriteFile(path, d.Bytes(), 0o644) }
