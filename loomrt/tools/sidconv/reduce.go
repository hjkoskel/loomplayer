package main

import (
	"fmt"
	"sort"
)

// The SID has 3 voices; Loom's AdLib music uses up to 9. Each voice keeps a role: 0 the melody
// (the highest line), 1 the bass (the lowest), 2 the most recent of the rest. A new note takes
// the voice of its role (cutting what it played) or a voice that is idle; other notes are left out.
type vnote struct {
	start, end int // frames (50 Hz, PAL)
	pitch      int
	instr      int
	idx        int // the note in the song
}

// frameHz: the driver plays once per PAL frame (src/sidpack.h SID_FRAME_HZ)
const frameHz = 50

func toFrame(cb int) int { return (cb*frameHz + adCallbackHz/2) / adCallbackHz }

// reduce: roles 3 as above; roles 2: only the melody and the bass take notes (the third voice
// then plays what they leave, see chords)
func reduce(s song, roles int) (voices [3][]vnote, all []vnote, dropped int) {
	ns := make([]vnote, 0, len(s.notes))
	sum, cnt := 0, 0
	for _, n := range s.notes {
		v := vnote{toFrame(n.start), toFrame(n.end), n.pitch, n.instr, len(ns)}
		if n.end < 0 {
			v.end = toFrame(s.length)
		}
		if v.end <= v.start {
			v.end = v.start + 1
		}
		ns = append(ns, v)
		sum += n.pitch
		cnt++
	}
	median := 48
	if cnt > 0 {
		median = sum / cnt
	}
	sort.SliceStable(ns, func(i, j int) bool {
		if ns[i].start != ns[j].start {
			return ns[i].start < ns[j].start
		}
		return ns[i].pitch > ns[j].pitch
	})
	all = ns
	cur := [3]int{-1, -1, -1} // index into voices[v] of the note playing, -1 idle
	busy := func(v, t int) bool { return cur[v] >= 0 && voices[v][cur[v]].end > t }
	take := func(v int, n vnote) {
		if busy(v, n.start) {
			voices[v][cur[v]].end = n.start // cut
		}
		voices[v] = append(voices[v], n)
		cur[v] = len(voices[v]) - 1
	}
	for i := 0; i < len(ns); {
		t := ns[i].start
		j := i
		for j < len(ns) && ns[j].start == t {
			j++
		}
		group := ns[i:j] // highest first
		// everything sounding now, to know which new note is the top or the bottom
		hi, lo := -1, 1<<30
		count := 0
		for k := 0; k < j; k++ {
			if ns[k].end > t {
				count++
				if ns[k].pitch > hi {
					hi = ns[k].pitch
				}
				if ns[k].pitch < lo {
					lo = ns[k].pitch
				}
			}
		}
		used := make([]bool, len(group))
		if group[0].pitch == hi && (count > 1 || group[0].pitch >= median) {
			take(0, group[0])
			used[0] = true
		}
		last := len(group) - 1
		if !used[last] && group[last].pitch == lo && (count > 1 || group[last].pitch < median) {
			take(1, group[last])
			used[last] = true
		}
		// the rest: the inner voice takes the highest, idle voices take what is left
		stole := false
		for k := range group {
			if used[k] {
				continue
			}
			switch {
			case roles == 2 && !busy(0, t):
				take(0, group[k])
			case roles == 2 && !busy(1, t):
				take(1, group[k])
			case roles == 2:
				dropped++
				continue
			case !busy(2, t):
				take(2, group[k])
			case !busy(0, t):
				take(0, group[k])
			case !busy(1, t):
				take(1, group[k])
			case !stole:
				take(2, group[k])
				stole = true
			default:
				dropped++
				continue
			}
			used[k] = true
		}
		i = j
	}
	return
}

// a stretch of the third voice: one note, or a chord played as an arpeggio (a note per frame)
type chordSeg struct {
	start, end int
	pitches    []int // up to 3, highest first
	retrig     bool  // a note of it starts here (else: the notes change, the sound goes on)
	instr      int
}

// chords: the third voice plays, frame by frame, the notes sounding in the song that the melody and
// bass voices do not play
func chords(all []vnote, voices [3][]vnote, length int) []chordSeg {
	if length <= 0 {
		return nil
	}
	onV := make([]map[int]bool, length) // notes on voices 0/1 per frame
	for t := range onV {
		onV[t] = map[int]bool{}
	}
	for v := 0; v < 2; v++ {
		for _, n := range voices[v] {
			for t := n.start; t < n.end && t < length; t++ {
				onV[t][n.idx] = true
			}
		}
	}
	type rest struct {
		key    string
		notes  []vnote
		starts bool
	}
	at := func(t int) rest {
		var r rest
		for _, n := range all {
			if n.start <= t && t < n.end && !onV[t][n.idx] {
				r.notes = append(r.notes, n)
				r.key += fmt.Sprint(n.idx, ",")
				r.starts = r.starts || n.start == t
			}
		}
		return r
	}
	var segs []chordSeg
	prevKey := ""
	for t := 0; t < length; t++ {
		r := at(t)
		// the chord changes when a note starts or everything stops; notes that end inside it
		// leave it as it is (keeps the stream small: one change per attack)
		if (r.key == prevKey || (r.key != "" && prevKey != "" && !r.starts)) && !r.starts {
			if len(segs) > 0 && r.key != "" {
				segs[len(segs)-1].end = t + 1
			}
			continue
		}
		prevKey = r.key
		if r.key == "" {
			continue
		}
		// up to 3 notes of different pitch classes, highest first; the newest note's instrument
		sort.Slice(r.notes, func(i, j int) bool { return r.notes[i].pitch > r.notes[j].pitch })
		var ps []int
		seen := map[int]bool{}
		newest := r.notes[0]
		for _, n := range r.notes {
			if n.start > newest.start {
				newest = n
			}
			if !seen[n.pitch%12] && len(ps) < 3 {
				seen[n.pitch%12] = true
				ps = append(ps, n.pitch)
			}
		}
		seg := chordSeg{start: t, end: t + 1, pitches: ps, retrig: r.starts, instr: newest.instr}
		if len(segs) > 0 && segs[len(segs)-1].end < t {
			seg.retrig = true // after a silence
		}
		if len(segs) == 0 {
			seg.retrig = true
		}
		segs = append(segs, seg)
	}
	// a chord shorter than 3 frames is joined to the next one that follows right away
	var out []chordSeg
	for i := 0; i < len(segs); i++ {
		c := segs[i]
		if c.end-c.start < 3 && i+1 < len(segs) && segs[i+1].start == c.end {
			segs[i+1].start = c.start
			segs[i+1].retrig = segs[i+1].retrig || c.retrig
			continue
		}
		out = append(out, c)
	}
	return out
}
