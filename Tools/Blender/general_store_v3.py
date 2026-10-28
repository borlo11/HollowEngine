"""Blender-authored 12 x 9 m General Store; run through the local safe-mode MCP.

Prepend v3_authoring_common.py. Source coordinates: X across storefront, Y depth,
Z height. OBJ -Z-forward/Y-up followed by Hollow's Z reflection gives the intended
engine X/Y-up/Z-depth, so Blender -Y is the street-facing engine -Z.
"""
scene=new_scene('GeneralStore_V3')
scene['asset_contract']='12x9m walls; ground origin; engine front -Z; original colliders unchanged'
scene['authoring_script']='Tools/Blender/general_store_v3.py'
scene['seed']=370104
directory=ROOT+'/Assets/Textures/AshValley/GeneralStore'
textures={}
for kind in ['brick','stone','paint','floor','shelf','tin','plaster','ceiling','concrete','canvas']:
    textures[kind]=surface_texture('gs_'+kind,kind,directory)
# A neutral original package-label atlas, packed into the editable Blender file.
pixels=[]
for y in range(512):
    for x in range(512):
        cellx=x//128;celly=y//128;u=(x%128)/128;v=(y%128)/128
        base=[(.52,.39,.20),(.54,.49,.33),(.22,.36,.27),(.47,.25,.17)][(cellx+celly)%4]
        label=.19<v<.74 and .08<u<.92
        color=(.78,.74,.60) if label else base
        if label and ((.28<v<.32) or (.57<v<.61) or (.40<v<.44 and .18<u<.81)):color=(.20,.22,.18)
        shade=.94+.06*hash2(x,y);pixels.extend((color[0]*shade,color[1]*shade,color[2]*shade,1))
textures['goods']=image_from_pixels('gs_goods',pixels,512,directory+'/gs_goods.png')
image_from_pixels('gs_goods_normal',[.5,.5,1,1]*(512*512),512,directory+'/gs_goods_normal.png')
mats={}
for name,kind,color in [
    ('brick','brick',(1,1,1,1)),('brick_dark','brick',(.72,.70,.70,1)),('stone','stone',(1,1,1,1)),
    ('paint_cream','paint',(.86,.81,.67,1)),('paint_green','paint',(.30,.40,.33,1)),
    ('wood_floor','floor',(1,1,1,1)),('wood_shelf','shelf',(1,1,1,1)),('metal_roof','tin',(1,1,1,1)),
    ('metal_dark',None,(.16,.17,.17,1)),('glass',None,(.60,.67,.66,.14)),('plaster','plaster',(1,1,1,1)),
    ('ceiling','ceiling',(1,1,1,1)),('goods','goods',(1,1,1,1)),('sign',None,(1,1,1,1)),
    ('concrete','concrete',(1,1,1,1)),('canvas','canvas',(1,1,1,1))]:
    mats[name]=material('gs_'+name,color,textures.get(kind))
mats['glass'].node_tree.nodes['Principled BSDF'].inputs['Alpha'].default_value=.14
mats['glass'].surface_render_method='DITHERED'
sign=bpy.data.images.load(ROOT+'/Assets/Textures/AshValley/Signs/shop_0.png',check_existing=True);sign.pack()
node=mats['sign'].node_tree.nodes.new('ShaderNodeTexImage');node.image=sign
mats['sign'].node_tree.links.new(node.outputs['Color'],mats['sign'].node_tree.nodes['Principled BSDF'].inputs['Base Color'])

def block(name,c,size,surface,bevel=.008,tint=(1,1,1,1)):
    return box(name,c,size,mats[surface],bevel,tint)

def pane(name,x0,x1,y,z0,z1,surface='glass'):
    return mesh_object(name,[(x0,y,z0),(x1,y,z0),(x1,y,z1),(x0,y,z1)],[(0,1,2,3)],mats[surface],
        uv=[(0,0),(1,0),(1,1),(0,1)])

