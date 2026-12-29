"""A10, exterior rear. Sensor package outlines and components follow the CAD.
Graphics on the board, traces and LED shapes are illustrative."""
from pathlib import Path
import os
os.chdir(Path(__file__).resolve().parent)
source=Path('studio.py').read_text()
exec(source[:source.index('disc(8.96')].replace("('back',black)","('back',black)]+[('screw'+str(i),steel) for i in range(4)").replace('samples=16','samples=18'))
for o in list(b.context.scene.objects):
    o.location.x*=-1;o.location.z*=-1;o.rotation_euler.y+=pi
letter=mat('silver grey',(.61,.62,.59),.12,.41)
def inkplane(path,xyz,size):
    b.ops.mesh.primitive_plane_add(size=size,location=xyz)
    o=finish(letter.copy());nt=o.data.materials[0].node_tree
    tex=nt.nodes.new('ShaderNodeTexImage');tex.image=b.data.images.load(os.path.abspath(path))
    nt.links.new(tex.outputs['Alpha'],nt.nodes['Principled BSDF'].inputs['Alpha'])
inkplane('back_mark.png',(0,0,2.823),44.8)
X,Y=-.7,1.6
pcb=mat('black mask',(.014,.019,.023),.22,.31)
wire=mat('covered copper',(.066,.069,.070),.4,.31)
for n,m in [('flex',pcb),('sensor',black),('optical_mask',black),('U702_space',black)]+[('C70'+str(i),silver) for i in range(1,5)]:
    b.ops.wm.stl_import(filepath=os.path.abspath(n+'.stl'))
    o=finish(m,.025);o.rotation_euler.y=pi
def ring(r,z,t,m):
    b.ops.mesh.primitive_torus_add(major_radius=r,minor_radius=t,major_segments=160,location=(X,Y,z))
    finish(m)
for r,z,t,m in [(8.99,2.79,.055,steel),(7.63,2.72,.075,silver),(7.43,2.71,.045,black),(6.99,.49,.035,wire)]:
    ring(r,z,t,m)
for i in range(22):
    a=i*pi/11
    o=disc(.497,.14 if i%3 else .21,.045,gold)
    o.location.x=X+6.48*cos(a);o.location.y=Y+6.48*sin(a)
    if abs(sin(a))>.5:
        cube((X+5.59*cos(a),Y+5.59*sin(a),.49),(.069,1.32,.025),wire,.01,a-pi/2)
for i in [-1,1]:
    for j in range(3):
        cube((X+i*(2.35+j*.25),Y-.52,.50),(.069,4.4,.025),wire,.008)
        cube((X+i*(2.35+j*.25)/2,Y-2.72-j*.11,.50),(2.35+j*.25,.06,.025),wire,.008)
inkplane('howling_wolf_cc0.png',(X-4.53,Y,.508),3.40)
cube((X+4.65,Y,1.384),(1.75,1.75,.04),steel,.018)
cube((X+4.65,Y,1.415),(1.25,1.25,.04),gold,.012)
cube((X,Y,1.883),(2.72,4.08,.04),wire,.018)
cube((X,Y,1.915),(2.45,3.89,.04),black,.018)
for k,color in enumerate([(.40,.022,.01),(.015,.12,.07),(.02,.38,.12)]):
    cube((X,Y+1.19*(k-1),1.945),(1.51,.73,.04),mat('optics',color,.36,.13),.018)
    for j in [-1,1]:
        cube((X+j*.98,Y+1.19*(k-1),1.946),(.11,.42,.04),gold)
# The window is represented by a clear face and rim, with the optical area unobscured.
glass=mat('sapphire',(.40,.56,.74),.42,.13)
g=glass.node_tree;pr=g.nodes['Principled BSDF'];tr=g.nodes.new('ShaderNodeBsdfTransparent');mix=g.nodes.new('ShaderNodeMixShader');mix.inputs[0].default_value=.065
g.links.new(tr.outputs[0],mix.inputs[1]);g.links.new(pr.outputs[0],mix.inputs[2]);g.links.new(mix.outputs[0],g.nodes['Material Output'].inputs[0])
o=disc(2.71,8.94,.02,glass);o.location.x=X;o.location.y=Y
exec(source[source.index('cube((0,0,-3.35'):].replace('-3.35','-10.05').replace('86,-77,95','-9,-28,180').replace('0,0,4','0,0,0').replace('ortho_scale=76','ortho_scale=62').replace('KUT1_A10.png','KUT1_A10_rear_marked.png'))
