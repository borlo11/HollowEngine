"""Rebuild original Ash Valley main-street props with Blender 5.x.

Run: blender --background --factory-startup --python Tools/Blender/generate_town_props.py
No downloads/addons required. All objects are modeled in real meters, with their
base on game Y=0, front -Z. point() compensates for Hollow's OBJ loader Z flip.
Each prop is exported independently at the origin; the editable .blend displays
the five prop collections side by side. Diffuse-only MTL is intentional.
"""
from pathlib import Path
import json
import math
import sys

import bpy
import bmesh
from mathutils import Vector

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "Tools"))
from validate_ash_obj_assets import finalize_export

ASSETS = ROOT / "Assets" / "Models" / "AshValley" / "town_props"
SOURCE = ROOT / "ArtSource" / "AshValley"
ASSETS.mkdir(parents=True, exist_ok=True)
SOURCE.mkdir(parents=True, exist_ok=True)
bpy.ops.object.select_all(action="SELECT")
bpy.ops.object.delete(use_global=False)


def material(name, rgb, roughness=.8):
    mat = bpy.data.materials.new(name)
    mat.diffuse_color = (*rgb, 1)
    mat.use_nodes = True
    shader = mat.node_tree.nodes.get("Principled BSDF")
    shader.inputs["Base Color"].default_value = (*rgb, 1)
    shader.inputs["Roughness"].default_value = roughness
    return mat


paint = material("faded_oxblood_truck_enamel", (.32, .105, .08), .57)
paint_light = material("sun_faded_red_hood", (.38, .14, .105), .59)
red = material("gas_pump_red_enamel", (.46, .10, .075), .62)
cream = material("warm_cream_enamel", (.79, .77, .66), .66)
dark = material("charcoal_steel", (.095, .12, .115), .73)
rubber = material("worn_tire_rubber", (.055, .064, .060), .93)
glass = material("smoky_cool_vehicle_glass", (.14, .22, .235), .34)
metal = material("aged_brushed_galvanized_metal", (.42, .46, .44), .55)
rust = material("oxidized_fixings", (.27, .18, .115), .94)
light = material("warm_headlamp_glass", (.83, .79, .58), .38)
tail = material("red_tail_lamp", (.58, .075, .035), .42)
wood = material("weathered_warm_oak", (.38, .29, .18), .88)
wood_light = material("sun_bleached_oak", (.46, .36, .23), .86)
green = material("forest_green_steel", (.13, .205, .16), .78)
black = material("recessed_black_display", (.025, .042, .038), .72)

current = None
parts = {}


def point(x, y, z):
    return (x, z, y)


def register(obj, name, mat=None):
    obj.name = name
    if mat:
        obj.data.materials.append(mat)
    if current not in obj.users_collection:
        current.objects.link(obj)
    for old in list(obj.users_collection):
        if old != current:
            old.objects.unlink(obj)
    parts[current.name].append(obj)
    return obj


def begin(name):
    global current
    current = bpy.data.collections.new(name)
    bpy.context.scene.collection.children.link(current)
    parts[name] = []


def bevel(obj, width, segments=2):
    if width:
        bpy.context.view_layer.objects.active = obj
        mod = obj.modifiers.new("softened_manufactured_edges", "BEVEL")
        mod.width, mod.segments = width, segments
        bpy.ops.object.modifier_apply(modifier=mod.name)
    return obj


def box(name, center, size, mat, edge=.0, segments=2):
    bpy.ops.mesh.primitive_cube_add(size=1, location=point(*center))
    obj = register(bpy.context.object, name, mat)
    obj.dimensions = (size[0], size[2], size[1])
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    return bevel(obj, edge, segments)


def cylinder(name, center, radius, depth, mat, axis=(0, 1, 0), vertices=20, edge=0):
    bpy.ops.mesh.primitive_cylinder_add(vertices=vertices, radius=radius, depth=depth,
                                      location=point(*center))
    obj = register(bpy.context.object, name, mat)
    direction = Vector(point(*axis))
    obj.rotation_euler = direction.to_track_quat("Z", "Y").to_euler()
    return bevel(obj, edge)


def mesh(name, vertices, faces, mat, edge=0):
    data = bpy.data.meshes.new(name + "_mesh")
    data.from_pydata([point(*v) for v in vertices], [], faces)
    data.update()
    obj = bpy.data.objects.new(name, data)
    current.objects.link(obj)
    register(obj, name, mat)
    return bevel(obj, edge)


def panel(name, vertices, mat):
    obj = mesh(name, vertices, [tuple(range(len(vertices)))], mat)
    mod = obj.modifiers.new("real_panel_thickness", "SOLIDIFY")
    mod.thickness = .006
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.modifier_apply(modifier=mod.name)
    return obj


