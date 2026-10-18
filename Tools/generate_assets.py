#!/usr/bin/env python3
"""Generates the original, procedural content shipped in Assets/.

Everything here is produced by this script from scratch (no third-party images, scans or
fonts), so the output carries no external license obligations. Run it from anywhere:

    python Tools/generate_assets.py

Requirements (developer-only, the engine itself does not need Python): Python 3.9+,
Pillow and NumPy. The script is deterministic: fixed seeds, no timestamps.

Texture fixtures with exactly known pixels (used by the asset tests):

  hollow_uvtest.{png,bmp,jpg}  64x64. Quadrants (x, y from the top-left corner):
      top-left     (0..31,  0..31)  red     255,   0,   0
      top-right    (32..63, 0..31)  green     0, 255,   0
      bottom-left  (0..31,  32..63) blue      0,   0, 255
      bottom-right (32..63, 32..63) yellow  255, 255,   0
    plus a white 8x8 marker at (4..11, 4..11). The PNG additionally holds a half-transparent
    patch (alpha 128, straight alpha) at (56..63, 56..63); BMP/JPEG have no alpha channel.
  hollow_gray8.png     16x16, 8-bit grayscale, value = 16 * x (columns 0..15).
  hollow_gray16.png    16x16, 16-bit grayscale, value = 4096 * x.
  hollow_palette.png   16x16, 8-bit palettized, four 8x8 quadrants (red, green, blue, white).
  hollow_npot.png      37x21 RGBA gradient (non-power-of-two sizes): R = (255 * x + 18) // 36,
                       G = (255 * y + 10) // 20 (integer division, i.e. rounded half up),
                       B = 64, A = 255.
"""

import os
import sys

import numpy as np
from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "Assets", "Textures")


def save_png(array, name):
    """Saves a uint8 (L/RGB/RGBA) or uint16 (16-bit gray) array; Pillow infers the PNG mode."""
    path = os.path.join(OUT, name)
    Image.fromarray(array).save(path, format="PNG", optimize=True)
    return path


def uvtest_rgb():
    pixels = np.zeros((64, 64, 3), dtype=np.uint8)
    pixels[0:32, 0:32] = (255, 0, 0)
    pixels[0:32, 32:64] = (0, 255, 0)
    pixels[32:64, 0:32] = (0, 0, 255)
    pixels[32:64, 32:64] = (255, 255, 0)
    pixels[4:12, 4:12] = (255, 255, 255)
    return pixels


def make_uvtest():
    rgb = uvtest_rgb()
    rgba = np.dstack([rgb, np.full((64, 64), 255, dtype=np.uint8)])
    rgba[56:64, 56:64, 3] = 128
    save_png(rgba, "hollow_uvtest.png")
    Image.fromarray(rgb).save(os.path.join(OUT, "hollow_uvtest.bmp"), format="BMP")
    # 4:4:4 chroma and high quality keep flat colors within a few levels of the originals.
    Image.fromarray(rgb).save(os.path.join(OUT, "hollow_uvtest.jpg"), format="JPEG",
                                     quality=95, subsampling=0, optimize=False)


