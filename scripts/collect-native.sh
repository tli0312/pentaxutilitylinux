#!/bin/bash
# collect-native.sh: put libPentaxCore.so, pentaxcli and the Swift runtime
# libraries they use into one folder, each finding the others through an
# $ORIGIN run path, so the app runs on a machine with no Swift installed.
#
# Usage: scripts/collect-native.sh <output-folder>   (after swift build -c release)
set -euo pipefail
cd "$(dirname "$0")/.."
OUT="${1:?usage: scripts/collect-native.sh <output-folder>}"
BIN=.build/release
mkdir -p "$OUT"
cp "$BIN/libPentaxCore.so" "$BIN/pentaxcli" "$OUT/"

swiftlib="$(dirname "$(readlink -f "$(command -v swift)")")/../lib/swift/linux"
swiftlib="$(readlink -f "$swiftlib")"
echo "Swift runtime: $swiftlib"

# Every library the two need that comes from the Swift toolchain, and theirs in turn.
copied=1
while [[ $copied -gt 0 ]]; do
    copied=0
    for f in "$OUT"/*.so* "$OUT/pentaxcli"; do
        while read -r lib path; do
            [[ "$path" == "$swiftlib"/* ]] || continue
            if [[ ! -e "$OUT/$lib" ]]; then
                cp -L "$path" "$OUT/$lib"
                copied=$((copied + 1))
            fi
        done < <(LD_LIBRARY_PATH="$OUT:$swiftlib" ldd "$f" 2>/dev/null | awk '$2 == "=>" && $3 ~ /^\// { print $1, $3 }')
    done
done

for f in "$OUT"/*.so* "$OUT/pentaxcli"; do
    patchelf --set-rpath '$ORIGIN' "$f"
done
echo "Native files in $OUT:"
ls -la "$OUT"
