// GNOME Files (gvfs) mounts a PTP camera when it is plugged in and claims it,
// so no other program can use it: the Linux version of Windows' AutoPlay and
// File Explorer holding the camera. This finds that mount and lets go of it,
// as Files' own eject button does.

import Foundation

public enum GnomeFiles {
    /// The gphoto2:// mount GNOME Files has for a camera, named by gvfs from
    /// the USB bus and device numbers (gphoto2://usb:001,005/).
    public static func mount(for device: PortableDevice) -> String? {
        let key = String(format: "usb:%03d,%03d", device.bus, device.address)
        return gphotoMounts().first { $0.contains(key) }
    }

    /// Every gphoto2:// mount `gio mount -l` lists.
    public static func gphotoMounts() -> [String] {
        guard let out = run(["gio", "mount", "-l"]).output else { return [] }
        var uris: [String] = []
        for line in out.split(separator: "\n") {
            guard let r = line.range(of: "gphoto2://") else { continue }
            let uri = line[r.lowerBound...].split(whereSeparator: { $0 == " " || $0 == "\t" }).first.map(String.init) ?? ""
            if !uri.isEmpty, !uris.contains(uri) { uris.append(uri) }
        }
        return uris
    }

    /// Unmounts a camera from GNOME Files (`gio mount -u`). Returns an error
    /// message, or nil when it worked.
    public static func unmount(_ uri: String) -> String? {
        let result = run(["gio", "mount", "-u", uri])
        if result.status == 0 { return nil }
        return result.output.map { $0.isEmpty ? "gio mount -u failed" : $0 } ?? "gio isn't installed"
    }

    /// Programs running that are known to open cameras, by process name.
    public static func cameraPrograms() -> [String] {
        let known: [String: String] = [
            "gvfsd-gphoto2": "GNOME Files", "shotwell": "Shotwell", "rapid-photo-dow": "Rapid Photo Downloader",
            "darktable": "darktable", "digikam": "digiKam", "entangle": "Entangle", "gphoto2": "gphoto2",
            "kamerad": "KDE's camera service",
        ]
        var found: [String] = []
        let fm = FileManager.default
        for entry in (try? fm.contentsOfDirectory(atPath: "/proc")) ?? [] where entry.first?.isNumber == true {
            guard let comm = try? String(contentsOfFile: "/proc/\(entry)/comm", encoding: .utf8) else { continue }
            let name = comm.trimmingCharacters(in: .whitespacesAndNewlines)
            if let label = known[name], !found.contains(label) { found.append(label) }
        }
        return found
    }

    private static func run(_ arguments: [String]) -> (status: Int32, output: String?) {
        let process = Process()
        process.executableURL = URL(fileURLWithPath: "/usr/bin/env")
        process.arguments = arguments
        let pipe = Pipe()
        process.standardOutput = pipe
        process.standardError = pipe
        do {
            try process.run()
        } catch {
            return (-1, nil)
        }
        let data = pipe.fileHandleForReading.readDataToEndOfFile()
        process.waitUntilExit()
        return (process.terminationStatus, String(decoding: data, as: UTF8.self).trimmingCharacters(in: .whitespacesAndNewlines))
    }
}
