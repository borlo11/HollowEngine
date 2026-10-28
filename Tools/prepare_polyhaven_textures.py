"""Build Hollow PNG textures from the Poly Haven nature sources recorded by
Tools/Blender/convert_polyhaven_nature.py (fern, rocks and leaves reports).

  python -I Tools/prepare_polyhaven_textures.py --reports build/polyhaven-*.json \
      --output Assets/Textures/AshValley/PolyHaven --report build/polyhaven-textures.json

Outputs (sRGB colour, linear data; normal maps keep Poly Haven's OpenGL "nor_gl" convention,
green = +V up, which is the engine's convention):

  fern_02.png                       diffuse + the separate alpha mask as the cutout channel
  fern_02_normal.png                tangent-space normal
  rock_moss_set_01.png              diffuse
  rock_moss_set_01_normal.png       tangent-space normal
  leaves_forest_ground.png          diffuse + displacement in alpha (height blend: the forest-floor
                                    layer keeps the leaves standing highest where it thins out)
  leaves_forest_ground_normal.png   tangent-space normal

Sources are only read (JPEG/PNG directly, EXR through the .npy dumps of the Blender step).
Normal maps are resampled as vectors and renormalized. Every source is hashed again here.
"""
import argparse
import hashlib
import json
from pathlib import Path

import numpy as np
from PIL import Image

Image.MAX_IMAGE_PIXELS = None


def sha256(path: Path) -> str:
    return hashlib.sha256(Path(path).read_bytes()).hexdigest().upper()


def find(records, material, link_prefix, suffix=None):
    matches = [r for r in records if r["material"] == material and any(l.startswith(link_prefix) for l in r["links"])
               and (suffix is None or r["file"].lower().endswith(suffix))]
    if len(matches) != 1:
        raise RuntimeError(f"expected one {link_prefix} image for {material}, found {[m['file'] for m in matches]}")
    record = matches[0]
    if sha256(Path(record["file"])) != record["sha256"]:
        raise RuntimeError(f"{record['file']} changed since the Blender export")
    return record


def color(record, size, mode="RGB"):
    image = Image.open(record["file"]).convert(mode)
    return image.resize((size, size), Image.LANCZOS) if image.width != size else image


def normal(record, size):
    data = np.load(record["npy"])[..., :3].astype(np.float32) * 2.0 - 1.0
    # Texels outside the UV islands hold a constant grey in the EXR (decoded about (-.57,-.57,-.57)):
    # a tangent-space normal never points into the surface, so make those texels flat, so lower
    # mip levels do not tilt the island borders.
    source_length = np.linalg.norm(data, axis=-1)
    data[(source_length < 0.5) | (source_length > 1.5) | (data[..., 2] < 0.0)] = (0.0, 0.0, 1.0)
    channels = []
    for c in range(3):
        plane = Image.fromarray(np.ascontiguousarray(data[..., c]), mode="F")
        channels.append(np.asarray(plane.resize((size, size), Image.LANCZOS) if plane.width != size else plane))
    vectors = np.stack(channels, axis=-1)
    length = np.linalg.norm(vectors, axis=-1, keepdims=True)
    vectors = np.where(length > 1e-6, vectors / np.maximum(length, 1e-6), np.array([0, 0, 1], np.float32))
    return Image.fromarray(np.clip(np.rint((vectors * 0.5 + 0.5) * 255), 0, 255).astype(np.uint8), mode="RGB")


def height_alpha(record, size):
    """Displacement -> alpha in [0.25, 1]: robust 1st..99th percentile range, floor keeps full cover."""
    raw = np.asarray(Image.open(record["file"])).astype(np.float32)
    low, high = np.percentile(raw, [1, 99])
    # Pillow's "F" mode is float32; np.percentile returns float64 and would promote the array.
    unit = np.clip((raw - low) / max(high - low, 1.0), 0.0, 1.0).astype(np.float32)
    plane = np.asarray(Image.fromarray(unit, mode="F").resize((size, size), Image.LANCZOS))
    alpha = np.clip(np.rint((0.25 + 0.75 * np.clip(plane, 0.0, 1.0)) * 255), 0, 255).astype(np.uint8)
    return Image.fromarray(alpha, mode="L")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--reports", type=Path, nargs="+", required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--report", type=Path, required=True)
    args = parser.parse_args()
    records = [record for path in args.reports for record in json.loads(path.read_text())["images"]]
    out = args.output
    out.mkdir(parents=True, exist_ok=True)
    written = {}

    def save(image, name, sources):
        target = out / name
        image.save(target, format="PNG", optimize=True)
        written[name] = {"size": list(image.size), "mode": image.mode, "sha256": sha256(target),
                         "sources": [{"file": s["file"], "sha256": s["sha256"]} for s in sources]}
        print(f"{name}: {image.size} {image.mode}")

    diffuse = find(records, "fern_02", "BSDF_PRINCIPLED:Base Color")
    mask = find(records, "fern_02", "BSDF_PRINCIPLED:Alpha")
    fern = color(diffuse, 2048)
    fern.putalpha(color(mask, 2048, "L"))
    save(fern, "fern_02.png", [diffuse, mask])
    source = find(records, "fern_02", "NORMAL_MAP:Color")
    save(normal(source, 1024), "fern_02_normal.png", [source])

    source = find(records, "rock_moss_set_01", "BSDF_PRINCIPLED:Base Color")
    save(color(source, 2048), "rock_moss_set_01.png", [source])
    source = find(records, "rock_moss_set_01", "NORMAL_MAP:Color")
    save(normal(source, 2048), "rock_moss_set_01_normal.png", [source])

    diffuse = find(records, "leaves_forest_ground", "BSDF_PRINCIPLED:Base Color")
    height = find(records, "leaves_forest_ground", "DISPLACEMENT:Height")
    ground = color(diffuse, 2048)
    ground.putalpha(height_alpha(height, 2048))
    save(ground, "leaves_forest_ground.png", [diffuse, height])
    source = find(records, "leaves_forest_ground", "NORMAL_MAP:Color")
    save(normal(source, 1024), "leaves_forest_ground_normal.png", [source])

    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(written, indent=2) + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
