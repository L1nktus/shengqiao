// Native per-user Windows tray app. The exported kit is the installer.
// No services, drivers, firewall changes or administrator privileges.
package main

import (
	"context"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"
	"sync/atomic"
	"syscall"
	"time"
	"unsafe"
)

const senderVersion = "2.0.14"

func systemDLL(name string) *syscall.LazyDLL {
	return syscall.NewLazyDLL(filepath.Join(os.Getenv("SystemRoot"), "System32", name))
}

var (
	user   = systemDLL("user32.dll")
	kernel = systemDLL("kernel32.dll")
	shell  = systemDLL("shell32.dll")
	adv    = systemDLL("advapi32.dll")
	crypt  = systemDLL("crypt32.dll")
	state  atomic.Value
)

func text(s string) *uint16 { v, _ := syscall.UTF16PtrFromString(s); return v }
func box(s string, yes bool) bool {
	var flags uintptr = 0x10040
	if yes {
		flags = 0x10124
	}
	r, _, _ := user.NewProc("MessageBoxW").Call(0, uintptr(unsafe.Pointer(text(s))), uintptr(unsafe.Pointer(text("声桥 · Windows 发送端"))), flags)
	return r == 6
}

type blob struct {
	n    uint32
	data *byte
}

func protect(b []byte, encrypt bool) []byte {
	if len(b) == 0 {
		return nil
	}
	in := blob{uint32(len(b)), &b[0]}
	var out blob
	name := "CryptUnprotectData"
	if encrypt {
		name = "CryptProtectData"
	}
	ok, _, _ := crypt.NewProc(name).Call(uintptr(unsafe.Pointer(&in)), 0, 0, 0, 0, 1, uintptr(unsafe.Pointer(&out)))
	runtime.KeepAlive(b)
	if ok == 0 {
		return nil
	}
	defer syscall.LocalFree(syscall.Handle(unsafe.Pointer(out.data)))
	return append([]byte(nil), unsafe.Slice(out.data, out.n)...)
}

const runKey = `Software\Microsoft\Windows\CurrentVersion\Run`
const runName = "Shengqiao Audio"

func startsAtLogin(path string) bool {
	var h syscall.Handle
	if syscall.RegOpenKeyEx(syscall.HKEY_CURRENT_USER, text(runKey), 0, syscall.KEY_QUERY_VALUE, &h) != nil {
		return false
	}
	defer syscall.RegCloseKey(h)
	var kind uint32
	var data [2048]uint16
	size := uint32(unsafe.Sizeof(data))
	return syscall.RegQueryValueEx(h, text(runName), nil, &kind, (*byte)(unsafe.Pointer(&data[0])), &size) == nil &&
		kind == syscall.REG_SZ && strings.EqualFold(syscall.UTF16ToString(data[:]), `"`+path+`"`)
}
func startup(path string) bool {
	var h syscall.Handle
	key := text(runKey)
	if path == "" {
		err := syscall.RegOpenKeyEx(syscall.HKEY_CURRENT_USER, key, 0, syscall.KEY_SET_VALUE, &h)
		if err != nil {
			return err == syscall.ERROR_FILE_NOT_FOUND
		}
	} else {
		result, _, _ := adv.NewProc("RegCreateKeyExW").Call(uintptr(syscall.HKEY_CURRENT_USER), uintptr(unsafe.Pointer(key)), 0, 0, 0,
			syscall.KEY_SET_VALUE, 0, uintptr(unsafe.Pointer(&h)), 0)
		if result != 0 {
			return false
		}
	}
	defer syscall.RegCloseKey(h)
	name := text(runName)
	if path == "" {
		r, _, _ := adv.NewProc("RegDeleteValueW").Call(uintptr(h), uintptr(unsafe.Pointer(name)))
		return r == 0 || r == 2
	}
	cmd, err := syscall.UTF16FromString(`"` + path + `"`)
	if err != nil {
		return false
	}
	r, _, _ := adv.NewProc("RegSetValueExW").Call(uintptr(h), uintptr(unsafe.Pointer(name)), 0, syscall.REG_SZ, uintptr(unsafe.Pointer(&cmd[0])), uintptr(len(cmd)*2))
	return r == 0 && startsAtLogin(path)
}
func save(path string, b []byte) bool {
	if len(b) == 0 {
		return false
	}
	f, err := os.CreateTemp(filepath.Dir(path), ".setup-")
	if err != nil {
		return false
	}
	defer os.Remove(f.Name())
	_, err = f.Write(b)
	if f.Close() != nil || err != nil {
		return false
	}
	return os.Rename(f.Name(), path) == nil
}

// Let os/exec set up the standard handles, including in a GUI process
// without a console. StartProcess with zero file handles fails on Windows.
func launchInstalled(exe string, args ...string) (*exec.Cmd, error) {
	cmd := exec.Command(exe, args...)
	cmd.Dir = filepath.Dir(exe)
	return cmd, cmd.Start()
}

