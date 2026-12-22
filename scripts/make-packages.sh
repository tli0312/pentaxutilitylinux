#!/bin/bash
# Builds the .deb and the tar.gz from the published app folder and the
# engine's native files.
#
#   scripts/make-packages.sh <published app folder> <output folder>
#
# The app folder is `dotnet publish` output with libPentaxCore.so, pentaxcli
# and the Swift runtime beside PentaxUtility (scripts/collect-native.sh).
set -euo pipefail
repo=$(cd "$(dirname "$0")/.." && pwd)
app=$(cd "$1" && pwd)
mkdir -p "$2"
out=$(cd "$2" && pwd)
version=$(sed -n 's:.*<Version>\(.*\)</Version>.*:\1:p' "$repo/app/PentaxUtility/PentaxUtility.csproj")
arch=amd64
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT

for f in PentaxUtility libPentaxCore.so pentaxcli; do
  [ -e "$app/$f" ] || { echo "$f is missing from $app"; exit 1; }
done

# ---- .deb: the app in /opt/pentaxutility, a menu entry, the icon and the
# udev rule that lets the person at the desktop use the camera.
root="$work/deb"
install -d "$root/opt/pentaxutility" "$root/usr/bin" "$root/usr/share/applications" \
  "$root/usr/share/icons/hicolor/256x256/apps" "$root/lib/udev/rules.d" \
  "$root/usr/share/doc/pentaxutility" "$root/DEBIAN"
cp -a "$app/." "$root/opt/pentaxutility/"
add_licences() {
  cp "$repo/LICENSE" "$repo/docs/THIRD-PARTY.md" "$1/"
  mkdir -p "$1/Licenses"
  cp "$repo/upstream/ThirdParty/LibRaw/LICENSE.LGPL" "$1/Licenses/LibRaw-LICENSE.LGPL.txt"
  cp "$repo/upstream/ThirdParty/LibRaw/COPYRIGHT" "$1/Licenses/LibRaw-COPYRIGHT.txt"
}
add_licences "$root/opt/pentaxutility"
ln -s /opt/pentaxutility/PentaxUtility "$root/usr/bin/pentaxutility"
ln -s /opt/pentaxutility/pentaxcli "$root/usr/bin/pentaxcli"
install -m 644 "$repo/packaging/pentaxutility.desktop" "$root/usr/share/applications/pentaxutility.desktop"
install -m 644 "$repo/app/PentaxUtility/Assets/PentaxUtility.png" "$root/usr/share/icons/hicolor/256x256/apps/pentaxutility.png"
install -m 644 "$repo/packaging/70-pentaxutility.rules" "$root/lib/udev/rules.d/70-pentaxutility.rules"
cat > "$root/usr/share/doc/pentaxutility/copyright" <<COPY
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: PentaxUtility
Source: https://github.com/tli0312/pentaxutilitylinux

Files: *
License: GPL-3.0-or-later
 The full licence is in /opt/pentaxutility/LICENSE. Third-party parts and
 their licences are listed in /opt/pentaxutility/THIRD-PARTY.md.
COPY
find "$root/opt/pentaxutility" -type d -exec chmod 755 {} +
find "$root/opt/pentaxutility" -type f -exec chmod 644 {} +
chmod 755 "$root/opt/pentaxutility/PentaxUtility" "$root/opt/pentaxutility/pentaxcli" "$root/opt/pentaxutility/createdump" 2>/dev/null || true
size=$(du -sk "$root" | cut -f1)
cat > "$root/DEBIAN/control" <<CONTROL
Package: pentaxutility
Version: $version
Architecture: $arch
Maintainer: PentaxUtility <noreply@github.com>
Installed-Size: $size
Depends: libc6 (>= 2.35), libstdc++6, libgcc-s1, zlib1g, libusb-1.0-0, libx11-6, libice6, libsm6, libxi6, libxrandr2, libxcursor1, libfontconfig1, fonts-dejavu-core
Recommends: gnome-session-bin | systemd
Section: graphics
Priority: optional
Homepage: https://github.com/tli0312/pentaxutilitylinux
Description: Tethering, live view and camera checks for Pentax cameras
 PentaxUtility controls Pentax K-1, K-1 Mark II, KP and K-3 Mark III bodies
 over USB: tethered shooting, live view with focus peaking, focus stacking,
 Pixel Shift merging, film scanning, star focus, AF fine-tune and lens tests,
 and camera checks for hot pixels, sensor dust and shutter count.
 .
 It installs a udev rule so the person at the desktop can use the camera
 without root.
