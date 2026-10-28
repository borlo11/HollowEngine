"""Shared bpy-only authoring helpers; prepend through hollow_mcp_client.py.

All geometry, images and exports are created inside Blender through the safe-mode MCP.
Original scenes/collections are retained. New scenes use Blender's unique-name handling.
"""
import bpy, math, random, json
from mathutils import Vector

ROOT='D:/Andrea/Lavoro/Ash Valley/HollowEngine'
RNG=random.Random(370104)
V3_SPECIES=['oak','maple','beech']

def new_scene(name):
    scene=bpy.data.scenes.new(name)
    bpy.context.window.scene=scene
    scene.unit_settings.system='METRIC'; scene.unit_settings.scale_length=1
    scene.render.engine='BLENDER_EEVEE'
    scene.view_settings.view_transform='Standard'
    scene.render.film_transparent=True
    scene.world=bpy.data.worlds.new(name+'_world'); scene.world.use_nodes=True
    background=scene.world.node_tree.nodes.new('ShaderNodeBackground')
    output=scene.world.node_tree.nodes.new('ShaderNodeOutputWorld')
    scene.world.node_tree.links.new(background.outputs['Background'],output.inputs['Surface'])
    background.inputs['Color'].default_value=(.55,.61,.68,1)
    background.inputs['Strength'].default_value=.6
    return scene

def image_from_pixels(name,pixels,n,path):
    image=bpy.data.images.new(name,width=n,height=n,alpha=True)
    image.pixels.foreach_set(pixels); image.filepath_raw=path; image.file_format='PNG'
    image.save(); image.pack()
    return image

def hash2(x,y):
    v=math.sin(x*127.1+y*311.7)*43758.5453
    return v-math.floor(v)

def noise(x,y):
    ix,iy=math.floor(x),math.floor(y); fx=x-ix; fy=y-iy
    fx=fx*fx*(3-2*fx); fy=fy*fy*(3-2*fy)
    return ((hash2(ix,iy)*(1-fx)+hash2(ix+1,iy)*fx)*(1-fy)
        +(hash2(ix,iy+1)*(1-fx)+hash2(ix+1,iy+1)*fx)*fy)

