package main

import (
	"bytes"
	"context"
	"encoding/binary"
	"net"
	"net/netip"
	"os"
	"os/exec"
	"strconv"
	"sync/atomic"
	"testing"
	"time"
)

func TestSyntheticMix(t *testing.T) {
	var d device
	if !d.start(0, 100, true, "") {
		t.Fatal("mock init")
	}
	defer d.close()
	var pcm [pcmBytes]byte
	for i := 0; i < pcmBytes; i += 4 {
		binary.LittleEndian.PutUint16(pcm[i:], 6000)
		binary.LittleEndian.PutUint16(pcm[i+2:], 2000)
	}
	for _, n := range []int{120, 128, 256, 480, 512} {
		d.flush()
		for i := 0; i < 7; i++ {
			d.push(pcm[:])
		}
		dst := make([]int16, 2*n)
		d.volume(50)
		if !d.render(dst) {
			t.Fatal("render error")
		}
		for i := 0; i < len(dst); i += 2 {
			if dst[i] != 3000 || dst[i+1] != 1000 {
				t.Fatal("volume/stereo", i, n, dst[i])
			}
		}
		d.flush()
		d.render(dst)
		for _, v := range dst {
			if v != 0 {
				t.Fatal("stale audio")
			}
		}
	}
}
func TestLoopback(t *testing.T) {
	listen := func() *net.UDPConn {
		c, err := net.ListenUDP("udp4", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
		if err != nil {
			t.Fatal(err)
		}
		return c
	}
	rx, tx := listen(), listen()
	defer rx.Close()
	dst := rx.LocalAddr().(*net.UDPAddr).AddrPort()
	key := secret{42}
	changes := make(chan control, 8)
	updates := make(chan status, 16)
	finished := make(chan struct{})
	go func() {
		defer close(finished)
		runReceiver(rx, key, control{Device: 1, Volume: 80}, changes, true, func(s status) { updates <- s })
	}()
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	senderDone := make(chan struct{})
	var running, audible atomic.Bool
	go func() {
		defer close(senderDone)
		runSender(ctx, tx, key, func() []netip.AddrPort { return []netip.AddrPort{dst} }, func(ctx context.Context, c chan<- audioPacket, active *atomic.Bool) {
			running.Store(true)
			active.Store(true)
			defer running.Store(false)
			tick := time.NewTicker(5 * time.Millisecond)
			defer tick.Stop()
			for {
				select {
				case <-ctx.Done():
					return
				case now := <-tick.C:
					var x audioPacket
					x.at = now
					if audible.Load() {
						x.data[0] = 77
					}
					select {
					case c <- x:
					case <-ctx.Done():
						return
					}
				}
			}
		}, func(string) {})
	}()
	wait := func(state string) status {
		timer := time.NewTimer(7 * time.Second)
		defer timer.Stop()
		for {
			select {
			case s := <-updates:
				if s.State == state {
					return s
				}
			case <-timer.C:
				t.Fatalf("timeout: %s", state)
			}
		}
	}
	if s := wait("connected"); s.OutputOpen || s.Received != 0 {
		t.Fatal("handshake activated speakers")
	}
	time.Sleep(150 * time.Millisecond)
	audible.Store(true)
	s := wait("playing")
	if !running.Load() || !s.OutputOpen || s.Received == 0 {
		t.Fatal("capture not running")
	}
	changes <- control{Device: 0, Volume: 60}
	wait("missing")
	changes <- control{Device: 2, Volume: 60}
	wait("playing")
	audible.Store(false)
	idle := wait("connected")
	if idle.OutputOpen || !running.Load() {
		t.Fatal("continuous zero PCM should release the output but keep the session")
	}
	audible.Store(true)
	if s := wait("playing"); !s.OutputOpen || s.Received <= idle.Received {
		t.Fatal("did not resume on sound")
	}
	cancel()
	<-senderDone
	if running.Load() {
		t.Fatal("capture did not exit")
	}
	if s := wait("waiting"); s.OutputOpen {
		t.Fatal("output still active after disconnect")
	}
	// The idle read can sleep for 30 s. A route change must wake it at once.
	changes <- control{Device: 0, Volume: 60}
	select {
	case s := <-updates:
		if s.State != "missing" {
			t.Fatal("idle route", s.State)
		}
	case <-time.After(time.Second):
		t.Fatal("missed route wakeup")
	}
	close(changes)
	select {
	case <-finished:
	case <-time.After(time.Second):
		t.Fatal("receiver stuck")
	}
}

// Optional Windows interoperability test. Uses only private loopback
// sockets, a synthetic test secret, a test bottle and a mock rendering unit.
func TestCrossPlatform(t *testing.T) {
	wine := os.Getenv("SQ_TEST_WINE")
	if wine == "" {
		t.Skip("no Windows test environment selected")
	}
	conn, err := net.ListenUDP("udp4", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
	if err != nil {
		t.Fatal(err)
	}
	defer conn.Close()
	ctx, cancel := context.WithTimeout(context.Background(), 45*time.Second)
	defer cancel()
	cmd := exec.CommandContext(ctx, wine, "--bottle", os.Getenv("SQ_TEST_BOTTLE"), os.Getenv("SQ_TEST_EXE"), "-test.v", "-test.timeout=30s", "-interop-port="+strconv.Itoa(conn.LocalAddr().(*net.UDPAddr).Port))
	var output bytes.Buffer
	cmd.Stdout = &output
	cmd.Stderr = &output
	if err := cmd.Start(); err != nil {
		t.Fatal(err)
	}
	done := make(chan error, 1)
	go func() { done <- cmd.Wait() }()
	var out device
	if !out.start(0, 50, true, "") {
		t.Fatal("cannot open simulated renderer")
	}
	defer out.close()
	var packet [1200]byte
	r := receiver{key: secret{117, 38}}
	p := playout{output: out}
	var skipUntil time.Time
	var totals [2]int
	round := 0
	for {
		select {
		case err := <-done:
			if err != nil {
				t.Fatal(err, output.String())
			}
			t.Log("verified frames before and after simulated outage", totals)
			if totals[0] < 12000 || totals[1] < 12000 {
				t.Fatal("insufficient audio")
			}
			return
		default:
		}
		conn.SetReadDeadline(time.Now().Add(time.Millisecond * 250))
		n, addr, err := conn.ReadFromUDPAddrPort(packet[:])
		now := time.Now()
		if err != nil || now.Before(skipUntil) {
			continue
		}
		if answer := r.reply(addr, packet[:n], now); answer != nil {
			conn.WriteToUDPAddrPort(answer, addr)
			continue
		}
		seq, pcm, ok := r.open(addr, packet[:n], now)
		if !ok || len(pcm) != pcmBytes {
			continue
		}
		if string(packet[:4]) == parity {
			p.repair(seq, pcm, now)
			continue
		}
		p.put(seq, pcm, now)
		if out.queue() >= 20 {
			var dst [480]int16
			if !out.render(dst[:]) {
				t.Fatal("mock render failed")
			}
			for i := 0; i < len(dst); i += 2 {
				if dst[i] != 8192 || dst[i+1] != -4096 {
					t.Fatalf("invalid stereo PCM at index %d", i)
				}
				totals[round]++
			}
		}
		if round == 0 && totals[0] >= 24000 {
			round++
			skipUntil = now.Add(5100 * time.Millisecond)
			r = receiver{key: r.key}
			p.reset()
		}
	}
}
