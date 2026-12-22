#!/bin/bash
# Starts the built app with no camera under a virtual screen, opens each tool
# in turn and takes a picture of the screen, and checks the app is still
# running and logged no crash. It catches a window that crashes on start or
# on a tool, which the compiler can't.
#
#   scripts/smoke-test.sh <app folder> <pictures folder>
#
# With PRINT_SHOTS=1 the pictures are also printed to the log as base64 JPEG,
# between "-----BEGIN SHOT name-----" lines, to read without downloading.
set -euo pipefail
app_dir=$(cd "$1" && pwd)
shots=$(mkdir -p "$2" && cd "$2" && pwd)
export HOME=$(mktemp -d)
export AVALONIA_TELEMETRY_OPTOUT=1
logs="$HOME/.local/state/PentaxUtility/Logs"
tools="Tether LiveView FocusStack PixelShift FilmScan CameraInfo HotPixels DustCheck HealthLog StarFocus AFFineTune LensTest"
failed=0

run_one() {
  local tool=$1
  Xvfb :91 -screen 0 1280x900x24 -nolisten tcp >/dev/null 2>&1 &
  local xvfb=$!
  sleep 1
  DISPLAY=:91 "$app_dir/PentaxUtility" --tool "$tool" >"$shots/$tool.out" 2>&1 &
  local app=$!
  sleep "${WAIT:-12}"
  DISPLAY=:91 import -window root "$shots/$tool.png" || echo "Couldn't take a screen picture of $tool"
  if kill -0 "$app" 2>/dev/null; then
    echo "$tool: running"
    kill "$app"; wait "$app" 2>/dev/null || true
  else
    echo "$tool: PentaxUtility quit on its own"
    cat "$shots/$tool.out"
    failed=1
  fi
  kill "$xvfb"; wait "$xvfb" 2>/dev/null || true
  if [ -f "$logs/crash.txt" ]; then
    echo "---- crash.txt after $tool"
    cat "$logs/crash.txt"
    failed=1
    mv "$logs/crash.txt" "$shots/crash-$tool.txt"
  fi
  if [ "${PRINT_SHOTS:-0}" = 1 ] && [ -f "$shots/$tool.png" ]; then
    convert "$shots/$tool.png" -crop 1120x860+80+20 -resize 70% -quality 70 "$shots/$tool.jpg"
    echo "-----BEGIN SHOT $tool-----"
    base64 -w 0 "$shots/$tool.jpg"; echo
    echo "-----END SHOT $tool-----"
  fi
}

for tool in ${TOOLS:-$tools}; do run_one "$tool"; done
echo "---- startup.txt"
cat "$logs/startup.txt" 2>/dev/null || true
echo "---- engine log"
tail -n 40 "$logs"/*.log 2>/dev/null || true
exit $failed
