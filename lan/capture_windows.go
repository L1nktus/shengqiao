// Windows amd64. Shared-mode render loopback only. Never opens a microphone.
package main

import (
	"context"
	"runtime"
	"sync/atomic"
	"syscall"
	"time"
	"unsafe"
)

var (
	ole            = systemDLL("ole32.dll")
	initialize     = ole.NewProc("CoInitializeEx")
	uninitialize   = ole.NewProc("CoUninitialize")
	createInstance = ole.NewProc("CoCreateInstance")
	freeTask       = ole.NewProc("CoTaskMemFree")
	clsEnumerator  = syscall.GUID{Data1: 0xbcde0395, Data2: 0xe52f, Data3: 0x467c, Data4: [8]byte{0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e}}
	iidEnumerator  = syscall.GUID{Data1: 0xa95664d2, Data2: 0x9614, Data3: 0x4f35, Data4: [8]byte{0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6}}
	iidClient      = syscall.GUID{Data1: 0x1cb9ad4c, Data2: 0xdbfa, Data3: 0x4c32, Data4: [8]byte{0xb1, 0x78, 0xc2, 0xf5, 0x68, 0xa7, 0x03, 0xb2}}
	iidCapture     = syscall.GUID{Data1: 0xc8adbd64, Data2: 0xe71e, Data3: 0x48a0, Data4: [8]byte{0xa4, 0xde, 0x18, 0x5c, 0x39, 0x5c, 0xd3, 0x17}}
)

type com struct{ table *[16]uintptr }

//go:uintptrescapes
func (c *com) call(slot int, args ...uintptr) bool {
	hr, _, _ := syscall.SyscallN(c.table[slot], append([]uintptr{uintptr(unsafe.Pointer(c))}, args...)...)
	return int32(hr) >= 0
}
func (c *com) release() { c.call(2) }
func (e *com) device() (*com, string) {
	var dev *com
	if !e.call(4, 0, 1, uintptr(unsafe.Pointer(&dev))) {
		return nil, ""
	} // eRender, eMultimedia
	var name *uint16
	if !dev.call(5, uintptr(unsafe.Pointer(&name))) || name == nil {
		dev.release()
		return nil, ""
	}
	defer freeTask.Call(uintptr(unsafe.Pointer(name)))
	var id []uint16
	for i := 0; i < 4096; i++ {
		v := *(*uint16)(unsafe.Add(unsafe.Pointer(name), i*2))
		if v == 0 {
			break
		}
		id = append(id, v)
	}
	return dev, syscall.UTF16ToString(id)
}

func capturePC(ctx context.Context, ch chan<- audioPacket, active *atomic.Bool) {
	runtime.LockOSThread()
	defer runtime.UnlockOSThread()
	hr, _, _ := initialize.Call(0, 0)
	if int32(hr) < 0 {
		return
	}
	defer uninitialize.Call()
	for ctx.Err() == nil {
		captureDefault(ctx, ch, active)
		select {
		case <-ctx.Done():
			return
		case <-time.After(time.Second):
		}
	}
}
func captureDefault(ctx context.Context, ch chan<- audioPacket, active *atomic.Bool) {
	var enumerator, client, capture *com
	hr, _, _ := createInstance.Call(uintptr(unsafe.Pointer(&clsEnumerator)), 0, 1, uintptr(unsafe.Pointer(&iidEnumerator)), uintptr(unsafe.Pointer(&enumerator)))
	if int32(hr) < 0 {
		return
	}
	defer enumerator.release()
	dev, id := enumerator.device()
	if dev == nil {
		return
	}
	defer dev.release()
	if !dev.call(3, uintptr(unsafe.Pointer(&iidClient)), 1, 0, uintptr(unsafe.Pointer(&client))) {
		return
	}
	defer client.release()
	var wave *byte
	if !client.call(8, uintptr(unsafe.Pointer(&wave))) || wave == nil {
		return
	}
	defer freeTask.Call(uintptr(unsafe.Pointer(wave)))
	size := 18 + int(*(*uint16)(unsafe.Add(unsafe.Pointer(wave), 16)))
	f, ok := parseFormat(unsafe.Slice(wave, size))
	if !ok {
		return
	}
	// Shared mode, AUDCLNT_STREAMFLAGS_LOOPBACK, 50 ms capture capacity.
	// Poll every 3 ms; never wait for the buffer to fill.
	if !client.call(3, 0, 0x20000, 500000, 0, uintptr(unsafe.Pointer(wave)), 0) {
		return
	}
	if !client.call(14, uintptr(unsafe.Pointer(&iidCapture)), uintptr(unsafe.Pointer(&capture))) {
		return
	}
	defer capture.release()
	p := packetizer{format: f}
	if f.rate != 48000 {
		p.filter = newConverter(f.rate)
	}
	if !client.call(10) {
		return
	}
	defer client.call(11)
	active.Store(true)
	defer active.Store(false)
	poll := time.NewTicker(3 * time.Millisecond)
	defer poll.Stop()
	check := time.NewTicker(2 * time.Second)
	defer check.Stop()
	for {
		select {
		case <-ctx.Done():
			return
		case <-check.C:
			next, key := enumerator.device()
			if next == nil {
				return
			}
			next.release()
			if key != id {
				return
			}
		case <-poll.C:
			for ctx.Err() == nil {
				var n, flags uint32
				var data *byte
				if !capture.call(5, uintptr(unsafe.Pointer(&n))) {
					return
				}
				if n == 0 {
					p.idle(time.Now(), ch)
					break
				}
				if !capture.call(3, uintptr(unsafe.Pointer(&data)), uintptr(unsafe.Pointer(&n)), uintptr(unsafe.Pointer(&flags)), 0, 0) {
					return
				}
				if n == 0 {
					break
				}
				if n > uint32(f.rate) {
					capture.call(4, uintptr(n))
					return
				}
				var buf []byte
				if flags&2 == 0 && data != nil {
					buf = unsafe.Slice(data, int(n)*f.stride)
				}
				if flags&1 != 0 {
					p = packetizer{format: f, filter: p.filter}
				}
				p.feed(buf, int(n), time.Now(), ch)
				if !capture.call(4, uintptr(n)) {
					return
				}
			}
		}
	}
}
