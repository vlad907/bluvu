import bpy,sys,os
from mathutils import Vector
src=open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'words_and_ball.py')).read().split("if mode in(")[0].replace("a=sys.argv[1:]","a=['none',os.path.join(os.environ['ART'],'a','p'),'1']");exec(src)
S.view_settings.look='AgX - Base Contrast'
C.samples=40;C.volume_bounces=3;C.volume_step_rate=2 if hasattr(C,'volume_step_rate') else 0
bpy.ops.mesh.primitive_cube_add(size=4);o=bpy.context.object
m=bpy.data.materials.new('v');m.use_nodes=True;t=m.node_tree;t.nodes.clear();N=t.nodes.new;L=t.links.new
out_=N('ShaderNodeOutputMaterial');v=N('ShaderNodeVolumePrincipled');v.inputs['Color'].default_value=(.9,.9,.9,1);v.inputs['Anisotropy'].default_value=.2;L(v.outputs[0],out_.inputs['Volume'])
c=N('ShaderNodeTexCoord');n=N('ShaderNodeTexNoise');n.noise_dimensions='4D';n.inputs['Scale'].default_value=.95;n.inputs['Detail'].default_value=9;n.inputs['Roughness'].default_value=.62;n.inputs['Distortion'].default_value=.35;L(c.outputs['Object'],n.inputs['Vector'])
ln=N('ShaderNodeVectorMath');ln.operation='LENGTH';L(c.outputs['Object'],ln.inputs[0])
def M(op,a,b):
    x=N('ShaderNodeMath');x.operation=op
    for i,k in enumerate((a,b)):
        if isinstance(k,(int,float)): x.inputs[i].default_value=k
        else: L(k,x.inputs[i])
    return x.outputs[0]
fall=M('MULTIPLY',ln.outputs['Value'],.42)          # 0 at the middle, .8 near the box
d=M('SUBTRACT',M('MULTIPLY',n.outputs[0],1.75),M('ADD',fall,.42))
L(M('MULTIPLY',M('MAXIMUM',d,0),16),v.inputs['Density']);o.data.materials.append(m)
S.render.resolution_x=S.render.resolution_y=int(sys.argv[1]) if len(sys.argv)>1 else 512
W.node_tree.nodes['Background'].inputs[1].default_value=3
cam((0,-11,0),(0,0,0),lens=88);soft((-5,-3,6),(0,0,0),(3,3),2600);soft((5,3,3),(0,0,0),(3,3),900)
for i in range(6): n.inputs['W'].default_value=i*3.7+1;save(i)
