# Builds the installer's wizard images from the app logo, in the app's dark theme.
import sys
from pathlib import Path
from PIL import Image, ImageDraw

root = Path(__file__).resolve().parent
logo = Image.open(root.parent / "resources" / "barecut.png").convert("RGBA")
BG, PANEL, ACCENT = (17, 18, 19), (26, 27, 29), (122, 201, 67)

def side(scale):
    w, h = 164 * scale, 314 * scale
    im = Image.new("RGB", (w, h), BG)
    d = ImageDraw.Draw(im)
    for y in range(h):
        t = y / h
        d.line([(0, y), (w, y)], fill=tuple(int(BG[i] + (PANEL[i] - BG[i]) * t) for i in range(3)))
    d.rectangle([w - 3 * scale, 0, w, h], fill=ACCENT)
    size = 96 * scale
    l = logo.resize((size, size), Image.LANCZOS)
    im.paste(l, ((w - size) // 2 - scale, h // 3 - size // 2), l)
    return im

def small(scale):
    s = 55 * scale
    im = Image.new("RGB", (s, s), PANEL)
    size = 44 * scale
    l = logo.resize((size, size), Image.LANCZOS)
    im.paste(l, ((s - size) // 2, (s - size) // 2), l)
    return im

out = root / "images"
out.mkdir(exist_ok=True)
for scale in (1, 2):
    side(scale).save(out / f"side{scale}x.bmp")
    small(scale).save(out / f"small{scale}x.bmp")
