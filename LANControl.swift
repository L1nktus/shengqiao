import AppKit
import CoreAudio
import Security
import ServiceManagement

struct LANOutput {
    let id: AudioDeviceID
    let uid: String
    let name: String
    let multi: Bool

    static func available() -> [LANOutput] {
        var address = AudioObjectPropertyAddress(mSelector: kAudioHardwarePropertyDevices,
            mScope: kAudioObjectPropertyScopeGlobal, mElement: kAudioObjectPropertyElementMain)
        var size: UInt32 = 0
        let system = AudioObjectID(kAudioObjectSystemObject)
        guard AudioObjectGetPropertyDataSize(system, &address, 0, nil, &size) == noErr,
              size > 0, size < 1 << 20 else { return [] }
        var devices = [AudioDeviceID](repeating: 0, count: Int(size)/4)
        guard AudioObjectGetPropertyData(system, &address, 0, nil, &size, &devices) == noErr else { return [] }
        return devices.prefix(Int(size)/4).compactMap { id in
            func property(_ selector: AudioObjectPropertySelector) -> AnyObject? {
                var a = AudioObjectPropertyAddress(mSelector: selector, mScope: kAudioObjectPropertyScopeGlobal,
                                                   mElement: kAudioObjectPropertyElementMain)
                var value: Unmanaged<AnyObject>?
                var n = UInt32(MemoryLayout.size(ofValue: value))
                guard AudioObjectGetPropertyData(id, &a, 0, nil, &n, &value) == noErr else { return nil }
                return value?.takeRetainedValue()
            }
            var output = AudioObjectPropertyAddress(mSelector: kAudioDevicePropertyStreams,
                mScope: kAudioDevicePropertyScopeOutput, mElement: kAudioObjectPropertyElementMain)
            var bytes: UInt32 = 0
            guard AudioObjectGetPropertyDataSize(id, &output, 0, nil, &bytes) == noErr, bytes > 0,
                  let uid = property(kAudioDevicePropertyDeviceUID) as? String,
                  let name = property(kAudioObjectPropertyName) as? String else { return nil }
            let config = property(kAudioAggregateDevicePropertyComposition) as? NSDictionary
            return LANOutput(id: id, uid: uid, name: name, multi: (config?["stacked"] as? NSNumber)?.boolValue == true)
        }
    }

    // Follow media output, not the separate alert/sound-effects device.
    static func defaultID() -> AudioDeviceID {
        var address = AudioObjectPropertyAddress(mSelector: kAudioHardwarePropertyDefaultOutputDevice,
            mScope: kAudioObjectPropertyScopeGlobal, mElement: kAudioObjectPropertyElementMain)
        var id = AudioDeviceID(kAudioObjectUnknown)
        var size = UInt32(MemoryLayout.size(ofValue: id))
        guard AudioObjectGetPropertyData(AudioObjectID(kAudioObjectSystemObject), &address,
                                         0, nil, &size, &id) == noErr else { return 0 }
        return id
    }

    static func select(_ available: [LANOutput], saved: String?, defaultID: AudioDeviceID) -> LANOutput? {
        if let saved = saved { return available.first { $0.uid == saved } }
        return available.first { defaultID != 0 && $0.id == defaultID }
    }
}

enum PairKit {
    static func export(resources: URL, destination: URL, key: Data) throws {
        let fm = FileManager.default
        let dir = fm.temporaryDirectory.appendingPathComponent(UUID().uuidString, isDirectory: true)
        try fm.createDirectory(at: dir, withIntermediateDirectories: false, attributes: [.posixPermissions: 0o700])
        defer { try? fm.removeItem(at: dir) }
        let pairing = dir.appendingPathComponent("Shengqiao.pair")
        guard key.count == 32, fm.createFile(atPath: pairing.path, contents: key, attributes: [.posixPermissions: 0o600]) else {
            throw CocoaError(.fileWriteUnknown)
        }
        let archive = dir.appendingPathComponent("kit.zip")
        let task = Process()
        task.executableURL = URL(fileURLWithPath: "/usr/bin/zip")
        task.arguments = ["-q", "-j", archive.path, pairing.path] +
            ["Shengqiao.exe", "GO-LICENSE.txt", "Windows.txt", "LICENSE"].map { resources.appendingPathComponent($0).path }
        try task.run()
        task.waitUntilExit()
        guard task.terminationStatus == 0 else { throw CocoaError(.fileWriteUnknown) }
        try fm.setAttributes([.posixPermissions: 0o600], ofItemAtPath: archive.path)
        if fm.fileExists(atPath: destination.path) {
            _ = try fm.replaceItemAt(destination, withItemAt: archive, backupItemName: nil, options: .usingNewMetadataOnly)
        } else {
            try fm.moveItem(at: archive, to: destination)
        }
    }
}

