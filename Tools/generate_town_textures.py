"""Create Ash Valley's original town albedos and tangent-space surface normals.

All detail is procedural, deterministic and periodic: no external photographs or assets.
Existing nature albedos remain untouched. Their new normal maps combine restrained albedo
hints with material-specific synthetic height so dark paint does not become a deep hole.
Normal RGB is linear data. +X follows increasing U; +Y follows increasing V (image down).
Run: python Tools/generate_town_textures.py --preview build/town-materials-preview.png
Requires NumPy and Pillow. The default 1024 px assets are checked into Assets/Textures.
"""

from __future__ import annotations

import argparse
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter


class Surface:
    def __init__(self, size: int, seed: int):
        self.size = size
        self.rng = np.random.default_rng(seed)
        self.y, self.x = np.mgrid[0:size, 0:size].astype(np.float64) / size
        self.fx = np.fft.rfftfreq(size)[None, :]
        self.fy = np.fft.fftfreq(size)[:, None]

    def noise(self, radius_x: float, radius_y: float | None = None) -> np.ndarray:
        radius_y = radius_x if radius_y is None else radius_y
        white = self.rng.normal(size=(self.size, self.size))
        kernel = np.exp(-2 * np.pi**2 * ((self.fx * radius_x) ** 2 + (self.fy * radius_y) ** 2))
        field = np.fft.irfft2(np.fft.rfft2(white) * kernel, s=white.shape)
        return field / max(float(field.std()), 1e-8)

    def fbm(self) -> np.ndarray:
        return self.noise(70) * 0.45 + self.noise(21) * 0.28 + self.noise(5) * 0.18 + self.noise(0.7) * 0.09

    def rgb(self, color: tuple[int, int, int], field: np.ndarray, tint=(1, 1, 1)) -> np.ndarray:
        return np.array(color)[None, None, :] + field[:, :, None] * np.array(tint)[None, None, :]

    @staticmethod
    def image(rgb: np.ndarray) -> Image.Image:
        return Image.fromarray(np.uint8(np.clip(np.rint(rgb), 0, 255))).convert("RGBA")

    def line(self, draw: ImageDraw.ImageDraw, points, fill, width=1):
        for dy in (-self.size, 0, self.size):
            for dx in (-self.size, 0, self.size):
                draw.line([(x + dx, y + dy) for x, y in points], fill=fill, width=width)

    def asphalt(self):
        broad, grit = self.fbm(), self.noise(0.7)
        rgb = self.rgb((77, 80, 78), broad * 7 + grit * 4)
        # Tiny pale and dark aggregate, with occasional exposed stone chips.
        exposed = np.clip((self.noise(1.4) - 1.1) * 0.5, 0, 0.8)
        rgb += exposed[:, :, None] * np.array((18, 18, 15))
        image = self.image(rgb)
        draw = ImageDraw.Draw(image)
        for _ in range(12000):
            x, y = self.rng.integers(0, self.size, 2)
            radius = self.rng.choice((0, 0, 1, 1, 2))
            value = self.rng.uniform(0.65, 1.5)
            fill = tuple(np.uint8(np.clip(np.array((83, 85, 80)) * value, 0, 255))) + (255,)
            draw.ellipse((x - radius, y - radius / 2, x + radius, y + radius / 2), fill=fill)
        height = broad * 0.05 + grit * 0.14 + exposed * 0.13
        cracks = Image.new("L", (self.size, self.size), 0)
        crack_draw = ImageDraw.Draw(cracks)
        for _ in range(3):
            start = self.rng.uniform(0, self.size, 2)
            points = [tuple(start)]
            heading = self.rng.uniform(0, 2 * np.pi)
            for _ in range(14):
                heading += self.rng.uniform(-0.6, 0.6)
                start += np.array((np.cos(heading), np.sin(heading))) * self.rng.uniform(9, 24)
                points.append(tuple(start))
            self.line(draw, points, (41, 45, 42, 255), 2)
            self.line(crack_draw, points, 220, 2)
        height -= np.asarray(cracks.filter(ImageFilter.GaussianBlur(0.7))) / 255.0 * 0.25
        return image, height, 0.85

    def brick(self):
        rows, columns = 8, 4
        row = np.floor(self.y * rows).astype(int)
        horizontal = (self.x * columns + (row % 2) * 0.5) % 1
        vertical = (self.y * rows) % 1
        dx = np.minimum(horizontal, 1 - horizontal)
        dy = np.minimum(vertical, 1 - vertical)
        warp = self.noise(3.5) * 0.002
        edge = np.minimum((dx + warp) * (self.size / columns), (dy + warp) * (self.size / rows))
        mortar = np.clip((7 - edge) / 2.5, 0, 1)
        column = np.floor(self.x * columns + (row % 2) * 0.5).astype(int) % columns
        tones = self.rng.uniform(-13, 14, (rows, columns))
        variation = tones[row, column] + self.fbm() * 8 + self.noise(0.8) * 3
        rgb = self.rgb((147, 99, 76), variation, (1, 0.84, 0.68))
        mortar_rgb = self.rgb((150, 145, 129), self.noise(2.2) * 5)
        rgb = rgb * (1 - mortar[:, :, None]) + mortar_rgb * mortar[:, :, None]
        chips = np.clip((self.noise(1.3) - 1.6) * 0.4, 0, 0.7)
        rgb -= chips[:, :, None] * np.array((19, 14, 8))
        height = (1 - mortar) * 0.6 + self.noise(2.4) * 0.075 - chips * 0.2
        return self.image(rgb), height, 1.15

    def painted_wood(self):
        boards = 8
        row = np.floor(self.y * boards).astype(int)
        phase = (self.y * boards) % 1
        edge = np.minimum(phase, 1 - phase)
        groove = np.exp(-(edge / 0.022) ** 2)
        grain = self.noise(55, 1.5)
        paint = self.fbm()
        tone = self.rng.uniform(-5, 5, boards)[row]
        rgb = self.rgb((188, 185, 168), grain * 3 + paint * 3 + tone, (1, 1, 0.92))
        rgb -= groove[:, :, None] * np.array((49, 47, 40))
        # Sparse flaking follows wood grain, exposing old Appalachian siding underneath.
        wear = np.clip((self.noise(12, 2.5) - 1.6) * 0.35, 0, 0.65)
        rgb = rgb * (1 - wear[:, :, None]) + np.array((133, 119, 96)) * wear[:, :, None]
        lower_lip = np.exp(-((phase - 0.965) / 0.013) ** 2)
        rgb -= lower_lip[:, :, None] * np.array((11, 11, 9))
        height = grain * 0.055 + paint * 0.025 - groove * 0.55 - wear * 0.08
        return self.image(rgb), height, 0.85

    def roofing_shingles(self):
        rows, columns = 10, 6
        row = np.floor(self.y * rows).astype(int)
        phase_y = (self.y * rows) % 1
        phase_x = (self.x * columns + (row % 2) * 0.5) % 1
        column = np.floor(self.x * columns + (row % 2) * 0.5).astype(int) % columns
        tone = self.rng.uniform(-9, 9, (rows, columns))[row, column]
        grit = self.noise(0.55)
        rgb = self.rgb((89, 91, 85), tone + self.fbm() * 6 + grit * 4)
        joint_y = np.exp(-(np.minimum(phase_y, 1 - phase_y) / 0.023) ** 2)
        joint_x = np.exp(-(np.minimum(phase_x, 1 - phase_x) / 0.013) ** 2)
        seam = np.maximum(joint_y, joint_x * 0.8)
        rgb -= seam[:, :, None] * np.array((29, 29, 26))
        mineral = np.clip((self.noise(0.7) - 1) * 0.25, 0, 0.5)
        rgb += mineral[:, :, None] * np.array((24, 23, 18))
        height = phase_y * 0.15 + grit * 0.075 - seam * 0.38
        return self.image(rgb), height, 0.85

    def concrete(self):
        clouds, pits = self.fbm(), self.noise(0.7)
        rgb = self.rgb((159, 158, 146), clouds * 8 + pits * 3)
        aggregate = np.clip((self.noise(1.2) - 1.35) * 0.26, 0, 0.55)
        rgb -= aggregate[:, :, None] * np.array((18, 18, 15))
        stains = np.clip((self.noise(23) - 1.2) * 0.11, 0, 0.23)
        rgb -= stains[:, :, None] * np.array((33, 31, 22))
        seam_x = np.exp(-(np.minimum(self.x, 1 - self.x) / 0.003) ** 2)
        seam_y = np.exp(-(np.minimum(self.y, 1 - self.y) / 0.003) ** 2)
        seam = np.maximum(seam_x, seam_y)
        rgb -= seam[:, :, None] * 36
        height = clouds * 0.035 + pits * 0.08 - aggregate * 0.22 - seam * 0.22
        return self.image(rgb), height, 0.7

    def nature_height(self, name: str, albedo: Image.Image):
        gray = np.asarray(albedo.convert("L").resize((self.size, self.size), Image.Resampling.LANCZOS)).astype(float) / 255
        hint = gray - np.asarray(albedo.convert("L").resize((self.size, self.size), Image.Resampling.LANCZOS).filter(ImageFilter.GaussianBlur(8))).astype(float) / 255
        if name == "ground":
            return self.fbm() * 0.075 + self.noise(1.8) * 0.065 + hint * 0.5, 0.65
        if name == "trail":
            return self.fbm() * 0.08 + self.noise(1.1) * 0.10 + hint * 0.75, 0.75
        if name == "bark":
            return self.noise(2.8, 65) * 0.25 + self.noise(0.8, 15) * 0.07 + hint * 1.0, 1.1
        if name == "timber":
            seam = np.exp(-(np.minimum((self.y * 7) % 1, 1 - (self.y * 7) % 1) / 0.025) ** 2)
            return self.noise(45, 1.8) * 0.11 - seam * 0.42 + hint * 0.6, 0.95
        if name == "metal":
            corrugation = np.sin(self.x * np.pi * 24)
            return corrugation * 0.65 + self.noise(2, 35) * 0.025 + hint * 0.10, 1.1
        if name == "stone":
            return self.fbm() * 0.24 + self.noise(1.2) * 0.075 + hint * 1.2, 1.15
        if name == "leaves":
            return self.noise(6, 3) * 0.11 + self.noise(1) * 0.025 + hint * 0.7, 0.65
        if name == "water":
            waves = np.sin(self.y * np.pi * 44 + self.x * np.pi * 4)
            ripples = np.sin(self.y * np.pi * 134 + self.x * np.pi * 8)
            return waves * 0.23 + ripples * 0.055 + self.noise(30, 7) * 0.06, 0.7
        raise ValueError(name)


