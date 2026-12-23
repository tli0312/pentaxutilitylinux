# PentaxUtility for Linux: port plan

As of 22 December 2026, when the repo started with this plan, the licence and PentaxProbe (milestone 1). What was built is in [As built](#as-built-22-december-2026) at the end, and the camera test's results are in [TESTING-LINUX.md](TESTING-LINUX.md#results-22-december-2026).

## Summary and recommendation

Build PentaxUtility for Linux from the Windows version's engine almost unchanged, with a new USB layer on libusb and the Windows C# window ported from WinUI 3 to Avalonia. Based on the Mac app at 1.0.2 (`ea5ff7d`) and the Windows repo at `d9fc1f5` (21 December 2026).

The Windows port already did the hard part: it took the Mac's Swift engine off Apple's frameworks. Everything it added except the USB layer is plain Swift, C and C++ that also builds on Linux. So the Linux version is mostly the Windows version with two parts swapped:

| Part | Lines | On Linux |
| --- | --- | --- |
| Mac engine: PTPKit, ImageKit, 4 ToolKit files, LibRaw 0.22.3 | 7,500 + LibRaw | Unchanged, copied from the Mac release tag as Windows does |
| Mac tests (171, `swift run RunTests`) | 3,622 | Unchanged, run in CI |
| Windows engine: AppCore (session, 12 tool models, viewer), ToolKit on LibRaw and stb, TIFF writer, CryptoKit stand-in, C interface, `pentaxcli` | 9,200 | Reused; about 20 lines change (imports, folder names, the word Windows) |
| Windows USB: `WPDBridge` and `CameraKitWin` | 910 | Replaced by `USBBridge` (C, libusb) and `CameraKitLinux`, with the same Swift names |
| Windows window: 12 pages, viewer, bridge, helpers (C#) | 5,669 | Ported to Avalonia: the bridge and page logic stay, the helpers and control names change |

**Top recommendation:** keep one engine for three platforms, and keep the Windows window's C# code. Avalonia 12 is a .NET UI that runs on Linux, so the 12 pages keep their structure, their JSON commands and their bridge code. The window will look like the Windows version rather than a GNOME app, which keeps it close to the Mac and Windows layout.

**The gate (milestone 1):** a Linux PentaxProbe proves on the maintainer's Ubuntu 22.04 machine that a K-1, KP and K-3 Mark III answer Pentax's vendor commands over libusb, with no root and with GNOME Files not holding the camera. That is the one thing the port rests on, and the Linux version of Windows' Explorer contention.

**Effort:** the Windows plan estimated 13 to 17 weeks, but its code was written in about two days because the engine was reused. Linux reuses more, so this plan counts build days plus the maintainer's camera sessions: about 7 to 10 build days over 6 milestones, then the camera pass.

## What is reused from each repo

Nearly everything except the USB layer and the window toolkit comes over; the list below is what the Linux repo starts with.

**From the Mac app (`tli0312/PentaxUtility`, tag v1.0.2), unchanged:**

- PTPKit (2,654 lines): PTP and Pentax vendor commands, the tethering engine, downloads, clock, status block. It talks to the camera only through the `PTPTransport` protocol, so a libusb transport plugs in under it.
- ImageKit (3,536 lines): maker notes, hot pixel and dust finders, health log, slanted-edge MTF50, star size, Pixel Shift merge, negative conversion, live view histogram and peaking.
- The four ToolKit files Windows already builds as they are (BodySalt, HotPixelCheck, ShotFiles, TestRuns).
- LibRaw 0.22.3 and its bridge, the 171 tests, `docs/PROTOCOL.md`, `docs/TESTING.md`, the changelog and the GPLv3 licence.

**From the Windows version (`tli0312/pentaxutilitywindows`):**

| What | Reuse |
| --- | --- |
| `upstream/` and `scripts/sync-upstream.sh` (already bash) | As is: copies the Mac tag and lists changed files |
| `AppCore`: session, 12 tool models, viewer model, folder polling, settings, bodies | Copied; `import CameraKitWin` becomes `import CameraKitLinux`, Windows wording becomes Linux |
| `ToolKit` Windows parts: PhotoPixels on LibRaw and stb, ExifReader, 16-bit LZW TIFF writer, sRGB profile | As is (plain Swift) |
| `ImagingBridge` (LibRaw render, stb\_image), `CryptoKitShim` | As is; RawFrames.cpp opens files by UTF-8 path on Linux |
| `PentaxCore` C interface: `pu_set_callback`, `pu_set_app_version`, `pu_command`, `pu_shutdown`, `pu_version`, JSON both ways (docs/BRIDGE.md) | As is, built as `libPentaxCore.so` |
| `pentaxcli` (info, usb, hotpixels and other test commands) | As is on the new transport |
| C# `Core/` (P/Invoke, CoreHub, state per part, LocalPrefs) | As is; `DllImport("PentaxCore")` finds `libPentaxCore.so` |
| C# pages and viewer (12 tools) | Ported to Avalonia, logic and layout kept |
| PentaxProbe idea and its 7 steps and report | Rewritten on libusb, same steps and output |
| CI pattern: one build step per module with time limits, build cache, Mac tests, start the app once, screenshot each tool | Same steps on Linux |
| `docs/TESTING-WINDOWS.md` | Becomes `docs/TESTING-LINUX.md`, same order, Linux cases added |
| `docs/PORTING.md`, `THIRD-PARTY.md`, README shape | Same, for Linux |
| `scripts/check-tiff.py`, `make-test-dng.py`, `restore-mtimes.py` | As is |

**Fixes from Windows testing that Linux gets for free,** because they live in the shared Swift:

- RAW files rendered without auto-brightening, as on the Mac (Hot Pixel Check had called dark frames too bright).
- Charts, maps and result pictures sized from the space they're given (they were drawn zero pixels wide). The Avalonia port must keep this rule.
- Pixel Shift opening files by their full path, and the TIFF check with an independent reader.
- The engine keeps working when a screen update fails, and start-up and crash notes go to the log.

**Lessons that need Linux work:**

- A memory card named "K-1" was taken for a camera. On Linux the USB interface class tells them apart: a camera in PTP mode has a still-image interface (class 6), a card or a camera in MSC mode is mass storage (class 8). No name matching is needed.
- A 30-second dark frame arrived after the app stopped waiting. The fix belongs in the shared engine (wait for the exposure time the camera reports). Until then, Linux testing sets the shutter in Hot Pixel Check, as on Windows.

## How it fits together

The Linux version is the Windows version's stack with a new window toolkit at the top and a new USB layer at the bottom; everything between is shared code.

```
            Mac                       Windows                     Linux
  +---------------------+   +---------------------+   +----------------------+
  | SwiftUI window      |   | WinUI 3 window (C#) |   | Avalonia window (C#) |  <- new for Linux
  +---------------------+   +---------------------+   +----------------------+
            |               |  PentaxCore C interface: 5 functions, JSON    |
            |               +-----------------------------------------------+
  +---------------------+   |  AppCore from Windows: session, 12 tool       |
  | Tool models (Mac)   |   |  models, viewer, PhotoPixels on LibRaw, TIFF  |
  +---------------------+   +-----------------------------------------------+
  |  Mac engine, unchanged on all three: PTPKit, ImageKit, ToolKit files,   |
  |  LibRaw 0.22.3, 171 tests                                               |
  +---------------------+   +---------------------+   +----------------------+
  | ImageCaptureCore    |   | Windows Portable    |   | libusb-1.0 and udev  |  <- new for Linux
  |                     |   | Devices (C++ COM)   |   | rule                 |
  +---------------------+   +---------------------+   +----------------------+
  |        Pentax camera over USB: PTP and Pentax vendor commands           |
  +-------------------------------------------------------------------------+
```

Only the two marked boxes are new work. The C interface and AppCore are the Windows ones, and the Mac engine is the same in all three.

**RAW and image decoding.** Linux uses exactly what Windows uses: LibRaw 0.22.3 compiled into the engine (Ubuntu 22.04's own LibRaw is 0.20.2, too old, so it isn't used), rendered in linear light with no tone curve, sharpening, noise reduction or auto-brightening, as the Mac does. JPEG and PNG come through stb\_image, and 16-bit LZW TIFFs with an sRGB profile through the app's own writer. No GPU or system image library is involved, so Linux results should equal Windows results bit for bit.

**Repo layout,** the same as Windows with the Linux parts swapped in:

```
pentaxutilitylinux/
  upstream/            Mac sources at a release tag (scripts/sync-upstream.sh). Never edited.
  Package.swift        Shared modules plus the Linux ones.
  Sources/
    AppCore/ ToolKit/ ImagingBridge/ CryptoKitShim/ PentaxCore/ pentaxcli/
                       From the Windows repo, synced by script (WINDOWS.lock names the commit).
    USBBridge/         C on libusb: find, open, claim, PTP containers, hotplug.
    CameraKitLinux/    LibUSBTransport, CameraWatcher, FileLog, gvfs release. Same names as CameraKitWin.
  app/PentaxUtility/   Avalonia app (C#): Core/ from Windows, Ui/ rewritten, Pages/ and Viewer/ ported.
  tools/PentaxProbe/   Milestone 1 probe, C on libusb.
  packaging/           70-pentaxutility.rules, .desktop file, icons, make-deb.sh, make-tarball.sh.
  docs/                PLAN.md, PORTING.md, BRIDGE.md, TESTING-LINUX.md, THIRD-PARTY.md.
```

## USB on Linux: libusb, udev and GNOME Files

Talk to the camera directly with libusb-1.0, sending PTP containers over the camera's bulk endpoints, so every Pentax vendor command passes exactly as the engine writes it. Linux has no built-in camera driver that sits in the way (Windows' WPD did), which makes this simpler than Windows.

| Option | Raw vendor commands | Install | Verdict |
| --- | --- | --- | --- |
| libusb-1.0 with our own PTP-over-USB framing | Yes, any opcode, any data phase | libusb-1.0-0 1.0.25 is in Ubuntu 22.04 and usually already installed | **Recommended** |
| libgphoto2 (2.5.27 in 22.04) | Only through its PTP2 "opcode" setting, with limited data handling | Present on GNOME desktops | No: a second protocol stack between the engine and the camera |
| Kernel or MTP (gvfs-mtp, mtpfs) | No: file access only | — | No |

**The transport (`USBBridge` in C, `LibUSBTransport` in Swift):**

- Find the camera by Ricoh Imaging's vendor ID 0x25FB (already in PTPKit's `PentaxModel`) and an interface of class 6, subclass 1, protocol 1 (still image). Claim it, find bulk in, bulk out and interrupt endpoints.
- One transaction at a time on a serial queue, as `WPDTransport` does: command container, optional data container out, data in (read in chunks until a short packet), response container. About 400 lines of C and 150 of Swift, the same shape as `WPDBridge`.
- The data phase is known from the container, so the WPD table of which operations carry data isn't needed.
- Timeouts per transaction, as now. A camera that stops answering gets `libusb_clear_halt` and a reconnect, the same recovery as the Mac.
- Plug and unplug: libusb hotplug callbacks on Linux, with the Windows watcher's 1.5-second poll as fallback. `CameraKitLinux` keeps the Windows names (`CameraWatcher`, a device struct, `FileLog`, `usbReport()`) so `AppCore` changes only its import.
- A camera in MSC mode shows only a mass-storage interface: the app says to set PTP, as Windows does for a card, and leaves it alone.
- The interrupt endpoint isn't needed: the Mac engine polls the status block (0x900F) and doesn't use PTP events.