// Only named numeric counters can reach logs and the local status socket.
// In particular, never forward the helper's arbitrary JSON, device UID or key.
enum LANMetrics {
    static let fields = ["OutputOpen", "Queue", "GoalMs", "Received", "Lost", "Patched", "Late", "Resets",
                         "Recovered", "Gaps", "MaxGapMs", "Stalls", "ConcealedMs", "UnfilledMs",
                         "IngressTiming", "IngressGapMs", "ReadWaitMs", "OpenMs", "Reordered", "LongGaps", "TrimmedMs"]
    static func filtered(_ msg: [String: Any]) -> [String: NSNumber] {
        var data = [String: NSNumber]()
        for name in fields {
            if let n = msg[name] as? NSNumber, n.doubleValue.isFinite, n.doubleValue >= 0 {
                data[name] = name == "Queue" ? NSNumber(value: n.doubleValue.rounded()) : n
            }
        }
        return data
    }
}

// Owns only LAN playback. Never forwards commands to the Bluetooth broker.
final class LANControl: NSObject, NSMenuDelegate {
    private let settings: UserDefaults
    private let keyURL: URL
    private let toggle = NSMenuItem(title: "局域网接收", action: #selector(toggleLAN), keyEquivalent: "")
    private let row = ReceiverRow(.lan)
    private var statusTitle = "点按导出 Windows 配对包"
    private let options = NSMenu()
    private let route = NSMenuItem(title: "局域网输出", action: nil, keyEquivalent: "")
    private let repair = NSMenuItem(title: "修复 Windows 配对文件权限…", action: #selector(repairKey), keyEquivalent: "")
    private let forget = NSMenuItem(title: "撤销 Windows 配对…", action: #selector(revoke), keyEquivalent: "")
    private let login = NSMenuItem(title: "登录时启动声桥", action: #selector(toggleLogin), keyEquivalent: "")
    private var timer: Timer?
    private var task: Process?
    private var writer: FileHandle?
    private var selected: LANOutput?
    private var enabled: Bool { settings.bool(forKey: "lan.enabled") }
    private var paired: Bool { FileManager.default.fileExists(atPath: keyURL.path) }
    private var sleeping = false
    private var retry = Date.distantPast
    private var routeListener: AudioObjectPropertyListenerBlock?
    private var watchingDevices = false
    private var watchingDefault = false
    private var defaultOutput = AudioObjectPropertyAddress(mSelector: kAudioHardwarePropertyDefaultOutputDevice,
        mScope: kAudioObjectPropertyScopeGlobal, mElement: kAudioObjectPropertyElementMain)
    private var devices = AudioObjectPropertyAddress(mSelector: kAudioHardwarePropertyDevices,
        mScope: kAudioObjectPropertyScopeGlobal, mElement: kAudioObjectPropertyElementMain)
    private let system = AudioObjectID(kAudioObjectSystemObject)
    private(set) var state = "off"
    var onChange: (() -> Void)?
    var onDiagnostic: (([String: Any]) -> Void)?
    private(set) var metrics = [String: NSNumber]()
    private var lastSummary = -Double.infinity
    private let logClock = ISO8601DateFormatter()
    var summary: String? { enabled ? statusTitle : nil }
    var active: Bool { state == "playing" || state == "connected" }

    init(settings: UserDefaults, support: URL) {
        self.settings = settings
        keyURL = support.appendingPathComponent("windows.pair")
        super.init()
    }

    func addReceiver(to menu: NSMenu) {
        toggle.target = self
        row.attach(to: toggle)
        menu.addItem(toggle)
        row.update(on: enabled && paired, status: statusTitle)
    }

    func addSettings(to menu: NSMenu) {
        options.autoenablesItems = false
        options.delegate = self
        route.submenu = NSMenu()
        options.addItem(route)
        login.target = self
        options.addItem(login)
        options.addItem(.separator())
        options.addItem(withTitle: "导出 Windows 配对包…", action: #selector(exportKit), keyEquivalent: "").target = self
        repair.target = self
        options.addItem(repair)
        forget.target = self
        options.addItem(forget)
        menu.addItem(withTitle: "局域网设置", action: nil, keyEquivalent: "").submenu = options
    }

    func menuNeedsUpdate(_ menu: NSMenu) {
        if menu === options { refreshMenu() }
    }

    func start() {
        let center = NSWorkspace.shared.notificationCenter
        center.addObserver(self, selector: #selector(sleep), name: NSWorkspace.willSleepNotification, object: nil)
        center.addObserver(self, selector: #selector(wake), name: NSWorkspace.didWakeNotification, object: nil)
        reconcile()
    }
    // No periodic device scans. Listening for changes keeps the saved UID
    // usable after headphones disconnect or the aggregate is re-created.
    private func observeOutputs() {
        guard routeListener == nil else { return }
        let block: AudioObjectPropertyListenerBlock = { [weak self] _, _ in
            guard let self = self, !self.sleeping, self.task != nil else { return }
            self.updateRoute(LANOutput.available())
        }
        routeListener = block
        watchingDevices = AudioObjectAddPropertyListenerBlock(system, &devices, .main, block) == noErr
        watchingDefault = AudioObjectAddPropertyListenerBlock(system, &defaultOutput, .main, block) == noErr
    }
    private func schedule(_ seconds: TimeInterval, watchdog: Bool = false) {
        timer?.invalidate()
        let t = Timer(timeInterval: seconds, repeats: false) { [weak self] _ in
            guard let self = self, !self.sleeping else { return }
            if watchdog {
                self.display("retry", "局域网接收未响应，正在重试")
                self.stop()
            }
            self.reconcile()
        }
        RunLoop.main.add(t, forMode: .common)
        timer = t
    }
    @objc private func sleep() { sleeping = true; stop() }
    @objc private func wake() { sleeping = false; retry = .distantPast; reconcile() }
    func shutdown() {
        sleeping = true; timer?.invalidate(); timer = nil; stop()
        NSWorkspace.shared.notificationCenter.removeObserver(self)
    }

    private func refreshMenu() {
        login.state = SMAppService.mainApp.status == .enabled ? .on : .off
        forget.isEnabled = paired
        repair.isHidden = true
        if paired {
            do { _ = try Self.readKey(keyURL) }
            catch KeyFailure.permissions { repair.isHidden = false }
            catch { /* A damaged or foreign file cannot be fixed with chmod. */ }
        }
        let list = LANOutput.available()
        updateRoute(list)
        route.submenu?.removeAllItems()
        let saved = settings.string(forKey: "lan.output")
        let auto = NSMenuItem(title: "自动（跟随 Mac 输出）", action: #selector(followMac), keyEquivalent: "")
        auto.target = self
        auto.state = saved == nil ? .on : .off
        route.submenu?.addItem(auto)
        route.submenu?.addItem(.separator())
        if saved != nil && selected == nil {
            let missing = NSMenuItem(title: "已锁定 · 等待设备连接", action: nil, keyEquivalent: "")
            missing.state = .on
            route.submenu?.addItem(missing)
        }
        for device in list {
            let item = NSMenuItem(title: device.name, action: #selector(choose(_:)), keyEquivalent: "")
            item.representedObject = device.uid; item.target = self
            item.state = device.uid == saved ? .on : .off
            route.submenu?.addItem(item)
        }
    }
    private func updateRoute(_ list: [LANOutput], notify: Bool = true) {
        let old = selected
        let saved = settings.string(forKey: "lan.output")
        selected = LANOutput.select(list, saved: saved, defaultID: saved == nil ? LANOutput.defaultID() : 0)
        route.title = "局域网输出 · " + (saved == nil ? "自动 · " : "锁定 · ") + (selected?.name ?? "等待设备连接")
        if notify, selected?.id != old?.id || selected?.uid != old?.uid { send() }
    }
    @objc private func followMac() {
        settings.removeObject(forKey: "lan.output")
        refreshMenu()
    }
    @objc private func choose(_ item: NSMenuItem) {
        guard let uid = item.representedObject as? String else { return }
        settings.set(uid, forKey: "lan.output"); refreshMenu()
    }
    @objc private func toggleLogin() {
        do {
            if SMAppService.mainApp.status == .enabled { try SMAppService.mainApp.unregister() }
            else { try SMAppService.mainApp.register() }
            if SMAppService.mainApp.status == .requiresApproval { SMAppService.openSystemSettingsLoginItems() }
        } catch { alert("登录启动设置失败", error.localizedDescription) }
    }
    @objc private func toggleLAN() {
        if !paired { exportKit(); return }
        settings.set(!enabled, forKey: "lan.enabled"); retry = .distantPast; reconcile()
    }
    private func alert(_ title: String, _ message: String) {
        NSApp.activate(ignoringOtherApps: true)
        let a = NSAlert(); a.messageText = title; a.informativeText = message; a.runModal()
    }
    enum KeyFailure: LocalizedError {
        case permissions, invalid
        var errorDescription: String? {
            switch self {
            case .permissions: return "请在局域网设置中选择“修复 Windows 配对文件权限…”"
            case .invalid: return "请检查本机配对文件的所有者和完整性。若无法恢复，可撤销配对后重新导出，Windows 也需重新配对。"
            }
        }
    }
    static func readKey(_ url: URL, repair: Bool = false) throws -> Data {
        let fd = open(url.path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC)
        guard fd >= 0 else { throw KeyFailure.invalid }
        let file = FileHandle(fileDescriptor: fd, closeOnDealloc: true)
        defer { try? file.close() }
        var st = stat()
        guard fstat(fd, &st) == 0, st.st_mode & S_IFMT == S_IFREG,
              st.st_uid == getuid(), st.st_nlink == 1, st.st_size == 32 else { throw KeyFailure.invalid }
        if st.st_mode & 0o7777 != 0o600 {
            guard repair, fchmod(fd, 0o600) == 0, fstat(fd, &st) == 0,
                  st.st_mode & 0o7777 == 0o600 else { throw KeyFailure.permissions }
        }
        guard let bytes = try file.read(upToCount: 33), bytes.count == 32 else { throw KeyFailure.invalid }
        return bytes
    }
    @objc private func repairKey() {
        NSApp.activate(ignoringOtherApps: true)
        let a = NSAlert()
        a.messageText = "修复 Windows 配对文件权限？"
        a.informativeText = "保留原配对，只将文件权限设为本人可读写。如果密钥可能已经外泄，请取消并撤销配对，再重新配对。"
        a.addButton(withTitle:"取消")
        a.addButton(withTitle:"修复权限")
        guard a.runModal() == .alertSecondButtonReturn else { return }
        do {
            _ = try Self.readKey(keyURL, repair:true)
            retry = .distantPast
            reconcile()
            alert("权限已修复", "已保留原配对，Windows 无需重装。")
        } catch { alert("无法修复权限", "请核对配对文件的所有者、完整性和访问权限。") }
    }
    private func key(create: Bool) throws -> Data {
        if !paired && create {
            var bytes = [UInt8](repeating: 0, count: 32)
            guard SecRandomCopyBytes(kSecRandomDefault, bytes.count, &bytes) == errSecSuccess else {
                throw CocoaError(.fileWriteUnknown)
            }
            let fd = open(keyURL.path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0o600)
            guard fd >= 0 else { throw CocoaError(.fileWriteUnknown) }
            let file = FileHandle(fileDescriptor: fd, closeOnDealloc: true)
            do {
                try file.write(contentsOf: Data(bytes))
                try file.synchronize()
                try file.close()
            } catch {
                try? file.close()
                try? FileManager.default.removeItem(at:keyURL)
                throw error
            }
        }
        return try Self.readKey(keyURL)
    }
    @objc private func exportKit() {
        NSApp.activate(ignoringOtherApps: true)
        let panel = NSSavePanel()
        panel.nameFieldStringValue = "声桥-Windows-私人配对包.zip"
        panel.message = "仅交给自己的 Windows 电脑。内含私人配对密钥，请勿分享。解压整个文件夹，运行 Shengqiao.exe，安装后删除压缩包和解压目录。"
        guard panel.runModal() == .OK, let url = panel.url, let resources = Bundle.main.resourceURL else { return }
        do {
            try PairKit.export(resources: resources, destination: url, key: key(create: true))
            settings.set(true, forKey: "lan.enabled"); retry = .distantPast; reconcile()
            NSWorkspace.shared.activateFileViewerSelecting([url])
        } catch { alert("未能导出配对包", error.localizedDescription) }
    }
    @objc private func revoke() {
        let a = NSAlert(); a.messageText = "停止局域网接收并撤销配对？"
        a.informativeText = "原配对包将失效。重新连接时需要导出新包，蓝牙不受影响。"
        a.addButton(withTitle: "取消"); a.addButton(withTitle: "撤销配对")
        guard a.runModal() == .alertSecondButtonReturn else { return }
        settings.set(false, forKey: "lan.enabled"); stop()
        do { try FileManager.default.removeItem(at: keyURL) }
        catch { alert("未能删除原配对密钥", error.localizedDescription) }
        reconcile()
    }

    private func display(_ code: String, _ title: String) {
        let changed = state != code || statusTitle != title
        if changed { row.toolTip = nil }
        state = code
        statusTitle = title
        let warning = ["missing", "output", "busy", "error", "retry"].contains(code)
        row.update(on: code != "off" && enabled, status: title, warning: warning)
        if changed { onChange?() }
    }
    private func reconcile() {
        guard !sleeping else { return }
        guard enabled && paired else {
            stop()
            display("off", paired ? "已关闭 · Windows" : "点按导出 Windows 配对包")
            return
        }
        if task?.isRunning == true { return }
        if Date() < retry { schedule(max(0.1, retry.timeIntervalSinceNow)); return }
        guard let resources = Bundle.main.resourceURL else { return }
        retry = Date().addingTimeInterval(5)
        let process = Process(), input = Pipe(), output = Pipe()
        process.executableURL = resources.appendingPathComponent("lan-receiver")
        process.standardInput = input; process.standardOutput = output; process.standardError = FileHandle.nullDevice
        do {
            let secret = try key(create: false)
            try process.run()
            task = process; writer = input.fileHandleForWriting
            let fd = input.fileHandleForWriting.fileDescriptor
            _ = fcntl(fd, F_SETNOSIGPIPE, 1)
            // A blocked helper must never stall the Bluetooth menu or shutdown.
            _ = fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK)
            observeOutputs()
            updateRoute(LANOutput.available(), notify: false)
            schedule(12, watchdog: true)
            display("waiting", "正在等待 Windows…")
            send(secret)
            let reader = output.fileHandleForReading
            DispatchQueue.global(qos: .utility).async { [weak self] in
                let lines = OutputLines()
                while true {
                    let data = reader.availableData
                    if data.isEmpty { break }
                    for msg in lines.objects(data) {
                        DispatchQueue.main.async { [weak self] in
                            guard let self = self, self.task === process else { return }
                            self.receive(msg)
                        }
                    }
                }
                try? reader.close()
                DispatchQueue.main.async { [weak self] in
                    guard let self = self, self.task === process else { return }
                    self.helperFailed()
                }
            }
        } catch {
            if let failure = error as? KeyFailure {
                display("error", failure == .permissions ? "请在局域网设置修复配对权限" : "本机配对文件异常，请检查")
                row.toolTip = failure.localizedDescription
            } else {
                display("error", "启动失败，请检查局域网助手")
                row.toolTip = error.localizedDescription
            }
            schedule(5)
        }
    }
    private func receive(_ msg: [String: Any]) {
        let opened = msg["OutputOpen"] as? Bool == true
        schedule(opened ? 12 : 45, watchdog: true)
        if !watchingDevices || (!watchingDefault && settings.string(forKey: "lan.output") == nil) {
            updateRoute(LANOutput.available())
            guard task != nil else { return } // a failed send already scheduled a retry
        }
        let code = msg["State"] as? String ?? "waiting"
        let titles = ["waiting":"等待 Windows 自动连接", "missing":"请检查局域网输出设备",
                      "connected":"Windows 已连接 · 等待声音", "playing":"Windows 正在播放",
                      "output":"输出不可用，正在重试", "busy":"局域网端口已被占用"]
        let current = LANMetrics.filtered(msg)
        let changed = ["Stalls", "Lost", "Gaps", "Resets", "UnfilledMs", "ConcealedMs", "OutputOpen",
                       "LongGaps", "Reordered", "TrimmedMs", "Recovered", "Late"]
            .contains { metrics[$0] != current[$0] }
        let now = ProcessInfo.processInfo.systemUptime
        if changed || code != state || (opened && now - lastSummary >= 60) {
            var record: [String: Any] = current
            record["event"] = "lan"
            record["state"] = titles[code] == nil ? "unknown" : code
            record["time"] = logClock.string(from: Date())
            onDiagnostic?(record)
            lastSummary = now
        }
        metrics = current
        display(code, titles[code] ?? "正在连接…")
        if let lost = msg["Lost"] as? Int, let late = msg["Late"] as? Int,
           let queue = msg["Queue"] as? Double {
            let recovered = msg["Recovered"] as? Int ?? 0
            let patched = current["Patched"]?.intValue ?? 0
            let stalls = current["Stalls"]?.intValue ?? 0
            let bridged = current["ConcealedMs"]?.intValue ?? 0
            let unfilled = current["UnfilledMs"]?.intValue ?? 0
            let reordered = current["Reordered"]?.intValue ?? 0
            let hint = "Windows 输入排队约 \(Int(queue)) 毫秒 · 缓冲耗尽 \(stalls) 次\n临时补音 \(bridged) 毫秒 · 未覆盖 \(unfilled) 毫秒\n修复 \(recovered) 包 · 按时排回 \(reordered) 包 · 波形补齐 \(patched) 包 · 补静音 \(max(0, lost - patched)) 包 · 迟到 \(late) 包"
            if row.toolTip != hint { row.toolTip = hint }
        }
    }
    private func send(_ secret: Data? = nil) {
        guard let writer = writer else { return }
        var cmd: [String: Any] = ["Volume": 100, "Device": Int(selected?.id ?? 0), "UID": selected?.uid ?? ""]
        if let secret = secret { cmd["Key"] = secret.base64EncodedString() }
        do {
            var data = try JSONSerialization.data(withJSONObject: cmd)
            data.append(10); try writer.write(contentsOf: data)
        } catch { helperFailed() }
    }
    private func helperFailed() {
        stop()
        guard enabled && !sleeping else { return }
        display("retry", "局域网连接中断，正在重试")
        schedule(1)
    }
    private func stop() {
        metrics.removeAll()
        timer?.invalidate(); timer = nil
        if let listener = routeListener {
            if watchingDevices { AudioObjectRemovePropertyListenerBlock(system, &devices, .main, listener) }
            if watchingDefault { AudioObjectRemovePropertyListenerBlock(system, &defaultOutput, .main, listener) }
            watchingDevices = false
            watchingDefault = false
            routeListener = nil
        }
        try? writer?.close(); writer = nil
        if let p = task, p.isRunning { p.terminate() }
        task = nil
    }
}
