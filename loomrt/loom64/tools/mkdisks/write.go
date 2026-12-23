package main

import (
	"fmt"

	"loom64/tools/d64"
)

// crc16: CRC-16/CCITT-FALSE (polynomial $1021, start $FFFF), as loom64/src/lib/crc16.s computes it
func crc16(b []byte) uint16 {
	c := uint16(0xFFFF)
	for _, x := range b {
		c ^= uint16(x) << 8
		for k := 0; k < 8; k++ {
			if c&0x8000 != 0 {
				c = c<<1 ^ 0x1021
			} else {
				c <<= 1
			}
		}
	}
	return c
}

// chainHeader: the 6 bytes before a resource's stored form in its chain: u16 stored length, u16 unpacked
// length, u16 CRC-16 of the unpacked data (rtRoomBG, rtRoomObj: of the stored form, a third as long: the
// C64 checks it before it unpacks them; the others it unpacks into its heap and checks there). Offsets
// inside a stored form (background blocks, costume cels) count from after the header.
const chainHeader = 6

// crc: the CRC in a resource's chain header
func (r *resource) crc() uint16 {
	if r.typ == rtRoomBG || r.typ == rtRoomObj {
		return crc16(r.stored)
	}
	return crc16(r.unpacked)
}

// writeDisk writes the disk's resources as chains (chainHeader, then the stored form) and its index,
// a chain from 17/0, which the engine keeps in memory:
//
//	"L64I" | u8 version (3) | u8 this disk | u8 disks | u8 types | per type, ascending: u8 type, u8
//	first id, u8 ids | then for each type in that order, for each id from its first: u8 track, u8
//	sector (where its chain starts on this disk; track 0: not on this disk, and sector is the disk to
//	ask for; 0, 0: no such resource). Every disk lists the same ids in the same order.
func writeDisk(img *d64.Image, d *disk, l *layout, where map[resID]uint16, indexBlocks int) error {
	at := map[resID]d64.Pos{}
	for _, id := range d.order {
		r := l.res[id]
		if id.id > 255 || len(r.stored) > 0xFFFF || len(r.unpacked) > 0xFFFF {
			return fmt.Errorf("%v: does not fit the index", id)
		}
		var data []byte
		data = put16(data, len(r.stored))
		data = put16(data, len(r.unpacked))
		data = put16(data, int(r.crc()))
		data = append(data, r.stored...)
		pos, _, err := img.Chain(data, d64.Pos{})
		if err != nil {
			return err
		}
		at[id] = pos
	}
	idx := []byte("L64I")
	idx = append(idx, 3, byte(d.n), byte(len(l.disks)))
	all := sortedIDs(keys(l.res))
	type span struct{ typ, first, n int }
	var spans []span
	for _, id := range all {
		if k := len(spans) - 1; k >= 0 && spans[k].typ == id.typ {
			spans[k].n = id.id - spans[k].first + 1
		} else {
			spans = append(spans, span{id.typ, id.id, 1})
		}
	}
	if len(spans) > 255 {
		return fmt.Errorf("index: %d types", len(spans))
	}
	idx = append(idx, byte(len(spans)))
	for _, sp := range spans {
		if sp.n > 255 {
			return fmt.Errorf("index: type %d has ids %d to %d", sp.typ, sp.first, sp.first+sp.n-1)
		}
		idx = append(idx, byte(sp.typ), byte(sp.first), byte(sp.n))
	}
	for _, sp := range spans {
		for i := sp.first; i < sp.first+sp.n; i++ {
			id := resID{sp.typ, i}
			if _, ok := l.res[id]; !ok {
				idx = append(idx, 0, 0)
				continue
			}
			if pos, ok := at[id]; ok {
				idx = append(idx, byte(pos.T), byte(pos.S))
				continue
			}
			other := 0
			for k := 0; k < 16; k++ {
				if where[id]&(1<<k) != 0 {
					other = k + 1
					break
				}
			}
			if other == 0 {
				return fmt.Errorf("%v: on no disk", id)
			}
			idx = append(idx, 0, byte(other))
		}
	}
	if (len(idx)+253)/254 > indexBlocks {
		return fmt.Errorf("index takes %d blocks, %d kept", (len(idx)+253)/254, indexBlocks)
	}
	_, _, err := img.Chain(idx, d64.Pos{T: 17, S: 0})
	return err
}