# Real thickness, open front aperture, separate lintels and foundations. No wall spans the entry.
block('floorboards structural floor',(0,0,-.045),(11.8,8.8,.14),'wood_floor',0)
for side in [-1,1]:
    block('load bearing side brickwork', (side*5.86,0,2.1),(.28,9,4.2),'brick',.012)
    block('stone foundation side',(side*5.89,0,.13),(.32,9,.26),'stone',.015)
block('rear brick wall',(0,4.36,2.1),(11.5,.28,4.2),'brick',.01)
block('inside rear plaster',(0,4.205,2.03),(11.38,.025,3.86),'plaster',0)
block('upper front masonry lintel',(0,-4.36,3.66),(12,.28,1.08),'brick',.008)
for x in [-5.82,-1.16,1.16,5.82]:
    block('brick storefront pier',(x,-4.36,1.60),(.36,.28,3.20),'brick',.009)
    block('pier stone foot',(x,-4.40,.16),(.43,.34,.32),'stone',.01)
for side in [-1,1]:
    x=side*3.48
    block('window bulkhead brickwork',(x,-4.36,.37),(4.28,.28,.74),'brick',.009)
    block('window stone sill',(x,-4.51,.77),(4.40,.35,.10),'stone',.015)
    # Recessed window: frame depth, sill, head and narrow mullions have separate geometry.
    for z in [.87,2.91]:block('display window horizontal joinery',(x,-4.49,z),(4.34,.22,.095),'paint_cream')
    for dx in [-2.12,-1.055,0,1.055,2.12]:block('painted window mullion',(x+dx,-4.49,1.89),(.060,.16,2.02),'paint_cream',.005)
    block('window upper transom bar',(x,-4.50,2.43),(4.27,.17,.055),'paint_cream',.004)
    pane('thin clear shop glazing',x-2.09,x+2.09,-4.425,.91,2.86)
    block('recessed display platform',(x,-3.64,.90),(3.96,1.10,.12),'wood_shelf')
    for leg in [-1,1]:block('window table legs',(x+leg*1.57,-3.55,.45),(.08,.72,.88),'wood_shelf')
    # Localized damp/wear under window corners, aligned with actual water paths.
    for corner in [-1,1]:block('rain darkened lower pier',(x+corner*1.99,-4.506,.43),(.085,.015,.42),'brick_dark',0)

# Recessed, open commercial entry. Door leaves are held against the reveals; the original
# collider opening (-1.02..1.02) remains free at walking height.
for side in [-1,1]:
    block('recess brick return',(side*1.06,-3.98,1.51),(.12,.74,3.02),'brick_dark',.006)
    block('deep entrance casing',(side*.98,-4.52,1.53),(.10,.19,3.06),'paint_cream')
    for y in [-4.34,-3.40]:block('open door stile',(side*.95,y,1.35),(.065,.07,2.70),'paint_green')
    for z in [.30,2.63]:block('open door rail',(side*.95,-3.87,z),(.065,.99,.48 if z<1 else .14),'paint_green')
    mesh_object('open glazed door leaf',[(side*.95,-4.30,.56),(side*.95,-3.44,.56),(side*.95,-3.44,2.54),(side*.95,-4.30,2.54)],[(0,1,2,3)],mats['glass'],uv=[(0,0),(1,0),(1,1),(0,1)])
    block('door bottom kick plate',(side*.916,-3.87,.28),(.012,.90,.24),'metal_dark',.002)
    tube('vertical brass pull',[(side*.90,-4.1,1.04),(side*.90,-4.1,1.40)],[.014,.014],mats['metal_dark'],8)
block('entrance head casing',(0,-4.51,3.05),(2.04,.2,.11),'paint_cream')
block('low worn threshold',(0,-4.41,.018),(1.88,.44,.036),'concrete',.008)
block('entry stone surround',(0,-3.91,3.11),(2.05,.95,.12),'stone')
pane('small entrance transom',-.88,.88,-3.42,2.76,2.99)

