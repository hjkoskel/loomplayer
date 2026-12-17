package main

import (
	_ "embed"
	"encoding/binary"
	"fmt"
	"sort"
)

//go:embed driver.bin
var driverBin []byte

// driver.asm's fixed layout (offsets from the load address)
const (
	loadAddr   = 0x1000
	offSoundLo = 0x017
	offSoundHi = 0x097
	offFreqLo  = 0x117
	offFreqHi  = 0x177
	offInstr   = 0x1d7
	offTunes   = 0x3d7
	maxInstr   = 64
	dataLimit  = 0xD000 // below the I/O area
)

func buildImage(sounds []sound, instrs []instrument) ([]byte, []int, error) {
	if string(driverBin[0x0F:0x16]) != "LOOMSID" {
		return nil, nil, fmt.Errorf("driver.bin: unexpected layout")
	}
	if len(instrs) > maxInstr {
		return nil, nil, fmt.Errorf("%d instruments, the driver holds %d", len(instrs), maxInstr)
	}
	img := append([]byte(nil), driverBin...)
	for p := 0; p < 96; p++ {
		f := sidFreq(tuned(pitchHz(p), true))
		img[offFreqLo+p] = byte(f)
		img[offFreqHi+p] = byte(f >> 8)
	}
	for i, in := range instrs {
		for f := 0; f < 8; f++ {
			img[offInstr+f*64+i] = in[f]
		}
	}
	sort.Slice(sounds, func(i, j int) bool { return sounds[i].id < sounds[j].id })
	var tunes []int
	for _, s := range sounds {
		if s.id <= 0 || s.id >= 128 {
			continue
		}
		addr := loadAddr + len(img)
		img[offSoundLo+s.id] = byte(addr)
		img[offSoundHi+s.id] = byte(addr >> 8)
		hdr := []byte{byte(s.typ), byte(s.prio), byte(len(s.streams))}
		at := len(img) + len(hdr) + 4*len(s.streams)
		var body []byte
		for i, st := range s.streams {
			sa := loadAddr + at + len(body)
			la := 0
			if s.loops[i] >= 0 {
				la = sa + s.loops[i]
			}
			hdr = append(hdr, byte(sa), byte(sa>>8), byte(la), byte(la>>8))
			body = append(body, st...)
		}
		img = append(img, hdr...)
		img = append(img, body...)
		img[offTunes+len(tunes)] = byte(s.id)
		tunes = append(tunes, s.id)
	}
	if loadAddr+len(img) > dataLimit {
		return nil, nil, fmt.Errorf("%d bytes do not fit below $D000", len(img))
	}
	return img, tunes, nil
}

// l64Sounds: loom64's sound file (magic "LOOMSND1"):
//
//	u16 driver length, the driver at $1000 with its pitch and instrument tables and no sounds;
//	u8 count, per sound: u8 id, u16 length, the sound as buildImage lays it out (type, priority,
//	streams, per stream u16 start and u16 loop start (0: none), the streams), its addresses relative
//	to the sound's start. A music has a 4th stream, its music timer's steps (encodeTimer). loom64's
//	driver reads the sounds from the REU, where they are unpacked at boot.
func l64Sounds(sounds []sound, instrs []instrument) ([]byte, error) {
	drv, _, err := buildImage(nil, instrs)
	if err != nil {
		return nil, err
	}
	out := append([]byte("LOOMSND1"), byte(len(drv)), byte(len(drv)>>8))
	out = append(out, drv...)
	sort.Slice(sounds, func(i, j int) bool { return sounds[i].id < sounds[j].id })
	var kept []sound
	for _, s := range sounds {
		if s.id > 0 && s.id < 128 {
			kept = append(kept, s)
		}
	}
	out = append(out, byte(len(kept)))
	for _, s := range kept {
		streams, loops := s.streams, s.loops
		if s.timer != nil { // (music: its timer steps as a 4th stream, encodeTimer)
			streams = append(streams[:len(streams):len(streams)], s.timer)
			loops = append(loops[:len(loops):len(loops)], -1)
		}
		blob := []byte{byte(s.typ), byte(s.prio), byte(len(streams))}
		at := len(blob) + 4*len(streams)
		var body []byte
		for i, st := range streams {
			sa := at + len(body)
			la := 0
			if loops[i] >= 0 {
				la = sa + loops[i]
			}
			blob = append(blob, byte(sa), byte(sa>>8), byte(la), byte(la>>8))
			body = append(body, st...)
		}
		blob = append(blob, body...)
		out = append(out, byte(s.id), byte(len(blob)), byte(len(blob)>>8))
		out = append(out, blob...)
	}
	return out, nil
}

func psid(img []byte, songs int, name, author, released string) []byte {
	h := make([]byte, 0x7C)
	copy(h, "PSID")
	be := binary.BigEndian
	be.PutUint16(h[4:], 2)
	be.PutUint16(h[6:], 0x7C)
	be.PutUint16(h[8:], 0) // load address: the first two bytes of the data
	be.PutUint16(h[0x0A:], loadAddr)
	be.PutUint16(h[0x0C:], loadAddr+3)
	be.PutUint16(h[0x0E:], uint16(songs))
	be.PutUint16(h[0x10:], 1)
	be.PutUint32(h[0x12:], 0) // every tune: vertical blank, 50 Hz on a PAL C64
	copy(h[0x16:0x36], name)
	copy(h[0x36:0x56], author)
	copy(h[0x56:0x76], released)
	be.PutUint16(h[0x76:], 0x3<<4|0x1<<2) // PAL; 6581 or 8580
	out := append(h, byte(loadAddr&0xFF), byte(loadAddr>>8))
	return append(out, img...)
}
