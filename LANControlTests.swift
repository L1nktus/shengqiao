import AppKit

@_silgen_name("lookup") private func lookup(_ uid: UnsafePointer<CChar>) -> UInt32

@main
struct LANTests {
    // The directory is provided by lan_test.py and contains synthetic data only.
    static func testRecords(_ dir: URL) throws {
        let fm = FileManager.default
        let database = dir.appendingPathComponent("pairings-010203040506.bin")
        let trusted = database.appendingPathExtension("trusted")
        let key = dir.appendingPathComponent("windows.pair")
        let first = Data([1,2,3,4,5,6]), second = Data([7,8,9,10,11,12])
        let a = "01:02:03:04:05:06", b = "07:08:09:0A:0B:0C"
        let keys = Data("BTPAIR01".utf8), trust = Data("BTTRUST1".utf8)
        let record = first + Data(repeating: 3, count: 17)
        try (keys + record).write(to:database)
        try (trust + first + second).write(to:trusted)
        let secret = Data(repeating: 4, count: 32)
        try secret.write(to:key)
        let both = try DeviceRecords.list(dir)
        precondition(both == [a,b])
        do { try DeviceRecords.forget([a], expected:[a], in:dir); preconditionFailure() }
        catch DeviceRecords.Failure.changed {}
        let lock = open(dir.appendingPathComponent("session.lock").path,O_RDWR)
        precondition(lock >= 0 && flock(lock,LOCK_EX|LOCK_NB) == 0)
        do { try DeviceRecords.forget([a],expected:both,in:dir); preconditionFailure() }
        catch DeviceRecords.Failure.busy {}
        close(lock)
        try Data([0]).write(to:trusted)
        do { try DeviceRecords.forget(both,expected:both,in:dir); preconditionFailure() }
        catch DeviceRecords.Failure.invalid {}
        let unrelated = dir.appendingPathComponent("pairings-010203040507.bin\n")
        try Data([0]).write(to:unrelated)
        let damage = try DeviceRecords.damage(in:dir)
        precondition(damage.count == 1)
        try Data([0,1]).write(to:trusted)
        do { _ = try DeviceRecords.resetDamaged(damage,in:dir); preconditionFailure() }
        catch DeviceRecords.Failure.changed {}
        let revised = try DeviceRecords.damage(in:dir)
        let survivors = try DeviceRecords.resetDamaged(revised,in:dir)
        precondition(survivors == [a] && !fm.fileExists(atPath:trusted.path))
        precondition(fm.fileExists(atPath:unrelated.path))
        let intact = try Data(contentsOf:database)
        precondition(intact == keys + record)
        try (trust + first + second).write(to:trusted)
        try DeviceRecords.forget([a],expected:both,in:dir)
        let remaining = try DeviceRecords.list(dir)
        let stripped = try Data(contentsOf:database)
        let sidecar = try Data(contentsOf:trusted)
        precondition(remaining == [b] && stripped == keys && sidecar == trust + second)
        try DeviceRecords.forget(remaining,expected:remaining,in:dir)
        let empty = try DeviceRecords.list(dir)
        precondition(empty.isEmpty)
        try fm.removeItem(at:trusted)
        try fm.createSymbolicLink(at:trusted,withDestinationURL:key)
        do { _ = try DeviceRecords.list(dir); preconditionFailure() }
        catch DeviceRecords.Failure.invalid {}
        print("PASS: locked, changed, corrupt and linked Bluetooth records rejected, single/all removal and trust-only device")

        precondition(chmod(key.path,0o644) == 0)
        do { _ = try LANControl.readKey(key); preconditionFailure() }
        catch LANControl.KeyFailure.permissions {}
        do { _ = try LANControl.readKey(trusted,repair:true); preconditionFailure() }
        catch LANControl.KeyFailure.invalid {}
        try fm.removeItem(at:trusted)
        try fm.linkItem(at:key,to:trusted)
        do { _ = try LANControl.readKey(key,repair:true); preconditionFailure() }
        catch LANControl.KeyFailure.invalid {}
        try fm.removeItem(at:trusted)
        var st = stat()
        precondition(stat(key.path,&st) == 0 && st.st_mode & 0o777 == 0o644)
        let repaired = try LANControl.readKey(key,repair:true)
        precondition(repaired == secret && stat(key.path,&st) == 0 && st.st_mode & 0o777 == 0o600)
        try Data([1]).write(to:key)
        do { _ = try LANControl.readKey(key,repair:true); preconditionFailure() }
        catch LANControl.KeyFailure.invalid {}
        try fm.removeItem(at:key)
        print("PASS: LAN permission repair retains original bytes and refuses malformed files and links")
    }

