"""Original contemporary Ash Valley civic street props, no addons or downloads.

Rebuild with Blender 5.x --background --factory-startup --python this_file.py.
Models are exported independently in real meters, base Y=0, front -Z after
Hollow's OBJ loader flip. Every face has a metric UV projection and diffuse
MTL color. The editable .blend and studio preview retain both collections.
"""
from pathlib import Path
import json
import math
import sys
import bpy
import bmesh
from mathutils import Vector

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "Tools"))
from validate_ash_obj_assets import finalize_export

ASSETS=ROOT/"Assets"/"Models"/"AshValley"/"architecture_props"
SOURCE=ROOT/"ArtSource"/"AshValley"
ASSETS.mkdir(parents=True,exist_ok=True)
SOURCE.mkdir(parents=True,exist_ok=True)
bpy.ops.object.select_all(action="SELECT")
bpy.ops.object.delete(use_global=False)


def material(name,rgb,roughness=.77):
    result=bpy.data.materials.new(name)
    result.diffuse_color=(*rgb,1)
    result.use_nodes=True
    shader=result.node_tree.nodes.get("Principled BSDF")
    shader.inputs["Base Color"].default_value=(*rgb,1)
    shader.inputs["Roughness"].default_value=roughness
    return result


red=material("municipal_faded_red_cast_iron",(.43,.11,.075))
red_light=material("hydrant_sun_faded_cap",(.52,.19,.10))
steel=material("weathered_galvanized_bolts",(.37,.41,.39),.58)
dark=material("dark_steel_chain_and_gaskets",(.10,.13,.12))
navy=material("postal_weathered_navy_enamel",(.07,.135,.19),.60)
navy_light=material("postal_sun_faded_lid",(.10,.18,.23),.63)
cream=material("civic_cream_lettering",(.83,.82,.69),.65)
black=material("postal_recessed_aperture",(.018,.032,.037))

parts={}
current=None


def point(x,y,z): return (x,z,y)


def begin(name):
    global current
    current=bpy.data.collections.new(name)
    bpy.context.scene.collection.children.link(current)
    parts[name]=[]


def register(obj,name,mat=None):
    obj.name=name
    if mat: obj.data.materials.append(mat)
    if current not in obj.users_collection: current.objects.link(obj)
    for collection in list(obj.users_collection):
        if collection!=current: collection.objects.unlink(obj)
    parts[current.name].append(obj)
    return obj


def beveled(obj,amount=.0,segments=2):
    if amount:
        bpy.context.view_layer.objects.active=obj
        modifier=obj.modifiers.new("soft_cast_and_rolled_edges","BEVEL")
        modifier.width,modifier.segments=amount,segments
        bpy.ops.object.modifier_apply(modifier=modifier.name)
    return obj


def box(name,center,size,mat,bevel=0):
    bpy.ops.mesh.primitive_cube_add(size=1,location=point(*center))
    obj=register(bpy.context.object,name,mat)
    obj.dimensions=(size[0],size[2],size[1])
    bpy.ops.object.transform_apply(location=False,rotation=False,scale=True)
    return beveled(obj,bevel)


def cylinder(name,center,radius,depth,mat,axis=(0,1,0),vertices=24,bevel=0):
    bpy.ops.mesh.primitive_cylinder_add(vertices=vertices,radius=radius,depth=depth,location=point(*center))
    obj=register(bpy.context.object,name,mat)
    obj.rotation_euler=Vector(point(*axis)).to_track_quat("Z","Y").to_euler()
    return beveled(obj,bevel)


def sphere(name,center,radius,scale,mat):
    bpy.ops.mesh.primitive_uv_sphere_add(segments=24,ring_count=10,radius=radius,location=point(*center))
    obj=register(bpy.context.object,name,mat)
    obj.scale=(scale[0],scale[2],scale[1])
    bpy.ops.object.transform_apply(location=False,rotation=False,scale=True)
    return obj


