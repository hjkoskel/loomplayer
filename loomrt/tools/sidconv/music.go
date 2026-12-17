package main

import "sort"

// musicTimerVar: VAR_MUSIC_TIMER for Player_AD's engine music timer t (loomrt sound_music_timer: the v3
// DOS timer at PIT 1193182 Hz / 5041, counted in 240ths)
func musicTimerVar(t int) int { return int(float64(t) * (1193182.0 / 5041.0) / 240.0) }

// Loom's AdLib music (Player_AD, src/player_ad.c): a MIDI-like event list where the "channel" is
// an instrument; notes are timed by a 472 Hz callback and a tempo accumulator.
const adCallbackHz = 472

type note struct {
	start, end int // in callbacks
	pitch      int // Player_AD's note number - 31: 0..95, 12 per octave
	instr      int // 0..15
}

type song struct {
	notes     []note
	instr     [16][]byte // 16-byte AdLib instrument per index, nil if unused
	length    int        // callbacks until the end of the track
	loops     bool
	loopStart int // callback at which the loop's first event plays
	// the callbacks at which the game's music timer (VAR_MUSIC_TIMER: Sound::updateMusicTimer of
	// Player_AD's engine timer, loomrt sound_music_timer) goes up by one
	timerSteps []int
}

// parseMusic replays Player_AD's updateMusic/parseCommand timing exactly (data only, no chip).
func parseMusic(d []byte) song {
	var s song
	at := func(i int) int {
		if i < len(d) {
			return int(d[i])
		}
		return 0xFF
	}
	for i := 0; i < at(10) && i < 16; i++ {
		idx := at(11+i) - 1
		off := i*16 + 16 + 3
		if idx >= 0 && idx < 16 && off+16 <= len(d) {
			s.instr[idx] = d[off : off+16]
		}
	}
	cur := 0x93
	nextEvent := 40
	timer := 0
	internal, engine, timerVar := 0, 0, 0 // (updateMusic's internal and engine music timers)
	ticks := at(3) * 2
	s.loops = at(4) == 0
	loopOff := 0x93 + (at(5) | at(6)<<8)
	s.loopStart = -1
	type key struct{ instr, pitch int }
	open := map[key][]int{} // sounding notes -> indexes into s.notes
	vlq := func() int {
		v := at(cur)
		cur++
		if v&0x80 != 0 {
			v = (v - 0x80) << 7
			v |= at(cur)
			cur++
		}
		return v
	}
	closeAll := func(t int) {
		for k, l := range open {
			for _, i := range l {
				s.notes[i].end = t
			}
			delete(open, k)
		}
	}
	for cb := 0; cb < adCallbackHz*60*20; cb++ {
		timer += ticks
		if timer < 473 {
			continue
		}
		timer -= 473
		internal++
		if internal > 120 {
			internal = 0
			engine++
			for v := musicTimerVar(engine); timerVar < v; timerVar++ {
				s.timerSteps = append(s.timerSteps, cb)
			}
		}
		nextEvent--
		if nextEvent > 0 {
			continue
		}
		ended := false
		for {
			if cur == loopOff && s.loopStart < 0 {
				s.loopStart = cb
			}
			cmd := at(cur)
			cur++
			if cmd == 0xFF {
				meta := at(cur)
				cur++
				if meta == 47 {
					ended = true
					break
				} else if meta == 88 {
					cur += 5
				} else if meta == 81 {
					timing := at(cur+2) | at(cur+1)<<8
					if timing > 0 {
						ticks = 0x73000 / timing
					}
					n := at(cur)
					cur += 1 + n
				} else {
					n := at(cur)
					cur += 1 + n
				}
			} else {
				p := at(cur)
				if cmd >= 0x90 {
					in := cmd - 0x90
					if in < 16 && s.instr[in] != nil && s.instr[in][13] == 0 {
						pitch := int(int8(p)) - 31
						if pitch < 0 {
							pitch = 0
						}
						k := key{in, p}
						open[k] = append(open[k], len(s.notes))
						s.notes = append(s.notes, note{start: cb, end: -1, pitch: pitch, instr: in})
					}
				} else if cmd >= 0x80 {
					k := key{cmd - 0x80, p}
					if l := open[k]; len(l) > 0 {
						s.notes[l[0]].end = cb
						open[k] = l[1:]
					}
				}
				cur += 2
			}
			if cur >= len(d) {
				ended = true
				break
			}
			if at(cur) != 0 {
				break
			}
			cur++
		}
		if ended {
			closeAll(cb)
			s.length = cb
			break
		}
		nextEvent = vlq() >> 2
		if nextEvent == 0 {
			nextEvent = 1
		}
	}
	if s.loopStart < 0 {
		s.loops = false
	}
	sort.SliceStable(s.notes, func(i, j int) bool {
		if s.notes[i].start != s.notes[j].start {
			return s.notes[i].start < s.notes[j].start
		}
		return s.notes[i].pitch > s.notes[j].pitch
	})
	return s
}
