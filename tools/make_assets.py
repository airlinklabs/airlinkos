#!/usr/bin/env python3
"""Airlink OS - generate branding assets (wallpaper, icons, logo) from the Airlink Labs SVG marks.
Run inside WSL where rsvg-convert and python3-pil are available."""
import math, os, subprocess, sys, tempfile
from PIL import Image, ImageDraw, ImageFilter

ROOT = os.environ.get("AIRLINK_ROOT", os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
REF = os.path.join(ROOT, "_ref")
OUT = os.path.join(ROOT, "rootfs", "usr", "share", "airlink")
ICONS = os.path.join(OUT, "icons")
TMP = tempfile.mkdtemp(prefix="airlink-assets-")

def rsvg(svg, out_png, w=None, h=None):
    cmd = ["rsvg-convert", svg, "-o", out_png]
    if w: cmd += ["-w", str(w)]
    if h: cmd += ["-h", str(h)]
    subprocess.check_call(cmd)

os.makedirs(ICONS, exist_ok=True)

# ---------------- logo (white plane mark + wordmark area, transparent) ----------------
logo_svg = os.path.join(REF, "logo-dark.svg")
icon_svg = os.path.join(REF, "icon.svg")
logo_png = os.path.join(OUT, "logo.png")
rsvg(logo_svg, logo_png, w=564)          # 564 x 308
rsvg(logo_svg, os.path.join(TMP, "logo_big.png"), w=900)
rsvg(icon_svg, os.path.join(ICONS, "logo-small.png"), w=128, h=128)

# ---------------- wallpaper 1920x1080 ----------------
W, H = 1920, 1080
SW, SH = 480, 270
base = Image.new("RGB", (SW, SH))
px = base.load()
glows = [(0.70, 0.26, 0.62, (98, 82, 255), 0.90), (0.16, 0.88, 0.50, (46, 118, 255), 0.42), (0.46, 0.55, 0.30, (140, 80, 220), 0.25)]
for y in range(SH):
    t = y / (SH - 1)
    r = int(8 + 6 * t); g = int(8 + 5 * t); b = int(16 + 10 * t)
    for x in range(SW):
        cr, cg, cb = r, g, b
        for gx, gy, rad, col, strength in glows:
            dx = (x / SW - gx) * (SW / SH) / rad
            dy = (y / SH - gy) / rad
            d = math.sqrt(dx * dx + dy * dy)
            if d < 1.0:
                a = (1 - d) ** 2 * strength
                cr += int(col[0] * a * 0.55); cg += int(col[1] * a * 0.55); cb += int(col[2] * a * 0.55)
        px[x, y] = (min(cr, 255), min(cg, 255), min(cb, 255))
wall = base.resize((W, H), Image.BICUBIC).convert("RGBA")

# fine dot grid
grid = Image.new("RGBA", (W, H), (0, 0, 0, 0))
gd = ImageDraw.Draw(grid)
for gy in range(60, H, 72):
    for gx in range(36, W, 72):
        gd.ellipse([gx, gy, gx + 2, gy + 2], fill=(255, 255, 255, 16))
wall = Image.alpha_composite(wall, grid)

# big soft watermark logo bottom right
big = Image.open(os.path.join(TMP, "logo_big.png")).convert("RGBA")
alpha = big.split()[3].point(lambda v: int(v * 0.075))
wm = Image.new("RGBA", big.size, (243, 241, 246, 0))
wm.putalpha(alpha)
big_done = Image.alpha_composite(Image.new("RGBA", big.size, (243, 241, 246, 0)), wm)
# tint: use white color with alpha from original logo shape
white = Image.new("RGBA", big.size, (243, 241, 246, 255))
white.putalpha(big.split()[3].point(lambda v: int(v * 0.09)))
wall.alpha_composite(white, (W - big.width - 40, H - big.height + 130))

# soft glow behind watermark area already in gradient; subtle vignette
vig = Image.new("L", (W, H), 0)
vd = ImageDraw.Draw(vig)
for i in range(5):
    vd.rectangle([0, 0, W, H], outline=None)
wall.convert("RGB").save(os.path.join(OUT, "wallpaper.png"), optimize=True)

# ---------------- icons (drawn at 4x and downsampled for smooth edges) ----------------
S = 256          # supersampled canvas
T = 64           # final size
WHITE = (243, 241, 246, 255)
MUTED = (198, 195, 216, 255)
ACCENT = (123, 108, 255, 255)
ACCENT2 = (154, 142, 255, 255)

def new_tile():
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    # tile with vertical gradient
    tile = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    tp = tile.load()
    for y in range(S):
        t = y / (S - 1)
        r = int(40 + (22 - 40) * t); g = int(40 + (22 - 40) * t); b = int(62 + (36 - 62) * t)
        for x in range(S):
            tp[x, y] = (r, g, b, 255)
    mask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, S - 1, S - 1], radius=64, fill=255)
    im.paste(tile, (0, 0), mask)
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([3, 3, S - 4, S - 4], radius=62, outline=(255, 255, 255, 42), width=4)
    return im, d

