# BareCut

![BareCut](docs/screenshot.png)

A lightweight desktop video editor for project showcases: import, cut, arrange, export. No stores, no cloud, no upsells.

Stack: C++20, Qt 6 Widgets, MLT 7 (FFmpeg). License: GPL-3.0-or-later. See [docs/PLAN.md](docs/PLAN.md).

## What works

- **Media:** import video, audio and images (Import button, Ctrl+I, or drag from Explorer onto the bin). Thumbnails, durations and waveforms load in the background. Bin with search, type filter and folders.
- **Preview:** playback with audio, frame stepping, timecode. Matches the export (same layout of transforms).
- **Timeline:** add/remove video and audio tracks, scrub, move (also across tracks), trim edges, split (S), delete (Del), multi-select (Ctrl/Shift-click, box select, Ctrl+A), remove empty space (right-click a gap), ripple delete (Shift+Del), snapping, markers. Video with sound becomes a linked video + audio pair (Alt-drag to move one side, Detach audio to unlink). Hide/mute per track. Zoom: slider, Ctrl+wheel, Fit.
- **Properties:** position, scale, rotation, opacity, crop, fit/fill, effects, transition, speed, volume, fade in/out for the selected clips (only shared settings when several are selected). Project info and Project settings (name, resolution, frame rate) when nothing is selected.
- **Titles & effects:** title card, lower third, callout, caption and plain text titles; cross-dissolve, fade to black and slide transitions; zoom/pan, blur, color adjust and black & white effects. Drag from the library categories onto the timeline, or double-click.
- **Preview:** drag the selected clip to move it, drag a corner to resize it, drag the knob above it to rotate (Shift snaps to 15°).
- **Keyframes:** tick Animate in a clip's Properties, then any move, resize or rotate at the playhead sets a keyframe; values in between are interpolated. Keyframes show as squares on the clip: click to jump, drag to retime, Del or right-click to delete. Properties has previous/next and add/remove keyframe buttons.
- **Preview controls:** zoom, quality, full-resolution snapshot, safe-area guides, fullscreen (F11) with its own play/pause, time bar and exit button that hide when the mouse is still.
- **Window:** BareCut draws its own title bar (menus, title, Export, minimize/maximize/close) in the app theme.
- **Project:** undo/redo for every edit, save/open `.bcut` (plain JSON).
- **Export:** MP4 (H.264/AAC) with quality and speed options, progress and cancel. Presets for YouTube, Shorts/Reels (9:16), square posts and animated GIF.
- **Theme:** dark (default, from the logo colors) and light; View → Edit colors… changes any color token live; themes import/export as JSON.

## Shortcuts

Space play/pause · ←/→ frame · Shift+←/→ 1 s · Home/End · S split · Del delete · Ctrl+A select all · Esc clear selection · Shift+Del ripple delete · M marker · Alt+←/→ previous/next marker · Ctrl+Z / Ctrl+Shift+Z · Ctrl+=/Ctrl+- zoom · Shift+Z fit · Ctrl+S save · Ctrl+E export · Ctrl+I import · Shift/Alt+wheel scroll tracks

## Build on Windows

1. Install the toolchain (MSYS2 + UCRT64 packages, about 2–3 GB):
   ```powershell
   powershell -ExecutionPolicy Bypass -File .\scripts\setup-msys2.ps1
   ```
2. Build:
   ```powershell
   powershell -ExecutionPolicy Bypass -File .\scripts\build.ps1
   ```
3. Run:
   ```powershell
   powershell -ExecutionPolicy Bypass -File .\scripts\run.ps1
   ```

Installer: `powershell -ExecutionPolicy Bypass -File .\scripts\build-installer.ps1` (needs Inno Setup 6: `winget install JRSoftware.InnoSetup`). It runs `scripts\package.ps1`, which gathers the exe with every DLL, Qt plugin and MLT module into `dist\BareCut` so it runs without MSYS2, then writes `dist\BareCut-<version>-setup.exe`. The installer is per-user (no admin), dark themed, and can add a desktop icon and open `.bcut` files with BareCut. `installer\make-images.py` regenerates its wizard images from the logo.

Headless render (no window): `build\barecut.exe --export out.mp4 project.bcut`.

`run.ps1` puts `C:\msys64\ucrt64\bin` on PATH so Qt, MLT and FFmpeg DLLs are found. If MLT modules are not found, set `MLT_REPOSITORY` to `C:\msys64\ucrt64\lib\mlt-7` (or `lib\mlt`) and `MLT_DATA` to `C:\msys64\ucrt64\share\mlt-7` (or `share\mlt`).

## Layout

```
src/core       Project model, JSON (.bcut) serialization, timecode
src/commands   Undo commands
src/engine     MLT bridge: timeline builder, player, exporter, media probe
src/ui         Main window, media bin, preview monitor, timeline, export dialog
src/ui/theme   Color tokens, generated stylesheet, color editor
scripts        Toolchain setup, build, run, package and installer helpers
installer      Inno Setup script and wizard images
resources      App icon (icon-source.png original, barecut.ico for the exe/installer, barecut.png for windows)
```

## Not yet (next phases in the plan)

Proxies, autosave and crash recovery, relinking missing media, hardware encoding, UI scale, keyframes for opacity and volume.
