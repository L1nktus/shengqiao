import Foundation
import Darwin

// Share the supervisor's lock. Never edit while a session or its guardian is alive.
enum DeviceRecords {
    enum Failure: Error { case busy, invalid, changed, incomplete }

    struct Damage: Equatable {
        fileprivate var files = [URL: [UInt64]]()
        var count: Int { files.count }
    }

    private struct Table {
        let url: URL
        let data: Data
        let width: Int
        let starts: [Int]
        func address(_ offset: Int) -> String {
            data[offset..<(offset + 6)].map { String(format: "%02X", $0) }.joined(separator: ":")
        }
    }

    private static func locked<T>(_ folder: URL, _ body: ([Table], Set<String>, Damage) throws -> T) throws -> T {
        var info = stat()
        guard lstat(folder.path, &info) == 0, info.st_mode & S_IFMT == S_IFDIR,
              info.st_uid == getuid(), info.st_mode & 0o077 == 0 else { throw Failure.invalid }
        let lock = open(folder.appendingPathComponent("session.lock").path,
                        O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0o600)
        guard lock >= 0 else { throw Failure.invalid }
        defer { close(lock) }
        guard flock(lock, LOCK_EX | LOCK_NB) == 0 else { throw Failure.busy }
        var damage = Damage()
        var tables = [Table]()
        var addresses = Set<String>()
        let names = try FileManager.default.contentsOfDirectory(atPath: folder.path)
        for name in names.sorted() where name.range(of: #"^pairings-[a-f0-9]{12}\.bin(\.trusted)?\z"#, options: .regularExpression) != nil {
            let url = folder.appendingPathComponent(name)
            let fd = open(url.path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC)
            guard fd >= 0 else { throw Failure.invalid }
            let file = FileHandle(fileDescriptor: fd, closeOnDealloc: true)
            defer { try? file.close() }
            let trust = name.hasSuffix(".trusted")
            let width = trust ? 6 : 23
            let header = Data((trust ? "BTTRUST1" : "BTPAIR01").utf8)
            guard fstat(fd, &info) == 0, info.st_mode & S_IFMT == S_IFREG,
                  info.st_uid == getuid(), info.st_nlink == 1 else { throw Failure.invalid }
            let size = Int(info.st_size)
            let validSize = (8...1048576).contains(size) && (size-8) % width == 0
            var data = Data()
            if validSize {
                guard let bytes = try file.read(upToCount:size), bytes.count == size else { throw Failure.invalid }
                data = bytes
            }
            guard validSize && data.starts(with:header) else {
                // Only format errors qualify. Never reset links, unreadable files or unsafe paths.
                damage.files[url] = [info.st_ino, UInt64(size), UInt64(bitPattern:Int64(info.st_ctimespec.tv_sec)),
                                     UInt64(info.st_ctimespec.tv_nsec)]
                continue
            }
            let table = Table(url: url, data: data, width: width,
                              starts: Array(stride(from: 8, to: data.count, by: width)))
            tables.append(table)
            addresses.formUnion(table.starts.map(table.address))
        }
        return try body(tables, addresses, damage)
    }

    static func list(_ folder: URL) throws -> Set<String> {
        try locked(folder) { _, addresses, damage in
            guard damage.count == 0 else { throw Failure.invalid }
            return addresses
        }
    }

    static func damage(in folder: URL) throws -> Damage {
        try locked(folder) { _, _, damage in damage }
    }

    static func resetDamaged(_ expected: Damage, in folder: URL) throws -> Set<String> {
        try locked(folder) { _, addresses, damage in
            guard damage.count > 0, damage == expected else { throw Failure.changed }
            for url in damage.files.keys {
                guard unlink(url.path) == 0 else { throw Failure.incomplete }
            }
            return addresses
        }
    }

    // Validate everything before replacing any file. Each replacement is atomic.
    // Keys go first so a remaining key cannot silently recreate a deleted trust entry.
    static func forget(_ selected: Set<String>, expected: Set<String>, in folder: URL) throws {
        try locked(folder) { tables, addresses, damage in
            guard damage.count == 0 else { throw Failure.invalid }
            guard addresses == expected, !selected.isEmpty, selected.isSubset(of: addresses) else { throw Failure.changed }
            var staged = [(URL,URL)]()
            defer { for (tmp, _) in staged { try? FileManager.default.removeItem(at: tmp) } }
            for table in tables {
                var result = Data(table.data.prefix(8))
                for offset in table.starts where !selected.contains(table.address(offset)) {
                    result.append(table.data[offset..<(offset + table.width)])
                }
                guard result.count != table.data.count else { continue }
                let tmp = folder.appendingPathComponent(".forget-" + UUID().uuidString)
                let fd = open(tmp.path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0o600)
                guard fd >= 0 else { throw Failure.invalid }
                staged.append((tmp,table.url))
                let file = FileHandle(fileDescriptor: fd, closeOnDealloc: true)
                try file.write(contentsOf: result)
                try file.synchronize()
                try file.close()
            }
            for (tmp, url) in staged {
                guard rename(tmp.path, url.path) == 0 else { throw Failure.incomplete }
            }
        }
    }
}
