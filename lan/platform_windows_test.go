package main

import (
	"bytes"
	"context"
	"encoding/binary"
	"flag"
	"math"
	"net"
	"net/netip"
	"os"
	"path/filepath"
	"sync/atomic"
	"syscall"
	"testing"
	"time"
	"unsafe"
)

func TestWindowsABI(t *testing.T) {
	if unsafe.Sizeof(iconData{}) != 976 || unsafe.Sizeof(message{}) != 48 || unsafe.Sizeof(blob{}) != 16 || unsafe.Sizeof(syscall.GUID{}) != 16 {
		t.Fatal("unexpected x64 Windows layout", unsafe.Sizeof(iconData{}), unsafe.Sizeof(message{}), unsafe.Sizeof(blob{}))
	}
	for _, f := range []*syscall.LazyProc{initialize, uninitialize, createInstance, freeTask, crypt.NewProc("CryptProtectData"), crypt.NewProc("CryptUnprotectData"), user.NewProc("SetWindowLongPtrW"), shell.NewProc("Shell_NotifyIconW")} {
		if err := f.Find(); err != nil {
			t.Fatal(err)
		}
	}
}
func TestWindowsProtection(t *testing.T) {
	key := bytes.Repeat([]byte{0x71}, 32)
	b := protect(key, true)
	if len(b) == 0 || bytes.Equal(key, b) || !bytes.Equal(key, protect(b, false)) {
		t.Fatal("DPAPI round trip")
	}
}

var interop = flag.String("interop-port", "", "loopback-only test port")

func TestWindowsSender(t *testing.T) {
	if *interop == "" {
		t.Skip("no Mac fixture")
	}
	addr, err := netip.ParseAddrPort("127.0.0.1:" + *interop)
	if err != nil {
		t.Fatal(err)
	}
	c, err := listenSender(net.IPv4(127, 0, 0, 1))
	if err != nil {
		t.Fatal(err)
	}
	ctx, cancel := context.WithTimeout(context.Background(), 11*time.Second)
	defer cancel()
	var opened atomic.Int32
	runSender(ctx, c, secret{117, 38}, func() []netip.AddrPort { return []netip.AddrPort{addr} }, func(ctx context.Context, output chan<- audioPacket, active *atomic.Bool) {
		opened.Add(1)
		active.Store(true)
		p := packetizer{format: format{2, 48000, 8, 4, true, 0}}
		var buf [480 * 8]byte
		for i := 0; i < len(buf); i += 8 {
			binary.LittleEndian.PutUint32(buf[i:], math.Float32bits(.5))
			binary.LittleEndian.PutUint32(buf[i+4:], math.Float32bits(-.25))
		}
		tick := time.NewTicker(time.Millisecond * 10)
		defer tick.Stop()
		for {
			select {
			case <-ctx.Done():
				return
			case <-tick.C:
				p.feed(buf[:], 480, time.Now(), output)
			}
		}
	}, func(string) {})
	if opened.Load() < 2 {
		t.Fatal("expected automatic re-authorization after timeout, got", opened.Load())
	}
}

// Exercise the same GUI installer launch path without installing anything.
func TestWindowsChildLaunch(t *testing.T) {
	exe, err := os.Executable()
	if err != nil {
		t.Fatal(err)
	}
	dir := filepath.Join(t.TempDir(), "声桥 Test")
	key := bytes.Repeat([]byte{9}, 32)
	if installFiles(exe, dir, key[:17]) {
		t.Fatal("accepted short key")
	}
	if !installFiles(exe, dir, bytes.Repeat([]byte{2}, 32)) || !installFiles(exe, dir, key) {
		t.Fatal("write or update kit")
	}
	wrapped, err := os.ReadFile(filepath.Join(dir, "receiver.dat"))
	if err != nil || bytes.Equal(wrapped, key) || !bytes.Equal(protect(wrapped, false), key) {
		t.Fatal("stored key")
	}
	if !updateSender(exe, dir) {
		t.Fatal("standalone update")
	}
	after, err := os.ReadFile(filepath.Join(dir, "receiver.dat"))
	if err != nil || !bytes.Equal(wrapped, after) {
		t.Fatal("update changed pairing")
	}
	cmd, err := launchInstalled(filepath.Join(dir, "Shengqiao.exe"), "-test.run=^TestWindowsABI$")
	if err != nil {
		t.Fatal(err)
	}
	if err := cmd.Wait(); err != nil {
		t.Fatal(err)
	}
}
