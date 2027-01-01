package main

import (
	"errors"
	"net"
	"net/netip"
	"syscall"
	"unsafe"
)

// Some Windows compatibility layers reject optional SIO_UDP_NETRESET.
// Keep Go's normal UDP implementation whenever the stack supports it.
func listenSender(ip net.IP) (datagrams, error) {
	c, err := net.ListenUDP("udp4", &net.UDPAddr{IP: ip})
	if !errors.Is(err, syscall.Errno(10045)) {
		return c, err
	}
	fd, err := syscall.Socket(syscall.AF_INET, syscall.SOCK_DGRAM, syscall.IPPROTO_UDP)
	if err != nil {
		return nil, err
	}
	var local syscall.SockaddrInet4
	copy(local.Addr[:], ip.To4())
	if err = syscall.SetsockoptInt(fd, syscall.SOL_SOCKET, syscall.SO_BROADCAST, 1); err == nil {
		err = syscall.Bind(fd, &local)
	}
	if err != nil {
		syscall.Closesocket(fd)
		return nil, err
	}
	return winSocket(fd), nil
}

type winSocket syscall.Handle

func (s winSocket) Close() error { return syscall.Closesocket(syscall.Handle(s)) }
func (s winSocket) WriteToUDPAddrPort(b []byte, a netip.AddrPort) (int, error) {
	var n uint32
	err := syscall.WSASendto(syscall.Handle(s), &syscall.WSABuf{Len: uint32(len(b)), Buf: &b[0]}, 1, &n, 0,
		&syscall.SockaddrInet4{Port: int(a.Port()), Addr: a.Addr().As4()}, nil, nil)
	return int(n), err
}
func (s winSocket) ReadFromUDPAddrPort(b []byte) (int, netip.AddrPort, error) {
	var n, flags uint32
	var raw syscall.RawSockaddrAny
	size := int32(unsafe.Sizeof(raw))
	err := syscall.WSARecvFrom(syscall.Handle(s), &syscall.WSABuf{Len: uint32(len(b)), Buf: &b[0]}, 1, &n, &flags, &raw, &size, nil, nil)
	if err != nil {
		return 0, netip.AddrPort{}, err
	}
	a, err := raw.Sockaddr()
	if err != nil {
		return 0, netip.AddrPort{}, err
	}
	v := a.(*syscall.SockaddrInet4)
	return int(n), netip.AddrPortFrom(netip.AddrFrom4(v.Addr), uint16(v.Port)), nil
}
