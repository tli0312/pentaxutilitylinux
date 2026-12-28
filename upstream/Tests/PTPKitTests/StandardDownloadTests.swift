import Foundation
@testable import PTPKit

/// Downloads on bodies without Pentax's transfer-candidate commands, such as
/// the 645Z: standard GetObjectInfo / GetPartialObject / GetObject, then 0x9003.
final class StandardDownloadTests: XCTestCase {
    private let saveFolder = URL(fileURLWithPath: "/tmp/pentaxutility-test/save", isDirectory: true)
    private let sideFolder = URL(fileURLWithPath: "/tmp/pentaxutility-test/side", isDirectory: true)

    private func makeEngine(_ cam: FakePentaxCamera, writer: MemoryWriter, events: EventBox, pid: Int = 0x0167) -> TetherEngine {
        TetherEngine(transport: cam, usbProductID: pid,
                     config: EngineConfig(folder: saveFolder, blockSize: 256 * 1024, pollInterval: 0.01, sideShotFolder: sideFolder),
                     writer: writer, log: { _ in }, emit: { events.add($0) })
    }

    private func waitFor(_ timeout: TimeInterval = 5, _ condition: () -> Bool) async {
        let end = Date().addingTimeInterval(timeout)
        while !condition() && Date() < end { try? await Task.sleep(nanoseconds: 10_000_000) }
    }

    private func saved(_ events: EventBox) -> [SavedPhoto] {
        events.lock.sync {
            events.events.compactMap { (e: TetherEvent) -> SavedPhoto? in if case .photoSaved(let p) = e { return p }; return nil }
        }
    }

    private func count(_ cam: FakePentaxCamera, _ code: UInt16) -> Int {
        cam.lock.sync { cam.log.filter { $0.code == code }.count }
    }

    func testObjectInfo() async throws {
        let cam = FakePentaxCamera.standard645Z()
        let result = try await cam.transact(PTPOperation(PTPCode.getObjectInfo, [0x0010_0001]), dataOut: nil, timeout: 1)
        let info = try ObjectInfo(result.data)
        XCTAssertEqual(info.fileName, "IMGP0090.JPG")
        XCTAssertEqual(info.format, 0x3801)
        XCTAssertEqual(info.knownSize, 6)
        XCTAssertEqual(info.storageID, 0x0001_0001)
        XCTAssertFalse(info.isAssociation)
        XCTAssertThrowsError(try ObjectInfo([1, 2, 3]))
    }

    func testModelFlags() {
        XCTAssertEqual(PentaxModel.identify(deviceModel: "PENTAX 645Z", usbProductID: 0x0167)?.newTransfer, false)
        for name in ["K-1", "KP", "K-3 Mark III"] {
            XCTAssertEqual(PentaxModel.all.first { $0.name == name }?.newTransfer, true, "\(name) keeps the transfer-candidate path")
        }
    }

    func test645ZDownloadsWithStandardGetObject() async throws {
        let cam = FakePentaxCamera.standard645Z(fileSize: 700_000)
        let writer = MemoryWriter()
        let events = EventBox()
        let engine = makeEngine(cam, writer: writer, events: events)
        let task = Task { await engine.run() }

        await waitFor { events.connected != nil }
        XCTAssertEqual(events.connected?.model?.name, "645Z")
        XCTAssertEqual(events.connected?.vendorMode, true)

        await engine.enqueue(.capture(autofocus: true))
        await waitFor { !self.saved(events).isEmpty }
        XCTAssertEqual(saved(events).map { $0.url.lastPathComponent }, ["IMGP0100.JPG"])
        let stored: [UInt8]? = writer.lock.sync { writer.files["IMGP0100.JPG"] }
        XCTAssertEqual(stored, cam.file)
        XCTAssertEqual(saved(events).first?.check, "JPEG, end marker present")
        XCTAssertEqual(writer.lock.sync { writer.files.count }, 1, "files already on the card are not copied")

        // A few more polls: the photo must not be downloaded twice.
        try await Task.sleep(nanoseconds: 300_000_000)
        await engine.stop()
        await task.value
        XCTAssertEqual(saved(events).count, 1)
        XCTAssertEqual(count(cam, PentaxOp.getTransferCandidateFileInfo), 0, "the 645Z never gets 0x900B")
        XCTAssertEqual(count(cam, PentaxOp.deleteTransferCandidate), 0)
        XCTAssertEqual(count(cam, PTPCode.getPartialObject), 3, "700 000 bytes in 256 KB blocks")
        XCTAssertEqual(count(cam, PTPCode.getObject), 0, "GetPartialObject worked, so no whole-file GetObject")
        XCTAssertEqual(cam.lock.sync { cam.acknowledged }, [0x0010_0004], "the new file is acknowledged with 0x9003")
        XCTAssertEqual(events.problems, [])
    }

