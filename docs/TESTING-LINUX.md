# Trying PentaxUtility for Linux with a camera

The checklist for trying a build with a camera, on Ubuntu 22.04 (x86-64, the
GNOME desktop) with a K-1, KP or K-3 Mark III. Every build is also checked on
GitHub's machines with no camera: the engine's 179 tests, every tool opened in
a virtual screen, and the .deb installed and removed on a clean Ubuntu 22.04.
Go through it in order: parts 1 and 2 decide whether the rest can work. The
results of the beta's camera test are at the end.

Nothing here changes a camera setting except the ones you change yourself and
the clock when you set it. The log is in `~/.local/state/PentaxUtility/Logs`
(Camera > Show Log Files). It never holds serial numbers. When something goes
wrong, send the newest log file and say which step, with the time.

## 0. Getting it

1. On the repository's Actions page, open the newest green "Linux build" run
   and download the artifact `PentaxUtility-linux-…`. It holds
   `pentaxutility_1.0.2_amd64.deb` and `PentaxUtility-1.0.2-linux-x86_64.tar.gz`.
2. Install the .deb: `sudo apt install ./pentaxutility_1.0.2_amd64.deb`
   (the `./` matters). It goes in `/opt/pentaxutility`, adds PentaxUtility to
   the app menu and installs the camera rule (see part 2). It isn't signed,
   which apt doesn't mind for a local file.
3. Start PentaxUtility from the app menu. The window should open with the tool
   list on the left in three groups (Shooting, Camera, Focus and lens). Choose
   Help > About PentaxUtility: it should say 1.0.2 for Linux with the
   build's code, as in "1.0.2 (build 3bfa6aa)", the same seven characters
   as the build run and the artifact's name, and name LibRaw. The first line
   of each log file carries the same code.
4. If it doesn't open, run `pentaxutility` in a terminal and send what it
   prints, with `~/.local/state/PentaxUtility/Logs/startup.txt` and
   `crash.txt` if they're there. `pentaxcli version` checks the engine alone.

The tar.gz is the same app for running from a folder: unpack it, run
`./install.sh` once (it adds the menu entry and asks for your password to
install the camera rule), then start `./PentaxUtility`.

## 1. The USB check (PentaxProbe)

PentaxProbe is the small test program from milestone 1. It reads from the
camera and changes nothing on it. It shows whether Linux passes Pentax's own
USB commands, before the app relies on them.

1. From the newest green "PentaxProbe" run on the Actions page, download the
   `PentaxProbe` artifact and unpack it. `tools/PentaxProbe/README.md` has the
   details.
2. With the camera on, plugged in and set to PTP, run `./PentaxProbe` (no
   sudo, once the .deb is installed). Send the folder it makes.

If it says the camera is busy, GNOME Files has it (part 2, step 3): press the
eject button beside the camera in Files' sidebar and run it again.

## 2. The camera connects

1. Set the camera's USB connection to PTP (on the K-1 and KP: Setup menu >
   USB Connection > PTP; the K-3 Mark III uses PTP always). Turn it on and
   plug it in.
2. Ubuntu's Files app opens a camera as soon as it's plugged in, which keeps
   other programs out: through its PTP part for the K-1 and KP, and its MTP
   part for the K-3 Mark III, whose menu calls its USB mode MTP. PentaxUtility
   takes the camera back by itself, so it should connect within a few
   seconds with no question. The log says "Took the camera from GNOME Files"
   and how.
3. Camera > Ask Before Taking the Camera from GNOME Files brings back an
   orange bar with Release from Files instead. Turn it on, unplug and plug
   in: the bar should show, and Release should connect. Turn it off again.
   If neither works, press the eject button next to the camera in Files,
   then Camera > Reconnect, and send the log.
4. The header should show the camera's name with a green dot and "Pentax
   control mode". If it says "Basic mode: no shooting" on one of these three
   bodies, stop here and send the log and `pentaxcli info`.
