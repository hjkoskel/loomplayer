package lz

import (
	"bytes"
	"math/rand"
	"testing"
)

func TestRoundTrip(t *testing.T) {
	r := rand.New(rand.NewSource(1))
	cases := [][]byte{{1}, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, bytes.Repeat([]byte("loom"), 300), make([]byte, 70000)}
	for k := 0; k < 50; k++ {
		b := make([]byte, r.Intn(5000)+1)
		for i := range b {
			if i > 8 && r.Intn(3) == 0 {
				b[i] = b[i-1-r.Intn(8)]
			} else if i > 300 && r.Intn(5) == 0 {
				b[i] = b[i-300]
			} else {
				b[i] = byte(r.Intn(6))
			}
		}
		cases = append(cases, b)
	}
	for i, b := range cases {
		p := Pack(b)
		u, err := Unpack(p, len(b))
		if err != nil || !bytes.Equal(u, b) {
			t.Fatalf("case %d (%d bytes): %v", i, len(b), err)
		}
	}
	if p := Pack(make([]byte, 70000)); len(p) > 70000/66*3+10 {
		t.Errorf("zeros pack to %d bytes", len(p))
	}
}
