# Keeping the Linux version in step with the Mac and Windows apps

The Linux version is built from two other repositories, copied in by script:

- The Mac app (github.com/tli0312/PentaxUtility), unchanged, in `upstream/`.
  `upstream/UPSTREAM.lock` names the Mac release. `scripts/sync-upstream.sh`
  copies it, the same script as the Windows repository's.
- The Windows port's portable engine (github.com/tli0312/pentaxutilitywindows):
  `Sources/AppCore`, `ImagingBridge`, `CryptoKitShim`, `PentaxCore`,
  `pentaxcli` and the Windows `Sources/ToolKit` files. `WINDOWS.lock` names
  the Windows commit. `scripts/sync-windows.sh` copies them and then applies
  `scripts/linux-changes.patch`, the Linux edits to those folders.

Only `Sources/USBBridge` and `Sources/CameraKitLinux` (the camera over
libusb) and the window in `app/` are Linux's own. The window began as the
Windows app's C# and keeps its file layout, so a change to a Windows page can
be copied across by hand, file by file.

The version number matches the Mac version the build comes from.

## When the Mac or Windows app has a new release

1. Run `scripts/sync-upstream.sh <Mac checkout>` and
   `scripts/sync-windows.sh <Windows checkout>`. If the patch no longer
   applies, the script stops and names the files: make those Linux edits by
   hand, then refresh the patch (below).
2. Push and let the "Linux build" workflow build and test. PTPKit, ImageKit,
   the engine and the tests compile from the copied code as it is.
3. For each changed Windows page under `app/PentaxUtility/Pages`,
   `Ui` or `Viewer`, make the same change in the Linux file. The usual
   differences: Avalonia's `IsVisible` for `Visibility`, `Bounds.Width` for
   `ActualWidth`, `HotKey` for keyboard accelerators, `Margin` where WinUI
   gave a Grid `Padding`, `U.Field("Label", control)` for a `Header`, and
   `Dialog.Ask` for a `ContentDialog`. Words: "computer" for "PC", "Files"
   for "File Explorer".
4. Change the `<Version>` in `app/PentaxUtility/PentaxUtility.csproj` to the
   new Mac version.
5. Add the new camera test steps that touch Linux to `docs/TESTING-LINUX.md`.

## When the Mac app has a fix but no new release

A fix can land on the Mac repo's main with the version unchanged, as the
645Z download fix did in 1.0.2. If it is in PTPKit, ImageKit, the four shared
ToolKit files or the tests, Linux needs only the Mac sync: check out that
commit of the Mac repo and run `scripts/sync-upstream.sh main <Mac checkout>`.
`upstream/UPSTREAM.lock` then names main and the commit. Push, and the
"Linux build" workflow builds and tests it, and the build code in About
changes while the version stays the same. Run `sync-windows.sh` only when the
fix is in the Mac app's own window or session code, which reaches Linux
through the Windows port.

To put such a build on the release that already has that version, run the
"Replace release files" workflow from the Actions page with the release's tag
and the id of the green "Linux build" run. It checks SHA256SUMS and replaces
the .deb, tar.gz and SHA256SUMS on the release with that run's files.

## Refreshing the Linux patch

After editing any of the folders that `sync-windows.sh` copies:

    git diff "$(git log --format=%H -1 -- WINDOWS.lock)" -- \
      Sources/AppCore Sources/ImagingBridge Sources/CryptoKitShim \
      Sources/PentaxCore Sources/pentaxcli Sources/ToolKit \
      > scripts/linux-changes.patch

Keep these edits small. A change that would help Windows too belongs in the
Windows repository; after the beta the shared engine moves into one package
that both use.

## Making a release

Push a tag `vX.Y.Z` (the Mac version), or make the release on GitHub's
Releases page with a new tag `vX.Y.Z` on main. The workflow builds the .deb
and the tar.gz, installs the .deb on a clean Ubuntu 22.04, and attaches both
and `SHA256SUMS` to the release, drafting one if there isn't one yet. Its notes are `packaging/release-notes.md`, with
VERSION replaced by the version; edit that file first if the release needs
different words. Publish a draft by hand after testing.

## What differs from the Mac and Windows, on purpose

- USB is PTP over libusb, with the PTP framing in `USBBridge.cpp`. The
  `.deb` installs a udev rule (`packaging/70-pentaxutility.rules`) that gives
  the person at the desktop access to Ricoh's USB vendor ID 0x25FB, so the
  app runs without root.
- GNOME Files mounts every camera it sees (gphoto2 for PTP, MTP for the
  K-3 Mark III), which keeps other programs out. The app finds the program
  holding the camera's USB device file, unmounts Files' mount with
  `gio mount -u`, or stops the one gvfs backend holding it, and connects,
  by itself unless Camera > Ask Before Taking the Camera from GNOME Files
  is on. Newer gvfs names the mount after the camera with its serial number
  at the end, so the log writes the mount with that part left out
  (`GnomeFiles.forLog`).
- RAW files are read with LibRaw, as on Windows. The viewer reads TIFF files
  with its own reader (`Viewer/TiffReader.cs`), since Avalonia's decoder
  doesn't.
- The viewer keeps the screen awake with `gnome-session-inhibit`, or
  `systemd-inhibit` where that's missing.
- Settings live in `~/.config/PentaxUtility`, history in
  `~/.local/share/PentaxUtility`, caches in `~/.cache/PentaxUtility` and logs
  in `~/.local/state/PentaxUtility/Logs`, as the XDG folders say.