    func test645ZRawPlusJpegAndWholeFileFallback() async throws {
        let cam = FakePentaxCamera.standard645Z(fileSize: 300_000)
        cam.rawPlusJpeg = true
        cam.supportsPartialObject = false
        let writer = MemoryWriter()
        let events = EventBox()
        let engine = makeEngine(cam, writer: writer, events: events)
        let task = Task { await engine.run() }
        await waitFor { events.connected != nil }

        await engine.enqueue(.capture(autofocus: false))
        await waitFor { self.saved(events).count >= 2 }
        await engine.stop()
        await task.value
        XCTAssertEqual(saved(events).map { $0.url.lastPathComponent }, ["IMGP0100.JPG", "IMGP0100.DNG"])
        let stored: [UInt8]? = writer.lock.sync { writer.files["IMGP0100.JPG"] }
        XCTAssertEqual(stored, cam.file)
        XCTAssertEqual(saved(events).last?.check, "TIFF-based RAW (PEF/DNG)")
        XCTAssertEqual(count(cam, PTPCode.getPartialObject), 1, "asked once, then stopped")
        XCTAssertEqual(count(cam, PTPCode.getObject), 2)
        XCTAssertEqual(cam.lock.sync { cam.acknowledged }, [0x0010_0004, 0x0010_0005])
    }

    func testPhotoTakenWithCameraButtonOn645Z() async throws {
        let cam = FakePentaxCamera.standard645Z(fileSize: 50_000)
        let writer = MemoryWriter()
        let events = EventBox()
        let engine = makeEngine(cam, writer: writer, events: events)
        let task = Task { await engine.run() }
        await waitFor { events.connected != nil }
        try await Task.sleep(nanoseconds: 100_000_000)

        // A shot from the camera's own shutter button: no command from the app.
        cam.lock.sync { cam.addStandardPhoto("IMGP0101.JPG", cam.file) }
        await waitFor { !self.saved(events).isEmpty }
        await engine.stop()
        await task.value
        XCTAssertEqual(saved(events).map { $0.url.lastPathComponent }, ["IMGP0101.JPG"])
    }

    func testSideShotOn645ZGoesToItsFolder() async throws {
        let cam = FakePentaxCamera.standard645Z(fileSize: 80_000)
        let writer = MemoryWriter()
        let events = EventBox()
        let engine = makeEngine(cam, writer: writer, events: events)
        let task = Task { await engine.run() }
        await waitFor { events.connected != nil }

        await engine.enqueue(.sideShot(.focusCheck, autofocus: false))
        await waitFor { events.sideShotSaved(.focusCheck) != nil }
        await engine.stop()
        await task.value
        let check = events.sideShotSaved(.focusCheck)
        XCTAssertEqual(check?.url.deletingLastPathComponent().path, sideFolder.appendingPathComponent("FocusCheck").path)
        XCTAssertNil(events.photoSaved, "not counted as a photo")
    }

    func testSwitchesToStandardDownloadWhen900BIsRefused() async throws {
        // A body listed with the transfer-candidate commands that turns out not
        // to have them: the engine switches after the first OperationNotSupported.
        let cam = FakePentaxCamera.standard645Z(fileSize: 120_000)
        cam.model = "PENTAX K-1"
        cam.modelNumber = 77970
        let writer = MemoryWriter()
        let events = EventBox()
        let engine = makeEngine(cam, writer: writer, events: events, pid: 0x0179)
        let task = Task { await engine.run() }
        await waitFor { events.connected != nil }

        await engine.enqueue(.capture(autofocus: true))
        await waitFor { !self.saved(events).isEmpty }
        try await Task.sleep(nanoseconds: 200_000_000)
        await engine.stop()
        await task.value
        XCTAssertEqual(saved(events).map { $0.url.lastPathComponent }, ["IMGP0100.JPG"])
        XCTAssertEqual(writer.lock.sync { writer.files.count }, 1, "old files on the card are left alone")
        XCTAssertEqual(count(cam, PentaxOp.getTransferCandidateFileInfo), 1, "0x900B is tried once")
        XCTAssertEqual(cam.lock.sync { cam.acknowledged }, [0x0010_0004])
    }

    func testK1KeepsTheTransferCandidatePath() async throws {
        let cam = FakePentaxCamera(fileSize: 200_000)
        let writer = MemoryWriter()
        let events = EventBox()
        let engine = makeEngine(cam, writer: writer, events: events, pid: 0x0179)
        let task = Task { await engine.run() }
        await waitFor { events.connected != nil }
        await engine.enqueue(.capture(autofocus: true))
        await waitFor { events.photoSaved != nil }
        await engine.stop()
        await task.value
        XCTAssertTrue(count(cam, PentaxOp.deleteTransferCandidate) > 0)
        XCTAssertEqual(count(cam, PTPCode.getObjectHandles), 0)
        XCTAssertEqual(count(cam, PTPCode.getObject), 0)
        XCTAssertEqual(count(cam, PentaxOp.receivedCreatedObject), 0)
    }
}
