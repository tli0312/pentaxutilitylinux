# PentaxUtility for Linux

The Linux port of [PentaxUtility](https://github.com/tli0312/PentaxUtility), the free, open-source app of twelve tools for Pentax cameras: tethered shooting, Live View, Film Scanning, Focus Stacking, Pixel Shift, Camera Info, Hot Pixel Check, Sensor Dust Check, Camera Health Log, Star Focus Meter, AF Fine-Tune Helper and Lens Test, all over a USB cable.

The Linux app keeps the same name, the same features and a window laid out as close as possible to the Mac and [Windows](https://github.com/tli0312/pentaxutilitywindows) versions. It reuses the camera engine and measuring code those two share, with Linux-specific code for USB (libusb, with a udev rule so no root is needed) and a window built with Avalonia from the Windows version's C#.

**Status:** milestone 1. Nothing to download yet. The plan is in [docs/PLAN.md](docs/PLAN.md), and the first camera test is [PentaxProbe](tools/PentaxProbe/README.md).

## Licence

PentaxUtility for Linux is free software under the GNU GPL version 3, the same licence as the Mac and Windows apps (see [LICENSE](LICENSE)). Third-party components and their licences will be listed here and in the app's About window as they are added.
