// sidconv - turns tools/sidexport's source file (Loom's AdLib music and captured effects) into one
// PSID .sid: a 6502 driver (driver.asm) and every sound, within the SID's 3 voices. GPLv2+.
package main

import (
	"flag"
	"fmt"
	"os"
	"strconv"
	"strings"
)

var roles = new(int)

func main() {
	analyze := flag.Bool("analyze", false, "print what the music uses and stop")
	verbose := flag.Bool("v", false, "describe every sound")
	beeps := flag.String("beeps", "1-8", "effects played as loud single-voice square beeps (Loom's spell notes are 1-8); \"\" for none")
	flag.StringVar(&tuning, "tuning", "loom", "loom: the AdLib original's pitch (A = 436.1 Hz); a440: standard pitch")
	only := flag.String("only", "", "keep only these sounds (e.g. \"1-8,25\"), as loom64's tests use")
	l64 := flag.Bool("l64", false, "write loom64's form instead of a .sid: the driver and each sound as a relocatable blob (l64Sounds)")
	flag.IntVar(roles, "roles", 2, "music: 2 = melody, bass and the rest as arpeggio chords; 3 = melody, bass, one inner voice")
	flag.Parse()
	if flag.NArg() != 2 && !(*analyze && flag.NArg() >= 1) {
		fmt.Fprintln(os.Stderr, "usage: sidconv [flags] IN.sidsrc OUT.sid")
		os.Exit(2)
	}
	mus, sfx, err := readSource(flag.Arg(0))
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	if *analyze {
		for _, m := range mus {
			s := parseMusic(m.data)
			used := map[int]int{}
			for _, n := range s.notes {
				used[n.instr]++
			}
			fmt.Printf("music %2d: %5d notes, %6.1f s, loops %v (from %.1f s), instruments %v\n", m.id, len(s.notes),
				float64(s.length)/adCallbackHz, s.loops, float64(s.loopStart)/adCallbackHz, used)
		}
		for _, x := range sfx {
			fmt.Printf("sfx %2d: prio %3d, %4d frames, loops %v\n", x.id, x.priority, len(x.ch[0]), x.loops)
		}
		return
	}
	var set instrSet
	var sounds []sound
	for _, m := range mus {
		sounds = append(sounds, buildMusic(m, &set))
	}
	for _, x := range sfx {
		sounds = append(sounds, buildSfx(x, inRanges(*beeps, x.id)))
	}
	if *verbose {
		for _, s := range sounds {
			n := 0
			for _, st := range s.streams {
				n += len(st)
			}
			fmt.Printf("%s, %d bytes\n", s.desc, n)
		}
	}
	if *only != "" {
		var kept []sound
		for _, s := range sounds {
			if inRanges(*only, s.id) {
				kept = append(kept, s)
			}
		}
		sounds = kept
	}
	if *l64 {
		out, err := l64Sounds(sounds, set.list)
		if err == nil {
			err = os.WriteFile(flag.Arg(1), out, 0o644)
		}
		if err != nil {
			fmt.Fprintln(os.Stderr, err)
			os.Exit(1)
		}
		fmt.Printf("%s: driver and %d sounds, %d bytes\n", flag.Arg(1), len(sounds), len(out))
		return
	}
	img, tunes, err := buildImage(sounds, set.list)
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	if tuning != "loom" && tuning != "a440" {
		fmt.Fprintln(os.Stderr, "-tuning: loom or a440")
		os.Exit(2)
	}
	out := psid(img, len(tunes), "Loom (SID arrangement)", "converted by loomrt sidconv", "1990 Lucasfilm Games")
	if err := os.WriteFile(flag.Arg(1), out, 0o644); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	fmt.Printf("%s: %d sounds (subtune k = sound %v...), %d instruments, %d bytes ($%04X-$%04X)\n", flag.Arg(1), len(tunes),
		tunes[:3], len(set.list), len(out), loadAddr, loadAddr+len(img)-1)
}

// inRanges: is n in a list like "1-8,12"
func inRanges(list string, n int) bool {
	for _, part := range strings.Split(list, ",") {
		a, b, isRange := strings.Cut(strings.TrimSpace(part), "-")
		lo, err1 := strconv.Atoi(a)
		hi := lo
		var err2 error
		if isRange {
			hi, err2 = strconv.Atoi(b)
		}
		if err1 == nil && err2 == nil && n >= lo && n <= hi {
			return true
		}
	}
	return false
}
