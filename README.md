# BareCut

A small video editor for showing off your projects. Import your clips, cut them, add titles, export. No account, no cloud, no upsells.

https://github.com/josevictorbdbr/BareCut/releases/tag/v0

Built with C++, Qt 6 and MLT. GPL-3.0 licensed.

## Features

- Drag in videos, images and audio, then arrange them on a multi-track timeline
- Split, trim, ripple delete and snap clips into place
- Move, resize and rotate clips right in the preview
- Animate a clip with keyframes for position, scale and rotation
- Titles, transitions and simple effects (blur, color, zoom/pan)
- Export to MP4 or GIF, with presets for YouTube, Shorts/Reels and square posts
- Dark and light themes, with every color editable

## Shortcuts

| Key | Action |
| --- | --- |
| Space | Play / pause |
| S | Split |
| Del | Delete |
| Ctrl+Z | Undo |
| Ctrl+S | Save |
| Ctrl+E | Export |
| F11 | Fullscreen preview |

## Building on Windows

You'll need [MSYS2](https://www.msys2.org). The first script installs everything else.

```powershell
.\scripts\setup-msys2.ps1      # one-time setup
.\scripts\build.ps1            # build
.\scripts\run.ps1              # run
.\scripts\build-installer.ps1  # make an installer (needs Inno Setup 6)
```

## What's next

Autosave, proxies for heavy footage, relinking missing media and hardware encoding.