5. If the header says PentaxUtility isn't allowed to use the camera, the
   camera rule isn't working: check `/lib/udev/rules.d/70-pentaxutility.rules`
   exists, unplug and plug in again, and send `ls -l /dev/bus/usb/*/*`.
6. In Tether, choose a save folder (File > Choose Save Folder, Ctrl+O) and
   press Take Photo (Ctrl+Enter). The photo should download to the folder,
   named as on the Mac. Try JPEG, RAW (PEF and DNG) and RAW+JPEG.
7. Change aperture, shutter speed, ISO and exposure compensation in the app,
   and on the camera's dials. Each should follow the other.
8. Set the interval timer to 3 shots 5 seconds apart and start it.
9. Open Live View with an AF lens and press → and ←: the focus should move.

## 3. Unplugging

1. With the camera idle, pull the cable. The header should say the camera is
   gone within a few seconds and the window should stay usable. Plug it back
   in: it should connect again (through part 2's bar if Files takes it).
2. Start Live View, pull the cable while the picture moves, plug it back in.
   Live View should be startable again.
3. With the app open, switch the camera off and on again (and once more
   with the cable pulled instead). It should connect again by itself within
   a few seconds, with no bar and no question: switching a camera on makes
   it a new USB device that GNOME Files may take first, and the app takes
   back a camera it was already using. The log then says "Releasing the
   camera from GNOME Files: it was in use here before it went away".
4. Pull the cable during a download. The folder should hold no half-written
   file, and the next shot after plugging back in should download.

## 4. The viewer

1. Window > Open Viewer (Ctrl+Shift+T). Take photos: each should show as soon
   as it has finished copying. Check portrait shots stand upright.
2. ← and → move between photos, Home and End (or L) go to the first and
   newest. The info bar shows at each change and fades; I pins it.
3. Double-click, Space or Z shows 100%; drag to move around, Esc goes back.
   With RAW+JPEG, the right-click menu's Options can show the RAW instead: a
   RAW shows its camera preview first and LibRaw's full picture at 100%.
   Put a Pixel Shift or Film Scanning TIFF in the folder: it should show too.
4. F (or F11) is full screen, Esc leaves it. If you have a second screen,
   right-click > Show on Display moves the viewer there, and it opens there
   next time.
5. Leave the viewer open longer than the screen-blank time in Settings >
   Power: with Keep Display Awake on, the screen shouldn't blank. Turn the
   option off and it should. Close the viewer and the main window: nothing
   should be left running (`pgrep -a PentaxUtility` prints nothing).

## 5. Live View and Camera Info

1. Live View: start it, check the frame rate in the header, the grid, focus
   peaking at the three sensitivities, and the histogram against a bright
   window. With an AF lens try ← → (small), Alt+← → and Shift+← → moves, and
   A for autofocus. Click a detail and press F for the 100% focus check, then
   200%, then Esc. Leave the tool: live view should stop.
2. Camera Info: compare battery, free space and free shots with the camera's
   own display, with one and two cards. Drop a JPEG, PEF and DNG from each
   body (from Files) and check the shutter count. Check the clock against the
   computer's, press Set to Computer Time, and check the camera's menu shows
   the new time.

## 6. The measuring tools

Use the same setups as on the Mac. Results should match the Windows app's,
since both read RAW files with LibRaw, and be close to the Mac's.

1. Hot Pixel Check: cap on, 30 s at ISO 1600, Take Dark Frame. Take a second
   one; most pixels should be "still there". Drop an ordinary photo: it should
   warn it's too bright. As on Windows, set the dark frame's shutter speed in
   the tool itself rather than on the camera.
2. Sensor Dust Check: f/16 to f/22 at a white wall or sky, +1 EV. Check the
   grade, the map and the flip view.
3. Camera Health Log: the body should appear with its shutter count. Name it,
   export the CSV, and check it opens in LibreOffice Calc.
4. Star Focus Meter: indoors with a pinhole light or outdoors on a star. Try
   live view measuring and a sweep of test shots, and Sweep Again Here.
5. AF Fine-Tune Helper: run a series at the camera's suggested values and
   check the chart and the "Sharpest at" line.
6. Lens Test: save the chart PDF and open it (it should print at A4/Letter
   with black squares). Shoot a series over 4 or 5 apertures, then Save CSV.

## 7. Film, stacking and Pixel Shift

1. Film Scanning: shoot a colour negative and a black-and-white one. Check the
   positive looks right, try Fine-tune, and save a TIFF. Open the TIFF in GIMP
   or darktable: it should be 16-bit and sRGB.
2. Focus Stacking: with live view, mark the start and end, shoot 8 shots in
   RAW+JPEG, then Show in Files. Choose a stacking app (a `.desktop` file
   from `/usr/share/applications`, or a program) and Open RAW in it.
3. Pixel Shift: with Pixel Shift Resolution on, press Shoot. The merged TIFF
   should appear in a Pixel Shift folder beside the RAW. Drop a K-1 Pixel
   Shift file and watch System Monitor: a few hundred MB to about 1.6 GB
   during the merge is expected; note it if it goes past 2 GB or stays high.

## Results, 22 December 2026

The 1.0.2 beta was tried on Ubuntu 22.04 (Ubuntu on Xorg) with a K-1, a KP and
a K-3 Mark III, in four rounds; the final build was 4e68487. Most tools worked
from the first round. Fixed along the way:

- The focus check shot showed only after another button was pressed. It now
  shows the camera's own full-size JPEG from inside the RAW at once (0.2 to
  0.3 s on the K-3 Mark III), with live view held still until it appears.
