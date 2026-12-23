// GNOME Files (gvfs) mounts a camera when it is plugged in and claims it,
// through its gphoto2 backend for PTP (the K-1 and KP) or its MTP backend
// (the K-3 Mark III, whose menu calls its USB mode MTP),
// so no other program can use it: the Linux version of Windows' AutoPlay and
// File Explorer holding the camera. This finds that mount and lets go of it,
// as Files' own eject button does.

import Foundation
#if canImport(Glibc)
import Glibc
#endif

public enum GnomeFiles {
    /// The gphoto2:// or mtp:// mount GNOME Files has for a camera. Older gvfs names
    /// the mount by USB bus and device (gphoto2://[usb:001,005]/), newer gvfs
    /// by the camera's name (gphoto2://RICOH_IMAGING_..._PENTAX_KP_.../), so
    /// both are tried, and a lone camera mount is taken when GNOME Files is
    /// the program holding the camera.
    public static func mount(for device: PortableDevice) -> String? {
        let mounts = gphotoMounts()
        let key = String(format: "usb:%03d,%03d", device.bus, device.address)
        let encoded = String(format: "usb%%3A%03d%%2C%03d", device.bus, device.address)
        if let m = mounts.first(where: { $0.uri.contains(key) || $0.uri.lowercased().contains(encoded.lowercased()) }) {
            return m.uri
        }
        let name = squeezed(device.name)
        if name.count >= 3, let m = mounts.first(where: { squeezed($0.label).contains(name) || squeezed($0.uri).contains(name) }) {
            return m.uri
        }
        if mounts.count == 1, holders(of: device).contains(where: { isFilesBackend($0.name) }) { return mounts[0].uri }
        return nil
    }

    /// The mount for the log, with the camera's serial number left out: newer
    /// gvfs ends the name with it (gphoto2://RICOH_..._PENTAX_K-1_1234567/),
    /// and the log never holds serial numbers.
    public static func forLog(_ uri: String) -> String {
        guard let start = uri.range(of: "://") else { return uri }
        let rest = uri[start.upperBound...]
        let hostEnd = rest.firstIndex(of: "/") ?? rest.endIndex
        let host = rest[..<hostEnd]
        guard let cut = host.lastIndex(of: "_"),
              host[host.index(after: cut)...].contains(where: { $0.isNumber }) else { return uri }
        return String(uri[..<start.upperBound]) + host[...cut] + "…" + rest[hostEnd...]
    }

    /// Letters and digits only, lower case: "PENTAX KP" and "PENTAX_KP" match.
    private static func squeezed(_ text: String) -> String {
        String(text.lowercased().unicodeScalars.filter { CharacterSet.alphanumerics.contains($0) }.map(Character.init))
    }

    /// Every camera mount (gphoto2:// or mtp://) `gio mount -l` lists, with
    /// the name Files shows. Its lines read "Mount(0): PENTAX KP -> gphoto2://.../".
    public static func gphotoMounts() -> [(label: String, uri: String)] {
        guard let out = run(["gio", "mount", "-l"]).output else { return [] }
        var mounts: [(label: String, uri: String)] = []
        for line in out.split(separator: "\n") {
            guard let r = line.range(of: "gphoto2://") ?? line.range(of: "mtp://") else { continue }
            let uri = line[r.lowerBound...].split(whereSeparator: { $0 == " " || $0 == "\t" }).first.map(String.init) ?? ""
            var label = ""
            if let colon = line.firstIndex(of: ":"), let arrow = line.range(of: "->"), colon < arrow.lowerBound {
                label = line[line.index(after: colon)..<arrow.lowerBound].trimmingCharacters(in: .whitespaces)
            }
            if !uri.isEmpty, !mounts.contains(where: { $0.uri == uri }) { mounts.append((label, uri)) }
        }
        return mounts
    }

    /// The programs that have the camera's USB device file open, by process
    /// ID and name. Only this user's programs can be seen, which is where
    /// GNOME Files and other photo apps run.
    public static func holders(of device: PortableDevice) -> [(pid: Int32, name: String)] {
        let target = String(format: "/dev/bus/usb/%03d/%03d", device.bus, device.address)
        let me = String(ProcessInfo.processInfo.processIdentifier)
        let fm = FileManager.default
        var found: [(pid: Int32, name: String)] = []
        for pid in (try? fm.contentsOfDirectory(atPath: "/proc")) ?? [] where pid.first?.isNumber == true && pid != me {
            guard let fds = try? fm.contentsOfDirectory(atPath: "/proc/\(pid)/fd") else { continue }
            for fd in fds {
                guard let link = try? fm.destinationOfSymbolicLink(atPath: "/proc/\(pid)/fd/\(fd)"), link == target else { continue }
                let comm = (try? String(contentsOfFile: "/proc/\(pid)/comm", encoding: .utf8))?
                    .trimmingCharacters(in: .whitespacesAndNewlines) ?? "process \(pid)"
                if let n = Int32(pid) { found.append((n, comm)) }
                break
            }
        }
        return found
    }

    /// GNOME Files' camera backends, which each serve one mounted device.
    public static func isFilesBackend(_ processName: String) -> Bool {
        processName == "gvfsd-gphoto2" || processName == "gvfsd-mtp"
    }

    /// Stops a GNOME Files camera backend that holds the camera without a
    /// mount `gio` lists, as `pkill gvfsd-mtp` does by hand. Each backend
    /// serves one device, so other phones and cameras keep theirs; Files
    /// starts a new one when it is next needed. Only gvfs backends are
    /// stopped, never another program.
    public static func stopBackend(_ pid: Int32, named name: String) -> Bool {
        guard isFilesBackend(name),
              let comm = try? String(contentsOfFile: "/proc/\(pid)/comm", encoding: .utf8),
              comm.trimmingCharacters(in: .whitespacesAndNewlines) == name else { return false }
        return kill(pid_t(pid), SIGTERM) == 0
    }

    /// A friendly name for a program holding the camera.
    public static func label(forProcess name: String) -> String {
        known[name] ?? name
    }

    /// Unmounts a camera from GNOME Files (`gio mount -u`). Returns an error
    /// message, or nil when it worked.
    public static func unmount(_ uri: String) -> String? {
        let result = run(["gio", "mount", "-u", uri])
        if result.status == 0 { return nil }
        return result.output.map { $0.isEmpty ? "gio mount -u failed" : $0 } ?? "gio isn't installed"
    }

    /// Programs running that are known to open cameras, by process name.
    private static let known: [String: String] = [
        "gvfsd-gphoto2": "GNOME Files", "gvfsd-mtp": "GNOME Files", "gvfs-gphoto2-vo": "GNOME Files", "shotwell": "Shotwell",
        "rapid-photo-dow": "Rapid Photo Downloader", "darktable": "darktable", "digikam": "digiKam",
        "entangle": "Entangle", "gphoto2": "gphoto2", "kamerad": "KDE's camera service",
    ]

    public static func cameraPrograms() -> [String] {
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
