package main

import "math"

// The SID side: PAL clock, the driver's instrument record, and the mapping from OPL sounds.
const (
	palClock = 985248.0
	waveTri  = 0x10
	waveSaw  = 0x20
	wavePul  = 0x40
	waveNoi  = 0x80
)

// sidFreq: the SID frequency register for a tone in Hz
func sidFreq(hz float64) int {
	v := int(math.Round(hz * 16777216 / palClock))
	if v > 0xFFFF {
		v = 0xFFFF
	}
	if v < 0 {
		v = 0
	}
	return v
}

// oplHz: an OPL channel's tone (f-number and block)
func oplHz(fnum, block int) float64 { return float64(fnum) * 49716 / math.Exp2(float64(20-block)) }

// Player_AD's music note numbers (setupFrequency): pitch = note - 31, 12 per octave from f-number 0x200
var adNoteFnum = [12]int{0x200, 0x21E, 0x23F, 0x261, 0x285, 0x2AB, 0x2D4, 0x300, 0x32E, 0x35E, 0x390, 0x3C7}

// oplMult: an operator's frequency multiplier (its MULT register field): what one hears of an
// FM voice is the carrier's frequency, f-number tone times this
var oplMultTable = [16]float64{0.5, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 10, 12, 12, 15, 15}

func oplMult(m int) float64 { return oplMultTable[m&15] }

// multTranspose: the same as a transposition in semitones (for the music's note numbers)
func multTranspose(m int) int { return int(math.Round(12 * math.Log2(oplMult(m)))) }

// tuning: "loom" keeps the AdLib arrangement's pitch (its note table is about 15.5 cents flat:
// A = 436.1 Hz); "a440" puts the music and the beeps on standard pitch and raises the other
// effects by that average
var tuning = "loom"

const loomFlatCents = 15.5

// tuned: a tone the converter is about to write; snap: a note (music, beeps) rather than a sweep
func tuned(hz float64, snap bool) float64 {
	if tuning != "a440" || hz <= 0 {
		return hz
	}
	if snap {
		return 440 * math.Exp2(math.Round(12*math.Log2(hz/440))/12)
	}
	return hz * math.Exp2(loomFlatCents/1200)
}

func pitchHz(p int) float64 { return oplHz(adNoteFnum[p%12], p/12) }

// instrument as the driver stores it (8 bytes): control (waveform, gate clear), AD, SR, pulse width
// lo/hi, pulse sweep per frame (signed, 0 = none), 2 spare
type instrument [8]byte

// times in ms: OPL attack (rate 1..15) and decay/release to silence; SID attack and decay/release
var (
	oplAttack = [16]float64{1e9, 2826, 1413, 706, 353, 176, 88, 44, 22, 11, 5.5, 2.8, 1.4, 0.7, 0.35, 0}
	oplDecay  = [16]float64{1e9, 39280, 19640, 9820, 4910, 2455, 1227, 614, 307, 153, 77, 38, 19, 9.6, 4.8, 2.4}
	sidAttack = [16]float64{2, 8, 16, 24, 38, 56, 68, 80, 100, 250, 500, 800, 1000, 3000, 5000, 8000}
	sidDecay  = [16]float64{6, 24, 48, 72, 114, 168, 204, 240, 300, 750, 1500, 2400, 3000, 9000, 15000, 24000}
)

// nearest SID rate for a time, on a log scale
func nearestRate(ms float64, table [16]float64) int {
	best, bd := 0, math.Inf(1)
	for i, t := range table {
		d := math.Abs(math.Log((ms + 1) / (t + 1)))
		if d < bd {
			best, bd = i, d
		}
	}
	return best
}

// waveFor picks a SID waveform for an FM timbre: how much the modulator colours the carrier
// (its attenuation, 0 loudest .. 63 silent, in 0.75 dB) and the feedback
func waveFor(modAtten, fb, con, carWf int) (wave int, pw int, sweep int) {
	if fb >= 7 {
		return waveNoi, 0x800, 0
	}
	if con == 1 || (carWf == 1 && fb == 0) {
		return waveTri, 0x800, 0
	}
	bright := (63 - modAtten) + fb*3
	switch {
	case bright >= 52:
		return waveSaw, 0x800, 0
	case bright >= 40:
		return wavePul, 0x500, 24 // a slow pulse-width sweep, for a string-like movement
	default:
		return waveTri, 0x800, 0
	}
}

// mapInstrument: Player_AD's 16-byte instrument (setupChannel: [2] C0, [3..7] modulator
// 20/40/60/80/E0, [8..12] carrier) to the driver's record
func mapInstrument(in []byte) instrument {
	con, fb := int(in[2]&1), int(in[2]>>1&7)
	modTL := int(in[4] & 63)
	car20, car40, car60, car80, carE0 := in[8], in[9], in[10], in[11], in[12]
	wave, pw, sweep := waveFor(modTL, fb, con, int(carE0&3))
	ar, dr := int(car60>>4), int(car60&15)
	sl, rr := int(car80>>4), int(car80&15)
	sustained := car20&0x20 != 0
	carTL := int(car40 & 63)
	a := nearestRate(oplAttack[ar], sidAttack)
	// OPL times run to -96 dB; what one hears of a decay is about its first half
	d := nearestRate(oplDecay[dr]/2, sidDecay)
	r := nearestRate(oplDecay[rr]/2, sidDecay)
	lin := math.Pow(10, -(3*float64(sl)+0.75*float64(carTL))/20)
	s := int(math.Round(15 * lin))
	if sl == 15 {
		s = 0
	}
	if !sustained {
		// after the decay the note keeps fading at the release rate, key held or not
		s = 0
		d = nearestRate(math.Max(oplDecay[dr], oplDecay[rr])/2, sidDecay)
	} else if s < 2 && sl < 15 {
		s = 2
	}
	if s > 15 {
		s = 15
	}
	return instrument{byte(wave), byte(a<<4 | d), byte(s<<4 | r), byte(pw), byte(pw >> 8), byte(int8(sweep)), 0, 0}
}