# Modest Appalachian commercial cornice: readable courses and a shallow pitched metal roof.
for y,z,sx,sy,sz in [(-4.52,3.19,12.16,.40,.11),(-4.51,4.12,12.30,.45,.14),(-4.52,4.27,12.42,.56,.12)]:
    block('projecting painted cornice',(0,y,z),(sx,sy,sz),'paint_cream',.014)
for x in [-5.74,-4.32,-2.88,-1.44,0,1.44,2.88,4.32,5.74]:
    block('cornice support block',(x,-4.53,4.00),(.13,.32,.18),'paint_cream')
block('green signboard surround',(0,-4.57,3.61),(7.08,.10,.64),'paint_green',.014)
pane('original Ash Valley General Store sign',-3.43,3.43,-4.634,3.34,3.88,'sign')
verts=[(-6.15,-4.5,4.29),(6.15,-4.5,4.29),(-6.15,.5,4.94),(6.15,.5,4.94),(-6.15,4.55,4.28),(6.15,4.55,4.28)]
mesh_object('shallow pitched standing seam roof',verts,[(0,1,3,2),(2,3,5,4)],mats['metal_roof'])
for x in [i*.52-5.98 for i in range(24)]:
    tube('standing roof seam',[(x,-4.5,4.315),(x,.5,4.96),(x,4.55,4.30)],[.010,.010,.010],mats['metal_roof'],4)
for side in [-1,1]:
    tube('roof gutter',[(side*6.03,-4.49,4.18),(side*6.03,4.55,4.18)],[.065,.065],mats['metal_dark'],10)
    tube('downspout offset and outlet',[(side*5.92,-4.45,4.18),(side*5.92,-4.15,3.96),(side*5.92,-4.15,.34),(side*5.92,-4.36,.18)],[.045]*4,mats['metal_dark'],8)
    block('awnings support above window',(side*3.48,-4.95,3.00),(4.42,1.15,.11),'canvas')
    for edge in [-1,1]:
        tube('awning angled steel brace',[(side*3.48+edge*2.03,-4.5,2.65),(side*3.48+edge*2.03,-5.48,2.94)],[.018,.018],mats['metal_dark'],6)
block('tin interior ceiling',(0,0,3.91),(11.5,8.5,.06),'ceiling',0)

# Visible shelves and counters: repeated construction, varied stocking, no objects in the entry.
for x in [-4.75,4.75]:
    for y in [-.3,2.1]:
        for z in [.42,1.08,1.74,2.40]:block('stock shelf board',(x,y,z),(1.62,1.05,.065),'wood_shelf')
        for dx in [-.74,.74]:block('shelf vertical post',(x+dx,y,1.40),(.065,.95,2.78),'paint_green')
for z in [.43,1.10,1.77,2.44]:block('rear provisions shelf',(0,3.62,z),(3.0,.85,.065),'wood_shelf')
for x in [-1.44,1.44]:block('rear shelf upright',(x,3.62,1.43),(.08,.84,2.86),'paint_green')
block('wood service counter carcass',(2.65,-.70,.53),(2.64,.92,1.06),'wood_shelf')
block('service countertop',(2.65,-.70,1.105),(2.82,1.07,.09),'wood_floor')
block('cash register base',(2.55,-.68,1.22),(.40,.37,.18),'metal_dark',.025)
block('cash register display',(2.55,-.62,1.39),(.30,.09,.17),'paint_cream',.01)
for x in [-3.48,3.48]:
    text_object('painted window label','LOCAL GOODS' if x<0 else 'HARDWARE', (x,-4.465,2.54),.18,mats['paint_cream'])
text_object('entrance hours plaque','OPEN',(.55,-4.56,2.10),.17,mats['paint_cream'])

