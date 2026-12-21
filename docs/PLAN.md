# BareCut: Video Editor — Plan

A native, lightweight desktop video editor focused on editing project showcases (screen recordings, demos, short promos). No bloat: no stock store, no cloud, no AI upsells. Just import, cut, arrange, title, export.

Status: **MVP working** (Phase 0 + core of Phase 1, see README.md). Built and tested 2026-12-03. Folder was empty at planning time (2026-12-03).
Decided: **open source (GPL-3.0-or-later)**, stack **C++20 + Qt 6 Widgets + MLT + FFmpeg**.

---

## 1. Goals and non-goals

**Goals**
- Real desktop app (Windows first, Linux/macOS possible later with the same code).
- Fast startup (< 2 s), low idle RAM (< 200 MB with an empty project), small install (< 150 MB).
- Layout familiar to Filmora users (library top-left, preview top-center, properties top-right, timeline bottom) but with its own identity.
- Monochrome dark/light theme, every color editable in Settings.
- Good for showcases: 16:9 and 9:16 exports, text callouts, zoom/pan on screen recordings, clean cuts.

**Non-goals (v1)**
- Online asset stores, accounts, telemetry.
- Advanced color grading, motion tracking, 3D, AI features.
- Multicam, nested timelines.

---

## 2. Tech stack

### Chosen: C++20 + Qt 6 Widgets + MLT 7 + FFmpeg

| Layer | Choice | Why |
|---|---|---|
| Language | C++20 | Same language as Qt/MLT/FFmpeg, no bridging cost |
| UI | Qt 6.12 LTS, **Widgets** (not QML) | Native, light, mature docking, QSS styling, long support window |
| Editing engine | MLT 7.x (current 7.40) | Battle-tested timeline engine (used by Shotcut, Kdenlive): tracks, transitions, filters, real-time preview, rendering |
| Codecs / IO | FFmpeg (via MLT `avformat` module) | Reads/writes practically every format; x264/x265 plus HW encoders (NVENC/QSV/AMF) |
| Build | CMake + MSYS2 (Windows) | MLT's Windows toolchain is MSYS2-based; CMake works everywhere |
| Undo/redo | `QUndoStack` | Built into Qt |
| Settings/theme storage | JSON files in `%APPDATA%/BareCut` | Human-readable, easy to share themes |

### Alternatives considered

| Option | Pros | Cons | Verdict |
|---|---|---|---|
| **Qt Widgets + MLT** | Proven pipeline, small binary, native feel, Shotcut/Kdenlive as GPL reference code | C++ is harder; MLT has a learning curve | ✅ Chosen |
| Qt QML + MLT | Smoother animations, easier custom UI | More RAM, GPU scene graph overhead, two languages | Not needed |
| Rust + egui + GStreamer Editing Services | Memory safety, cargo builds, easy theming | Less mature NLE ecosystem, ~1.5× longer to MVP | Viable, not chosen |
| Rust + Slint + GES | Same as above, more native-looking UI | Custom timeline painting harder | Not chosen |
| C# + Avalonia + FFmpeg.AutoGen | Productive language | Must write own timeline engine on top of FFmpeg, .NET runtime size | Too much engine work |
| Tauri / Electron | Fast UI dev with web tech | Web UI (not wanted), heavier RAM, awkward preview pipeline | ❌ Rejected |

**Licensing:** the app is GPL-3.0-or-later, so it can bundle GPL components (x264, x265, GPL FFmpeg build) and learn from Shotcut/Kdenlive source. Qt (LGPL) and MLT (LGPL) are compatible. Any code adapted from those projects must keep their copyright notices.

---

## 3. Architecture

```
┌─────────────────────────────────────────────────────────┐
│ UI (Qt Widgets)                                         │
│  MainWindow, panels, TimelineView (custom QPainter)     │
└───────────────▲───────────────────────┬─────────────────┘
                │ signals               │ commands
┌───────────────┴───────────────────────▼─────────────────┐
│ App layer: Controllers + Commands (QUndoCommand)        │
│  ProjectController, TimelineController, PlayerController│
└───────────────▲───────────────────────┬─────────────────┘
                │ model changed         │ mutate
┌───────────────┴───────────────────────▼─────────────────┐
│ Core model (pure C++, no Qt UI, no MLT)                 │
│  Project, MediaItem, Bin, Track, Clip, Effect, Marker   │
└───────────────▲───────────────────────┬─────────────────┘
                │                       │ build/patch
┌───────────────┴───────────────────────▼─────────────────┐
│ Engine adapter (only place that talks to MLT)           │
│  MltBridge: model → mlt_tractor/playlists/filters       │
│  Player (mlt_consumer → preview widget), Renderer       │
└───────────────────────────┬─────────────────────────────┘
                            │
                    MLT ─► FFmpeg ─► files / GPU encoders

Background services (QThreadPool):
  ThumbnailService, WaveformService, ProxyService, MediaProbe, AutosaveService
```

