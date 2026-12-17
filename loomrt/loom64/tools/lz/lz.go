// Package lz is loom64's compression: a byte-oriented LZ77 made for a small, fast 6502 decoder
// (loom64/src/lib/unlz.s). The stream is a sequence of tokens; the unpacked length is known from the
// index, so there is no end marker:
//
//	t < $80          literals: t+1 bytes (1..128) follow
//	$80 <= t < $C0   near match: one offset byte o follows; copy (t&$3F)+2 bytes (2..65) from o+1 back (1..256)
//	t >= $C0         far match: offset u16 o follows (little end); copy (t&$3F)+3 bytes (3..66) from o+1 back
//
// A match may overlap its own output (run-length repeats). Pack finds the cheapest token sequence
// (dynamic programming over every position). GPLv2+.
package lz

import "fmt"

const (
	maxLit  = 128
	nearMin = 2
	nearMax = 65
	farMin  = 3
	farMax  = 66
	nearWin = 256
	farWin  = 65536
)

// Pack compresses b.
func Pack(b []byte) []byte {
	n := len(b)
	if n == 0 {
		return nil
	}
	// candidate matches per position: for each length, the shortest distance (via hash chains on 2 bytes)
	head := make(map[uint16]int32, 4096)
	prev := make([]int32, n)
	for i := range prev {
		prev[i] = -1
	}
	type cand struct{ dist, len int }
	best := make([][]cand, n) // per position: (dist, maxlen) pairs, increasing len
	for i := 0; i+1 < n; i++ {
		key := uint16(b[i]) | uint16(b[i+1])<<8
		var cs []cand
		longest := 0
		steps := 0
		for j, ok := head[key]; ok && j >= 0 && steps < 512; j = prev[j] {
			steps++
			d := i - int(j)
			if d > farWin {
				break
			}
			l := 0
			for i+l < n && l < farMax && b[int(j)+l] == b[i+l] {
				l++
			}
			if l > longest {
				longest = l
				cs = append(cs, cand{d, l})
			}
			if l == farMax {
				break
			}
		}
		best[i] = cs
		if h, ok := head[key]; ok {
			prev[i] = int32(h)
		}
		head[key] = int32(i)
	}
	// cost[i]: fewest bytes to encode b[i:]; literal runs are costed as a run that ends at a token
	const inf = 1 << 30
	cost := make([]int, n+1)
	kind := make([]int, n+1) // 0 literal run of length step, 1 near match, 2 far match
	step := make([]int, n+1)
	dist := make([]int, n+1)
	for i := n - 1; i >= 0; i-- {
		cost[i] = inf
		// literal runs
		for l := 1; l <= maxLit && i+l <= n; l++ {
			if c := 1 + l + cost[i+l]; c < cost[i] {
				cost[i], kind[i], step[i] = c, 0, l
			}
		}
		// matches: any length up to the candidate's, at the shortest distance that reaches it
		minLen := 2
		for _, c := range best[i] {
			for l := minLen; l <= c.len; l++ {
				if c.dist <= nearWin && l >= nearMin && l <= nearMax {
					if v := 2 + cost[i+l]; v < cost[i] {
						cost[i], kind[i], step[i], dist[i] = v, 1, l, c.dist
					}
				} else if l >= farMin && l <= farMax {
					if v := 3 + cost[i+l]; v < cost[i] {
						cost[i], kind[i], step[i], dist[i] = v, 2, l, c.dist
					}
				}
			}
			minLen = c.len + 1
		}
	}
	out := make([]byte, 0, cost[0])
	for i := 0; i < n; {
		l := step[i]
		switch kind[i] {
		case 0:
			out = append(out, byte(l-1))
			out = append(out, b[i:i+l]...)
		case 1:
			out = append(out, byte(0x80|(l-nearMin)), byte(dist[i]-1))
		case 2:
			o := dist[i] - 1
			out = append(out, byte(0xC0|(l-farMin)), byte(o), byte(o>>8))
		}
		i += l
	}
	return out
}

// Unpack decodes a stream into n bytes.
func Unpack(p []byte, n int) ([]byte, error) {
	out := make([]byte, 0, n)
	for i := 0; len(out) < n; {
		if i >= len(p) {
			return nil, fmt.Errorf("lz: stream ends at %d of %d bytes", len(out), n)
		}
		t := int(p[i])
		i++
		switch {
		case t < 0x80:
			l := t + 1
			if i+l > len(p) {
				return nil, fmt.Errorf("lz: literals past the end")
			}
			out = append(out, p[i:i+l]...)
			i += l
		default:
			var l, d int
			if t < 0xC0 {
				if i >= len(p) {
					return nil, fmt.Errorf("lz: truncated")
				}
				l, d = (t&0x3F)+nearMin, int(p[i])+1
				i++
			} else {
				if i+1 >= len(p) {
					return nil, fmt.Errorf("lz: truncated")
				}
				l, d = (t&0x3F)+farMin, int(p[i])|int(p[i+1])<<8+1
				i += 2
			}
			if d > len(out) {
				return nil, fmt.Errorf("lz: distance %d before the start (at %d)", d, len(out))
			}
			for k := 0; k < l; k++ {
				out = append(out, out[len(out)-d])
			}
		}
	}
	if len(out) != n {
		return nil, fmt.Errorf("lz: %d bytes, wanted %d", len(out), n)
	}
	return out, nil
}
