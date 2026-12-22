// PTP transactions over USB with libusb: PTPKit's PTPTransport on Linux, in
// place of the Mac's ICCTransport and the Windows version's WPDTransport.

import Foundation
import PTPKit
import USBBridge

/// Why the camera couldn't be opened.
public enum USBOpenError: Error, CustomStringConvertible, Sendable {
    /// The device file isn't open to this user: the udev rule is missing.
    case noAccess(String)
    /// Another program has claimed the camera, GNOME Files most often.
    case busy(String)
    case gone(String)
    case failed(String)

    public var description: String {
        switch self {
        case .noAccess(let m), .busy(let m), .gone(let m), .failed(let m): return m
        }
    }
}

public final class USBTransport: PTPTransport, @unchecked Sendable {
    private let camera: OpaquePointer
    private let queue = DispatchQueue(label: "PentaxUtility.usb")
    private let lock = NSLock()
    private var closed = false

    /// Opens the camera, claims it and opens a PTP session.
    public init(device: PortableDevice) throws {
        var status: Int32 = 0
        var error = [CChar](repeating: 0, count: 320)
        guard let c = usb_open(Int32(device.bus), Int32(device.address), &status, &error, error.count) else {
            let message = String(cString: error)
            switch Int(status) {
            case Int(USB_OPEN_NO_ACCESS): throw USBOpenError.noAccess(message)
            case Int(USB_OPEN_BUSY): throw USBOpenError.busy(message)
            case Int(USB_OPEN_GONE): throw USBOpenError.gone(message)
            default: throw USBOpenError.failed(message)
            }
        }
        camera = c
    }

    deinit { close() }

    public func close() {
        let shouldClose = lock.withLock { () -> Bool in
            defer { closed = true }
            return !closed
        }
        if shouldClose { queue.sync { usb_close(camera) } }
    }

    /// Linux has no driver that lists the camera's vendor commands, as WPD did.
    public var vendorOperations: [UInt32] { [] }

    /// PTP events the camera has sent on its interrupt endpoint. The engine
    /// polls the status block instead, as on the Mac; the count is for the log.
    public var eventCount: Int { queue.sync { Int(usb_event_count(camera)) } }

    public func transact(_ operation: PTPOperation, dataOut: [UInt8]?, timeout: TimeInterval) async throws -> PTPResult {
        if lock.withLock({ closed }) { throw PTPError.transport("the camera was closed") }
        let camera = self.camera
        let timeoutMs = UInt32(max(1, min(timeout, 3600)) * 1000)
        return try await withCheckedThrowingContinuation { (continuation: CheckedContinuation<PTPResult, Error>) in
            let once = ResumeOnce(continuation)
            queue.async {
                var result = USBResult()
                let params = operation.params
                params.withUnsafeBufferPointer { p in
                    if let dataOut {
                        dataOut.withUnsafeBufferPointer { out in
                            usb_transact(camera, operation.code, p.baseAddress, Int32(params.count), 1, out.baseAddress, out.count, timeoutMs, &result)
                        }
                    } else {
                        usb_transact(camera, operation.code, p.baseAddress, Int32(params.count), 0, nil, 0, timeoutMs, &result)
                    }
                }
                defer { usb_free_result(&result) }
                guard result.transportOK != 0 else {
                    let message = withUnsafeBytes(of: result.error) { raw in
                        String(decoding: raw.prefix { $0 != 0 }, as: UTF8.self)
                    }
                    if message == "timeout" {
                        once.resume(.failure(PTPError.timeout("\(operation) got no answer in \(Int(timeout)) s")))
                    } else {
                        once.resume(.failure(PTPError.transport(message.isEmpty ? "USB didn't carry \(operation)" : message)))
                    }
                    return
                }
                let paramList = withUnsafeBytes(of: result.params) { raw in
                    Array(raw.bindMemory(to: UInt32.self).prefix(Int(result.paramCount)))
                }
                var data: [UInt8] = []
                if let bytes = result.data, result.dataLength > 0 {
                    data = Array(UnsafeBufferPointer(start: bytes, count: result.dataLength))
                }
                once.resume(.success(PTPResult(code: result.code, params: paramList, data: data)))
            }
            // A guard in case libusb itself doesn't return: its own timeouts end each transfer.
            DispatchQueue.global().asyncAfter(deadline: .now() + timeout + 20) {
                once.resume(.failure(PTPError.timeout("\(operation) got no answer in \(Int(timeout)) s")))
            }
        }
    }
}

/// Resumes a continuation exactly once, whichever of the answer or the
/// timeout comes first.
final class ResumeOnce: @unchecked Sendable {
    private let lock = NSLock()
    private var continuation: CheckedContinuation<PTPResult, Error>?

    init(_ continuation: CheckedContinuation<PTPResult, Error>) {
        self.continuation = continuation
    }

    func resume(_ result: Result<PTPResult, Error>) {
        let c = lock.withLock { () -> CheckedContinuation<PTPResult, Error>? in
            let c = continuation
            continuation = nil
            return c
        }
        c?.resume(with: result)
    }
}
