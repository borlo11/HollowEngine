"""Draw the in-world Ash Valley town map from the actual authored TownPlan.

Original vector artwork, rendered to an opaque 1400x1000 RGBA/sRGB albedo.
The plan uses one metric scale on both axes; +Z is north/up. No downloaded art
or font is distributed. Building footprints and roads are parsed and checked
against the current C++ plan, so this cannot silently ship a stale street grid.
"""

from dataclasses import dataclass
import math
from pathlib import Path
import re

from PIL import Image, ImageDraw, ImageFont


ROOT = Path(__file__).resolve().parents[1]
DESTINATION = ROOT / "Assets/Textures/AshValley/Streetscape/town_map.png"
SIZE = (1400, 1000)
CREAM = (231, 225, 197)
PAPER = (218, 217, 184)
INK = (39, 65, 50)
QUIET = (95, 112, 84)
LAWN = (180, 192, 150)
ROAD = (110, 113, 96)
BUILDING = (160, 122, 89)
WATER = (103, 153, 146)
RED = (155, 55, 40)
SCALE = 5.0
PLOT_LEFT, PLOT_TOP = 116.0, 148.0
YOU_ARE_HERE = (-5.2, -9.0)


@dataclass
class Building:
    name: str
    kind: str
    position: tuple
    size: tuple
    yaw: float


def numbers(source):
    return tuple(float(part.strip().removesuffix("f")) for part in source.split(","))


def read_plan():
    cpp = (ROOT / "Game/TownPlan.cpp").read_text(encoding="utf-8")
    header = (ROOT / "Game/TownPlan.h").read_text(encoding="utf-8")
    bounds = numbers(re.search(r"kPlayableArea\{([^}]+)\}", header).group(1))
    if bounds != (-60, 60, -38, 118):
        raise ValueError("Review map scale/layout after changing the playable area")
    building_source = cpp.split("kBuildings{{", 1)[1].split("}};", 1)[0]
    building_matches = re.findall(
        r'\{"([^"]+)",\s*BuildingKind::(\w+),\s*\{([^}]+)\},\s*'
        r'\{([^}]+)\},\s*([^,]+),\s*\d+\}', building_source)
    yaws = {"0": 0.0, "kPi": math.pi, "kPi/2": math.pi/2, "-kPi/2": -math.pi/2}
    buildings = [Building(name, kind, numbers(position), numbers(size), yaws[yaw.strip()])
                 for name, kind, position, size, yaw in building_matches]
    road_source = cpp.split("kRoads{{", 1)[1].split("}};", 1)[0]
    road_matches = re.findall(r"\{\{([^{}]+)\},\{([^{}]+)\},([^{}]+)\}", road_source)
    roads = [(numbers(start), numbers(end), float(width.strip().removesuffix("f")))
             for start, end, width in road_matches]
    if len(buildings) != 27 or len(roads) != 5:
        raise ValueError(f"Review map after plan changes: {len(buildings)} buildings / {len(roads)} roads")
    if buildings[-1].name != "Ash Valley Community Hall" or buildings[-1].position != (0, 0, 103):
        raise ValueError("Review Community Hall map marker after changing its site")
    if roads[0] != ((-56, 0, -14), (56, 0, -14), 7.0):
        raise ValueError("Review Main Street map marker after changing its alignment")
    for building in buildings:
        if not (-60 <= building.position[0] <= 60 and -38 <= building.position[2] <= 118):
            raise ValueError("Building center is outside the mapped playable area")
    return buildings, roads


def font(size, bold=True):
    path = Path("C:/Windows/Fonts") / ("arialbd.ttf" if bold else "arial.ttf")
    if not path.is_file():
        raise FileNotFoundError(f"Expected local font: {path}")
    return ImageFont.truetype(str(path), size)


def point(x, z):
    return PLOT_LEFT+(x+60)*SCALE, PLOT_TOP+(118-z)*SCALE


def text(draw, location, value, size, fill=INK, bold=True, anchor="la"):
    draw.text(location, value, font=font(size, bold), fill=fill, anchor=anchor)


def dashed(draw, points, fill, width=3, dash=10, gap=7):
    distance = 0.0
    for start, end in zip(points, points[1:]):
        length = math.hypot(end[0]-start[0], end[1]-start[1])
        if length == 0:
            continue
        position = 0.0
        while position < length:
            phase = distance % (dash+gap)
            step = min((dash if phase < dash else dash+gap)-phase, length-position)
            if phase < dash:
                a = (start[0]+(end[0]-start[0])*position/length,
                     start[1]+(end[1]-start[1])*position/length)
                b = (start[0]+(end[0]-start[0])*(position+step)/length,
                     start[1]+(end[1]-start[1])*(position+step)/length)
                draw.line((a, b), fill=fill, width=width)
            position += step
            distance += step