def text(name, body, center, size, mat, extrude=.002):
    curve = bpy.data.curves.new(name + "_letters", "FONT")
    curve.body, curve.size, curve.align_x = body, size, "CENTER"
    curve.extrude, curve.resolution_u = extrude, 2
    obj = bpy.data.objects.new(name, curve)
    current.objects.link(obj)
    register(obj, name, mat)
    obj.location = point(*center)
    obj.rotation_euler = (math.pi/2, 0, 0)
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.convert(target="MESH")
    return obj


def tube(name, points, radius, mat):
    curve = bpy.data.curves.new(name + "_curve", "CURVE")
    curve.dimensions, curve.resolution_u = "3D", 5
    curve.bevel_depth, curve.bevel_resolution = radius, 1
    spline = curve.splines.new("BEZIER")
    spline.bezier_points.add(len(points)-1)
    for p, co in zip(spline.bezier_points, points):
        p.co = point(*co)
        p.handle_left_type = p.handle_right_type = "AUTO"
    obj = bpy.data.objects.new(name, curve)
    current.objects.link(obj)
    register(obj, name, mat)
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.convert(target="MESH")
    return obj


begin("pickup_truck")
# Familiar short-cab rural work truck, with a visibly hollow cargo bed.
box("ladder_chassis", (0,.48,.1), (1.64,.19,4.68), dark, .035)
box("rounded_lower_truck_body", (0,.82,.03), (1.88,.48,4.86), paint, .115, 3)
box("hood", (0,1.14,-1.64), (1.81,.30,1.52), paint_light, .08, 3)
box("front_grille_recess", (0,.89,-2.431), (1.1,.27,.027), dark, .018)
for x in (-.43,-.28,-.14,0,.14,.28,.43):
    box("vertical_grille_vent", (x,.895,-2.452), (.031,.22,.025), metal, .006)
for x in (-.73,.73):
    box("rectangular_headlamp_surround", (x,1.015,-2.428), (.32,.24,.04), metal, .024)
    box("ribbed_headlamp", (x,1.025,-2.457), (.26,.17,.025), light, .014)
    for dx in (-.07,0,.07):
        box("headlight_glass_rib", (x+dx,1.025,-2.474), (.007,.154,.004), cream)
    box("front_amber_indicator", (x,.844,-2.447), (.22,.067,.018), rust, .008)
box("front_bumper", (0,.64,-2.49), (2.0,.17,.16), metal, .048, 3)
box("rear_bumper", (0,.61,2.48), (1.98,.15,.20), metal, .032)
box("front_blank_registration_plate", (0,.65,-2.578), (.32,.112,.012), cream, .008)
box("rear_blank_registration_plate", (0,.62,2.585), (.32,.112,.012), cream, .008)

cab_profile = [(-.99,1.04),(-.63,1.79),(-.43,1.92),(.56,1.92),(.79,1.73),(.88,1.04)]
cab_vertices = [(x,y,z) for x in (-.9,.9) for z,y in cab_profile]
cab_faces = [tuple(reversed(range(6))),tuple(range(6,12))]
cab_faces += [(i,(i+1)%6,(i+1)%6+6,i+6) for i in range(6)]
mesh("sloped_single_cab",cab_vertices,cab_faces,paint,.025)
panel("front_windshield",[(-.80,1.29,-.887),(.80,1.29,-.887),(.75,1.77,-.656),(-.75,1.77,-.656)],glass)
panel("rear_cab_window",[(-.69,1.29,.884),(-.69,1.72,.79),(.69,1.72,.79),(.69,1.29,.884)],glass)
for sign in (-1,1):
    x = sign*.907
    panel("side_cab_window",[(x,1.31,-.82),(x,1.77,-.595),(x,1.80,.45),(x,1.65,.687),(x,1.31,.75)],glass)
    box("truck_door_lower_panel",(sign*.948,1.075,-.04),(.023,.36,1.62),paint_light,.012)
    box("door_handle",(sign*.969,1.24,.54),(.036,.035,.17),metal,.012)
    box("rearview_mirror_arm",(sign*1.02,1.34,-.69),(.22,.03,.06),dark,.008)
    box("rearview_mirror",(sign*1.12,1.40,-.69),(.10,.17,.17),dark,.03)
    box("mirror_glass",(sign*1.12,1.40,-.592),(.068,.13,.009),metal,.008)
