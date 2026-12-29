"""Ray-traced renders of the whole KUT-1 from the real design files (Blender Cycles, runs on the phone).
  case.glb   A10 CAD assembly                (viewer/assets, metres, CAD axes after import)
  pcb.glb + bodies.glb   board P131 from KiCad + procedural packages
  strap.glb  strap_real.py output (mm, CAD axes) ; dial.png = kam/studio/dial.png
usage: blender -b -P render_watch.py -- OUT view [res samples [mat]]
   view: hero front side back strap pcb pcb_back exploded turntable:N      mat: ti | bronze | ss
"""
import bpy, sys, math, os
from mathutils import Vector, Euler
A = sys.argv[sys.argv.index('--')+1:]
OUT, VIEW = A[0], A[1]; RES = int(A[2]) if len(A) > 2 else 1200; SAMPLES = int(A[3]) if len(A) > 3 else 48; MAT = A[4] if len(A) > 4 else 'ti'
AS = '/home/jemko/watch1/hw/watch1/viewer/assets/'
bpy.ops.wm.read_factory_settings(use_empty=True)
sc = bpy.context.scene

def load(path):
    before = set(bpy.data.objects)
    bpy.ops.import_scene.gltf(filepath=path)
    return [o for o in bpy.data.objects if o not in before]

case = load(AS+'case.glb')
pcbo = load(AS+'pcb.glb') + load(AS+'bodies.glb')
strap = load(AS+'strap.glb')

# ---- placement (CAD frame, metres)
root = bpy.data.objects.new('pcbroot', None); sc.collection.objects.link(root); root.location = (-0.1, 0.1, 0.00525)
for o in pcbo:
    if o.parent is None: o.parent = root
sroot = bpy.data.objects.new('strap_root', None); sc.collection.objects.link(sroot)
sroot.rotation_euler = Euler((-math.pi/2, 0, 0)); sroot.scale = (.001, .001, .001)
for o in strap:
    if o.parent is None: o.parent = sroot

# ---- materials
def principled(name, color, rough=.5, metal=0.0, **kw):
    m = bpy.data.materials.new(name); m.use_nodes = True; b = m.node_tree.nodes['Principled BSDF']
    b.inputs['Base Color'].default_value = (*color, 1); b.inputs['Roughness'].default_value = rough; b.inputs['Metallic'].default_value = metal
    for k, v in kw.items():
        if k in b.inputs: b.inputs[k].default_value = v
    return m
def brushed(name, color, rough=.32, scale=900.0, bump=.015):
    m = principled(name, color, rough, 1.0, **{'Anisotropic': .55})
    nt = m.node_tree; b = nt.nodes['Principled BSDF']
    tc = nt.nodes.new('ShaderNodeTexCoord'); mp = nt.nodes.new('ShaderNodeMapping'); mp.inputs['Scale'].default_value = (scale, 3, scale)
    nz = nt.nodes.new('ShaderNodeTexNoise'); nz.inputs['Scale'].default_value = 1.0; nz.inputs['Detail'].default_value = 6
    bp = nt.nodes.new('ShaderNodeBump'); bp.inputs['Strength'].default_value = bump; bp.inputs['Distance'].default_value = .0002
    nt.links.new(tc.outputs['Object'], mp.inputs['Vector']); nt.links.new(mp.outputs['Vector'], nz.inputs['Vector'])
    nt.links.new(nz.outputs['Fac'], bp.inputs['Height']); nt.links.new(bp.outputs['Normal'], b.inputs['Normal'])
    return m
