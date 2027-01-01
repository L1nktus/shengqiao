package main

import (
	"bytes"
	"encoding/binary"
	"math"
	"testing"
	"time"
)

type testPCM [pcmBytes]byte
type patchTrace []testPCM

func (d *patchTrace) push(b []byte) { *d = append(*d, testPCM(b)) }
func (d *patchTrace) flush()        { *d = nil }

func testPacket(seq, phase, kind int) (pcm testPCM) {
	seed := uint32(42 + phase + seq*997)
	for j := 0; j < frames; j++ {
		t := float64((seq-1)*frames+j+phase) / 48000
		for c := 0; c < 2; c++ {
			freq := float64(220 + 110*c)
			x := 9600*math.Sin(2*math.Pi*freq*t) + 1900*math.Cos(4*math.Pi*freq*t)
			seed = 1664525*seed + 1013904223
			noise := float64(int32(seed)) / 2147483648
			switch kind {
			case 1:
				x += noise * 1400
			case 2:
				x = noise * 12000
			case 3:
				x = 10000
			case 4:
				if c == 1 {
					x = 0
				}
			case 5:
				x = 0
			case 6:
				if c == 1 {
					x = noise * 9000
				}
			case 7:
				if c == 1 {
					x = 0
				}
				if seq == 12 {
					x = 0
				}
			}
			binary.LittleEndian.PutUint16(pcm[4*j+2*c:], quantize(x))
		}
	}
	return
}

func TestPatchIsolatedLoss(t *testing.T) {
	start := time.Unix(1, 0)
	for _, kind := range []int{0, 1, 4} {
		for n := 1; n <= 3; n++ {
			var patched uint64
			var diff, power float64
			for phase := 0; phase < 64; phase += 4 {
				var got patchTrace
				p := playout{output: &got, queue: func() float64 { return 48 }}
				for seq := 1; seq <= 13+n; seq++ {
					if seq >= 13 && seq < 13+n {
						continue
					}
					pcm := testPacket(seq, phase, kind)
					p.put(uint64(seq), pcm[:], start)
				}
				p.drain(start.Add(11 * time.Millisecond))
				if len(got) != 12 || p.lost != 0 {
					t.Fatal("premature substitution")
				}
				p.drain(start.Add(12 * time.Millisecond))
				if len(got) != 13+n || p.lost != uint64(n) || p.recovered != 0 || !p.waiting.IsZero() {
					t.Fatal("wrong loss accounting")
				}
				if got[len(got)-1] != testPacket(13+n, phase, kind) {
					t.Fatal("altered future packet")
				}
				patched += p.patched
				for i := 0; i < n; i++ {
					ref := testPacket(13+i, phase, kind)
					for j := 0; j < pcmBytes; j += 2 {
						v := float64(int16(binary.LittleEndian.Uint16(got[12+i][j:])))
						ideal := float64(int16(binary.LittleEndian.Uint16(ref[j:])))
						if kind == 4 && j%4 == 2 && v != 0 {
							t.Fatal("silent channel leak")
						}
						diff += (v - ideal) * (v - ideal)
						power += ideal * ideal
					}
				}
			}
			t.Logf("kind %d gap %d ms: patched %d/%d normalized MSE %.5f (silence 1)", kind, 5*n, patched, n*16, diff/power)
			if patched != uint64(n*16) || diff/power > 0.1 {
				t.Errorf("bad fit")
			}
		}
	}
}

func TestPatchBoundaries(t *testing.T) {
	start := time.Unix(1, 0)
	for _, kind := range []int{2, 3, 5, 6, 7, 8, 9, 10, 11, 12, 13} {
		var got patchTrace
		p := playout{output: &got, queue: func() float64 { return 60 }}
		right := 14
		if kind == 10 {
			right = 17
		}
		for seq := 1; seq <= right; seq++ {
			if seq > 12 && seq < right {
				continue
			}
			pcm := testPacket(seq, 0, kind)
			// A single loud sample must not pass a mean-energy check.
			if kind == 13 && seq == 9 {
				for i := 100; i < 200; i++ {
					binary.LittleEndian.PutUint16(pcm[4*i:], 7800)
				}
			}
			if kind == 12 && seq == 9 {
				binary.LittleEndian.PutUint16(pcm[4*84:], 32767)
			}
			if kind == 8 && seq == right {
				pcm = testPCM{}
			}
			if kind == 9 && seq == 12 {
				p.reset()
			}
			if kind == 11 && seq == right {
				pcm = testPacket(seq, 0, 2)
			}
			p.put(uint64(seq), pcm[:], start)
		}
		p.drain(start.Add(13 * time.Millisecond))
		if p.patched != 0 || p.lost != uint64(right-13) {
			t.Fatal("unsafe patch", kind, p.lost, p.patched)
		}
		if got[len(got)-2] != (testPCM{}) {
			t.Fatal("non-silent fallback", kind)
		}
	}
}

func TestPatchPrefersRealData(t *testing.T) {
	start := time.Unix(1, 0)
	for _, repair := range []bool{true, false} {
		var got patchTrace
		p := playout{output: &got, queue: func() float64 { return 64 }}
		for i := 1; i <= 14; i++ {
			if i == 13 {
				continue
			}
			b := testPacket(i, 0, 0)
			p.put(uint64(i), b[:], start)
		}
		b := testPacket(13, 0, 2)
		if repair {
			q := testPacket(14, 0, 0)
			for j := range b {
				q[j] ^= b[j]
			}
			p.repair(14, q[:], start.Add(10*time.Millisecond))
		} else {
			p.put(13, b[:], start.Add(10*time.Millisecond))
		}
		if p.lost != 0 || p.patched != 0 || len(got) != 14 || !bytes.Equal(got[12][:], b[:]) {
			t.Fatal("failed genuine recovery")
		}
	}
}

func TestPatchBeforeRepair(t *testing.T) {
	now := time.Unix(1, 0)
	var got patchTrace
	p := playout{output: &got, queue: func() float64 { return 60 }}
	for seq := 1; seq <= 12; seq++ {
		b := testPacket(seq, 0, 0)
		p.put(uint64(seq), b[:], now)
	}
	left, right := testPacket(15, 0, 0), testPacket(16, 0, 0)
	parity := left
	for i := range parity {
		parity[i] ^= right[i]
	}
	p.put(16, right[:], now)
	p.repair(16, parity[:], now.Add(5*time.Millisecond))
	p.drain(now.Add(13 * time.Millisecond))
	if len(got) != 16 || got[14] != left || got[15] != right || p.recovered != 1 || p.lost != 2 || p.patched != 2 {
		t.Fatal("mixed loss and repair", p.recovered, p.lost, p.patched)
	}
}