def surface_texture(stem,kind,directory,n=512):
    existing=bpy.data.images.get(stem)
    revision=3 if kind in ['oak','maple','beech'] else 2
    if existing and existing.filepath_raw==directory+'/'+stem+'.png' and existing.get('v3_texture_revision',0)==revision:return existing
    pixels=[]; heights=[]
    for y in range(n):
        v=y/n
        for x in range(n):
            u=x/n; grit=hash2(x,y); broad=noise(u*9,v*9); fine=noise(u*64,v*64)
            if kind=='brick':
                row=math.floor(v*16); bx=u*4.5+(row%2)*.5
                col=math.floor(bx); a=bx-col; b=v*16-row
                edge=min(a,1-a,b*.5,(1-b)*.5)
                mortar=edge<.025+.007*noise(u*120,v*120)
                variation=hash2(col,row); stain=.84+.16*broad
                if mortar: c=(.34,.33,.29); h=.05+.025*grit
                else:
                    shade=(.75+.32*variation+.09*(fine-.5)+.045*(grit-.5))*stain
                    c=(.43*shade,.235*shade,.145*shade)
                    h=.55+min(edge/.06,1)*.22+.08*fine+.035*grit
            elif kind in ['floor','shelf']:
                along=u*7; board=math.floor(along); edge=min(along-board,1-(along-board))
                grain=math.sin(u*510+7*noise(u*8,v*3)+2*math.sin(v*9))
                streak=noise(u*45,v*3)
                shade=.83+.15*hash2(board,3)+.035*grain+.07*streak
                if edge<.018:shade*=.44
                base=(.31,.22,.135) if kind=='floor' else (.40,.30,.19)
                c=tuple(k*shade for k in base); h=.45+.012*grain+.012*fine-(.08 if edge<.018 else 0)
            elif kind in ['oak','maple','beech']:
                ridge=noise(u*26+noise(v*7,u*4)*3,v*5)
                crack=noise(u*90+noise(u*11,v*10)*2,v*28)-.5
                if kind=='oak':
                    shade=.73+.37*ridge+.08*fine; base=(.30,.275,.225)
                    groove=max(0,.38-ridge)*2.0
                elif kind=='maple':
                    shade=.79+.28*ridge+.09*crack;base=(.335,.32,.28)
                    groove=max(0,.31-ridge)*1.1
                else:
                    shade=.83+.14*ridge+.05*fine;base=(.43,.45,.405)
                    groove=.03*crack
                lichen=max(0,noise(u*9+13,v*16)-.64)*.6
                c=tuple(k*shade+lichen*.12 for k in base);h=.5+ridge*(.28 if kind=='oak' else .15 if kind=='maple' else .025)-groove+.02*fine
            else:
                settings={'stone':(.44,.44,.39),'paint':(.88,.88,.85),'tin':(.32,.34,.33),
                    'plaster':(.62,.58,.47),'ceiling':(.69,.68,.60),'concrete':(.47,.46,.41),'canvas':(.34,.38,.29)}
                base=settings[kind]; shade=.88+.14*broad+.07*(fine-.5)+.025*(grit-.5)
                if kind=='paint':
                    chip=max(0,noise(u*96,v*12)-.78)*.7
                    shade=.965+.018*broad+.012*fine-chip*.15
                    h=.46-chip*.04+.004*math.sin(u*500+3*noise(u*9,v*2))
                elif kind=='tin':
                    seam=abs(math.sin(u*math.pi*8));shade*=.92+.08*seam;h=.40+.12*seam+.01*fine
                elif kind=='ceiling':
                    relief=math.cos(u*math.pi*8)*math.cos(v*math.pi*8);h=.46+.04*relief;shade+=.025*relief
                elif kind=='canvas':h=.48+.014*math.sin(u*math.pi*128)+.014*math.sin(v*math.pi*128)
                else:h=.45+.1*fine+.025*grit
                c=tuple(k*shade for k in base)
            pixels.extend((max(0,min(1,c[0])),max(0,min(1,c[1])),max(0,min(1,c[2])),1));heights.append(h)
    albedo=image_from_pixels(stem,pixels,n,directory+'/'+stem+'.png')
    albedo['v3_texture_revision']=revision
    normal=[]
    strength=2.3 if kind=='brick' else 1.0 if kind in ['oak','maple'] else .4
    for y in range(n):
        for x in range(n):
            dx=(heights[y*n+(x+1)%n]-heights[y*n+(x-1)%n])*strength
            dy=(heights[((y+1)%n)*n+x]-heights[((y-1)%n)*n+x])*strength
            inv=1/math.sqrt(dx*dx+dy*dy+1)
            normal.extend((.5-.5*dx*inv,.5-.5*dy*inv,.5+.5*inv,1))
    image_from_pixels(stem+'_normal',normal,n,directory+'/'+stem+'_normal.png').colorspace_settings.name='Non-Color'
    return albedo

def material(name,color,image=None,alpha=False):
    mat=bpy.data.materials.get(name)
    if not mat:mat=bpy.data.materials.new(name)
    mat.diffuse_color=color;mat.use_nodes=True
    nodes=mat.node_tree.nodes; bsdf=None
    for candidate in nodes:
        if candidate.bl_idname=='ShaderNodeBsdfPrincipled':bsdf=candidate
    if not bsdf:
        bsdf=nodes.new('ShaderNodeBsdfPrincipled')
        output=nodes.new('ShaderNodeOutputMaterial')
        mat.node_tree.links.new(bsdf.outputs['BSDF'],output.inputs['Surface'])
    bsdf.name='Principled BSDF'
    bsdf.inputs['Base Color'].default_value=color;bsdf.inputs['Roughness'].default_value=.72
    if image:
        node=nodes.new('ShaderNodeTexImage');node.image=image
        mat.node_tree.links.new(node.outputs['Color'],bsdf.inputs['Base Color'])
        if alpha:
            mat.node_tree.links.new(node.outputs['Alpha'],bsdf.inputs['Alpha'])
            mat.surface_render_method='DITHERED'
    return mat