def finish(im, name):
    im.resize((T, T), Image.LANCZOS).save(os.path.join(ICONS, name), optimize=True)

# terminal
im, d = new_tile()
d.line([(64, 74), (118, 128), (64, 182)], fill=ACCENT2, width=22, joint="curve")
for p in [(64, 74), (118, 128), (64, 182)]:
    d.ellipse([p[0] - 11, p[1] - 11, p[0] + 11, p[1] + 11], fill=ACCENT2)
d.rounded_rectangle([140, 164, 200, 184], radius=10, fill=WHITE)
finish(im, "terminal.png")

# files (folder)
im, d = new_tile()
d.rounded_rectangle([46, 72, 128, 108], radius=16, fill=ACCENT2)
d.rounded_rectangle([46, 86, 210, 196], radius=20, fill=WHITE)
d.rounded_rectangle([46, 118, 210, 196], radius=20, fill=(214, 210, 235, 255))
d.rounded_rectangle([46, 118, 210, 134], radius=8, fill=(214, 210, 235, 255))
finish(im, "files.png")

# settings (sliders)
im, d = new_tile()
for y, kx in [(84, 168), (128, 100), (172, 156)]:
    d.rounded_rectangle([52, y - 8, 204, y + 8], radius=8, fill=(120, 118, 145, 255))
    d.rounded_rectangle([52, y - 6, kx, y + 6], radius=6, fill=ACCENT2)
    d.ellipse([kx - 20, y - 20, kx + 20, y + 20], fill=WHITE)
finish(im, "settings.png")

# network (wifi arcs + dot)
im, d = new_tile()
cx, cy = 128, 182
d.pieslice([cx - 28, cy - 28, cx + 28, cy + 28], 225, 315, fill=WHITE)
for rad, wdt in [(72, 18), (112, 18)]:
    d.arc([cx - rad, cy - rad, cx + rad, cy + rad], 225, 315, fill=ACCENT2 if rad == 72 else MUTED, width=wdt)
for rad in (72, 112):
    # round arc caps
    pass
d.ellipse([cx - 15, cy - 15, cx + 15, cy + 15], fill=WHITE)
finish(im, "network.png")

# audio (speaker + waves)
im, d = new_tile()
d.polygon([(52, 108), (88, 108), (128, 70), (128, 186), (88, 148), (52, 148)], fill=WHITE)
d.ellipse([40, 108, 64, 148], fill=WHITE)
d.arc([120, 84, 184, 172], -55, 55, fill=ACCENT2, width=15)
d.arc([136, 60, 224, 196], -52, 52, fill=MUTED, width=15)
finish(im, "audio.png")

# display (monitor)
im, d = new_tile()
d.rounded_rectangle([44, 62, 212, 164], radius=18, outline=WHITE, width=14)
d.rounded_rectangle([70, 90, 186, 140], radius=8, fill=ACCENT2)
d.rounded_rectangle([118, 164, 138, 186], radius=6, fill=WHITE)
d.rounded_rectangle([84, 182, 172, 196], radius=7, fill=WHITE)
finish(im, "display.png")

# gpu (chip)
im, d = new_tile()
d.rounded_rectangle([66, 66, 190, 190], radius=20, outline=WHITE, width=14)
d.rounded_rectangle([98, 98, 158, 158], radius=10, fill=ACCENT2)
for i in range(3):
    p = 86 + i * 36
    for (x0, y0, x1, y1) in [(p, 42, p + 14, 66), (p, 190, p + 14, 214), (42, p, 66, p + 14), (190, p, 214, p + 14)]:
        d.rounded_rectangle([x0, y0, x1, y1], radius=6, fill=MUTED)
finish(im, "gpu.png")

print("assets written to", OUT)
