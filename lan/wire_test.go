package main

import (
	"bytes"
	"encoding/binary"
	"math"
	"net"
	"net/netip"
	"testing"
	"time"
)

func TestAuth(t *testing.T) {
	k := secret{1, 2, 3}
	pc := netip.MustParseAddrPort("192.168.1.2:50050")
	host := netip.MustParseAddrPort("192.168.1.3:48572")
	now := time.Now()
	tx := transmitter{key: k, id: fresh()}
	rx := receiver{key: k}
	ping := tx.probe()
	wrong := receiver{key: secret{4}}
	if wrong.reply(pc, ping, now) != nil || rx.reply(netip.MustParseAddrPort("8.8.8.8:12"), ping, now) != nil {
		t.Fatal("wrong key or routed address")
	}
	reply := rx.reply(pc, ping, now)
	if tx.live(now) || rx.confirmed {
		t.Fatal("premature authorization")
	}
	tx.probe()
	if tx.accept(host, reply, now) {
		t.Fatal("stale challenge")
	}
	reply = rx.reply(pc, tx.probe(), now)
	if !tx.accept(host, reply, now) || tx.accept(host, reply, now) {
		t.Fatal("invalid handshake")
	}
	tone := bytes.Repeat([]byte{55}, pcmBytes)
	b := tx.seal(tone)
	original := bytes.Clone(b)
	if bytes.Contains(b, tone[:64]) {
		t.Fatal("plaintext")
	}
	if _, _, ok := rx.open(host, b, now); ok {
		t.Fatal("wrong endpoint")
	}
	b[13] ^= 1
	if _, _, ok := rx.open(pc, b, now); ok {
		t.Fatal("tampered packet")
	}
	seq, p, ok := rx.open(pc, bytes.Clone(original), now)
	if !ok || seq != 1 || !bytes.Equal(p, tone) || !rx.confirmed {
		t.Fatal("audio mismatch")
	}
	if _, _, ok := rx.open(pc, original, now); ok {
		t.Fatal("replay")
	}
	a, z := tx.seal(tone), tx.seal(tone)
	for _, b = range [][]byte{z, a} {
		if _, _, ok := rx.open(pc, b, now); !ok {
			t.Fatal("reordering rejected")
		}
	}
	if tx.live(now.Add(lease)) || !rx.expire(now.Add(lease)) {
		t.Fatal("lease")
	}
	if !tx.accept(host, rx.reply(pc, tx.probe(), now), now) {
		t.Fatal("reconnect")
	}
	if _, _, ok := rx.open(pc, original, now); ok {
		t.Fatal("cross-session replay")
	}
	if _, _, ok := rx.open(pc, tx.seal(nil), now); !ok {
		t.Fatal("no heartbeat")
	}
}

type trace struct {
	order   []byte
	flushes int
}

