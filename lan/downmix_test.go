package main

import (
	"encoding/binary"
	"math"
	"testing"
	"time"
)

func TestDownmixRouting(t *testing.T) {
	for _, tc := range []struct {
		mask  uint32
		route string
	}{
		{0x3f, "LRCBlr"}, {0x60f, "LRCBlr"}, {0x63f, "LRCBlrlr"}, {0xff, "LRCBlrlr"},
		{0x33, "LRlr"}, {0xb, "LRB"}, {0x70f, "LRCBmlr"}, {0x24003, "LRrr"},
		{0, "LRCBlrlr"}, {3, "LRCBlr"}, {0, "LRlr"}, {0, "LRCBlrlrm"},
	} {
		n := len(tc.route)
		u := binary.LittleEndian
		var b [40]byte
		u.PutUint16(b[:], 0xfffe)
		u.PutUint16(b[2:], uint16(n))
		u.PutUint32(b[4:], 48000)
		u.PutUint16(b[12:], uint16(n*4))
		u.PutUint16(b[14:], 32)
		u.PutUint16(b[16:], 22)
		u.PutUint32(b[20:], tc.mask)
		u.PutUint16(b[24:], 3)
		f, ok := parseFormat(b[:])
		if !ok || f.mask != tc.mask {
			t.Fatal("mask parsing")
		}
		for j, r := range tc.route {
			want := map[rune][2]int16{'L': {8192, 0}, 'R': {0, 8192}, 'C': {5793, 5793}, 'B': {2048, 2048}, 'l': {5793, 0}, 'r': {0, 5793}, 'm': {4096, 4096}}[r]
			p := packetizer{format: f}
			data := make([]byte, frames*f.stride)
			for i := 0; i < frames; i++ {
				u.PutUint32(data[i*f.stride+j*4:], math.Float32bits(.25))
			}
			out := make(chan audioPacket, 1)
			p.feed(data, frames, time.Now(), out)
			if len(out) != 1 {
				t.Fatal("missing packet")
			}
			pkt := <-out
			for k := 0; k < pcmBytes; k += 4 {
				got := [2]int16{int16(u.Uint16(pkt.data[k:])), int16(u.Uint16(pkt.data[k+2:]))}
				if got != want {
					t.Fatalf("%x channel %d: %v want %v", tc.mask, j, got, want)
				}
			}
		}
	}
}

func TestDownmixGain(t *testing.T) {
	var m downmix
	m.configure(8, 0x63f)
	got := m.limit([2]float64{-90000, 45000})
	if math.Abs(got[0]+32767) > 1e-6 || got[1] != -got[0]/2 {
		t.Fatal(got)
	}
	for range 48000 {
		m.limit([2]float64{})
	}
	if m.gain < .9999 || m.gain > 1 {
		t.Fatal(m.gain)
	}
}

func TestDownmixResample(t *testing.T) {
	for _, rate := range []int{44100, 48000, 96000} {
		for _, width := range []int{2, 3, 4} {
			p := packetizer{format: format{8, rate, 8 * width, width, false, 0x63f}}
			data := make([]byte, p.stride*rate/50)
			for i := p.stride - 1; i < len(data); i += p.stride {
				data[i] = 0x20
			}
			out := make(chan audioPacket, 8)
			p.feed(data, rate/50, time.Now(), out)
			if len(out) != 4 {
				t.Fatal(rate, len(out))
			}
			<-out
			pkt := <-out
			for k := 0; k < pcmBytes; k += 4 {
				if binary.LittleEndian.Uint16(pkt.data[k:]) != 0 || binary.LittleEndian.Uint16(pkt.data[k+2:]) != 5793 {
					t.Fatal(rate, width, k)
				}
			}
		}
	}
}
