package d64

import (
	"bytes"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// reads a chain back the way the C64 loader does
func readChain(g Geometry, img []byte, p Pos) []byte {
	var out []byte
	for {
		o := g.Offset(p.T, p.S)
		if img[o] == 0 {
			return append(out, img[o+2:o+int(img[o+1])+1]...)
		}
		out = append(out, img[o+2:o+256]...)
		p = Pos{int(img[o]), int(img[o+1])}
	}
}

func TestChainsAndDirectory(t *testing.T) {
	for _, g := range []Geometry{D64, D81} {
		t.Run(g.Name, func(t *testing.T) { testImage(t, g) })
	}
}

func testImage(t *testing.T, g Geometry) {
	d := NewImage(g, "loom64 test", "l1")
	prg := append([]byte{0x01, 0x08}, bytes.Repeat([]byte{0xEA}, 1000)...)
	if _, err := d.AddPRG("hello", prg); err != nil {
		t.Fatal(err)
	}
	var chains []Pos
	var datas [][]byte
	for _, n := range []int{1, 253, 254, 255, 508, 5000} {
		data := make([]byte, n)
		for i := range data {
			data[i] = byte(i*7 + n)
		}
		p, _, err := d.Chain(data, Pos{})
		if err != nil {
			t.Fatal(err)
		}
		chains, datas = append(chains, p), append(datas, data)
	}
	img := d.Bytes()
	for i, p := range chains {
		if got := readChain(g, img, p); !bytes.Equal(got, datas[i]) {
			t.Fatalf("chain %d: %d bytes back, want %d", i, len(got), len(datas[i]))
		}
	}
	if _, err := exec.LookPath("c1541"); err != nil {
		t.Skip("no c1541")
	}
	if len(img) != map[string]int{"D64": 174848, "D81": 819200}[g.Name] {
		t.Fatalf("image size %d", len(img))
	}
	path := filepath.Join(t.TempDir(), "t."+strings.ToLower(g.Name))
	os.WriteFile(path, img, 0o644)
	out, err := exec.Command("c1541", "-attach", path, "-list", "-validate", "-list").CombinedOutput()
	if err != nil || !bytes.Contains(out, []byte(`"hello"`)) || !bytes.Contains(out, []byte("loom64 test")) {
		t.Fatalf("c1541: %v\n%s", err, out)
	}
	t.Logf("%s", out)
}

// on a D81 every chain placed anywhere takes consecutive sectors in Linear order
func TestContiguous(t *testing.T) {
	d := NewD81("C", "C1")
	d.Reserve(Pos{17, 0})
	lin := d.Linear()
	at := map[Pos]int{}
	for i, p := range lin {
		at[p] = i
	}
	for k := 0; k < 300; k++ {
		data := make([]byte, 1+k*97%5000)
		p, n, err := d.Chain(data, Pos{})
		if err != nil {
			t.Fatal(err)
		}
		i := at[p]
		for j := 0; j < n; j++ {
			q := lin[i+j]
			o := d.geo.Offset(q.T, q.S)
			if j+1 < n && (Pos{int(d.data[o]), int(d.data[o+1])} != lin[i+j+1]) {
				t.Fatalf("chain %d: sector %d does not lead to the next in order", k, j)
			}
		}
	}
}
