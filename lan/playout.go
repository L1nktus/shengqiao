package main

import "time"

type sink interface {
	push([]byte)
	flush()
}

const reorderSlots = 16

type pendingFrame struct {
	seq  uint64
	data [pcmBytes]byte
}
type playout struct {
	output                       sink
	onGap                        func(int)
	maxGapMs                     int
	gaps                         uint64
	tailQuiet                    bool
	next                         uint64
	slots                        [reorderSlots]pendingFrame
	recent                       [historyPackets]pendingFrame
	patched                      uint64
	repairs                      [reorderSlots]pendingFrame
	queue                        func() float64
	due                          time.Time
	deep                         bool
	reordered, longGaps          uint64
	recovered                    uint64
	last, waiting                time.Time
	lost, late, received, resets uint64
}

func (p *playout) reset() {
	p.next = 0
	p.slots = [reorderSlots]pendingFrame{}
	p.recent = [historyPackets]pendingFrame{}
	p.due = time.Time{}
	p.deep = false
	p.repairs = [reorderSlots]pendingFrame{}
	p.waiting = time.Time{}
	p.last = time.Time{}
	p.tailQuiet = false
	p.output.flush()
}
func (p *playout) put(seq uint64, data []byte, now time.Time) {
	if len(data) != pcmBytes {
		return
	}
	// A burst may fill the window before its timer fires. Resolve the
	// existing holes first rather than discarding the packets behind them.
	if !p.waiting.IsZero() && seq >= p.next && seq-p.next >= reorderSlots {
		p.due = now
		p.drain(now)
	}
	if p.next != 0 && seq < p.next {
		p.late++
		return
	}
	if p.next != 0 {
		elapsed := now.Sub(p.last)
		// The sender suppresses long runs of digital silence. Do not learn
		// from those or count a new sound as a network stall. A late burst
		// with consecutive sequence numbers still belongs to this stream.
		jump := seq - p.next
		restart := jump >= reorderSlots || (jump >= 8 && p.waiting.IsZero() && (p.queue == nil || p.queue() < 20)) || elapsed > 150*time.Millisecond ||
			(p.tailQuiet && elapsed > 80*time.Millisecond)
		if !p.tailQuiet && elapsed > 150*time.Millisecond {
			p.longGaps++
		}
		if !p.tailQuiet && elapsed <= 150*time.Millisecond {
			ms := int(elapsed.Milliseconds())
			p.maxGapMs = max(p.maxGapMs, ms)
			if ms >= 24 {
				p.gaps++
				if p.onGap != nil && !restart {
					p.onGap(ms)
				}
			}
		}
		if restart {
			p.reset()
			p.resets++
		}
	}
	p.tailQuiet = [pcmBytes]byte(data) == [pcmBytes]byte{}
	if p.next == 0 {
		p.next = seq
	}
	p.last = now
	p.received++
	slot := &p.slots[seq%uint64(len(p.slots))]
	slot.seq = seq
	copy(slot.data[:], data)
	if !p.waiting.IsZero() && p.next == seq {
		p.reordered++
	}
	p.drain(now)
}
func (p *playout) repair(seq uint64, data []byte, now time.Time) {
	if len(data) != pcmBytes || seq < 2 || p.next == 0 || seq < p.next || seq-p.next >= reorderSlots {
		return
	}
	r := &p.repairs[seq%reorderSlots]
	r.seq = seq
	copy(r.data[:], data)
	p.drain(now)
}

// Recovery is allowed only at the head of the queue, using an already
// authenticated neighbour. An already rendered packet is never replayed.
func (p *playout) recoverHead() bool {
	for _, end := range [2]uint64{p.next, p.next + 1} {
		r := &p.repairs[end%reorderSlots]
		if r.seq != end || end < 2 {
			continue
		}
		other := end
		if end == p.next {
			other--
		}
		h := &p.recent[other%historyPackets]
		if other > p.next {
			h = &p.slots[other%reorderSlots]
		}
		if h.seq != other {
			continue
		}
		var data [pcmBytes]byte
		for i := range data {
			data[i] = r.data[i] ^ h.data[i]
		}
		p.output.push(data[:])
		p.recovered++
		r.seq = 0
		return true
	}
	return false
}
func (p *playout) drain(now time.Time) {
	for p.next != 0 {
		slot := &p.slots[p.next%uint64(len(p.slots))]
		if slot.seq == p.next {
			p.output.push(slot.data[:])
			p.recent[p.next%historyPackets] = *slot
			slot.seq = 0
			p.next++
			continue
		}
		if p.recoverHead() {
			p.next++
			continue
		}
		var highest, lowest uint64
		for i := range p.slots {
			seq := p.slots[i].seq
			if seq > highest {
				highest = seq
			}
			if seq != 0 && (lowest == 0 || seq < lowest) {
				lowest = seq
			}
		}
		if highest == 0 {
			p.waiting = time.Time{}
			p.due = time.Time{}
			return
		}
		// Share one deadline across all holes in this burst. A later packet
		// or a successful repair must never buy another full timeout.
		if p.waiting.IsZero() {
			p.waiting = now
			budget := 4 * time.Millisecond
			p.deep = false
			if p.queue != nil {
				if spare := p.queue() - 16; spare >= 4 {
					budget = time.Duration(min(spare, 12) * float64(time.Millisecond))
					p.deep = true
				}
			}
			p.due = now.Add(budget)
		}
		if (p.deep || highest-p.next < 2) && now.Before(p.due) {
			return
		}
		// A long sequence jump still denotes a discontinuity if the missing
		// packets did not catch up. Keep the already received new segment.
		if lowest-p.next >= 8 {
			p.output.flush()
			p.recent = [historyPackets]pendingFrame{}
			p.repairs = [reorderSlots]pendingFrame{}
			p.resets++
			p.next = lowest
			continue
		}
		// Never substitute a packet that can still be recovered exactly.
		// If the rightmost hole has parity, preview its real PCM for
		// matching. Leave it for recoverHead on the following iteration.
		if lowest-p.next == 1 || !now.Before(p.due) {
			right := lowest
			following := p.slots[lowest%reorderSlots].data[:]
			var preview [pcmBytes]byte
			if r := &p.repairs[lowest%reorderSlots]; r.seq == lowest {
				for i := range preview {
					preview[i] = r.data[i] ^ following[i]
				}
				following = preview[:]
				right--
			}
			if gap := right - p.next; gap > 0 && gap <= maxPatch && p.patchGap(right, following) {
				p.lost += gap
				p.patched += gap
				p.next = right
				continue
			}
		}
		// Bound the reordering delay. Never replay an old packet as new sound.
		var silence [pcmBytes]byte
		p.output.push(silence[:])
		p.lost++
		p.next++
	}
}
