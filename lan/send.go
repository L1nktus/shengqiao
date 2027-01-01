package main

import (
	"context"
	"net"
	"net/netip"
	"slices"
	"sync/atomic"
	"time"
)

// The Windows sender needs no listening service. It probes local IPv4
// broadcasts from an ephemeral socket and streams only to a verified reply.
func broadcasts() []netip.AddrPort {
	addrs, _ := net.InterfaceAddrs()
	return broadcastTargets(addrs)
}

func broadcastTargets(addrs []net.Addr) []netip.AddrPort {
	var out []netip.AddrPort
	for _, addr := range addrs {
		ipnet, ok := addr.(*net.IPNet)
		if !ok || len(ipnet.Mask) != 4 {
			continue
		}
		ip := ipnet.IP.To4()
		if ip == nil || !ip.IsPrivate() {
			continue
		}
		var bc [4]byte
		for i := range bc {
			bc[i] = ip[i] | ^ipnet.Mask[i]
		}
		a := netip.AddrFrom4(bc)
		target := netip.AddrPortFrom(a, port)
		if a.IsPrivate() && !slices.Contains(out, target) {
			out = append(out, target)
		}
	}
	return out
}

type audioPacket struct {
	data [pcmBytes]byte
	at   time.Time
}
type captureFunc func(context.Context, chan<- audioPacket, *atomic.Bool)
type result struct {
	addr netip.AddrPort
	b    []byte
}

type datagrams interface {
	Close() error
	WriteToUDPAddrPort([]byte, netip.AddrPort) (int, error)
	ReadFromUDPAddrPort([]byte) (int, netip.AddrPort, error)
}

// With multiple adapters the OS may pick different source addresses for
// discovery and audio. On the first two ticks after expiry try the verified
// Mac directly, so discovery can use the same route as subsequent audio.
// Then fall back to broadcast if the Mac has moved. No lease is extended here.
func directRetry(dest netip.AddrPort, expires, now time.Time) bool {
	return dest.IsValid() && !now.Before(expires) && now.Sub(expires) < 2*time.Second
}

func runSender(ctx context.Context, conn datagrams, key secret, discover func() []netip.AddrPort, capture captureFunc, notify func(string)) {
	defer conn.Close()
	t := transmitter{key: key, id: fresh()}
	answers := make(chan result, 8)
	go func() {
		var buf [128]byte
		for {
			n, a, err := conn.ReadFromUDPAddrPort(buf[:])
			if err != nil {
				// A remote Windows port can be closed between probes.
				if ctx.Err() != nil {
					return
				}
				time.Sleep(200 * time.Millisecond)
				continue
			}
			if n != 84 {
				continue
			}
			select {
			case answers <- result{a, append([]byte(nil), buf[:n]...)}:
			default:
			}
		}
	}()
	tick := time.NewTicker(time.Second)
	defer tick.Stop()
	var active atomic.Bool
	var cancel context.CancelFunc
	var done chan struct{}
	var audio chan audioPacket
	stop := func() {
		if cancel != nil {
			cancel()
			<-done
			audio = nil
			cancel = nil
			active.Store(false)
		}
	}
	defer stop()
	var last time.Time
	probe := func() {
		b := t.probe()
		if t.live(time.Now()) {
			conn.WriteToUDPAddrPort(b, t.dest)
			return
		}
		stop()
		notify("等待 Mac")
		if directRetry(t.dest, t.expires, time.Now()) {
			conn.WriteToUDPAddrPort(b, t.dest)
			return
		}
		for _, a := range discover() {
			conn.WriteToUDPAddrPort(b, a)
		}
	}
	probe()
	for {
		select {
		case <-ctx.Done():
			return
		case <-tick.C:
			probe()
		case a := <-answers:
			now := time.Now()
			previous := t.remote
			if !t.accept(a.addr, a.b, now) {
				continue
			}
			if t.remote != previous || now.Sub(last) > 200*time.Millisecond {
				conn.WriteToUDPAddrPort(t.seal(nil), t.dest)
			}
			if cancel != nil {
				select {
				case <-done:
					stop()
				default:
				}
			}
			if cancel == nil {
				audio, done, cancel = startCapture(ctx, capture, &active)
			}
			if active.Load() {
				notify("已连接 · 系统声音")
			} else {
				notify("已连接 · 等待播放设备")
			}
		case packet := <-audio:
			now := time.Now()
			if t.live(now) && now.Sub(packet.at) < 60*time.Millisecond {
				t.sendAudio(conn, packet.data)
				last = now
			}
		}
	}
}

func startCapture(parent context.Context, capture captureFunc, active *atomic.Bool) (chan audioPacket, chan struct{}, context.CancelFunc) {
	ctx, cancel := context.WithCancel(parent)
	audio := make(chan audioPacket, 12)
	done := make(chan struct{})
	go func() { defer close(done); capture(ctx, audio, active) }()
	return audio, done, cancel
}
