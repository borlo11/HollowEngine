"""Build Ash Valley's original, contemporary ranger noticeboard in Blender.

Run with Blender 5.x, without opening or changing the user's Blender session:
  blender --background --factory-startup --python Tools/Blender/generate_ranger_noticeboard.py

No downloads, add-ons or fonts are required. OBJ is exported with +Y up; Hollow's
OBJ importer flips its Z axis. In the game, the sign reads from -Z and its base
is on Y=0. Source/preview are saved under ArtSource/AshValley.
"""

from pathlib import Path
import math
import sys

import bpy
import bmesh
from mathutils import Vector


ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "Tools"))
from validate_ash_obj_assets import finalize_export

ASSETS = ROOT / "Assets" / "Models" / "AshValley"
SOURCE = ROOT / "ArtSource" / "AshValley"
ASSETS.mkdir(parents=True, exist_ok=True)
SOURCE.mkdir(parents=True, exist_ok=True)

bpy.ops.object.select_all(action="SELECT")
bpy.ops.object.delete(use_global=False)


def material(name, rgb):
    result = bpy.data.materials.new(name)
    result.diffuse_color = (*rgb, 1.0)
    result.use_nodes = True
    shader = result.node_tree.nodes.get("Principled BSDF")
    shader.inputs["Base Color"].default_value = (*rgb, 1.0)
    shader.inputs["Roughness"].default_value = 0.86
    return result


timber = material("weathered_pressure_treated_timber", (0.40, 0.33, 0.24))
timber_light = material("sun_bleached_timber", (0.47, 0.40, 0.30))
groove = material("recessed_wood_grain", (0.24, 0.20, 0.15))
green = material("ranger_forest_green", (0.125, 0.21, 0.165))
green_light = material("faded_green_board", (0.15, 0.235, 0.18))
cream = material("cream_enamel_lettering", (0.88, 0.84, 0.70))
roof_mat = material("aged_galvanized_roof", (0.24, 0.27, 0.26))
metal = material("dark_steel_bolts", (0.14, 0.16, 0.15))


def point(x, y, z):
    """Game left-handed Y-up -> Blender Z-up, accounting for OBJ import Z flip."""
    return (x, z, y)


def cube(name, center, size, mat, bevel=0.0):
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=point(*center))
    obj = bpy.context.object
    obj.name = name
    obj.dimensions = (size[0], size[2], size[1])
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    obj.data.materials.append(mat)
    if bevel:
        modifier = obj.modifiers.new("softened_weathered_edges", "BEVEL")
        modifier.width = bevel
        modifier.segments = 1
        bpy.ops.object.modifier_apply(modifier=modifier.name)
    return obj


# Modern roadside construction: bolted square posts and painted horizontal boards.
for side, x in (("left", -1.08), ("right", 1.08)):
    cube(f"{side}_timber_post", (x, 1.30, 0.04), (0.16, 2.60, 0.18), timber, 0.009)
    for ordinal, offset in enumerate((-0.044, 0.009, 0.048)):
        cube(f"{side}_post_grain_{ordinal}", (x + offset, 1.26, -0.052),
             (0.003, 2.38 - ordinal * 0.13, 0.001), groove)

cube("rear_crossbrace_low", (0, 1.02, 0.12), (2.44, 0.10, 0.10), timber, 0.006)
cube("rear_crossbrace_high", (0, 2.35, 0.12), (2.44, 0.10, 0.10), timber, 0.006)
for board in range(6):
    cube(f"painted_noticeboard_plank_{board + 1}", (0, 1.075 + board * 0.232, -0.035),
         (2.38, 0.230, 0.12), green_light if board in (1, 4) else green, 0.002)
for x in (-1.215, 1.215):
    cube("noticeboard_side_frame", (x, 1.66, -0.028), (0.065, 1.43, 0.15), timber_light, 0.004)
for y in (0.93, 2.39):
    cube("noticeboard_horizontal_frame", (0, y, -0.028), (2.49, 0.06, 0.15), timber_light, 0.004)

# Shallow gabled sheet-metal cover, including real thickness at eaves and ridge.
roof_vertices = [point(x, y, z) for x in (-1.45, 1.45)
                 for y, z in ((2.49, -0.42), (2.73, 0), (2.49, 0.42),
                              (2.53, -0.42), (2.77, 0), (2.53, 0.42))]
roof_faces = [(0, 1, 4, 3), (1, 2, 5, 4), (6, 9, 10, 7), (7, 10, 11, 8),
              (0, 3, 9, 6), (3, 4, 10, 9), (4, 5, 11, 10), (5, 2, 8, 11),
              (2, 1, 7, 8), (1, 0, 6, 7)]
roof_mesh = bpy.data.meshes.new("pitched_metal_cover_mesh")
roof_mesh.from_pydata(roof_vertices, [], roof_faces)
roof_mesh.update()
roof_object = bpy.data.objects.new("pitched_galvanized_rain_cover", roof_mesh)
bpy.context.collection.objects.link(roof_object)
roof_object.data.materials.append(roof_mat)
bm = bmesh.new()
bm.from_mesh(roof_mesh)
bmesh.ops.recalc_face_normals(bm, faces=list(bm.faces))
bm.to_mesh(roof_mesh)
bm.free()


