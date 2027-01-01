package main

import (
	"bytes"
	"testing"
	"time"
)

func TestReorderReserve(t *testing.T) {
	start := time.Unix(1, 0)
	for _, tc := range []struct {
		name                 string
		depth                float64
		order                []byte
		want                 []byte
		missing, late, reset uint64
	}{
		{"deep", 60, []byte{1, 5, 6, 7, 2, 4, 3}, []byte{1, 2, 3, 4, 5, 6, 7}, 0, 0, 0},
		{"low", 6, []byte{1, 3, 4, 2}, []byte{1, 0, 3, 4}, 1, 1, 0},
		{"jump", 40, []byte{1, 10, 2, 3, 4, 5, 6, 7, 8, 9}, []byte{1, 2, 3, 4, 5, 6, 7, 8, 9, 10}, 0, 0, 0},
		{"reset", 40, []byte{1, 10, 11, 12}, []byte{1, 10, 11, 12}, 0, 0, 1},
		{"late", 20, []byte{1, 4, 5, 6, 7, 8, 2, 3}, []byte{1, 0, 0, 4, 5, 6, 7, 8}, 2, 2, 0},
	} {
		t.Run(tc.name, func(t *testing.T) {
			var got trace
			p := playout{output: &got, queue: func() float64 { return tc.depth }}
			for i, id := range tc.order {
				var b [pcmBytes]byte
				b[0] = id
				now := start.Add(time.Duration(i) * time.Millisecond)
				p.drain(now)
				p.put(uint64(id), b[:], now)
			}
			p.drain(start.Add(14 * time.Millisecond))
			if !bytes.Equal(got.order, tc.want) || p.lost != tc.missing || p.late != tc.late || p.resets != tc.reset || !p.waiting.IsZero() {
				t.Fatal(got, p.lost, p.late, p.resets)
			}
		})
	}
}

func TestReorderSharedDeadline(t *testing.T) {
	var got trace
	p := playout{output: &got, queue: func() float64 { return 50 }}
	start := time.Unix(1, 0)
	put := func(id byte, dt int) {
		var b [pcmBytes]byte
		b[0] = id
		p.put(uint64(id), b[:], start.Add(time.Duration(dt)*time.Millisecond))
	}
	put(1, 0)
	put(3, 1)
	put(5, 2)
	put(2, 11)
	p.drain(start.Add(13 * time.Millisecond))
	if !bytes.Equal(got.order, []byte{1, 2, 3, 0, 5}) || p.reordered != 1 || p.lost != 1 || !p.due.IsZero() {
		t.Fatal("deadline extended", got)
	}
	p.reset()
	put(1, 20)
	for id := byte(3); id < 22; id++ {
		put(id, 21)
	}
	if p.lost != 2 || p.resets != 0 || p.next != 22 {
		t.Fatal("window overrun", got, p.lost, p.resets)
	}
}

func TestReorderParity(t *testing.T) {
	var got trace
	p := playout{output: &got, queue: func() float64 { return 60 }}
	start := time.Unix(1, 0)
	for _, id := range []byte{1, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17} {
		var b [pcmBytes]byte
		b[0] = id
		p.put(uint64(id), b[:], start)
	}
	var parity [pcmBytes]byte
	parity[0] = 1 ^ 2
	p.repair(2, parity[:], start.Add(8*time.Millisecond))
	if p.recovered != 1 || p.lost != 0 || p.next != 18 || got.order[1] != 2 {
		t.Fatal(got, p.recovered)
	}
}