**Rules**
- The core model is the single source of truth. MLT is a renderer of that model, never edited directly from the UI. This keeps the project format independent and makes the engine swappable.
- Every user edit is a `QUndoCommand` (move, trim, split, delete, property change). Consecutive drags/slider moves merge into one undo step.
- Heavy work (thumbnails, waveforms, proxies, probing) never runs on the UI thread. Results are cached on disk in `cache/<media-hash>/`.
- Smart pointers only (`std::unique_ptr`, Qt parent ownership, MLT++ wrappers); no raw `new`/`delete` outside Qt parenting.

### Source layout (planned)

```
BareCut/
  CMakeLists.txt
  LICENSE         GPL-3.0-or-later
  src/
    app/          main.cpp, Application, MainWindow
    core/         Project, Track, Clip, Effect, Timecode, ProjectSerializer
    engine/       MltBridge, Player, Renderer, MediaProbe
    services/     Thumbnail, Waveform, Proxy, Autosave
    ui/
      panels/     MediaLibrary, PreviewMonitor, PropertiesPanel, ProjectInfo
      timeline/   TimelineView, TimeRuler, Playhead, TrackHeader, ClipItem, EditBar
      widgets/    TimecodeEdit, ColorTokenPicker, IconButton
      theme/      ThemeManager, tokens, default themes
    commands/     MoveClip, TrimClip, SplitClip, AddClip, SetProperty...
  resources/      icons (SVG, monochrome), default themes (.json), presets
  tests/          core model + serializer tests (Qt Test)
  docs/           this plan
```

---

## 4. UI layout

### Overall screen

```
┌──────────────────────────────────────────────────────────────────────────────┐
│ (5) Menu Bar: File Edit View Clip Timeline Export Help   │ (3) Project Info  │
├──┬──────────────────────────────┬──────────────────────────────┬─────────────┤
│(6│ (9) Library Bar              │                              │ (17)        │
│Re│  [Import ▾] [Search…] [Filter]│      (2) Preview Monitor     │ Properties  │
│so├──────────────┬───────────────┤                              │ Panel       │
│ur│(7) Media     │(8) Media Bin  │                              │             │
│ce│  Browser     │  grid/list of │                              │ Transform   │
│  │  (folders on │  imported     ├──────────────────────────────┤ Opacity     │
│ra│   disk)      │  media        │(18) ◀◀ ▶ ▶▶ ■  00:00:12;04   │ Speed       │
│il│              │               │(19) 16:9 ▾  (20) Fit ▾ ⛶ 📷 │ Audio …     │
├──┴──────────────┴───────────────┴──────────────────────────────┴─────────────┤
│ (15) Edit Bar: ↶ ↷ │ ✂ Split  ⌫ Delete  ⇥ Ripple │ 🧲 Snap │ + Marker  │ (16) −━━●━━+ │
├──────────────┬───────────────────────────────────────────────────────────────┤
│              │ (10) Time Ruler 00:00   00:05   00:10   00:15  ▼(11) Playhead │
│ Track headers├───────────────────────────────────────────────│───────────────┤
│ V2 👁 🔒      │        [ Title clip ]                         │               │
│ V1 👁 🔒      │ [ screen-rec.mp4 (14) ][ demo-2.mp4 ]          │   (12) Video  │
│ A1 🔊 🔒      │ [ ~~~~ waveform ~~~~~~ ][ ~~~~~~~~ ]           │   (13) Audio  │
│ A2 🔊 🔒      │                 [ ~~ music.mp3 ~~~~~~~~~~~~~~~~│~~~~~~ ]       │
└──────────────┴───────────────────────────────────────────────────────────────┘
(1) Media Library = the whole top-left block (6 + 9 + 7 + 8)
```

