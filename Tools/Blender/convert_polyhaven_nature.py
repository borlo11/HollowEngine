"""Export Poly Haven nature assets (Fern 02, Rock Moss Set 01, Leaves Forest Ground) for Hollow.

Run on a copy-free, read-only open of the original .blend (nothing is saved):

  blender --background --factory-startup --disable-autoexec "D:/Andrea/Pacchetto Modelli/fern_02_4k.blend" \
      --python Tools/Blender/convert_polyhaven_nature.py -- --asset fern \
      --models Assets/Models/AshValley/polyhaven_nature --dump build/polyhaven-dump --report build/polyhaven-fern.json

--asset fern   exports fern_02_a..d, each with LOD0 (authored) and two collapse-decimated LODs.
--asset rocks  exports rock_moss_set_01_rock01..06 the same way.
--asset leaves exports no geometry (the .blend is a material preview).

Every object is written in its own space: rotation and scale applied, translation removed, so the
authored origin (ground contact; rocks are modelled partly below it) becomes the model origin.
The MTL keeps Hollow's subset (newmtl, Kd); the game binds the texture set by material name.
Each material image is recorded in the report; EXR images (normal/roughness) are also dumped as
float32 .npy arrays (top row first) for Tools/prepare_polyhaven_textures.py, because the engine
and Pillow read neither EXR nor Blender's float buffers directly.
"""
import argparse
import hashlib
import json
import sys
from pathlib import Path

import bpy
import numpy as np
from mathutils import Vector

ASSETS = {
    "fern": {"prefix": "fern_02_", "material": "pv_fern_02", "lods": (1.0, 0.4, 0.15)},
    "rocks": {"prefix": "rock_moss_set_01_rock", "material": "pv_rock_moss_set_01", "lods": (1.0, 0.3, 0.08)},
    "leaves": {"prefix": None, "material": None, "lods": ()},
}


def parse_arguments():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--asset", required=True, choices=sorted(ASSETS))
    parser.add_argument("--models", type=Path)
    parser.add_argument("--dump", required=True, type=Path)
    parser.add_argument("--report", required=True, type=Path)
    return parser.parse_args(argv)


