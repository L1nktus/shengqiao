package main

import (
	"encoding/binary"
	"math/rand/v2"
	"testing"
	"time"
)

// Reproducible 10 ms capture batches, 5 ms datagrams, different callback
// cadences, independent clocks. No hardware clock, network or speaker.
func TestPlayoutPacing(t *testing.T) {
	for _, period := range []int{120, 128, 256, 480, 512, 1024} {
		for _, jitter := range []bool{false, true} {
			var d device
			if !d.start(0, 100, true, "") {
				t.Fatal("mock")
			}
			p := playout{output: d}
			start := time.Unix(1, 0)
			var pcm [pcmBytes]byte
			for i := 0; i < len(pcm); i += 2 {
				binary.LittleEndian.PutUint16(pcm[i:], 2000)
			}
			buf := make([]int16, period*2)
			rng := rand.New(rand.NewPCG(123, 456))
			var arrival, avg float64
			var seq uint64
			silent, n := 0, 0
			for clock := 0; clock < 48000*100; clock += period {
				now := start.Add(time.Duration(float64(clock) * 1e9 / 48000))
				for arrival <= float64(clock) {
					seq++
					p.put(seq, pcm[:], now)
					if seq%2 == 0 {
						arrival = float64(seq*frames) * 1.0001
						if jitter {
							arrival += rng.Float64() * 48 * 6
							if rng.IntN(150) == 0 {
								arrival += 7 * 48
							}
						}
					}
				}
				p.drain(now)
				d.render(buf)
				if clock > 48000 {
					avg += d.queue()
					n++
					for i := 0; i < len(buf); i += 2 {
						if buf[i] != 2000 {
							silent++
						}
					}
				}
			}
			d.close()
			t.Logf("callback %d jitter %t: mean input %.2f ms, missing %.2f ms", period, jitter, avg/float64(n), float64(silent)/48)
			if avg/float64(n) > 35 || silent > 0 {
				t.Fatal("unstable playout")
			}
		}
	}
}

// A notification shorter than one packet must play even if WASAPI returns
// no more data and a subsequent notification arrives after a long silence.
func TestNotificationPlayback(t *testing.T) {
	for _, rate := range []int{44100, 48000, 96000} {
		for _, period := range []int{120, 256, 512, 1024} {
			var d device
			if !d.start(0, 100, true, "") {
				t.Fatal("mock")
			}
			p := playout{output: d}
			source := packetizer{format: format{1, rate, 2, 2, false, 0}}
			packets := make(chan audioPacket, 16)
			now := time.Unix(1, 0)
			seq := uint64(0)
			dst := make([]int16, period*2)
			d.render(dst)
			for _, sample := range []int16{10000, -10000} {
				input := make([]byte, rate/500*2)
				for i := 0; i < len(input); i += 2 {
					binary.LittleEndian.PutUint16(input[i:], uint16(sample))
				}
				source.feed(input, rate/500, now, packets)
				now = now.Add(36 * time.Millisecond)
				source.idle(now, packets)
				for len(packets) > 0 {
					seq++
					packet := <-packets
					p.put(seq, packet.data[:], now)
				}
				count := 0
				for i := 0; i < 9600; i += period {
					d.render(dst)
					for j := 0; j < len(dst); j += 2 {
						if int(dst[j])*int(sample) > 50000000 {
							count++
						}
						if int(dst[j])*int(sample) < -50000000 {
							t.Fatal("stale audio")
						}
					}
				}
				if count < 90 || count > 102 {
					t.Fatalf("rate %d callback %d played %d frames, expected 96", rate, period, count)
				}
				now = now.Add(time.Second)
			}
			d.close()
		}
	}
}