def text(name,body,center,height,mat):
    data=bpy.data.curves.new(name+"_letters","FONT")
    data.body,data.size,data.align_x=body,height,"CENTER"
    data.extrude,data.resolution_u=.0014,2
    obj=bpy.data.objects.new(name,data)
    current.objects.link(obj)
    register(obj,name,mat)
    obj.location=point(*center)
    obj.rotation_euler=(math.pi/2,0,0)
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active=obj
    bpy.ops.object.convert(target="MESH")
    return obj


def curve_tube(name,points,radius,mat):
    data=bpy.data.curves.new(name+"_curve","CURVE")
    data.dimensions,data.resolution_u="3D",4
    data.bevel_depth,data.bevel_resolution=radius,1
    spline=data.splines.new("BEZIER")
    spline.bezier_points.add(len(points)-1)
    for p,co in zip(spline.bezier_points,points):
        p.co=point(*co)
        p.handle_left_type=p.handle_right_type="AUTO"
    obj=bpy.data.objects.new(name,data)
    current.objects.link(obj)
    register(obj,name,mat)
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active=obj
    bpy.ops.object.convert(target="MESH")
    return obj


begin("fire_hydrant")
# Municipal utility prop, intentionally unbranded and independent of regional
# ownership conventions. Raised ports, collars and fixing bolts cast real shadows.
cylinder("ground_mounting_flange",(0,.045,0),.23,.09,red,vertices=24,bevel=.012)
cylinder("lower_cast_barrel",(0,.36,0),.155,.59,red,vertices=24,bevel=.016)
cylinder("wide_service_flange",(0,.575,0),.198,.065,red_light,vertices=24,bevel=.008)
cylinder("upper_cast_barrel",(0,.755,0),.163,.32,red,vertices=24,bevel=.012)
cylinder("top_cover_sealing_lip",(0,.915,0),.197,.052,red_light,vertices=24,bevel=.009)
sphere("rounded_bonnet",(0,.944,0),.187,(1,.64,1),red_light)
cylinder("top_hex_operating_nut",(0,1.079,0),.043,.068,steel,vertices=6,bevel=.004)
for level,radius,count in ((.094,.181,6),(.614,.166,6)):
    for i in range(count):
        angle=i*math.tau/count
        cylinder("visible_flange_hex_bolt",(math.cos(angle)*radius,level,math.sin(angle)*radius),
                 .017,.026,steel,vertices=6)
for sign in (-1,1):
    cylinder("side_outlet_neck",(sign*.181,.764,0),.091,.15,red,axis=(1,0,0),vertices=20,bevel=.007)
    cylinder("side_outlet_cap",(sign*.272,.764,0),.112,.060,red_light,axis=(1,0,0),vertices=20,bevel=.008)
    cylinder("side_cap_hex_nut",(sign*.312,.764,0),.034,.028,steel,axis=(1,0,0),vertices=6)
cylinder("front_large_pumper_outlet",(0,.737,-.166),.117,.19,red,axis=(0,0,1),vertices=24,bevel=.009)
cylinder("front_pumper_cap",(0,.737,-.278),.139,.068,red_light,axis=(0,0,1),vertices=24,bevel=.009)
cylinder("front_cap_hex_nut",(0,.737,-.322),.044,.025,steel,axis=(0,0,1),vertices=6)
for x in (-.052,.052):
    curve_tube("retaining_chain_loop",[(x,.75,-.314),(x*2,.60,-.255),(x*1.3,.49,-.151),
        (x*.3,.55,-.139)],.010,dark)
# Shallow cast vertical ribs make the barrel read as manufactured iron.
for angle in (0,math.pi/2,math.pi,3*math.pi/2):
    rib=box("cast_barrel_stiffener",(math.cos(angle)*.155,.35,math.sin(angle)*.155),(.022,.39,.025),red_light,.005)
    rib.rotation_euler.z=angle