def mesh_object(name,vertices,faces,mat,uv=None,smooth=False,color=(1,1,1,1),normals=None):
    mesh=bpy.data.meshes.new(name);mesh.from_pydata(vertices,[],faces);mesh.update()
    mesh.materials.append(mat)
    obj=bpy.data.objects.new(name,mesh);bpy.context.scene.collection.objects.link(obj)
    layer=mesh.uv_layers.new(name='UVMap')
    for poly in mesh.polygons:
        poly.use_smooth=smooth
        axis=0 if abs(poly.normal.x)>=abs(poly.normal.y) and abs(poly.normal.x)>=abs(poly.normal.z) else 1 if abs(poly.normal.y)>=abs(poly.normal.z) else 2
        for li in poly.loop_indices:
            p=vertices[mesh.loops[li].vertex_index]
            if uv is not None:layer.data[li].uv=uv[li]
            elif axis==2:layer.data[li].uv=(p[0]/1.2,p[1]/1.2)
            elif axis==1:layer.data[li].uv=(p[0]/1.2,p[2]/1.2)
            else:layer.data[li].uv=(p[1]/1.2,p[2]/1.2)
    colors=mesh.color_attributes.new(name='AuthoredWear',type='FLOAT_COLOR',domain='POINT')
    for i,v in enumerate(mesh.vertices):
        # Localized ground contact and subtle per-component variation, not arbitrary bright colors.
        ground=.88+.12*min(1,max(0,v.co.z)/.65)
        colors.data[i].color=(color[0]*ground,color[1]*ground,color[2]*ground,color[3])
    if normals:mesh.normals_split_custom_set(normals)
    return obj

def box(name,center,size,mat,bevel=.0,color=(1,1,1,1)):
    x,y,z=center; a,b,c=(k*.5 for k in size)
    vertices=[(x+dx*a,y+dy*b,z+dz*c) for dx,dy,dz in [(-1,-1,-1),(1,-1,-1),(1,1,-1),(-1,1,-1),(-1,-1,1),(1,-1,1),(1,1,1),(-1,1,1)]]
    obj=mesh_object(name,vertices,[(0,3,2,1),(0,1,5,4),(1,2,6,5),(2,3,7,6),(3,0,4,7),(4,5,6,7)],mat,color=color)
    if bevel:
        mod=obj.modifiers.new('Soft manufactured edges','BEVEL');mod.width=bevel;mod.segments=2
    return obj

def tube(name,points,radii,mat,sides=8,color=(1,1,1,1)):
    points=[Vector(p) for p in points];verts=[];faces=[];uv=[]
    distance=0
    for i,p in enumerate(points):
        direction=(points[min(i+1,len(points)-1)]-points[max(0,i-1)]).normalized()
        other=Vector((0,0,1)) if abs(direction.z)<.95 else Vector((0,1,0))
        a=direction.cross(other).normalized();b=direction.cross(a).normalized()
        if i:distance+=(p-points[i-1]).length
        for j in range(sides):
            angle=j*2*math.pi/sides
            v=p+(a*math.cos(angle)+b*math.sin(angle))*radii[i]
            verts.append(tuple(v))
        if i:
            prev=i*sides-sides;current=i*sides
            for j in range(sides):
                k=(j+1)%sides;faces.append((prev+j,prev+k,current+k,current+j))
    # UVs follow rings, so bark grain travels along each branch without world projection seams.
    obj=mesh_object(name,verts,faces,mat,smooth=True,color=color)
    layer=obj.data.uv_layers.active
    lengths=[0.0]
    for i in range(1,len(points)):lengths.append(lengths[-1]+(points[i]-points[i-1]).length)
    for poly in obj.data.polygons:
        for li in poly.loop_indices:
            vi=obj.data.loops[li].vertex_index;ring=vi//sides;j=vi%sides
            if j==0 and poly.vertices[1]%sides==0:j=sides
            layer.data[li].uv=(j/sides*max(.6,2*math.pi*radii[ring]/.45),lengths[ring]/1.2)
    return obj

