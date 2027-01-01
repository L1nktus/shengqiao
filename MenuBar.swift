import AppKit
import CoreBluetooth

final class OutputLines {
    var pending = Data()
    func objects(_ data: Data) -> [[String: Any]] {
        pending.append(data)
        var result: [[String: Any]] = []
        while let range = pending.firstRange(of: Data([10])) {
            let line = pending.subdata(in: 0..<range.lowerBound)
            pending.removeSubrange(0..<range.upperBound)
            if let object = try? JSONSerialization.jsonObject(with: line) as? [String: Any] { result.append(object) }
        }
        if pending.count > 65536 { pending.removeAll() }
        return result
    }
}

// Both receiver rows forward their actions through the original menu item.
// The switch is the accessible control. The rest of the row is its hit area.
final class ReceiverRow: NSView {
    enum Kind { case bluetooth, lan }
    private let kind: Kind
    private let title = NSTextField(labelWithString: "")
    private let detail = NSTextField(labelWithString: "")
    let control = NSSwitch()
    private let hitArea = NSButton()
    private weak var item: NSMenuItem?
    private var hovered = false
    private var on = false
    private var warning = false

    init(_ kind: Kind) {
        self.kind = kind
        super.init(frame: NSRect(x: 0, y: 0, width: 320, height: 60))
        autoresizingMask = [.width]
        title.font = .systemFont(ofSize: 15, weight: .semibold)
        detail.font = .systemFont(ofSize: 12)
        detail.textColor = .secondaryLabelColor
        control.sizeToFit()
        control.frame.origin = NSPoint(x: bounds.width - 16 - control.frame.width,
                                       y: floor((bounds.height - control.frame.height) / 2))
        control.autoresizingMask = [.minXMargin]
        let textWidth = control.frame.minX - 64 - 8
        title.frame = NSRect(x: 64, y: 30, width: textWidth, height: 21)
        detail.frame = NSRect(x: 64, y: 10, width: textWidth, height: 18)
        for label in [title, detail] {
            label.autoresizingMask = [.width]
            label.lineBreakMode = .byTruncatingTail
            label.setAccessibilityElement(false)
            addSubview(label)
        }
        hitArea.frame = bounds
        hitArea.autoresizingMask = [.width, .height]
        hitArea.isTransparent = true
        hitArea.setAccessibilityElement(false)
        hitArea.focusRingType = .none
        for button: NSControl in [hitArea, control] {
            button.target = self
            button.action = #selector(activate)
            addSubview(button)
        }
        addTrackingArea(NSTrackingArea(rect: .zero, options: [.activeAlways, .inVisibleRect, .mouseEnteredAndExited],
                                       owner: self, userInfo: nil))
    }
    required init?(coder: NSCoder) { fatalError() }

    func attach(to item: NSMenuItem) {
        self.item = item
        item.view = self
        title.stringValue = item.title
        control.setAccessibilityLabel(item.title)
    }

    func update(on: Bool, status: String, enabled: Bool = true, warning: Bool = false) {
        let state: NSControl.StateValue = on ? .on : .off
        if item?.state != state { item?.state = state }
        if control.state != state { control.state = state }
        if enabled != control.isEnabled {
            item?.isEnabled = enabled
            control.isEnabled = enabled
            hitArea.isEnabled = enabled
            alphaValue = enabled ? 1 : 0.65
        }
        if on != self.on || warning != self.warning {
            self.on = on
            self.warning = warning
            detail.textColor = warning ? .systemRed : .secondaryLabelColor
            needsDisplay = true
        }
        if detail.stringValue != status {
            detail.stringValue = status
            control.setAccessibilityHelp(status)
        }
    }

    @objc private func activate() {
        guard let item = item, let menu = item.menu, item.isEnabled else { return }
        // The controller owns the state even when pairing or permission is cancelled.
        control.state = item.state
        let index = menu.index(of: item)
        guard index >= 0 else { return }
        menu.cancelTrackingWithoutAnimation()
        menu.performActionForItem(at: index)
    }

    override var acceptsFirstResponder: Bool { control.isEnabled }
    override func keyDown(with event: NSEvent) {
        // A custom NSMenuItem view handles Return, keypad Enter and Space itself.
        if let key = event.charactersIgnoringModifiers, ["\r", "\u{3}", " "].contains(key),
           event.modifierFlags.intersection([.command, .control, .option]).isEmpty {
            if !event.isARepeat { activate() }
        } else {
            super.keyDown(with: event)
        }
    }
    override func mouseEntered(with event: NSEvent) { hovered = true; needsDisplay = true }
    override func mouseExited(with event: NSEvent) { hovered = false; needsDisplay = true }
    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        hovered = false
        needsDisplay = true
    }
    override func draw(_ dirtyRect: NSRect) {
        if (hovered || item?.isHighlighted == true) && control.isEnabled {
            NSColor.labelColor.withAlphaComponent(0.08).setFill()
            NSBezierPath(roundedRect: bounds.insetBy(dx: 6, dy: 1), xRadius: 12, yRadius: 12).fill()
        }
        let tint: NSColor = kind == .bluetooth ? .systemBlue : .systemTeal
        let circle = NSRect(x: 16, y: 12, width: 36, height: 36)
        let ink: NSColor = on ? .white : tint
        (on ? (kind == .bluetooth ? NSColor.systemBlue : NSColor(srgbRed: 0.0, green: 0.53, blue: 0.56, alpha: 1))
            : tint.withAlphaComponent(0.14)).setFill()
        NSBezierPath(ovalIn: circle).fill()
        ink.setStroke()
        let mark = NSBezierPath()
        mark.lineWidth = 2
        mark.lineCapStyle = .round
        mark.lineJoinStyle = .round
        if kind == .bluetooth {
            mark.move(to: NSPoint(x: 28, y: 36))
            for p in [(40,25),(34,20),(34,40),(40,35),(28,24)] {
                mark.line(to: NSPoint(x: p.0, y: p.1))
            }
        } else {
            mark.appendRoundedRect(NSRect(x: 24, y: 25, width: 20, height: 14), xRadius: 2.5, yRadius: 2.5)
            mark.move(to: NSPoint(x: 34, y: 25)); mark.line(to: NSPoint(x: 34, y: 21))
            mark.move(to: NSPoint(x: 30, y: 21)); mark.line(to: NSPoint(x: 38, y: 21))
        }
        mark.stroke()
    }
}

