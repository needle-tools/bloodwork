"""Draws the parts of the icon that shows how the disk is while the app runs: an empty slide, and each of the seven
cells empty, filled and red.

    uv run --with numpy --with pillow tools/make-dock-icon.py bloodwork/native/dock.png

The slide is at the top left. Below it are three rows of seven squares, the cell in the middle first and then the
others clockwise from the top. Where they go is in growth.inc and tray.c, too.
"""
import sys
import numpy as np
from PIL import Image

SIDE, BOX, K = 512, 168, 4  # K: how much bigger it's drawn
FAR, AROUND, MIDDLE = 122, 49, 53
y, x = (np.mgrid[0:SIDE * K, 0:SIDE * K].astype(np.float32) + 0.5) / K


def smooth(a, b, v):
    t = np.clip((v - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def mix(a, b, t):
    return a * (1 - t[..., None]) + np.array(b, np.float32) * t[..., None]


def small(rgb, alpha):
    big = Image.fromarray((np.dstack([np.clip(rgb, 0, 1), np.clip(alpha, 0, 1)]) * 255 + 0.5).astype(np.uint8), "RGBA")
    return big.resize((big.width // K, big.height // K), Image.LANCZOS)


# The slide has the same shape as the app's icon.
e = 5.0
shape = (np.abs((x - 256) / 206) ** e + np.abs((y - 256) / 206) ** e) ** (1 / e)
mask = 1 - smooth(1 - 0.6 / 206, 1 + 0.6 / 206, shape)
far = np.hypot(x - 256, y - 256) / 206
slide = np.array([0.070, 0.105, 0.150]) + np.array([0.070, 0.105, 0.135]) * np.exp(-((far / 0.8) ** 2))[..., None]
rng = np.random.default_rng(11)
for _ in range(15):
    a, d, q = rng.uniform(0, 6.3), rng.uniform(178, 226), rng.uniform(7, 20)
    r = np.hypot(x - 256 - np.cos(a) * d, y - 256 - np.sin(a) * d)
    slide = slide + np.array([0.20, 0.34, 0.42]) * ((1 - smooth(q - 3, q + 3, r)) * rng.uniform(0.10, 0.28))[..., None]
rim = smooth(0.975, 0.995, shape) * mask * np.clip(1.1 - y / 380, 0.15, 1)
slide = slide + np.array([0.70, 0.86, 0.95]) * rim[..., None] * 0.24
drop = np.exp(-np.clip((np.hypot(np.maximum(np.abs(x - 256) - 130, 0), np.maximum(np.abs(y - 261) - 130, 0)) - 76), 0, None) / 6) * 0.34
alpha = mask + (1 - mask) * drop
sheet = Image.new("RGBA", (BOX * 7, SIDE + BOX * 3))
sheet.paste(small(slide * (mask / np.maximum(alpha, 1e-6))[..., None], alpha), (0, 0))

v, u = (np.mgrid[0:BOX * K, 0:BOX * K].astype(np.float32) + 0.5) / K - BOX / 2
for i in range(7):
    size = MIDDLE if i == 0 else AROUND + (0, 1.5, -1.5, 1, -1, 1.5)[i - 1]
    around = np.arctan2(v, u)
    # Nothing alive is perfectly round.
    r = np.hypot(u, v) / (1 + 0.036 * np.sin(2 * around + 1.7 * i) + 0.022 * np.sin(3 * around + 2.6 * i))
    inside = 1 - smooth(size - 0.5, size + 0.5, r)
    wall = inside * smooth(size - 7.8, size - 6.6, r)
    lamp = np.clip(0.5 - (u * 0.45 + v * 0.8) / size * 0.5, 0, 1)
    gleam = np.exp(-(((r - size * 0.72) / 4.5) ** 2)) * np.exp(-(((around + 2.2) / 0.50) ** 2))
    # A shadow on the slide keeps the cells apart.
    shade = 0.45 * np.exp(-np.clip(np.hypot(u, v - 3) - size, 0, None) / 5)
    for row, (low, high, line, glow) in enumerate((
        ((0.10, 0.155, 0.20), (0.17, 0.25, 0.31), (0.70, 0.90, 0.98), None),
        ((0.60, 0.74, 0.81), (0.90, 0.97, 1.00), (1.00, 1.00, 1.00), None),
        ((0.90, 0.10, 0.10), (1.00, 0.33, 0.26), (1.00, 0.68, 0.60), (1.00, 0.16, 0.12)),
    )):
        body = mix(np.broadcast_to(np.array(low, np.float32), u.shape + (3,)), high, lamp)
        # The hollow in the middle.
        body = mix(body, low, 0.55 * np.exp(-((r / (size * 0.42)) ** 2)))
        body = mix(body, line, wall * (0.80 + 0.20 * lamp))
        body = mix(body, (1, 1, 1), gleam * inside * (0.30, 0.65, 0.50)[row])
        out = shade
        ground = np.zeros_like(body)
        if glow:
            out = np.maximum(shade, 0.62 * np.exp(-np.clip(r - size, 0, None) / 8))
            ground = ground + np.array(glow) * (0.62 * np.exp(-np.clip(r - size, 0, None) / 8) / np.maximum(out, 1e-6))[..., None]
        out = out * (1 - smooth(BOX / 2 - 22, BOX / 2 - 2, np.hypot(u, v)))
        cover = inside + (1 - inside) * out
        rgb = (body * inside[..., None] + ground * ((1 - inside) * out)[..., None]) / np.maximum(cover, 1e-6)[..., None]
        sheet.paste(small(rgb, cover), (i * BOX, SIDE + row * BOX))
sheet.save(sys.argv[1], optimize=True)
