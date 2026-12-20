"""Strap for the viewer, built from the real R1 leather patterns (kam/leather/patterns.py).
Long piece MB1 (wing, braids, 7 holes) and short piece MA2 (buckle side), both M size, 22 mm at the lugs tapering to 18 mm.
Step 1 (system python, needs shapely/ezdxf/pillow): python3 strap_real.py prep   -> /tmp/strap/{MB1,MA2}.{json,png}
Step 2 (Blender):  blender -b -P strap_real.py -- OUT.glb                       -> CAD axes (Z up, +Y twelve, crown +X), mm
"""
import sys, json, math, os
if len(sys.argv) > 1 and sys.argv[1] == 'prep':
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../kam/leather'))
    import patterns as P
    import numpy as np
    from PIL import Image, ImageDraw
    os.makedirs('/tmp/strap', exist_ok=True)
    S = 24
    def polys(g):
        if g.is_empty: return
        if g.geom_type == 'Polygon': yield g
        else:
            for p in g.geoms: yield from polys(p)
    TAN = (190, 136, 94, 255)
    def draw_geom(d, g, H, fill):
        for p in polys(g):
            d.polygon([(x*S, (H-y)*S) for x, y in p.exterior.coords], fill=fill)
            for r in p.interiors: d.polygon([(x*S, (H-y)*S) for x, y in r.coords], fill=TAN)
    from shapely.geometry import Polygon, Point, LineString, box as sbox
    from shapely.ops import unary_union as U
    from shapely import affinity as A
    BURN = (92, 52, 30, 255); FACE = (205, 150, 108, 255); EDGE = (168, 92, 38, 255); THREAD = (242, 229, 200, 255); THREAD_D = (196, 160, 118, 255)
    def star8(x, y, r, ri=None):
        ri = ri or r*.62; pts = []
        for i in range(16):
            a = math.pi*i/8 + math.pi/8; rr = r if i % 2 == 0 else ri
            pts.append((x+rr*math.cos(a), y+rr*math.sin(a)))
        return Polygon(pts)
    def star_mark(x, y, r):                       # outlined 8-point star with an inner one and a centre dot
        o = star8(x, y, r); return U([o.difference(star8(x, y, r*.8, r*.5)), star8(x, y, r*.5, r*.3).difference(star8(x, y, r*.34, r*.2)), Point(x, y).buffer(r*.11)])
    def zig(y, hgt=1.7, x0=4.6, x1=17.4, n=8):    # zig-zag band between two rules
        step = (x1-x0)/n; pts = [(x0+i*step, y+(hgt/2 if i % 2 == 0 else -hgt/2)) for i in range(n+1)]
        tris = [Polygon([(x0+i*step, y-hgt/2), (x0+(i+1)*step, y-hgt/2), (x0+(i+.5)*step, y+hgt/2)]).buffer(-.12) for i in range(0, n, 2)]
        return U([LineString(pts).buffer(.15), LineString([(x0, y+hgt/2+.45), (x1, y+hgt/2+.45)]).buffer(.13), LineString([(x0, y-hgt/2-.45), (x1, y-hgt/2-.45)]).buffer(.13)] + tris)
    def crescent(x, y, r, stars=3):
        # Opens toward lower y (lug / watch case) so MA2 and MB1 crescents face inward toward each other: ( O )
        arc = Point(x, y).buffer(r, quad_segs=32).difference(Point(x, y-r*.28).buffer(r*.92, quad_segs=32)).intersection(sbox(x-r, y-r*.1, x+r, y+r))
        st = [star8(x+dx, y+r*.5+.05, .55, .3) for dx in (-r*.55, 0, r*.55)][:stars]
        return U([arc] + st)
    def crown(x, y, w=11.0):
        h = w*.5; base = sbox(x-w/2, y, x+w/2, y+1.5)
        mid = Polygon([(x, y+1.8+h), (x-w*.14, y+1.9+h*.45), (x, y+1.7), (x+w*.14, y+1.9+h*.45)])
        def side(sg): return Polygon([(x+sg*w*.5, y+2.0+h*.55), (x+sg*w*.18, y+1.7), (x+sg*w*.33, y+1.7), (x+sg*w*.52, y+2.3)])
        dots = U([Point(x+i*w*.2, y+.75).buffer(.17) for i in (-2, -1, 0, 1, 2)])
        return base.difference(dots), U([mid, side(-1), side(1)]), Polygon([(x, y+3.0+h*.1), (x-w*.07, y+2.3+h*.25), (x, y+2.0), (x+w*.07, y+2.3+h*.25)])
    def chevrons(x, y0, y1, w=3.2):
        parts = [LineString([(x-w/2, y0), (x-w/2, y1)]).buffer(.13), LineString([(x+w/2, y0), (x+w/2, y1)]).buffer(.13)]
        yy = y0+1.0
        while yy < y1-1.2: parts.append(LineString([(x-w/2+.2, yy+.8), (x, yy), (x+w/2-.2, yy+.8)]).buffer(.12)); yy += 1.6
        parts.append(Polygon([(x-w/2, y1), (x, y1+1.8), (x+w/2, y1)]).buffer(.0).exterior.buffer(.13))
        return U(parts)
    def dmd(x, y, r): return Polygon([(x, y+r), (x+r*.75, y), (x, y-r), (x-r*.75, y)])
    def runes(word, x, y, h): return P.rune(word, x, y, h)
    def long_art(y0, L):
        f = lambda t: y0+t*L
        out = []; cut = []
        out += [zig(f(.05), 1.5)]
        cb, cl, cd = crown(11, f(.085), 10.0); out += [cb, cl]; cut += [cd]
        out += [runes('kut', 11, f(.178), 2.4), star8(3.6, f(.178), .75, .4), star8(18.4, f(.178), .75, .4), zig(f(.225), 1.6)]
        out += [crescent(11, f(.28), 4.8)]
        for xc in (4.6, 17.4):
            out += [chevrons(xc, f(.45), f(.75), 3.0), dmd(xc, f(.78), 1.6).exterior.buffer(.13), dmd(xc, f(.82), 1.6).exterior.buffer(.13), chevrons(xc, f(.85), f(.93), 3.0)] if False else [chevrons(xc, f(.34), f(.70), 3.0), dmd(xc, f(.72), 1.5).exterior.buffer(.13), dmd(xc, f(.755), 1.5).exterior.buffer(.13), chevrons(xc, f(.77), f(.835), 3.0)]
        out += [runes('umay', 11, f(.346), 1.9), runes('tengri', 11, f(.374), 1.9), runes('bori', 11, f(.4025), 1.9)]
        out += [star_mark(11, f(.905), 2.7)]
        return U(out), U(cut) if cut else None
    def short_art(y0, L):
        f = lambda t: y0+t*L
        out = []
        out += [crescent(11, f(.12), 5.2, 3), zig(f(.30), 1.7), zig(f(.37), 1.7)]
        out += [runes('tengri', 11, f(.50), 3.0), runes('kut', 11, f(.58), 3.0)]
        out += [star_mark(11, f(.70), 2.5)]
        out += [LineString([(11+6.2*math.cos(math.radians(a)), f(.66)+5.0*math.sin(math.radians(a))) for a in range(15, 80, 5)]).buffer(.13), LineString([(11-6.2*math.cos(math.radians(a)), f(.66)+5.0*math.sin(math.radians(a))) for a in range(15, 80, 5)]).buffer(.13)]
        return U(out), None
    def resample(line, step):
        ls = LineString(line); n = max(int(ls.length/step), 1); return [ls.interpolate(i*step) for i in range(n+1)]
    for pid in ['MB1', 'MA2']:
        q = P.parts[pid]; g = q.g; W = 22; H = math.ceil(q.h)
        rng = np.random.default_rng(1)
        n = rng.normal(0, 1, (H*S//6, W*S//6)); n = np.array(Image.fromarray(((n-n.min())/(n.max()-n.min())*255).astype('uint8')).resize((W*S, H*S), Image.BICUBIC)).astype(float)/255
        t = (n-.5)*.09+rng.normal(0, 1, (H*S, W*S))*0.03
        col = np.array(FACE[:3], float); base = np.zeros((H*S, W*S, 4), np.uint8)
        for c in range(3): base[..., c] = np.clip(col[c]*(1+t), 0, 255)
        base[..., 3] = 255
        im = Image.fromarray(base, 'RGBA'); d = ImageDraw.Draw(im)
        # burnished edge band
        edge = g.difference(g.buffer(-1.1))
        draw_geom(d, edge, H, EDGE)
        art, cut = (long_art(14, 120) if pid == 'MB1' else short_art(14, 75))
        draw_geom(d, art, H, BURN)
        if cut is not None: draw_geom(d, cut, H, FACE)
        # saddle stitching: thick oval dashes, slanted, along the SEAM lines
        for kind, line in [x for x in q.guide if x[0] == 'SEAM']:
            if len(line) < 3: continue
            ls = LineString(line); L = ls.length; k = int(L/3.6)
            for i in range(k):
                p0 = ls.interpolate(i*3.6+.2); p1 = ls.interpolate(min(i*3.6+2.9, L-.01))
                dx, dy = p1.x-p0.x, p1.y-p0.y; ll = math.hypot(dx, dy) or 1; nx, ny = -dy/ll, dx/ll
                cx, cy = (p0.x+p1.x)/2, (p0.y+p1.y)/2
                a = (p0.x+nx*.35, p0.y+ny*.35); b2 = (p1.x-nx*.35, p1.y-ny*.35)
                poly = LineString([a, b2]).buffer(.5, quad_segs=6)
                draw_geom(d, poly.buffer(.2), H, THREAD_D); draw_geom(d, poly, H, THREAD)
        for x, y, dm in q.holes:
            d.ellipse([(x-dm/2*1.12)*S, (H-y-dm/2*1.12)*S, (x+dm/2*1.12)*S, (H-y+dm/2*1.12)*S], fill=(0, 0, 0, 0))
        for r in g.interiors: d.polygon([(x*S, (H-y)*S) for x, y in r.coords], fill=(0, 0, 0, 0))
        im.save(f'/tmp/strap/{pid}.png')
        json.dump({'id': pid, 'w': W, 'h': H, 'ph': q.h, 'outline': [list(c) for c in g.exterior.coords]}, open(f'/tmp/strap/{pid}.json', 'w'))
    ki = Image.new('RGBA', (22*S, 7*S), FACE); kd = ImageDraw.Draw(ki)
    draw_geom(kd, star_mark(11, 3.5, 2.3), 7, BURN); ki.save('/tmp/strap/keeper_star.png')
    print('prep done'); sys.exit(0)

import bpy, bmesh
from mathutils import Vector
OUT = sys.argv[sys.argv.index('--')+1] if '--' in sys.argv else '/tmp/strap.glb'
b = bpy
for o in list(b.data.objects): b.data.objects.remove(o, do_unlink=True)
sc = b.context.scene

THK = 3.0; OFF = 3.7; WRAP = math.pi*OFF; HOLE = 5; S_HOLE = 66.0   # worn in hole 6 of 7; the tongue lands 66 mm from the lug-side end of the loop
U_HOLE = 14 + 120 - 66 + 6*HOLE - 14
U1 = U_HOLE - WRAP - (89.0 - S_HOLE)
Y0, Z0 = 22.6, 1.75                    # lug end, strap centre line (same as the case)
BR = 29.0/33.5                         # ellipse axis ratio z/y of the wrist
FAR = 89.0                             # buckle far bar, distance along the loop from the +Y lug
LTOT = U1 + FAR                        # loop length lug to lug (underneath the case)

def ellipse(Ay):
    Bz = BR*Ay; a0 = math.asin(Y0/Ay); zc = Z0 - Bz*math.cos(a0)
    return Ay, Bz, a0, zc
def arc(Ay, n=4000):
    Ay, Bz, a0, zc = ellipse(Ay); pts = []
    for i in range(n+1):
        th = a0 + (2*math.pi-2*a0)*i/n
        pts.append((Ay*math.sin(th), zc + Bz*math.cos(th)))
    L = [0.0]
    for i in range(1, len(pts)): L.append(L[-1] + math.hypot(pts[i][0]-pts[i-1][0], pts[i][1]-pts[i-1][1]))
    return pts, L
lo, hi = 25.0, 60.0
for _ in range(60):
    mid = (lo+hi)/2
    if arc(mid)[1][-1] > LTOT: hi = mid
    else: lo = mid
AY = (lo+hi)/2; CP, CL = arc(AY)
import bisect
def C(s):
    """centre line point and unit tangent at distance s from the +Y lug (straight extension past both ends)"""
    def tan(i, j): return Vector((CP[j][0]-CP[i][0], CP[j][1]-CP[i][1])).normalized()
    if s < 0: t = tan(0, 1); return Vector(CP[0]) + t*s, t, None
    if s > CL[-1]: t = tan(len(CP)-2, len(CP)-1); return Vector(CP[-1]) + t*(s-CL[-1]), t, None
    i = max(min(bisect.bisect_left(CL, s), len(CL)-1), 1)
    f = (s-CL[i-1])/(CL[i]-CL[i-1]); p = Vector(CP[i-1])*(1-f) + Vector(CP[i])*f
    return p, tan(i-1, i), None
def outward(p, tt):
    n = Vector((tt.y, -tt.x));
    mid = Vector((0, ellipse(AY)[3]))
    if (n.dot(p-mid)) < 0: n = -n
    return n
def smooth(x): x = min(max(x, 0.0), 1.0); return x*x*(3-2*x)

def pos(piece, y):
    """3D centre of the strip at flat length y (mm from the folded end), plus the 3 axes (x across, t along, n top-face normal)"""
    u = y - 14.0
    X = Vector((1, 0, 0))
    def at(s, off):
        p, tt, _ = C(s); n = outward(p, tt)
        return Vector((0, p.x, p.y)) + Vector((0, n.x, n.y))*off
    if piece == 'short':
        s = u; off = 0.0; p = at(s, off)
        eps = .05; q = at(s+eps, 0.0); t = (q-p).normalized()
        n = Vector((0, *outward(*C(s)[:2]))); x = t.cross(n).normalized(); return p, x, t, n
    # long piece
    def raw(u):
        if u <= U1: return FAR+U1-u, -OFF*smooth(u/U1), 0
        if u <= U1+WRAP:
            ph = (u-U1)/OFF; return FAR + OFF*math.sin(ph), -OFF*math.cos(ph), 1
        return FAR - (u-U1-WRAP), OFF, 2
    s, off, reg = raw(u); p = at(s, off)
    e = .05; q = at(*raw(u+e)[:2]); t = (q-p).normalized()
    nn = Vector((0, *outward(*C(s)[:2])))
    if reg == 0: x = t.cross(nn).normalized(); n = x.cross(t).normalized()
    elif reg == 2: x = t.cross(nn).normalized(); n = x.cross(t).normalized()
    else:
        x = pos('long', 14.0+U1-1e-3)[1]; n = x.cross(t).normalized()      # plain bend: no twist
    return p, x, t, n

def half_width(outline, y):
    xs = []
    for (x0, y0), (x1, y1) in zip(outline[:-1], outline[1:]):
        if (y0 <= y < y1) or (y1 <= y < y0):
            xs.append(x0 + (x1-x0)*(y-y0)/(y1-y0))
    return (min(xs), max(xs)) if xs else None

def mat_tex(name, png):
    m = b.data.materials.new(name); m.use_nodes = True; nt = m.node_tree
    for n in list(nt.nodes): nt.nodes.remove(n)
    out = nt.nodes.new('ShaderNodeOutputMaterial'); bs = nt.nodes.new('ShaderNodeBsdfPrincipled'); tx = nt.nodes.new('ShaderNodeTexImage')
    tx.image = b.data.images.load(png); tx.image.colorspace_settings.name = 'sRGB'
    nt.links.new(tx.outputs['Color'], bs.inputs['Base Color']); nt.links.new(tx.outputs['Alpha'], bs.inputs['Alpha'])
    bs.inputs['Roughness'].default_value = .62; nt.links.new(bs.outputs['BSDF'], out.inputs['Surface'])
    m.blend_method = 'CLIP' if hasattr(m, 'blend_method') else None
    return m
def mat_plain(name, c, r=.5, mt=0.0):
    m = b.data.materials.new(name); m.use_nodes = True; bs = m.node_tree.nodes['Principled BSDF']
    bs.inputs['Base Color'].default_value = (*c, 1); bs.inputs['Roughness'].default_value = r; bs.inputs['Metallic'].default_value = mt; return m
EDGE = mat_plain('leather_edge', (.45, .24, .11), .5)
PLAIN = mat_plain('leather_plain', (.62, .36, .20), .55)
STEEL = mat_plain('steel_brushed', (.78, .79, .81), .32, 1.0)

def build(piece, pid, y0, y1, plain=False, label=None):
    d = json.load(open(f'/tmp/strap/{pid}.json')); H = d['h']; outline = d['outline']
    ys = []; y = y0
    while y < y1: ys.append(y); y += .5 if not (piece == 'long' and 50 < y < 64) else .25
    ys.append(y1)
    M = 12
    bm = bmesh.new(); uvl = bm.loops.layers.uv.new('uv')
    top = []; bot = []
    for y in ys:
        hw = half_width(outline, min(max(y, .01), d['ph']-.01)) or (2, 20)
        p, x, t, n = pos(piece, y); rt = []; rb = []
        for j in range(M+1):
            xf = hw[0] + (hw[1]-hw[0])*j/M
            c = p + x*(xf-11.0)
            rt.append((bm.verts.new(c + n*THK/2), xf, y)); rb.append((bm.verts.new(c - n*THK/2), xf, y))
        top.append(rt); bot.append(rb)
    R = len(ys)
    def quad(vs, uvs, mat):
        try: f = bm.faces.new(vs)
        except ValueError: return
        f.material_index = 2 if plain else mat
        for lp, uv in zip(f.loops, uvs): lp[uvl].uv = uv
    for i in range(R-1):
        for j in range(M):
            a, b2, c2, d2 = top[i][j], top[i][j+1], top[i+1][j+1], top[i+1][j]
            quad([a[0], b2[0], c2[0], d2[0]], [(v[1]/22, v[2]/H) for v in (a, b2, c2, d2)], 0)
            a, b2, c2, d2 = bot[i][j], bot[i][j+1], bot[i+1][j+1], bot[i+1][j]
            quad([a[0], d2[0], c2[0], b2[0]], [(v[1]/22, v[2]/H) for v in (a, d2, c2, b2)], 0)
        for j in (0, M):
            sgn = 1 if j == 0 else -1
            quad([top[i][j][0], top[i+1][j][0], bot[i+1][j][0], bot[i][j][0]][::sgn], [(0, 0)]*4, 1)
    for j in range(M):
        quad([top[0][j][0], bot[0][j][0], bot[0][j+1][0], top[0][j+1][0]], [(0, 0)]*4, 1)
        quad([top[-1][j][0], top[-1][j+1][0], bot[-1][j+1][0], bot[-1][j][0]], [(0, 0)]*4, 1)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
    me = b.data.meshes.new(pid); bm.to_mesh(me); bm.free()
    o = b.data.objects.new(label or ('leather_'+piece), me); sc.collection.objects.link(o)
    o.data.materials.append(mat_tex('leather_'+pid, f'/tmp/strap/{pid}.png')); o.data.materials.append(EDGE); o.data.materials.append(PLAIN)
    for pl in o.data.polygons: pl.use_smooth = True
    return o
build('short', 'MA2', 10.0, 89.0)
build('long', 'MB1', 10.0, 14.0+U1, label='leather_long_a')
build('long', 'MB1', 14.0+U1, 14.0+U1+WRAP, plain=True, label='leather_long_bend')
build('long', 'MB1', 14.0+U1+WRAP, 134.0, label='leather_long_b')

# ---- buckle: frame in line with the short strap, hinge bar, tongue
def frame_at(s, off=0.0):
    p, tt, _ = C(s); n = outward(p, tt)
    return Vector((0, p.x, p.y)) + Vector((0, n.x, n.y))*off, Vector((1, 0, 0)), Vector((0, tt.x, tt.y)), Vector((0, n.x, n.y))
def box(name, s0, s1, x0, x1, o0, o1, mat=STEEL, rad=0.0):
    bm = bmesh.new(); vs = []
    for (s, o_) in ((s0, o0), (s1, o0), (s1, o1), (s0, o1)):
        pass
    cs = []
    for s in (s0, s1):
        p, X, t, n = frame_at(s)
        cs.append((p, X, t, n))
    V = {}
    for a, s in enumerate((s0, s1)):
        p, X, t, n = cs[a]
        for bx, x in enumerate((x0, x1)):
            for bo, o_ in enumerate((o0, o1)):
                V[(a, bx, bo)] = bm.verts.new(p + X*x + n*o_)
    for q in (((0,0,0),(0,0,1),(0,1,1),(0,1,0)), ((1,0,0),(1,1,0),(1,1,1),(1,0,1)), ((0,0,0),(1,0,0),(1,0,1),(0,0,1)),
              ((0,1,0),(0,1,1),(1,1,1),(1,1,0)), ((0,0,0),(0,1,0),(1,1,0),(1,0,0)), ((0,0,1),(1,0,1),(1,1,1),(0,1,1))):
        bm.faces.new([V[k] for k in q])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
    me = b.data.meshes.new(name); bm.to_mesh(me); bm.free()
    o = b.data.objects.new(name, me); sc.collection.objects.link(o); o.data.materials.append(mat)
    bv = o.modifiers.new('bv', 'BEVEL'); bv.width = .3; bv.segments = 2; bv.limit_method = 'ANGLE'
    for pl in o.data.polygons: pl.use_smooth = True
    return o
W2 = 14.0; BAR = 3.0
box('buckle_hinge', 75.4, 78.9, -W2+1.0, W2-1.0, -1.3, 1.3)
box('buckle_far', 88.6, 92.1, -W2, W2, -1.3, 1.3)
box('buckle_side_l', 75.4, 92.1, -W2, -W2+BAR, -1.3, 1.3)
box('buckle_side_r', 75.4, 92.1, W2-BAR, W2, -1.3, 1.3)
# tongue: from the hinge over the tail to the hole it sits in
u_hole = U_HOLE
s_h = FAR - (u_hole-U1-WRAP)
box('buckle_tongue', s_h-.6, 77.0, -1.1, 1.1, OFF+THK/2+.1, OFF+THK/2+1.3)
box('buckle_tongue_tip', s_h-.6, s_h+.6, -1.1, 1.1, OFF-THK/2-.2, OFF+THK/2+1.3)

# ---- keepers: two leather loops round both layers of the short piece (the first carries the star)
KEEP = mat_tex('leather_keeper_star', '/tmp/strap/keeper_star.png'); KFACE = mat_plain('leather_keeper', (.62, .36, .20), .6)
def keeper(name, s_c, star):
    hl = 3.2; zc_ = (OFF+THK/2 - THK/2)/2 + .0; ih = (OFF+THK+.5)/2; iw = 11.3; t_ = 1.5
    cen = (OFF)/2
    bm = bmesh.new(); uvl = bm.loops.layers.uv.new('uv')
    def ring(s, hw, hh):
        p, X, t, n = frame_at(s); c = p + n*cen
        return [bm.verts.new(c + X*x + n*z) for x, z in ((-hw, -hh), (hw, -hh), (hw, hh), (-hw, hh))]
    ro = [ring(s_c+dz, iw+t_, ih+t_) for dz in (-hl, hl)]; ri = [ring(s_c+dz, iw, ih) for dz in (-hl, hl)]
    def q(vs, mat, uvs=None):
        f = bm.faces.new(vs); f.material_index = mat
        if uvs:
            for lp, uv in zip(f.loops, uvs): lp[uvl].uv = uv
    for i in range(4):
        j = (i+1) % 4
        q([ro[0][i], ro[0][j], ro[1][j], ro[1][i]], 0 if (star and i == 2) else 1, [(0, 0), (1, 0), (1, 1), (0, 1)] if (star and i == 2) else None)
        q([ri[0][j], ri[0][i], ri[1][i], ri[1][j]], 1)
        q([ro[0][j], ro[0][i], ri[0][i], ri[0][j]], 1)
        q([ro[1][i], ro[1][j], ri[1][j], ri[1][i]], 1)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
    me = b.data.meshes.new(name); bm.to_mesh(me); bm.free()
    o = b.data.objects.new(name, me); sc.collection.objects.link(o)
    o.data.materials.append(KEEP); o.data.materials.append(EDGE)
    bv = o.modifiers.new('bv', 'BEVEL'); bv.width = .35; bv.segments = 2; bv.limit_method = 'ANGLE'
    for pl in o.data.polygons: pl.use_smooth = True
keeper('leather_keeper_1', 56.0, True); keeper('leather_keeper_2', 44.0, False)

b.ops.object.select_all(action='SELECT')
for o in b.data.objects:
    if o.type == 'MESH':
        b.context.view_layer.objects.active = o
        for m in list(o.modifiers): b.ops.object.modifier_apply(modifier=m.name)
b.ops.object.select_all(action='SELECT')
b.ops.export_scene.gltf(filepath=OUT, export_format='GLB', use_selection=True, export_apply=True, export_yup=False)
print('EXPORTED', OUT, 'loop', LTOT, 'ellipse Ay', AY, 's_hole', s_h)
