"""Convert the external Sketchfab Maple pack (GLB) into Hollow's forest-pilot OBJ layout.

Run with Blender's own Python, in the background and without user startup files:

  blender --background --factory-startup --disable-autoexec \
      --python Tools/Blender/convert_external_maple.py -- \
      --source "D:/Andrea/Pacchetto Modelli/maple_trees_pack_lowpoly_game_ready_lods.glb" \
      --output Assets/Models/AshValley/external_maple_pilot --report build/external-maple-conversion.json

The GLB is only read. For each selected tree (variant a = Acer_large_2, b = Acer_medium_2) the
LOD0..LOD2 node pairs (Bark_Mat and Cluster_Mat meshes) are copied, placed so that the trunk root
of LOD0 sits at the origin with the height on +Y (every LOD of a variant shares that one offset,
so the LODs stay registered), their materials renamed fp_maple_bark / fp_maple_leaves, and
exported as triangulated OBJ with the first UV map and the authored normals. The MTL keeps only
the subset Hollow imports (newmtl, Kd); the textures are bound by name in the game and extracted
by Tools/extract_external_maple_textures.py. The pack has no vertex colors (no COLOR_0).
"""
import argparse
import hashlib
import json
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector

# The pilot grove is a woodland edge with trees 6-9 m apart (Game/ForestPilot.h). The pack's
# upright silhouettes fit it: Acer_large_2 (24.1 m, crown 0.79/0.64 of its height) and
# Acer_medium_2 (13.5 m, 0.73/0.71). Acer_large_1 and Acer_medium_1 are open-grown shapes
# (0.95/0.90 and 0.92/0.84) whose crowns reach through the neighbouring trees.
VARIANTS = {"a": "Acer_large_2", "b": "Acer_medium_2"}
LODS = (0, 1, 2)
ROOT_BAND = 0.25  # metres above the lowest bark vertex that belong to the trunk root ring


def parse_arguments():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--report", required=True, type=Path)
    return parser.parse_args(argv)