begin("postal_mailbox")
for x in (-.235,.235):
    for z in (-.245,.245):
        box("steel_mailbox_leg",(x,.19,z),(.065,.38,.065),navy,.008)
        box("bolt_down_foot",(x,.023,z),(.13,.046,.13),steel,.008)
        for dx in (-.035,.035):
            cylinder("foot_fixing",(x+dx,.050,z),.011,.014,steel,vertices=6)
box("mail_collection_body",(0,.721,0),(.64,.802,.66),navy,.025)
box("rolled_lower_body_seam",(0,.345,0),(.66,.046,.68),navy_light,.008)
box("rear_service_door",(0,.72,.339),(.52,.65,.025),navy_light,.014)
box("rear_service_lock",(.19,.76,.357),(.04,.08,.021),steel,.006)
# Semicylindrical rain cover, closed with a proper arched end profile.
radius,base,depth,segments=.336,1.10,.704,20
vertices=[]
for z in (-depth/2,depth/2):
    for i in range(segments+1):
        angle=math.pi*i/segments
        vertices.append(point(-math.cos(angle)*radius,base+math.sin(angle)*radius,z))
faces=[]
for i in range(segments): faces.append((i,i+1,i+1+segments+1,i+segments+1))
faces += [tuple(reversed(range(segments+1))),tuple(range(segments+1,2*(segments+1)))]
faces += [(0,segments+1,2*segments+1,segments)]
data=bpy.data.meshes.new("arched_rain_cover_mesh")
data.from_pydata(vertices,[],faces)
data.update()
obj=bpy.data.objects.new("arched_rain_cover",data)
current.objects.link(obj)
register(obj,"arched_rain_cover",navy_light)
box("mail_slot_shadow_recess",(0,1.055,-.343),(.49,.12,.018),black,.009)
box("hinged_pull_down_letter_flap",(0,1.078,-.362),(.48,.095,.033),navy_light,.008)
box("letter_flap_handle",(0,1.075,-.394),(.23,.022,.037),steel,.007)
text("raised_mailbox_letters","U.S. MAIL",(0,.875,-.344),.087,cream)
text("raised_mailbox_locality","ASH VALLEY",(0,.755,-.344),.054,cream)
box("posted_collection_information",(0,.575,-.346),(.26,.19,.016),cream,.007)
for y in (.61,.575,.54):
    box("collection_schedule_rule",(0,y,-.357),(.19,.006,.005),navy)
text("collection_info_caption","COLLECTION",(0,.635,-.359),.025,navy)
for x in (-.29,.29):
    for y in (.39,1.02):
        cylinder("front_mailbox_rivet",(x,y,-.344),.009,.012,steel,axis=(0,0,1),vertices=8)


