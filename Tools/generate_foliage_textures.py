"""Rebuild Ash Valley's original branch-spray cutout atlas and birch bark.

No photographs, downloads or external plant libraries. The five hand-shaped profiles are
stylized woodland references, not botanical simulations. RGBA RGB is sRGB albedo; alpha is
coverage for the engine's cutout pass. The colour outside the silhouette is deliberately green
to keep mip edges free from black fringes. Requires Pillow; deterministic standard-library RNG.
"""

from __future__ import annotations

import argparse
import math
import random
from pathlib import Path

from PIL import Image, ImageDraw


ROOT = Path(__file__).resolve().parents[1]
DESTINATION = ROOT / "Assets" / "Textures" / "AshValley" / "Foliage"
SIZE = 1024


def leaf_outline(species: str):
    if species == "maple":
        return [(-.02, .27), (-.10, .02), (-.43, .08), (-.31, -.09), (-.64, -.18),
                (-.35, -.30), (-.46, -.54), (-.19, -.47), (0, -.98), (.19, -.47),
                (.46, -.54), (.35, -.30), (.64, -.18), (.31, -.09), (.43, .08), (.10, .02)]
    if species == "oak":
        return [(-.03, .23), (-.18, .07), (-.22, -.06), (-.42, -.10), (-.47, -.22),
                (-.29, -.30), (-.46, -.42), (-.44, -.55), (-.23, -.55), (-.32, -.71),
                (-.22, -.85), (0, -.97), (.22, -.85), (.32, -.71), (.23, -.55),
                (.44, -.55), (.46, -.42), (.29, -.30), (.47, -.22), (.42, -.10),
                (.22, -.06), (.18, .07), (.03, .23)]
    outline = []
    for i in range(33):
        angle = 2 * math.pi * i / 32
        serration = 1.045 if i % 2 == 0 else .965
        width = .36 if species == "birch" else .32
        # Birch's broad basal shoulder and beech's slim oval stay distinguishable at card size.
        shoulder = (1 + .20 * math.cos(angle)) if species == "birch" else 1
        outline.append((math.sin(angle) * width * serration * shoulder,
                        -.37 + math.cos(angle) * .59 * serration))
    return outline


def transform(points, base, length, angle):
    sine, cosine = math.sin(angle), math.cos(angle)
    return [(base[0] + (x * cosine - y * sine) * length,
             base[1] + (x * sine + y * cosine) * length) for x, y in points]