- Turning the camera off and on with the app open left it held by GNOME Files
  ("in use by another program"). The app now takes it back by itself, from
  both the gphoto2 (PTP) and the MTP backend.
- Lens Test showed no aperture buttons or Start until the tool was opened
  again. It now refreshes when the camera's controls arrive, as do AF
  Fine-Tune Helper, Focus Stacking and Star Focus Meter.
- The build code is shown in About, the log's first line and crash reports.

Still to look at or worth knowing:

- The K-1's dark frame at 30 s, ISO 1600 and 21 to 23 °C counts 5000+ hot
  pixels, against 403 to 818 on the KP. It hasn't been compared with the Mac
  app on the same file yet, so it may be what that sensor gives at that
  setting.
- The K-3 Mark III refuses focus moves of a single step; two or more work, so
  use the medium and large steps on that body.
- The Wayland session hasn't been tried with a camera.

## Update, 28 December 2026: 645Z downloads

The engine now has the Mac app's 645Z download fix (Mac commit 3ebe637, still
1.0.2). The 645Z doesn't have the Pentax download commands the K-1, KP and
K-3 Mark III use (0x900B to 0x900E), so every download failed with
OperationNotSupported (0x2005). On a 645Z the app now downloads with the
standard PTP commands (GetObjectInfo, then GetPartialObject in blocks, or
GetObject) and tells the camera with 0x9003 that each photo arrived. Files
already on the card are left alone. The K-1, KP and K-3 Mark III keep their
download path.

This is checked by the engine's tests with a simulated camera only. Nobody
has tried it on a 645Z on Linux (or on the Mac) yet. With a 645Z: connect,
take a photo with Take Photo and one with the camera's shutter button, and
check that both arrive and the log says "Download path: standard PTP
GetObject". Camera Info lists the download path too.

## What's known to be different from the Mac and Windows

- The window is Avalonia (the Windows app's code on a Linux toolkit), so
  controls look a little different; the layout, words and order follow the
  Mac app. The tool icons are plain symbols from the system fonts.
- RAW files are read with LibRaw, as on Windows.
- Settings are kept in `~/.config/PentaxUtility`, history in
  `~/.local/share/PentaxUtility`; a Mac's or PC's don't carry over.
- The beta is for Ubuntu 22.04 and later on x86-64. Other distributions may
  work from the tar.gz but aren't tested.
- Wayland: the app runs through XWayland, which Ubuntu 22.04 provides by
  default. Full screen and moving the viewer between screens are worth
  checking on both Ubuntu on Xorg and Ubuntu (Wayland) at the login screen.