box("roof_highlight_seam",(0,1.924,.08),(1.60,.012,1.02),paint_light,.01)
box("cab_rear_rain_gutter",(0,1.84,.68),(1.85,.04,.05),metal,.009)
box("cargo_bed_floor",(0,1.03,1.66),(1.59,.095,1.55),paint,.012)
for x in (-.85,.85):
    box("open_bed_sidewall",(x,1.20,1.66),(.12,.36,1.60),paint,.025)
    box("bed_top_rail",(x,1.397,1.66),(.15,.038,1.63),paint_light,.014)
box("tailgate",(0,1.20,2.43),(1.78,.36,.105),paint,.025)
box("tailgate_recessed_panel",(0,1.20,2.489),(1.35,.19,.012),paint_light,.012)
box("tailgate_handle",(0,1.31,2.51),(.21,.047,.024),metal,.01)
for x in (-.86,.86):
    box("vertical_rear_lamp",(x,1.13,2.50),(.13,.29,.026),tail,.023)
    box("rear_reverse_light",(x,1.045,2.519),(.09,.06,.012),cream,.006)
for x in (-.58,-.29,0,.29,.58):
    box("pressed_bed_rib",(x,1.084,1.66),(.025,.014,1.40),paint_light,.004)
for z in (-1.61,1.57):
    cylinder("visible_axle",(0,.43,z),.065,1.94,dark,axis=(1,0,0),vertices=12)
    for sign in (-1,1):
        x=sign*.966
        bpy.ops.mesh.primitive_torus_add(major_segments=28, minor_segments=7,
             location=point(x,.43,z), major_radius=.323,minor_radius=.107,
             rotation=(0,math.pi/2,0))
        register(bpy.context.object,"rounded_all_terrain_tire",rubber)
        cylinder("wheel_rim",(sign*1.034,.43,z),.235,.115,metal,axis=(1,0,0),vertices=24,edge=.008)
        cylinder("wheel_hub",(sign*1.100,.43,z),.093,.035,dark,axis=(1,0,0),vertices=16,edge=.01)
        for angle_index in range(6):
            angle=angle_index*math.tau/6
            cylinder("wheel_lug",(sign*1.121,.43+math.sin(angle)*.13,z+math.cos(angle)*.13),
                     .017,.016,metal,axis=(1,0,0),vertices=6)
        for angle_index in range(20):
            angle=angle_index*math.tau/20
            tread=box("outer_tire_tread",(x,.43+math.sin(angle)*.419,z+math.cos(angle)*.419),
                      (.17,.080,.018),rubber)
            tread.rotation_euler.x = angle
for z in (-1.61,1.57):
    for sign in (-1,1):
        # Arched fender brow avoids the flat block silhouette above each wheel.
        tube("rounded_wheel_arch_trim",[(sign*.954,.83,z-.46),(sign*.974,1.01,z-.25),
             (sign*.977,1.06,z),(sign*.974,1.01,z+.25),(sign*.954,.83,z+.46)],.025,paint_light)

begin("fuel_pump")
box("concrete_island_base",(0,.065,0),(.84,.13,.65),metal,.05)
box("red_pump_pedestal",(0,.52,0),(.52,.85,.40),red,.065,3)
box("cream_pump_head",(0,1.35,0),(.70,.88,.44),cream,.075,3)
box("red_head_top_band",(0,1.73,0),(.69,.105,.44),red,.034)
box("digital_display_recess",(0,1.48,-.232),(.51,.22,.014),black,.012)
text("display_price", "3.49",(0,1.475,-.244),.108,cream,.001)
text("regular_grade", "REGULAR",(0,1.225,-.239),.085,dark,.001)
box("grade_button",(0,1.101,-.239),(.18,.09,.022),red,.012)
text("octane_grade", "87",(0,1.079,-.258),.065,cream,.001)
text("pump_brand", "VALLEY FUEL",(0,1.703,-.245),.071,cream,.001)
box("payment_panel",(-.19,1.12,-.244),(.10,.22,.016),dark,.009)
box("card_reader_slot",(-.19,1.155,-.256),(.075,.013,.011),metal,.004)
for side in (-1,1):
    tube("hanging_fuel_hose",[(side*.36,1.59,.03),(side*.49,1.39,.05),(side*.58,.65,.04),
          (side*.54,.31,-.04),(side*.44,.40,-.12),(side*.43,1.10,-.13)],.025,rubber)
    grip=box("black_fuel_nozzle",(side*.424,1.15,-.13),(.08,.22,.09),dark,.016)
    grip.rotation_euler.y = side*.3
    tube("metal_fuel_nozzle_spout",[(side*.425,1.24,-.13),(side*.40,1.34,-.10),
         (side*.34,1.37,-.06)],.017,metal)