func installFiles(self, dir string, pair []byte) bool {
	if len(pair) != 32 {
		return false
	}
	wrapped := protect(pair, true)
	if len(wrapped) == 0 {
		return false
	}
	payload, err := os.ReadFile(self)
	return err == nil && os.MkdirAll(dir, 0700) == nil &&
		save(filepath.Join(dir, "Shengqiao.exe"), payload) && save(filepath.Join(dir, "receiver.dat"), wrapped)
}

// A standalone update never consumes a neighboring pairing file, changes
// login preferences or writes the existing DPAPI-protected credentials.
func updateSender(self, dir string) bool {
	raw, err := os.ReadFile(filepath.Join(dir, "receiver.dat"))
	if err != nil || len(protect(raw, false)) != 32 {
		return false
	}
	exe := filepath.Join(dir, "Shengqiao.exe")
	info, err := os.Lstat(exe)
	if err != nil || !info.Mode().IsRegular() {
		return false
	}
	payload, err := os.ReadFile(self)
	return err == nil && save(exe, payload)
}

func main() {
	runtime.LockOSThread()
	self, err := os.Executable()
	if err != nil {
		return
	}
	base := os.Getenv("LOCALAPPDATA")
	if base == "" {
		box("找不到当前用户的本地应用目录。", false)
		return
	}
	dir := filepath.Join(base, "Shengqiao")
	exe := filepath.Join(dir, "Shengqiao.exe")
	keyfile := filepath.Join(dir, "receiver.dat")
	setup := !strings.EqualFold(self, exe)
	handle, _, e := kernel.NewProc("CreateMutexW").Call(0, 0, uintptr(unsafe.Pointer(text(`Local\ShengqiaoAudioSenderV2`))))
	if handle == 0 || e == syscall.ERROR_ALREADY_EXISTS {
		if setup {
			box("声桥已在运行。如需更新或重新配对，请先右键点击托盘图标退出。", false)
		}
		return
	}
	defer syscall.CloseHandle(syscall.Handle(handle))
	if setup {
		if strings.HasPrefix(strings.ToLower(filepath.Base(self)), "shengqiao-update-") {
			if !box("更新声桥 Windows 发送端至 "+senderVersion+" 并启动？保留当前配对和登录启动设置。连接后将发送系统播放声音，包括通知和通话。", true) {
				return
			}
			if !updateSender(self, dir) {
				box("未能更新。请先退出旧版，并确认本机已有可用的声桥配对。首次安装需从 Mac 导出配对包。", false)
				return
			}
		} else {
			pair, err := os.ReadFile(filepath.Join(filepath.Dir(self), "Shengqiao.pair"))
			if err != nil || len(pair) != 32 {
				box("请从 Mac 的声桥菜单导出 Windows 配对包，并将整个 ZIP 解压后再运行。", false)
				return
			}
			if !box("仅使用你亲自在 Mac 上导出的配对包。\n\n安装到当前用户的本地应用目录并在登录时启动？连接已配对的 Mac 后，将持续向它发送此电脑的系统播放声音，包括通知和通话中听到的声音。不会采集麦克风。\n\n可从任务栏托盘暂停、退出或取消自启。", true) {
				return
			}
			if !installFiles(self, dir, pair) {
				box("安装未完成。请退出旧版并检查当前用户的目录写入权限。", false)
				return
			}
			if !startup(exe) {
				box("未能设置登录启动。仍可手动运行本地应用目录中的 Shengqiao.exe。", false)
			}
		}
		// Release the installer lock before starting the installed executable.
		syscall.CloseHandle(syscall.Handle(handle))
		p, err := launchInstalled(exe)
		if err != nil {
			box("已安装，但启动失败。请从本地应用目录启动声桥。", false)
		} else {
			p.Process.Release()
		}
		os.Exit(0)
	}
	raw, err := os.ReadFile(keyfile)
	key := protect(raw, false)
	if err != nil || len(key) != 32 {
		box("配对信息不可用，请从 Mac 重新导出并安装配对包。", false)
		return
	}
	tray(secret(key), keyfile, exe)
}

type point struct{ x, y int32 }
type message struct {
	wnd     uintptr
	id      uint32
	w, l    uintptr
	stamp   uint32
	pt      point
	private uint32
}
type iconData struct {
	size                uint32
	wnd                 uintptr
	id, flags, callback uint32
	icon                uintptr
	tip                 [128]uint16
	status, mask        uint32
	info                [256]uint16
	version             uint32
	title               [64]uint16
	infoFlags           uint32
	guid                syscall.GUID
	balloon             uintptr
}

