"""Six distinct Appalachian trees, three real exported LODs, authored through Blender MCP.

Prepend v3_authoring_common.py. Each leaf atlas and each far impostor is created in
Blender, not supplied by an AI service. Existing scenes and source collections remain intact.
"""
scene=new_scene('ForestPilot_V3_'+V3_SPECIES[0])
scene['authoring_script']='Tools/Blender/forest_pilot_v3.py'
scene['contract']='Three species, two silhouettes, three LODs; metre units, root at zero; selected plan transforms preserved'
directory=ROOT+'/Assets/Textures/AshValley/ForestPilot'
export_directory=ROOT+'/Assets/Models/AshValley/forest_pilot'

def leaf_atlas(species):
    pixels=[]
    # Seven leaves along a small branched twig. Oak lobes, red-maple pointed lobes,
    # and the beech's tapered oval are different silhouettes, not color swaps.
    layouts=[(.26,.23,-.65),(.69,.34,.85),(.25,.45,-.95),(.69,.57,1.05),(.34,.68,-.70),(.62,.76,.55),(.50,.90,0)]
    base={'oak':(.31,.385,.20),'maple':(.265,.365,.185),'beech':(.33,.405,.235)}[species]
    for y in range(512):
        v=y/511
        for x in range(512):
            u=x/511;alpha=0;rgb=(.24,.30,.14)
            # Twig is genuinely connected; narrow coverage avoids a large opaque rectangle.
            if .09<v<.94 and abs(u-(.50+.015*math.sin(v*7)))<.004:alpha=1;rgb=(.24,.23,.15)
            for index,(cx,cy,angle) in enumerate(layouts):
                dx=u-cx;dy=v-cy;ca=math.cos(angle);sa=math.sin(angle)
                a=ca*dx-sa*dy;b=sa*dx+ca*dy
                width=.095 if species=='oak' else .135 if species=='maple' else .080
                length=.155 if species!='beech' else .145
                q=math.sqrt((a/width)**2+(b/length)**2)
                phi=math.atan2(a/width,b/length)
                boundary=1
                if species=='oak':boundary=.88+.15*math.cos(phi*6)+.035*math.cos(phi*12)
                elif species=='maple':boundary=.76+.23*math.cos(phi*5)+.045*math.cos(phi*10)
                else:boundary=.95+.035*math.sin(phi*19)
                if q<boundary:
                    alpha=1
                    vein=abs(a)<.003 or abs(abs(a)-abs(b)*.52)<.002
                    shade=(.79+.22*(1-q)+.10*hash2(index,4)+.07*noise(u*55,v*55))
                    if vein:shade*=1.18
                    rgb=tuple(k*shade for k in base)
            pixels.extend((rgb[0],rgb[1],rgb[2],alpha))
    return image_from_pixels(species+'_leaves',pixels,512,directory+'/'+species+'_leaves.png')

