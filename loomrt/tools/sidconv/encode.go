package main

import (
	"fmt"
	"math"
)

// Driver data (driver.asm). A sound: u8 type (0 music, 1 effect), u8 priority, u8 voices, then
// per voice u16 stream, u16 loop (0: none).
//
// Music voice stream, read when the voice's wait ends:
//
//	$00-$5F pitch, dur   note on (gate retriggered) for dur frames (1..255), then 1 frame of release
//	$80-$DF pitch, dur   note on for dur frames, no release (another note or command follows)
//	$60 dur              gate off (release), wait
//	$61 dur              wait
//	$62 i                instrument i (from the instrument table), go on reading
//	$63                  end of this voice
//	$64                  go to the voice's loop point, go on reading
//	$65 n p1..pn dur     chord: n (1..3) pitches, one per frame in turn (arpeggio), gate retriggered
//	$66 n p1..pn dur     the same without retriggering: the notes change, the sound goes on
//
// Effect voice stream, one record per frame or run of frames:
//
//	mask: bit0 freq lo,hi  bit1 control  bit2 AD  bit3 SR  bit4 pulse lo,hi  bit5 a byte n follows:
//	n more frames without change  bit6 retrigger (gate off and on before the new control)
//	$FF end   $FE go to the loop point
const (
	cmdGateOff = 0x60
	cmdWait    = 0x61
	cmdInstr   = 0x62
	cmdEnd     = 0x63
	cmdLoop    = 0x64
	cmdChord   = 0x65
	cmdChordL  = 0x66
)

type instrSet struct {
	list  []instrument
	index map[instrument]int
}

func (s *instrSet) add(in instrument) int {
	if s.index == nil {
		s.index = map[instrument]int{}
	}
	if i, ok := s.index[in]; ok {
		return i
	}
	s.list = append(s.list, in)
	s.index[in] = len(s.list) - 1
	return len(s.list) - 1
}

func putWait(b []byte, cmd byte, n int) []byte {
	// a command with a duration; longer than 255 frames continues with waits
	first := n
	if first > 255 {
		first = 255
	}
	b = append(b, cmd, byte(first))
	n -= first
	for n > 0 {
		w := n
		if w > 255 {
			w = 255
		}
		b = append(b, cmdWait, byte(w))
		n -= w
	}
	return b
}

// encodeVoice: one voice's notes as a stream
func encodeVoice(notes []vnote, instrMap map[int]int) []byte {
	var b []byte
	t := 0
	lastInstr := -1
	for i, n := range notes {
		if n.start > t {
			b = putWait(b, cmdWait, n.start-t) // only before the first note
			t = n.start
		}
		end := n.end
		next := -1
		if i+1 < len(notes) {
			next = notes[i+1].start
			if end > next {
				end = next
			}
		}
		// release a frame before a note that follows right away, so the next attack starts clean
		if end == next && end-n.start >= 2 {
			end--
		}
		if in := instrMap[n.instr]; in != lastInstr {
			b = append(b, cmdInstr, byte(in))
			lastInstr = in
		}
		p := n.pitch
		if p > 0x5F {
			p = 0x5F
		}
		gap := 1
		if next >= 0 {
			gap = next - end
		}
		dur := end - n.start
		if gap > 0 && dur <= 255 {
			b = append(b, byte(p), byte(dur)) // with its release frame
			if gap > 1 {
				b = putWait(b, cmdGateOff, gap-1)
			}
		} else {
			b = putWait(b, byte(p|0x80), dur)
			if gap > 0 {
				b = putWait(b, cmdGateOff, gap)
			}
		}
		t = end + gap
	}
	return append(b, cmdEnd)
}

// encodeChords: the third voice's stream
func encodeChords(segs []chordSeg, instrMap map[int]int) []byte {
	var b []byte
	t := 0
	lastInstr := -1
	for i, c := range segs {
		if c.start > t {
			cmd := byte(cmdGateOff)
			if t == 0 {
				cmd = cmdWait
			}
			b = putWait(b, cmd, c.start-t)
			t = c.start
		}
		end := c.end
		// release a frame before an attack that follows right away
		if i+1 < len(segs) && segs[i+1].start == end && segs[i+1].retrig && end-c.start >= 2 {
			end--
		}
		if in := instrMap[c.instr]; in != lastInstr && c.retrig {
			b = append(b, cmdInstr, byte(in))
			lastInstr = in
		}
		cmd := byte(cmdChordL)
		if c.retrig {
			cmd = cmdChord
		}
		dur := end - c.start
		first := dur
		if first > 255 {
			first = 255
		}
		b = append(b, cmd, byte(len(c.pitches)))
		for _, p := range c.pitches {
			if p > 0x5F {
				p = 0x5F
			}
			b = append(b, byte(p))
		}
		b = append(b, byte(first))
		for rest := dur - first; rest > 0; {
			// a long chord goes on (the arpeggio keeps running through the waits)
			w := rest
			if w > 255 {
				w = 255
			}
			b = append(b, cmdWait, byte(w))
			rest -= w
		}
		t = end
	}
	if len(segs) > 0 {
		b = append(b, cmdGateOff, 1)
	}
	return append(b, cmdEnd)
}

