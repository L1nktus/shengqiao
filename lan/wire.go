// Private, single-peer LAN transport. Both directions must prove possession
// of the exported random key. Audio keys change when either endpoint restarts.
package main

import (
	"crypto/aes"
	"crypto/cipher"
	"crypto/hmac"
	"crypto/rand"
	"crypto/sha256"
	"encoding/binary"
	"net/netip"
	"time"
)

const (
	port     = 48572
	frames   = 240 // 5 ms at 48 kHz, 960 bytes well below a normal LAN MTU
	pcmBytes = frames * 4
	lease    = 4 * time.Second
	hello    = "SQ2H"
	answer   = "SQ2A"
	stream   = "SQ2S"
	parity   = "SQ2P"
)

type secret [32]byte
type token [16]byte

func fresh() (n token)              { rand.Read(n[:]); return }
func mac(k secret, b []byte) []byte { h := hmac.New(sha256.New, k[:]); h.Write(b); return h.Sum(nil) }
func sign(k secret, kind string, parts ...token) []byte {
	b := []byte(kind)
	for _, p := range parts {
		b = append(b, p[:]...)
	}
	return append(b, mac(k, b)...)
}
func authentic(k secret, b []byte, kind string, count int) bool {
	if len(b) != 4+count*16+32 || string(b[:4]) != kind {
		return false
	}
	i := len(b) - 32
	return hmac.Equal(mac(k, b[:i]), b[i:])
}
func audioKey(k secret, pc, receiver token) cipher.AEAD {
	context := append([]byte("SQ2 audio key"), pc[:]...)
	block, err := aes.NewCipher(mac(k, append(context, receiver[:]...)))
	if err != nil {
		panic(err)
	}
	g, err := cipher.NewGCM(block)
	if err != nil {
		panic(err)
	}
	return g
}
func local(a netip.Addr) bool {
	return a.Is4() && (a.IsPrivate() || a.IsLoopback() || a.IsLinkLocalUnicast())
}

// Per-process sender nonce. Sequence never rewinds within a process, even
// after a network outage. Only a reply to the current probe can renew a lease.
type transmitter struct {
	key                   secret
	id, challenge, remote token
	pending               bool
	dest                  netip.AddrPort
	expires               time.Time
	aead                  cipher.AEAD
	seq                   uint64
	previous              [pcmBytes]byte
	paired                bool
}

func (t *transmitter) probe() []byte {
	t.challenge = fresh()
	t.pending = true
	return sign(t.key, hello, t.id, t.challenge)
}
func (t *transmitter) live(now time.Time) bool { return t.aead != nil && now.Before(t.expires) }
func (t *transmitter) accept(addr netip.AddrPort, b []byte, now time.Time) bool {
	if !local(addr.Addr()) || !t.pending || !authentic(t.key, b, answer, 3) || token(b[4:20]) != t.id || token(b[20:36]) != t.challenge {
		return false
	}
	if t.live(now) && t.dest != addr {
		return false
	}
	remote := token(b[36:52])
	if remote != t.remote || t.aead == nil {
		t.aead = audioKey(t.key, t.id, remote)
		t.remote = remote
		t.paired = false
	}
	t.dest = addr
	t.pending = false
	t.expires = now.Add(lease)
	return true
}

// Header is also the GCM nonce. Even keepalives carry a fresh counter.
func (t *transmitter) seal(pcm []byte) []byte {
	t.seq++
	if len(pcm) == 0 {
		t.paired = false
	}
	return t.encrypt(stream, pcm)
}
func (t *transmitter) encrypt(kind string, pcm []byte) []byte {
	var n [12]byte
	copy(n[:], kind)
	binary.BigEndian.PutUint64(n[4:], t.seq)
	return t.aead.Seal(n[:], n[:], pcm, nil)
}

// XOR two consecutive PCM packets before encryption. The parity packet
// has a distinct nonce prefix and the sequence of the second packet.
// Neither original packet waits for the other before going on the wire.
func (t *transmitter) sendAudio(conn datagrams, pcm [pcmBytes]byte) {
	conn.WriteToUDPAddrPort(t.seal(pcm[:]), t.dest)
	if !t.paired {
		t.previous = pcm
		t.paired = true
		return
	}
	for i := range pcm {
		pcm[i] ^= t.previous[i]
	}
	conn.WriteToUDPAddrPort(t.encrypt(parity, pcm[:]), t.dest)
	t.paired = false
}

type replayWindow struct{ newest, seen uint64 }

func (w *replayWindow) accept(seq uint64) bool {
	return seq != 0 && (seq > w.newest || (w.newest-seq < 64 && w.seen&(1<<(w.newest-seq)) == 0))
}
func (w *replayWindow) mark(seq uint64) {
	if seq > w.newest {
		w.seen <<= seq - w.newest
		w.newest = seq
	}
	w.seen |= 1 << (w.newest - seq)
}

type receiver struct {
	key           secret
	addr          netip.AddrPort
	id, salt      token
	aead          cipher.AEAD
	deadline      time.Time
	audio, repair replayWindow
	confirmed     bool
}

func (r *receiver) expire(now time.Time) bool {
	if r.aead == nil || now.Before(r.deadline) {
		return false
	}
	was := r.confirmed
	*r = receiver{key: r.key}
	return was
}
func (r *receiver) reply(addr netip.AddrPort, b []byte, now time.Time) []byte {
	if !local(addr.Addr()) || !authentic(r.key, b, hello, 2) {
		return nil
	}
	id := token(b[4:20])
	if r.aead == nil {
		r.id = id
		r.addr = addr
		r.salt = fresh()
		r.aead = audioKey(r.key, id, r.salt)
		r.deadline = now.Add(lease)
	}
	if addr != r.addr || r.id != id {
		return nil
	}
	return sign(r.key, answer, id, token(b[20:36]), r.salt)
}
func (r *receiver) open(addr netip.AddrPort, b []byte, now time.Time) (uint64, []byte, bool) {
	if r.aead == nil || !now.Before(r.deadline) || addr != r.addr || (len(b) != 28 && len(b) != 28+pcmBytes) {
		return 0, nil, false
	}
	window := &r.audio
	switch string(b[:4]) {
	case parity:
		if len(b) != 28+pcmBytes || !r.confirmed {
			return 0, nil, false
		}
		window = &r.repair
	case stream:
	default:
		return 0, nil, false
	}
	seq := binary.BigEndian.Uint64(b[4:12])
	if !window.accept(seq) {
		return 0, nil, false
	}
	data, err := r.aead.Open(b[12:12], b[:12], b[12:], nil)
	if err != nil {
		return 0, nil, false
	}
	window.mark(seq)
	if window == &r.repair {
		return seq, data, true
	}
	r.deadline = now.Add(lease)
	r.confirmed = true
	return seq, data, true
}