func (s *trace) flush()        { s.flushes++ }
func (s *trace) push(b []byte) { s.order = append(s.order, b[0]) }
func TestOrder(t *testing.T) {
	var result trace
	p := playout{output: &result}
	now := time.Now()
	add := func(i uint64) { var b [pcmBytes]byte; b[0] = byte(i); p.put(i, b[:], now) }
	add(1)
	add(3)
	add(2)
	add(5)
	add(6)
	add(4)
	add(8)
	now = now.Add(6 * time.Millisecond)
	p.drain(now)
	add(1000)
	now = now.Add(time.Second)
	add(1001)
	if p.lost != 2 || p.late != 1 || result.flushes != 2 || !bytes.Equal(result.order, []byte{1, 2, 3, 0, 5, 6, 0, 8, 232, 233}) {
		t.Fatalf("%v", result)
	}
}
func TestMixFormat(t *testing.T) {
	var fmt [40]byte
	u := binary.LittleEndian
	u.PutUint16(fmt[:], 0xfffe)
	u.PutUint16(fmt[2:], 2)
	u.PutUint32(fmt[4:], 48000)
	u.PutUint16(fmt[12:], 8)
	u.PutUint16(fmt[14:], 32)
	u.PutUint16(fmt[16:], 22)
	u.PutUint16(fmt[24:], 3)
	for n := 0; n < 40; n++ {
		if _, ok := parseFormat(fmt[:n]); ok {
			t.Fatal("short format")
		}
	}
	f, ok := parseFormat(fmt[:])
	if !ok {
		t.Fatal("float format")
	}
	p := packetizer{format: f}
	var b [frames * 8]byte
	for i := 0; i < len(b); i += 8 {
		u.PutUint32(b[i:], math.Float32bits(-0.25))
		u.PutUint32(b[i+4:], math.Float32bits(.75))
	}
	out := make(chan audioPacket, 8)
	p.feed(b[:], frames, time.Now(), out)
	if len(out) != 1 {
		t.Fatal("packet size")
	}
	packet := <-out
	for i := 0; i < pcmBytes; i += 4 {
		if int16(u.Uint16(packet.data[i:])) != -8192 || u.Uint16(packet.data[i+2:]) != 24576 {
			t.Fatal("channels")
		}
	}
	for _, rate := range []int{44100, 48000, 96000} {
		p = packetizer{format: format{2, rate, 4, 2, false, 0}}
		p.feed(nil, rate/50, time.Now(), out)
		if len(out) != 4 {
			t.Fatal("rate conversion", rate)
		}
		for len(out) > 0 {
			if (<-out).data != [pcmBytes]byte{} {
				t.Fatal("silent")
			}
		}
	}
}
func FuzzPackets(f *testing.F) {
	f.Add([]byte("SQ2S"))
	f.Add(make([]byte, 28+pcmBytes))
	f.Add(make([]byte, 52))
	f.Fuzz(func(t *testing.T, b []byte) {
		k := secret{1}
		now := time.Now()
		addr := netip.MustParseAddrPort("127.0.0.1:4567")
		r := receiver{key: k, addr: addr, aead: audioKey(k, token{}, token{}), deadline: now.Add(time.Second)}
		r.reply(addr, b, now)
		r.open(addr, b, now)
		parseFormat(b)
	})
}

type packets [][]byte

func (p *packets) Close() error                                            { return nil }
func (p *packets) ReadFromUDPAddrPort([]byte) (int, netip.AddrPort, error) { panic("unused") }
func (p *packets) WriteToUDPAddrPort(b []byte, _ netip.AddrPort) (int, error) {
	*p = append(*p, bytes.Clone(b))
	return len(b), nil
}
func TestFEC(t *testing.T) {
	now := time.Now()
	addr := netip.MustParseAddrPort("127.0.0.1:5555")
	for _, order := range [][]int{{0, 1, 2, 4, 5}, {0, 1, 2, 3, 5}, {0, 1, 2, 5, 4}, {0, 1, 2, 5, 3}} {
		k := secret{23}
		tx := transmitter{key: k, id: fresh()}
		rx := receiver{key: k}
		if !tx.accept(addr, rx.reply(addr, tx.probe(), now), now) {
			t.Fatal("pair")
		}
		var packets packets
		for i := 1; i <= 4; i++ {
			var data [pcmBytes]byte
			data[0] = byte(i)
			tx.sendAudio(&packets, data)
		}
		var out trace
		p := playout{output: &out}
		for _, i := range order {
			b := bytes.Clone(packets[i])
			seq, data, ok := rx.open(addr, b, now)
			if !ok {
				t.Fatal("authentication")
			}
			if string(b[:4]) == parity {
				p.repair(seq, data, now)
			} else {
				p.put(seq, data, now)
			}
		}
		if p.recovered != 1 || p.lost != 0 || !bytes.Equal(out.order, []byte{1, 2, 3, 4}) {
			t.Fatalf("repair failure %v %v", order, out.order)
		}
		if _, _, ok := rx.open(addr, packets[5], now); ok {
			t.Fatal("replayed parity")
		}
	}
}

