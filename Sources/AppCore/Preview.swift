// Pictures for the app's screens. The WinUI side draws JPEG and PNG files;
// anything it can't open itself (a RAW file, a picture worked out here) is
// written as a JPEG or PNG and sent as a path or as base64.

import CameraKitLinux
import Foundation
import ImageKit
import ImagingBridge
import ToolKit

public enum Preview {
    /// Encodes 8-bit RGBA as JPEG or PNG.
    public static func encode(_ pixels: PhotoPixelData, png: Bool = false, quality: Int = 90) -> Data? {
        var length = 0
        let bytes: UnsafeMutablePointer<UInt8>? = pixels.rgba.withUnsafeBufferPointer { p in
            ib_encode_image(p.baseAddress, Int32(pixels.width), Int32(pixels.height), png ? 1 : 0, Int32(quality), &length)
        }
        guard let bytes, length > 0 else { return nil }
        defer { ib_free(bytes) }
        return Data(bytes: bytes, count: length)
    }

    /// Size of a JPEG or PNG without decoding it.
    public static func imageSize(_ data: Data) -> (Int, Int)? {
        var w: Int32 = 0, h: Int32 = 0
        let ok = data.withUnsafeBytes { raw in
            ib_image_size(raw.bindMemory(to: UInt8.self).baseAddress, raw.count, &w, &h)
        }
        return ok != 0 ? (Int(w), Int(h)) : nil
    }

    /// A JPEG of the whole photo, upright, at full size: the file itself when
    /// it is already an upright JPEG, otherwise a copy rendered into `folder`.
    public static func uprightJPEG(of url: URL, in folder: URL) -> (String, Int, Int)? {
        if !ImageFormats.isRaw(url), let data = try? Data(contentsOf: url) {
            let orientation = ExifReader.read([UInt8](data))?.orientation ?? 1
            if orientation <= 1, let (w, h) = imageSize(data) { return (url.path, w, h) }
        }
        try? FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        let out = folder.appendingPathComponent(url.deletingPathExtension().lastPathComponent + "-view.jpg")
        if ImageFormats.isRaw(url), let made = cameraJPEG(of: url, to: out) { return made }
        guard let image = PhotoPixels.image(url), let pixels = PhotoPixels.render(image), let jpeg = encode(pixels, quality: 92) else { return nil }
        guard (try? jpeg.write(to: out, options: .atomic)) != nil else { return nil }
        return (out.path, pixels.width, pixels.height)
    }

    /// The camera's own full-size JPEG inside a Pentax PEF or DNG, upright.
    /// Developing a 36 MP RAW with LibRaw takes several seconds, where Core
    /// Image on the Mac takes well under one, so the focus check shows the
    /// camera's JPEG when it is (nearly) full size, as the camera does.
    static func cameraJPEG(of url: URL, to out: URL) -> (String, Int, Int)? {
        guard let data = try? Data(contentsOf: url, options: .alwaysMapped) else { return nil }
        let bytes = [UInt8](data)
        var rawW: Int32 = 0, rawH: Int32 = 0
        guard ib_raw_size(bytes, bytes.count, &rawW, &rawH) == 0, rawW > 0, rawH > 0 else { return nil }
        var length = 0
        var flip: Int32 = 0
        guard let thumb = ib_raw_thumbnail(bytes, bytes.count, &length, &flip), length > 0 else { return nil }
        defer { ib_free(thumb) }
        let jpeg = [UInt8](UnsafeBufferPointer(start: thumb, count: length))
        var w: Int32 = 0, h: Int32 = 0
        guard ib_image_size(jpeg, jpeg.count, &w, &h) != 0,
              Double(max(w, h)) >= 0.9 * Double(max(rawW, rawH)) else { return nil }
        if flip == 0 {
            guard (try? Data(jpeg).write(to: out, options: .atomic)) != nil else { return nil }
            return (out.path, Int(w), Int(h))
        }
        // A portrait or upside-down shot: turned as the RAW would be.
        let orientation = flip == 6 ? 6 : flip == 3 ? 3 : flip == 5 ? 8 : 1
        guard let decoded = PhotoPixels.decodeImage(jpeg, applyOrientation: false),
              let pixels = PhotoPixels.render(PhotoPixels.oriented(decoded, orientation)),
              let encoded = encode(pixels, quality: 92),
              (try? encoded.write(to: out, options: .atomic)) != nil else { return nil }
        return (out.path, pixels.width, pixels.height)
    }

    /// A picture for a screen, as base64 PNG or JPEG text.
    public static func base64(_ pixels: PhotoPixelData?, png: Bool = false, quality: Int = 88) -> String? {
        guard let pixels, let data = encode(pixels, png: png, quality: quality) else { return nil }
        return data.base64EncodedString()
    }

    /// A smaller copy for a screen, `maxPixelSize` on its longer side.
    public static func thumbnail(_ url: URL, maxPixelSize: Int, rendering: RawRendering = .camera) -> PhotoPixelData? {
        let half = ImageFormats.isRaw(url)
        guard let image = PhotoPixels.image(url, rendering: rendering, halfSize: half), let whole = PhotoPixels.render(image) else { return nil }
        return PhotoPixels.scaled(whole, maxPixelSize: maxPixelSize)
    }

    /// Where pictures made for the screens are written.
    public static var folder: URL { AppFolders.cache.appendingPathComponent("Screens", isDirectory: true) }

    /// Writes a picture for a screen and returns its path. Each name is
    /// replaced when written again.
    public static func write(_ pixels: PhotoPixelData?, name: String, png: Bool = false) -> String? {
        guard let pixels, let data = encode(pixels, png: png) else { return nil }
        try? FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        // A new file name each time, so the app's image cache sees a new picture.
        let stamp = Int(Date().timeIntervalSince1970 * 1000)
        let url = folder.appendingPathComponent("\(name)-\(stamp).\(png ? "png" : "jpg")")
        if let old = try? FileManager.default.contentsOfDirectory(atPath: folder.path) {
            for file in old where file.hasPrefix(name + "-") { try? FileManager.default.removeItem(at: folder.appendingPathComponent(file)) }
        }
        guard (try? data.write(to: url, options: .atomic)) != nil else { return nil }
        return url.path
    }
}