manifest={}
bpy.context.view_layer.update()
for name,objects in parts.items():
    bpy.ops.object.select_all(action="DESELECT")
    triangles=0
    low,high=[float("inf")]*3,[-float("inf")]*3
    for obj in objects:
        if obj.type!="MESH": continue
        bm=bmesh.new()
        bm.from_mesh(obj.data)
        bmesh.ops.recalc_face_normals(bm,faces=list(bm.faces))
        bmesh.ops.triangulate(bm,faces=list(bm.faces))
        bm.to_mesh(obj.data)
        bm.free()
        triangles+=len(obj.data.polygons)
        layer=obj.data.uv_layers.new(name="metric_projection") if not obj.data.uv_layers else obj.data.uv_layers.active
        normal_matrix=obj.matrix_world.to_3x3().inverted().transposed()
        for polygon in obj.data.polygons:
            n=normal_matrix@polygon.normal
            nx,ny,nz=n.x,n.z,n.y
            for loop_index in polygon.loop_indices:
                p=obj.matrix_world@obj.data.vertices[obj.data.loops[loop_index].vertex_index].co
                x,y,z=p.x,p.z,p.y
                if abs(ny)>=abs(nx) and abs(ny)>=abs(nz): uv=(x,-z)
                elif abs(nz)>=abs(nx): uv=(x if nz<0 else -x,-y)
                else: uv=(-z if nx<0 else z,-y)
                layer.data[loop_index].uv=uv
        for vertex in obj.data.vertices:
            p=obj.matrix_world@vertex.co
            game=(p.x,p.z,p.y)
            low=[min(low[i],game[i]) for i in range(3)]
            high=[max(high[i],game[i]) for i in range(3)]
        obj.select_set(True)
    if triangles>10000: raise RuntimeError(f"{name} exceeds 10,000 triangle budget: {triangles}")
    bpy.ops.wm.obj_export(filepath=str(ASSETS/(name+".obj")),export_selected_objects=True,
        forward_axis="NEGATIVE_Z",up_axis="Y",export_materials=True,export_normals=True,
        export_uv=True,export_triangulated_mesh=True,apply_modifiers=True,path_mode="RELATIVE")
    if name == "postal_mailbox":
        # Remove only zero-area thin-panel bevel triangles after OBJ precision
        # conversion; the visible geometry, UVs, normals and materials survive.
        triangles = finalize_export(ASSETS / (name + ".obj"))["after"]["valid_triangles"]
    mtl=ASSETS/(name+".mtl")
    lines=[line for line in mtl.read_text(encoding="utf-8").splitlines() if line.startswith(("newmtl ","Kd "))]
    mtl.write_text("# Original Ash Valley civic street prop; metric UVs and diffuse color.\n"+"\n".join(lines)+"\n",encoding="utf-8")
    manifest[name]={"triangles":triangles,"bounds_min":[round(v,5) for v in low],
        "bounds_max":[round(v,5) for v in high],"front":"-Z","up":"+Y","units":"meters","uv_tile_metres":1}
    print("ASH_VALLEY_ARCHITECTURE_PROP",name,json.dumps(manifest[name]))
(ASSETS/"manifest.json").write_text(json.dumps(manifest,indent=2)+"\n",encoding="utf-8")

for name,x in (("fire_hydrant",-.65),("postal_mailbox",.65)):
    for obj in parts[name]: obj.location.x+=x
scene=bpy.context.scene
scene.render.engine="CYCLES"
scene.cycles.device="CPU"
scene.cycles.samples=24
scene.render.resolution_x,scene.render.resolution_y=1200,900
scene.render.resolution_percentage=100
scene.render.image_settings.file_format="PNG"
scene.render.filepath=str(SOURCE/"architecture_props-preview.png")
scene.world.color=(.20,.21,.22)
scene.view_settings.view_transform="Standard"
bpy.ops.mesh.primitive_plane_add(size=100,location=(0,0,-.004))
ground=bpy.context.object
ground.name="studio_ground_not_exported"
ground.data.materials.append(material("studio_ground",(.33,.34,.32)))
data=bpy.data.cameras.new("CivicStreetProps_Preview")
camera=bpy.data.objects.new("CivicStreetProps_Preview",data)
scene.collection.objects.link(camera)
camera.location=(3.0,-5.0,2.8)
camera.rotation_euler=(Vector((0,0,.70))-camera.location).to_track_quat("-Z","Y").to_euler()
data.type,data.ortho_scale="ORTHO",3.1
scene.camera=camera
for name,location,power,size in (("main_softbox",(-3,-4,5),650,4),("rim_softbox",(3,3,5),500,4)):
    data=bpy.data.lights.new(name,"AREA")
    data.energy,data.shape,data.size=power,"DISK",size
    light=bpy.data.objects.new(name,data)
    scene.collection.objects.link(light)
    light.location=location
    light.rotation_euler=(Vector((0,0,.6))-light.location).to_track_quat("-Z","Y").to_euler()
scene["ash_valley_assets"]="Original contemporary civic fire hydrant and postal collection box"
scene["rebuild_script"]="Tools/Blender/generate_architecture_props.py"
scene["game_axes"]="real meters, Y up, base Y=0, front -Z after Hollow OBJ import"
bpy.context.preferences.filepaths.save_version=0
bpy.ops.wm.save_as_mainfile(filepath=str(SOURCE/"architecture_props.blend"))
bpy.ops.render.render(write_still=True)