def product(name,x,y,z,kind,index):
    mat=mats['goods']
    if kind=='bottle':
        radius=.047+RNG.random()*.018;h=.25+RNG.random()*.08
        obj=tube(name,[(x,y,z),(x,y,z+.04),(x,y,z+h*.66),(x,y,z+h*.79),(x,y,z+h)],[radius*.85,radius,radius,radius*.45,radius*.43],mat,8)
    elif kind=='tin':
        obj=tube(name,[(x,y,z),(x,y,z+.17)],[.067,.067],mat,10)
        block('tin lid',(x,y,z+.176),(.13,.13,.012),'metal_roof',.008)
    else:
        obj=block(name,(x,y,z+.14),(.13+RNG.random()*.06,.14,.28),'goods',.008)
    # Package atlas, different original muted label regions.
    layer=obj.data.uv_layers.active;cx=(index%4)/4;cy=((index//4)%4)/4
    zlo=min(v.co.z for v in obj.data.vertices);zhi=max(v.co.z for v in obj.data.vertices)
    xlo=min(v.co.x for v in obj.data.vertices);xhi=max(v.co.x for v in obj.data.vertices)
    ylo=min(v.co.y for v in obj.data.vertices);yhi=max(v.co.y for v in obj.data.vertices)
    for poly in obj.data.polygons:
        for li in poly.loop_indices:
            p=obj.data.vertices[obj.data.loops[li].vertex_index].co
            if kind in ['bottle','tin']:u=(math.atan2(p.y-y,p.x-x)+math.pi)/(2*math.pi)
            elif abs(poly.normal.x)>.5:u=(p.y-ylo)/max(.001,yhi-ylo)
            else:u=(p.x-xlo)/max(.001,xhi-xlo)
            v=(p.z-zlo)/max(.001,zhi-zlo)
            layer.data[li].uv=(cx+.02+u*.21,cy+.02+v*.21)

for side in [-1,1]:
    for row in range(2):
        for i in range(14):product('window provisions',side*3.48-1.64+i*.25,-3.25-row*.33,.98,['bottle','box','tin'][(i+row)%3],i+row*7)
    for shelf in range(4):
        for bay in [-.3,2.1]:
            for i in range(8):product('shelf provisions',side*4.75-.62+i*.18,bay-.20,.47+shelf*.66,['tin','box','bottle'][(i+shelf)%3],i+shelf*5)
for shelf in range(4):
    for i in range(13):product('rear wall stocked provisions',-1.25+i*.20,3.42,.48+shelf*.67,['bottle','tin','box'][(i+shelf)%3],i+shelf*3)
# Sidewalk crates are beside the display, clear of the central route.
for x,y in [(-5.05,-5.18),(5.12,-5.08)]:
    for dx in [-.37,.37]:block('crate end board',(x+dx,y,.32),(.045,.60,.48),'wood_shelf')
    for z in [.13,.31,.49]:
        for side in [-1,1]:block('open crate horizontal slat',(x,y+side*.30,z),(.76,.035,.12),'wood_shelf')
    block('crate bottom',(x,y,.08),(.77,.62,.06),'wood_shelf')
for x in [-5.65,5.65]:
    block('cast porch lamp backplate',(x,-4.54,2.82),(.14,.04,.22),'metal_dark')
    block('weathered metal porch lamp hood',(x,-4.70,2.93),(.26,.28,.08),'metal_dark',.025)
    block('porch fixture diffuser',(x,-4.70,2.83),(.14,.17,.13),'paint_cream',.012)

objects=[o for o in scene.objects if o.type=='MESH']
report=export_mesh(objects,'GeneralStore_V3',ROOT+'/Assets/Models/AshValley/general_store/general_store_v3.obj')
scene['export_report']=json.dumps(report)
bpy.ops.wm.save_as_mainfile(filepath=ROOT+'/ArtSource/AshValley/general_store_v3.blend')
print(json.dumps({'asset':'GeneralStore_V3','blend':bpy.data.filepath,'export':report},indent=2))
