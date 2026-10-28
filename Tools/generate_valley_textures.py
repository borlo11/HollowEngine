"""Create original, repeatable opaque albedo maps for Ash Valley.

No source photographs, downloads or generated image models are used. FFT-filtered noise
is periodic in both directions, and painted details wrap around tile boundaries. These
are deliberately restrained diffuse colors: directional lighting belongs to the renderer.

Run: python Tools/generate_valley_textures.py [--size 512] [--preview build/valley-textures.png]
Requires only NumPy and Pillow. Existing fixture images are never touched.
"""

from __future__ import annotations

import argparse
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter


class TextureMaker:
    def __init__(self, size: int, seed: int) -> None:
        self.size = size
        self.rng = np.random.default_rng(seed)
        self.y, self.x = np.mgrid[0:size, 0:size].astype(np.float64) / size
        self.fx = np.fft.rfftfreq(size)[None, :]
        self.fy = np.fft.fftfreq(size)[:, None]

    def noise(self, sigma_x: float, sigma_y: float | None = None) -> np.ndarray:
        """Gaussian filtered white noise with no nonperiodic border handling."""
        sigma_y = sigma_x if sigma_y is None else sigma_y
        white = self.rng.normal(size=(self.size, self.size))
        kernel = np.exp(-2 * np.pi**2 * ((self.fx * sigma_x) ** 2 + (self.fy * sigma_y) ** 2))
        field = np.fft.irfft2(np.fft.rfft2(white) * kernel, s=white.shape)
        return field / max(float(field.std()), 1e-6)

    def multi(self) -> np.ndarray:
        return 0.50 * self.noise(42) + 0.28 * self.noise(13) + 0.14 * self.noise(3.5) + 0.08 * self.noise(0.6)

    def image(self, rgb: np.ndarray, grain: float = 1.4) -> Image.Image:
        if grain:
            rgb = rgb + self.rng.normal(0, grain, (self.size, self.size, 1))
        return Image.fromarray(np.uint8(np.clip(rgb, 0, 255))).convert("RGBA")

    def base(self, color: tuple[int, int, int]) -> np.ndarray:
        return np.broadcast_to(np.array(color, dtype=np.float64), (self.size, self.size, 3)).copy()

    def tint(self, rgb: np.ndarray, amount: np.ndarray, color: tuple[float, float, float]) -> np.ndarray:
        return rgb + amount[:, :, None] * np.array(color)[None, None, :]

    def wrapped_polygon(self, draw: ImageDraw.ImageDraw, points: list[tuple[float, float]], fill: tuple[int, ...]) -> None:
        for dy in (-self.size, 0, self.size):
            for dx in (-self.size, 0, self.size):
                draw.polygon([(x + dx, y + dy) for x, y in points], fill=fill)

    def wrapped_line(self, draw: ImageDraw.ImageDraw, points: list[tuple[float, float]], fill: tuple[int, ...], width: int = 1) -> None:
        for dy in (-self.size, 0, self.size):
            for dx in (-self.size, 0, self.size):
                draw.line([(x + dx, y + dy) for x, y in points], fill=fill, width=width)

    def ground(self) -> Image.Image:
        patch = self.multi()
        soil = np.clip((self.noise(24) - 0.25) * 0.38, 0, 0.65)
        rgb = self.tint(self.base((134, 141, 105)), patch, (13, 13, 10))
        rgb = rgb * (1 - soil[:, :, None]) + np.array((139, 126, 99)) * soil[:, :, None]
        rgb = self.tint(rgb, self.noise(1.2), (4, 5, 3))
        image = self.image(rgb)
        draw = ImageDraw.Draw(image)
        for _ in range(3600):
            x, y = self.rng.uniform(0, self.size, 2)
            length = self.rng.uniform(2, 8) * self.size / 512
            angle = self.rng.uniform(-1.4, 1.4)
            underlying = np.array(image.getpixel((int(x) % self.size, int(y) % self.size))[:3], dtype=float)
            blade = tuple(np.uint8(np.clip(underlying + self.rng.uniform(-13, 16) + np.array((-1, 2, -4)), 0, 255))) + (255,)
            self.wrapped_line(draw, [(x, y), (x + np.sin(angle) * length, y - np.cos(angle) * length)], blade)
        return image

    def trail(self) -> Image.Image:
        rgb = self.tint(self.base((158, 148, 124)), self.multi(), (12, 11, 9))
        sway = 0.014 * np.sin(self.y * np.pi * 4) + self.noise(95, 28) * 0.004
        left = np.exp(-((self.x - 0.29 - sway) / 0.070) ** 2)
        right = np.exp(-((self.x - 0.71 - sway) / 0.070) ** 2)
        ruts = np.maximum(left, right)
        rgb = self.tint(rgb, ruts, (-24, -23, -22))
        center = np.exp(-((self.x - 0.5) / 0.10) ** 4) * 0.23
        edge_distance = np.minimum(self.x, 1 - self.x)
        edges = np.clip((0.10 - edge_distance + self.noise(12) * 0.012) / 0.10, 0, 1) * 0.65
        vegetation = np.maximum(center, edges)
        rgb = rgb * (1 - vegetation[:, :, None]) + np.array((120, 132, 91)) * vegetation[:, :, None]
        rgb = self.tint(rgb, self.noise(0.55), (4, 4, 3))
        image = self.image(rgb)
        draw = ImageDraw.Draw(image)
        for _ in range(1300):
            x, y = self.rng.uniform(0, self.size, 2)
            radius = self.rng.uniform(0.5, 2.5) * self.size / 512
            color = self.rng.uniform(120, 183)
            fill = (int(color), int(color * 0.97), int(color * 0.86), 255)
            points = [(x - radius, y), (x, y - radius * 0.65), (x + radius, y), (x + radius * 0.3, y + radius * 0.75)]
            self.wrapped_polygon(draw, points, fill)
        return image

    def bark(self) -> Image.Image:
        broad = self.noise(9, 48)
        ridges = self.noise(1.7, 28)
        fine = self.noise(0.6, 9)
        fissure = np.clip((-ridges - 0.55) * 0.7, 0, 1)
        rgb = self.tint(self.base((145, 129, 106)), broad, (12, 11, 9))
        rgb = self.tint(rgb, ridges, (13, 12, 10))
        rgb = self.tint(rgb, fissure, (-34, -32, -26))
        rgb = self.tint(rgb, fine, (5, 4, 3))
        lichen = np.clip((self.noise(7) - 1.4) * 0.24, 0, 0.32)
        rgb = rgb * (1 - lichen[:, :, None]) + np.array((164, 169, 128)) * lichen[:, :, None]
        return self.image(rgb)

    def timber(self) -> Image.Image:
        boards = 7
        plank = np.floor(self.y * boards).astype(int)
        variation = self.rng.uniform(-11, 11, boards)
        rgb = self.tint(self.base((153, 140, 119)), variation[plank], (1, 0.95, 0.84))
        rgb = self.tint(rgb, self.noise(48, 1.9), (9, 8, 7))
        rgb = self.tint(rgb, self.noise(15, 0.45), (5, 4, 3))
        phase = self.y * boards
        edge = np.minimum(phase % 1, 1 - phase % 1)
        seam = np.exp(-((edge / 0.023) ** 2))
        rgb = self.tint(rgb, seam, (-48, -43, -36))
        for _ in range(8):
            cx = self.rng.uniform(0, 1)
            cy = (self.rng.integers(0, boards) + self.rng.uniform(0.24, 0.77)) / boards
            dx = (self.x - cx + 0.5) % 1 - 0.5
            dy = (self.y - cy + 0.5) % 1 - 0.5
            radius = np.sqrt((dx / 0.085) ** 2 + (dy / 0.014) ** 2)
            knot = np.exp(-radius**2 * 1.9)
            grain = np.sin(radius * 20) * np.exp(-radius**2 * 0.8)
            rgb = self.tint(rgb, knot, (-26, -24, -19))
            rgb = self.tint(rgb, grain, (4, 3, 2))
        worn = np.clip((self.noise(4, 16) - 1.1) * 0.18, 0, 0.4)
        rgb = rgb * (1 - worn[:, :, None]) + np.array((180, 176, 160)) * worn[:, :, None]
        return self.image(rgb)

    def metal(self) -> Image.Image:
        corrugation = np.sin(self.x * np.pi * 2 * 12)
        rgb = self.tint(self.base((157, 161, 154)), corrugation, (5, 5, 5))
        rgb = self.tint(rgb, self.noise(3, 32), (5, 5, 4))
        rust = np.clip((self.noise(14, 36) - 1.15) * 0.28, 0, 0.55)
        pits = np.clip(self.noise(1.2) * 0.16 + 0.88, 0, 1)
        rust *= pits
        rgb = rgb * (1 - rust[:, :, None]) + np.array((143, 95, 62)) * rust[:, :, None]
        seams = np.exp(-((np.sin(self.x * np.pi * 4) / 0.045) ** 2))
        rgb = self.tint(rgb, seams, (-16, -16, -15))
        return self.image(rgb, grain=1.9)

    def stone(self) -> Image.Image:
        warp = self.noise(28, 7) * 0.006
        layers = np.sin((self.y + warp) * np.pi * 2 * 21)
        rgb = self.tint(self.base((153, 155, 145)), self.multi(), (14, 14, 12))
        rgb = self.tint(rgb, layers, (5, 5, 4))
        distances = []
        for _ in range(28):
            cx, cy = self.rng.uniform(0, 1, 2)
            dx = (self.x - cx + 0.5) % 1 - 0.5
            dy = (self.y - cy + 0.5) % 1 - 0.5
            distances.append((dx / 1.35) ** 2 + (dy / 0.65) ** 2)
        nearest = np.partition(np.stack(distances), 1, axis=0)[:2]
        fracture = np.exp(-((nearest[1] - nearest[0]) / 0.00048) ** 2)
        rgb = self.tint(rgb, fracture, (-22, -23, -20))
        rgb = self.tint(rgb, self.noise(0.9), (5, 5, 4))
        moss = np.clip((self.noise(14) - 1.2) * 0.17, 0, 0.28)
        rgb = rgb * (1 - moss[:, :, None]) + np.array((113, 127, 86)) * moss[:, :, None]
        return self.image(rgb)

    def leaves(self) -> Image.Image:
        rgb = self.tint(self.base((101, 128, 65)), self.multi(), (13, 15, 10))
        image = self.image(rgb)
        draw = ImageDraw.Draw(image)
        for _ in range(230):
            cx, cy = self.rng.uniform(0, self.size, 2)
            angle = self.rng.uniform(0, 2 * np.pi)
            length = self.rng.uniform(18, 43) * self.size / 512
            width = length * self.rng.uniform(0.32, 0.49)
            brightness = self.rng.uniform(0.74, 1.24)
            green = np.array((110, 139, 72)) * brightness + self.rng.uniform(-5, 5, 3)
            fill = tuple(np.uint8(np.clip(green, 0, 255))) + (255,)
            axis = np.array((np.cos(angle), np.sin(angle)))
            side = np.array((-axis[1], axis[0]))
            center = np.array((cx, cy))
            points = []
            for t in np.linspace(-1, 1, 13):
                outline = (1 - t * t) ** 0.70 * (0.97 + self.rng.uniform(-0.045, 0.045))
                points.append(tuple(center + axis * t * length + side * outline * width))
            for t in np.linspace(1, -1, 13):
                outline = (1 - t * t) ** 0.70 * (0.97 + self.rng.uniform(-0.045, 0.045))
                points.append(tuple(center + axis * t * length - side * outline * width))
            self.wrapped_polygon(draw, points, fill)
            vein = tuple(np.uint8(np.clip(green + np.array((12, 12, 8)), 0, 255))) + (255,)
            self.wrapped_line(draw, [tuple(center - axis * length * 0.88), tuple(center + axis * length * 0.88)], vein)
            for t in (-0.55, -0.20, 0.15, 0.50):
                start = center + axis * t * length
                for direction in (-1, 1):
                    end = start + axis * length * 0.25 + side * direction * width * (1 - t * t) * 0.80
                    self.wrapped_line(draw, [tuple(start), tuple(end)], vein)
        softened = np.asarray(image.filter(ImageFilter.GaussianBlur(0.32))).astype(float)[:, :, :3]
        return self.image(softened, grain=1.8)

    def water(self) -> Image.Image:
        displacement = self.noise(24, 9) * 0.13
        waves = np.sin(self.y * np.pi * 2 * 22 + displacement)
        ripples = np.sin(self.y * np.pi * 2 * 67 + self.x * np.pi * 2 * 4 + displacement * 3)
        rgb = self.tint(self.base((125, 148, 145)), self.noise(35, 8), (5, 6, 6))
        rgb = self.tint(rgb, waves, (4, 5, 5))
        rgb = self.tint(rgb, ripples, (2, 3, 3))
        return self.image(rgb, grain=0.8)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--size", type=int, choices=(512, 768), default=512)
    parser.add_argument("--preview", type=Path)
    args = parser.parse_args()
    root = Path(__file__).resolve().parent.parent
    destination = root / "Assets" / "Textures" / "AshValley"
    destination.mkdir(parents=True, exist_ok=True)
    names = ("ground", "trail", "bark", "timber", "metal", "stone", "leaves", "water")
    images: list[Image.Image] = []
    for index, name in enumerate(names):
        maker = TextureMaker(args.size, 19061978 + index * 1777)
        image = getattr(maker, name)()
        target = destination / f"{name}.png"
        image.save(target, optimize=True)
        images.append(image)
        values = np.asarray(image)
        assert image.size == (args.size, args.size)
        assert np.all(values[:, :, 3] == 255), f"{name} has nonopaque pixels"
        print(f"{name}.png: {args.size}x{args.size}, mean RGB {values[:, :, :3].mean(axis=(0, 1)).round(1).tolist()}, opaque")
    if args.preview:
        cell = 300
        sheet = Image.new("RGB", (cell * 4, (cell + 24) * 2), (30, 32, 29))
        draw = ImageDraw.Draw(sheet)
        for index, (name, image) in enumerate(zip(names, images, strict=True)):
            x = index % 4 * cell
            y = index // 4 * (cell + 24)
            sheet.paste(image.resize((cell, cell), Image.Resampling.LANCZOS).convert("RGB"), (x, y + 24))
            draw.text((x + 10, y + 5), name, fill=(232, 234, 225))
        args.preview.parent.mkdir(parents=True, exist_ok=True)
        sheet.save(args.preview)
        print(f"Preview: {args.preview.resolve()}")


if __name__ == "__main__":
    main()
