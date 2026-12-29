"""Blender 5.0 studio illustration. Dial and strap are styling references."""
import bpy as b,sys,os
from mathutils import Vector
from math import pi,sin,cos
os.chdir(os.path.dirname(os.path.abspath(__file__)))
b.ops.wm.read_factory_settings(use_empty=True)
s=b.context.scene
s.render.engine='CYCLES'
s.cycles.samples=16
s.cycles.use_denoising=True
s.render.resolution_x=960
s.render.resolution_y=800
s.view_settings.look='AgX - Medium High Contrast'
def mat(n,c,m=0,r=.4):
    a=b.data.materials.new(n);a.diffuse_color=(*c,1);a.metallic=m;a.roughness=r
    a.use_nodes=True; node=a.node_tree.nodes.get("Principled BSDF");node.inputs["Base Color"].default_value=(*c,1);node.inputs["Metallic"].default_value=m;node.inputs["Roughness"].default_value=r
    return a
steel=mat('satin steel',(.52,.54,.57),.94,.255)
silver=mat('polish',(.77,.79,.82),.89,.21)
gold=mat('champagne',(.96,.64,.29),.68,.22)
ink=mat('midnight',(.003,.022,.023),.29,.31)
black=mat('graphite',(.01,.012,.015))
hide=mat('espresso',(.034,.009,.003),0,.47)
thread=mat('thread',(.20,.082,.032))
def finish(m,r=0):
    o=b.context.object;o.data.materials.append(m)
    if r:
        a=o.modifiers.new('edge','BEVEL');a.width=r;a.segments=4
        o.modifiers.new('normal','WEIGHTED_NORMAL')
    return o
def cube(p,dim,m,r=0,angle=0):
    b.ops.mesh.primitive_cube_add(size=1,location=p)
    o=b.context.object;o.dimensions=dim
    b.ops.object.transform_apply(location=False,rotation=False,scale=True)
    o.rotation_euler.z=angle
    return finish(m,r)
def disc(z,r,h,m):
    b.ops.mesh.primitive_cylinder_add(vertices=192,radius=r,depth=h,location=(0,0,z))
    return finish(m)
for n,m in [('midcase',steel),('crown',silver),('axle',silver),('back',black)]:
    b.ops.wm.stl_import(filepath=os.path.abspath(n+'.stl'))
    o=finish(m,.025)
    b.ops.object.shade_auto_smooth(angle=.55)
    if n=="midcase":
        o.data.materials.append(silver)
        for p in o.data.polygons:
            if p.center.z>7.45 or .3<abs(p.normal.z)<.75:p.material_index=1
for t in [-1,1]:
    cube((0,49.0*t,1.72),(21.9,52,2.5),hide,1.15)
    for i in range(20):
        for x in [-9.4,9.4]:
            cube((x,t*(25+i*2.2),2.98),(.21,1.48,.13),thread,.06)
disc(8.96,21.24,1.0,black)
disc(9.49,18.23,.05,ink)
for radius,m in [(17.95,gold),(16.65,silver)]:
    b.ops.mesh.primitive_torus_add(major_radius=radius,minor_radius=.038,major_segments=192,location=(0,0,9.54))
    finish(m)
for i in range(60):
    a=i*pi/30
    def marker(x,y,w,h,m,z=9.56):
        cube((x*cos(a)+y*sin(a),y*cos(a)-x*sin(a),z),(w,h,.08),m,.02,-a)
    marker(0,17.28,.17 if i%5==0 else .08,.75 if i%5==0 else .44,silver)
    if i%5==0:
        for x in ([-.43,.43] if i==0 else [0]):
            marker(x,14.62,.53 if i==0 else .77,3.3,gold)
for txt,y,size in [('K U T - 1',7.3,1.9),('T O R I N O',-8.5,1.02)]:
    b.ops.object.text_add(location=(0,y,9.57))
    o=finish(silver);o.data.body=txt;o.data.align_x='CENTER';o.data.align_y='CENTER';o.data.size=size
for i,(hour,length,width,m) in enumerate([(10.17,10.7,1.05,gold),(2,14.55,.72,gold),(6.5,16,.13,silver)]):
    a=hour*pi/6
    marker(0,(length-2)/2,width,length+2,m,9.72+i*.13)
disc(10.12,.72,.18,gold)
disc(10.24,.34,.1,black)
cube((0,0,-3.35),(400,400,1),mat('stone',(.018,.022,.029)),.1)
def aim(o):
    o.rotation_euler=(Vector((0,0,4))-o.location).to_track_quat('-Z','Y').to_euler()
b.ops.object.camera_add(location=(86,-77,95))
s.camera=b.context.object;aim(s.camera);s.camera.data.type='ORTHO';s.camera.data.ortho_scale=76
s.world=b.data.worlds.new('studio');s.world.use_nodes=True;s.world.node_tree.nodes["Background"].inputs[0].default_value=(.09,.105,.14,1)
for pos,w,h,p in [((-40,-32,66),65,22,90000),((34,48,44),70,12,115000),((63,-17,18),26,60,42000),((-70,12,18),18,70,33000)]:
    b.ops.object.light_add(type='AREA',location=pos)
    o=b.context.object;aim(o);o.data.shape='RECTANGLE';o.data.size=w;o.data.size_y=h;o.data.energy=p*.25
s.render.filepath=os.path.abspath('KUT1_A10.png')
b.ops.render.render(write_still=True)