CASEMAT = {'ti': ((.62, .63, .66), .30), 'bronze': ((.78, .46, .22), .30), 'ss': ((.80, .81, .83), .24)}[MAT]
M = {
    'case': brushed('case_'+MAT, CASEMAT[0], CASEMAT[1]),
    'peek': principled('peek', (.30, .22, .13), .55),
    'glass': None,
    'steel': brushed('steel', (.75, .76, .78), .28, 300, .008),
    'rubber': principled('rubber', (.015, .015, .017), .8),
    'flex': principled('flex', (.65, .38, .08), .45),
    'copper': principled('copper', (.72, .38, .17), .28, 1.0),
    'cell': principled('cell', (.07, .17, .42), .4, .2),
    'dark': principled('dark', (.02, .02, .022), .5),
    'silver': principled('silver', (.72, .73, .75), .28, 1.0),
    'magnet': principled('magnet', (.42, .43, .45), .35, 1.0),
    'screen': principled('screen_off', (.005, .005, .006), .15),
}
def make_glass():
    m = bpy.data.materials.new('sapphire'); m.use_nodes = True; nt = m.node_tree
    for n in list(nt.nodes): nt.nodes.remove(n)
    out = nt.nodes.new('ShaderNodeOutputMaterial'); g = nt.nodes.new('ShaderNodeBsdfGlass'); t = nt.nodes.new('ShaderNodeBsdfTransparent'); mx = nt.nodes.new('ShaderNodeMixShader'); lp = nt.nodes.new('ShaderNodeLightPath')
    g.inputs['IOR'].default_value = 1.77; g.inputs['Roughness'].default_value = 0.0
    mx2 = nt.nodes.new('ShaderNodeMixShader'); mx2.inputs['Fac'].default_value = .012
    nt.links.new(g.outputs['BSDF'], mx2.inputs[2]); nt.links.new(t.outputs['BSDF'], mx2.inputs[1])
    nt.links.new(lp.outputs['Is Shadow Ray'], mx.inputs['Fac']); nt.links.new(mx2.outputs['Shader'], mx.inputs[1]); nt.links.new(t.outputs['BSDF'], mx.inputs[2]); nt.links.new(mx.outputs['Shader'], out.inputs['Surface']); return m
M['glass'] = make_glass()
def role(n):
    if n in ('midcase', 'crown', 'axle', 'badge'): return 'case'
    if n == 'washer' or n.startswith('screw'): return 'steel'
    if n == 'back': return 'peek'
    if n in ('crystal', 'window'): return 'glass'
    if n == 'screen': return 'screen'
    if n == 'cell': return 'cell'
    if n == 'RX_coil': return 'copper'
    if n.startswith(('flex', 'crown_flex', 'tail_', 'jumper')): return 'flex'
    if n.startswith(('gasket', 'vent', 'sound_cover', 'speaker_vent', 'seal_proxy', 'front_bond', 'rear_bond', 'badge_bond', 'optical_mask')): return 'rubber'
    if n.startswith('mic'): return 'silver'
    if n == 'magnet': return 'magnet'
    return 'dark'
HIDE = ('board', 'seal_proxy')
for o in case:
    if o.type != 'MESH': continue
    base = o.name.split('.')[0]
    if base in HIDE or base.endswith(('_space', '_proxy')) or base in ('sensor', 'carrier0', 'carrier1', 'pad0', 'pad1'): o.hide_render = True; o.hide_viewport = True; continue
    o.data.materials.clear(); o.data.materials.append(M[role(base)])
    for p in o.data.polygons: p.use_smooth = True
# strap objects: keep the glb leather textures, tune them, steel for the buckle
for o in strap:
    if o.type != 'MESH': continue
    if o.name.startswith('buckle'):
        o.data.materials.clear(); o.data.materials.append(brushed('buckle_ti', CASEMAT[0], .26, 500, .01)); continue
    for m in o.data.materials:
        if not m: continue
        b = m.node_tree.nodes.get('Principled BSDF')
        if b:
            b.inputs['Roughness'].default_value = .55
            if 'Specular IOR Level' in b.inputs: b.inputs['Specular IOR Level'].default_value = .35
            if 'Coat Weight' in b.inputs: b.inputs['Coat Weight'].default_value = .08
        if m.node_tree.nodes.get('grain') is None and not o.name.startswith('buckle'):
            nt = m.node_tree; b2 = nt.nodes['Principled BSDF']
            tcn = nt.nodes.new('ShaderNodeTexCoord'); nzn = nt.nodes.new('ShaderNodeTexNoise'); nzn.name = 'grain'; nzn.inputs['Scale'].default_value = 5.0; nzn.inputs['Detail'].default_value = 10; nzn.inputs['Roughness'].default_value = .65
            vor = nt.nodes.new('ShaderNodeTexVoronoi'); vor.inputs['Scale'].default_value = 3.2; vor.feature = 'DISTANCE_TO_EDGE'
            mixn = nt.nodes.new('ShaderNodeMath'); mixn.operation = 'ADD'
            bpn = nt.nodes.new('ShaderNodeBump'); bpn.inputs['Strength'].default_value = 1.0; bpn.inputs['Distance'].default_value = .002
            nt.links.new(tcn.outputs['Object'], nzn.inputs['Vector']); nt.links.new(tcn.outputs['Object'], vor.inputs['Vector'])
            nt.links.new(nzn.outputs['Fac'], mixn.inputs[0]); nt.links.new(vor.outputs['Distance'], mixn.inputs[1]); nt.links.new(mixn.outputs['Value'], bpn.inputs['Height']); nt.links.new(bpn.outputs['Normal'], b2.inputs['Normal'])
        # alpha-cut the holes
        if m.get('blend_set') is None:
            m['blend_set'] = 1
        try: m.surface_render_method = 'DITHERED'
        except Exception: pass