def rotated_label(image, value, center, size=23):
    face = font(size)
    bbox = face.getbbox(value)
    label = Image.new("RGBA", (bbox[2]-bbox[0]+12, size+10), (0, 0, 0, 0))
    ImageDraw.Draw(label).text((6, 3-bbox[1]), value, font=face, fill=CREAM)
    label = label.rotate(90, expand=True)
    image.alpha_composite(label, (int(center[0]-label.width/2), int(center[1]-label.height/2)))


def smooth(low, high, value):
    t = max(0.0, min(1.0, (value-low)/(high-low)))
    return t*t*(3-2*t)


def river_center(x):
    # Matches landscape::RiverCenter, including the restrained outer meander.
    return (16+.18*math.sin(x*math.pi/34)
            + smooth(58, 120, abs(x))*(-26*math.sin((abs(x)-58)/40)))


def badge(draw, x, z, label):
    px, py = point(x, z)
    draw.ellipse((px-16, py-16, px+16, py+16), fill=INK, outline=CREAM, width=3)
    text(draw, (px, py), str(label), 20, fill=CREAM, anchor="mm")


def build_map():
    buildings, roads = read_plan()
    image = Image.new("RGBA", SIZE, CREAM+(255,))
    draw = ImageDraw.Draw(image)
    draw.rectangle((19, 19, 1380, 980), outline=INK, width=5)
    text(draw, (56, 36), "ASH VALLEY", 57)
    text(draw, (1350, 58), "TOWN & RIVER WALKS", 29, anchor="ra")
    draw.line((54, 109, 1345, 109), fill=INK, width=3)

    # Uniform metric plan: 120 x 156m -> 600 x 780px; a narrow context border
    # shows the creek continuing rather than falsely ending at the town bounds.
    draw.rounded_rectangle((53, 130, 778, 946), radius=16, fill=LAWN, outline=QUIET, width=2)
    draw.rectangle((PLOT_LEFT, PLOT_TOP, PLOT_LEFT+600, PLOT_TOP+780), outline=(144, 163, 122), width=2)
    # Light topographic scallops at the boundary remain cartographic context,
    # never extra roads, subdivisions or named places.
    for inset in (8, 17, 27):
        draw.arc((67-inset, 170, 168+inset, 336), 70, 290, fill=(162, 178, 136), width=2)
        draw.arc((678-inset, 777, 763+inset, 920), -90, 90, fill=(162, 178, 136), width=2)

    creek = [point(x, river_center(x)) for x in range(-72, 73)]
    draw.line(creek, fill=(196, 199, 161), width=39, joint="curve")
    draw.line(creek, fill=WATER, width=26, joint="curve")
    draw.line([(x, y-6) for x, y in creek], fill=(122, 168, 157), width=3, joint="curve")

    # The road grid comes directly from TownPlan, including widths and ends.
    for start, end, width in roads:
        a, b = point(start[0], start[2]), point(end[0], end[2])
        draw.line((a, b), fill=(223, 220, 192), width=round(width*SCALE)+8)
        draw.line((a, b), fill=ROAD, width=round(width*SCALE))

    # Existing service trail and three actual crossings. The trail is a path,
    # not an additional car road. Every bridge is centered at the real Z=16.
    trail = [point(.36*math.sin(z*.073)+.10*math.sin(z*.21), z) for z in range(-14, 77)]
    dashed(draw, trail, (132, 125, 93), width=5, dash=8, gap=5)
    for x in (-34, 0, 34):
        a, b = point(x-2.8 if x else x-1.9, 20.2), point(x+2.8 if x else x+1.9, 11.8)
        draw.rectangle((a[0], a[1], b[0], b[1]), fill=(158, 132, 90), outline=INK, width=2)
        for z in (13, 15, 17, 19):
            p0, p1 = point(x-2.5 if x else x-1.6, z), point(x+2.5 if x else x+1.6, z)
            draw.line((p0, p1), fill=(204, 184, 139), width=2)

    for building in buildings:
        x, _, z = building.position
        width, _, depth = building.size
        sine, cosine = math.sin(building.yaw), math.cos(building.yaw)
        polygon = [point(x+cosine*lx+sine*lz, z-sine*lx+cosine*lz)
                   for lx, lz in [(-width/2, -depth/2), (width/2, -depth/2),
                                  (width/2, depth/2), (-width/2, depth/2)]]
        color = (170, 148, 107) if building.kind == "House" else BUILDING
        if building.kind == "Civic":
            color = (95, 124, 92)
        draw.polygon(polygon, fill=color, outline=(87, 99, 69), width=2)
    # Three legacy landmarks are shown from their actual ValleyScenery sites.
    # Their unobtrusive symbols preserve the central route's existing identity.
    for x, z, width, depth in ((6, 1.8, 6.8, 5.5), (-6.9, 33.8, 7.5, 5.7), (5.5, 64.5, 3.8, 3.8)):
        a, b = point(x-width/2, z+depth/2), point(x+width/2, z-depth/2)
        draw.rectangle((a[0], a[1], b[0], b[1]), fill=(170, 148, 107), outline=QUIET, width=2)

    # The deliberately selected bank walk is below the creek, away from the
    # vehicle bridges. Its label does not imply a new separate named road.
    bank_path = [point(x, 10.5) for x in range(-29, 30)]
    dashed(draw, bank_path, (222, 220, 178), width=4, dash=9, gap=6)
    text(draw, point(0, 6.7), "RIVERSIDE WALK", 18, anchor="mm")
    text(draw, point(0, 23.6), "HOLLOW CREEK", 20, anchor="mm")
    text(draw, point(0, -14), "MAIN STREET", 23, fill=CREAM, anchor="mm")
    rotated_label(image, "RIVERBEND", point(-34, 36.5), 22)
    rotated_label(image, "CEDAR LANE", point(34, 36.5), 22)
    draw = ImageDraw.Draw(image)
    for x, z, number in ((-44, -2.5, 1), (-26, -2.5, 2), (-15, -2.5, 3), (0, 103, 4)):
        badge(draw, x, z, number)

    px, py = point(*YOU_ARE_HERE)
    draw.ellipse((px-14, py-14, px+14, py+14), fill=CREAM)
    draw.ellipse((px-10, py-10, px+10, py+10), fill=RED)
    draw.ellipse((px-3, py-3, px+3, py+3), fill=CREAM)
    draw.line((px+14, py, px+35, py), fill=RED, width=3)
    draw.rounded_rectangle((px+35, py-13, px+226, py+13), radius=4, fill=CREAM)
    text(draw, (px+47, py), "YOU ARE HERE", 21, fill=RED, anchor="lm")

    # Quiet map scale: 20m uses the same 100px as every other feature.
    draw.line((155, 933, 255, 933), fill=INK, width=4)
    for x in (155, 205, 255):
        draw.line((x, 927, x, 937), fill=INK, width=3)
    text(draw, (205, 911), "20 m", 19, anchor="mm")

    # Right panel gives readable context at a natural viewing distance.
    text(draw, (827, 147), "FIND YOUR WAY", 34)
    draw.line((827, 195, 1335, 195), fill=(159, 168, 131), width=2)
    draw.polygon([(1295, 216), (1278, 264), (1295, 252), (1312, 264)], fill=INK)
    text(draw, (1295, 285), "N", 24, anchor="mm")
    text(draw, (827, 221), "YOU ARE HERE", 27, fill=RED)
    text(draw, (827, 257), "Main Street map board", 24, bold=False)

    text(draw, (827, 320), "MAIN STREET", 27)
    text(draw, (827, 355), "Shops & public services", 23, bold=False)
    text(draw, (827, 404), "RIVERBEND / CEDAR LANE", 25)
    text(draw, (827, 439), "Homes north of the creek", 23, bold=False)
    text(draw, (827, 474), "Cross at either road bridge", 23, bold=False)
    text(draw, (827, 523), "RIVERSIDE WALK", 27)
    text(draw, (827, 558), "South bank & covered bridge", 23, bold=False)

    for row, (number, label) in enumerate(((1, "General Store"), (2, "Hollow Creek Diner"),
                                          (3, "Post Office"), (4, "Community Hall"))):
        y = 630+row*47
        draw.ellipse((827, y-1, 858, y+30), fill=INK)
        text(draw, (842, y+15), str(number), 19, fill=CREAM, anchor="mm")
        text(draw, (873, y+1), label, 25)

    draw.line((827, 840, 1335, 840), fill=(159, 168, 131), width=2)
    draw.line((827, 867, 875, 867), fill=ROAD, width=10)
    text(draw, (891, 854), "Roads", 22, bold=False)
    draw.rectangle((1087, 857, 1114, 879), fill=BUILDING, outline=QUIET, width=1)
    text(draw, (1130, 854), "Buildings", 22, bold=False)
    draw.rectangle((827, 902, 875, 923), fill=LAWN, outline=QUIET, width=1)
    text(draw, (891, 899), "Green space", 22, bold=False)
    draw.line((1087, 913, 1114, 913), fill=WATER, width=12)
    text(draw, (1130, 899), "Creek", 22, bold=False)
    return image


def main():
    image = build_map()
    if image.size != SIZE or image.mode != "RGBA" or image.getextrema()[3] != (255, 255):
        raise ValueError("Town map must remain opaque 1400x1000 RGBA")
    # Assert anchors in pixel space as an independent guard against axis flips.
    if not (point(0, 103)[1] < point(0, 16)[1] < point(0, -14)[1]):
        raise ValueError("Map north must follow world +Z")
    if abs(math.dist(point(0, 0), point(20, 0)) - math.dist(point(0, 0), point(0, 20))) > 1e-8:
        raise ValueError("Map scale must remain metric and uniform")
    DESTINATION.parent.mkdir(parents=True, exist_ok=True)
    image.save(DESTINATION, optimize=True)
    print(f"Mapped 27 authored buildings, 5 roads, 3 legacy landmarks and 3 bridges -> {DESTINATION}")


if __name__ == "__main__":
    main()
