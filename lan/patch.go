package main

import "encoding/binary"

// A missing packet between two real packets is different from an empty
// playback queue. Both boundaries are already known at the reorder deadline.
// Find a single stereo segment from contiguous, authenticated PCM that fits
// both sides. Never extend the deadline or use synthetic data for FEC.
const (
	historyPackets = 8  // 40 ms
	maxPatch       = 3  // 15 ms
	edge           = 96 // 2 ms on either side
)

type stereo [2]float64

func decodeFrames(dst []stereo, pcm []byte) {
	for i := range dst {
		for c := range dst[i] {
			dst[i][c] = float64(int16(binary.LittleEndian.Uint16(pcm[4*i+2*c:])))
		}
	}
}

// Match the last and next edges jointly. Only refine the winning offset.
func edgeError(h []stereo, pos, n, stride int) float64 {
	var err float64
	end := len(h) - edge
	for i := 0; i < edge; i += stride {
		for c := 0; c < 2; c++ {
			l := h[end-edge+i][c] - h[pos-edge+i][c]
			r := h[end+i][c] - h[pos+n+i][c]
			err += l*l + r*r
		}
	}
	return err
}

func (p *playout) patchGap(right uint64, following []byte) bool {
	n := int(right-p.next) * frames
	if n < frames || n > maxPatch*frames {
		return false
	}
	// Unpack only on loss. A missing sequence, reset or digital silence
	// cuts off the history, even if older slots still contain valid PCM.
	const end = historyPackets * frames
	var samples [end + edge]stereo
	start := end
	for i := uint64(1); i <= historyPackets && i < p.next; i++ {
		prev := &p.recent[(p.next-i)%historyPackets]
		if prev.seq != p.next-i || prev.data == [pcmBytes]byte{} {
			break
		}
		start -= frames
		decodeFrames(samples[start:start+frames], prev.data[:])
	}
	if end-start < n+2*edge {
		return false
	}
	decodeFrames(samples[end:], following)
	first, last := start+edge, end-edge-n
	best, pos := 1e100, first
	for i := first; i <= last; i += 3 {
		if e := edgeError(samples[:], i, n, 4); e < best {
			best, pos = e, i
		}
	}
	center := pos
	best = 1e100
	for i := max(first, center-3); i <= min(last, center+3); i++ {
		if e := edgeError(samples[:], i, n, 1); e < best {
			best, pos = e, i
		}
	}
	var peak [2]float64
	for c := 0; c < 2; c++ {
		// Each audible channel must fit independently. Never import a
		// loud attack, an old channel, or a steady DC offset.
		var power [2]float64
		var maxStep float64
		for side := 0; side < 2; side++ {
			var sum, err float64
			for i := 0; i < edge; i++ {
				v := samples[end-edge+side*edge+i][c]
				d := v - samples[pos-edge+side*(n+edge)+i][c]
				if i > 0 {
					step := v - samples[end-edge+side*edge+i-1][c]
					maxStep = max(maxStep, step, -step)
				}
				peak[c] = max(peak[c], v, -v)
				power[side] += v * v
				sum += v
				err += d * d
			}
			if power[side] > 0 && (err > 0.45*power[side] ||
				power[side]-sum*sum/edge < edge*16*16) {
				return false
			}
		}
		if power[0] == 0 && power[1] == 0 {
			continue
		}
		if min(power[0], power[1]) < 0.2*max(power[0], power[1]) {
			return false
		}
		// Reject sharp clicks inside a quieter, otherwise matching segment.
		for i := pos; i <= pos+n; i++ {
			step := samples[i][c] - samples[i-1][c]
			if max(step, -step) > 2*maxStep+64 {
				return false
			}
		}
		for j := 0; j < n; j += 48 {
			var energy float64
			for _, v := range samples[pos+j : pos+j+48] {
				if max(v[c], -v[c]) > 1.25*peak[c] {
					return false
				}
				energy += v[c] * v[c]
			}
			if energy > 1.5*max(power[0], power[1]) || energy < 0.025*min(power[0], power[1]) {
				return false
			}
		}
	}
	if peak[0] == 0 && peak[1] == 0 {
		return false
	}
	var pcm [pcmBytes]byte
	for j := 0; j < n; j += frames {
		for i := 0; i < frames; i++ {
			for c := 0; c < 2; c++ {
				if peak[c] == 0 {
					continue
				}
				k := j + i
				v := samples[pos+k][c]
				// Taper residual boundary error over 12 frames. For an
				// exact phase match this leaves every sample unchanged.
				if k < 12 {
					v += (samples[end-1][c] - samples[pos-1][c]) * float64(12-k) / 13
				}
				if n-1-k < 12 {
					v += (samples[end][c] - samples[pos+n][c]) * float64(12-(n-1-k)) / 13
				}
				binary.LittleEndian.PutUint16(pcm[i*4+c*2:], quantize(min(peak[c], max(-peak[c], v))))
			}
		}
		p.output.push(pcm[:])
	}
	return true
}