# PCB: opaque black mask, matte IC bodies
for o in pcbo:
    if o.type != 'MESH': continue
    for m in o.data.materials:
        if m and m.node_tree:
            b = m.node_tree.nodes.get('Principled BSDF')
            if not b: continue
            if b.inputs['Alpha'].default_value < 1.0 and b.inputs['Base Color'].default_value[0] < .08: b.inputs['Alpha'].default_value = 1.0; b.inputs['Roughness'].default_value = .5
            c0 = b.inputs['Base Color'].default_value
            if abs(c0[0]-.5) < .01 and abs(c0[1]-.5) < .01 and b.inputs['Metallic'].default_value > .9:     # board body: black matte mask
                b.inputs['Base Color'].default_value = (.016, .017, .02, 1); b.inputs['Metallic'].default_value = 0.0; b.inputs['Roughness'].default_value = .5
            elif abs(c0[0]-.645) < .01 and abs(c0[2]-.572) < .01:                                            # pads / zones: ENIG gold
                b.inputs['Base Color'].default_value = (.83, .62, .25, 1); b.inputs['Roughness'].default_value = .3
            if m.name == 'part_ic' and 'Specular IOR Level' in b.inputs: b.inputs['Specular IOR Level'].default_value = .15
            if m.name.startswith(('part_ic', 'part_conn', 'part_die')): b.inputs['Roughness'].default_value = .6
            if 'Specular IOR Level' in b.inputs and b.inputs['Metallic'].default_value < .5: b.inputs['Specular IOR Level'].default_value = .3
# PCB: tidy the metals
for o in pcbo:
    if o.type != 'MESH': continue
    for m in o.data.materials:
        if m and m.node_tree:
            b = m.node_tree.nodes.get('Principled BSDF')
            if b and b.inputs['Metallic'].default_value > .5: b.inputs['Roughness'].default_value = min(b.inputs['Roughness'].default_value, .35)

bpy.context.view_layer.update()
# ---- dial disc on the screen, textured with the real dial, glowing a little
scr = [o for o in case if o.name.split('.')[0] == 'screen'][0]
bb = [scr.matrix_world @ Vector(c) for c in scr.bound_box]
cx = sum(v.x for v in bb)/8; cy = sum(v.y for v in bb)/8; ztop = max(v.z for v in bb); rad = (max(v.y for v in bb)-min(v.y for v in bb))/2*.94   # y: the folded flexes at 3 and 9 o'clock widen x
import bmesh
me = bpy.data.meshes.new('dial'); bm = bmesh.new(); bmesh.ops.create_circle(bm, cap_ends=True, cap_tris=False, segments=160, radius=rad)
bmesh.ops.triangulate(bm, faces=bm.faces[:]); uv = bm.loops.layers.uv.new('uv')
for f in bm.faces:
    for lp in f.loops: lp[uv].uv = (lp.vert.co.x/rad*.5+.5, lp.vert.co.y/rad*.5+.5)
bm.to_mesh(me); bm.free()
dial = bpy.data.objects.new('dial', me); sc.collection.objects.link(dial); dial.location = (cx, cy, ztop+.00003)
dm = bpy.data.materials.new('dial'); dm.use_nodes = True; nt = dm.node_tree; b = nt.nodes['Principled BSDF']
tx = nt.nodes.new('ShaderNodeTexImage'); tx.image = bpy.data.images.load(AS+'dial.png')
nt.links.new(tx.outputs['Color'], b.inputs['Base Color']); nt.links.new(tx.outputs['Color'], b.inputs['Emission Color']); b.inputs['Emission Strength'].default_value = 1.6; b.inputs['Roughness'].default_value = .25
dial.data.materials.append(dm)