def text(name, body, y, height):
    curve = bpy.data.curves.new(name, "FONT")
    curve.body = body
    curve.align_x = "CENTER"
    curve.size = height
    curve.extrude = 0.0025
    curve.resolution_u = 3
    curve.space_character = 1.05
    obj = bpy.data.objects.new(name, curve)
    bpy.context.collection.objects.link(obj)
    obj.location = point(0, y, -0.101)
    obj.rotation_euler = (math.pi / 2, 0, 0)
    obj.data.materials.append(cream)
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.convert(target="MESH")
    obj.select_set(False)


text("raised_ASH_VALLEY_letters", "ASH VALLEY", 2.04, 0.30)
text("raised_RANGER_OUTPOST_letters", "RANGER OUTPOST", 1.72, 0.185)
text("raised_WEST_VIRGINIA_letters", "WEST VIRGINIA", 1.43, 0.14)
text("raised_ROUTE_19_letters", "ROUTE 19", 1.12, 0.18)
for y in (1.64, 1.35):
    cube("cream_divider", (0, y, -0.102), (1.87, 0.006, 0.005), cream)

for x in (-1.08, 1.08):
    for y in (1.075, 2.235):
        bpy.ops.mesh.primitive_cylinder_add(vertices=8, radius=0.017, depth=0.015,
                                            location=point(x, y, -0.105),
                                            rotation=(math.pi / 2, 0, 0))
        obj = bpy.context.object
        obj.name = "visible_octagonal_fixing_bolt"
        obj.data.materials.append(metal)

# Recalculate all geometry and triangulate before export so game import is unambiguous.
bpy.ops.object.select_all(action="DESELECT")
triangles = 0
for obj in bpy.context.scene.objects:
    if obj.type != "MESH":
        continue
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    bmesh.ops.recalc_face_normals(bm, faces=list(bm.faces))
    bmesh.ops.triangulate(bm, faces=list(bm.faces))
    bm.to_mesh(obj.data)
    bm.free()
    triangles += len(obj.data.polygons)
    obj.select_set(True)
if triangles > 20000:
    raise RuntimeError(f"Noticeboard exceeds 20,000 triangle budget: {triangles}")

bpy.ops.wm.obj_export(filepath=str(ASSETS / "ranger_noticeboard.obj"),
                      export_selected_objects=True, forward_axis="NEGATIVE_Z", up_axis="Y",
                      export_materials=True, export_normals=True, export_uv=True,
                      export_triangulated_mesh=True, apply_modifiers=True,
                      path_mode="RELATIVE")
# Custom roof/text mesh sections need explicit UVs; validate serialized float
# precision too, using the same zero-area contract as Hollow's OBJ importer.
triangles = finalize_export(ASSETS / "ranger_noticeboard.obj")["after"]["valid_triangles"]
# Hollow currently imports diffuse color only; omit unsupported highlight/IOR fields
# instead of filling the game log with exporter metadata it cannot use.
mtl_path = ASSETS / "ranger_noticeboard.mtl"
mtl_lines = [line for line in mtl_path.read_text(encoding="utf-8").splitlines()
             if line.startswith(("newmtl ", "Kd "))]
mtl_path.write_text("# Ash Valley original Blender asset; diffuse materials for Hollow Engine.\n"
                    + "\n".join(mtl_lines) + "\n", encoding="utf-8")

# A reproducible studio preview also verifies text direction, model scale and silhouette.
scene = bpy.context.scene
scene.render.engine = "CYCLES"
scene.cycles.device = "CPU"
scene.cycles.samples = 16
scene.render.resolution_x = 720
scene.render.resolution_y = 720
scene.render.resolution_percentage = 100
scene.world.color = (0.17, 0.18, 0.19)
scene.render.image_settings.file_format = "PNG"
scene.render.filepath = str(SOURCE / "ranger_noticeboard-preview.png")
scene.view_settings.view_transform = "Standard"

camera_data = bpy.data.cameras.new("Noticeboard_Preview_Camera")
camera = bpy.data.objects.new("Noticeboard_Preview_Camera", camera_data)
scene.collection.objects.link(camera)
camera.location = (3.7, -6.6, 3.0)
direction = Vector((0, 0, 1.40)) - camera.location
camera.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()
camera_data.type = "ORTHO"
camera_data.ortho_scale = 3.6
scene.camera = camera
for name, location, energy, size in (("large_front_softbox", (-3, -5, 6), 650, 5),
                                     ("roof_rim_softbox", (3, 2, 5), 450, 4)):
    light_data = bpy.data.lights.new(name, "AREA")
    light_data.energy = energy
    light_data.shape = "DISK"
    light_data.size = size
    light = bpy.data.objects.new(name, light_data)
    scene.collection.objects.link(light)
    light.location = location
    light.rotation_euler = (Vector((0, 0, 1.3)) - light.location).to_track_quat("-Z", "Y").to_euler()

scene["ash_valley_asset"] = "Contemporary West Virginia ranger noticeboard, original asset"
scene["game_axes"] = "Hollow game: +Y up, base Y=0, readable face -Z"
scene["triangle_count"] = triangles
scene["rebuild_script"] = "Tools/Blender/generate_ranger_noticeboard.py"
bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=str(SOURCE / "ranger_noticeboard.blend"))
bpy.ops.render.render(write_still=True)
print(f"ASH_VALLEY_NOTICEBOARD: {triangles} triangles; source and OBJ exported; face game -Z")
