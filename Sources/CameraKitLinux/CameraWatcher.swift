// Finds a Pentax camera on USB and notices when it is plugged in or out, in
// place of the Mac's ICDeviceBrowser and the Windows version's WPD watcher.

import Foundation
import PTPKit
import USBBridge

public struct PortableDevice: Sendable, Equatable {
    /// "usb:BBB,DDD", the bus and device numbers. Holds no serial number.
    public var path: String
    public var name: String
    public var manufacturer: String
    public var usbVendorID: Int
    public var usbProductID: Int
    public var bus: Int
    public var address: Int
    /// The still-image (PTP) interface, or -1.
    public var ptpInterface: Int
    /// A mass-storage interface: a camera with USB set to MSC, or a card reader.
    public var hasMassStorage: Bool

    public var isRicoh: Bool { usbVendorID == PentaxModel.usbVendorID }

    /// A memory card, card reader or a camera connected as a drive. On Linux the
    /// USB interface class tells these apart from a camera in PTP mode, so a
    /// card named "K-1" is never taken for a camera.
    public var isStorageVolume: Bool { ptpInterface < 0 && hasMassStorage }

    public var isCamera: Bool { ptpInterface >= 0 }

    /// Whether this looks like a Pentax or Ricoh camera.
    public var isPentax: Bool {
        isRicoh || manufacturer.uppercased().contains("PENTAX") || manufacturer.uppercased().contains("RICOH")
            || PentaxModel.looksLikePentax(deviceName: name)
    }

    /// A description for the log, with no serial number in it.
    public var logDescription: String {
        "\"\(name)\" by \"\(manufacturer)\", USB " + String(format: "%04X:%04X", usbVendorID, usbProductID)
            + String(format: " on bus %03d device %03d", bus, address)
    }
}

public enum PortableDevices {
    public static func list() throws -> [PortableDevice] {
        var infos = [USBDeviceInfo](repeating: USBDeviceInfo(), count: 32)
        var error = [CChar](repeating: 0, count: 256)
        let n = usb_list_devices(&infos, Int32(infos.count), &error, error.count)
        guard n >= 0 else { throw PTPError.transport(String(cString: error)) }
        return infos.prefix(Int(n)).map { info in
            PortableDevice(path: cString(info.id), name: cString(info.name), manufacturer: cString(info.manufacturer),
                           usbVendorID: Int(info.vendorID), usbProductID: Int(info.productID),
                           bus: Int(info.bus), address: Int(info.address),
                           ptpInterface: Int(info.ptpInterface), hasMassStorage: info.massStorage != 0)
        }
    }

    /// The USB devices from Ricoh Imaging, their kernel drivers and who may open them.
    public static func usbReport() -> String {
        var buffer = [CChar](repeating: 0, count: 8192)
        usb_report(&buffer, buffer.count)
        return String(cString: buffer)
    }

    static func cString<T>(_ tuple: T) -> String {
        withUnsafeBytes(of: tuple) { raw in String(decoding: raw.prefix { $0 != 0 }, as: UTF8.self) }
    }
}

/// Polls the USB device list and reports a Pentax camera arriving or leaving.
public final class CameraWatcher: @unchecked Sendable {
    public enum Event: Sendable {
        case found(PortableDevice)
        case removed(PortableDevice)
        case ignored(String)
        case failed(String)
    }

    private let interval: TimeInterval
    private let onEvent: @Sendable (Event) -> Void
    private var timer: DispatchSourceTimer?
    private let queue = DispatchQueue(label: "PentaxUtility.watcher")
    private var current: PortableDevice?
    private var reportedOthers: Set<String> = []
    private var lastError: String?

    public init(interval: TimeInterval = 1.5, onEvent: @escaping @Sendable (Event) -> Void) {
        self.interval = interval
        self.onEvent = onEvent
    }

    public func start() {
        queue.async { [weak self] in
            guard let self, self.timer == nil else { return }
            let t = DispatchSource.makeTimerSource(queue: self.queue)
            t.schedule(deadline: .now(), repeating: self.interval)
            t.setEventHandler { [weak self] in self?.poll() }
            self.timer = t
            t.resume()
        }
    }

    public func stop() {
        queue.sync {
            timer?.cancel()
            timer = nil
        }
    }

    /// Forgets the current camera, so it is reported again on the next poll
    /// (Reconnect).
    public func rescan() {
        queue.async { [weak self] in
            self?.current = nil
            self?.poll()
        }
    }

    private func poll() {
        let devices: [PortableDevice]
        do {
            devices = try PortableDevices.list()
            lastError = nil
        } catch {
            let text = "\(error)"
            if text != lastError { onEvent(.failed(text)) }
            lastError = text
            return
        }
        if let current, !devices.contains(where: { $0.path == current.path }) {
            self.current = nil
            onEvent(.removed(current))
        }
        guard self.current == nil else { return }
        for device in devices {
            if device.isRicoh && device.isCamera {
                current = device
                onEvent(.found(device))
                return
            }
            if !reportedOthers.contains(device.path) {
                reportedOthers.insert(device.path)
                if device.isStorageVolume {
                    if device.isPentax {
                        onEvent(.ignored("\"\(device.name)\" is connected as a drive, not as a camera, so it is left alone. A camera connected as a drive (USB set to MSC) can't be controlled: set its USB connection to PTP. Photos on the card can still be dropped on Camera Info, Hot Pixel Check, Sensor Dust Check and Camera Health Log."))
                    }
                } else if device.isPentax {
                    onEvent(.ignored(PentaxModel.ignoredDeviceNote(name: device.name, usbVendorID: device.usbVendorID)))
                }
            }
        }
    }
}