// --- effects ---

type sidState struct {
	freq, ctrl, ad, sr, pw int
	retrig                 bool
}

// sfxStates: what the SID should play each frame for one captured effect channel. Loudness is
// followed with the sustain level (attack/decay fastest): down by itself, up by retriggering.
func sfxStates(fr []sfxFrame) []sidState {
	out := make([]sidState, len(fr))
	prevS, prevWave := 0, waveTri
	for i, f := range fr {
		st := sidState{ad: 0x00, pw: 0x800}
		level := 0
		if f.playing {
			lin := math.Pow(10, -float64(f.carLevel)*0.1875/20)
			level = int(math.Round(15 * lin))
		}
		wave := prevWave
		if level > 0 {
			wave, _, _ = waveFor(f.modLevel/8, f.fb, f.con, f.carWf)
			st.freq = sidFreq(tuned(oplHz(f.fnum, f.block)*oplMult(f.carMult), false))
		} else if i > 0 {
			st.freq = out[i-1].freq
		}
		st.ctrl = wave
		if level > 0 {
			st.ctrl |= 1
		}
		st.sr = level << 4
		st.retrig = level > prevS && prevS > 0
		out[i] = st
		prevS, prevWave = level, wave
	}
	return out
}

// beepStates: an effect played as a plain loud beep: a square wave at full level from the first frame
// to the end of its key, at the pitch it settles on, then a short release. Loom's spell notes (the
// distaff's c d e f g a b c, sounds 1-8) are soft swells in the AdLib arrangement and get lost under
// the music on the SID; as beeps they are heard.
func beepStates(fr []sfxFrame) []sidState {
	out := make([]sidState, len(fr))
	freq, end := 0, 0
	for i, f := range fr {
		if f.playing && f.key {
			end = i + 1
			if f.carLevel < 300 {
				freq = sidFreq(tuned(oplHz(f.fnum, f.block)*oplMult(f.carMult), true)) // the pitch while it sounds
			}
		}
	}
	for i := range out {
		out[i] = sidState{freq: freq, ctrl: wavePul | 1, ad: 0x00, sr: 0xF1, pw: 0x800}
		if i >= end {
			out[i].ctrl = wavePul // gate off: release
		}
	}
	return out
}

// findLoop: for a looping capture, the shortest start+period with the tail repeating
func findLoop(st []sidState) (start, period int, ok bool) {
	n := len(st)
	best := n + 1
	for p := 1; p <= n/3; p++ {
		l := n - p
		for l > 0 && st[l-1] == st[l-1+p] {
			l--
		}
		if n-l >= 2*p && l+p < best {
			best, start, period, ok = l+p, l, p, true
		}
	}
	return
}

func encodeSfxVoice(st []sidState, loopAt int) (b []byte, loopOff int) {
	var prev sidState
	loopOff = -1
	for i := 0; i < len(st); {
		if i == loopAt {
			loopOff = len(b)
			prev = sidState{freq: -1, ctrl: -1, ad: -1, sr: -1, pw: -1} // write everything at the loop point
		}
		s := st[i]
		mask := 0
		var f []byte
		if i == 0 {
			prev = sidState{freq: -1, ctrl: -1, ad: -1, sr: -1, pw: -1}
		}
		if s.freq != prev.freq {
			mask |= 1
			f = append(f, byte(s.freq), byte(s.freq>>8))
		}
		if s.ctrl != prev.ctrl || s.retrig {
			mask |= 2
			f = append(f, byte(s.ctrl))
		}
		if s.ad != prev.ad {
			mask |= 4
			f = append(f, byte(s.ad))
		}
		if s.sr != prev.sr {
			mask |= 8
			f = append(f, byte(s.sr))
		}
		if s.pw != prev.pw {
			mask |= 16
			f = append(f, byte(s.pw), byte(s.pw>>8))
		}
		if s.retrig {
			mask |= 64
		}
		// frames after this one that change nothing (not across the loop point)
		run := 0
		for i+1+run < len(st) && run < 254 && st[i+1+run] == s && !st[i+1+run].retrig && i+1+run != loopAt {
			run++
		}
		if run > 0 {
			mask |= 32
			f = append(f, byte(run))
		}
		b = append(b, byte(mask))
		b = append(b, f...)
		prev = s
		i += 1 + run
	}
	if loopAt >= 0 {
		b = append(b, 0xFE)
	} else {
		b = append(b, 0xFF)
	}
	return
}

