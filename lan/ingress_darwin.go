package main

import (
	"encoding/binary"
	"net"
	"syscall"
	"time"
)

// The kernel tags UDP datagrams in Mach absolute ticks. Only relative,
// authenticated audio timing enters the status report. If the option or
// timestamp is absent, keep receiving and use the regular read clock.
type ingressClock struct {
	nsPerTick       float64
	last            uint64
	maxGap, maxWait int
}

func enableIngress(conn *net.UDPConn) ingressClock {
	var clock ingressClock
	raw, err := conn.SyscallConn()
	if err != nil {
		return clock
	}
	_ = raw.Control(func(fd uintptr) {
		if syscall.SetsockoptInt(int(fd), syscall.SOL_SOCKET, syscall.SO_TIMESTAMP_MONOTONIC, 1) == nil {
			clock.nsPerTick = machScale()
		}
	})
	return clock
}

func stamp(oob []byte) uint64 {
	// Darwin's cmsghdr is three 32-bit words. SO_TIMESTAMP_MONOTONIC is
	// the only ancillary data requested. Reject short or unrelated data.
	if len(oob) < 20 || binary.NativeEndian.Uint32(oob) != 20 ||
		binary.NativeEndian.Uint32(oob[4:]) != syscall.SOL_SOCKET ||
		binary.NativeEndian.Uint32(oob[8:]) != syscall.SCM_TIMESTAMP_MONOTONIC {
		return 0
	}
	return binary.NativeEndian.Uint64(oob[12:])
}

func (c *ingressClock) record(oob []byte, ticks uint64, quiet bool) {
	at := stamp(oob)
	last := c.last
	c.last = 0
	if at == 0 || at > ticks || c.nsPerTick <= 0 {
		return
	}
	c.last = at
	wait := int(float64(ticks-at) * c.nsPerTick / float64(time.Millisecond))
	c.maxWait = max(c.maxWait, wait)
	if !quiet && last > 0 && at > last {
		gap := int(float64(at-last) * c.nsPerTick / float64(time.Millisecond))
		if gap <= 1000 {
			c.maxGap = max(c.maxGap, gap)
		}
	}
}
