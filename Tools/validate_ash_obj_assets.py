"""Audit authored Ash Valley OBJ exports without Blender or third-party libraries.

The optional --repair step is an export finalizer, not a renderer workaround:
it removes only triangles that Hollow's ObjParser would already reject and adds
metric planar coordinates only to corners with no UV. Position/normal records,
existing UV values, material assignments, object names and valid face ordering
are retained. Original files are never replaced unless --repair is explicit.

The Blender generators call finalize_export for these same authored assets so a
fresh export cannot reintroduce the warnings. CTest independently checks them
through the production ObjParser/MtlParser rather than trusting this auditor.
"""

from __future__ import annotations

import argparse
from collections import Counter
import hashlib
import json
import math
from pathlib import Path
import struct


ROOT = Path(__file__).resolve().parents[1]
ASSET_ROOT = ROOT / "Assets" / "Models" / "AshValley"
AUTHORED_ASSETS = (
    "ranger_noticeboard.obj",
    "town_props/pickup_truck.obj",
    "town_props/fuel_pump.obj",
    "town_props/diner_sign.obj",
    "architecture_props/postal_mailbox.obj",
)
MIN_EDGE_ANGLE_SINE = 1.0e-10  # Production ObjParser.cpp contract.


def float32(value: str | float) -> float:
    """Match positions as parsed into the engine's float vertices."""
    result = struct.unpack("f", struct.pack("f", float(value)))[0]
    if not math.isfinite(result):
        raise ValueError("non-finite OBJ component")
    return result


def resolve(value: str, count: int) -> int:
    index = int(value)
    index = index - 1 if index > 0 else count + index
    if not 0 <= index < count:
        raise ValueError(f"OBJ index {value} outside {count} entries")
    return index


def triangle_geometry(positions: list[tuple[float, ...]]) -> tuple[bool, tuple[float, ...]]:
    a, b, c = positions
    edge1 = tuple(y - x for x, y in zip(a, b))
    edge2 = tuple(y - x for x, y in zip(a, c))
    cross = (edge1[1] * edge2[2] - edge1[2] * edge2[1],
             edge1[2] * edge2[0] - edge1[0] * edge2[2],
             edge1[0] * edge2[1] - edge1[1] * edge2[0])
    cross_length = math.sqrt(sum(x * x for x in cross))
    edge_product = math.sqrt(sum(x * x for x in edge1)) * math.sqrt(sum(x * x for x in edge2))
    valid = cross_length > MIN_EDGE_ANGLE_SINE * edge_product
    return valid, cross


def metric_uv(position: tuple[float, ...], normal: tuple[float, ...]) -> tuple[float, float]:
    # Convert OBJ to the engine's Y-up / front -Z convention, as the generators do.
    x, y, z = position[0], position[1], -position[2]
    nx, ny, nz = normal[0], normal[1], -normal[2]
    if abs(ny) >= abs(nx) and abs(ny) >= abs(nz):
        return x, -z
    if abs(nz) >= abs(nx):
        return (x if nz < 0 else -x), -y
    return (-z if nx < 0 else z), -y


def record_digest(lines: list[str], prefix: str) -> str:
    return hashlib.sha256("\n".join(x for x in lines if x.startswith(prefix)).encode("utf-8")).hexdigest()


