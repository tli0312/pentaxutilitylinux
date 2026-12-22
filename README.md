# PentaxUtility for Linux

The Linux port of [PentaxUtility](https://github.com/tli0312/PentaxUtility), the free, open-source app of twelve tools for Pentax cameras: tethered shooting, Live View, Film Scanning, Focus Stacking, Pixel Shift, Camera Info, Hot Pixel Check, Sensor Dust Check, Camera Health Log, Star Focus Meter, AF Fine-Tune Helper and Lens Test, all over a USB cable.

The Linux app keeps the same name, the same features and a window laid out as close as possible to the Mac and [Windows](https://github.com/tli0312/pentaxutilitywindows) versions. It reuses the camera engine and measuring code those two share, with Linux-specific code for USB (libusb, with a udev rule so no root is needed) and a window built with Avalonia from the Windows version's C#.

**Status:** beta build, not yet tried with a camera. Every tool is built and opens, the engine passes the Mac app's 171 tests, and the .deb installs on a clean Ubuntu 22.04 on GitHub's machines. The first camera test follows [docs/TESTING-LINUX.md](docs/TESTING-LINUX.md).

## Requirements

- Ubuntu 22.04 or later, x86-64 (other distributions may work from the tar.gz, untested)
- A Pentax K-1, K-1 Mark II, KP or K-3 Mark III with its USB connection set to PTP

## Installing

Each green "Linux build" run on the Actions page has an artifact with two files:

- `pentaxutility_<version>_amd64.deb`: `sudo apt install ./pentaxutility_<version>_amd64.deb`. Installs to `/opt/pentaxutility`, adds the app to the menu, and installs the udev rule that lets you use the camera without root.
- `PentaxUtility-<version>-linux-x86_64.tar.gz`: unpack anywhere and run `./install.sh` once for the menu entry and the udev rule.

Ubuntu's Files app opens a camera as soon as it's plugged in, which keeps other programs out. PentaxUtility takes the camera back by itself; Camera > Ask Before Taking the Camera from GNOME Files makes it ask first.

## How it's built

- `upstream/`: the Mac app's code, unchanged (`scripts/sync-upstream.sh`).
- `Sources/`: the engine, `libPentaxCore.so`. The Windows port's portable engine (`scripts/sync-windows.sh`, with `scripts/linux-changes.patch`), plus the camera connection over libusb (`USBBridge`, `CameraKitLinux`).
- `app/PentaxUtility`: the window, the Windows app's C# on Avalonia 11.3. It talks to the engine as described in [docs/BRIDGE.md](docs/BRIDGE.md).
- `packaging/` and `scripts/make-packages.sh`: the .deb and tar.gz.
- `tools/PentaxProbe`: the small USB test program from milestone 1.

GitHub builds everything in an Ubuntu 22.04 container (`.github/workflows/linux.yml`). Keeping in step with the Mac and Windows apps is described in [docs/PORTING.md](docs/PORTING.md), and the plan in [docs/PLAN.md](docs/PLAN.md).

## Licence

PentaxUtility for Linux is free software under the GNU GPL version 3, the same licence as the Mac and Windows apps (see [LICENSE](LICENSE)). Third-party components and their licences are listed in [docs/THIRD-PARTY.md](docs/THIRD-PARTY.md), which ships with the app.
