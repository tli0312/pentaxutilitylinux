# PentaxProbe: the first camera test on Linux

PentaxProbe checks whether a Pentax camera answers Pentax's own USB commands on Linux through libusb, without root, and whether GNOME Files gets in the way. It is milestone 1 in [docs/PLAN.md](../../docs/PLAN.md), and the Linux counterpart of the Windows version's PentaxProbe. It changes no settings on the camera, and the test photo stays on the memory card.

## What it does

1. Lists the USB devices from Ricoh Imaging, their interfaces and any kernel driver bound to them.
2. Lists programs that can hold a camera (GNOME Files' gphoto2 service, Shotwell, darktable and others) and any camera GNOME Files has mounted.
3. Checks that your user can open the camera's device file without root, and shows what udev says about it.
4. Opens the camera and claims it. If GNOME Files holds it, it unmounts the camera from Files (the same as Files' eject button, `gio mount -u`) and claims it again. Then it checks that Files leaves it alone.
5. Reads the camera's model, firmware and battery level (standard PTP).
6. Puts the camera in Pentax control mode (vendor command 0x9001) and reads its status block (0x900F).
7. Turns live view on, saves one live view frame and counts frames for six seconds.
8. New on Linux: moves the focus 3 steps farther, then 3 nearer, saving a live view frame after each (0x9016, or 0x9017 on the KP and K-3 Mark III). This needs an AF lens with the camera set to AF.
9. Turns live view off, takes one photo without autofocus (0x9011) and downloads it with Pentax's download commands (0x900B to 0x900E), both files with RAW+JPEG.
10. Leaves Pentax control mode and writes a summary.

The serial number is never logged.

## Getting it

1. On the repo's **Actions** tab on GitHub, choose **PentaxProbe** and open the newest run with a green tick.
2. Under **Artifacts**, download **PentaxProbe**. It is a zip holding `PentaxProbe-linux-x64.tar.gz`.
3. Unpack it into a folder of its own:

```
mkdir -p ~/PentaxProbe && cd ~/PentaxProbe
unzip ~/Downloads/PentaxProbe.zip
tar xzf PentaxProbe-linux-x64.tar.gz
cd PentaxProbe
```

It needs Ubuntu 22.04 or later (64-bit Intel or AMD) and libusb, which a standard Ubuntu desktop already has. To build it yourself instead:

```
sudo apt install build-essential cmake pkg-config libusb-1.0-0-dev
cmake -S tools/PentaxProbe -B build && cmake --build build
```

## Before you run it

- Quit PentaxUtility, Shotwell, darktable, Rapid Photo Downloader and any other app that may use the camera. Leave GNOME Files as it is: the test checks it.
- On the camera: USB connection mode **PTP**, a stills exposure mode (P, Av, Tv or M), single-frame drive, live view off, and AF on the camera and the lens.
- Put an AF lens on with its cap off, pointed at something with detail, so the focus frames show the lens moving.
- Use a USB data cable straight into the PC, not through a hub, and switch the camera on.

## Running it

Run it from a terminal, **without** sudo, because one of the checks is whether your user can reach the camera:

```
./PentaxProbe
```

Each camera takes about a minute. Press Ctrl+C to stop early: it still leaves live view and control mode. Options: `--no-shot`, `--no-liveview`, `--no-focus`, and `--no-release` (don't unmount the camera from GNOME Files).

If it says your user can't open the camera, add the udev rule once, then unplug the camera and plug it back in:

```
sudo cp 70-pentaxutility.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules
```

Then run PentaxProbe again. Please send both runs: whether the rule was needed is one of the things this test finds out.

## What to send back

Each run writes a folder beside the program named `PentaxProbe-<date>-<time>` with:

- `PentaxProbe.log`, the whole log
- `liveview-frame.jpg`, the first live view frame
- `liveview-after-far.jpg` and `liveview-after-near.jpg`, after each focus move
- the test photo, one file or two with RAW+JPEG

Send the whole folder for each camera, or at least `PentaxProbe.log`. The summary at the end lists each step as PASS, FAIL, SKIPPED or INFO.

## Licence

PentaxProbe is part of PentaxUtility for Linux, free software under the GNU GPL version 3.