func TestShortSoundAndIdle(t *testing.T) {
	p := packetizer{format: format{1, 48000, 2, 2, false, 0}}
	now := time.Now()
	out := make(chan audioPacket, 16)
	p.feed([]byte{42, 0}, 1, now, out)
	p.idle(now.Add(40*time.Millisecond), out)
	if len(out) != 11 {
		t.Fatal("short sample swallowed", len(out))
	}
	first := <-out
	if first.data[0] != 42 || first.data[2] != 42 {
		t.Fatal("mono copy")
	}
	for len(out) > 0 {
		if (<-out).data != [pcmBytes]byte{} {
			t.Fatal("stale sound")
		}
	}
	p.feed(nil, 48000, now.Add(time.Second), out)
	if len(out) != 0 {
		t.Fatal("idle traffic")
	}
	p.feed([]byte{77, 0}, 1, now.Add(time.Second), out)
	p.idle(now.Add(2*time.Second), out)
	if len(out) != 11 || (<-out).data[0] != 77 {
		t.Fatal("restart")
	}
}

func TestConversionQuality(t *testing.T) {
	for _, rate := range []int{44100, 48000, 96000, 192000, 384000} {
		for _, hz := range []int{1000, 18000, 30000} {
			if hz*2 >= rate {
				continue
			}
			p := packetizer{format: format{1, rate, 2, 2, false, 0}}
			out := make(chan audioPacket, 32)
			b := make([]byte, rate/10*2)
			for i := 0; i < len(b)/2; i++ {
				binary.LittleEndian.PutUint16(b[2*i:], quantize(20000*math.Sin(2*math.Pi*float64(i*hz)/float64(rate))))
			}
			// Irregular boundaries exercise phase continuity across chunks.
			now := time.Now()
			for len(b) > 0 {
				n := min(137, len(b)/2)
				p.feed(b, n, now, out)
				b = b[n*2:]
			}
			// A completely suppressed tone may trigger the silence gate.
			if len(out) < 10 {
				t.Fatal("short conversion")
			}
			<-out
			var sum float64
			n := 0
			for len(out) > 0 {
				pkt := <-out
				for i := 0; i < pcmBytes; i += 4 {
					v := float64(int16(binary.LittleEndian.Uint16(pkt.data[i:])))
					sum += v * v
					n++
				}
			}
			ratio := math.Sqrt(2*sum/float64(n)) / 20000
			t.Logf("%d Hz → 48000, test tone %d Hz, gain %.6f", rate, hz, ratio)
			if hz < 20000 && math.Abs(1-ratio) > 0.01 || hz == 30000 && ratio > 0.001 {
				t.Fatal("unexpected passband or stopband")
			}
		}
	}
}

func TestDiscoveryRoutes(t *testing.T) {
	mask := net.CIDRMask(24, 32)
	addrs := []net.Addr{
		&net.IPNet{IP: net.IPv4(192, 168, 1, 2), Mask: mask},
		&net.IPNet{IP: net.IPv4(192, 168, 1, 8), Mask: mask},
		&net.IPNet{IP: net.IPv4(192, 168, 2, 3), Mask: mask},
		&net.IPNet{IP: net.IPv4(203, 0, 113, 9), Mask: mask},
	}
	got := broadcastTargets(addrs)
	if len(got) != 2 || got[0].String() != "192.168.1.255:48572" || got[1].String() != "192.168.2.255:48572" {
		t.Fatal(got)
	}
	host := netip.MustParseAddrPort("192.168.1.3:48572")
	expiry := time.Now()
	if directRetry(netip.AddrPort{}, expiry, expiry) || directRetry(host, expiry, expiry.Add(-time.Second)) ||
		!directRetry(host, expiry, expiry) || !directRetry(host, expiry, expiry.Add(time.Second)) ||
		directRetry(host, expiry, expiry.Add(2*time.Second)) {
		t.Fatal("retry timing")
	}
}