### What makes it distinct from Filmora
- **Resource Categories are a vertical icon rail** on the far left (like an IDE activity bar), not a top tab row.
- **Media Browser and Media Bin sit side by side** (disk folders on the left, imported media on the right), so you drag straight from disk into the project.
- **Project Info lives in the menu bar row** as a compact badge (name · resolution · fps · duration), and expands into the Properties Panel when nothing is selected.
- **Edit Bar is a single slim strip** that also holds Timeline Zoom on its right end.
- Monochrome everything, flat, thin 1 px separators, no gradients, accent = white (dark) / black (light).
- All panels are `QDockWidget`s: can be resized, hidden, or detached; "Reset layout" in View menu.

### The 20 areas

| # | Area | Placement | Contents / behavior |
|---|---|---|---|
| 1 | Media Library | Top-left dock | Container for 6, 7, 8, 9. Collapsible. |
| 2 | Preview Monitor | Top-center | MLT video output (OpenGL widget). Shows timeline output; double-click a bin item to preview source with its own in/out marks. Safe-area overlay toggle. |
| 3 | Project Info | Menu bar right + Properties when empty | Name, resolution, fps, sample rate, duration, aspect ratio, file path, last saved. Click to open Project Settings dialog. |
| 4 | Timeline | Bottom, full width | Hosts 10–16. Custom `QWidget` painted with `QPainter` for speed (no per-clip widgets). |
| 5 | Menu Bar | Top | File, Edit, View, Clip, Timeline, Export, Help. Every action has a shortcut and appears in a command palette (Ctrl+Shift+P, later phase). |
| 6 | Resource Categories | Vertical rail, far left | Media, Audio, Text, Transitions, Effects. Switching changes what the Bin (8) shows. Kept small on purpose. |
| 7 | Media Browser | Inside Library, left column | Folder tree of the disk (`QFileSystemModel`) filtered to media types, favorites/pinned folders. |
| 8 | Media Bin | Inside Library, right column | Imported media as thumbnails or list, user folders ("bins"), used/unused badge, duration overlay. Drag to timeline. Missing-file badge with "Relink". |
| 9 | Library Bar | Top of Library | Import (files/folder), search, filter by type (video/audio/image), sort, grid/list toggle. |
| 10 | Time Ruler | Top of timeline | Adaptive ticks (frames → seconds → minutes by zoom), timecode labels, markers, click/drag to scrub, in/out range shading. |
| 11 | Playhead | Across ruler and tracks | Thin line + handle. Follows playback, auto-scrolls timeline. Snap target. |
| 12 | Video Tracks | Timeline upper section | V1..Vn, higher tracks composite over lower. Header: name, hide, lock. |
| 13 | Audio Tracks | Timeline lower section | A1..An. Header: name, mute, solo, lock, volume. Waveforms drawn on clips. |
| 14 | Clips | On tracks | Filmstrip thumbnails (video) / waveform (audio), name, trim handles on edges, fade handles on top corners, selected outline, linked A/V (separate with Detach audio). |
| 15 | Edit Bar | Above timeline | Undo, redo, split, delete, ripple delete, snap toggle, add marker, detach audio, speed, crop/zoom-pan shortcut. |
| 16 | Timeline Zoom | Right end of Edit Bar | Slider + −/+ buttons, Ctrl+wheel, "zoom to fit" (Shift+Z). |
| 17 | Properties Panel | Top-right dock | Context-aware tabs: Video (transform, crop, opacity, speed), Audio (volume, fades), Text (font, size, color, position), Effect params. Empty selection → Project Info. |
| 18 | Playback Controls | Under preview | Go to start, prev frame, play/pause, next frame, go to end, loop, current/total timecode (editable), J/K/L shuttle. |
| 19 | Aspect Ratio | Under preview, right | 16:9, 9:16, 1:1, 4:5, 21:9, custom. Changes project resolution; option to auto-fit or fill existing clips. |
| 20 | View Controls | Under preview, right | Preview zoom (Fit, 50, 100, 200%), preview quality (Full / ½ / ¼), fullscreen, snapshot (save current frame as PNG to bin), safe-area/grid overlay. |

### Default shortcuts (customizable later)
Space play/pause · J/K/L shuttle · ←/→ frame · I/O in/out · S split at playhead · Del delete · Shift+Del ripple delete · Ctrl+Z/Ctrl+Shift+Z undo/redo · M marker · N snap · Ctrl+wheel zoom · Ctrl+S save · Ctrl+E export.

---

## 5. Media and rendering pipeline