def tree(species,variant,bark,leaves):
    seed={'oak':710,'maple':1903,'beech':3209}[species]+variant*7919
    rng=random.Random(seed)
    height={'oak':(14.6,16.4),'maple':(15.4,13.8),'beech':(17.2,15.8)}[species][variant]
    spread={'oak':(4.8,4.1),'maple':(3.7,4.4),'beech':(3.65,4.3)}[species][variant]
    count=10 if species=='oak' else 11 if species=='maple' else 12
    label=species+('_a' if variant==0 else '_b')
    branches=[];tips=[]
    lean=Vector((.32 if variant==0 else -.88,.18 if variant==0 else .61,0))
    trunk=[];radii=[]
    for i in range(17):
        t=i/16;z=height*.96*t
        trunk.append((lean.x*t*t+.10*math.sin(t*8+seed)*t,lean.y*t*t+.075*math.sin(t*11)*t,z))
        radius=height*.016*(1-t)**.80+.012
        if i==0:radius*=1.56
        radii.append(radius)
    branches.append(('trunk',trunk,radii,0))
    for root in range(5):
        angle=root*2.399+variant*.7
        r=height*.023
        branches.append(('root flare',[(math.cos(angle)*r*1.6,math.sin(angle)*r*1.6,.025),
            (math.cos(angle)*r*.83,math.sin(angle)*r*.83,.20),(0,0,.76)], [.020,.085,.095],0))
    for i in range(count):
        t=i/(count-1);angle=i*2.399+variant*.9+rng.uniform(-.32,.32)
        start=Vector(trunk[int((.27+t*.57)*16)])
        radius=spread*(math.sin(math.pi*(.18+t*.72))**.62)*(1+.14*math.cos(angle-variant*1.7))
        tip=Vector((math.cos(angle)*radius+lean.x,math.sin(angle)*radius*.88+lean.y,height*(.53+t*.40)))
        points=[]
        for k in range(7):
            f=k/6;p=start.lerp(tip,f)
            p.z-=math.sin(f*math.pi)*(.28 if species=='oak' else .13)
            p.x+=math.sin(f*math.pi*2+i)*.11*f;points.append(tuple(p))
        base=.105*(1-t*.67)
        branches.append(('primary spreading limb',points,[base*(1-k/7)**.9+.006 for k in range(7)],0))
        for twig in range(4):
            f=.48+twig*.165;origin=Vector(points[min(6,int(f*6))])
            az=angle+(-.85 if twig%2 else .85)+rng.uniform(-.35,.35)
            length=.8+rng.random()*.75
            end=origin+Vector((math.cos(az)*length,math.sin(az)*length,.36+rng.random()*.6))
            end.z=min(end.z,height*.985)
            mid=origin.lerp(end,.5)+Vector((0,0,-.09))
            branches.append(('secondary irregular twig',[tuple(origin),tuple(mid),tuple(end)],[base*.42,base*.22,.006],1))
            tips.append((tuple(end),az))
    levels=[]
    for level in [0,1]:
        parts=[]
        for name,points,radii,detail in branches:
            if level==1 and detail and len(parts)%3==0:continue
            if level==1 and len(points)>4:
                points=points[::2];radii=radii[::2]
            parts.append(tube(label+' '+name+' LOD'+str(level),points,radii,bark,10 if name=='trunk' else 6 if level==0 else 5))
        vertices=[];faces=[];uv=[];normal=[];tints=[]
        # The same deterministic spray positions feed both LODs; mid keeps alternating sprays
        # and expands them slightly. Near cards are sub-metre, with real small-leaf silhouettes.
        rng2=random.Random(seed+99)
        for end,az in tips:
            for j in range(40):
                center=Vector(end)+Vector((rng2.gauss(0,.63),rng2.gauss(0,.58),rng2.gauss(0,.46)))
                center.z=min(height*1.01,max(height*.30,center.z))
                size={'oak':.76,'maple':.70,'beech':.64}[species]*rng2.uniform(.78,1.16)
                a=az+rng2.uniform(-math.pi,math.pi);tilt=rng2.uniform(-.6,.75)
                tint=.84+rng2.random()*.16
                if level==1 and j%2:continue
                if level==1:size*=1.24
                right=Vector((math.cos(a),math.sin(a),.13*math.sin(j)))
                up=Vector((-math.sin(a)*tilt,math.cos(a)*tilt,1)).normalized()
                n=Vector((center.x/spread,center.y/spread,(center.z-height*.61)/(height*.44))).normalized()
                start=len(vertices)
                for sx,sy in [(-1,-1),(1,-1),(1,1),(-1,1)]:
                    vertices.append(tuple(center+right*sx*size*.5+up*sy*size*.39))
                    normal.append(tuple(n));tints.append((tint*.99,tint,tint*.97,1))
                faces.append((start,start+1,start+2,start+3));uv.extend([(0,0),(1,0),(1,1),(0,1)])
        foliage=mesh_object(label+' branch sprays LOD'+str(level),vertices,faces,leaves,uv=uv,
            normals=[normal[vi] for face in faces for vi in face])
        attr=foliage.data.color_attributes['AuthoredWear']
        for i,color in enumerate(tints):attr.data[i].color=color
        parts.append(foliage);levels.append(parts)
        report=export_mesh(parts,label+'_lod'+str(level),export_directory+'/'+label+'_lod'+str(level)+'.obj')
        for obj in parts:obj.hide_render=True
        if level==0:near_height=report['bounds_blender'][1][2]
    return label,levels,near_height

