package main

import (
	"bufio"
	"encoding/base64"
	"encoding/json"
	"fmt"
	"net"
	"os"
	"time"
)

type control struct {
	Key    string
	UID    string
	Device int
	Volume int
}

const idleOutputTimeout = 3 * time.Second

// An output taking at least one full input queue to start can discard
// the beginning of each short sound. Reuse only this already-open device
// across short pauses. Failed starts retain the usual retry and timeout.
func outputHold(opened bool, openMs int) time.Duration {
	if opened && openMs >= 160 {
		return 16 * time.Second
	}
	return idleOutputTimeout
}

// A warm device does not imply that the previous stream is still current.
// Reset on the first audible packet after an otherwise idle interval.
func resumeAfterIdle(p *playout, clock *ingressClock, now, lastSound time.Time) bool {
	if lastSound.IsZero() || now.Sub(lastSound) < idleOutputTimeout {
		return false
	}
	p.reset()
	clock.last = 0
	return true
}

type status struct {
	IngressTiming                                    bool
	IngressGapMs, ReadWaitMs, OpenMs                 int
	Reordered, LongGaps, TrimmedMs                   uint64
	OutputOpen                                       bool
	Stalls, ConcealedMs, UnfilledMs, GoalMs, Gaps    uint64
	MaxGapMs                                         int
	State                                            string
	Queue                                            float64
	Received, Lost, Patched, Late, Resets, Recovered uint64
}

func main() {
	changes := make(chan control, 8)
	go func() {
		defer close(changes)
		scan := bufio.NewScanner(os.Stdin)
		for scan.Scan() {
			var c control
			if json.Unmarshal(scan.Bytes(), &c) != nil || c.Volume < 0 || c.Volume > 100 || c.Device < 0 {
				return
			}
			changes <- c
		}
	}()
	cfg, ok := <-changes
	if !ok {
		return
	}
	key, err := base64.StdEncoding.DecodeString(cfg.Key)
	if err != nil || len(key) != 32 {
		return
	}
	conn, err := net.ListenUDP("udp4", &net.UDPAddr{Port: port})
	if err != nil {
		fmt.Println(`{"State":"busy"}`)
		return
	}
	defer conn.Close()
	runReceiver(conn, secret(key), cfg, changes, false, func(v status) { _ = json.NewEncoder(os.Stdout).Encode(v) })
}

