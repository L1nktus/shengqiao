package main

import (
	"encoding/binary"
	"math"
	"time"
)

// WAVEFORMATEX or WAVEFORMATEXTENSIBLE returned by WASAPI. Read the
// speaker mask once per endpoint before mixing to stereo.
type format struct {
	channels, rate, stride, width int
	floating                      bool
	mask                          uint32
}

func parseFormat(b []byte) (format, bool) {
	if len(b) < 18 {
		return format{}, false
	}
	u := binary.LittleEndian
	tag := u.Uint16(b)
	f := format{int(u.Uint16(b[2:])), int(u.Uint32(b[4:])), int(u.Uint16(b[12:])), int(u.Uint16(b[14:])) / 8, false, 0}
	if tag == 0xfffe {
		if u.Uint16(b[16:]) < 22 || len(b) < 40 {
			return f, false
		}
		f.mask = u.Uint32(b[20:])
		tag = u.Uint16(b[24:])
	}
	f.floating = tag == 3
	return f, (tag == 1 || f.floating) && (!f.floating || f.width == 4) && f.rate >= 8000 && f.rate <= 384000 && f.channels > 0 && f.channels <= 32 && f.width >= 2 && f.width <= 4 && f.stride == f.width*f.channels
}
func (f format) sample(b []byte) float64 {
	if f.floating {
		v := float64(math.Float32frombits(binary.LittleEndian.Uint32(b)))
		if math.IsNaN(v) || math.IsInf(v, 0) {
			return 0
		}
		return v * 32768
	}
	switch f.width {
	case 3:
		return float64(int32(binary.LittleEndian.Uint16(b[1:]))<<16|int32(b[0])<<8) / 65536
	case 4:
		return float64(int32(binary.LittleEndian.Uint32(b))) / 65536
	default:
		return float64(int16(binary.LittleEndian.Uint16(b)))
	}
}
func quantize(v float64) uint16 { return uint16(int16(math.Round(max(-32768.0, min(32767.0, v))))) }

type packetizer struct {
	format
	mix    downmix
	filter *converter
	phase  int

	partial audioPacket
	bytes   int
	last    time.Time
	quiet   int
}

func (p *packetizer) feed(data []byte, n int, now time.Time, ch chan<- audioPacket) {
	if now.Sub(p.last) > 80*time.Millisecond {
		if p.filter != nil {
			clear(p.filter.history)
		}
		p.mix.gain = 0
		p.phase = 0
		p.bytes = 0
	}
	if p.rate != 48000 && p.filter == nil {
		p.filter = newConverter(p.rate)
	}
	if p.channels > 2 && p.mix.gain == 0 {
		p.mix.configure(p.channels, p.mask)
	}
	p.last = now
	for i := 0; i < n; i++ {
		var cur [2]float64
		if data != nil {
			if p.channels > 2 {
				for j, w := range p.mix.weights[:p.channels] {
					v := p.sample(data[j*p.width:])
					cur[0] += v * w[0]
					cur[1] += v * w[1]
				}
			} else {
				cur[0] = p.sample(data)
				cur[1] = cur[0]
				if p.channels == 2 {
					cur[1] = p.sample(data[p.width:])
				}
			}
			data = data[p.stride:]
		}
		if p.filter != nil {
			p.filter.push(cur)
		}
		for p.phase < 48000 {
			pair := cur
			if p.filter != nil {
				pair = p.filter.sample(p.phase)
			}
			if p.channels > 2 {
				pair = p.mix.limit(pair)
			}
			for _, v := range pair {
				binary.LittleEndian.PutUint16(p.partial.data[p.bytes:], quantize(v))
				p.bytes += 2
			}
			if p.bytes == pcmBytes {
				p.emit(now, ch)
			}
			p.phase += p.rate
		}
		p.phase -= 48000
	}
}

// Keep enough trailing silence for a short notification to reach even a
// large hardware callback. Sustained digital silence needs only heartbeats.
func (p *packetizer) emit(now time.Time, ch chan<- audioPacket) {
	p.bytes = 0
	if p.partial.data == [pcmBytes]byte{} {
		if p.quiet >= 10 {
			return
		}
		p.quiet++
	} else {
		p.quiet = 0
	}
	p.partial.at = now
	select {
	case ch <- p.partial:
	default:
	}
}

// WASAPI can stop returning buffers entirely when the last player closes.
func (p *packetizer) idle(now time.Time, ch chan<- audioPacket) {
	if p.last.IsZero() || now.Sub(p.last) < 35*time.Millisecond {
		return
	}
	if p.filter != nil {
		p.feed(nil, p.filter.taps, now, ch)
	}
	if p.bytes > 0 {
		clear(p.partial.data[p.bytes:])
		p.emit(now, ch)
	}
	p.partial = audioPacket{}
	for p.quiet < 10 {
		p.emit(now, ch)
	}
	p.phase = 0
	if p.filter != nil {
		clear(p.filter.history)
	}
	p.last = time.Time{}
}