# ---- studio: dark slate floor, softboxes, camera
allmesh = [o for o in bpy.data.objects if o.type == 'MESH' and not o.hide_render]
def world_bbox(objs):
    pts = [o.matrix_world @ Vector(c) for o in objs for c in o.bound_box]
    return Vector((min(p.x for p in pts), min(p.y for p in pts), min(p.z for p in pts))), Vector((max(p.x for p in pts), max(p.y for p in pts), max(p.z for p in pts)))
mn, mx = world_bbox([o for o in strap if o.type == 'MESH']+[o for o in case if o.type == 'MESH' and not o.hide_render])
floor_z = mn.z - .0005
fl = bpy.data.meshes.new('floor'); fo = bpy.data.objects.new('floor', fl); sc.collection.objects.link(fo)
bm = bmesh.new(); bmesh.ops.create_grid(bm, x_segments=1, y_segments=1, size=.6); bm.to_mesh(fl); bm.free(); fo.location = (0, 0, floor_z)
fm = bpy.data.materials.new('slate'); fm.use_nodes = True; nt = fm.node_tree; b = nt.nodes['Principled BSDF']
tc = nt.nodes.new('ShaderNodeTexCoord'); nz = nt.nodes.new('ShaderNodeTexNoise'); nz.inputs['Scale'].default_value = 90; nz.inputs['Detail'].default_value = 12
cr = nt.nodes.new('ShaderNodeValToRGB'); cr.color_ramp.elements[0].color = (.004, .004, .005, 1); cr.color_ramp.elements[1].color = (.022, .022, .026, 1)
bp = nt.nodes.new('ShaderNodeBump'); bp.inputs['Strength'].default_value = .35
nt.links.new(tc.outputs['Object'], nz.inputs['Vector']); nt.links.new(nz.outputs['Fac'], cr.inputs['Fac']); nt.links.new(cr.outputs['Color'], b.inputs['Base Color']); nt.links.new(nz.outputs['Fac'], bp.inputs['Height']); nt.links.new(bp.outputs['Normal'], b.inputs['Normal']); b.inputs['Roughness'].default_value = .8
if 'Specular IOR Level' in b.inputs: b.inputs['Specular IOR Level'].default_value = .08
fo.data.materials.append(fm)
w = bpy.data.worlds.new('w'); w.use_nodes = True; w.node_tree.nodes['Background'].inputs[0].default_value = (.02, .022, .028, 1); w.node_tree.nodes['Background'].inputs[1].default_value = .12; sc.world = w
def area(name, loc, target, size, energy, color=(1, 1, 1)):
    d = bpy.data.lights.new(name, 'AREA'); d.energy = energy; d.size = size; d.color = color
    o = bpy.data.objects.new(name, d); sc.collection.objects.link(o); o.location = loc
    o.rotation_euler = (Vector(target)-Vector(loc)).to_track_quat('-Z', 'Y').to_euler(); return o
tgt = (0, 0, mn.z*.45)
area('key', (-.32, -.22, .34), tgt, .35, 14, (1.0, .93, .85))
area('fill', (.42, -.15, .12), tgt, .45, 5, (.85, .92, 1.0))
area('rim', (-.10, .40, .25), tgt, .30, 9, (1, 1, 1))
area('top', (.05, -.25, .45), tgt, .5, 3, (1, 1, 1))

if VIEW.startswith('pcb'):
    bpy.data.objects.remove(bpy.data.objects['top'], do_unlink=True)
    for n_, loc, en in (('key', (-.22, -.12, .09), 2.2), ('fill', (.22, -.10, .07), 1.0), ('rim', (0, .22, .09), 1.4)):
        if VIEW == 'pcb_back': loc = (loc[0], loc[1], -loc[2]+.009)
        o_ = bpy.data.objects[n_]; o_.location = loc; o_.data.energy = en; o_.data.size = .22
        o_.rotation_euler = (Vector((0, 0, .0045))-Vector(loc)).to_track_quat('-Z', 'Y').to_euler()
cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam')); sc.collection.objects.link(cam); sc.camera = cam
VIEWS = {   # direction from target, distance (m), target, lens
    'hero': ((.55, -.80, .50), .20, (0, 0, mn.z*.40), 70), 'front': ((0, -.10, 1), .165, (0, 0, .004), 70), 'side': ((1, 0, .06), .24, (0, 0, mn.z*.40), 85),
    'back': ((.45, -.40, -.8), .20, (0, 0, .0), 70), 'strap': ((.2, -1, .9), .14, (0, -.03, mn.z*.2), 80),
    'pcb': ((.1, -.35, 1), .10, (0, 0, .0045), 85), 'pcb_back': ((.1, -.35, -1), .10, (0, 0, .0045), 85), 'exploded': ((.5, -.85, .22), .27, (0, 0, -.006), 62)}
if VIEW.startswith('turntable'): v = ((0, -1, .40), .22, (0, 0, mn.z*.42), 70); N = int(VIEW.split(':')[1])
else: v = VIEWS[VIEW]; N = 1
d = Vector(v[0]).normalized(); cam.data.lens = v[3]; cam.data.clip_start = .005; cam.data.clip_end = 3
if VIEW in ('back', 'pcb_back'): fo.hide_render = True
# only the board for pcb views; exploded lifts the layers
if VIEW.startswith('pcb'):
    for o in case+strap:
        if o.type == 'MESH': o.hide_render = True
    dial.hide_render = True; fo.hide_render = True
if VIEW == 'exploded':
    bpy.data.objects.remove(bpy.data.objects['top'], do_unlink=True); fo.hide_render = True
    lift = {'crystal': .022, 'window': .020, 'dial': .016, 'screen': .014, 'front_bond': .012, 'cell': -.012, 'RX_coil': -.016, 'back': -.026}
    for o in case:
        n = o.name.split('.')[0]
        if o.type == 'MESH' and n in lift: o.location.z += lift[n]
    dial.location.z += lift['dial']
    root.location.z += .004
# camera rig: an empty at the target, camera offset along d, the empty yaws for the turntable
rig = bpy.data.objects.new('rig', None); sc.collection.objects.link(rig); rig.location = v[2]
cam.parent = rig; cam.location = d*v[1]
tr = bpy.data.objects.new('tr', None); sc.collection.objects.link(tr); tr.location = (0, 0, 0)
c = cam.constraints.new('TRACK_TO'); c.target = rig; c.track_axis = 'TRACK_NEGATIVE_Z'; c.up_axis = 'UP_Y'
if N > 1:
    sc.frame_start = 1; sc.frame_end = N
    rig.rotation_euler = (0, 0, 0); rig.keyframe_insert('rotation_euler', frame=1)
    rig.rotation_euler = (0, 0, math.tau*(N-1)/N); rig.keyframe_insert('rotation_euler', frame=N)
    for fc in rig.animation_data.action.layers[0].strips[0].channelbags[0].fcurves if hasattr(rig.animation_data.action, 'layers') else rig.animation_data.action.fcurves:
        for kp in fc.keyframe_points: kp.interpolation = 'LINEAR'

sc.render.engine = 'CYCLES'; cy = sc.cycles; cy.device = 'CPU'; cy.samples = SAMPLES; cy.use_adaptive_sampling = True; cy.adaptive_threshold = .02
cy.max_bounces = 7; cy.glossy_bounces = 5; cy.transmission_bounces = 6; cy.sample_clamp_indirect = 8; cy.caustics_reflective = False; cy.caustics_refractive = False
cy.use_denoising = False   # no OIDN in this Blender build: use more samples instead
sc.render.threads_mode = 'FIXED'; sc.render.threads = 6
sc.render.resolution_x = sc.render.resolution_y = RES; sc.render.resolution_percentage = 100
sc.view_settings.view_transform = 'AgX'; sc.view_settings.look = 'AgX - Medium High Contrast'
sc.render.image_settings.file_format = 'PNG'
if N > 1:
    sc.render.filepath = OUT.rstrip('/')+'/f_'; bpy.ops.render.render(animation=True)
else:
    sc.render.filepath = OUT; bpy.ops.render.render(write_still=True)
print('RENDERED', OUT)