def make_small_formats():
    gray8 = np.tile((np.arange(16, dtype=np.uint8) * 16)[None, :], (16, 1))
    save_png(gray8, "hollow_gray8.png")
    gray16 = np.tile((np.arange(16, dtype=np.uint16) * 4096)[None, :], (16, 1))
    save_png(gray16, "hollow_gray16.png")

    indices = np.zeros((16, 16), dtype=np.uint8)
    indices[0:8, 8:16] = 1
    indices[8:16, 0:8] = 2
    indices[8:16, 8:16] = 3
    palette = Image.new("P", (16, 16))
    palette.putdata(indices.flatten().tolist())
    palette.putpalette([255, 0, 0, 0, 255, 0, 0, 0, 255, 255, 255, 255] + [0] * (256 * 3 - 12))
    palette.save(os.path.join(OUT, "hollow_palette.png"), format="PNG", optimize=True)

    npot = np.zeros((21, 37, 4), dtype=np.uint8)
    for y in range(21):
        for x in range(37):
            npot[y, x] = ((255 * x + 18) // 36, (255 * y + 10) // 20, 64, 255)
    save_png(npot, "hollow_npot.png")


def value_noise_rows(rng, height, width, scale):
    """Horizontally stretched noise used for wood grain (periodic in x)."""
    coarse = rng.uniform(-1.0, 1.0, (height, max(2, width // scale)))
    xs = np.linspace(0, coarse.shape[1], width, endpoint=False)
    left = np.floor(xs).astype(int) % coarse.shape[1]
    right = (left + 1) % coarse.shape[1]
    t = (xs - np.floor(xs))[None, :]
    t = t * t * (3 - 2 * t)
    return coarse[:, left] * (1 - t) + coarse[:, right] * t


def make_ground(size=128, block=32):
    """Tileable paving: 4x4 stone slabs with bevels, grout and fine grain."""
    rng = np.random.RandomState(20260117)
    img = np.zeros((size, size, 3), dtype=np.float64)
    for by in range(size // block):
        for bx in range(size // block):
            shade = 0.50 + rng.uniform(-0.07, 0.07)
            img[by * block:(by + 1) * block, bx * block:(bx + 1) * block] = (
                shade * 0.96, shade * 1.00, shade * 0.90)
    img += rng.normal(0.0, 0.022, (size, size, 1))
    grain = value_noise_rows(rng, size, size, 8)[:, :, None] * 0.03
    img += grain
    coords = np.arange(size)
    for axis in (0, 1):
        inside = coords % block                 # distance from the slab's low edge
        low = np.clip(1.0 - inside / 2.0, 0.0, 1.0)            # grout / lit edge
        high = np.clip(1.0 - (block - 1 - inside) / 2.0, 0.0, 1.0)  # shadowed edge
        effect = (-0.28 * low - 0.10 * high)
        if axis == 0:
            img += effect[:, None, None]
        else:
            img += effect[None, :, None]
    img = np.clip(img, 0.0, 1.0)
    save_png((img * 255.0 + 0.5).astype(np.uint8), "hollow_ground.png")


def make_crate(size=128):
    """Wooden shipping crate: plank background, framed border, diagonal brace, nails."""
    rng = np.random.RandomState(20260118)
    wood = np.array([0.60, 0.42, 0.22])
    dark = np.array([0.36, 0.23, 0.11])
    img = np.zeros((size, size, 3), dtype=np.float64)
    plank_height = size // 4
    for p in range(4):
        shade = rng.uniform(-0.05, 0.05)
        y0, y1 = p * plank_height, (p + 1) * plank_height
        img[y0:y1] = np.clip(wood + shade, 0, 1)
        img[y0:y0 + 2] *= 0.55          # gap between planks
    grain = value_noise_rows(rng, size, size, 10)
    img *= (1.0 + 0.10 * grain)[:, :, None]
    img += rng.normal(0.0, 0.015, (size, size, 1))

    surface = Image.fromarray((np.clip(img, 0, 1) * 255 + 0.5).astype(np.uint8))
    draw = ImageDraw.Draw(surface)
    frame = tuple(int(c * 255) for c in dark)
    light = tuple(int(c * 255) for c in np.clip(dark * 1.35, 0, 1))
    border = 12
    for i in range(border):
        t = i / border
        color = tuple(int(f + (l - f) * t * 0.0) for f, l in zip(frame, light))
        draw.rectangle([i, i, size - 1 - i, size - 1 - i], outline=color)
    draw.rectangle([border, border, size - 1 - border, size - 1 - border], outline=light, width=1)
    # Diagonal brace between the inner frame corners.
    draw.line([(border, border), (size - 1 - border, size - 1 - border)], fill=frame, width=14)
    draw.line([(border, border + 1), (size - 1 - border, size - border)], fill=light, width=1)
    # Nails in the frame corners.
    for cx in (border // 2, size - 1 - border // 2):
        for cy in (border // 2, size - 1 - border // 2):
            draw.ellipse([cx - 2, cy - 2, cx + 2, cy + 2], fill=(150, 150, 155))
            draw.point((cx - 1, cy - 1), fill=(220, 220, 225))
    surface.save(os.path.join(OUT, "hollow_crate.png"), format="PNG", optimize=True)


def main():
    os.makedirs(OUT, exist_ok=True)
    make_uvtest()
    make_small_formats()
    make_ground()
    make_crate()
    for name in sorted(os.listdir(OUT)):
        print(f"{name}: {os.path.getsize(os.path.join(OUT, name))} bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
