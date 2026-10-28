"""Build original Ash Valley sign and shop-window artwork, without downloaded art.

Run from any directory with Pillow. The Windows Arial fonts are baked into pixels;
no font files are copied or distributed. Every output is opaque RGBA/sRGB albedo.
Geometry clips the stop-sign corners, so the material needs no alpha blending.
"""

from pathlib import Path
from PIL import Image, ImageDraw, ImageFont


ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT / "Assets/Textures/AshValley/Streetscape"
FONT_DIR = Path("C:/Windows/Fonts")


def font(size: int, bold: bool = True):
    path = FONT_DIR / ("arialbd.ttf" if bold else "arial.ttf")
    if not path.is_file():
        raise FileNotFoundError(f"Expected local font for reproducible artwork: {path}")
    return ImageFont.truetype(str(path), size)


def centered(draw, text, box, fill, max_size, bold=True):
    x0, y0, x1, y1 = box
    size = max_size
    while size > 8:
        face = font(size, bold)
        bounds = draw.textbbox((0, 0), text, font=face)
        if bounds[2] - bounds[0] <= x1 - x0 and bounds[3] - bounds[1] <= y1 - y0:
            break
        size -= 1
    draw.text(((x0+x1)/2, (y0+y1)/2), text, font=face, fill=fill, anchor="mm")


def save(name, image):
    OUTPUT.mkdir(parents=True, exist_ok=True)
    image.convert("RGBA").save(OUTPUT / f"{name}.png", optimize=True)


def octagon(size, scale=1.0):
    c = .20710678118
    return [(size * (.5 + x * scale), size * (.5 + y * scale)) for x, y in
            [(-c, -.5), (c, -.5), (.5, -c), (.5, c),
             (c, .5), (-c, .5), (-.5, c), (-.5, -c)]]


def stop_sign():
    size = 768
    image = Image.new("RGB", (size, size), (142, 149, 139))
    draw = ImageDraw.Draw(image)
    draw.polygon(octagon(size), fill=(221, 218, 199))
    draw.polygon(octagon(size, .928), fill=(151, 37, 31))
    draw.polygon(octagon(size, .911), outline=(174, 45, 35), width=4)
    centered(draw, "STOP", (74, 218, 694, 537), (239, 234, 211), 229)
    for y in (112, 656):
        draw.ellipse((379, y-4, 387, y+4), fill=(173, 170, 154))
    # A handful of small edge chips, concentrated where the enamel wears.
    for x, y, width in [(288, 28, 12), (569, 87, 9), (31, 326, 8), (456, 740, 16)]:
        draw.line((x, y, x+width, y+2), fill=(182, 174, 153), width=2)
    save("stop", image)


def speed_sign():
    image = Image.new("RGB", (512, 640), (221, 219, 201))
    draw = ImageDraw.Draw(image)
    draw.rounded_rectangle((13, 13, 498, 626), radius=24, outline=(46, 49, 44), width=11)
    centered(draw, "SPEED", (42, 55, 470, 158), (38, 42, 37), 100)
    centered(draw, "LIMIT", (42, 161, 470, 263), (38, 42, 37), 100)
    centered(draw, "25", (50, 282, 462, 584), (38, 42, 37), 292)
    for y in (34, 605):
        draw.ellipse((252, y-3, 258, y+3), fill=(125, 127, 113))
    save("speed_limit_25", image)


def street_sign(name, label):
    image = Image.new("RGB", (1024, 256), (35, 69, 56))
    draw = ImageDraw.Draw(image)
    draw.rounded_rectangle((10, 10, 1013, 245), radius=17, outline=(217, 219, 190), width=6)
    draw.line((27, 232, 993, 232), fill=(26, 55, 45), width=3)
    centered(draw, label, (40, 37, 983, 215), (232, 231, 202), 138)
    for x in (27, 997):
        draw.ellipse((x-3, 125, x+3, 131), fill=(154, 163, 141))
    save(name, image)


def riverwalk_sign():
    image = Image.new("RGB", (768, 512), (49, 77, 62))
    draw = ImageDraw.Draw(image)
    draw.rounded_rectangle((13, 13, 754, 498), radius=20, outline=(224, 217, 182), width=8)
    centered(draw, "RIVERWALK", (36, 42, 732, 190), (232, 226, 194), 108)
    # Simple directional arrow, not an externally sourced icon.
    draw.polygon([(228, 283), (464, 283), (464, 236), (578, 332),
                  (464, 428), (464, 381), (228, 381)], fill=(222, 216, 181))
    save("riverwalk", image)


def shop_window(name, title, subline, icon):
    image = Image.new("RGB", (1024, 640), (38, 61, 62))
    draw = ImageDraw.Draw(image)
    # Dark interior, restrained diagonal glass reflection, lettered glass inset.
    draw.polygon([(75, 0), (139, 0), (615, 640), (541, 640)], fill=(45, 69, 69))
    draw.polygon([(161, 0), (177, 0), (653, 640), (633, 640)], fill=(42, 65, 65))
    cream = (223, 213, 173)
    muted = (179, 184, 159)
    draw.rounded_rectangle((34, 28, 989, 611), radius=13, outline=(138, 156, 140), width=4)
    draw.line((86, 202, 938, 202), fill=(123, 145, 128), width=3)
    draw.line((86, 435, 938, 435), fill=(123, 145, 128), width=3)
    centered(draw, title, (63, 57, 961, 181), cream, 123)
    centered(draw, subline, (91, 458, 933, 523), muted, 57)
    centered(draw, "OPEN", (307, 541, 717, 591), cream, 44)
    if icon == "cup":
        draw.rounded_rectangle((422, 267, 580, 369), radius=14, outline=cream, width=7)
        draw.arc((549, 275, 626, 351), -90, 90, fill=cream, width=7)
        draw.line((399, 387, 614, 387), fill=cream, width=6)
        for x in (465, 506, 547):
            draw.arc((x-11, 224, x+11, 274), 90, 270, fill=muted, width=4)
    elif icon == "envelope":
        draw.rounded_rectangle((392, 256, 632, 394), radius=7, outline=cream, width=7)
        draw.line((396, 262, 512, 340, 628, 262), fill=cream, width=7)
        draw.line((396, 388, 469, 326), fill=muted, width=4)
        draw.line((628, 388, 555, 326), fill=muted, width=4)
    else:
        # Paired hand tools make the general store recognizable at a glance.
        draw.line((438, 390, 563, 264), fill=cream, width=24)
        draw.ellipse((538, 232, 604, 298), outline=cream, width=15)
        draw.polygon([(563, 229), (600, 225), (608, 255), (583, 263)], fill=(38, 61, 62))
        draw.line((569, 390, 455, 276), fill=muted, width=19)
        draw.polygon([(414, 257), (459, 235), (491, 266), (471, 282)], fill=muted)
    save(name, image)


def main():
    stop_sign()
    speed_sign()
    for name, label in [("main_street", "MAIN STREET"), ("riverbend", "RIVERBEND"),
                        ("cedar_lane", "CEDAR LANE")]:
        street_sign(name, label)
    riverwalk_sign()
    shop_window("window_hardware", "HARDWARE", "TOOLS & HOUSEHOLD", "tools")
    shop_window("window_coffee", "COFFEE", "FRESH COFFEE & PIE", "cup")
    shop_window("window_post_office", "POST OFFICE", "MAIL & PARCELS", "envelope")
    print(f"Wrote 9 original RGBA sign/window textures to {OUTPUT}")


if __name__ == "__main__":
    main()