def sha256(path):
    digest = hashlib.sha256()
    with open(path, "rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest().upper()


def export_obj(obj, path, material_name):
    for other in bpy.context.view_layer.objects:
        other.select_set(False)
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    wanted = {"filepath": str(path), "export_selected_objects": True, "export_uv": True, "export_normals": True,
              "export_colors": False, "export_materials": True, "export_triangulated_mesh": True,
              "forward_axis": "NEGATIVE_Z", "up_axis": "Y", "apply_modifiers": True, "path_mode": "STRIP",
              "export_object_groups": False, "export_material_groups": False, "export_vertex_groups": False,
              "export_smooth_groups": False, "global_scale": 1.0}
    available = set(bpy.ops.wm.obj_export.get_rna_type().properties.keys())
    result = bpy.ops.wm.obj_export(**{k: v for k, v in wanted.items() if k in available})
    if result != {"FINISHED"}:
        raise RuntimeError(f"OBJ export failed for {path}: {result}")
    path.with_suffix(".mtl").write_text(
        "# Poly Haven asset converted by Tools/Blender/convert_polyhaven_nature.py; Hollow MTL subset.\n"
        f"newmtl {material_name}\nKd 1.000000 1.000000 1.000000\n", encoding="utf-8", newline="\n")


def evaluated_stats(obj):
    depsgraph = bpy.context.evaluated_depsgraph_get()
    evaluated = obj.evaluated_get(depsgraph)
    mesh = evaluated.to_mesh()
    try:
        triangles = sum(len(p.vertices) - 2 for p in mesh.polygons)
        points = [obj.matrix_world @ v.co for v in mesh.vertices]
        lo = [min(p[i] for p in points) for i in range(3)]
        hi = [max(p[i] for p in points) for i in range(3)]
        return triangles, lo, hi
    finally:
        evaluated.to_mesh_clear()


def dump_images(materials, dump_dir):
    records = []
    dump_dir.mkdir(parents=True, exist_ok=True)
    for material in materials:
        for node in material.node_tree.nodes:
            if node.type != "TEX_IMAGE" or node.image is None:
                continue
            image = node.image
            source = Path(bpy.path.abspath(image.filepath)).resolve()
            sockets = sorted({f"{link.to_node.type}:{link.to_socket.name}" for link in material.node_tree.links
                              if link.from_node == node})
            record = {"material": material.name, "image": image.name, "file": str(source),
                      "sha256": sha256(source), "colorspace": image.colorspace_settings.name,
                      "size": list(image.size), "links": sockets}
            if source.suffix.lower() == ".exr":
                width, height = image.size
                pixels = np.empty(width * height * 4, dtype=np.float32)
                image.pixels.foreach_get(pixels)
                # Blender stores rows bottom-up; the dump is top row first like PNG/JPEG.
                array = pixels.reshape(height, width, 4)[::-1].copy()
                target = dump_dir / (source.stem + ".npy")
                np.save(target, array)
                record["npy"] = str(target.resolve())
            records.append(record)
    return records


def main():
    args = parse_arguments()
    config = ASSETS[args.asset]
    blend = Path(bpy.data.filepath).resolve()
    before = sha256(blend)
    report = {"asset": args.asset, "blend": str(blend), "blend_sha256": before,
              "blender": bpy.app.version_string, "models": []}
    used_materials = set()
    if config["prefix"]:
        models = args.models.resolve()
        models.mkdir(parents=True, exist_ok=True)
        material = bpy.data.materials.new(config["material"])
        sources = sorted((o for o in bpy.data.objects if o.type == "MESH" and o.name.startswith(config["prefix"])),
                         key=lambda o: o.name)
        if not sources:
            raise RuntimeError(f"no mesh named {config['prefix']}* in {blend}")
        for source in sources:
            if source.parent is not None or len(source.data.materials) != 1 or not source.data.uv_layers:
                raise RuntimeError(f"{source.name}: expected an unparented mesh with one material and a UV map")
            used_materials.add(source.data.materials[0])
            stem = source.name.replace("rock_moss_set_01_", "rock_moss_")
            for level, ratio in enumerate(config["lods"]):
                copy = source.copy()
                copy.data = source.data.copy()
                copy.name = f"{stem}_lod{level}"
                bpy.context.scene.collection.objects.link(copy)
                rotation_scale = source.matrix_world.copy()
                rotation_scale.translation = Vector((0, 0, 0))
                copy.matrix_world = rotation_scale
                copy.data.materials.clear()
                copy.data.materials.append(material)
                copy.data.uv_layers.active_index = 0
                if ratio < 1.0:
                    decimate = copy.modifiers.new("hollow_lod", "DECIMATE")
                    decimate.decimate_type = "COLLAPSE"
                    decimate.ratio = ratio
                    decimate.use_collapse_triangulate = True
                bpy.context.view_layer.update()
                triangles, lo, hi = evaluated_stats(copy)
                path = models / f"{stem}_lod{level}.obj"
                export_obj(copy, path, config["material"])
                report["models"].append({"source_object": source.name, "file": path.name, "lod": level,
                                         "decimate_ratio": ratio, "triangles": triangles,
                                         "bounds_min_blender_z_up": lo, "bounds_max_blender_z_up": hi})
                bpy.data.objects.remove(copy)
    else:
        used_materials.update(m for m in bpy.data.materials if m.use_nodes and m.users)
    report["images"] = dump_images(sorted(used_materials, key=lambda m: m.name), args.dump.resolve())
    if sha256(blend) != before:
        raise RuntimeError("source .blend changed during export")
    report["source_unchanged"] = True
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"Poly Haven {args.asset}: {len(report['models'])} OBJ files, {len(report['images'])} images recorded")


if __name__ == "__main__":
    main()