// --- the whole set ---

type sound struct {
	id, typ, prio int
	streams       [][]byte
	loops         []int // offset in the stream, -1 none
	desc          string
	timer         []byte // music: the music timer's steps (encodeTimer), for loom64's driver
}

// encodeTimer: when the game's music timer goes up, in frames from the music's start (the driver counts
// them as it plays the notes): a byte b of 1..254 waits b frames, then the timer goes up by one; 255 waits
// 254 frames; 0 ends.
func encodeTimer(steps []int) []byte {
	var out []byte
	prev := 0
	for _, cb := range steps {
		f := toFrame(cb)
		d := f - prev
		if d < 1 {
			panic(fmt.Sprintf("two music timer steps in one frame (%d)", f))
		}
		for ; d > 254; d -= 254 {
			out = append(out, 255)
		}
		out = append(out, byte(d))
		prev = f
	}
	return append(out, 0)
}

func buildMusic(m musicSrc, set *instrSet) sound {
	s := parseMusic(m.data)
	// one hears the carrier's frequency: the note times its multiplier (Loom's instruments: x2, an octave up)
	for i := range s.notes {
		if in := s.instr[s.notes[i].instr]; in != nil {
			p := s.notes[i].pitch + multTranspose(int(in[8]&15))
			if p > 0x5F {
				p = 0x5F
			}
			if p < 0 {
				p = 0
			}
			s.notes[i].pitch = p
		}
	}
	voices, all, dropped := reduce(s, *roles)
	im := map[int]int{}
	for i, in := range s.instr {
		if in != nil {
			im[i] = set.add(mapInstrument(in))
		}
	}
	snd := sound{id: m.id, typ: 0, prio: 255, timer: encodeTimer(s.timerSteps)}
	kept := 0
	for v := 0; v < 3; v++ {
		if v == 2 && *roles == 2 {
			segs := chords(all, voices, toFrame(s.length)+1)
			snd.streams = append(snd.streams, encodeChords(segs, im))
			snd.loops = append(snd.loops, -1)
			continue
		}
		snd.streams = append(snd.streams, encodeVoice(voices[v], im))
		snd.loops = append(snd.loops, -1)
		kept += len(voices[v])
	}
	snd.desc = fmt.Sprintf("music %2d: %4d notes, %4d on SID voices (%d cut by role), %5.1f s", m.id, len(s.notes), kept,
		dropped, float64(s.length)/adCallbackHz)
	return snd
}

// seam: for a looping effect that never repeats exactly (Player_AD's random sustain times), the
// frame between 5 and 15 s where every channel is closest to how the effect began
func seam(sts [][]sidState) int {
	best, bd := -1, math.Inf(1)
	n := len(sts[0])
	for k := 5 * frameHz; k <= 15*frameHz && k < n; k++ {
		d := 0.0
		for _, st := range sts {
			a, b := st[0], st[k]
			d += math.Abs(float64(a.sr>>4-b.sr>>4)) * 4
			if a.freq > 0 && b.freq > 0 {
				d += math.Abs(math.Log(float64(a.freq)/float64(b.freq))) * 50
			}
			if a.ctrl != b.ctrl {
				d += 8
			}
		}
		if d < bd {
			best, bd = k, d
		}
	}
	return best
}

func buildSfx(x sfxSrc, beep bool) sound {
	snd := sound{id: x.id, typ: 1, prio: x.priority}
	var sts [][]sidState
	for c := 0; c < 3; c++ {
		used := false
		for _, f := range x.ch[c] {
			used = used || f.playing
		}
		if used && beep {
			sts = append(sts, beepStates(x.ch[c]))
			break // one voice
		} else if used {
			sts = append(sts, sfxStates(x.ch[c]))
		}
	}
	end, loopAt := len(x.ch[0]), -1
	if x.loops && len(sts) > 0 {
		if len(sts) == 1 {
			if l, p, ok := findLoop(sts[0]); ok {
				end, loopAt = l+p, l
			}
		}
		if loopAt < 0 {
			if k := seam(sts); k > 0 {
				end, loopAt = k, 0
			}
		}
	}
	for _, st := range sts {
		b, lo := encodeSfxVoice(st[:end], loopAt)
		snd.streams = append(snd.streams, b)
		snd.loops = append(snd.loops, lo)
	}
	snd.desc = fmt.Sprintf("effect %2d: %d voices, %4d frames, loops %v (at %d, length %d)", x.id, len(snd.streams), len(x.ch[0]),
		x.loops, loopAt, end)
	if beep {
		snd.desc += ", as a beep"
	}
	return snd
}