def normal_map(height: np.ndarray, strength: float) -> Image.Image:
    # Periodic central differences. Slopes are defined along increasing U/V; image V is down.
    # Keep relief independent of resolution by expressing the derivative in a 1024px tile.
    dx = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * 0.5
    dy = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * 0.5
    slope = strength * 8 * height.shape[0] / 1024
    normal = np.stack((-dx * slope, -dy * slope, np.ones_like(height)), axis=-1)
    normal /= np.linalg.norm(normal, axis=-1, keepdims=True)
    rgba = np.full((*height.shape, 4), 255, dtype=np.uint8)
    rgba[:, :, :3] = np.uint8(np.clip(np.rint((normal * 0.5 + 0.5) * 255), 0, 255))
    return Image.fromarray(rgba)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--size", type=int, choices=(512, 1024), default=1024)
    parser.add_argument("--preview", type=Path)
    args = parser.parse_args()
    destination = Path(__file__).resolve().parent.parent / "Assets" / "Textures" / "AshValley"
    destination.mkdir(parents=True, exist_ok=True)
    town = ("asphalt", "brick", "painted_wood", "roofing_shingles", "concrete")
    nature = ("ground", "trail", "bark", "timber", "metal", "stone", "leaves", "water")
    previews = []
    for index, name in enumerate(town + nature):
        surface = Surface(args.size, 22062026 + 1997 * index)
        if name in town:
            albedo, height, strength = getattr(surface, name)()
            albedo.save(destination / f"{name}.png", optimize=True)
            previews.append((name, albedo))
        else:
            with Image.open(destination / f"{name}.png") as source:
                albedo = source.convert("RGBA")
            height, strength = surface.nature_height(name, albedo)
        normals = normal_map(height, strength)
        normals.save(destination / f"{name}_normal.png", optimize=True)
        pixels = np.asarray(normals)
        assert normals.size == (args.size, args.size)
        assert np.all(pixels[:, :, 3] == 255)
        vectors = pixels[:, :, :3].astype(float) / 127.5 - 1
        assert np.max(np.abs(np.linalg.norm(vectors, axis=-1) - 1)) < 0.008
        print(f"{name}: opaque {args.size}px normal, mean Z {vectors[:, :, 2].mean():.3f}")
    # Pin the flat-normal and positive-V conventions with a tiny numerical check.
    flat = np.asarray(normal_map(np.zeros((8, 8)), 1))
    assert np.all(flat[:, :, :3] == np.array((128, 128, 255)))
    increasing_v = np.repeat(np.linspace(0, 1, 8)[:, None], 8, axis=1)
    slope_check = np.asarray(normal_map(increasing_v, 1))
    assert np.all(slope_check[2:6, :, 0] == 128)
    assert np.all(slope_check[2:6, :, 1] < 128), "positive height slope along V tilts normal toward -V"
    if args.preview:
        cell = 256
        sheet = Image.new("RGB", (cell * len(previews), cell * 2 + 50), (26, 29, 28))
        draw = ImageDraw.Draw(sheet)
        for index, (name, albedo) in enumerate(previews):
            x = index * cell
            draw.text((x + 10, 8), name, fill=(236, 236, 225))
            sheet.paste(albedo.resize((cell, cell), Image.Resampling.LANCZOS).convert("RGB"), (x, 25))
            with Image.open(destination / f"{name}_normal.png") as normal:
                sheet.paste(normal.resize((cell, cell), Image.Resampling.LANCZOS).convert("RGB"), (x, cell + 35))
        args.preview.parent.mkdir(parents=True, exist_ok=True)
        sheet.save(args.preview)
        print(f"Preview: {args.preview.resolve()}")


if __name__ == "__main__":
    main()