**Import**
1. `MediaProbe` reads metadata (duration, fps, resolution, codecs, audio channels) via MLT/FFmpeg.
2. Item appears in the bin immediately; thumbnails and waveform are generated in the background and cached by file hash.
3. Optional **proxy** generation for heavy files (4K, H.265, high-bitrate screen captures): low-res intra-frame copy used for preview, original used for export. Toggle "Use proxies" in View menu.

**Preview**
- `MltBridge` builds an MLT `tractor` from the model: one `playlist` per track, `qtblend`/`composite` transitions between video tracks, `mix` for audio.
- Edits patch only the affected playlist (not a full rebuild) to keep scrubbing responsive.
- Preview consumer renders into an OpenGL widget; preview quality setting scales resolution down for smooth playback.
- Audio via MLT's SDL2 / RtAudio consumer, synced to video.

**Export**
- Same tractor, sent to an `avformat` consumer in a background thread with progress bar and cancel.
- Presets (JSON): YouTube 1080p, YouTube 4K, Shorts/Reels/TikTok 9:16, Twitter/X, GIF (short loops), Audio only. Custom: container, codec, bitrate/CRF, resolution, fps.
- Encoders: x264/x265 by default (GPL is fine), NVENC / QSV / AMF auto-detected for faster exports.
- Export range: whole timeline or in/out range.

---

## 6. Project file format

File extension `.bcut`, plain JSON (diff-friendly, easy to debug, easy to migrate). MLT XML is generated at runtime, never saved as the source of truth.

```json
{
  "format": "barecut-project",
  "schemaVersion": 1,
  "app": "BareCut 0.1.0",
  "settings": {
    "name": "Portfolio showcase",
    "width": 1920, "height": 1080,
    "fps": { "num": 30, "den": 1 },
    "sampleRate": 48000, "channels": 2
  },
  "media": [
    { "id": "m1", "path": "media/screen-rec.mp4", "absPath": "C:/…/screen-rec.mp4",
      "hash": "xxh64:…", "type": "video", "durationFrames": 5400, "bin": "b1" }
  ],
  "bins": [ { "id": "b1", "name": "Recordings", "parent": null } ],
  "tracks": [
    { "id": "v1", "kind": "video", "name": "V1", "hidden": false, "locked": false,
      "clips": [
        { "id": "c1", "media": "m1", "start": 0, "in": 120, "out": 900,
          "speed": 1.0, "linkedTo": "c2",
          "props": { "opacity": 1.0, "transform": { "x": 0, "y": 0, "scale": 1.0 } },
          "effects": [ { "type": "fade_in", "params": { "frames": 15 } } ] }
      ] },
    { "id": "a1", "kind": "audio", "name": "A1", "muted": false, "volume": 1.0, "clips": [] }
  ],
  "markers": [ { "frame": 300, "label": "Feature 2", "color": "#FFFFFF" } ]
}
```

- All times stored as **integer frames** at project fps (no float drift).
- Paths stored both relative to the project file and absolute; on open, try relative, then absolute, then hash-based relink dialog.
- `schemaVersion` + migration functions for future changes.
- **Autosave** every 2 min to `<project>.bcut.autosave`; crash recovery prompt on next start. Keep last 5 backups.

---

## 7. Theming system

**Design tokens**, not hardcoded colors. The whole UI (QSS + custom-painted timeline) reads from one token map.

| Token | Dark default | Light default |
|---|---|---|
| `bg.app` | `#0E0E0E` | `#F4F4F4` |
| `bg.panel` | `#171717` | `#FFFFFF` |
| `bg.elevated` | `#212121` | `#EAEAEA` |
| `bg.input` | `#1C1C1C` | `#FFFFFF` |
| `border` | `#2C2C2C` | `#D6D6D6` |
| `text.primary` | `#EDEDED` | `#151515` |
| `text.secondary` | `#9A9A9A` | `#5E5E5E` |
| `accent` | `#FFFFFF` | `#111111` |
| `hover` | `#2A2A2A` | `#E2E2E2` |
| `selection` | `#3A3A3A` | `#CFCFCF` |
| `timeline.bg` | `#121212` | `#F0F0F0` |
| `timeline.ruler` | `#1A1A1A` | `#E6E6E6` |
| `clip.video` | `#3B3B3B` | `#BDBDBD` |
| `clip.audio` | `#2E2E2E` | `#C9C9C9` |
| `clip.text` | `#4A4A4A` | `#ADADAD` |
| `clip.selectedOutline` | `#FFFFFF` | `#000000` |
| `waveform` | `#BFBFBF` | `#3A3A3A` |
| `playhead` | `#FFFFFF` | `#000000` |
| `marker` | `#D0D0D0` | `#2A2A2A` |
| `danger` | `#B3B3B3` | `#4D4D4D` |

