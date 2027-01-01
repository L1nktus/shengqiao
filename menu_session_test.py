"""Exercise real Swift session callbacks with a mock helper and isolated preferences."""
import subprocess as sp
from pathlib import Path
import tempfile,os
root=Path(__file__).resolve().parent
with tempfile.TemporaryDirectory(prefix='menu-sim-') as tmp:
    folder=Path(tmp)
    mock=folder/'session-supervisor'
    mock.write_text('''#!/bin/sh
test "$SHENGQIAO_BLUETOOTH_NAME" = "声桥模拟" || exit 8
test "$SHENGQIAO_ALLOW_PAIRING" = 0 || exit 7
echo '{"event":"ready","name":"mock-private"}'
echo '{"event":"sources","connectionAttempt":1,"sources":[{"id":1,"address":"mock-private","unknown":"mock-private","bufferMs":20.5,"underruns":1,"playing":true}]}'
while read -r line; do
 if test "$line" = "STOP"; then
    echo '{"event":"timing_saved"}'
    case "$SIM_CASE" in
        ok) echo '{"event":"stopped","restored":true}' ;;
        hang|quit|silent) exec sleep 15 ;;
        inherited) sleep 3 & exit 0 ;;
        missing) exit 0 ;;
        failure) echo '{"event":"stopped","restored":true}'; exit 4 ;;
    esac
    exit 0
 fi
done
''')
    mock.chmod(0o700)
    lan_mock=folder/'lan-receiver'
    lan_mock.write_text("""#!/bin/sh
read -r initial || exit 9
case "$initial" in *'"Volume":100'*) ;; *) exit 10 ;; esac
echo '{"State":"playing","Queue":16,"Lost":0,"Late":0,"Stalls":2,"ReadWaitMs":4,"IngressGapMs":60,"Reordered":5,"Key":"mock-private","OutputOpen":true}'
while read -r change; do test ! -f "$(dirname "$0")/drop" || exit 0; done
""")
    lan_mock.chmod(0o700)
    lan_source=(root/'LANControl.swift').read_text().replace('let resources = Bundle.main.resourceURL','let resources = Optional(URL(fileURLWithPath: CommandLine.arguments[1]))')
    lan_source += "\nextension LANControl { func simulateRouteChange() { send() } }\n"
    assert 'Bundle.main.resourceURL' not in lan_source
    (folder/'LANControl.swift').write_text(lan_source)
    helper=folder/'timing-replay'
    helper.write_text('#!/bin/sh\necho started > "$(dirname "$0")/ran"\nexec sleep 3\n')
    helper.chmod(0o700)
    source=(root/'MenuBar.swift').read_text().split('@main')[0]
    source=source.replace('let resources = Bundle.main.resourceURL','let resources = Optional(URL(fileURLWithPath: CommandLine.arguments[1]))')
    source=source.replace('let library = FileManager.default.urls(for: .libraryDirectory, in: .userDomainMask)[0]', 'let library = URL(fileURLWithPath: CommandLine.arguments[1])')
    source=source.replace('private let settings = UserDefaults.standard','private let settings = UserDefaults(suiteName: "test." + UUID().uuidString)!')
    assert 'let resources = Bundle.main.resourceURL' not in source
    # Feed the real dialog's selection and confirmation without showing an alert.
    assert 'FileManager.default.urls(for: .libraryDirectory' not in source
    source=source.replace('NSApp.activate(ignoringOtherApps: true)', '()')
    source=source.replace('let choice = dialog.runModal()', 'let choice: NSApplication.ModalResponse = settings.bool(forKey:"all") ? .alertThirdButtonReturn : .alertSecondButtonReturn')
    source=source.replace('confirm.runModal() == .alertSecondButtonReturn', 'settings.bool(forKey:"confirm")')
    source=source.replace('a.runModal()','preconditionFailure("Unexpected dialog")')
    source=source.replace('stopTimeout: TimeInterval = 25','stopTimeout: TimeInterval = 0.45')
    source=source.replace('killGrace: TimeInterval = 2','killGrace: TimeInterval = 0.15')
    source=source.replace('NSApp.reply(toApplicationShouldTerminate:true)','settings.set(true,forKey:"quitReply")')
    source+=r"""
extension BluetoothMixerApp {
    func simulate() throws {
        // Simulate a dead supervisor and a supervisor that never drains stdin.
        for dead in [true,false] {
            let probe = BluetoothMixerApp()
            let pipe = Pipe()
            let handle = pipe.fileHandleForWriting
            try Self.preparePipe(handle)
            probe.input = handle
            if dead {
                try pipe.fileHandleForReading.close()
            } else {
                let fd = handle.fileDescriptor
                precondition(fcntl(fd,F_GETFL) & O_NONBLOCK != 0)
                var byte: UInt8 = 0
                while Darwin.write(fd,&byte,1) == 1 {}
                precondition(errno == EAGAIN)
            }
            probe.send("STOP")
            precondition(probe.input == nil && probe.receiving.failure != nil)
        }
        print("PASS: closed and saturated Bluetooth control pipes")
        let file = URL(fileURLWithPath:CommandLine.arguments[1]).appendingPathComponent("test.log")
        try Data().write(to:file)
        let fm = FileManager.default
        try fm.createDirectory(at:logs,withIntermediateDirectories:true)
        let current = logs.appendingPathComponent("receiver.log")
        let previous = logs.appendingPathComponent("receiver.previous.log")
        try fm.createSymbolicLink(at:current,withDestinationURL:file)
        precondition((try? openLog()) == nil)
        try fm.removeItem(at:current)
        try fm.linkItem(at:file,to:current)
        precondition((try? openLog()) == nil)
        try fm.removeItem(at:current)
        if fm.fileExists(atPath:previous.path) { try fm.removeItem(at:previous) }
        try fm.createSymbolicLink(at:previous,withDestinationURL:file)
        let first = try openLog()
        try first.write(contentsOf:Data([42]))
        try first.close()
        try openLog(rotate:true).close()
        let prior = try Data(contentsOf:previous), untouched = try Data(contentsOf:file)
        precondition(prior == Data([42]) && untouched.isEmpty)
        try fm.removeItem(at:current)
        try fm.removeItem(at:previous)
        logHandle = try FileHandle(forWritingTo:file)
        try FileManager.default.createDirectory(at: support, withIntermediateDirectories:true)
        precondition(chmod(support.path,0o700) == 0)
        let fakeKey = support.appendingPathComponent("windows.pair")
        try Data(repeating:5,count:32).write(to:fakeKey)
        try FileManager.default.setAttributes([.posixPermissions:0o600],ofItemAtPath:fakeKey.path)
        settings.set(true,forKey:"lan.enabled")
        settings.set(0,forKey:"lan.volume")
        settings.set("00:00:00:00:00:00",forKey:"bluetoothName")
        precondition(bluetoothName == "Mac Switch Speaker")
        settings.set("声桥模拟",forKey:"bluetoothName")
        precondition(controlResult()["bluetoothName"] as? String == "声桥模拟")
        buildMenu()
        let trust = support.appendingPathComponent("pairings-010203040506.bin.trusted")
        let a = "01:02:03:04:05:06", b = "07:08:09:0A:0B:0C"
        try (Data("BTTRUST1".utf8) + Data(1...12)).write(to:trust)
        settings.set("模拟音源",forKey:"name." + a)
        sourceVolumes = [a:47, b:53]
        deviceDialog()
        let unchanged = try DeviceRecords.list(support)
        precondition(unchanged.count == 2 && sourceVolumes[a] == 47)
        settings.set(true,forKey:"confirm")
        deviceDialog()
        let single = try DeviceRecords.list(support)
        precondition(single == [b] && sourceVolumes == [b:53] && settings.string(forKey:"name." + a) == nil)
        settings.set(true,forKey:"all")
        deviceDialog()
        let cleared = try DeviceRecords.list(support)
        precondition(cleared.isEmpty && sourceVolumes.isEmpty && pairedItem.title == "已记住 0 台设备")
        try Data([1]).write(to:trust)
        settings.set(false,forKey:"confirm")
        deviceDialog()
        let corrupt = try Data(contentsOf:trust)
        precondition(corrupt == Data([1]))
        settings.set(true,forKey:"confirm")
        deviceDialog()
        precondition(!FileManager.default.fileExists(atPath:trust.path))
        let original = try Data(contentsOf:fakeKey)
        precondition(original == Data(repeating:5,count:32))
        print("PASS: cancel, confirm single, clear all, preferences and Windows isolation")
        func checkMenuOrder(connected: Bool) {
            precondition(menu.index(of:toggleItem) == 0 && toggleItem.view === bluetoothRow)
            precondition(menu.indexOfItem(withTitle:"局域网接收") == 1)
            precondition(menu.item(at:1)?.view is ReceiverRow && menu.item(at:2)!.isSeparatorItem)
            precondition(bluetoothRow.control.state == (connected ? .on : .off))
            precondition(menu.numberOfItems == (connected ? 10 : 9))
            let sliders = menu.items.compactMap { $0.view as? SliderRow }
            precondition(sliders.count == (connected ? 1 : 0))
            precondition(volumeSection.isHidden != connected)
            if connected {
                precondition(sliders.first === sourceRows[1] && menu.item(at:3)?.view === sourceRows[1])
            }
            let bt = menu.item(withTitle:"蓝牙设置")!.submenu!
            precondition(bluetoothNameItem.isEnabled != connected)
            precondition(manageItem.isEnabled != connected)
            for option in [pairedItem, bluetoothNameItem, manageItem, renameItem, refreshItem, pairingItem, autoStopItem] {
                precondition(option.menu === bt)
            }
            precondition(renameItem.isEnabled == connected && refreshItem.isEnabled == connected)
            let windows = menu.item(withTitle:"局域网设置")!.submenu!
            precondition(windows.item(at:0)!.title.hasPrefix("局域网输出"))
            for title in ["登录时启动声桥", "导出 Windows 配对包…", "撤销 Windows 配对…"] {
                precondition(windows.item(withTitle:title) != nil && menu.item(withTitle:title) == nil)
            }
            precondition(menu.item(withTitle:"帮助与诊断")?.submenu?.item(withTitle:"查看诊断日志") != nil)
            precondition(menu.items.last?.title == "退出并恢复蓝牙")
        }
        event(["event":"sources","paired":3,"sources":[]])
        event(["event":"pairings","count":1])
        precondition(pairedItem.title == "已记住 3 台设备")
        menuWillOpen(menu)
        let options = menu.item(withTitle:"局域网设置")!.submenu!
        precondition(options.item(at:0)!.submenu!.numberOfItems == 0)
        checkMenuOrder(connected:false)
        precondition(menu.items.filter{$0.view is SliderRow}.isEmpty)
        precondition(statusSymbol == "hifispeaker.2")
        lan.onDiagnostic = { [weak self] in self?.logEvent($0) }
        lan.start()
        defer { lan.shutdown() }
        let waitUntil=Date().addingTimeInterval(2)
        while Date() < waitUntil && !lan.active {
            RunLoop.main.run(until:Date().addingTimeInterval(0.01))
        }
        precondition(lan.active && receiving.phase == .off)
        precondition(statusSymbol == "hifispeaker.2")
        let info = controlResult()["lanMetrics"] as? [String: NSNumber]
        precondition(info?["Stalls"] == 2 && info?["Key"] == nil && info?["IngressGapMs"] == 60 && info?["Reordered"] == 5)
        pairing = false
        receiving.onStart = { [weak self] in self?.launchReceiver() }
        receiving.onStop = { [weak self] in self?.stopProcess() }
        receiving.onChange = { [weak self] in self?.updateStatus() }
        bluetoothRow.control.performClick(nil)
        precondition(receiving.desired)
        let end = Date().addingTimeInterval(5)
        let scenario = ProcessInfo.processInfo.environment["SIM_CASE"]!
        var sawSource = false
        while Date() < end && receiving.phase != .off {
            RunLoop.main.run(until:Date().addingTimeInterval(0.02))
            if ready && !sources.isEmpty && !sawSource {
                precondition(lan.active && controlResult()["lanState"] as? String == "playing")
                precondition(statusSymbol == "hifispeaker.2.fill")
                let lanIndex = menu.indexOfItem(withTitle:"局域网接收")
                precondition(lanIndex>=0)
                checkMenuOrder(connected:true)
                let snapshot = controlResult()
                let bt = snapshot["bluetoothMetrics"] as? [String: NSNumber]
                precondition(bt?["underruns"] == 1 && bt?["bufferMs"] == 20.5)
                precondition(bluetoothRow.toolTip?.contains("20 毫秒") == true)
                let statusData = try JSONSerialization.data(withJSONObject:snapshot)
                precondition(!String(decoding:statusData,as:UTF8.self).contains("mock-private"))
                let row = menu.item(at:lanIndex)!.view as! ReceiverRow
                row.control.performClick(nil)
                precondition(row.control.state == .off)
                precondition(!lan.active && ready && !sources.isEmpty)
                precondition(statusSymbol == "hifispeaker.2.fill")
                row.subviews.compactMap { $0 as? NSButton }.first!.performClick(nil)
                precondition(row.control.state == .on)
                let deadline=Date().addingTimeInterval(2)
                while Date()<deadline && !lan.active {
                    RunLoop.main.run(until:Date().addingTimeInterval(0.02))
                }
                precondition(lan.active && ready && !sources.isEmpty)
                sawSource = true
                // A new source may reuse the previous connection ID.
                let old = sourceRows[1]!
                sourceVolumes["mock-other"] = 37
                settings.set("替换设备", forKey:"name.mock-other")
                event(["event":"sources", "sources":[["id":1, "address":"mock-other", "playing":true]]])
                precondition(sourceRows[1]?.slider.doubleValue == 37)
                precondition(sourceRows[1]?.label.stringValue == "蓝牙音量 · 替换设备")
                old.changed?(7)
                precondition(sourceVolumes["mock-private"] != 7 && sourceVolumes["mock-other"] == 37)
                precondition(bluetoothRow.acceptsFirstResponder)
                let enter = NSEvent.keyEvent(with:.keyDown, location:.zero, modifierFlags:[], timestamp:0,
                    windowNumber:0, context:nil, characters:"\r", charactersIgnoringModifiers:"\r",
                    isARepeat:false, keyCode:36)!
                event(["event":"trust_warning","message":"信任名单不可用"])
                precondition(receiving.phase == .on && !pairing && bluetoothRow.toolTip == "信任名单不可用")
                if scenario == "silent" {
                    lastOutput = Date().addingTimeInterval(-30)
                    statusTimer?.fire()
                    precondition(bluetoothRow.toolTip?.contains("未响应") == true)
                } else if scenario == "quit" {
                    precondition(applicationShouldTerminate(NSApp) == .terminateLater)
                } else {
                    bluetoothRow.keyDown(with:enter)
                }
                precondition(!bluetoothRow.control.isEnabled)
            }
        }
        let ok = scenario == "ok"
        if ["hang","quit","silent","inherited"].contains(scenario) {
            precondition(bluetoothRow.control.isEnabled && runner == nil)
            precondition(lastError?.contains("恢复超时") == true && Date() < end)
            precondition(settings.bool(forKey:"quitReply") == (scenario == "quit"))
        }
        let log = try String(contentsOf:file,encoding:.utf8)
        precondition(log.contains("Stalls") && log.contains("lan"))
        precondition(lan.active && sawSource && receiving.phase == .off && !log.contains("mock-private"))
        precondition(statusSymbol == "hifispeaker.2")
        checkMenuOrder(connected:false)
        precondition((receiving.failure == nil) == ok)
        precondition((replayTask != nil) == ok)
        if ok {
            let flag = URL(fileURLWithPath:CommandLine.arguments[1]).appendingPathComponent("ran")
            let deadline = Date().addingTimeInterval(1)
            while Date()<deadline && !FileManager.default.fileExists(atPath:flag.path) { usleep(10000) }
            precondition(FileManager.default.fileExists(atPath:flag.path))
            let child = replayTask!
            cancelReplay()
            child.waitUntilExit()
            precondition(child.terminationReason == .uncaughtSignal)
            let drop = flag.deletingLastPathComponent().appendingPathComponent("drop")
            try Data().write(to:drop)
            defer { try? FileManager.default.removeItem(at:drop) }
            lan.simulateRouteChange()
            let until = Date().addingTimeInterval(0.8)
            while Date()<until && lan.active { RunLoop.main.run(until:Date().addingTimeInterval(0.01)) }
            precondition(lan.state == "retry" && !lan.active && lan.metrics.isEmpty)
            let row = menu.item(at:1)!.view as! ReceiverRow
            precondition(row.toolTip == nil && row.control.state == .on)
            precondition(lan.summary?.contains("正在重试") == true)
        }
    }
}
@main struct TestMain {
    static func main() throws {
        _ = NSApplication.shared
        NSApp.setActivationPolicy(.prohibited)
        let test=BluetoothMixerApp()
        try test.simulate()
    }
}
"""
    path=folder/'Menu.swift'
    path.write_text(source)
    binary=folder/'session-test'
    sp.run(['xcrun','swiftc','-parse-as-library','-swift-version','5',root/'DeviceRecords.swift',root/'ReceivingControl.swift',root/'LocalControlServer.swift',folder/'LANControl.swift',path,'-o',binary],check=True)
    for case in ['ok','missing','failure','hang','quit','silent','inherited']:
        sp.run([binary,folder],env=dict(os.environ,SIM_CASE=case),timeout=9,check=True)
        print('PASS: simulated session',case)
