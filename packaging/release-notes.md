The first Linux version of PentaxUtility: the same twelve tools as the Mac and Windows apps, for Ubuntu 22.04 and later on 64-bit x86.

This is a beta. It has been tried on Ubuntu 22.04 with a K-1, KP and K-3 Mark III, but not yet in the Wayland session or on newer Ubuntu releases.

Updated 28 December 2026: photos now download from the 645Z, the same fix as the Mac app's 1.0.2. The 645Z doesn't have the newer Pentax download commands the K-1, KP and K-3 Mark III use, so downloads failed with "OperationNotSupported (0x2005)". PentaxUtility now uses the standard USB photo commands on it. This hasn't been confirmed on a 645Z yet, so reports are welcome. Nothing changes for other cameras.

How to install: download ONE of the two files below. You don't need both.
- Most people: download pentaxutility_VERSION_amd64.deb, then run `sudo apt install ./pentaxutility_VERSION_amd64.deb` in the folder you downloaded it to. It installs the app, adds it to the app menu, and sets up the camera so you don't need root.
- If you'd rather not install a package: download PentaxUtility-VERSION-linux-x86_64.tar.gz, unpack it where you want to keep it, and run `./install.sh` from its folder once.

The packages aren't signed. SHA256SUMS lets you check a download with `sha256sum -c SHA256SUMS --ignore-missing`.

Set the camera's USB mode to PTP (the K-3 Mark III's menu calls it MTP), and close other apps that use the camera. If GNOME Files opens the camera when it's plugged in, PentaxUtility takes it back by itself. The README has the full steps for each tool.

On a Mac or a Windows PC? Get [PentaxUtility for Mac](https://github.com/tli0312/PentaxUtility/releases) or [PentaxUtility for Windows](https://github.com/tli0312/pentaxutilitywindows/releases) instead.

If something doesn't work, please open an issue and attach the log file (Camera > Show Log Files).