def impostor(label,parts,height,species):
    # Real orthographic Blender render of the near asset, neutral albedo instead of baked sun
    # lighting. Engine time-of-day lighting is applied after sampling the impostor.
    for obj in scene.objects:
        if obj.type=='MESH':obj.hide_render=True
    for obj in parts:obj.hide_render=False
    materials=[]
    for obj in parts:
        for mat in obj.data.materials:
            if mat not in materials:materials.append(mat)
    restore=[]
    for mat in materials:
        nodes=mat.node_tree.nodes;links=mat.node_tree.links
        output=None;texture=None
        for node in nodes:
            if node.bl_idname=='ShaderNodeOutputMaterial':output=node
            if node.bl_idname=='ShaderNodeTexImage':texture=node
        original=output.inputs['Surface'].links[0].from_socket
        emit=nodes.new('ShaderNodeEmission');emit.inputs['Strength'].default_value=1
        if texture:links.new(texture.outputs['Color'],emit.inputs['Color'])
        else:emit.inputs['Color'].default_value=mat.diffuse_color
        if mat.name.endswith('_leaves'):
            transparent=nodes.new('ShaderNodeBsdfTransparent');mix=nodes.new('ShaderNodeMixShader')
            links.new(texture.outputs['Alpha'],mix.inputs[0]);links.new(transparent.outputs[0],mix.inputs[1]);links.new(emit.outputs[0],mix.inputs[2]);links.new(mix.outputs[0],output.inputs['Surface'])
        else:links.new(emit.outputs[0],output.inputs['Surface'])
        restore.append((mat,output,original))
    camera_data=bpy.data.cameras.new(label+'_bake_camera');camera_data.type='ORTHO';camera_data.ortho_scale=height*1.04
    camera=bpy.data.objects.new(label+'_bake_camera',camera_data);scene.collection.objects.link(camera)
    camera.location=(0,-45,height*.52);camera.rotation_euler=(Vector((0,0,height*.52))-camera.location).to_track_quat('-Z','Y').to_euler();scene.camera=camera
    scene.render.resolution_x=512;scene.render.resolution_y=512;scene.render.resolution_percentage=100
    scene.render.image_settings.file_format='PNG';scene.render.image_settings.color_mode='RGBA'
    scene.render.filepath=directory+'/'+label+'_impostor.png'
    bpy.ops.render.render(write_still=True)
    for mat,output,original in restore:mat.node_tree.links.new(original,output.inputs['Surface'])
    for obj in parts:obj.hide_render=True
    image=bpy.data.images.load(scene.render.filepath,check_existing=True);image.pack()
    mat=material('fp_'+species+'_impostor_'+label[-1],(1,1,1,1),image,True)
    h=height*1.04;w=h
    vertices=[(-w/2,0,0),(w/2,0,0),(w/2,0,h),(-w/2,0,h),(0,-w/2,0),(0,w/2,0),(0,w/2,h),(0,-w/2,h)]
    faces=[(0,1,2,3),(4,5,6,7)]
    card=mesh_object(label+' crossed far representation',vertices,faces,mat,uv=[(0,0),(1,0),(1,1),(0,1)]*2,
        normals=[(0,-.25,.97)]*8)
    report=export_mesh([card],label+'_lod2',export_directory+'/'+label+'_lod2.obj');card.hide_render=True
    return report

reports=[]
for species in V3_SPECIES:
    bark_image=surface_texture(species+'_bark',species,directory)
    leaves_image=leaf_atlas(species)
    bark=material('fp_'+species+'_bark',(1,1,1,1),bark_image)
    leaves=material('fp_'+species+'_leaves',(1,1,1,1),leaves_image,True)
    for variant in [0,1]:
        label,levels,height=tree(species,variant,bark,leaves)
        # Save editable geometry before the native render/export stage as well.
        bpy.ops.wm.save_as_mainfile(filepath=ROOT+'/ArtSource/AshValley/forest_pilot_v3.blend')
        far=impostor(label,levels[0],height,species)
        reports.append({'species':species,'variant':variant,'height':height,'near_objects':len(levels[0]),'mid_objects':len(levels[1]),'far':far})
scene['library_report']=json.dumps(reports)
bpy.ops.wm.save_as_mainfile(filepath=ROOT+'/ArtSource/AshValley/forest_pilot_v3.blend')
print(json.dumps({'blend':bpy.data.filepath,'trees':reports},indent=2))
