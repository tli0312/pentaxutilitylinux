// swift-tools-version:5.9
//
// PentaxUtility for Linux: the Swift engine. The camera protocol, the
// tethering loop and the measuring code build straight from the Mac app's
// sources in upstream/ (copied at a release tag by scripts/sync-upstream.sh).
// AppCore, ToolKit's picture reading, ImagingBridge, CryptoKitShim, PentaxCore
// and pentaxcli come from the Windows version (scripts/sync-windows.sh), and
// USBBridge and CameraKitLinux are the Linux parts. The Avalonia app in app/
// calls the engine through libPentaxCore.so.

import PackageDescription

let libRawSettings: [CXXSetting] = [
    .define("LIBRAW_NODLL"),
    .define("_CRT_SECURE_NO_WARNINGS"),
    .define("NOMINMAX"),
]

let testable: [SwiftSetting] = [.unsafeFlags(["-enable-testing"])]

let package = Package(
    name: "PentaxUtilityLinux",
    products: [
        .library(name: "PentaxCore", type: .dynamic, targets: ["PentaxCore"]),
        .executable(name: "RunTests", targets: ["RunTests"]),
        .executable(name: "pentaxcli", targets: ["pentaxcli"]),
    ],
    targets: [
        // From the Mac app, unchanged. The Mac app's tests reach inside these
        // two with @testable, so they are built for testing in release too.
        .target(name: "PTPKit", path: "upstream/Sources/PTPKit", swiftSettings: testable),
        .target(name: "ImageKit", dependencies: ["CryptoKit"], path: "upstream/Sources/ImageKit", swiftSettings: testable),

        // Apple's CryptoKit isn't on Linux. This module of the same name, from
        // the Windows version, has the HMAC-SHA256 that ImageKit's body IDs use.
        .target(name: "CryptoKit", path: "Sources/CryptoKitShim"),

        // LibRaw 0.22.3 (LGPL 2.1), unchanged, behind the Mac app's C bridge.
        .target(
            name: "LibRawBridge",
            path: "upstream/ThirdParty",
            exclude: [
                "LibRaw/src/Makefile",
                "LibRaw/src/postprocessing/postprocessing_ph.cpp",
                "LibRaw/src/preprocessing/preprocessing_ph.cpp",
                "LibRaw/src/write/write_ph.cpp",
            ],
            sources: ["LibRaw/src", "LibRawBridge/LibRawBridge.cpp"],
            publicHeadersPath: "LibRawBridge/include",
            cxxSettings: libRawSettings + [
                .headerSearchPath("LibRaw"),
                .unsafeFlags(["-w"]),
            ],
            linkerSettings: [.linkedLibrary("m")]
        ),

        // JPEG and PNG decoding (stb_image) and RAW rendering through LibRaw,
        // standing in for ImageIO and Core Image. From the Windows version.
        .target(
            name: "ImagingBridge",
            dependencies: ["LibRawBridge"],
            path: "Sources/ImagingBridge",
            exclude: ["stb"],
            publicHeadersPath: "include",
            cxxSettings: libRawSettings + [
                .headerSearchPath("../../upstream/ThirdParty/LibRaw"),
                .headerSearchPath("."),
                .unsafeFlags(["-w"]),
            ]
        ),

        // The Mac's ToolKit files that build as they are (Upstream/), plus the
        // Windows version's PhotoPixels on LibRaw and stb and its TIFF writer.
        .target(
            name: "ToolKit",
            dependencies: ["PTPKit", "ImageKit", "ImagingBridge"],
            path: "Sources/ToolKit",
            exclude: ["Upstream/README.md"]
        ),

        // Raw PTP over USB with libusb (C++), the counterpart of WPDBridge.
        .target(
            name: "USBBridge",
            path: "Sources/USBBridge",
            publicHeadersPath: "include",
            linkerSettings: [.linkedLibrary("usb-1.0")]
        ),

        // Finding and opening the camera on Linux, the libusb transport, GNOME
        // Files, the log and the app's folders: the counterpart of CameraKitWin.
        .target(name: "CameraKitLinux", dependencies: ["PTPKit", "USBBridge"], path: "Sources/CameraKitLinux"),

        // The app's state and the tools' work, ported from the Mac app's
        // CameraSession and tool models by the Windows version, published to
        // the window as JSON.
        .target(
            name: "AppCore",
            dependencies: ["PTPKit", "ImageKit", "ToolKit", "CameraKitLinux", "ImagingBridge", "LibRawBridge"],
            path: "Sources/AppCore"
        ),

        // libPentaxCore.so: the C functions the Avalonia app calls.
        .target(name: "PentaxCore", dependencies: ["AppCore"], path: "Sources/PentaxCore"),

        // A command-line tool on the same engine, for testing with a camera
        // without the app: `pentaxcli`.
        .executableTarget(name: "pentaxcli", dependencies: ["AppCore", "CameraKitLinux", "PTPKit", "ToolKit", "ImageKit", "ImagingBridge", "LibRawBridge"], path: "Sources/pentaxcli"),

        // The Mac app's tests, run as a program: `swift run RunTests`.
        .executableTarget(
            name: "RunTests",
            dependencies: ["PTPKit", "ImageKit", "ToolKit"],
            path: "upstream/Tests"
        ),
    ],
    cxxLanguageStandard: .cxx17
)