box("kick_plate",(0,.20,-.211),(.42,.14,.022),dark,.012)

begin("bench")
for x in (-.65,.65):
    for z in (-.23,.24):
        box("cast_metal_bench_leg",(x,.22,z),(.065,.44,.065),green,.018)
        box("bench_foot",(x,.03,z),(.12,.06,.20),green,.013)
    box("seat_side_support",(x,.41,.01),(.075,.08,.63),green,.015)
    support=box("backrest_cast_upright",(x,.69,.275),(.065,.63,.065),green,.016)
    support.rotation_euler.x = -.13
    tube("curved_bench_armrest",[(x,.43,-.22),(x,.66,-.20),(x,.70,.05),(x,.66,.25)],.027,green)
for z in (-.21,-.07,.07,.21):
    box("individual_oak_seat_slat",(0,.475,z),(1.86,.075,.118),wood_light if z<0 else wood,.014)
for y in (.64,.785,.93):
    slat=box("individual_oak_backrest_slat",(0,y,.285+(y-.64)*.13),(1.86,.116,.06),wood,.012)
    slat.rotation_euler.x = -.13
    for x in (-.65,.65):
        cylinder("bench_backrest_bolt",(x,y,.246+(y-.64)*.13),.012,.012,metal,axis=(0,0,1),vertices=8)
box("under_seat_brace",(0,.24,.06),(1.34,.045,.045),green,.012)

begin("trash_bin")
cylinder("bin_heavy_base",(0,.045,0),.29,.09,green,vertices=28,edge=.012)
cylinder("inner_litter_container",(0,.43,0),.24,.76,dark,vertices=28)
for ordinal in range(24):
    angle=ordinal*math.tau/24
    rail=box("vertical_steel_bin_slat",(math.cos(angle)*.26,.445,math.sin(angle)*.26),
             (.035,.72,.027),green,.006,1)
    rail.rotation_euler.z = angle
for y in (.16,.72,.83):
    bpy.ops.mesh.primitive_torus_add(major_segments=28,minor_segments=6,
          major_radius=.267,minor_radius=.022,location=point(0,y,0))
    register(bpy.context.object,"rolled_bin_ring",green)
cylinder("domed_bin_lid_base",(0,.85,0),.30,.06,green,vertices=28,edge=.015)
# A real aperture is built from torus rings, leaving the dark bin cavity visible.
bpy.ops.mesh.primitive_torus_add(major_segments=28,minor_segments=8,
    major_radius=.205,minor_radius=.075,location=point(0,.89,0))
register(bpy.context.object,"rounded_open_litter_rim",green)

begin("diner_sign")
for x in (-.64,.64):
    box("sign_concrete_foot",(x,.07,0),(.40,.14,.38),metal,.024)
    box("sign_steel_pylon",(x,1.75,.04),(.095,3.50,.095),green,.018)
box("rounded_cream_diner_sign",(0,3.35,-.01),(2.72,1.19,.18),cream,.19,4)
box("rounded_green_inset",(0,3.35,-.111),(2.56,1.03,.027),green,.16,4)
text("ash_valley_raised_sign_letters", "ASH VALLEY",(0,3.53,-.135),.245,cream,.003)
text("diner_raised_sign_letters", "DINER",(0,3.12,-.135),.41,cream,.004)
text("diner_raised_subtitle", "COFFEE  -  PIE  -  HOT MEALS",(0,2.96,-.135),.085,cream,.001)
for x in (-1.12,1.12):
    cylinder("diner_sign_bolt",(x,3.35,-.14),.018,.012,metal,axis=(0,0,1),vertices=8)
box("diner_sign_lower_crossbar",(0,2.57,.04),(1.48,.065,.07),green,.014)
for x in (-.58,.58):
    tube("sign_gooseneck_downlight",[(x,3.85,.05),(x,4.03,-.12),(x,4.00,-.42),
         (x,3.89,-.46)],.021,green)
    cylinder("sign_light_metal_shade",(x,3.875,-.46),.11,.065,green,vertices=16,edge=.014)
    cylinder("sign_light_cream_lens",(x,3.839,-.46),.084,.01,light,vertices=16)