def draw_leaf(draw, species, base, length, angle, rng):
    shape = leaf_outline(species)
    brightness = rng.uniform(.86, 1.10)
    color = (int(131 * brightness), int(154 * brightness), int(98 * brightness), 255)
    polygon = transform(shape, base, length, angle)
    draw.polygon(polygon, fill=color)
    # One broad plane receives a slightly different tone, suggesting a folded leaf.
    half = shape[:len(shape) // 2 + 1] + [(0, .18), (0, -.88)]
    draw.polygon(transform(half, base, length, angle),
                 fill=(int(color[0] * .91), int(color[1] * .94), int(color[2] * .94), 255))
    vein = transform([(0, .20), (0, -.88)], base, length, angle)
    draw.line(vein, fill=(int(168 * brightness), int(180 * brightness), int(116 * brightness), 255),
              width=max(2, int(length * .014)))
    for t in (.13, .31, .49, .67):
        for sign in (-1, 1):
            side = .31 * math.sin((t + .10) * math.pi) * sign
            branch = transform([(0, .08 - t), (side, -.06 - t)], base, length, angle)
            draw.line(branch, fill=(int(151 * brightness), int(170 * brightness), int(106 * brightness), 255),
                      width=max(1, int(length * .007)))


def branch_spray(species: str, seed: int):
    rng = random.Random(seed)
    image = Image.new("RGBA", (SIZE, SIZE), (128, 151, 96, 0))
    draw = ImageDraw.Draw(image)
    draw.line([(470, 927), (505, 641), (513, 362), (558, 115)], fill=(100, 107, 64, 255), width=12)
    if species == "hemlock":
        # Flat sprays of needles, with several horizontal branchlets rather than one cone.
        for level in range(8):
            y = 228 + level * 82
            reach = 148 + math.sin(level / 7 * math.pi) * 180
            for side in (-1, 1):
                endpoint = (512 + side * reach, y + 115)
                draw.line([(512, y), endpoint], fill=(96, 112, 73, 255), width=8)
                for i in range(17):
                    t = (i + .5) / 17
                    x, yy = 512 + side * reach * t, y + 115 * t
                    length = rng.uniform(31, 56) * (1 - .35 * t)
                    for needle_side in (-1, 1):
                        end = (x + side * 12 + needle_side * 14, yy + needle_side * length)
                        shade = rng.uniform(.88, 1.12)
                        draw.line([(x, yy), end], fill=(int(101 * shade), int(138 * shade), int(105 * shade), 255), width=8)
        draw.line([(558, 115), (579, 64)], fill=(132, 162, 119, 255), width=8)
    else:
        for level in range(6):
            y = 265 + level * 103
            for side in (-1, 1):
                x = 514 + rng.uniform(-12, 13)
                tip = (x + side * rng.uniform(118, 190), y + rng.uniform(17, 42))
                draw.line([(x, y + 63), tip], fill=(104, 113, 67, 255), width=6)
                length = rng.uniform(174, 224) * (.84 if level == 5 else 1)
                angle = side * rng.uniform(.66, 1.12)
                draw_leaf(draw, species, tip, length, angle, rng)
        draw_leaf(draw, species, (555, 189), 206, .05, rng)
        draw_leaf(draw, species, (498, 507), 182, -.12, rng)
    return image.resize((512, 512), Image.Resampling.LANCZOS)


def birch_bark():
    rng = random.Random(28102026)
    image = Image.new("RGBA", (512, 512), (190, 191, 173, 255))
    draw = ImageDraw.Draw(image)
    for _ in range(370):
        x, y = rng.randrange(512), rng.randrange(512)
        width, height = rng.randrange(3, 52), rng.randrange(1, 6)
        value = rng.randrange(91, 161)
        draw.rounded_rectangle((x, y, x + width, y + height), radius=height / 2,
                                fill=(value, int(value * 1.02), int(value * .92), 255))
    for _ in range(130):
        x, y = rng.randrange(512), rng.randrange(512)
        draw.line((x, y, x + rng.randrange(12, 90), y + rng.randrange(-3, 4)),
                   fill=(212, 209, 188, 255), width=2)
    return image


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--preview", type=Path)
    args = parser.parse_args()
    DESTINATION.mkdir(parents=True, exist_ok=True)
    previews = []
    for index, species in enumerate(("oak", "maple", "beech", "birch", "hemlock")):
        image = branch_spray(species, 22102026 + index * 937)
        image.save(DESTINATION / f"{species}.png", optimize=True)
        histogram = image.getchannel("A").histogram()
        coverage = sum(histogram[128:]) / (image.width * image.height)
        assert .08 < coverage < .65
        assert histogram[0] > 0 and histogram[255] > 0
        print(f"{species}: 512x512 RGBA, cutout coverage {coverage:.1%}")
        previews.append((species, image))
    birch_bark().save(DESTINATION / "birch_bark.png", optimize=True)
    if args.preview:
        sheet = Image.new("RGB", (5 * 256, 282), (63, 67, 60))
        draw = ImageDraw.Draw(sheet)
        for index, (name, image) in enumerate(previews):
            x = index * 256
            draw.text((x + 12, 8), name, fill=(232, 231, 216))
            sheet.paste(image.resize((256, 256), Image.Resampling.LANCZOS), (x, 26),
                        image.resize((256, 256), Image.Resampling.LANCZOS).getchannel("A"))
        args.preview.parent.mkdir(parents=True, exist_ok=True)
        sheet.save(args.preview)


if __name__ == "__main__":
    main()