final class SliderRow: NSView {
    let slider: NSSlider
    let label = NSTextField(labelWithString: "")
    let valueLabel = NSTextField(labelWithString: "")
    var changed: ((Double) -> Void)?
    init(title: String, minimum: Double, maximum: Double, value: Double, width: CGFloat = 320) {
        slider = NSSlider(value: value, minValue: minimum, maxValue: maximum, target: nil, action: nil)
        super.init(frame: NSRect(x: 0, y: 0, width: width, height: 56))
        label.stringValue = title
        label.lineBreakMode = .byTruncatingTail
        label.font = .systemFont(ofSize: 12, weight: .medium)
        label.frame = NSRect(x: 16, y: 32, width: width - 100, height: 18)
        valueLabel.font = .monospacedDigitSystemFont(ofSize: 12, weight: .regular)
        valueLabel.alignment = .right
        valueLabel.frame = NSRect(x: width - 80, y: 32, width: 64, height: 18)
        slider.frame = NSRect(x: 14, y: 5, width: width - 28, height: 25)
        slider.target = self; slider.action = #selector(slid); slider.isContinuous = true
        slider.setAccessibilityLabel(title)
        addSubview(label); addSubview(valueLabel); addSubview(slider); update(value)
    }
    required init?(coder: NSCoder) { fatalError() }
    func update(_ value: Double) {
        if slider.doubleValue != value { slider.doubleValue = value }
        let text = "\(Int(value.rounded()))%"
        if valueLabel.stringValue != text { valueLabel.stringValue = text }
    }
    @objc private func slid() { update(slider.doubleValue); changed?(slider.doubleValue) }
}