def text_object(name,text,position,size,mat):
    curve=bpy.data.curves.new(name,'FONT');curve.body=text;curve.size=size;curve.align_x='CENTER';curve.extrude=.001
    obj=bpy.data.objects.new(name,curve);bpy.context.scene.collection.objects.link(obj)
    obj.location=position;obj.rotation_euler=(math.pi/2,0,0);curve.materials.append(mat)
    bpy.context.view_layer.objects.active=obj;obj.select_set(True)
    bpy.ops.object.convert(target='MESH');obj.select_set(False)
    # Text converted to triangles receives explicit world-projected UVs too.
    if not obj.data.uv_layers:
        layer=obj.data.uv_layers.new(name='UVMap')
        for loop in obj.data.loops:layer.data[loop.index].uv=(obj.data.vertices[loop.vertex_index].co.x,obj.data.vertices[loop.vertex_index].co.y)
    return obj

def export_mesh(objects,name,path):
    deps=bpy.context.evaluated_depsgraph_get();verts=[];faces=[];uvs=[];colors=[];normals=[];mats=[];indices=[];smooth=[]
    for obj in objects:
        if obj.type!='MESH':continue
        evaluated=obj.evaluated_get(deps);mesh=evaluated.to_mesh(preserve_all_data_layers=True,depsgraph=deps)
        base=len(verts);matrix=obj.matrix_world;normal_matrix=matrix.to_3x3().inverted().transposed()
        verts.extend(tuple(matrix@v.co) for v in mesh.vertices)
        attr=mesh.color_attributes.get('AuthoredWear')
        colors.extend(tuple(attr.data[i].color) if attr and attr.domain=='POINT' else (1,1,1,1) for i in range(len(mesh.vertices)))
        for mat in mesh.materials:
            if mat not in mats:mats.append(mat)
        for poly in mesh.polygons:
            faces.append(tuple(base+i for i in poly.vertices));indices.append(mats.index(mesh.materials[poly.material_index]));smooth.append(poly.use_smooth)
            for li in poly.loop_indices:
                uvs.append(tuple(mesh.uv_layers.active.data[li].uv) if mesh.uv_layers.active else (0,0))
                normals.append(tuple((normal_matrix@mesh.corner_normals[li].vector).normalized()))
        evaluated.to_mesh_clear()
    mesh=bpy.data.meshes.new(name+'_export');mesh.from_pydata(verts,[],faces);mesh.update()
    # Blender 5.2.2's native MTL writer crashed in ensure_topology_cache while
    # inspecting reused node trees. Export-only diffuse descriptors avoid that path;
    # editable source materials and their node graphs are never changed.
    for mat in mats:
        plain=bpy.data.materials.get(mat.name+'__HollowMTL')
        if not plain:plain=bpy.data.materials.new(mat.name+'__HollowMTL')
        plain.diffuse_color=mat.diffuse_color
        plain.use_nodes=False
        mesh.materials.append(plain)
    for i,poly in enumerate(mesh.polygons):poly.material_index=indices[i];poly.use_smooth=smooth[i]
    uv=mesh.uv_layers.new(name='UVMap')
    for i,value in enumerate(uvs):uv.data[i].uv=value
    color=mesh.color_attributes.new(name='AuthoredWear',type='FLOAT_COLOR',domain='POINT')
    mesh.color_attributes.active_color=color
    for i,value in enumerate(colors):color.data[i].color=value
    mesh.normals_split_custom_set(normals)
    obj=bpy.data.objects.new(name+'_export',mesh);bpy.context.scene.collection.objects.link(obj)
    for old in bpy.context.selected_objects:old.select_set(False)
    obj.select_set(True);bpy.context.view_layer.objects.active=obj
    bpy.ops.wm.obj_export(filepath=path,export_selected_objects=True,forward_axis='NEGATIVE_Z',up_axis='Y',
        export_uv=True,export_normals=True,export_colors=True,export_materials=True,export_pbr_extensions=False,
        export_triangulated_mesh=True,apply_modifiers=True,path_mode='STRIP')
    obj.hide_render=True;obj.hide_set(True);obj.select_set(False)
    return {'objects':len(objects),'vertices':len(verts),'polygons':len(faces),'materials':[m.name for m in mats],
        'bounds_blender':[[min(v[i] for v in verts) for i in range(3)],[max(v[i] for v in verts) for i in range(3)]]}
