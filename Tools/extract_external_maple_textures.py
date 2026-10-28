"""Extract the External Maple texture set from the Sketchfab Maple pack GLB (read-only).

The GLB embeds its images in buffer views; the OBJ/MTL conversion cannot carry them, so the game
binds them by material name (Game/ForestPilotScenery.cpp). This script selects the images through
the glTF material table (Bark_Mat, Cluster_Mat: baseColorTexture and normalTexture), never by
image index, and writes PNGs the engine's WIC loader accepts:

  maple_bark.png          base color, sRGB, resized to --bark-size
  maple_bark_normal.png   tangent-space normal (OpenGL/glTF convention, green = +V up), linear
  maple_leaves.png        leaf cluster atlas RGBA; alpha is the cutout mask, kept at full size
  maple_leaves_normal.png cluster normal map, linear

Normal maps are resized as vectors and renormalized. The source GLB is hashed before and after.

  python -I Tools/extract_external_maple_textures.py --source PACK.glb \
      --output Assets/Textures/AshValley/ExternalMaple --report build/external-maple-textures.json
"""
import argparse
import hashlib
import io
import json
import struct
from pathlib import Path

import numpy as np
from PIL import Image


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest().upper()


def read_glb(path: Path):
    data = path.read_bytes()
    magic, version, _ = struct.unpack_from("<4sII", data, 0)
    if magic != b"glTF" or version != 2:
        raise RuntimeError(f"{path}: not a glTF 2.0 binary")
    json_length, json_type = struct.unpack_from("<I4s", data, 12)
    if json_type != b"JSON":
        raise RuntimeError(f"{path}: first chunk is not JSON")
    document = json.loads(data[20:20 + json_length])
    offset = 20 + json_length
    bin_length, bin_type = struct.unpack_from("<I4s", data, offset)
    if bin_type != b"BIN\x00":
        raise RuntimeError(f"{path}: second chunk is not BIN")
    return data, document, data[offset + 8: offset + 8 + bin_length]


def material_image(document, binary, material_name, slot):
    materials = [m for m in document["materials"] if m.get("name") == material_name]
    if len(materials) != 1:
        raise RuntimeError(f"expected one material '{material_name}', found {len(materials)}")
    material = materials[0]
    reference = material[slot] if slot == "normalTexture" else material["pbrMetallicRoughness"][slot]
    if reference.get("texCoord", 0) != 0:
        raise RuntimeError(f"{material_name}.{slot} uses a second UV set; the OBJ carries only TEXCOORD_0")
    image_index = document["textures"][reference["index"]]["source"]
    view = document["bufferViews"][document["images"][image_index]["bufferView"]]
    start = view.get("byteOffset", 0)
    blob = binary[start: start + view["byteLength"]]
    return Image.open(io.BytesIO(blob)), image_index, sha256(blob)


def resize_color(image: Image.Image, size: int) -> Image.Image:
    return image if image.width == size else image.resize((size, size), Image.LANCZOS)


def resize_normal(image: Image.Image, size: int) -> Image.Image:
    rgb = np.asarray(image.convert("RGB"), dtype=np.float32) / 255.0 * 2.0 - 1.0
    channels = []
    for c in range(3):
        plane = Image.fromarray(rgb[..., c], mode="F")
        channels.append(np.asarray(plane.resize((size, size), Image.LANCZOS) if image.width != size else plane))
    vectors = np.stack(channels, axis=-1)
    length = np.linalg.norm(vectors, axis=-1, keepdims=True)
    vectors = np.where(length > 1e-6, vectors / np.maximum(length, 1e-6), np.array([0.0, 0.0, 1.0], np.float32))
    encoded = np.clip(np.rint((vectors * 0.5 + 0.5) * 255.0), 0, 255).astype(np.uint8)
    return Image.fromarray(encoded, mode="RGB")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--report", type=Path, required=True)
    parser.add_argument("--bark-size", type=int, default=1024)
    parser.add_argument("--leaf-size", type=int, default=2048)
    parser.add_argument("--normal-size", type=int, default=1024)
    args = parser.parse_args()
    data, document, binary = read_glb(args.source)
    before = sha256(data)
    args.output.mkdir(parents=True, exist_ok=True)
    jobs = (
        ("maple_bark.png", "Bark_Mat", "baseColorTexture", "RGB", args.bark_size, False),
        ("maple_bark_normal.png", "Bark_Mat", "normalTexture", "RGB", args.normal_size, True),
        ("maple_leaves.png", "Cluster_Mat", "baseColorTexture", "RGBA", args.leaf_size, False),
        ("maple_leaves_normal.png", "Cluster_Mat", "normalTexture", "RGB", args.normal_size, True),
    )
    report = {"source": str(args.source), "source_sha256": before, "outputs": []}
    for name, material, slot, mode, size, normal in jobs:
        image, index, source_hash = material_image(document, binary, material, slot)
        if mode == "RGBA" and image.mode != "RGBA":
            raise RuntimeError(f"{material}.{slot}: expected an alpha channel for the cutout, got {image.mode}")
        converted = resize_normal(image, size) if normal else resize_color(image.convert(mode), size)
        target = args.output / name
        converted.save(target, format="PNG", optimize=True)
        entry = {"file": name, "material": material, "slot": slot, "image_index": index,
                 "source_image_sha256": source_hash, "source_size": list(image.size),
                 "size": list(converted.size), "mode": converted.mode, "sha256": sha256(target.read_bytes())}
        if mode == "RGBA":
            alpha = np.asarray(converted.getchannel("A"))
            entry["alpha_coverage_over_half"] = float((alpha > 127).mean())
        report["outputs"].append(entry)
        print(f"{name}: {material}.{slot} image {index} {image.size} -> {converted.size} {converted.mode}")
    if sha256(args.source.read_bytes()) != before:
        raise RuntimeError("source GLB changed while extracting textures")
    report["source_unchanged"] = True
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
