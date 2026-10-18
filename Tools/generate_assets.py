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

Static model (Assets/Models), loaded at runtime by the OBJ pipeline:

  hollow_obelisk.obj/.mtl  A stepped obelisk, 3.9 m tall: plinth and step (boxes), a tapering
      shaft (frustum) and a pyramid cap, as four closed parts with explicit normals and texture
      coordinates in metres (one texture tile per metre). Two materials share hollow_stone.png:
      plain stone (Kd 1 1 1) and a warm tint (Kd 1 0.86 0.5) for the cap. Written in the OBJ
      convention (right-handed, counter-clockwise front faces, +Y up, V up from the bottom of the
      image); the engine converts on import.
  hollow_stone.png     128x128 RGB, tileable running-bond masonry used by the obelisk.
"""

import os
import sys

import numpy as np
from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "Assets", "Textures")
MODELS = os.path.join(ROOT, "Assets", "Models")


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


def periodic_noise(rng, size, cells):
    """Smooth noise in [-1, 1] that wraps around on both axes, so the texture tiles."""
    coarse = rng.uniform(-1.0, 1.0, (cells, cells))
    coords = np.arange(size) * cells / size
    low = np.floor(coords).astype(int) % cells
    high = (low + 1) % cells
    t = coords - np.floor(coords)
    t = t * t * (3 - 2 * t)
    rows = coarse[low][:, :] * (1 - t)[:, None] + coarse[high][:, :] * t[:, None]
    return rows[:, low] * (1 - t)[None, :] + rows[:, high] * t[None, :]


def make_stone(size=128, block_w=64, block_h=32, joint=2):
    """Tileable masonry: running-bond blocks, recessed joints, a lit top edge, tint and grain."""
    rng = np.random.RandomState(20260119)
    base = np.array([0.64, 0.61, 0.55])
    img = np.zeros((size, size, 3), dtype=np.float64)
    ys, xs = np.mgrid[0:size, 0:size]
    rows = ys // block_h
    shifted_x = (xs - np.where(rows % 2 == 1, block_w // 2, 0)) % size   # odd rows are offset by half a block
    cols = shifted_x // block_w
    # One tint per block (the block grid wraps around, so the tint pattern tiles as well).
    tints = rng.uniform(-0.07, 0.07, (size // block_h, size // block_w))
    warm = rng.uniform(-0.025, 0.025, (size // block_h, size // block_w))
    shade = tints[rows, cols][:, :, None] + np.stack([warm[rows, cols], 0 * warm[rows, cols], -warm[rows, cols]], axis=2)
    img = base[None, None, :] + shade
    img += 0.05 * periodic_noise(rng, size, 8)[:, :, None]           # weathering blotches
    img += rng.normal(0.0, 0.018, (size, size, 1))                  # fine grain
    inside_y = ys % block_h
    inside_x = shifted_x % block_w
    mortar = (inside_y < joint) | (inside_x < joint)
    lit_edge = (~mortar) & ((inside_y == joint) | (inside_x == joint))   # first pixel row/column of a block
    shadow_edge = (~mortar) & ((inside_y == block_h - 1) | (inside_x == block_w - 1))
    img[lit_edge] += 0.07
    img[shadow_edge] -= 0.06
    img[mortar] = np.array([0.30, 0.29, 0.27]) + 0.03 * rng.normal(0.0, 1.0, (int(mortar.sum()), 1))
    img = np.clip(img, 0.0, 1.0)
    save_png((img * 255.0 + 0.5).astype(np.uint8), "hollow_stone.png")


def fmt(value):
    """Shortest exact-enough decimal for an OBJ coordinate (no trailing zeros, no '-0')."""
    text = f"{value:.6f}".rstrip("0").rstrip(".")
    return "0" if text in ("-0", "") else text


def sub(a, b):
    return tuple(x - y for x, y in zip(a, b))


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def unit(a):
    length = dot(a, a) ** 0.5
    return tuple(x / length for x in a)


class ObjWriter:
    """Collects polygons per part and writes them as v/vt/vn faces. Every part is self-contained:
    it has its own positions, texture coordinates and normals (indices are global and absolute,
    as in any exported OBJ), so no part refers to data that another part defined."""

    def __init__(self):
        self.faces = []          # (part name, material, [(corner, uv, normal), ...])
        self.part_order = []

    def face(self, part, material, corners, right, up, tile=1.0):
        """One polygon, counter-clockwise seen from outside. UVs: metres along `right`/`up` from
        the first corner (the bottom-left one) divided by `tile`; the flat normal comes from the
        corners, so the file needs no guessing."""
        origin = corners[0]
        normal = unit(cross(sub(corners[1], corners[0]), sub(corners[2], corners[0])))
        entry = []
        for corner in corners:
            rel = sub(corner, origin)
            uv = (dot(rel, right) / tile, dot(rel, up) / tile)
            entry.append((tuple(round(c, 6) for c in corner), tuple(round(c, 6) for c in uv),
                          tuple(round(c, 6) for c in normal)))
        if part not in self.part_order:
            self.part_order.append(part)
        self.faces.append((part, material, entry))

    def text(self, header):
        """Parts one after the other, as exporters write them: "o", the part's positions, texture
        coordinates and normals, "usemtl", then the faces."""
        body = []
        written = {"v": 0, "vt": 0, "vn": 0}      # entries written so far, for the global indices
        for part in self.part_order:
            faces = [f for f in self.faces if f[0] == part]
            tables = {"v": {}, "vt": {}, "vn": {}}
            lines = {"v": [], "vt": [], "vn": []}
            face_lines = []
            for _, _, entry in faces:
                refs = []
                for corner, uv, normal in entry:
                    indices = []
                    for kind, key in (("v", corner), ("vt", uv), ("vn", normal)):
                        table = tables[kind]
                        if key not in table:
                            table[key] = written[kind] + len(table) + 1
                            lines[kind].append(kind + " " + " ".join(fmt(c) for c in key))
                        indices.append(table[key])
                    refs.append("/".join(str(i) for i in indices))
                face_lines.append("f " + " ".join(refs))
            for kind in written:
                written[kind] += len(tables[kind])
            body.append(f"o {part}")
            body.extend(lines["v"] + lines["vt"] + lines["vn"])
            body.append(f"usemtl {faces[0][1]}")
            body.extend(face_lines)
        return "\n".join(list(header) + body) + "\n"


def box_faces(model, part, material, lo, hi):
    (x0, y0, z0), (x1, y1, z1) = lo, hi
    model.face(part, material, [(x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)], (1, 0, 0), (0, 1, 0))      # +Z
    model.face(part, material, [(x1, y0, z0), (x0, y0, z0), (x0, y1, z0), (x1, y1, z0)], (-1, 0, 0), (0, 1, 0))     # -Z
    model.face(part, material, [(x1, y0, z1), (x1, y0, z0), (x1, y1, z0), (x1, y1, z1)], (0, 0, -1), (0, 1, 0))    # +X
    model.face(part, material, [(x0, y0, z0), (x0, y0, z1), (x0, y1, z1), (x0, y1, z0)], (0, 0, 1), (0, 1, 0))     # -X
    model.face(part, material, [(x0, y1, z1), (x1, y1, z1), (x1, y1, z0), (x0, y1, z0)], (1, 0, 0), (0, 0, -1))    # +Y
    model.face(part, material, [(x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1)], (1, 0, 0), (0, 0, 1))     # -Y


def frustum_faces(model, part, material, y0, half0, y1, half1):
    a, b = half0, half1
    model.face(part, material, [(-a, y0, a), (a, y0, a), (b, y1, b), (-b, y1, b)], (1, 0, 0), (0, 1, 0))           # +Z
    model.face(part, material, [(a, y0, -a), (-a, y0, -a), (-b, y1, -b), (b, y1, -b)], (-1, 0, 0), (0, 1, 0))      # -Z
    model.face(part, material, [(a, y0, a), (a, y0, -a), (b, y1, -b), (b, y1, b)], (0, 0, -1), (0, 1, 0))          # +X
    model.face(part, material, [(-a, y0, -a), (-a, y0, a), (-b, y1, b), (-b, y1, -b)], (0, 0, 1), (0, 1, 0))       # -X
    model.face(part, material, [(-b, y1, b), (b, y1, b), (b, y1, -b), (-b, y1, -b)], (1, 0, 0), (0, 0, -1))       # top
    model.face(part, material, [(-a, y0, -a), (a, y0, -a), (a, y0, a), (-a, y0, a)], (1, 0, 0), (0, 0, 1))        # bottom


def pyramid_faces(model, part, material, y0, half, apex_y):
    c = half
    apex = (0.0, apex_y, 0.0)
    model.face(part, material, [(-c, y0, c), (c, y0, c), apex], (1, 0, 0), (0, 1, 0))                             # +Z
    model.face(part, material, [(c, y0, -c), (-c, y0, -c), apex], (-1, 0, 0), (0, 1, 0))                          # -Z
    model.face(part, material, [(c, y0, c), (c, y0, -c), apex], (0, 0, -1), (0, 1, 0))                            # +X
    model.face(part, material, [(-c, y0, -c), (-c, y0, c), apex], (0, 0, 1), (0, 1, 0))                           # -X
    model.face(part, material, [(-c, y0, -c), (c, y0, -c), (c, y0, c), (-c, y0, c)], (1, 0, 0), (0, 0, 1))        # bottom


def check_closed_and_outward(model):
    """Self-check of the generated geometry: every part is a closed, consistently oriented solid
    whose faces point away from its centre. A broken generator fails here, not in the game."""
    for part in model.part_order:
        edges = {}
        points = []
        for name, _, entry in model.faces:
            if name != part:
                continue
            corners = [tuple(round(c, 6) for c in e[0]) for e in entry]
            points.extend(corners)
            for i in range(len(corners)):
                edge = (corners[i], corners[(i + 1) % len(corners)])
                edges[edge] = edges.get(edge, 0) + 1
        for (a, b), count in edges.items():
            assert count == 1, f"{part}: edge {a}->{b} is used {count} times"
            assert edges.get((b, a), 0) == 1, f"{part}: edge {a}->{b} has no opposite edge (open or inconsistent surface)"
        centre = tuple(sum(p[i] for p in set(points)) / len(set(points)) for i in range(3))
        for name, _, entry in model.faces:
            if name != part:
                continue
            corners = [e[0] for e in entry]
            normal = unit(cross(sub(corners[1], corners[0]), sub(corners[2], corners[0])))
            assert dot(normal, sub(corners[0], centre)) > 0, f"{part}: a face points toward the inside"


def make_obelisk():
    """Stepped obelisk. Dimensions in metres, origin at the centre of the base, +Y up."""
    model = ObjWriter()
    stone, capstone = "obelisk_stone", "obelisk_capstone"
    box_faces(model, "plinth", stone, (-1.1, 0.0, -1.1), (1.1, 0.30, 1.1))
    box_faces(model, "step", stone, (-0.8, 0.30, -0.8), (0.8, 0.60, 0.8))
    frustum_faces(model, "shaft", stone, 0.60, 0.55, 3.30, 0.38)
    pyramid_faces(model, "cap", capstone, 3.30, 0.38, 3.90)
    check_closed_and_outward(model)

    header = [
        "# Hollow Obelisk - an original model of Hollow Engine, generated by Tools/generate_assets.py.",
        "# Units: metres. Origin: centre of the base. +Y is up. Four closed parts: plinth, step, shaft, cap.",
        "# Wavefront OBJ convention: right-handed, counter-clockwise front faces, V up from the bottom of the image.",
        "# One texture tile per metre; two materials share Textures/hollow_stone.png (see hollow_obelisk.mtl).",
        "mtllib hollow_obelisk.mtl",
    ]
    os.makedirs(MODELS, exist_ok=True)
    with open(os.path.join(MODELS, "hollow_obelisk.obj"), "w", newline="\n", encoding="ascii") as handle:
        handle.write(model.text(header))
    mtl = (
        "# Materials of hollow_obelisk.obj. Only Kd and map_Kd are used by the engine.\n"
        "# The texture path is relative to this file.\n"
        "newmtl obelisk_stone\n"
        "Kd 1.0 1.0 1.0\n"
        "map_Kd ../Textures/hollow_stone.png\n"
        "\n"
        "newmtl obelisk_capstone\n"
        "Kd 1.0 0.86 0.5\n"
        "map_Kd ../Textures/hollow_stone.png\n"
    )
    with open(os.path.join(MODELS, "hollow_obelisk.mtl"), "w", newline="\n", encoding="ascii") as handle:
        handle.write(mtl)


def main():
    os.makedirs(OUT, exist_ok=True)
    make_uvtest()
    make_small_formats()
    make_ground()
    make_crate()
    make_stone()
    make_obelisk()
    for directory in (OUT, MODELS):
        for name in sorted(os.listdir(directory)):
            print(f"{os.path.basename(directory)}/{name}: {os.path.getsize(os.path.join(directory, name))} bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
