package main

import (
	"encoding/binary"
	"fmt"
	"os"
)

// the source file tools/sidexport writes (src/sidpack.h)
const sfxRec = 16

type musicSrc struct {
	id   int
	data []byte
}

type sfxFrame struct {
	playing, key       bool
	fnum, block        int
	con, fb            int
	carLevel, modLevel int
	carWf, modWf       int
	carMult, modMult   int
}

type sfxSrc struct {
	id, priority int
	loops        bool
	ch           [3][]sfxFrame
}

func readSource(path string) ([]musicSrc, []sfxSrc, error) {
	b, err := os.ReadFile(path)
	if err != nil {
		return nil, nil, err
	}
	if len(b) < 12 || string(b[:8]) != "LOOMSIDS" {
		return nil, nil, fmt.Errorf("%s: not a sidexport source file", path)
	}
	var mus []musicSrc
	var sfx []sfxSrc
	p := 12
	for p+8 <= len(b) {
		tag := string(b[p : p+4])
		if tag == "END\x00" {
			break
		}
		n := int(binary.LittleEndian.Uint32(b[p+4:]))
		s := b[p+8 : p+8+n]
		p += 8 + n
		switch tag {
		case "MUS ":
			mus = append(mus, musicSrc{id: int(binary.LittleEndian.Uint16(s)), data: s[2:]})
		case "SFX ":
			x := sfxSrc{id: int(binary.LittleEndian.Uint16(s)), priority: int(s[2]), loops: s[3] != 0}
			frames := int(binary.LittleEndian.Uint16(s[4:]))
			r := s[6:]
			for f := 0; f < frames; f++ {
				for c := 0; c < 3; c++ {
					q := r[(f*3+c)*sfxRec:]
					x.ch[c] = append(x.ch[c], sfxFrame{
						playing: q[0] != 0, key: q[1] != 0,
						fnum: int(q[2]) | int(q[3])<<8, block: int(q[4]), con: int(q[5]), fb: int(q[6]),
						carLevel: int(q[7]) | int(q[8])<<8, modLevel: int(q[9]) | int(q[10])<<8,
						carWf: int(q[11]), modWf: int(q[12]), carMult: int(q[13]), modMult: int(q[14]),
					})
				}
			}
			sfx = append(sfx, x)
		}
	}
	return mus, sfx, nil
}
