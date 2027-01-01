package main

import (
	"net"
	"os"
	"syscall"
	"testing"
	"time"
)

// Run alone with SQ_IDLE_TEST=1. CPU time covers the whole test process,
// including Go runtime threads. All UDP activity is confined to loopback.
func TestIdleBudget(t *testing.T) {
	if os.Getenv("SQ_IDLE_TEST") != "1" {
		t.Skip("optional quiet-process measurement")
	}
	conn, err := net.ListenUDP("udp4", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
	if err != nil {
		t.Fatal(err)
	}
	defer conn.Close()
	updates := make(chan status, 32)
	changes := make(chan control)
	done := make(chan struct{})
	go func() {
		defer close(done)
		runReceiver(conn, secret{3}, control{Device: 1, Volume: 90}, changes, true, func(s status) { updates <- s })
	}()
	if s := <-updates; s.OutputOpen || s.State != "waiting" {
		t.Fatal("unexpected startup", s)
	}
	cpu := func() time.Duration {
		var usage syscall.Rusage
		if err := syscall.Getrusage(syscall.RUSAGE_SELF, &usage); err != nil {
			t.Fatal(err)
		}
		return time.Duration(usage.Utime.Nano() + usage.Stime.Nano())
	}
	start := time.Now()
	before := cpu()
	time.Sleep(15 * time.Second)
	elapsed := time.Since(start)
	used := cpu() - before
	t.Logf("idle %s, process CPU %s, %.4f%% of one core, extra reports %d", elapsed, used, 100*float64(used)/float64(elapsed), len(updates))
	if len(updates) > 0 {
		t.Error("unexpected periodic status while idle")
	}
	close(changes)
	select {
	case <-done:
	case <-time.After(time.Second):
		t.Fatal("idle exit stalled")
	}
}