def inspect_export(path: Path) -> tuple[dict, list[str]]:
    lines = path.read_text(encoding="utf-8").splitlines()
    positions: list[tuple[float, ...]] = []
    normals: list[tuple[float, ...]] = []
    uv_count = 0
    faces: dict[int, dict] = {}
    object_name, material_name = "", ""
    counters: Counter = Counter()
    degenerate_objects: Counter = Counter()
    missing_uv_objects: Counter = Counter()
    materials: Counter = Counter()
    geometry_digest = hashlib.sha256()
    for line_index, line in enumerate(lines):
        tokens = line.split()
        if not tokens or tokens[0].startswith("#"):
            continue
        keyword = tokens[0]
        counters[keyword] += 1
        if keyword == "v":
            positions.append(tuple(float32(x) for x in tokens[1:4]))
        elif keyword == "vn":
            normals.append(tuple(float32(x) for x in tokens[1:4]))
        elif keyword == "vt":
            tuple(float32(x) for x in tokens[1:])
            uv_count += 1
        elif keyword == "o":
            object_name = " ".join(tokens[1:])
        elif keyword == "usemtl":
            material_name = " ".join(tokens[1:])
        elif keyword == "f":
            if len(tokens) != 4:
                raise ValueError(f"{path}:{line_index + 1}: expected an already triangulated export")
            corners = [x.split("/") for x in tokens[1:]]
            corner_positions = [positions[resolve(x[0], len(positions))] for x in corners]
            valid, normal = triangle_geometry(corner_positions)
            old_uv_indices = [resolve(x[1], uv_count) if len(x) > 1 and x[1] else None for x in corners]
            for corner in corners:
                if len(corner) < 3 or not corner[2]:
                    raise ValueError(f"{path}:{line_index + 1}: missing authored normal")
            faces[line_index] = {"valid": valid, "corners": corners, "uv": old_uv_indices,
                                 "positions": corner_positions, "normal": normal}
            if not valid:
                degenerate_objects[object_name] += 1
                continue
            materials[material_name] += 1
            missing_uv_objects[object_name] += sum(x is None for x in old_uv_indices)
            # The UV repair must not change any visible triangle, normal or material.
            payload = [object_name, material_name, corner_positions,
                       [normals[resolve(x[2], len(normals))] for x in corners]]
            geometry_digest.update(json.dumps(payload, separators=(",", ":")).encode("utf-8"))
    if not positions or not faces:
        raise ValueError(f"{path}: empty OBJ export")
    stats = {
        "asset": path.as_posix(),
        "sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
        "positions": len(positions), "normals": len(normals), "texcoords": uv_count,
        "objects": counters["o"], "faces": counters["f"],
        "valid_triangles": sum(materials.values()),
        "degenerate_triangles": sum(degenerate_objects.values()),
        "missing_uv_corners": sum(missing_uv_objects.values()),
        "degenerate_objects": dict(degenerate_objects),
        "missing_uv_objects": {k: v for k, v in missing_uv_objects.items() if v},
        "triangles_by_material": dict(materials),
        "bounds_min_obj": [min(v[i] for v in positions) for i in range(3)],
        "bounds_max_obj": [max(v[i] for v in positions) for i in range(3)],
        "visible_geometry_sha256": geometry_digest.hexdigest(),
        "position_records_sha256": record_digest(lines, "v "),
        "normal_records_sha256": record_digest(lines, "vn "),
        "uv_records_sha256": record_digest(lines, "vt "),
    }
    # Keep original declaration order; remap UV references only when newly inserted
    # coordinates shift subsequent original vt indices. No original UV is changed.
    rewritten: list[str] = []
    uv_remap: list[int] = []
    actual_uv_count = 0
    for line_index, line in enumerate(lines):
        if line.startswith("vt "):
            actual_uv_count += 1
            uv_remap.append(actual_uv_count)
        face = faces.get(line_index)
        if face is None:
            rewritten.append(line)
            continue
        if not face["valid"]:
            continue
        references = []
        for corner, old_uv, position in zip(face["corners"], face["uv"], face["positions"]):
            if old_uv is None:
                u, v = metric_uv(position, face["normal"])
                rewritten.append(f"vt {u:.9g} {v:.9g}")
                actual_uv_count += 1
                new_uv = actual_uv_count
            else:
                new_uv = uv_remap[old_uv]
            references.append(f"{corner[0]}/{new_uv}/{corner[2]}")
        rewritten.append("f " + " ".join(references))
    return stats, rewritten


def finalize_export(path: Path | str) -> dict:
    """Repair an explicit exported OBJ, then prove all visible geometry survived."""
    path = Path(path)
    before, rewritten = inspect_export(path)
    if before["degenerate_triangles"] or before["missing_uv_corners"]:
        path.write_text("\n".join(rewritten) + "\n", encoding="utf-8", newline="\n")
    after, _ = inspect_export(path)
    for key in ("positions", "normals", "objects", "valid_triangles", "triangles_by_material",
                "bounds_min_obj", "bounds_max_obj", "visible_geometry_sha256",
                "position_records_sha256", "normal_records_sha256"):
        if before[key] != after[key]:
            raise RuntimeError(f"{path}: export finalizer changed {key}")
    if after["degenerate_triangles"] or after["missing_uv_corners"]:
        raise RuntimeError(f"{path}: export finalizer did not resolve every warning")
    return {"before": before, "after": after}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("assets", type=Path, nargs="*", help="explicit OBJ paths; default: five audited game assets")
    parser.add_argument("--repair", action="store_true", help="finalize explicit OBJ exports, preserving visible geometry")
    parser.add_argument("--json", type=Path, help="optional detailed audit report")
    args = parser.parse_args()
    paths = args.assets or [ASSET_ROOT / name for name in AUTHORED_ASSETS]
    reports = [finalize_export(path) if args.repair else inspect_export(path)[0] for path in paths]
    if args.json:
        args.json.parent.mkdir(parents=True, exist_ok=True)
        args.json.write_text(json.dumps(reports, indent=2) + "\n", encoding="utf-8")
    for report in reports:
        stats = report["after"] if args.repair else report
        print(f"{Path(stats['asset']).name}: {stats['valid_triangles']} visible triangles; "
              f"{stats['degenerate_triangles']} degenerate; {stats['missing_uv_corners']} missing UV corners")
    return int(any((r["after"] if args.repair else r)[key]
                   for r in reports for key in ("degenerate_triangles", "missing_uv_corners")))


if __name__ == "__main__":
    raise SystemExit(main())