    static func main() throws {
        _ = NSApplication.shared
        NSApp.setActivationPolicy(.prohibited)
        let speakers = LANOutput(id: 1, uid: "speaker", name: "内置", multi: false)
        let multi = LANOutput(id: 2, uid: "multi", name: "多输出设备", multi: true)
        let list = [speakers,multi]
        precondition(LANOutput.select(list,saved:nil,defaultID:1)?.uid == "speaker")
        precondition(LANOutput.select(list,saved:nil,defaultID:2)?.uid == "multi")
        precondition(LANOutput.select(list,saved:nil,defaultID:0) == nil)
        precondition(LANOutput.select([speakers],saved:"multi",defaultID:1) == nil)
        precondition(LANOutput.select(list,saved:"speaker",defaultID:2)?.id == 1)
        precondition(LANOutput.select([speakers],saved:nil,defaultID:2) == nil)
        let report = LANMetrics.filtered(["Key": "private", "UID": "private", "Address": 42, "Unknown": 10,
                                          "Queue": 14.6, "Stalls": 2, "Gaps": 9, "Lost": "private"])
        precondition(report == ["Queue": 15, "Stalls": 2, "Gaps": 9])
        let live = LANOutput.available()
        print("Read-only output enumeration, multi-output present:", live.contains(where: { $0.multi }))
        if let chosen = LANOutput.select(live,saved:nil,defaultID:LANOutput.defaultID()) {
            precondition(chosen.uid.withCString { lookup($0) } == chosen.id)
            print("PASS: GUI and receiver resolve the same default output")
        }
        precondition("test.missing-device".withCString { lookup($0) } == 0)
        let args = CommandLine.arguments
        let dir = URL(fileURLWithPath: args[1], isDirectory: true)
        let resources = URL(fileURLWithPath: args[2], isDirectory: true)
        try testRecords(dir)
        let dest = dir.appendingPathComponent("test.zip")
        for byte: UInt8 in [6,7] {
            try PairKit.export(resources:resources,destination:dest,key:Data(repeating:byte,count:32))
        }
        let domain = "test." + UUID().uuidString
        let settings = UserDefaults(suiteName:domain)!
        defer { settings.removePersistentDomain(forName: domain) }
        let lan = LANControl(settings:settings,support:dir)
        let menu = NSMenu()
        lan.addReceiver(to:menu)
        lan.addSettings(to:menu)
        lan.start()
        precondition(lan.state=="off" && !lan.active)
        precondition(menu.items.contains{$0.title=="局域网接收"})
        precondition(menu.item(withTitle:"导出 Windows 配对包…") == nil)
        let options = menu.item(withTitle:"局域网设置")!.submenu!
        precondition(options.item(withTitle:"导出 Windows 配对包…") != nil)
        let outputs = options.item(at:0)!.submenu!
        precondition(outputs.numberOfItems == 0)
        lan.menuNeedsUpdate(options)
        precondition(outputs.item(at:0)?.state == .on)
        if let first = live.first {
            outputs.performActionForItem(at: 2)
            precondition(settings.string(forKey:"lan.output") == first.uid && outputs.item(at:0)?.state == .off)
        }
        settings.set("test.missing-device", forKey:"lan.output")
        lan.menuNeedsUpdate(options)
        precondition(outputs.item(at:2)?.state == .on && outputs.item(at:0)?.state == .off)
        outputs.performActionForItem(at:0)
        precondition(settings.string(forKey:"lan.output") == nil && outputs.item(at:0)?.state == .on)
        precondition(options.item(withTitle:"撤销 Windows 配对…")?.isEnabled == false)
        lan.shutdown()
        print("PASS: offline LAN menu, routing, unpaired launch and private export")
    }
}