def sha256(path):
    digest = hashlib.sha256()
    with open(path, "rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest().upper()


def only_mesh(prefix):
    matches = [o for o in bpy.data.objects if o.type == "MESH" and o.name.startswith(prefix)]
    if len(matches) != 1:
        raise RuntimeError(f"expected exactly one mesh object named '{prefix}*', found {[o.name for o in matches]}")
    return matches[0]


def world_vertices(obj):
    matrix = obj.matrix_world
    return [matrix @ v.co for v in obj.data.vertices]


def trunk_root(bark):
    """Centre of the trunk's lowest ring and the ground height, in world space."""
    points = world_vertices(bark)
    ground = min(p.z for p in points)
    ring = [p for p in points if p.z <= ground + ROOT_BAND]
    xs = [p.x for p in ring]
    ys = [p.y for p in ring]
    return Vector(((min(xs) + max(xs)) * 0.5, (min(ys) + max(ys)) * 0.5, ground)), len(ring)


def obj_export(filepath, collection_objects):
    for obj in bpy.context.view_layer.objects:
        obj.select_set(False)
    for obj in collection_objects:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = collection_objects[0]
    wanted = {
        "filepath": str(filepath), "export_selected_objects": True, "export_uv": True,
        "export_normals": True, "export_colors": False, "export_materials": True,
        "export_triangulated_mesh": True, "forward_axis": "NEGATIVE_Z", "up_axis": "Y",
        "apply_modifiers": True, "path_mode": "STRIP", "export_object_groups": False,
        "export_material_groups": False, "export_vertex_groups": False, "export_smooth_groups": False,
        "global_scale": 1.0,
    }
    available = set(bpy.ops.wm.obj_export.get_rna_type().properties.keys())
    missing = [key for key in ("filepath", "export_selected_objects", "export_uv", "export_normals",
                               "export_triangulated_mesh", "forward_axis", "up_axis") if key not in available]
    if missing:
        raise RuntimeError(f"OBJ exporter lacks required options {missing}")
    result = bpy.ops.wm.obj_export(**{k: v for k, v in wanted.items() if k in available})
    if result != {"FINISHED"}:
        raise RuntimeError(f"OBJ export failed for {filepath}: {result}")


def write_mtl(path):
    # Hollow's MTL subset: one stable name per surface; the game binds the texture set by name.
    path.write_text("# External Maple (Sketchfab pack) converted by Tools/Blender/convert_external_maple.py\n"
                    "# Hollow MTL subset; textures are bound by material name in Game/ForestPilotScenery.cpp.\n"
                    "newmtl fp_maple_bark\nKd 1.000000 1.000000 1.000000\n\n"
                    "newmtl fp_maple_leaves\nKd 1.000000 1.000000 1.000000\n", encoding="utf-8", newline="\n")


def main():
    args = parse_arguments()
    source = args.source.resolve()
    before = sha256(source)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    result = bpy.ops.import_scene.gltf(filepath=str(source))
    if result != {"FINISHED"}:
        raise RuntimeError(f"glTF import failed: {result}")
    bpy.context.view_layer.update()

    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    bark_material = bpy.data.materials.new("fp_maple_bark")
    leaf_material = bpy.data.materials.new("fp_maple_leaves")
    export_collection = bpy.data.collections.new("hollow_external_maple_export")
    bpy.context.scene.collection.children.link(export_collection)

    report = {"source": str(source), "source_sha256": before, "blender": bpy.app.version_string,
              "variants": {}}
    for variant, tree in VARIANTS.items():
        bark0 = only_mesh(f"{tree}_LOD0_Bark_Mat")
        lod0 = bark0.parent
        root, ring = trunk_root(bark0)
        offset = root - lod0.matrix_world.translation  # root relative to the LOD node
        entry = {"tree": tree, "root_relative_to_lod_node": list(offset), "root_ring_vertices": ring, "lods": []}
        for level in LODS:
            bark = only_mesh(f"{tree}_LOD{level}_Bark_Mat")
            leaves = only_mesh(f"{tree}_LOD{level}_Cluster_Mat")
            node = bark.parent
            if leaves.parent != node:
                raise RuntimeError(f"{tree} LOD{level}: bark and cluster meshes have different parents")
            # LOD nodes of one tree differ only by a translation, so one root offset registers them.
            shift = Matrix.Translation(-(node.matrix_world.translation + offset))
            copies = []
            for source_object, material, part, glb_material in ((bark, bark_material, "bark", "Bark_Mat"),
                                                                 (leaves, leaf_material, "leaves", "Cluster_Mat")):
                if len(source_object.data.materials) != 1:
                    raise RuntimeError(f"{source_object.name}: expected one material slot")
                # The extracted texture set (Tools/extract_external_maple_textures.py) is the one
                # of these two shared GLB materials.
                if source_object.data.materials[0].name != glb_material:
                    raise RuntimeError(f"{source_object.name}: material {source_object.data.materials[0].name}, expected {glb_material}")
                if len(source_object.data.uv_layers) == 0:
                    raise RuntimeError(f"{source_object.name}: no UV map")
                if source_object.data.color_attributes:
                    raise RuntimeError(f"{source_object.name}: unexpected color attributes; update the converter")
                copy = source_object.copy()
                copy.data = source_object.data.copy()
                copy.name = f"maple_{variant}_lod{level}_{part}"
                world = source_object.matrix_world.copy()
                copy.parent = None
                copy.matrix_world = shift @ world
                copy.data.materials.clear()
                copy.data.materials.append(material)
                copy.data.uv_layers.active_index = 0
                export_collection.objects.link(copy)
                copies.append(copy)
            bpy.context.view_layer.update()
            points = [p for obj in copies for p in world_vertices(obj)]
            bounds_min = [min(p[i] for p in points) for i in range(3)]
            bounds_max = [max(p[i] for p in points) for i in range(3)]
            path = output / f"maple_{variant}_lod{level}.obj"
            obj_export(path, copies)
            write_mtl(path.with_suffix(".mtl"))
            entry["lods"].append({"file": path.name, "bark_vertices": len(copies[0].data.vertices),
                                  "leaf_vertices": len(copies[1].data.vertices),
                                  "bounds_min_blender_z_up": bounds_min, "bounds_max_blender_z_up": bounds_max})
            for copy in copies:
                export_collection.objects.unlink(copy)
        report["variants"][variant] = entry
    after = sha256(source)
    if after != before:
        raise RuntimeError("source GLB changed during conversion")
    report["source_unchanged"] = True
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print("External Maple conversion complete:", output)


if __name__ == "__main__":
    main()
