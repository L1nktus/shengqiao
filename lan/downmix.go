package main

import (
	"math"
	"math/bits"
)

// WAVEFORMATEXTENSIBLE interleaves channels in ascending speaker-bit order.
// A missing or inconsistent mask has no reliable positions. Assume common
// Windows layouts, with symmetric routing for unidentified extra channels.
type downmix struct {
	weights [32][2]float64
	gain    float64
}

func (m *downmix) configure(n int, mask uint32) {
	if bits.OnesCount32(mask) != n {
		switch n {
		case 3:
			mask = 0x7 // L R C
		case 4:
			mask = 0x33 // quad
		case 5:
			mask = 0x37
		case 6:
			mask = 0x3f
		case 7:
			mask = 0x70f // 6.1
		case 8:
			mask = 0x63f // 7.1 surround
		default:
			mask = 0x63f
		}
	}
	const surround = 1 / math.Sqrt2
	for i := 0; i < n; i++ {
		bit := mask & -mask
		mask &^= bit
		switch bit {
		case 1:
			m.weights[i] = [2]float64{1, 0}
		case 2:
			m.weights[i] = [2]float64{0, 1}
		case 4:
			m.weights[i] = [2]float64{surround, surround}
		case 8:
			m.weights[i] = [2]float64{0.25, 0.25} // LFE
		case 0x10, 0x40, 0x200, 0x1000, 0x8000: // back, front-of-center, side, top front/back left
			m.weights[i] = [2]float64{surround, 0}
		case 0x20, 0x80, 0x400, 0x4000, 0x20000:
			m.weights[i] = [2]float64{0, surround}
		default:
			m.weights[i] = [2]float64{0.5, 0.5} // rear center, heights, unknown
		}
	}
	m.gain = 1
}

// Link both ears after resampling. Reduce gain immediately on overload,
// release with a ~100 ms time constant at 48 kHz. No lookahead buffer.
func (m *downmix) limit(pair [2]float64) [2]float64 {
	peak := math.Max(math.Abs(pair[0]), math.Abs(pair[1]))
	m.gain += (1 - m.gain) / 4800
	if peak*m.gain > 32767 {
		m.gain = 32767 / peak
	}
	return [2]float64{pair[0] * m.gain, pair[1] * m.gain}
}
