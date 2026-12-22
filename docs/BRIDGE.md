# How the window talks to the engine

PentaxUtility for Linux is two parts, the same two as on Windows:

- **libPentaxCore.so**, the engine, in Swift. It is the Mac app's own code
  (`upstream/`) plus the Windows port's portable parts, copied by
  `scripts/sync-windows.sh`: RAW and picture reading on LibRaw and stb
  (`ImagingBridge`, `ToolKit/PhotoPixels.swift`) and the camera session and
  the twelve tools' models (`AppCore`). Only the camera connection is new:
  PTP over libusb (`USBBridge`, `CameraKitLinux`), in place of Windows
  Portable Devices.
- **PentaxUtility**, the window, in C# with Avalonia (`app/PentaxUtility`):
  the Windows app's screens on a Linux toolkit. It draws each tool's screen
  and holds no camera or measuring logic.

The commands, events and threads below are the Windows app's, unchanged; the
window code and the engine on each platform speak the same JSON.

They talk through five C functions, with JSON both ways.

| Function | What it does |
|---|---|
| `pu_set_callback(cb)` | Gives the engine a function to call with each event, as UTF-8 JSON. Called on an engine thread; the window passes it to the UI thread. |
| `pu_set_app_version(text)` | The window's version, for logs and the camera check report. |
| `pu_command(json)` | Sends one command. Returns at once; any answer comes as an event. |
| `pu_shutdown()` | Stops live view, the interval timer and the camera connection, and waits for them. Called when the main window closes. |
| `pu_version()` | The engine version, a UTF-8 string the engine owns. |

## Commands

```json
{ "part": "lensTest", "action": "toggleAperture", "args": { "value": 56 } }
```

`part` names a model on the engine: `session` (the camera, settings, tether,
interval timer), `bodies` (named camera bodies), `viewer`, and one per tool:
`liveView`, `hotPixels`, `dustCheck`, `photoInfo` (Camera Info's dropped
photos), `healthLog`, `starFocus`, `filmScan`, `fineTune`, `lensTest`,
`focusStack`, `pixelShift`. Each model's `handle(_:_:)` lists its actions;
they match the Mac model's methods by name (`start`, `stop`, `measure`, …).
File paths go as `path` or `paths`, full Linux paths.

## Events

```json
{ "event": "state", "part": "lensTest", "value": { "phase": "idle", ... } }
```

- `state`: a part's whole state, sent whenever it changes. The window keeps
  the newest per part and redraws the screens that use it. Each model's
  `State` struct (in its `// MARK: Bridge` section) is the list of fields.
- `log`: a line for the log panel.
- `liveViewFrame`: `{ "jpeg": base64, "framesPerSecond": n }`, one live view
  frame. Sent only while live view runs.
- `filmScanLive`: a base64 JPEG of Film Scanning's live positive.

Pictures that a screen shows (a dark frame map, a merged Pixel Shift preview,
the viewer's RAW preview) are written by the engine as JPEG files under
`~/.cache/PentaxUtility`, and the state carries their path.

## Threads

The engine runs its models on one actor, `CoreActor`, so commands are handled
one at a time and in order, as the Mac app's main actor did. Slow work (RAW
reading, merging, measuring) runs off that actor, as on the Mac.

## Linux additions

- `session` state has `filesHolding` when GNOME Files (or another program)
  holds the camera: `{ "mount": "gphoto2://usb:001,005/" or null,
  "programs": [...], "message": "..." }`. The window shows a bar over every
  tool; its button sends `session` `releaseFromFiles` with
  `{ "always": true/false }`, which unmounts the camera with `gio mount -u`
  and connects. By default the engine does that by itself: the setting
  `askBeforeTakingFromFiles` (off unless chosen in the Camera menu) brings
  the bar back. gvfs holds PTP cameras (K-1, KP) through `gvfsd-gphoto2`
  and MTP ones (K-3 Mark III) through `gvfsd-mtp`; where a backend holds the
  camera with no mount `gio` lists, the engine stops that one backend.
- The engine loads from the app folder: the window registers a resolver that
  loads `libPentaxCore.so` beside `PentaxUtility`, and the engine and
  `pentaxcli` find the Swift runtime there by their `$ORIGIN` run path.
