"""Draws the app's icon: seven blood cells around each other, as in the menu bar, under a microscope.

    uv run --with numpy --with pillow tools/make-icon.py tools/Bloodwork.icns
"""
import os, subprocess, sys, tempfile
import numpy as np
from PIL import Image, ImageDraw

N = int(os.environ.get("ICON_SIZE", 2048))  # drawn at twice the size
S = N / 1024
y, x = np.mgrid[0:N, 0:N].astype(np.float32) / S
rng = np.random.default_rng(7)


def smooth(a, b, v):
    t = np.clip((v - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def blur(a, r):
    """Blurs each channel, also of values above 1."""
    top = max(float(a.max()), 1e-6)
    size = max(64, int(N / max(1, r * S / 6)))
    out = []
    for c in np.moveaxis(np.atleast_3d(a), 2, 0):
        i = Image.fromarray((c / top).astype(np.float32), "F").resize((size, size), Image.BOX)
        # Pillow blurs no floats, so three boxes make a bell.
        k = np.asarray(i)
        n = max(1, int(r * S * size / N))
        for _ in range(3):
            for axis in (0, 1):
                p = np.pad(k, [(n, n + 1) if q == axis else (0, 0) for q in (0, 1)], mode="edge").cumsum(axis)
                hi = np.take(p, np.arange(2 * n + 1, p.shape[axis]), axis)
                lo = np.take(p, np.arange(0, p.shape[axis] - 2 * n - 1), axis)
                k = np.pad((hi - lo) / (2 * n + 1), [(0, size - hi.shape[q]) for q in (0, 1)], mode="edge")
        out.append(np.asarray(Image.fromarray(k.astype(np.float32), "F").resize((N, N), Image.BICUBIC)) * top)
    return np.stack(out, 2) if a.ndim == 3 else out[0]


def cell(cx, cy, size, tilt, turn, heat, wobble):
    """One cell, `heat` from 0 to 1. Gives its colour and how much of it covers a pixel."""
    dx, dy = x - cx, y - cy
    c, s = np.cos(turn), np.sin(turn)
    u, v = (dx * c + dy * s) / size, (-dx * s + dy * c) / (size * tilt)
    a = np.arctan2(v, u)
    # Nothing alive is perfectly round.
    r = np.hypot(u, v) / (1 + wobble * (0.010 * np.sin(2 * a + 1.3 * wobble) + 0.007 * np.sin(3 * a + 2.1 * wobble)))
    cover = 1 - smooth(1 - 1.6 / size, 1 + 1.6 / size, r)
    q = np.clip(r, 0, 0.9995)
    # Lit from below, as on the map: a dark, see-through body, light in the middle, a thin bright membrane.
    wall = np.exp(-(((r - 0.955) / 0.030) ** 2))[..., None]
    inner = np.exp(-(((r - 0.86) / 0.13) ** 2))[..., None]
    core = np.exp(-((np.hypot(u + 0.06, v + 0.05) / 0.40) ** 2))[..., None]
    lamp = np.clip(0.62 - 0.38 * (dx * 0.5 + dy * 0.85) / size, 0.2, 1.1)[..., None]
    grain = 1 + 0.10 * np.sin(5 * a + 9 * q + 3 * wobble)[..., None] * smooth(0.2, 0.7, q)[..., None]
    body = np.array([0.155, 0.006, 0.020]) * grain
    body = body + np.array([0.62, 0.030, 0.045]) * inner * lamp * (0.75 + 0.5 * heat)
    body = body + np.array([1.0, 0.13, 0.07]) * core * (0.16 + 1.5 * heat)
    body = body + np.array([0.75, 0.03, 0.035]) * heat * 0.8
    # Membranes split light like a soap film, from rose over gold to blue.
    around = np.arctan2(dy, dx)
    film = 0.5 + 0.5 * np.cos(around[..., None] * 1.0 + np.array([2.3, 0.6, -1.0]) + 1.4 * q[..., None])
    tone = np.array([0.95, 0.42, 0.40]) * (1 - 0.55 * (1 - heat)) + np.array([0.75, 0.62, 0.80]) * film * 0.75 * (1 - 0.5 * heat)
    body = body + tone * wall * lamp * 1.15 + film * np.array([0.42, 0.24, 0.40]) * inner * lamp * 0.34 * (1 - 0.6 * heat)
    return body, cover


def lay(under, body, cover, shade=0.0):
    return under * (1 - cover[..., None]) + body * cover[..., None]


# The slide: dark, a little lighter where the lamp is.
mx, my = 512, 512
far = np.hypot(x - mx, y - my) / 412
scene = np.array([0.006, 0.012, 0.026]) + np.array([0.020, 0.030, 0.060]) * np.exp(-((far / 0.95) ** 2))[..., None]

# Others on the slide, out of focus: soft discs with a brighter edge.
for _ in range(26):
    a, d, q = rng.uniform(0, 6.3), rng.uniform(300, 470), rng.uniform(14, 46)
    r = np.hypot(x - mx - np.cos(a) * d, y - my - np.sin(a) * d)
    disc = (1 - smooth(q - 5, q + 5, r)) * (0.35 + 0.65 * smooth(q * 0.55, q, r))
    tint = np.array([0.50, 0.035, 0.06]) if rng.random() < 0.45 else np.array([0.08, 0.20, 0.40])
    scene = scene + tint * disc[..., None] * rng.uniform(0.10, 0.34)

SIZE = 116
cells = [(mx - 4, my + 2, SIZE, 0.985, 0.3, 1.0, 0.8)]
# Around it, as grown: near each other, never quite the same.
for i, (turn, d, size, heat) in enumerate([(-88, 218, 98, 0.16), (-29, 226, 106, 0.07), (31, 219, 99, 0.03), (90, 229, 109, 0.05), (152, 217, 97, 0.10), (211, 227, 107, 0.05)]):
    a = np.radians(turn)
    cells.append((mx + np.cos(a) * d, my + np.sin(a) * d, size, 0.975, a, heat, 1.0 + 0.3 * i))

# The one in the middle glows onto the slide and its neighbours.
near = np.hypot(x - mx, y - my)
scene = scene + np.array([0.95, 0.05, 0.05]) * np.exp(-((near / 235) ** 2))[..., None] * 0.26
shadow = np.zeros((N, N), np.float32)
layers = [cell(*c) for c in cells]
for _, cover in layers:
    shadow = np.maximum(shadow, cover)
soft = np.roll(blur(shadow, 16), (int(12 * S), int(5 * S)), (0, 1))
scene = scene * (1 - 0.55 * soft[..., None])
for k, (body, cover) in enumerate(layers):
    if k:
        cx, cy = cells[k][0], cells[k][1]
        toward = np.exp(-(((near - SIZE) / 95) ** 2)) * (near > SIZE * 0.9)
        body = body + np.array([1.0, 0.13, 0.08]) * toward[..., None] * 0.42
    scene = lay(scene, body, cover)

# Bright parts bleed into the lens, more for red than for blue.
bright = np.clip(scene - 0.42, 0, None)
scene = scene + blur(bright, 14) * 0.55 + blur(bright, 48) * np.array([0.85, 0.45, 0.5])
# A trace of colour at the edges, as every lens has.
out = scene.copy()
for c, k in ((0, 1.0028), (2, 0.9972)):
    i = Image.fromarray(scene[..., c].astype(np.float32), "F")
    o = N / 2 * (1 - 1 / k)
    out[..., c] = np.asarray(i.transform((N, N), Image.AFFINE, (1 / k, 0, o, 0, 1 / k, o), Image.BICUBIC))
scene = out * (1 - 0.42 * smooth(0.72, 1.35, far))[..., None]
scene = 1 - np.exp(-np.clip(scene, 0, None) * 1.55)
scene = np.clip(scene, 0, 1) ** (1 / 1.55)

# Apple's shape: 824 of 1024, with corners that ease into the sides, and a shadow.
e = 5.0
shape = (np.abs((x - 512) / 412) ** e + np.abs((y - 512) / 412) ** e) ** (1 / e)
mask = 1 - smooth(1 - 1.2 / 412, 1 + 1.2 / 412, shape)
edge = smooth(0.982, 0.997, shape) * mask * np.clip(1.15 - y / 700, 0.12, 1)
scene = scene + np.array([1.0, 0.62, 0.62]) * edge[..., None] * 0.20
drop = np.roll(blur(mask.astype(np.float32), 11), int(10 * S), 0) * 0.42
alpha = mask + (1 - mask) * drop
rgb = np.clip(scene, 0, 1) * (mask / np.maximum(alpha, 1e-6))[..., None]
big = Image.fromarray((np.dstack([rgb, alpha]) * 255 + 0.5).clip(0, 255).astype(np.uint8), "RGBA")

# At 16 and 32 pixels only the shape is left: seven dots, as in the menu bar.
plain = Image.new("RGBA", (1024, 1024))
draw = ImageDraw.Draw(plain)
draw.rounded_rectangle((64, 64, 960, 960), 210, fill=(17, 20, 32, 255))
for i in range(7):
    a = -np.pi / 2 + i * np.pi / 3
    cx, cy, q = (512, 512, 142) if i == 6 else (512 + np.cos(a) * 290, 512 + np.sin(a) * 290, 104)
    draw.ellipse((cx - q, cy - q, cx + q, cy + q), fill=(255, 72, 58, 255) if i == 6 else (176, 34, 44, 255))

to = sys.argv[1]
with tempfile.TemporaryDirectory() as d:
    d += "/i.iconset"
    os.mkdir(d)
    for p in (16, 32, 128, 256, 512):
        for k in (1, 2):
            i = (big if p * k > 32 else plain).resize((p * k, p * k), Image.LANCZOS)
            i.save(f"{d}/icon_{p}x{p}{'@2x' if k == 2 else ''}.png")
    subprocess.run(["iconutil", "-c", "icns", d, "-o", to], check=True)
if len(sys.argv) > 2:
    plain.save(sys.argv[2] + ".small.png")
    big.resize((1024, 1024), Image.LANCZOS).save(sys.argv[2])
