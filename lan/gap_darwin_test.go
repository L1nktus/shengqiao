package main

import (
	"encoding/binary"
	"math"
	"testing"
	"time"
)

// The sender emits two 5 ms packets per 10 ms capture. Delay batches
// without dropping/reordering packets, then release all of them at once.
// Measure near-silent 1 ms windows, not just exact zeros. Identical two-
// channel harmonic test audio at all start phases. Never open hardware.
func TestDeliveryGaps(t *testing.T) {
	const period = 512
	var tone [4800 * 4]byte
	for i := 0; i < 4800; i++ {
		wt := 2 * math.Pi * float64(i) / 48000
		left := 11000*math.Sin(220*wt) + 3000*math.Sin(660*wt)
		right := 9000*math.Cos(330*wt) + 2000*math.Sin(990*wt)
		binary.LittleEndian.PutUint16(tone[i*4:], quantize(left))
		binary.LittleEndian.PutUint16(tone[i*4+2:], quantize(right))
	}
	for _, gap := range []int{0, 40, 50, 60, 100, -1} {
		var total, worst, affected, resets int
		for phase := 0; phase < 16; phase++ {
			var d device
			if !d.start(0, 100, true, "") {
				t.Fatal("mock")
			}
			p := playout{output: d, onGap: d.risk}
			start := time.Unix(1, 0)
			const boundary = 60 * 48000
			end := boundary + 48000
			// -1 approximates the observed *cluster* of 5 delayed batches.
			schedule := [][2]int{{60, gap}}
			if gap == -1 {
				schedule = [][2]int{{60, 50}, {61, 60}, {73, 40}, {77, 40}, {85, 100}}
				end = 86 * 48000
			}
			next := 480
			quiet, count, peak := 0, 0, 0
			var dst [period * 2]int16
			for clock := phase * period / 16; clock < end; clock += period {
				for next <= clock {
					arrival := next
					for _, evt := range schedule {
						from := evt[0] * 48000
						release := from + evt[1]*48
						if next > from && next < release {
							arrival = release
						}
					}
					if arrival > clock {
						break
					}
					for part := 0; part < 2; part++ {
						pos := (next - 480 + part*240) % 4800 * 4
						seq := uint64(next/240 + part - 1)
						p.put(seq, tone[pos:pos+pcmBytes], start.Add(time.Duration(arrival)*time.Second/48000))
					}
					next += 480
				}
				if !d.render(dst[:]) {
					t.Fatal("render")
				}
				if clock < boundary {
					continue
				}
				for i := 0; i < len(dst); i += 2 {
					peak = max(peak, int(math.Abs(float64(dst[i]))), int(math.Abs(float64(dst[i+1]))))
					count++
					if count == 48 {
						if peak < 500 {
							quiet++
						}
						count, peak = 0, 0
					}
				}
			}
			if phase == 0 {
				t.Logf("gap %d metrics [stalls predictedFrames unfilledFrames goalMs] %v", gap, d.metrics())
			}
			d.close()
			resets += int(p.resets)
			total += quiet
			if quiet > 0 {
				affected++
			}
			worst = max(worst, quiet)
		}
		if resets > 0 || (gap <= 50 && affected != 0) || (gap == 60 && worst > 6) || (gap == 100 && worst > 46) {
			t.Errorf("gap %d: affected=%d worst=%d resets=%d", gap, affected, worst, resets)
		}
		t.Logf("delivery gap %d ms, phases with quiet windows %d/16, mean %.2f ms, worst %d ms, resets %d", gap, affected, float64(total)/16, worst, resets)
	}
}

// No old audio may reappear after a reset, an intentional silence, a mute,
// or a switch of device. Noise must fade faster than periodic content.
func TestBridgeBoundaries(t *testing.T) {
	for _, kind := range []string{"tone", "mute", "flush", "noise", "silence"} {
		var d device
		if !d.start(0, 100, true, "") {
			t.Fatal("mock")
		}
		var b [pcmBytes]byte
		seed := uint32(55)
		for n := 0; n < 12; n++ {
			for i := 0; i < frames; i++ {
				seed = 1664525*seed + 1013904223
				v := int16(10000)
				if kind == "noise" {
					v = int16(seed >> 16)
				}
				if kind == "silence" && n >= 10 {
					v = 0
				}
				binary.LittleEndian.PutUint16(b[i*4:], uint16(v))
			}
			d.push(b[:])
		}
		var dst [240]int16
		for j := 0; j < 55; j++ {
			if j == 25 {
				if kind == "mute" {
					d.volume(0)
				}
				if kind == "flush" {
					d.flush()
				}
			}
			if !d.render(dst[:]) {
				t.Fatal("mock render")
			}
			for i := 0; i < len(dst); i += 2 {
				if dst[i+1] != 0 {
					t.Fatal("stereo leak")
				}
				if (j >= 42 || (j >= 25 && kind != "tone" && kind != "noise") || (j >= 28 && kind == "noise")) && dst[i] != 0 {
					t.Fatal("stale sample", kind, j)
				}
			}
		}
		m := d.metrics()
		if kind == "silence" && (m[0] != 0 || m[1] != 0) {
			t.Fatal("treated idle as loss", m)
		}
		if kind == "tone" && (m[0] != 1 || m[1] != 42*48 || m[2] == 0) {
			t.Fatal("unexpected accounting", m)
		}
		if kind == "noise" && m[1] > 8*48 {
			t.Fatal("sustained noise", m)
		}
		d.close()
	}
}
