import bpy,sys,math,os
from mathutils import Vector
a=sys.argv[1:];mode=a[0];out=a[1];q=float(a[2]) if len(a)>2 else 1;frames=[int(x) for x in a[3].split(',')] if len(a)>3 else None
bpy.ops.wm.read_factory_settings(use_empty=True)
S=bpy.context.scene;S.render.engine='CYCLES';C=S.cycles;C.device='CPU';C.samples=int(72*min(q,1));C.use_denoising=True;C.max_bounces=5
S.render.film_transparent=True;S.view_settings.view_transform='AgX';S.view_settings.look='AgX - Medium High Contrast'
S.render.image_settings.file_format='PNG';S.render.image_settings.color_mode='RGBA';S.render.use_persistent_data=True
W=bpy.data.worlds.new('w');S.world=W;W.use_nodes=True;bg=W.node_tree.nodes['Background'];bg.inputs[0].default_value=(.02,.025,.035,1);bg.inputs[1].default_value=1
def mat(name,**k):
    m=bpy.data.materials.new(name);m.use_nodes=True;b=m.node_tree.nodes['Principled BSDF']
    for n,v in k.items(): b.inputs[n.replace('_',' ')].default_value=v
    return m,b
def soft(loc,to,size,power,col=(1,1,1)):
    d=bpy.data.lights.new('l','AREA');d.shape='RECTANGLE';d.size,d.size_y=size;d.energy=power;d.color=col
    o=bpy.data.objects.new('l',d);S.collection.objects.link(o);o.location=loc;o.rotation_euler=(Vector(to)-Vector(loc)).to_track_quat('-Z','Y').to_euler();return o
def cam(loc,to,lens=50,ortho=None):
    c=bpy.data.cameras.new('c');o=bpy.data.objects.new('c',c);S.collection.objects.link(o);o.location=loc;o.rotation_euler=(Vector(to)-Vector(loc)).to_track_quat('-Z','Y').to_euler();c.lens=lens;S.camera=o;return o
def bump(m,b,scale,strength,kind='noise',stretch=None,dist=.02):
    t=m.node_tree;c=t.nodes.new('ShaderNodeTexCoord');mp=t.nodes.new('ShaderNodeMapping')
    if stretch: mp.inputs['Scale'].default_value=stretch
    n=t.nodes.new('ShaderNodeTexNoise' if kind=='noise' else 'ShaderNodeTexVoronoi');n.inputs['Scale'].default_value=scale
    bp=t.nodes.new('ShaderNodeBump');bp.inputs['Strength'].default_value=strength;bp.inputs['Distance'].default_value=dist
    t.links.new(c.outputs['Object'],mp.inputs[0]);t.links.new(mp.outputs[0],n.inputs['Vector'])
    t.links.new(n.outputs[0],bp.inputs['Height']);t.links.new(bp.outputs[0],b.inputs['Normal']);return n
def save(i):
    S.render.filepath=f'{out}_{i:02d}.png';bpy.ops.render.render(write_still=True)
if mode in('steel','chrome','gold'):
    f=bpy.data.fonts.load(os.path.join(os.environ['FONTS'],'')+dict(steel='SairaExtraCondensed',chrome='Anton',gold='BigShouldersDisplay')[mode]+'.ttf')
    t=bpy.data.curves.new('t','FONT');t.body=os.environ.get('WORD','TOUCHDOWN');t.font=f;t.align_x='CENTER';t.align_y='CENTER';t.size=2
    t.extrude=.16 if mode!='chrome' else .3;t.bevel_depth=.022 if mode!='chrome' else .03;t.bevel_resolution=3;t.space_character=1.04;t.resolution_u=8
    if mode!='gold': t.shear=.18
    o=bpy.data.objects.new('t',t);S.collection.objects.link(o);o.rotation_euler=(math.pi/2,0,0)
    if mode=='steel':
        m,b=mat('s',Base_Color=(.78,.8,.84,1),Metallic=1,Roughness=.3);bump(m,b,9,.12,stretch=(1,60,1),dist=.01)
    elif mode=='chrome':
        m,b=mat('s',Base_Color=(.9,.92,.95,1),Metallic=1,Roughness=.14);bump(m,b,1.2,.05,dist=.05)
    else:
        m,b=mat('s',Base_Color=(.93,.93,.95,1),Metallic=.0,Roughness=.38);bump(m,b,30,.06)
    t.materials.append(m)
    if mode!='gold':
        e,eb=mat('e',Base_Color=(.75,.75,.75,1) if mode=='chrome' else (.09,.1,.12,1),Metallic=.9,Roughness=.28);t.materials.append(e)
    bpy.context.view_layer.update();wd=o.dimensions.x;t.body='TOUCHDOWN';bpy.context.view_layer.update();w=o.dimensions.x;t.body=os.environ.get('WORD','TOUCHDOWN');bpy.context.view_layer.update();px=1800/(w*1.12);rx=round((wd+.12*w)*px)
    # Sides of the letters get the second material: as a mesh, by how they face.
    bpy.context.view_layer.objects.active=o;o.select_set(True);bpy.ops.object.convert(target='MESH')
    if mode!='gold':
        for p in o.data.polygons: p.material_index=1 if abs(p.normal.z)<.35 else 0
    S.render.resolution_x=int(rx*(q if q!=1 else 1));S.render.resolution_y=int(560*(q if q!=1 else 1))
    cam((0,-14,-2.6 if mode!='gold' else -1.4),(0,0,0),lens=36*13.6/(rx/px)*1.0)
    soft((0,-3,7),(0,0,0),(12,2),260 if mode!='gold' else 60);soft((0,-9,-5),(0,0,0),(14,1.5),*((0 if os.environ.get('PASS')=='face' else 900,(1,1,1)) if mode=='chrome' else (800,(1,.5,.16)) if mode=='gold' else (70,)))
    if mode=='gold': soft((0,-6,6),(0,0,0),(10,3),140)
    if os.environ.get('PASS')=='edge':
        for l in list(bpy.data.lights): l.energy=l.energy if l.energy==900 else 0
        bg.inputs[1].default_value=0
    N=9;key=soft((0,-8,0),(0,0,0),(1.6,7),0 if os.environ.get('PASS')=='edge' else 900 if mode!='gold' else 420,(1,1,1) if mode!='gold' else (1,.8,.55))
    for i in frames or range(N):
        x=(-9+18*i/(N-1))*(.35+.65*wd/w);key.location=(x,-7.5,1.5);key.rotation_euler=(Vector((x*.25,0,0))-key.location).to_track_quat('-Z','Y').to_euler();save(i)