func tray(k secret, keyfile, exe string) {
	const event = 0x8001
	win, _, _ := user.NewProc("CreateWindowExW").Call(0, uintptr(unsafe.Pointer(text("STATIC"))), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
	if win == 0 {
		box("无法创建托盘窗口。", false)
		return
	}
	defer user.NewProc("DestroyWindow").Call(win)
	taskbar, _, _ := user.NewProc("RegisterWindowMessageW").Call(uintptr(unsafe.Pointer(text("TaskbarCreated"))))
	// Handle notifications delivered by SendMessage as well as queued ones.
	var orig uintptr
	callback := syscall.NewCallback(func(hwnd uintptr, msg uint32, w, l uintptr) uintptr {
		if msg == event || msg == uint32(taskbar) && taskbar != 0 {
			user.NewProc("PostMessageW").Call(hwnd, 0x8002, uintptr(msg), l)
			return 0
		}
		if msg == 2 {
			user.NewProc("PostQuitMessage").Call(0)
		}
		v, _, _ := user.NewProc("CallWindowProcW").Call(orig, hwnd, uintptr(msg), w, l)
		return v
	})
	orig, _, _ = user.NewProc("SetWindowLongPtrW").Call(win, ^uintptr(3), callback)
	if orig == 0 {
		box("托盘消息初始化失败，未开启发送。", false)
		return
	}
	ico, _, _ := user.NewProc("LoadIconW").Call(0, 32512)
	data := iconData{wnd: win, id: 1, flags: 7, callback: event, icon: ico}
	data.size = uint32(unsafe.Sizeof(data))
	show := func(action uintptr) bool {
		tip, _ := syscall.UTF16FromString("声桥 · " + state.Load().(string))
		copy(data.tip[:], tip)
		r, _, _ := shell.NewProc("Shell_NotifyIconW").Call(action, uintptr(unsafe.Pointer(&data)))
		return r != 0
	}
	var cancel context.CancelFunc
	var stopped chan struct{}
	start := func() {
		ctx, c := context.WithCancel(context.Background())
		cancel = c
		stopped = make(chan struct{})
		state.Store("等待 Mac")
		go func() {
			defer close(stopped)
			for ctx.Err() == nil {
				conn, err := listenSender(nil)
				if err == nil {
					runSender(ctx, conn, k, broadcasts, capturePC, func(s string) { state.Store(s) })
					return
				}
				state.Store("网络不可用，正在重试")
				select {
				case <-ctx.Done():
					return
				case <-time.After(2 * time.Second):
				}
			}
		}()
	}
	stop := func() {
		if cancel != nil {
			cancel()
			<-stopped
			cancel = nil
		}
		state.Store("已暂停")
	}
	state.Store("准备连接")
	// Explorer may still be starting when the login item runs.
	visible := false
	for i := 0; i < 20; i++ {
		if show(0) {
			visible = true
			break
		}
		time.Sleep(500 * time.Millisecond)
	}
	if !visible {
		box("无法显示声桥托盘图标，未开启发送。", false)
		return
	}
	defer show(2)
	start()
	defer stop()

	user.NewProc("SetTimer").Call(win, 1, 2000, 0)
	get := user.NewProc("GetMessageW")
	for {
		var msg message
		r, _, _ := get.Call(uintptr(unsafe.Pointer(&msg)), 0, 0, 0)
		if int32(r) <= 0 {
			return
		}
		switch {
		case msg.id == 0x113:
			show(1)
		case msg.id == 0x8002 && msg.w == taskbar && taskbar != 0:
			show(0)
		case msg.id == 0x8002 && msg.w == event && (msg.l == 0x205 || msg.l == 0x202):
			menu, _, _ := user.NewProc("CreatePopupMenu").Call()
			add := func(flags, id uintptr, s string) {
				user.NewProc("AppendMenuW").Call(menu, flags, id, uintptr(unsafe.Pointer(text(s))))
			}
			add(1, 0, "声桥 "+senderVersion+"  ·  "+state.Load().(string))
			add(0x800, 0, "")
			if cancel == nil {
				add(0, 1, "恢复发送")
			} else {
				add(0, 1, "暂停发送")
			}
			registered := startsAtLogin(exe)
			if registered {
				add(0, 2, "取消登录启动")
			} else {
				add(0, 2, "开启登录启动")
			}
			add(0, 3, "取消配对并停止自启…")
			add(0, 4, "退出")
			var pt point
			user.NewProc("GetCursorPos").Call(uintptr(unsafe.Pointer(&pt)))
			user.NewProc("SetForegroundWindow").Call(win)
			cmd, _, _ := user.NewProc("TrackPopupMenu").Call(menu, 0x102, uintptr(pt.x), uintptr(pt.y), 0, win, 0)
			user.NewProc("DestroyMenu").Call(menu)
			switch cmd {
			case 1:
				if cancel == nil {
					start()
				} else {
					stop()
				}
				show(1)
			case 2:
				if !registered {
					if !startup(exe) {
						box("登录启动设置失败。", false)
					}
				} else if startup("") {
					box("已取消登录启动。可以双击本地应用目录中的 Shengqiao.exe 手动启动。", false)
				} else {
					box("取消自启失败。", false)
				}
			case 3:
				if box("要清除本机配对信息并取消登录启动吗？", true) {
					stop()
					removed := startup("")
					if os.Remove(keyfile) != nil || !removed {
						box("未能完全清除，请检查启动应用和本地应用目录。", false)
					}
					return
				}
			case 4:
				return
			}
		default:
			user.NewProc("DispatchMessageW").Call(uintptr(unsafe.Pointer(&msg)))
		}
	}
}