CONTROL
cat > "$root/DEBIAN/postinst" <<'POST'
#!/bin/sh
set -e
if [ "$1" = configure ]; then
  # The camera rule takes effect for cameras plugged in from now on; a
  # camera already plugged in is picked up too.
  if command -v udevadm >/dev/null 2>&1; then
    udevadm control --reload-rules || true
    udevadm trigger --subsystem-match=usb --attr-match=idVendor=25fb || true
  fi
  command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database -q /usr/share/applications || true
  command -v gtk-update-icon-cache >/dev/null 2>&1 && gtk-update-icon-cache -q -t /usr/share/icons/hicolor || true
fi
exit 0
POST
cat > "$root/DEBIAN/postrm" <<'POST'
#!/bin/sh
set -e
if [ "$1" = remove ] || [ "$1" = purge ]; then
  command -v udevadm >/dev/null 2>&1 && udevadm control --reload-rules || true
fi
exit 0
POST
chmod 755 "$root/DEBIAN/postinst" "$root/DEBIAN/postrm"
deb="$out/pentaxutility_${version}_${arch}.deb"
dpkg-deb --root-owner-group --build -Zxz "$root" "$deb"
echo "Made $deb"

# ---- tar.gz: the same app folder, to run from anywhere, with a script that
# adds the menu entry and, with sudo, the udev rule.
name="PentaxUtility-$version-linux-x86_64"
tdir="$work/$name"
mkdir -p "$tdir"
cp -a "$app/." "$tdir/"
add_licences "$tdir"
cp "$repo/packaging/70-pentaxutility.rules" "$tdir/"
cp "$repo/packaging/pentaxutility.desktop" "$tdir/pentaxutility.desktop.in"
cat > "$tdir/install.sh" <<'INSTALL'
#!/bin/bash
# Adds PentaxUtility to the app menu for you, from where this folder is now,
# and installs the camera rule (which asks for your password with sudo).
# Move the folder where you want to keep it before running this.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
apps="$HOME/.local/share/applications"
icons="$HOME/.local/share/icons/hicolor/256x256/apps"
mkdir -p "$apps" "$icons"
sed "s:/opt/pentaxutility:$here:g" "$here/pentaxutility.desktop.in" > "$apps/pentaxutility.desktop"
cp "$here/Assets/PentaxUtility.png" "$icons/pentaxutility.png"
echo "Added PentaxUtility to the app menu."
if [ ! -f /etc/udev/rules.d/70-pentaxutility.rules ] && [ ! -f /lib/udev/rules.d/70-pentaxutility.rules ]; then
  echo "Installing the camera rule, so PentaxUtility can use the camera without root:"
  sudo install -m 644 "$here/70-pentaxutility.rules" /etc/udev/rules.d/70-pentaxutility.rules
  sudo udevadm control --reload-rules
  sudo udevadm trigger --subsystem-match=usb --attr-match=idVendor=25fb || true
  echo "Done. Unplug the camera and plug it in again if it was connected."
fi
INSTALL
chmod 755 "$tdir/install.sh"
cat > "$tdir/README.txt" <<README
PentaxUtility $version for Linux (x86-64, Ubuntu 22.04 or later)

Run ./install.sh once: it adds PentaxUtility to the app menu and installs the
camera rule (with sudo) that lets you use the camera without root. Or start
./PentaxUtility directly.

The .deb from the same release does all of this for you.
README
tarball="$out/$name.tar.gz"
tar -C "$work" -czf "$tarball" "$name"
echo "Made $tarball"
(cd "$out" && sha256sum "$(basename "$deb")" "$(basename "$tarball")" > SHA256SUMS)
cat "$out/SHA256SUMS"