(Fully monochrome by default; users can introduce color through settings.)

**How it works**
- `ThemeManager` loads a theme JSON → generates the QSS stylesheet from a template → applies `qApp->setStyleSheet()` and emits `themeChanged` so the timeline/preview overlays repaint.
- Icons are monochrome SVGs recolored at runtime with `text.primary`, so they follow any theme.
- **Settings → Appearance**: Dark / Light / Custom; list of every token with a color picker and live preview; "Reset token", "Reset all"; Import/Export theme `.json`; UI scale (90–150%) and font size.
- Themes saved in `%APPDATA%/BareCut/themes/`.

---

## 8. Roadmap

Rough effort assumes one developer part-time; adjust as needed.

Legend: ✅ done · 🟡 partly done · ⬜ not started. Last updated 2026-12-21 (Phase 4 features done, Windows build and release left).

### Phase 0 — Foundation (1–2 weeks) — mostly done
- 🟡 Repo with GPL-3.0 LICENSE, CMake, MSYS2 toolchain, Qt + MLT + FFmpeg linking on Windows. *CMake + MSYS2 setup/build/run scripts work. LICENSE has the full GPL-3.0 text.*
- ✅ Main window with docks (Media left, preview center, Timeline bottom), ThemeManager with dark/light.
- ✅ Play through MLT in the preview (timeline playback with audio).
- ✅ CI build (GitHub Actions, Windows via MSYS2): builds and uploads the portable zip. *Not run yet.*
- **Done when:** app launches, plays a video, themes switch, layout persists between runs. ✅ *All four verified.*

### Phase 1 — MVP editor (4–6 weeks) — done
- ✅ Import files (button, Ctrl+I, drag from Explorer), Media Bin with thumbnails and durations (loaded in background), Library Bar search/filter.
- ✅ Preview monitor playing the timeline; playback controls (18): start, prev/next frame, play/pause, end, timecode.
- ✅ Timeline with ruler, playhead, scrubbing; drag clips in from the bin (or double-click to append), move, trim edges, split at playhead, delete.
- ✅ Undo/redo, save/open `.bcut`, export MP4 (H.264/AAC) with quality/speed options, progress and cancel. Also a headless `--export` command.
- **Done when:** you can cut a screen recording into a showcase and export it. ✅

### Phase 2 — Comfortable editing (4 weeks) — done
- ✅ Multiple tracks (add/remove from the track header menu or Timeline menu), snapping (playhead, markers, clip edges), ripple delete (Shift+Del), linked A/V (video with sound drops as a linked video + audio pair; Detach audio separates them), markers (M toggles, Alt+←/→ jumps, double-click to rename, right-click to delete).
- ✅ Timeline zoom (16), audio waveforms, filmstrip thumbnails. Vertical scrolling when there are many tracks.
- ✅ Properties Panel: position, scale, opacity, crop, speed (10–1000 %), volume, fade in/out; merged undo steps while dragging a value. Crop uses FFmpeg's crop filter and works at any speed.
- ✅ Bin folders (create, rename, delete, move media), remove unused media.
- ✅ Project Info (3) in the Properties panel when nothing is selected; Project Settings dialog (name, resolution presets/custom, frame rate with timing conversion).

### Phase 3 — Showcase tools (3–4 weeks) — done
- ✅ Resource Categories rail (6): "Titles & effects" dock (tab next to Media). Drag onto the timeline or double-click.
  - Titles: title card, lower third, callout, caption, plain text. Properties edits text, font, size, bold, outline, text/box/background colors and position. Rendered by MLT `qtext` on a color producer.
  - Transitions: cross-dissolve, fade to black, slide, set on the clip that follows another (also from the clip menu or Properties, with duration). Dissolve and slide overlap the two clips using the next source frames, so the timeline length never changes; linked audio crossfades too.
  - Effects: zoom/pan (start and end zoom, focus point), blur, color adjust (brightness, contrast, saturation), black & white. Shown as "fx" on the clip.
