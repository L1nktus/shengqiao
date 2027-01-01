package main

import (
	"testing"
	"time"
)

func TestSlowOutputHold(t *testing.T) {
	for _, test := range []struct {
		opened      bool
		ms, seconds int
	}{
		{false, 0, 3}, {false, 500, 3}, {true, 0, 3}, {true, 159, 3},
		{true, 160, 16}, {true, 530, 16}, {true, 5000, 16},
	} {
		if got := outputHold(test.opened, test.ms); got != time.Duration(test.seconds)*time.Second {
			t.Fatalf("opened=%t start=%d ms hold=%s", test.opened, test.ms, got)
		}
	}
}

func TestWarmDeviceStartsClean(t *testing.T) {
	var d device
	if !d.start(0, 100, true, "") {
		t.Fatal("mock init")
	}
	defer d.close()
	p := playout{output: d}
	var a, b [pcmBytes]byte
	for i := 0; i < pcmBytes; i += 2 {
		a[i+1] = 20
		b[i+1] = 240
	}
	start := time.Unix(1, 0)
	for seq := uint64(1); seq <= 8; seq++ {
		p.put(seq, a[:], start)
	}
	p.put(10, a[:], start)
	clock := ingressClock{last: 1}
	if resumeAfterIdle(&p, &clock, start.Add(2999*time.Millisecond), start) ||
		d.queue() == 0 || p.waiting.IsZero() || clock.last == 0 {
		t.Fatal("reset during short pause")
	}
	now := start.Add(8 * time.Second)
	if !resumeAfterIdle(&p, &clock, now, start) || d.queue() != 0 || !p.waiting.IsZero() ||
		p.next != 0 || clock.last != 0 || p.received != 9 {
		t.Fatal("stale input or lost totals")
	}
	for seq := uint64(18); seq <= 25; seq++ {
		p.put(seq, b[:], now)
	}
	var buf [240]int16
	if !d.render(buf[:]) || p.received != 17 || p.lost != 0 || p.resets != 0 || p.longGaps != 0 {
		t.Fatal("wrong accounting after warm start")
	}
	for _, v := range buf {
		if v != -4096 {
			t.Fatal("old or missing sample", v)
		}
	}
}
