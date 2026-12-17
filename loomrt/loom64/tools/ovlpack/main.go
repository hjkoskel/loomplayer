// Command ovlpack packs a build's overlay banks (the REU image ld65 writes as PRG.ovl, tools/ovl) for
// the game's disk 1 (LOOM64.OVL), as src/game/boot.s loads it: a byte, the number of pieces; then each
// 2 KB piece of the image (the last one shorter) as a word unpacked, a word packed and loom64's LZ
// (tools/lz). Pieces of 2 KB never cross a 64 KB boundary of the REU. A packed piece is at most 4 KB
// (boot.s's buffer). GPLv2+.
//
//	ovlpack IN.ovl OUT
package main

import (
	"encoding/binary"
	"fmt"
	"os"

	"loom64/tools/lz"
)

const piece = 2048

func main() {
	if len(os.Args) != 3 {
		fmt.Fprintln(os.Stderr, "usage: ovlpack IN.ovl OUT")
		os.Exit(2)
	}
	in, err := os.ReadFile(os.Args[1])
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	n := (len(in) + piece - 1) / piece
	if n == 0 || n > 255 {
		fmt.Fprintf(os.Stderr, "ovlpack: %d pieces (1 to 255)\n", n)
		os.Exit(1)
	}
	out := []byte{byte(n)}
	for k := 0; k < n; k++ {
		b := in[k*piece : min((k+1)*piece, len(in))]
		p := lz.Pack(b)
		if len(p) > 4096 {
			fmt.Fprintf(os.Stderr, "ovlpack: piece %d packs to %d bytes (boot.s holds 4096)\n", k, len(p))
			os.Exit(1)
		}
		if u, err := lz.Unpack(p, len(b)); err != nil || string(u) != string(b) {
			fmt.Fprintf(os.Stderr, "ovlpack: piece %d does not unpack to itself\n", k)
			os.Exit(1)
		}
		out = binary.LittleEndian.AppendUint16(out, uint16(len(b)))
		out = binary.LittleEndian.AppendUint16(out, uint16(len(p)))
		out = append(out, p...)
	}
	if err := os.WriteFile(os.Args[2], out, 0o644); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	fmt.Printf("%s: %d bytes in %d pieces -> %d bytes (%d blocks)\n", os.Args[2], len(in), n, len(out), (len(out)+253)/254)
}
