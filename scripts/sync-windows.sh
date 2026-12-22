#!/bin/bash
# sync-windows.sh: copy the engine parts of PentaxUtility for Windows into Sources/.
#
# Usage: scripts/sync-windows.sh <commit-or-tag> [path-to-a-pentaxutilitywindows-checkout]
#
# The Windows version took the Mac app's code off Apple's frameworks. Everything
# it added except the USB layer is plain Swift, C and C++, so Linux builds the
# same files: AppCore (the session, the twelve tool models and the viewer),
# ToolKit's PhotoPixels on LibRaw and stb, the TIFF writer, ImagingBridge,
# CryptoKitShim, the PentaxCore C interface and pentaxcli. The Windows USB code
# (WPDBridge, CameraKitWin) is not copied; Linux has USBBridge and CameraKitLinux.
#
# After copying, the script applies scripts/linux-changes.patch: the few lines
# that differ on Linux (imports, folder names, the word Windows). If the patch
# no longer applies, the script stops and lists the files to look at, and
# docs/PORTING.md says how to bring the patch up to date.
set -euo pipefail
cd "$(dirname "$0")/.."

REF="${1:?usage: scripts/sync-windows.sh <commit-or-tag> [checkout]}"
SRC="${2:-}"
REPO_URL="https://github.com/tli0312/pentaxutilitywindows"

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
if [[ -z "$SRC" ]]; then
    git clone --quiet "$REPO_URL" "$work/win"
    SRC="$work/win"
fi
git -C "$SRC" checkout --quiet "$REF"
commit="$(git -C "$SRC" rev-parse HEAD)"

modules=(AppCore ImagingBridge CryptoKitShim PentaxCore pentaxcli)
for m in "${modules[@]}"; do
    rm -rf "Sources/$m"
    cp -R "$SRC/Sources/$m" "Sources/$m"
done
# ToolKit: the Windows files only. Upstream/ comes from the Mac by sync-upstream.sh.
mkdir -p Sources/ToolKit
find Sources/ToolKit -maxdepth 1 -type f -name '*.swift' -delete
cp "$SRC"/Sources/ToolKit/*.swift Sources/ToolKit/

cat > WINDOWS.lock <<LOCK
# The PentaxUtility for Windows engine files in Sources/. Written by scripts/sync-windows.sh; don't edit.
repository: $REPO_URL
commit: $commit
modules: ${modules[*]} ToolKit
LOCK

if [[ -s scripts/linux-changes.patch ]]; then
    if ! git apply --3way scripts/linux-changes.patch; then
        echo "scripts/linux-changes.patch didn't apply cleanly; see docs/PORTING.md." >&2
        exit 1
    fi
fi
echo "Synced the Windows engine at $commit."