final class BluetoothMixerApp: NSObject, NSApplicationDelegate, NSMenuDelegate, CBCentralManagerDelegate {
    private let settings = UserDefaults.standard
    private lazy var lan = LANControl(settings: settings, support: support)
    private var statusItem: NSStatusItem!
    private let menu = NSMenu()
    private let bluetoothRow = ReceiverRow(.bluetooth)
    private let toggleItem = NSMenuItem(title: "蓝牙接收", action: #selector(toggle), keyEquivalent: "")
    private let refreshItem = NSMenuItem(title: "刷新蓝牙音频缓冲", action: #selector(refreshBuffers), keyEquivalent: "")
    private let pairedItem = NSMenuItem(title: "已记住 0 台设备", action: nil, keyEquivalent: "")
    private let manageItem = NSMenuItem(title: "管理已记住的设备…", action: #selector(manageDevices), keyEquivalent: "")
    private let bluetoothNameItem = NSMenuItem(title: "蓝牙名称…", action: #selector(renameBluetooth), keyEquivalent: "")
    private var bluetoothName: String {
        guard let value = settings.string(forKey: "bluetoothName"), !value.isEmpty,
              value.utf8.count <= 64, !value.contains("00:00:00:00:00:00"),
              value.rangeOfCharacter(from: CharacterSet.controlCharacters.union(.newlines)) == nil else {
            return "Mac Switch Speaker"
        }
        return value
    }
    private let pairingItem = NSMenuItem(title: "允许新蓝牙设备配对", action: #selector(togglePairing), keyEquivalent: "")
    private let autoStopItem = NSMenuItem(title: "断开后自动关闭蓝牙接收", action: #selector(toggleAutoStop), keyEquivalent: "")
    private let renameItem = NSMenuItem(title: "设置音源备注…", action: #selector(renameSource), keyEquivalent: "")
    private let volumeSection = NSMenuItem.separator()
    private var sourceItems: [NSMenuItem] = []
    private var sourceRows: [Int: SliderRow] = [:]
    private var sources: [[String: Any]] = []
    private var sourceVolumes: [String: Double] = [:]
    private var appliedSources = [Int: String]()
    private var runner: Process?
    private var input: FileHandle?
    private let receiving = ReceivingControl()
    private var controlServer: LocalControlServer?
    private var permissionManager: CBCentralManager?
    private var permissionPending = false
    private var phase: String { receiving.phase.rawValue }
    private var lastError: String?
    private var recordError: String?
    private var trustWarning: String?
    private var cancelReader: DispatchSemaphore?
    private static let stopTimeout: TimeInterval = 25
    private static let killGrace: TimeInterval = 2
    private var quitting = false
    private var ready = false
    private var needsPairing = false
    private var pairing = true
    private var logHandle: FileHandle?
    private var replayTask: Process?
    private var timingSaved = false
    private func cancelReplay() {
        if let task = replayTask, task.isRunning { task.terminate() }
        replayTask = nil
    }
    private func compareTiming() {
        guard timingSaved, restored, !quitting, lastError == nil,
              runner == nil, receiving.phase == .off, let resources = Bundle.main.resourceURL else { return }
        let task = Process()
        task.executableURL = resources.appendingPathComponent("timing-replay")
        task.arguments = [support.path]
        task.qualityOfService = .background
        task.standardInput = FileHandle.nullDevice
        task.standardOutput = FileHandle.nullDevice
        task.standardError = FileHandle.nullDevice
        do { try task.run(); replayTask = task } catch { replayTask = nil }
    }
    private var restored = false
    private var lastSummary = -Double.infinity
    private var summaryKey = ""
    private let logClock = ISO8601DateFormatter()
    private var shownSymbol = ""
    private var shownSummary = ""
    private static let logLimit = 4 * 1024 * 1024
    // Pin the directory for both opening and rotation. Never follow a link
    // or recursively delete a directory at either of the two log names.
    private func openLog(rotate: Bool = false) throws -> FileHandle {
        let dir = Darwin.open(logs.path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC)
        guard dir >= 0 else { throw POSIXError(.EACCES) }
        defer { Darwin.close(dir) }
        var st = stat()
        guard fstat(dir, &st) == 0, st.st_uid == getuid(), fchmod(dir, 0o700) == 0 else {
            throw POSIXError(.EACCES)
        }
        func checked(_ flags: Int32) throws -> FileHandle {
            let fd = openat(dir, "receiver.log", O_WRONLY | O_APPEND | O_CREAT | O_NOFOLLOW |
                            O_NONBLOCK | O_CLOEXEC | flags, mode_t(0o600))
            guard fd >= 0 else { throw POSIXError(.EACCES) }
            guard fstat(fd, &st) == 0, (st.st_mode & S_IFMT) == S_IFREG,
                  st.st_uid == getuid(), st.st_nlink == 1, fchmod(fd, 0o600) == 0 else {
                Darwin.close(fd)
                throw POSIXError(.EACCES)
            }
            return FileHandle(fileDescriptor: fd, closeOnDealloc: true)
        }
        let current = try checked(0)
        let length = try current.seekToEnd()
        if !rotate && length < UInt64(Self.logLimit) { return current }
        try current.close()
        guard renameat(dir, "receiver.log", dir, "receiver.previous.log") == 0 else {
            throw POSIXError(.EACCES)
        }
        return try checked(O_EXCL)
    }
    private func appendLog(_ line: String) {
        guard let handle = logHandle else { return }
        let bytes = Data((line + "\n").utf8)
        do {
            if try handle.offset() + UInt64(bytes.count) >= UInt64(Self.logLimit) {
                try handle.close()
                logHandle = try openLog(rotate: true)
            }
            try logHandle?.write(contentsOf: bytes)
        } catch { logHandle = nil }
    }
    private static let sourceFields: Set<String> = ["id", "bufferMs", "peakBufferMs", "underruns", "playing",
        "rate", "volume", "remote", "droppedFrames", "targetMs", "concealedMs", "unfilledMs"]
    private func logEvent(_ object: [String: Any]) {
        guard let event = object["event"] as? String else { return }
        var safe = object
        if event == "ready" { safe.removeValue(forKey: "name") }
        if event == "sources" {
            let peers = object["sources"] as? [[String: Any]] ?? []
            // A change of buffer target alone is routine. Record transitions
            // and actual failures immediately, then sample steady state.
            let key = peers.map { "\($0["id"] ?? 0)/\($0["playing"] ?? false)/\($0["underruns"] ?? 0)/\($0["droppedFrames"] ?? 0)" }.joined()
                + "/\(object["outputUnderruns"] ?? 0)"
            let now = ProcessInfo.processInfo.systemUptime
            guard key != summaryKey || now - lastSummary >= (peers.isEmpty ? 120 : 30) else { return }
            lastSummary = now; summaryKey = key
            safe = ["event": event, "time": logClock.string(from: Date())]
            for name in ["clipped", "connectionAttempt", "outputMs", "outputUnderruns", "paired", "outputContentions"] {
                safe[name] = object[name] as? NSNumber
            }
            safe["sources"] = peers.map { peer in
                peer.filter { Self.sourceFields.contains($0.key) && $0.value is NSNumber }
            }
        }
        if let bytes = try? JSONSerialization.data(withJSONObject: safe),
           let line = String(data: bytes, encoding: .utf8) { appendLog(line) }
    }
    private let ioQueue = DispatchQueue(label: "BluetoothMixer.output")
    private var sessionID = UUID()
    private var statusTimer: Timer?
    private var lastOutput = Date()
    private let support: URL
    private let logs: URL

    override init() {
        let library = FileManager.default.urls(for: .libraryDirectory, in: .userDomainMask)[0]
        support = library.appendingPathComponent("Application Support/BluetoothMixer", isDirectory: true)
        logs = library.appendingPathComponent("Logs/BluetoothMixer", isDirectory: true)
        super.init()
    }
    func applicationDidFinishLaunching(_ notification: Notification) {
        NSApp.setActivationPolicy(.accessory)
        do {
            try FileManager.default.createDirectory(at: support, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
            try FileManager.default.createDirectory(at: logs, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
            logHandle = try openLog()
        } catch { lastError = "无法打开应用数据目录：\(error.localizedDescription)" }
        pairing = settings.object(forKey: "pairing") == nil ? true : settings.bool(forKey: "pairing")
        settings.register(defaults: ["autoStopOnDisconnect": true])
        receiving.autoStopEnabled = settings.bool(forKey: "autoStopOnDisconnect")
        sourceVolumes = settings.dictionary(forKey: "sourceVolumes") as? [String: Double] ?? [:]
        pairedItem.title = "已记住 \(settings.integer(forKey: "pairedCount")) 台设备"
        buildMenu()
        statusItem = NSStatusBar.system.statusItem(withLength: NSStatusItem.variableLength)
        statusItem.menu = menu; updateStatus()
        receiving.onStart = { [weak self] in self?.startProcess() }
        receiving.onStop = { [weak self] in self?.stopProcess() }
        receiving.onChange = { [weak self] in self?.updateStatus() }
        do {
            try FileManager.default.setAttributes([.posixPermissions: 0o700], ofItemAtPath: support.path)
            let server = LocalControlServer()
            try server.start(at: support.appendingPathComponent("control.sock")) { [weak self] command, reply in
                guard let self = self else { reply(["ok": false, "code": "app_exiting"]); return }
                self.handleControl(command, reply: reply)
            }
            controlServer = server
        } catch {
            if let issue = error as? POSIXError, issue.code == .EADDRINUSE {
                NSApp.terminate(nil); return
            }
            if (error as? POSIXError)?.code == .ENAMETOOLONG {
                lastError = "主目录路径太长，快捷指令不可用，仍可使用菜单"
                updateStatus()
            }
            appendLog("CONTROL_SERVER_ERROR \(error.localizedDescription)")
        }
        lan.onChange = { [weak self] in self?.updateStatus() }
        lan.onDiagnostic = { [weak self] in self?.logEvent($0) }
        lan.start()
        NSWorkspace.shared.notificationCenter.addObserver(self, selector: #selector(willSleep), name: NSWorkspace.willSleepNotification, object: nil)
        if CommandLine.arguments.contains("--resume-receive") {
            DispatchQueue.main.async { [weak self] in self?.receiving.request(true) }
        }
    }
    private func buildMenu() {
        menu.delegate = self; menu.autoenablesItems = false
        toggleItem.target = self
        bluetoothRow.attach(to: toggleItem)
        menu.addItem(toggleItem)
        lan.addReceiver(to: menu)
        menu.addItem(volumeSection)
        volumeSection.isHidden = true

        menu.addItem(.separator())
        let bluetooth = NSMenu()
        bluetooth.autoenablesItems = false
        pairedItem.isEnabled = false
        bluetooth.addItem(pairedItem)
        bluetoothNameItem.target = self
        bluetooth.addItem(bluetoothNameItem)
        manageItem.target = self
        bluetooth.addItem(manageItem)
        renameItem.target = self
        bluetooth.addItem(renameItem)
        refreshItem.target = self
        refreshItem.toolTip = "丢弃积压的旧声音，短暂停顿后继续播放，保留连接和音量设置。"
        bluetooth.addItem(refreshItem)
        bluetooth.addItem(.separator())
        pairingItem.target = self
        pairingItem.toolTip = "只控制陌生设备。关闭后，已记住的设备仍可重连。若设备丢失原配对，请临时打开此项。"
        bluetooth.addItem(pairingItem)
        autoStopItem.target = self
        autoStopItem.toolTip = "最后一台音源断开 20 秒后恢复系统蓝牙。等待期间重连会取消关闭。"
        bluetooth.addItem(autoStopItem)
        menu.addItem(withTitle: "蓝牙设置", action: nil, keyEquivalent: "").submenu = bluetooth
        lan.addSettings(to: menu)
        menu.addItem(.separator())
        let help = NSMenu()
        help.addItem(withTitle: "使用说明 · 声桥 2.0.14", action: #selector(showHelp), keyEquivalent: "").target = self
        help.addItem(withTitle: "查看诊断日志", action: #selector(showLogs), keyEquivalent: "").target = self
        menu.addItem(withTitle: "帮助与诊断", action: nil, keyEquivalent: "").submenu = help
        menu.addItem(withTitle: "退出并恢复蓝牙", action: #selector(quitApp), keyEquivalent: "q").target = self
        updateStatus()
    }
    // A filled speaker indicates Bluetooth takeover, regardless of LAN playback.
    private var statusSymbol: String { ready ? "hifispeaker.2.fill" : "hifispeaker.2" }

    private func updateStatus() {
        let status: String
        switch phase {
        case "starting": status = permissionPending ? "请在 Mac 上允许蓝牙权限…" : "正在开启接收…"
        case "stopping": status = lastError ?? "正在恢复系统蓝牙…"
        case "on":
            let playing = sources.contains { ($0["playing"] as? Bool) == true }
            status = trustWarning ?? (sources.isEmpty ? (needsPairing ? "请临时允许新设备配对后重试" : "等待蓝牙音源") : (playing ? "蓝牙正在播放" : "蓝牙音源已连接"))
        default: status = lastError ?? "系统蓝牙可用"
        }
        let warning = lastError != nil || (phase == "on" && trustWarning != nil)
        let description = phase == "off" && !warning ? "开启会断开蓝牙耳机和键鼠" : status
        bluetoothRow.update(on: receiving.desired, status: description,
                            enabled: phase != "stopping", warning: warning)
        let hint: String
        if warning { hint = status }
        else if let source = sources.first, let ms = source["bufferMs"] as? NSNumber,
           let stalls = source["underruns"] as? NSNumber {
            hint = "蓝牙输入排队约 \(ms.intValue) 毫秒 · 缓冲耗尽 \(stalls.intValue) 次"
        } else {
            hint = "使用内置扬声器。蓝牙接收期间系统蓝牙耳机和键鼠会断开，Windows 仍可同时播放。"
        }
        if bluetoothRow.toolTip != hint { bluetoothRow.toolTip = hint }
        refreshItem.isEnabled = ready && !sources.isEmpty
        let canManage = phase == "off" && runner == nil
        bluetoothNameItem.isEnabled = canManage && !receiving.desired
        bluetoothNameItem.toolTip = "当前广播名称：" + bluetoothName + "。关闭蓝牙接收后可修改。"
        if manageItem.isEnabled != canManage {
            manageItem.isEnabled = canManage
            manageItem.title = canManage ? "管理已记住的设备…" : "关闭蓝牙接收后可管理设备"
        }
        renameItem.isEnabled = ready && sources.first?["address"] is String
        pairingItem.state = pairing ? .on : .off
        autoStopItem.state = receiving.autoStopEnabled ? .on : .off
        if shownSymbol != statusSymbol, let button = statusItem?.button {
            button.image = NSImage(systemSymbolName: statusSymbol, accessibilityDescription: "声桥")
            button.image?.isTemplate = true
            shownSymbol = statusSymbol
        }
        let summary = ["声桥", status, lan.summary].compactMap { $0 }.joined(separator: " · ")
        if shownSummary != summary, let button = statusItem?.button {
            button.setAccessibilityLabel(summary)
            button.toolTip = summary
            shownSummary = summary
        }
    }
    private func updateSources() {
        var identities = [Int: String]()
        for source in sources {
            if let id = source["id"] as? Int, let address = source["address"] as? String {
                identities[id] = address
            }
        }
        volumeSection.isHidden = identities.isEmpty
        if identities != appliedSources {
            for item in sourceItems { menu.removeItem(item) }
            sourceItems.removeAll()
            sourceRows.removeAll()
            var index = menu.index(of: volumeSection) + 1
            for (id, address) in identities {
                let row = SliderRow(title: "蓝牙音量", minimum: 0, maximum: 100, value: sourceVolumes[address] ?? 100)
                row.changed = { [weak self] value in
                    guard let self = self, self.appliedSources[id] == address else { return }
                    self.sourceVolumes[address] = value
                    self.settings.set(self.sourceVolumes, forKey: "sourceVolumes")
                    self.send("SOURCE \(id) \(Int(value.rounded()))")
                }
                let item = NSMenuItem()
                item.view = row
                menu.insertItem(item, at: index)
                sourceItems.append(item)
                sourceRows[id] = row
                index += 1
                if appliedSources[id] != address {
                    send("SOURCE \(id) \(Int((sourceVolumes[address] ?? 100).rounded()))")
                }
            }
            appliedSources = identities
        }
        for (id, address) in identities {
            guard let row = sourceRows[id] else { continue }
            let name = settings.string(forKey: "name.\(address)") ?? "音源 \(address.suffix(5))"
            let text = "蓝牙音量 · \(name)"
            if row.label.stringValue != text {
                row.label.stringValue = text
                row.slider.setAccessibilityLabel(text)
            }
            let status = sources.first { ($0["id"] as? Int) == id }
            let remote = status?["remote"] as? Int ?? 127
            let control = status?["volumeControlConnected"] as? Bool ?? false
            row.label.toolTip = "\(name) · \(address)\n设备端蓝牙音量：\((remote * 100 + 63) / 127)%\n音量控制通道：\(control ? "已连接" : "未连接")"
            if NSEvent.pressedMouseButtons == 0 { row.update(sourceVolumes[address] ?? 100) }
        }
    }
    @objc private func toggle() { receiving.toggle() }
    @objc private func refreshBuffers() { send("FLUSH") }
    @objc private func renameBluetooth() {
        guard receiving.phase == .off, !receiving.desired else { return }
        menu.cancelTrackingWithoutAnimation()
        RunLoop.main.perform(inModes: [.default]) { [weak self] in self?.showBluetoothNameDialog() }
    }
    private func showBluetoothNameDialog() {
        guard receiving.phase == .off, !receiving.desired, runner == nil else { return }
        NSApp.activate(ignoringOtherApps: true)
        let alert = NSAlert()
        alert.messageText = "蓝牙名称"
        alert.informativeText = "其他设备搜索蓝牙时显示的名称，下次开启接收时生效。最多 64 个 UTF-8 字节（中文通常每字 3 字节）；留空恢复默认。改名后，Windows 等设备可能需要删除旧配对再重新搜索。"
        let field = NSTextField(frame: NSRect(x: 0, y: 0, width: 280, height: 24))
        field.stringValue = bluetoothName
        field.placeholderString = "Mac Switch Speaker"
        field.setAccessibilityLabel("蓝牙名称")
        alert.accessoryView = field
        alert.addButton(withTitle: "保存"); alert.addButton(withTitle: "取消")
        alert.window.initialFirstResponder = field
        while true {
            RunLoop.main.perform(inModes: [.modalPanel]) {
                NSApp.activate(ignoringOtherApps: true)
                alert.window.makeKeyAndOrderFront(nil)
                alert.window.makeFirstResponder(field)
                field.selectText(nil)
            }
            guard alert.runModal() == .alertFirstButtonReturn else { return }
            let name = field.stringValue.components(separatedBy: CharacterSet.controlCharacters.union(.newlines))
                .joined(separator: " ").trimmingCharacters(in: .whitespacesAndNewlines)
            if name.contains("00:00:00:00:00:00") {
                alert.informativeText = "名称中不能包含蓝牙地址占位符，请换一个名称。"
                continue
            }
            if name.utf8.count > 64 {
                alert.informativeText = "名称过长，请缩短到 64 个 UTF-8 字节以内（中文通常每字 3 字节）。"
                continue
            }
            // An automation request may have started reception while the dialog was open.
            guard receiving.phase == .off, !receiving.desired else { return }
            if name.isEmpty { settings.removeObject(forKey: "bluetoothName") }
            else { settings.set(name, forKey: "bluetoothName") }
            updateStatus();return
        }
    }
    @objc private func renameSource() {
        guard let address = sources.first?["address"] as? String else { return }
        menu.cancelTrackingWithoutAnimation()
        // Open only after the menu tracking loop has returned to default mode.
        RunLoop.main.perform(inModes: [.default]) { [weak self] in
            self?.showRemarkDialog(address: address)
        }
    }
    private func showRemarkDialog(address: String) {
        NSApp.activate(ignoringOtherApps: true)
        let alert = NSAlert()
        alert.messageText = "设备备注"
        alert.informativeText = "只修改这台 Mac 中显示的名称。留空可恢复默认名称。"
        let field = NSTextField(frame: NSRect(x: 0, y: 0, width: 280, height: 24))
        field.isEditable = true; field.isSelectable = true
        field.stringValue = settings.string(forKey: "name.\(address)") ?? ""
        field.placeholderString = "例如 Switch、游戏电脑"
        field.setAccessibilityLabel("设备备注")
        alert.accessoryView = field
        alert.addButton(withTitle: "保存"); alert.addButton(withTitle: "取消")
        alert.window.initialFirstResponder = field
        RunLoop.main.perform(inModes: [.modalPanel]) {
            NSApp.activate(ignoringOtherApps: true)
            alert.window.makeKeyAndOrderFront(nil)
            alert.window.makeFirstResponder(field)
            field.selectText(nil)
        }
        if alert.runModal() == .alertFirstButtonReturn {
            let name = String(field.stringValue.components(separatedBy: .controlCharacters)
                .joined(separator: " ").trimmingCharacters(in: .whitespacesAndNewlines).prefix(64))
            if name.isEmpty { settings.removeObject(forKey: "name.\(address)") }
            else { settings.set(name, forKey: "name.\(address)") }
            updateSources()
        }
    }
    @objc private func togglePairing() {
        needsPairing = false
        pairing.toggle(); settings.set(pairing, forKey: "pairing"); send("PAIRING \(pairing ? 1 : 0)"); updateStatus()
    }
    @objc private func toggleAutoStop() {
        receiving.autoStopEnabled.toggle()
        settings.set(receiving.autoStopEnabled, forKey: "autoStopOnDisconnect")
        updateStatus()
    }
    private func showCount(_ count: Int) {
        if settings.integer(forKey: "pairedCount") != count { settings.set(count, forKey: "pairedCount") }
        let title = "已记住 \(count) 台设备"
        if pairedItem.title != title { pairedItem.title = title }
    }
    @objc private func manageDevices() {
        RunLoop.main.perform(inModes: [.default]) { [weak self] in self?.deviceDialog() }
    }
    private func deviceDialog() {
        guard receiving.phase == .off, runner == nil else { return }
        NSApp.activate(ignoringOtherApps: true)
        func notify(_ message: String) {
            let a = NSAlert()
            a.messageText = message
            a.runModal()
        }
        do {
            let damage = try DeviceRecords.damage(in:support)
            if damage.count > 0 {
                let confirm = NSAlert()
                confirm.alertStyle = .warning
                confirm.messageText = "清空 \(damage.count) 个损坏的蓝牙记录文件？"
                confirm.informativeText = "损坏文件中的全部记录将永久删除，部分设备可能需要重新配对。保留正常文件、备注、音量和 Windows 配对。仍有配对密钥的设备可自动恢复信任。"
                confirm.addButton(withTitle:"取消")
                confirm.addButton(withTitle:"清空损坏记录").hasDestructiveAction = true
                guard confirm.runModal() == .alertSecondButtonReturn else { return }
                guard receiving.phase == .off, runner == nil else { throw DeviceRecords.Failure.busy }
                let remaining = try DeviceRecords.resetDamaged(damage, in:support)
                showCount(remaining.count)
                if let recordError, lastError == recordError && restored {
                    lastError = nil
                    receiving.request(false)
                }
                trustWarning = nil
                updateStatus()
                return
            }
            let snapshot = try DeviceRecords.list(support)
            showCount(snapshot.count)
            guard !snapshot.isEmpty else { notify("声桥尚未记住蓝牙设备"); return }
            let addresses = snapshot.sorted()
            let picker = NSPopUpButton(frame: NSRect(x:0, y:0, width:300, height:28))
            picker.setAccessibilityLabel("已记住的蓝牙设备")
            for address in addresses {
                let name = settings.string(forKey:"name." + address) ?? "蓝牙设备"
                picker.menu?.addItem(withTitle: String(name.prefix(16)) + " · " + address, action:nil, keyEquivalent:"")
            }
            picker.selectItem(at:0)
            let dialog = NSAlert()
            dialog.messageText = "管理已记住的蓝牙设备"
            dialog.informativeText = "选择要忘记的设备。这里只管理声桥的蓝牙记录，Windows 配对和系统蓝牙不受影响。"
            dialog.accessoryView = picker
            dialog.addButton(withTitle:"取消")
            dialog.addButton(withTitle:"忘记所选设备…")
            dialog.addButton(withTitle:"全部清空…")
            let choice = dialog.runModal()
            guard choice == .alertSecondButtonReturn || choice == .alertThirdButtonReturn,
                  addresses.indices.contains(picker.indexOfSelectedItem) else { return }
            let all = choice == .alertThirdButtonReturn
            let selected = all ? snapshot : Set([addresses[picker.indexOfSelectedItem]])
            let confirm = NSAlert()
            confirm.messageText = all ? "清空全部 \(snapshot.count) 台蓝牙设备？" : "忘记「\(picker.titleOfSelectedItem ?? "")」？"
            confirm.informativeText = "将删除配对、信任、备注和独立音量记录。下次连接需允许新设备配对，可能还要在音源端忘记声桥后重新配对。"
            confirm.addButton(withTitle:"取消")
            confirm.addButton(withTitle:all ? "确认清空" : "确认忘记").hasDestructiveAction = true
            guard confirm.runModal() == .alertSecondButtonReturn else { return }
            guard receiving.phase == .off, runner == nil else { throw DeviceRecords.Failure.busy }
            try DeviceRecords.forget(selected, expected:snapshot, in:support)
            for address in selected {
                settings.removeObject(forKey:"name." + address)
                sourceVolumes.removeValue(forKey:address)
            }
            settings.set(sourceVolumes, forKey:"sourceVolumes")
            showCount(snapshot.count - selected.count)
        } catch DeviceRecords.Failure.busy {
            notify("请等待蓝牙接收关闭并恢复系统蓝牙后重试")
        } catch DeviceRecords.Failure.changed {
            notify("设备列表已变化，请重新选择")
        } catch {
            if let current = try? DeviceRecords.list(support) { showCount(current.count) }
            notify("未能完成操作，请检查配对记录和目录权限，重新打开列表核对")
        }
    }

    static func preparePipe(_ handle: FileHandle) throws {
        let fd = handle.fileDescriptor
        let flags = fcntl(fd, F_GETFL)
        guard flags >= 0, fcntl(fd, F_SETNOSIGPIPE, 1) == 0,
              fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0 else { throw CocoaError(.fileWriteUnknown) }
    }

    private func send(_ text: String) {
        guard let input = input else { return }
        // Each short command fits in PIPE_BUF. Never block the menu or lose a
        // STOP / pairing-policy change silently if the supervisor stopped reading.
        let bytes = Array((text + "\n").utf8)
        let sent = bytes.withUnsafeBytes { buf -> Int in
            var n: Int
            repeat { n = Darwin.write(input.fileDescriptor, buf.baseAddress, buf.count) }
            while n < 0 && errno == EINTR
            return n
        }
        guard sent != bytes.count else { return }
        self.input = nil
        try? input.close() // EOF requests the same supervised recovery as STOP.
        lastError = "蓝牙控制连接中断，请检查系统蓝牙后重试"
        receiving.fail(lastError!)
    }
    private func startProcess() {
        guard runner == nil else { return }
        switch CBManager.authorization {
        case .allowedAlways: launchReceiver()
        case .notDetermined:
            permissionPending = true
            NSApp.activate(ignoringOtherApps: true)
            permissionManager = CBCentralManager(delegate: self, queue: .main,
                options: [CBCentralManagerOptionShowPowerAlertKey: false])
            updateStatus()
        default: permissionDenied()
        }
    }
    func centralManagerDidUpdateState(_ central: CBCentralManager) {
        guard permissionPending, receiving.phase == .starting, receiving.desired else { return }
        switch CBManager.authorization {
        case .allowedAlways:
            permissionPending = false; permissionManager = nil
            launchReceiver()
        case .denied, .restricted:
            permissionPending = false; permissionManager = nil
            permissionDenied()
        default: break
        }
    }
    private func permissionDenied() {
        lastError = "请在系统设置 → 隐私与安全性 → 蓝牙中允许“声桥”，然后重新开启接收"
        receiving.didStop(error: lastError)
    }
    private func launchReceiver() {
        guard runner == nil, let resources = Bundle.main.resourceURL else { return }
        cancelReplay(); timingSaved = false
        recordError = nil; trustWarning = nil; needsPairing = false; lastError = nil; ready = false; restored = false; lastOutput = Date(); lastSummary = -.infinity
        statusTimer?.invalidate()
        statusTimer = Timer(timeInterval: 2, repeats: true) { [weak self] _ in
            guard let self = self, self.runner != nil, self.receiving.phase != .stopping, Date().timeIntervalSince(self.lastOutput) > 24 else { return }
            self.lastError = "接收程序未响应，请检查系统蓝牙"; self.receiving.fail(self.lastError!)
        }
        RunLoop.main.add(statusTimer!, forMode: .common)
        sources.removeAll(); updateSources(); updateStatus()
        let process = Process(), incoming = Pipe(), outgoing = Pipe()
        process.executableURL = resources.appendingPathComponent("session-supervisor")
        process.arguments = ["--run", resources.path, support.path]
        process.standardInput = incoming; process.standardOutput = outgoing; process.standardError = outgoing
        process.environment = ProcessInfo.processInfo.environment.merging(["LC_ALL": "en_US.UTF-8", "SHENGQIAO_BLUETOOTH_NAME": bluetoothName, "SHENGQIAO_ALLOW_PAIRING": pairing ? "1" : "0"]) { _, new in new }
        let decoder = OutputLines(), identifier = UUID()
        sessionID = identifier; input = incoming.fileHandleForWriting; runner = process
        // Finish consuming all events before a successful stop may be acknowledged.
        let drained = DispatchGroup()
        let cancellation = DispatchSemaphore(value:0)
        cancelReader = cancellation
        drained.enter()
        process.terminationHandler = { [weak self, weak process] _ in
            drained.notify(queue: .main) { [weak self] in
                guard let self = self, let process = process, self.runner === process else { return }
                self.appendLog("SESSION_EXIT status=\(process.terminationStatus) reason=\(process.terminationReason.rawValue) phase=\(self.phase)")
                if self.lastError == nil && !ReceivingControl.confirmedExit(status: process.terminationStatus, normal: process.terminationReason == .exit, restored: self.restored) {
                    self.lastError = "未确认系统蓝牙恢复，请在系统设置中检查"
                }
                if self.receiving.phase != .stopping && self.lastError == nil {
                    self.lastError = "接收程序已退出"
                }
                self.finishSession()
            }
        }
        do {
            try Self.preparePipe(incoming.fileHandleForWriting)
            try process.run()
            let reader = outgoing.fileHandleForReading
            ioQueue.async { [weak self] in
                defer { try? reader.close(); drained.leave() }
                // A pipe may carry only one short heartbeat. Never wait for a full block.
                var bytes = [UInt8](repeating: 0, count: 16384)
                var descriptor = pollfd(fd:reader.fileDescriptor, events:Int16(POLLIN), revents:0)
                while cancellation.wait(timeout:.now()) == .timedOut {
                    let available = poll(&descriptor, 1, 500)
                    if available == 0 || (available < 0 && errno == EINTR) { continue }
                    if available < 0 { break }
                    let n = Darwin.read(reader.fileDescriptor, &bytes, bytes.count)
                    if n < 0 && errno == EINTR { continue }
                    if n <= 0 { break }
                    self?.consume(Data(bytes.prefix(n)), decoder: decoder, identifier: identifier)
                }
            }
        } catch {
            drained.leave()
            statusTimer?.invalidate(); statusTimer = nil
            runner = nil; input = nil; lastError = "无法启动：\(error.localizedDescription)"
            receiving.didStop(error: lastError); updateStatus()
        }
    }
    private func consume(_ data: Data, decoder: OutputLines, identifier: UUID) {
        for object in decoder.objects(data) {
            DispatchQueue.main.async { [weak self] in
                guard let self = self, self.sessionID == identifier else { return }
                self.event(object)
            }
        }
    }
    private func event(_ object: [String: Any]) {
        lastOutput = Date()
        logEvent(object)
        switch object["event"] as? String {
        case "timing_saved": timingSaved = true
        case "ready":
            ready = true; receiving.didStart()
            send("PAIRING \(pairing ? 1 : 0)")
        case "sources":
            guard let activeSources = object["sources"] as? [[String: Any]] else { break }
            sources = activeSources
            if !sources.isEmpty { needsPairing = false }
            updateSources()
            if let attempt = object["connectionAttempt"] as? UInt32 {
                receiving.observeSources(connected: !sources.isEmpty, connectionAttempt: attempt,
                                         now: ProcessInfo.processInfo.systemUptime)
            }
            // Only the trusted-device total includes peers with no reusable key.
            if let count = object["paired"] as? Int { showCount(count) }
        case "pairing_required": needsPairing = !pairing && sources.isEmpty
        case "trust_warning":
            trustWarning = object["message"] as? String ?? "设备信任名单不可用"
        case "error":
            lastError = object["message"] as? String ?? "接收失败"
            if object["code"] as? String == "pair_store" { recordError = lastError }
            receiving.fail(lastError!)
        case "stopped": ready = false; restored = object["restored"] as? Bool == true
        default: break
        }
        updateStatus()
    }
    private func stopProcess() {
        if permissionPending {
            permissionPending = false; permissionManager = nil
            receiving.didStop(); return
        }
        guard let process = runner else { return }
        send("STOP")
        updateStatus()
        // Allow time for power queries, engine shutdown, restoration and fallback.
        // Only signal our supervisor. Its independent guardian still owns the lock.
        DispatchQueue.main.asyncAfter(deadline:.now() + Self.stopTimeout) { [weak self, weak process] in
            guard let self, let process, self.runner === process else { return }
            self.lastError = "恢复超时，未确认系统蓝牙恢复，请检查系统设置"
            self.receiving.fail(self.lastError!)
            if process.isRunning { kill(process.processIdentifier, SIGKILL) }
            // An inherited output descriptor can outlive even a dead supervisor.
            DispatchQueue.main.asyncAfter(deadline:.now() + Self.killGrace) { [weak self, weak process] in
                guard let self, let process, self.runner === process else { return }
                self.finishSession()
            }
        }
    }

    private func finishSession() {
        sessionID = UUID()
        cancelReader?.signal(); cancelReader = nil
        runner = nil; try? input?.close(); input = nil
        statusTimer?.invalidate(); statusTimer = nil
        ready = false; sources.removeAll()
        receiving.didStop(error:lastError)
        compareTiming()
        updateSources(); updateStatus()
        if quitting { NSApp.reply(toApplicationShouldTerminate:true) }
    }
    @objc private func willSleep() { receiving.request(false) }
    private func controlResult(ok: Bool = true, code: String? = nil) -> [String: Any] {
        var result: [String: Any] = ["ok": ok, "state": phase, "receiving": receiving.phase == .on && ready,
            "requested": receiving.desired, "ready": ready, "running": true,
            "sources": sources.count, "connectionLimit": 1, "switchingPolicy": "newestWins", "lanState": lan.state, "version": "2.0.14", "bluetoothName": bluetoothName]
        if !lan.metrics.isEmpty { result["lanMetrics"] = lan.metrics }
        if let source = sources.first {
            result["bluetoothMetrics"] = source.filter { Self.sourceFields.contains($0.key) && $0.value is NSNumber }
        }
        if permissionPending { result["message"] = "请在 Mac 上允许声桥使用蓝牙" }
        if phase == "on", let trustWarning { result["message"] = trustWarning }
        if let code = code { result["code"] = code }
        if let failure = receiving.failure { result["message"] = failure }
        return result
    }
    private func handleControl(_ command: ReceiveCommand, reply: @escaping LocalControlServer.Reply) {
        appendLog("CONTROL_CMD \(command.rawValue) phase=\(phase)")
        if command == .status { reply(controlResult()); return }
        if quitting { reply(controlResult(ok: false, code: "app_exiting")); return }
        if command == .toggle { receiving.toggle() }
        else { receiving.request(command == .on) }
        let target = receiving.desired, revision = receiving.revision
        awaitControl(target: target, revision: revision, deadline: ProcessInfo.processInfo.systemUptime+30, reply: reply)
    }
    private func awaitControl(target: Bool, revision: UInt64, deadline: TimeInterval, reply: @escaping LocalControlServer.Reply) {
        if receiving.failure != nil { reply(controlResult(ok: false, code: "receiver_error")); return }
        if receiving.revision != revision { reply(controlResult(ok: false, code: "superseded")); return }
        if (target && receiving.phase == .on && ready) || (!target && receiving.phase == .off) {
            reply(controlResult()); return
        }
        if ProcessInfo.processInfo.systemUptime > deadline {
            reply(controlResult(ok: false, code: permissionPending ? "needs_bluetooth_permission" : "timeout")); return
        }
        DispatchQueue.main.asyncAfter(deadline: .now()+0.05) { [weak self] in
            guard let self = self else { reply(["ok": false, "code": "app_exiting"]); return }
            self.awaitControl(target: target, revision: revision, deadline: deadline, reply: reply)
        }
    }
    @objc private func showLogs() { NSWorkspace.shared.open(logs.appendingPathComponent("receiver.log")) }
    @objc private func showHelp() {
        NSApp.activate(ignoringOtherApps: true)
        let alert = NSAlert(); alert.messageText = "声桥 2.0.14"
        alert.informativeText = "实心图标表示声桥已接管蓝牙。只用局域网时保持空心，一般在静音 3 秒后释放输出，启动较慢的设备会等 16 秒。\n\n蓝牙和 Windows 可以同时播放。在声桥调节蓝牙音量，在 Windows 端调节电脑声音。整体音量用 Mac 系统控制。\n\n开启蓝牙接收后，在音源的蓝牙设置连接“\(bluetoothName)”。关闭蓝牙接收后，可在“蓝牙设置”里修改蓝牙名称。一次只接收一个蓝牙音源。新设备连接时自动断开旧设备并接管声音，无需操作 Mac。可以记住多台设备。关闭“蓝牙设置”里的“允许新蓝牙设备配对”后，已记住的设备仍可重连。首次连接或需要重新配对时，请临时允许配对。\n\n“断开后自动关闭蓝牙接收”默认开启。最后一台音源断开 20 秒后恢复系统蓝牙，等待期间可以重连。配对保存在本机。接收期间系统蓝牙耳机、键鼠会断开，关闭或退出后恢复。\n\n感觉声音积压时，可在“蓝牙设置”点“刷新蓝牙音频缓冲”，保留连接并丢弃旧声音。起播缓冲为 32 毫秒。快速输出时，声桥会根据声音到达的节奏自动调节缓冲。蓝牙传输本身仍有延迟。\n\n在“局域网设置”中导出私人配对包，传到 Windows，完整解压并运行 Shengqiao.exe。确认后登录自动连接。安装完请删除配对包。Mac 端可在局域网设置里启用登录启动。局域网输出选“自动”跟随 Mac，选具体设备可锁定。锁定设备断开后等待重连。Windows 端更新到 2.0.12a 后，5.1 和 7.1 会自动混成立体声。\n\n两路音量过大时请分别调低。系统更新可能影响此原生接口的兼容性。"
        alert.addButton(withTitle: "知道了"); alert.runModal()
    }
    @objc private func quitApp() { NSApp.terminate(nil) }
    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
        if runner != nil { quitting = true; receiving.request(false); return .terminateLater }; return .terminateNow
    }
    func applicationWillTerminate(_ notification: Notification) { lan.shutdown(); cancelReplay(); controlServer?.stop() }
    func menuWillOpen(_ menu: NSMenu) { updateSources(); updateStatus() }
}

@main
struct BluetoothMixerMain {
    static func main() {
        let app = NSApplication.shared
        let delegate = BluetoothMixerApp()
        app.delegate = delegate
        withExtendedLifetime(delegate) { app.run() }
    }
}