manifest = {}
for name, objects in parts.items():
    bpy.ops.object.select_all(action="DESELECT")
    triangles = 0
    minimum, maximum = [float("inf")]*3, [-float("inf")]*3
    for obj in objects:
        if obj.type != "MESH":
            continue
        bpy.context.view_layer.objects.active = obj
        obj.select_set(True)
        bm = bmesh.new()
        bm.from_mesh(obj.data)
        bmesh.ops.recalc_face_normals(bm,faces=list(bm.faces))
        bmesh.ops.triangulate(bm,faces=list(bm.faces))
        bm.to_mesh(obj.data)
        bm.free()
        triangles += len(obj.data.polygons)
        for vertex in obj.data.vertices:
            p = obj.matrix_world @ vertex.co
            game = (p.x,p.z,p.y)
            minimum = [min(minimum[i],game[i]) for i in range(3)]
            maximum = [max(maximum[i],game[i]) for i in range(3)]
    if triangles > 14000:
        raise RuntimeError(f"{name} exceeds 14,000 triangle budget: {triangles}")
    bpy.ops.wm.obj_export(filepath=str(ASSETS/(name+".obj")),export_selected_objects=True,
        forward_axis="NEGATIVE_Z",up_axis="Y",export_materials=True,export_normals=True,
        export_uv=True,export_triangulated_mesh=True,apply_modifiers=True,path_mode="RELATIVE")
    if name in ("pickup_truck", "fuel_pump", "diner_sign"):
        # Beveled thin panels contain zero-area serialized triangles; custom cab
        # sections also need metric UVs. Keep every visible triangle and material.
        triangles = finalize_export(ASSETS / (name + ".obj"))["after"]["valid_triangles"]
    mtl = ASSETS/(name+".mtl")
    lines=[line for line in mtl.read_text(encoding="utf-8").splitlines() if line.startswith(("newmtl ","Kd "))]
    mtl.write_text("# Original Ash Valley asset; Hollow Engine diffuse materials.\n"+"\n".join(lines)+"\n",encoding="utf-8")
    manifest[name] = {"triangles":triangles,"bounds_min":[round(v,4) for v in minimum],
                      "bounds_max":[round(v,4) for v in maximum],"front":"-Z","up":"+Y","units":"meters"}
    print("ASH_VALLEY_TOWN_PROP",name,json.dumps(manifest[name]))
(ASSETS/"manifest.json").write_text(json.dumps(manifest,indent=2)+"\n",encoding="utf-8")

# Lay out source collections after exports, keeping each independently editable.
layout={"pickup_truck":(-3.3,0,0),"fuel_pump":(.25,0,-1),"bench":(2.8,0,-1),
        "trash_bin":(4.5,0,-1.0),"diner_sign":(.7,0,2.3)}
for name,objects in parts.items():
    offset = Vector(point(*layout[name]))
    for obj in objects:
        obj.location += offset

scene=bpy.context.scene
scene.render.engine="CYCLES"
scene.cycles.device="CPU"
scene.cycles.samples=20
scene.render.resolution_x=1440
scene.render.resolution_y=960
scene.render.resolution_percentage=100
scene.render.image_settings.file_format="PNG"
scene.render.filepath=str(SOURCE/"town_props-preview.png")
scene.world.color=(.20,.22,.23)
scene.view_settings.view_transform="Standard"

bpy.ops.mesh.primitive_plane_add(size=200,location=(0,0,-.007))
ground=bpy.context.object
ground.name="studio_ground_not_exported"
ground.data.materials.append(material("studio_warm_gray",(.32,.33,.31)))
camera_data=bpy.data.cameras.new("TownProps_Overview")
camera=bpy.data.objects.new("TownProps_Overview",camera_data)
scene.collection.objects.link(camera)
camera.location=(10,-13,8)
camera.rotation_euler=(Vector((0,0,1.5))-camera.location).to_track_quat("-Z","Y").to_euler()
camera_data.type="ORTHO"
camera_data.ortho_scale=12.7
scene.camera=camera
for name,location,energy,size in (("main_softbox",(-4,-6,9),1800,8),("rim_softbox",(4,5,8),1200,7)):
    data=bpy.data.lights.new(name,"AREA")
    data.energy,data.shape,data.size=energy,"DISK",size
    obj=bpy.data.objects.new(name,data)
    scene.collection.objects.link(obj)
    obj.location=location
    obj.rotation_euler=(Vector((0,0,1))-obj.location).to_track_quat("-Z","Y").to_euler()
scene["ash_valley_assets"]="Original contemporary West Virginia main-street props"
scene["rebuild_script"]="Tools/Blender/generate_town_props.py"
scene["game_axes"]="real meters, base Y=0, front -Z after Hollow OBJ import"
scene["exported_triangle_counts"]=json.dumps({name:data["triangles"] for name,data in manifest.items()})
bpy.context.preferences.filepaths.save_version=0
bpy.ops.wm.save_as_mainfile(filepath=str(SOURCE/"town_props.blend"))
bpy.ops.render.render(write_still=True)