// All network, queue producer and output lifecycle operations run on one
// goroutine. The hardware callback consumes samples independently in C.
func runReceiver(conn *net.UDPConn, key secret, cfg control, changes <-chan control, mock bool, report func(status)) {
	var out device
	defer out.close()
	p := playout{output: out, onGap: out.risk, queue: out.queue}
	clock := enableIngress(conn)
	var oob [64]byte
	var openMs int
	r := receiver{key: key}
	opened := false
	var totals [3]uint64
	var trimmed uint64
	var lastCalls uint32
	var lastCheck, retry, nextReport, lastSound time.Time
	var buf [1500]byte
	stop := func() {
		if opened {
			m := out.metrics()
			for i := range totals {
				totals[i] += m[i]
			}
			trimmed += out.trimmed()
			out.close()
			opened = false
		}
		p.reset()
		clock.last = 0
		openMs = 0
		lastSound = time.Time{}
		nextReport = time.Time{}
		retry = time.Time{}
	}
	openOutput := func(now time.Time) {
		if r.confirmed && !opened && cfg.Device != 0 && !now.Before(retry) {
			opened = out.start(cfg.Device, cfg.Volume, mock, cfg.UID)
			lastCheck = time.Now()
			openMs = int(lastCheck.Sub(now).Milliseconds())
			lastCalls = out.calls()
			if !opened {
				retry = now.Add(2 * time.Second)
			} else {
				retry = time.Time{}
			}
			nextReport = time.Time{}
		}
	}
	// Let the socket sleep until a datagram, a route change, or a health
	// report. A control message interrupts the pending read immediately.
	pending := make(chan control, 8)
	done := make(chan struct{})
	defer close(done)
	go func() {
		for {
			select {
			case <-done:
				return
			case c, ok := <-changes:
				if !ok {
					conn.Close()
					return
				}
				select {
				case pending <- c:
					conn.SetReadDeadline(time.Now())
				case <-done:
					return
				}
			}
		}
	}()
	for {
		now := time.Now()
		if r.expire(now) {
			stop()
			nextReport = time.Time{}
			// Keep cumulative counters across reconnects within this process.
		}
		idleLimit := outputHold(opened, openMs)
		if (opened || !retry.IsZero()) && now.Sub(lastSound) >= idleLimit {
			stop()
		}
		if opened && !mock && now.Sub(lastCheck) > 2*time.Second {
			if out.calls() == lastCalls || !out.matches(cfg.UID) {
				stop()
			}
			lastCheck = now
			lastCalls = out.calls()
		}
		if !p.waiting.IsZero() {
			p.drain(now)
		}
		if !now.Before(nextReport) {
			m := out.metrics()
			v := status{
				IngressTiming: clock.nsPerTick > 0, IngressGapMs: clock.maxGap, ReadWaitMs: clock.maxWait, OpenMs: openMs,
				Reordered: p.reordered, LongGaps: p.longGaps, TrimmedMs: (trimmed + out.trimmed()) / 48,
				Stalls: totals[0] + m[0], ConcealedMs: (totals[1] + m[1]) / 48, UnfilledMs: (totals[2] + m[2]) / 48,
				GoalMs: m[3], Gaps: p.gaps, MaxGapMs: p.maxGapMs,
				OutputOpen: opened, State: "waiting", Queue: out.queue(), Received: p.received,
				Lost: p.lost, Patched: p.patched, Late: p.late, Resets: p.resets, Recovered: p.recovered,
			}
			switch {
			case cfg.Device == 0:
				v.State = "missing"
			case !r.confirmed:
			case !opened && !retry.IsZero() && now.Sub(lastSound) < idleOutputTimeout:
				v.State = "output"
			case now.Sub(p.last) < 750*time.Millisecond:
				v.State = "playing"
			default:
				v.State = "connected"
			}
			report(v)
			p.maxGapMs = 0
			clock.maxGap, clock.maxWait = 0, 0
			interval := 30 * time.Second
			if opened || !retry.IsZero() {
				interval = time.Second
			}
			nextReport = now.Add(interval)
		}
		deadline := nextReport
		if r.aead != nil && r.deadline.Before(deadline) {
			deadline = r.deadline
		}
		if opened && lastSound.Add(idleLimit).Before(deadline) {
			deadline = lastSound.Add(idleLimit)
		}
		if !p.waiting.IsZero() && p.due.Before(deadline) {
			deadline = p.due
		}
		// Set deadline before checking pending to avoid losing a control
		// wakeup between checking the channel and entering ReadFromUDP.
		conn.SetReadDeadline(deadline)
		select {
		case c := <-pending:
			if c.Device != cfg.Device || c.UID != cfg.UID {
				stop()
			}
			cfg = c
			out.volume(cfg.Volume)
			nextReport = time.Time{}
			continue
		default:
		}
		n, controlLen, _, addr, err := conn.ReadMsgUDPAddrPort(buf[:], oob[:])
		if err != nil {
			if e, ok := err.(net.Error); ok && e.Timeout() {
				continue
			}
			return
		}
		now = time.Now()
		packet := buf[:n]
		if b := r.reply(addr, packet, now); b != nil {
			conn.WriteToUDPAddrPort(b, addr)
			continue
		}
		was := r.confirmed
		seq, pcm, ok := r.open(addr, packet, now)
		if !ok {
			continue
		}
		if !was {
			nextReport = time.Time{}
		}
		var readTicks uint64
		if controlLen > 0 && len(pcm) == pcmBytes && string(packet[:4]) == stream {
			readTicks = machTicks()
		}
		// Authenticated heartbeats, parity and digital silence cannot start
		// the audio unit. Keep the first non-silent PCM packet for playout.
		if len(pcm) == pcmBytes && string(packet[:4]) == stream && [pcmBytes]byte(pcm) != [pcmBytes]byte{} {
			if opened && resumeAfterIdle(&p, &clock, now, lastSound) {
				nextReport = time.Time{}
			}
			lastSound = now
			if !opened {
				openOutput(now)
				// Opening CoreAudio can block for longer than an entire batch.
				// Do not train the jitter buffer on this cold-start cost.
				if opened {
					now = lastCheck
					lastSound = now
				}
			}
		}
		if len(pcm) == pcmBytes && opened {
			if string(packet[:4]) == parity {
				p.repair(seq, pcm, now)
			} else {
				if controlLen > 0 {
					clock.record(oob[:controlLen], readTicks, p.tailQuiet)
				} else {
					clock.last = 0
				}
				p.put(seq, pcm, now)
			}
		}
	}
}