- ✅ Aspect Ratio (19): Project → Format / Project settings switch resolution; Fit / Fill buttons in Properties and Project → Fit/Fill all clips.
- ✅ View Controls (20): preview zoom (fit, 25–200 %, drag to pan), quality (draft/normal/full), full-resolution PNG snapshot, safe-area guides, fullscreen (F11, Esc).
- ✅ Export presets: project settings, YouTube 1080p/4K, Shorts/Reels/TikTok 9:16, square, animated GIF (640 px, 15 fps). A preset of another shape offers to switch the project to it first.

### Design refresh and editing fixes — done
- ✅ Default theme from the logo: charcoal panels as rounded cards, lime green accent only on key actions (Import, Export, Play, selection, playhead). Icons for toolbar, transport, track toggles and library categories; text kept where an icon would need explaining.
- ✅ Library panel with Media / Titles / Transitions / Effects categories; the folder browser was removed, media comes in only through Import (or a drop from Explorer onto the bin).
- ✅ Multi-select (Ctrl/Shift-click, box select, Ctrl+A); Properties shows only what all selected clips share, "—" for mixed values.
- ✅ Delete key deletes the selection; right-click an empty space removes it on that track only.
- ✅ Drag and resize the selected clip directly in the preview (corner handles).

### Keyframes, window and installer — done
- ✅ Keyframes for position, scale and rotation, opt-in per clip (Animate); squares on the timeline clip to select, drag and delete; live preview while dragging.
- ✅ Rotation (Properties and a rotate knob in the preview).
- ✅ Fullscreen playback bar: play/pause, seek bar, timecode, exit; auto-hides.
- ✅ Frameless window with the app's own title bar and window buttons.
- ✅ Windows installer (Inno Setup, dark theme, per-user, `.bcut` association).

### Phase 4 — Polish and release (3 weeks) — in progress
- ✅ Theme editor (View → Edit colors…: every token, live, reset, import/export JSON); interface size (View → Interface size, 80–175 %, on restart).
- ✅ Autosave every minute + crash recovery on next start; relink missing media (locate one, the rest in that folder are found); 540p proxies for videos above 1080p (preview only, export uses the source).
- ✅ Keyboard shortcut editor (View → Keyboard shortcuts…); hardware H.264 encoding (NVENC, Quick Sync, AMF), only the ones that work on the PC are offered.
- 🟡 Windows installer ✅; portable zip ✅ (`package.ps1 -Zip`). Windows build of Phase 4 ⬜, version 1.0 published on GitHub ⬜.

### Feedback fixes (2026-12-21) — done
- ✅ Start screen before the editor: recent projects (with date, missing ones greyed), Open, New project with name, resolution and frame rate. File → Open recent; File → New project asks the same settings.
- ✅ Speed changes no longer speed up the whole preview: sped-up audio is resampled back to 48 kHz (timewarp changes its sample rate, which threw off the preview's audio clock).
- ✅ Linked video and audio can no longer drift apart: Alt-drag no longer moves one side, and ripple delete / remove empty space shift linked partners on other tracks too (refused if that would overlap a clip).
- ✅ Preview quality Normal follows the preview's size on screen (fullscreen and high-DPI included), bicubic scaling.

### Later (post 1.0)
- Keyframes for opacity/volume, easing curves.
- LUT support, audio ducking, noise reduction.
- Command palette, customizable layouts, Linux/macOS builds.

---

## 9. Risks and mitigations

| Risk | Mitigation |
|---|---|
| MLT/FFmpeg build on Windows is fiddly | Use MSYS2 packages (`mingw-w64-ucrt-x86_64-mlt`) first; script the setup in Phase 0 |
| Memory bugs / crashes in C++ | Smart pointers, AddressSanitizer in debug CI builds, autosave as safety net |
| Laggy timeline with many clips | Single custom-painted widget, viewport culling, cached thumbnails |
| Choppy preview on heavy media | Proxies + preview quality setting |
| Scope creep ("just one more effect") | Non-goals list above; each new feature must serve showcase editing |

---

## 10. Open questions

1. **Platforms:** Windows only for v1 (assumed), or Linux/macOS from the start?
2. **Minimum hardware:** should it run well on integrated GPUs / older laptops? Affects default preview quality and proxy defaults.
3. **Screen recording inside the app:** out of scope for now (OBS covers it). Confirm.

---

Sources checked for current versions: [MLT releases](https://mltframework.org/blog/v7.40.0_released/), [Qt 6.12 LTS](https://www.phoronix.com/news/Qt-6.12-LTS-Released).