**Access without root.** USB device files are root-only unless a udev rule opens them.

- The .deb installs `/lib/udev/rules.d/70-pentaxutility.rules`: `SUBSYSTEM=="usb", ATTR{idVendor}=="25fb", TAG+="uaccess"`. That gives the person at the desktop the camera, like systemd does for sound cards. The rule takes effect at the next plug-in.
- Ubuntu's own systemd and libgphoto2 rules may already grant PTP cameras to the desktop user. Not checked: milestone 1 looks at the camera's device file before and after our rule.
- The portable tar.gz can't install a rule, so the app checks for access and shows the one `sudo` command to add it, and the README gives the same.

**GNOME Files holding the camera.** This is the Linux version of Explorer and AutoPlay. On a GNOME desktop, `gvfsd-gphoto2` mounts a PTP camera when it is plugged in and claims its USB interface, so libusb gets "busy". This is a long-known problem for digiKam and other apps ([Launchpad 288470](https://bugs.launchpad.net/ubuntu/+source/gvfs/+bug/288470)).

- The app spots it: claiming fails with busy, and `gio mount -l` lists a `gphoto2://` mount for the camera.
- It offers **Release from Files**, which runs `gio mount -u` on that mount (the same as the eject button in Files), then connects. A setting does it by itself each time.
- The README also gives the eject button, and turning off automount (`org.gnome.desktop.media-handling automount`), which affects all removable media, so it's not the default.
- Shotwell, Rapid Photo Downloader, darktable and digiKam can also hold the camera. The app names the process when it can, as the Windows version names other apps.
- To try in milestone 1: whether gvfs mounts the camera again after release while the app has it open (it shouldn't, since the interface is claimed), and whether a udev property can keep gvfs off Pentax bodies only.

**Other Linux cases to test:** USB autosuspend (a camera left idle in a tool), USB 3 and USB-C ports, a hub, suspend and resume of the PC, and a camera plugged in before the app starts.

## Window toolkit

Use Avalonia 12 (C#, MIT) and port the Windows pages to it, because it keeps the Windows window's 5,669 lines of C# and its bridge, and gives the same layout on Linux.

| Option | What carries over | Look on Ubuntu | Risk | Verdict |
| --- | --- | --- | --- | --- |
| **Avalonia 12 + .NET 8 (C#)** | Core bridge as is; pages and viewer keep their logic, layout and commands; WinUI controls map to Avalonia ones of the same name (StackPanel, TextBlock, Button, ScrollViewer, RadioButtons via ListBox) | Fluent theme: like the Windows version, not like GNOME | Ubuntu 22.04 is Avalonia's tier 2 (best effort); X11 or XWayland | **Recommended** |
| GTK4 + libadwaita, in C or Python | The C interface only; every screen rewritten | Native GNOME | 22.04 has GTK 4.6.9 and libadwaita 1.1.7, both old, so newer widgets are missing | Second choice |
| GTK4 from Swift (adwaita-swift, SwiftGtk) | Engine without the C interface; screens rewritten in Swift | Native GNOME | Young bindings, few apps, the same libadwaita 1.1 limits | No |
| Qt 6 (C++ or QML) | The C interface only; screens rewritten | Neutral, good on KDE | Qt 6.2 in 22.04, or bundle Qt; LGPL bundling rules | No |
| Electron or a web UI | The C interface only | Not native | Large download, a third UI to keep | No |

**What the Avalonia port involves:**

- `Ui/Ui.cs` (the `U` helpers that build rows, headings, buttons and spinners) and `Common.cs` are rewritten for Avalonia. Pages call those helpers, so most page code stays as written.
- Charts and maps are drawn on a Canvas in WinUI; Avalonia's Canvas and drawing work the same way. Keep the rule from the Windows fix: size from the space given, never zero.
- File pickers and drag and drop use Avalonia's StorageProvider and DragDrop, which on Ubuntu use the GTK or portal file chooser.
- `Shell.cs`: Show in Files uses the freedesktop FileManager1 `ShowItems` call (Nautilus selects the file), else `xdg-open` on the folder. Choose Stacking App picks an executable or an installed app's `.desktop` file.
- Viewer: Keep Display Awake uses the freedesktop ScreenSaver `Inhibit` call instead of `SetThreadExecutionState`; Show on Display uses Avalonia's Screens list.
- Keys: the Windows Ctrl and Alt shortcuts stay; Ctrl+Enter, Ctrl+O, Ctrl+R and Ctrl+Shift+T are free in GNOME.
- Icons: the Windows Segoe glyphs are replaced by a free icon set such as Fluent UI System Icons (MIT), matched one to one.

**Trade-off to accept:** GNOME users will see a window that looks like the Windows app. In return the three versions keep one layout, and a fix to a page can be made the same way in WinUI and Avalonia. Avalonia could later replace WinUI on Windows too, leaving one C# window for both, but that's not part of this plan.

## Packaging for Ubuntu 22.04, and CI

Ship a .deb as the main download, because only a package can install the udev rule, plus a portable tar.gz. Build everything on Ubuntu 22.04 so it also runs on 24.04 and later.

**What goes in the app folder (`/opt/pentaxutility`):**

- `PentaxUtility` (Avalonia, .NET 8 published self-contained for linux-x64, so no .NET install is needed), with `InvariantGlobalization` on so it doesn't need the system's ICU.
- `libPentaxCore.so`, `pentaxcli`, and the Swift runtime libraries from the toolchain's `usr/lib/swift/linux` (swiftCore, Foundation, Dispatch, the concurrency runtime and ICU data), found through an `$ORIGIN` rpath. This is how Windows ships the Swift DLLs. Linking the Swift runtime statically into the .so is worth a try to cut size.
- LibRaw and stb are compiled into the engine, as on Windows. Licences in a `Licenses` folder.
- System libraries used, all in a standard Ubuntu desktop: libusb-1.0-0 (1.0.25), libx11-6, libice6, libsm6, libfontconfig1. The .deb lists them as dependencies.
- Expected size about 100 to 150 MB unpacked, to be measured.

| Format | udev rule | Works on 22.04 as is | Verdict |
| --- | --- | --- | --- |
| **.deb** (`PentaxUtility-<version>-amd64.deb`) | Installed, and udev reloaded | Yes, opens in App Center or `sudo apt install ./file.deb` | **Main download** |
| **tar.gz** (`PentaxUtility-<version>-Linux-x64.tar.gz`) | No: the app shows the one command to add it | Yes | **Second download** |
| AppImage | No | Needs `libfuse2`, which 22.04 doesn't install by default | Later, if asked for |
| Flatpak | No: needs full device access and can't add rules | Needs Flatpak set up first | Not for the beta |
| Snap | Needs a USB interface review by the Snap Store | Yes | Not for the beta |

- **Which systems:** built against glibc 2.35, so Ubuntu 22.04, 24.04 and 26.04, Debian 12 and later, Linux Mint 21 and later and Pop!\_OS 22.04 and later should work. Only 22.04 is tested. Ubuntu 22.04's standard support ends in 2027.
- **x64 only** for the beta. ARM64 (Raspberry Pi 5, ARM laptops) would be a second build of the same code.
- **Unsigned**, like the Windows beta. A .deb installed from a file needs no signature; an apt repository would, and isn't planned.
- **Settings and files** follow the XDG folders: settings in `~/.config/PentaxUtility`, history in `~/.local/share/PentaxUtility`, cache in `~/.cache/PentaxUtility`, logs in `~/.local/state/PentaxUtility/Logs`. `FileLog` and `Defaults` get a Linux branch.

**Swift version.** swift.org's Ubuntu 22.04 page offers Swift 6.4.4; the Windows CI uses 6.2. Pin the Linux build to the same version as Windows so both build the same engine the same way, and move both together.

**CI on GitHub.** GitHub deprecated its `ubuntu-22.04` runner image on 17 September 2026 and removes it on 17 April 2027. So the Linux workflow runs on `ubuntu-24.04` runners inside an `ubuntu:22.04` container, which keeps the glibc 2.35 baseline and survives the removal.

1. Install Swift (pinned) and the .NET 8 SDK in the container.
2. Build one module per step with time limits, with the build folder cached, as `windows.yml` does: LibRaw and ImagingBridge, PTPKit and ImageKit, ToolKit, USBBridge and CameraKitLinux, AppCore, then `libPentaxCore.so`, `pentaxcli` and `RunTests`.
3. Run the Mac's 171 tests, plus Linux tests that replay recorded PTP traffic through the libusb framing.
4. Publish the Avalonia app, start it once under Xvfb, and save a screenshot of each tool, as the Windows build does.
5. Build the .deb and tar.gz, then install the .deb in a fresh `ubuntu:22.04` container and run `pentaxcli version` and the app, to catch a missing library on a clean machine.
6. A separate PentaxProbe workflow builds the probe on its own. Tags `vX.Y.Z` build the release files, attached to a GitHub release by hand after testing.

## Milestones

Six milestones, the same as Windows, for about 7 to 10 build days plus the maintainer's camera sessions. Only milestone 1 needs a camera before the rest is built; after it, the build can run straight through to the full camera pass, as chosen for Windows.

1. **Repo and PentaxProbe for Linux (1 build day, then one camera session).** The maintainer creates the private repo. Starter files, `upstream/` at Mac v1.0.2, and CI building the engine and running the 171 tests in an Ubuntu 22.04 container. PentaxProbe for Linux, a small C++ program on libusb, runs the Windows probe's seven steps and adds three: a focus move each way, whether the camera's device file is open to the user without root, and whether GNOME Files holds the camera and lets go after `gio mount -u`. **Gate:** vendor mode, status block, live view, a shot, a download and focus work on the K-1, KP and K-3 Mark III, without root.
2. **Engine on Linux (1 to 2 days).** USBBridge and LibUSBTransport, CameraKitLinux with hotplug, AppCore and `pentaxcli` on them, XDG folders, PTP replay tests. Smoke test on the three bodies with `pentaxcli info`, a shot and a download.
3. **Imaging parity (half a day to a day).** Linux runs the same LibRaw build and the same Swift as Windows, so on a golden set of PEF, DNG and JPEG files (dark frames, sky shots, lens charts, stars, Pixel Shift, negatives) Linux should match Windows exactly, and match the Mac within the tolerances Windows found. Differences mean a bug, not a RAW engine difference.
4. **Window and first tools (1.5 to 2 days).** Avalonia shell with the sidebar in three groups, settings, About, the viewer window, Tether, Live View and Camera Info, Release from Files, Show in Files.
5. **The other nine tools (2 to 3 days).** Hot Pixel Check, Sensor Dust Check, Camera Health Log, Star Focus Meter, AF Fine-Tune Helper, Lens Test, Focus Stacking, Film Scanning and Pixel Shift, with charts and maps.
6. **Packaging and beta (1 day, then the camera pass).** The .deb with the udev rule, the tar.gz, a Linux README, and the full `docs/TESTING-LINUX.md` on each body. Once it passes, the maintainer makes the repo public and publishes the first Linux release on GitHub.

## Camera test plan

`docs/TESTING-LINUX.md` follows `docs/TESTING-WINDOWS.md` part for part on the maintainer's Ubuntu 22.04 machine with the K-1, KP and K-3 Mark III, and adds the Linux cases below. Parts 1 and 2 decide whether the rest can work.

| Part | From Windows | Added for Linux |
| --- | --- | --- |
| 0. Getting it | Download from Actions, install, About shows 1.0.2 and LibRaw | Install the .deb from Files and with `apt`; run the tar.gz; `pentaxcli version` |
| 1. The camera connects | Control mode, Take Photo in JPEG, PEF, DNG and RAW+JPEG, exposure both ways, interval timer, focus moves | First plug-in with and without GNOME Files mounting it; Release from Files; tar.gz without the udev rule shows the command; no root anywhere |
| 2. Unplugging | Idle, during Live View, during a download: no half file, reconnects | Suspend and resume the PC with the camera on; USB 3, USB-C and a hub; idle 10 minutes (autosuspend) |
| 3. The viewer | New photos, keys, 100%, RAW at 100%, full screen, second screen, keep awake | Wayland session (default) and X11 session; screen stays awake |
| 4. Live View and Camera Info | Frame rate, grid, peaking, histogram, focus check; battery, cards, clock | Same; compare frame rates with Windows' (14 fps K-1 and KP, 10 fps K-3 Mark III) |
| 5. Measuring tools | Hot Pixel (30 s at ISO 1600), Dust, Health Log CSV, Star Focus, AF Fine-Tune, Lens Test PDF and CSV | Results equal to Windows on the same files; CSV opens in LibreOffice Calc; PDF prints at A4 and Letter |
| 6. Film, stacking, Pixel Shift | Colour and B&W negatives, 16-bit sRGB TIFF, stacking app, K-1 merge memory | TIFF opens in GIMP and darktable; a Linux stacking app or an .AppImage; memory in System Monitor |
| 7. Other systems | Windows 10 | Ubuntu 24.04 live USB, parts 0 to 3, if a second machine is handy |

Three checks carried from Windows' findings: a memory card or an MSC-mode camera is never offered as a camera; a 30-second dark frame lands in Hot Pixel Check, not the save folder; Hot Pixel Check doesn't call a capped dark frame too bright.

The log is in `~/.local/state/PentaxUtility/Logs` (Camera > Show Log Files) and, as on Windows, never holds serial numbers or the USB device path.

## Risks

The biggest risk is GNOME Files holding the camera; the rest are known and have a fallback.

| Risk | What could happen | Fallback |
| --- | --- | --- |
| GNOME Files (gvfs) holds the camera | Connect fails with busy; gvfs mounts it again after release | Release from Files, an auto-release setting, a README step; a udev property to keep gvfs off Pentax bodies, if milestone 1 finds one |
| No access without root | The camera's device file is root-only on some setups | The .deb's uaccess rule; the tar.gz shows the command; a `plugdev` group rule as a last resort |
| A Pentax body behaves differently over libusb | Bulk transfer sizes, a short final packet or a stall on a long download | PentaxProbe catches it in milestone 1; clear halt and retry, as the Mac recovers |
| Avalonia on 22.04 is best effort | A rendering or input bug under XWayland | Test Wayland and X11 sessions; Avalonia 12.1's native Wayland as an option |
| Three copies of the shared Swift drift | A fix made in Windows' AppCore misses Linux | Sync from the Windows repo by script, as from the Mac; later one shared engine package (question 2) |
| Swift on Linux toolchain issues | Foundation differences from Windows, compile stalls | CI from day one, module-by-module steps with time limits, the same Swift version as Windows |
| Missing library on a clean machine | The app won't start after install | CI installs the .deb in a fresh 22.04 container and starts it |
| C interface threading on Linux | Events arrive on an engine thread | Same rule as Windows: the window moves each event to its UI thread (Avalonia's Dispatcher) |
| GitHub drops the 22.04 runner | CI stops on 17 April 2027 | Already avoided: 24.04 runners with a 22.04 container |
| The 30-second dark frame | A long exposure lands as an ordinary photo | Fix in the shared engine; until then set the shutter in Hot Pixel Check |

From the Gemini review of Windows, three items change on Linux: COM threading goes away, UTF-8 paths are native, and Explorer contention becomes gvfs contention. C buffer ownership, upstream drift, TIFF and ICC parity, and runtime libraries on a clean machine carry over, and are covered above.

## Decisions, 22 December 2026

The maintainer chose the recommended answer to all nine questions on 22 December 2026. The first two shape the build; the rest match what was decided for Windows.

| # | Question | Decision |
| --- | --- | --- |
| 1 | Window toolkit: Avalonia (keeps the Windows C#, looks like the Windows app) or GTK4 and libadwaita (looks like GNOME, every screen rewritten)? | Avalonia |
| 2 | Shared code: copy Windows' Swift into the Linux repo by script for now, or first move it into one engine package both repos use (changes the Windows repo)? | Copy by script now; one shared package after the Linux beta |
| 3 | Build order: probe gate with a camera first, then build straight through and test everything at the end, as for Windows? | Yes |
| 4 | Version numbers match the Mac, so the first Linux release is 1.0.2 (or whatever the Mac is at)? | Yes |
| 5 | Downloads: .deb and tar.gz on GitHub Releases only, no Flathub, Snap Store or apt repository for the beta? | Yes |
| 6 | Unsigned beta, no paid signing? | Yes |
| 7 | Systems: Ubuntu 22.04 x64 tested, 24.04 and other glibc 2.35+ systems said to work but untested, no ARM64 yet? | Yes; try a 24.04 live USB if handy |
| 8 | Beta bodies: K-1, KP and K-3 Mark III, as for Mac and Windows? | Yes |
| 9 | Release from Files: ask each time, or let the app release the camera from GNOME Files by itself? | Ask the first time, with a box to do it by itself from then on |

The private repo `tli0312/pentaxutilitylinux` was created on 22 December 2026 and starts with this plan, the GPLv3 licence and PentaxProbe for Linux (milestone 1).

## As built, 22 December 2026

Milestones 2 to 6 were built straight through, as decided, with the camera
test kept for the end. Where the build differs from the plan above:

- **Avalonia 11.3, not 12.** The window uses Avalonia 11.3 (the long-standing
  release line, with .NET 8). Everything the plan needed is in it; moving to
  12 later is a package change.
- **Icons** are plain symbols from the system fonts, standing in for Segoe
  Fluent Icons, so no icon font is shipped.
- **Keep Display Awake** holds `gnome-session-inhibit` (or `systemd-inhibit`)
  while the viewer is open, instead of a D-Bus call, because a D-Bus
  inhibitor ends as soon as the calling program does.
- **TIFF in the viewer**: Avalonia's decoder doesn't read TIFF, so the window
  has its own small reader for the TIFFs the tools write.
- **Checks on GitHub**: every tool is opened in a virtual screen and pictured,
  and the .deb is installed, started and removed on a clean Ubuntu 22.04.
- **GNOME Files, decision 9 changed after the camera tests:** the app now
  takes the camera back from Files by itself, for PTP (gphoto2) and MTP
  (the K-3 Mark III) alike, because asking held up every reconnect. Asking
  first is a choice in the Camera menu.
