// The session log, as the Mac's CameraKit/FileLog.swift writes it, in
// ~/.local/state/PentaxUtility/Logs on Linux, and the app's other folders.

import Foundation

/// The app's folders, following the XDG base directories as GNOME and KDE do.
public enum AppFolders {
    static func xdg(_ variable: String, _ fallback: String) -> URL {
        if let base = ProcessInfo.processInfo.environment[variable], base.hasPrefix("/") {
            return URL(fileURLWithPath: base, isDirectory: true)
        }
        return URL(fileURLWithPath: NSHomeDirectory(), isDirectory: true).appendingPathComponent(fallback, isDirectory: true)
    }

    /// ~/.local/state/PentaxUtility: logs and camera check reports.
    public static var local: URL { xdg("XDG_STATE_HOME", ".local/state").appendingPathComponent("PentaxUtility", isDirectory: true) }

    public static var logs: URL { local.appendingPathComponent("Logs", isDirectory: true) }

    /// ~/.cache/PentaxUtility: side shots, the focus check and screen pictures,
    /// as ~/Library/Caches/PentaxUtility does on the Mac.
    public static var cache: URL { xdg("XDG_CACHE_HOME", ".cache").appendingPathComponent("PentaxUtility", isDirectory: true) }

    /// ~/.local/share/PentaxUtility: histories (Hot Pixel Check, Sensor Dust
    /// Check, the health log, saved test runs), as Application Support does on the Mac.
    public static var support: URL { xdg("XDG_DATA_HOME", ".local/share").appendingPathComponent("PentaxUtility", isDirectory: true) }

    /// ~/.config/PentaxUtility: settings.
    public static var config: URL { xdg("XDG_CONFIG_HOME", ".config").appendingPathComponent("PentaxUtility", isDirectory: true) }
}

public final class FileLog: @unchecked Sendable {
    public static var folder: URL { AppFolders.logs }

    public let url: URL
    private let queue = DispatchQueue(label: "PentaxUtility.log")
    private var handle: FileHandle?
    private let stamp: DateFormatter

    public init(prefix: String = "PentaxUtility") {
        let names = DateFormatter()
        names.locale = Locale(identifier: "en_US_POSIX")
        names.dateFormat = "yyyyMMdd-HHmmss"
        stamp = DateFormatter()
        stamp.locale = Locale(identifier: "en_US_POSIX")
        stamp.dateFormat = "HH:mm:ss.SSS"
        url = FileLog.folder.appendingPathComponent("\(prefix)-\(names.string(from: Date())).log")
        try? FileManager.default.createDirectory(at: FileLog.folder, withIntermediateDirectories: true)
        FileManager.default.createFile(atPath: url.path, contents: nil)
        handle = try? FileHandle(forWritingTo: url)
        FileLog.removeOldLogs()
    }

    public func write(_ line: String) {
        let text = "\(stamp.string(from: Date())) \(line)\n"
        queue.async { [weak self] in
            guard let data = text.data(using: .utf8) else { return }
            try? self?.handle?.write(contentsOf: data)
        }
    }

    public func flush() {
        queue.sync { try? handle?.synchronize() }
    }

    public func writeReport(_ text: String, prefix: String) -> URL? {
        let names = DateFormatter()
        names.locale = Locale(identifier: "en_US_POSIX")
        names.dateFormat = "yyyyMMdd-HHmmss"
        let reportURL = FileLog.folder.appendingPathComponent("\(prefix)-\(names.string(from: Date())).txt")
        do {
            try text.write(to: reportURL, atomically: true, encoding: .utf8)
            return reportURL
        } catch {
            write("Couldn't save report: \(error)")
            return nil
        }
    }

    /// Keeps the newest 30 files.
    private static func removeOldLogs() {
        let fm = FileManager.default
        guard let files = try? fm.contentsOfDirectory(at: folder, includingPropertiesForKeys: [.contentModificationDateKey]) else { return }
        let sorted = files.sorted {
            let a = (try? $0.resourceValues(forKeys: [.contentModificationDateKey]).contentModificationDate) ?? .distantPast
            let b = (try? $1.resourceValues(forKeys: [.contentModificationDateKey]).contentModificationDate) ?? .distantPast
            return a > b
        }
        for old in sorted.dropFirst(30) { try? fm.removeItem(at: old) }
    }
}

public enum SystemInfo {
    public static var appName: String { "PentaxUtility" }

    /// Set by the app at start, from its own version.
    public static var appVersion: String = "dev"

    /// "Ubuntu 22.04.5 LTS", from /etc/os-release.
    public static var osName: String {
        guard let text = try? String(contentsOfFile: "/etc/os-release", encoding: .utf8) else { return "Linux" }
        for line in text.split(separator: "\n") where line.hasPrefix("PRETTY_NAME=") {
            return String(line.dropFirst("PRETTY_NAME=".count)).trimmingCharacters(in: CharacterSet(charactersIn: "\""))
        }
        return "Linux"
    }

    /// The desktop and session type, such as "GNOME on wayland".
    public static var desktop: String {
        let env = ProcessInfo.processInfo.environment
        let desktop = env["XDG_CURRENT_DESKTOP"].flatMap { $0.isEmpty ? nil : $0 } ?? "unknown desktop"
        let session = env["XDG_SESSION_TYPE"].flatMap { $0.isEmpty ? nil : $0 } ?? "unknown session"
        return "\(desktop) on \(session)"
    }

    public static var summary: String {
        #if arch(arm64)
        let arch = "arm64"
        #else
        let arch = "x86_64"
        #endif
        return "\(appName) for Linux \(appVersion), \(osName), \(desktop), \(arch)"
    }
}

extension URL {
    /// The path as the window shows it. On Linux that is the path itself.
    public var displayPath: String { path }
}
