package main

import (
	"encoding/binary"
	"net"
	"syscall"
	"testing"
	"time"
)

func TestClockParsing(t *testing.T) {
	var msg [20]byte
	binary.NativeEndian.PutUint32(msg[:], 20)
	binary.NativeEndian.PutUint32(msg[4:], syscall.SOL_SOCKET)
	binary.NativeEndian.PutUint32(msg[8:], syscall.SCM_TIMESTAMP_MONOTONIC)
	c := ingressClock{nsPerTick: 1000}
	note := func(at, wait uint64, quiet bool) {
		binary.NativeEndian.PutUint64(msg[12:], at)
		c.record(msg[:], at+wait, quiet)
	}
	note(1000, 3000, false)
	note(12000, 80000, false)
	note(112000, 5000, false)
	note(612000, 50, true)
	if c.maxGap != 100 || c.maxWait != 80 {
		t.Fatal(c)
	}
	for n := 0; n < 20; n++ {
		if stamp(msg[:n]) != 0 {
			t.Fatal("short metadata")
		}
	}
	msg[8] = 0
	if stamp(msg[:]) != 0 {
		t.Fatal("wrong ancillary type")
	}
	c.record(nil, 1000000, false)
	if c.last != 0 {
		t.Fatal("missing timestamp should break the series")
	}
}

func TestIngressLoopback(t *testing.T) {
	rx, err := net.ListenUDP("udp4", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
	if err != nil {
		t.Fatal(err)
	}
	defer rx.Close()
	c := enableIngress(rx)
	if c.nsPerTick == 0 {
		t.Skip("optional kernel timestamps unavailable")
	}
	tx, err := net.DialUDP("udp4", nil, rx.LocalAddr().(*net.UDPAddr))
	if err != nil {
		t.Fatal(err)
	}
	defer tx.Close()
	rx.SetReadDeadline(time.Now().Add(2 * time.Second))
	for i := 0; i < 2; i++ {
		if _, err = tx.Write([]byte{byte(i)}); err != nil {
			t.Fatal(err)
		}
		time.Sleep(12 * time.Millisecond)
	}
	var payload [4]byte
	var oob [64]byte
	for i := 0; i < 2; i++ {
		n, m, _, _, err := rx.ReadMsgUDPAddrPort(payload[:], oob[:])
		if err != nil || n != 1 || payload[0] != byte(i) {
			t.Fatal(n, m, err)
		}
		c.record(oob[:m], machTicks(), false)
	}
	t.Log("gap ms", c.maxGap, "queued ms", c.maxWait)
	if c.maxWait < 18 || c.maxGap < 8 || c.maxWait < c.maxGap {
		t.Fatal("stamps do not reflect delayed reads", c)
	}
}
