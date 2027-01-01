package main

import "math"

// Streaming low-pass converter for non-48 kHz endpoints. Delay the sample
// centre by half the kernel so no future capture block is ever required.
// The 48 kHz path bypasses the filter entirely.
const phases = 256

type converter struct {
	taps    int
	coeff   []float64
	history [][2]float64
	head    int
}

func newConverter(rate int) *converter {
	scale := math.Max(1, float64(rate)/48000)
	taps := 2 * int(math.Ceil(24*scale))
	cutoff := 0.92 / scale
	c := &converter{taps: taps, coeff: make([]float64, taps*(phases+1)), history: make([][2]float64, 2*taps)}
	for phase := 0; phase <= phases; phase++ {
		row := c.coeff[phase*taps : (phase+1)*taps]
		sum := 0.0
		for i := range row {
			x := float64(i-taps/2) + float64(phase)/phases
			a := math.Pi * x
			sinc := cutoff
			if x != 0 {
				sinc = math.Sin(a*cutoff) / a
			}
			w := 2 * a / float64(taps)
			row[i] = sinc * (0.42 + 0.50*math.Cos(w) + 0.08*math.Cos(2*w))
			sum += row[i]
		}
		for i := range row {
			row[i] /= sum
		}
	}
	return c
}
func (c *converter) push(pair [2]float64) {
	if c.head == 0 {
		c.head = c.taps
	}
	c.head--
	c.history[c.head] = pair
	c.history[c.head+c.taps] = pair
}
func (c *converter) sample(phase int) (pair [2]float64) {
	pos := phase * phases
	off := (pos / 48000) * c.taps
	frac := float64(pos%48000) / 48000
	w := c.coeff[off : off+c.taps*2]
	for i, x := range c.history[c.head : c.head+c.taps] {
		k := w[i] + frac*(w[i+c.taps]-w[i])
		pair[0] += k * x[0]
		pair[1] += k * x[1]
	}
	return
}