if mode=='ball':
    L,R=1.42,.86;nu,nv=160,128;vs,fs=[],[]
    prof=lambda s:R*(max(0,1-s*s))**.72*(1-.06*s*s)
    for i in range(nu+1):
        s=math.sin((i/nu-.5)*math.pi)
        for j in range(nv):
            an=2*math.pi*j/nv;r=prof(s)
            # leather panels: a shallow dip along each of the four seams
            d=abs((an+math.pi/4*0)%(math.pi/2));d=min(d,math.pi/2-d);r*=1-.03*math.exp(-(d/.035)**2)
            vs.append((s*L,r*math.sin(an),r*math.cos(an)))
    for i in range(nu):
        for j in range(nv): fs.append((i*nv+j,i*nv+(j+1)%nv,(i+1)*nv+(j+1)%nv,(i+1)*nv+j))
    me=bpy.data.meshes.new('b');me.from_pydata(vs,[],fs);me.shade_smooth();o=bpy.data.objects.new('b',me);S.collection.objects.link(o)
    m,b=mat('l',Base_Color=(.17,.052,.02,1),Roughness=.42,Specular_IOR_Level=.55);t=m.node_tree
    v=bump(m,b,58,.42,'voronoi',dist=.01)
    n=t.nodes.new('ShaderNodeTexNoise');n.inputs['Scale'].default_value=3.5;r=t.nodes.new('ShaderNodeValToRGB');r.color_ramp.elements[0].color=(.10,.028,.011,1);r.color_ramp.elements[1].color=(.27,.085,.032,1);r.color_ramp.elements[0].position=.3;r.color_ramp.elements[1].position=.7
    t.links.new(n.outputs[0],r.inputs[0]);t.links.new(r.outputs[0],b.inputs['Base Color']);me.materials.append(m)
    lm,_=mat('w',Base_Color=(.82,.8,.75,1),Roughness=.55)
    def tube(pts,rad):
        c=bpy.data.curves.new('c','CURVE');c.dimensions='3D';c.bevel_depth=rad;c.bevel_resolution=4;c.use_fill_caps=True;sp=c.splines.new('NURBS');sp.points.add(len(pts)-1);sp.use_endpoint_u=True;sp.order_u=3
        for p,k in zip(sp.points,pts): p.co=(*k,1)
        c.materials.append(lm);x=bpy.data.objects.new('c',c);S.collection.objects.link(x);x.parent=o
    P=lambda s,an,up:(s*L,(prof(s)+up)*math.sin(an),(prof(s)+up)*math.cos(an))
    for da in(-.028,.028): tube([P(-.36+.72*k/12,da,.012) for k in range(13)],.017)
    for k in range(8):
        s=-.32+.64*k/7;tube([P(s,-.17+.34*j/8,.004+.035*math.sin(math.pi*j/8)**.5) for j in range(9)],.026)
    S.render.resolution_x=int(1000*min(q,1));S.render.resolution_y=int(760*min(q,1))
    piv=bpy.data.objects.new('p',None);S.collection.objects.link(piv);o.parent=piv;piv.rotation_euler=(0,-.28,.5)
    cam((0,-9,.5),(0,0,0),lens=88)
    soft((-4,2.5,4),(0,0,0),(1.5,4),900,(.8,.9,1));soft((4.5,2,3.2),(0,0,0),(1.5,4),1000,(1,.85,.66));soft((-.5,-5,5),(0,0,0),(4,2),260);soft((0,-5,-5),(0,0,0),(5,2),40,(1,.6,.35))
    for i in frames or range(24): o.rotation_euler=(2*math.pi*i/24,0,0);save(i)
