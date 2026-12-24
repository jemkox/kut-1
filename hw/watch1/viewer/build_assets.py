#!/usr/bin/env python3
"""Build the viewer's 3D assets from the real design files (run on the phone):
  pcb.glb      KiCad export of board P129 (copper, mask, silk, pads, and every part whose stock 3D model is installed)
  bodies.glb   box bodies for the parts without a model, sized from courtyards.csv (width x length x height)
  strap.glb    from render/strap_export.py (run separately with Blender)
  case.glb     copy of cnc/a10/KUT1_A10.glb (the real A10 CAD assembly)
usage: PYTHONPATH=/usr/lib/python3/dist-packages python3 build_assets.py OUTDIR [KICAD3D_DIR]"""
import csv, json, os, re, shutil, struct, subprocess, sys, pathlib
import numpy as np
import pcbnew
here = pathlib.Path(__file__).resolve().parent
root = here.parents[2]
out = pathlib.Path(sys.argv[1]); out.mkdir(parents=True, exist_ok=True)
k3d = pathlib.Path(sys.argv[2] if len(sys.argv) > 2 else os.path.expanduser('~/tools/kicad3d'))
pcbf = root/'hw/watch1/kut1/dfm/P129/watch1.kicad_pcb'
env = dict(os.environ, KICAD9_3DMODEL_DIR=str(k3d))
if os.environ.get('SKIP_EXPORT'): shutil.copy(here/'assets/pcb.glb', out/'pcb.glb')
else: subprocess.run(['kicad-cli', 'pcb', 'export', 'glb', '--subst-models', '--include-pads', '--include-zones', '--include-silkscreen', '--include-soldermask',
                '-o', str(out/'pcb.glb'), str(pcbf)], check=True, env=env, capture_output=True)
shutil.copy(root/'hw/watch1/cnc/a10/KUT1_A10.glb', out/'case.glb')
# which footprints got a real model?
b = pcbnew.LoadBoard(str(pcbf))
have = set()
for f in b.GetFootprints():
    for m in f.Models():
        p = m.m_Filename.replace('${KICAD9_3DMODEL_DIR}', str(k3d))
        if os.path.exists(p): have.add(f.GetReference())
court = {r['ref']: r for r in csv.DictReader(open(root/'hw/watch1/kut1/courtyards.csv'))}
fp = {f.GetReference(): f for f in b.GetFootprints()}
# board surfaces in the glb frame (metres, y up): read the extents of the whole export without parts as the reference
j = json.loads(open(out/'pcb.glb', 'rb').read()[20:20+struct.unpack('<I', open(out/'pcb.glb', 'rb').read()[12:16])[0]])
T = 0.8e-3
def col(ref, f):
    v = f.GetValue().lower()
    if ref.startswith('U'): return 'ic'
    if ref.startswith('C'): return 'cap'
    if ref.startswith(('R',)): return 'res'
    if ref.startswith('L'): return 'ind'
    if ref.startswith(('J',)): return 'conn'
    if ref.startswith(('Y', 'X')): return 'xtal'
    if ref.startswith(('TP', 'AE')): return 'gold'
    return 'ic'
mats = {'ic': ([.035, .035, .04, 1], .42, .05), 'mark': ([.5, .5, .52, 1], .5, 0), 'die': ([.07, .075, .095, 1], .28, .25), 'metal': ([.78, .79, .81, 1], .3, 1.0),
        'gold': ([.85, .65, .25, 1], .25, 1.0), 'shell': ([.62, .63, .66, 1], .35, 1.0), 'conn': ([.06, .06, .065, 1], .5, 0), 'fpc': ([.88, .86, .78, 1], .55, 0),
        'ceramic': ([.45, .42, .36, 1], .5, 0), 'solder': ([.72, .73, .76, 1], .35, 1.0)}
meshes = {k: ([], []) for k in mats}
import math
def quadf(k, p):                       # one quad, wound as given
    V, I = meshes[k]; b0 = len(V); V.extend(p); I.extend([b0, b0+1, b0+2, b0, b0+2, b0+3])
def slab(k, cx, cz, w, l, y0, y1, c=0.0):
    """Solid box with outward-facing normals and top edge chamfered by c (a moulded package)."""
    x0, x1, z0, z1 = cx-w/2, cx+w/2, cz-l/2, cz+l/2; ym = y1-c
    def ring(y, i): return [(x0+i, y, z0+i), (x1-i, y, z0+i), (x1-i, y, z1-i), (x0+i, y, z1-i)]
    lo, mid, hi = ring(y0, 0), ring(ym, 0), ring(y1, c)
    for r0, r1 in ((lo, mid), (mid, hi)):
        for i in range(4):
            # Outward winding: (r1[i]-r0[i]) x (r0[j]-r0[i]) points outward from box center
            j = (i+1) % 4
            quadf(k, [r0[i], r1[i], r1[j], r0[j]])
    quadf(k, hi[::-1]); quadf(k, lo)
def cyl(k, cx, cz, r, y0, y1, seg=10):
    for i in range(seg):
        a0, a1 = 2*math.pi*i/seg, 2*math.pi*(i+1)/seg
        p0 = (cx+r*math.cos(a0), cz+r*math.sin(a0)); p1 = (cx+r*math.cos(a1), cz+r*math.sin(a1))
        quadf(k, [(p0[0], y0, p0[1]), (p0[0], y1, p0[1]), (p1[0], y1, p1[1]), (p1[0], y0, p1[1])])
        V, I = meshes[k]; b0 = len(V); V.extend([(cx, y1, cz), (p0[0], y1, p0[1]), (p1[0], y1, p1[1])]); I.extend([b0, b0+2, b0+1])
def dome(k, cx, cz, r, y0, hgt, seg=12):
    rings = [(r*math.cos(t*math.pi/2/4), y0+hgt*math.sin(t*math.pi/2/4)) for t in range(5)]
    for j in range(4):
        for i in range(seg):
            a0, a1 = 2*math.pi*i/seg, 2*math.pi*(i+1)/seg; (ra, ya), (rb, yb) = rings[j], rings[j+1]
            quadf(k, [(cx+ra*math.cos(a0), ya, cz+ra*math.sin(a0)), (cx+ra*math.cos(a1), ya, cz+ra*math.sin(a1)), (cx+rb*math.cos(a1), yb, cz+rb*math.sin(a1)), (cx+rb*math.cos(a0), yb, cz+rb*math.sin(a0))])
def size_from_name(name, w, l):
    m = re.search(r'(\d+(?:\.\d+)?)x(\d+(?:\.\d+)?)mm', name)
    if not m: return max(w-.5e-3, .2e-3), max(l-.5e-3, .2e-3)
    a, b2 = sorted((float(m.group(1))*1e-3, float(m.group(2))*1e-3))
    return (b2, a) if w >= l else (a, b2)
n = 0; skipped = []
for ref, f in fp.items():
    if ref in have: continue
    c = court.get(ref)
    if not c: skipped.append(ref); continue
    if ref.startswith(('TP', 'AE')): continue                       # pads only, already in the KiCad export
    fpn = str(f.GetFPID().GetLibItemName())
    cw, cl, h = float(c['width'])*1e-3, float(c['length'])*1e-3, max(float(c['height'])*1e-3, .05e-3)
    x = float(c['x'])*1e-3 + 100e-3; z = float(c['y'])*1e-3 + 100e-3
    top = c['side'] == 'F'
    def Y(a, b2): return (T+a, T+b2) if top else (-b2, -a)
    if fpn.startswith('Pads_'):                                      # wired parts: a solder dome on each pad
        for p in f.Pads():
            px = pcbnew.ToMM(p.GetPosition().x)*1e-6*1e3*1e-3 if False else pcbnew.ToMM(p.GetPosition().x)*1e-3
            pz = pcbnew.ToMM(p.GetPosition().y)*1e-3
            y0 = Y(0, 0)[0] if top else 0.0
            dome('solder', px, pz, .55e-3, T if top else 0.0, .45e-3 if top else -.45e-3); n += 1
        continue
    bw, bl = size_from_name(fpn, cw, cl)
    if 'BGA' in fpn or 'WLCSP' in fpn or 'DSBGA' in fpn:
        small = 'DSBGA' in fpn or 'WLCSP' in fpn
        stand = .09e-3 if small else .22e-3
        ya, yb = Y(stand, h)
        mp = re.search(r'P(\d+(?:\.\d+)?)mm', fpn); pitch = float(mp.group(1))*1e-3 if mp else .4e-3
        slab('die' if small else 'ic', x, z, bw, bl, min(ya, yb), max(ya, yb), 0.04e-3 if small else .06e-3)
        nx, nz = int(round(bw/pitch)), int(round(bl/pitch))
        for i in range(nx):
            for j in range(nz):
                bx = x-(nx-1)*pitch/2+i*pitch; bz = z-(nz-1)*pitch/2+j*pitch
                if not small and (bw > 6e-3) and False: continue
                ys = Y(0, stand); cyl('solder', bx, bz, pitch*.33, min(ys), max(ys), 8)
        if not small:
            ym = Y(h, h+.001e-3)[0]
    elif 'LGA' in fpn:
        ya, yb = Y(0.04e-3, h); slab('ic', x, z, bw, bl, min(ya, yb), max(ya, yb), .06e-3)
    elif fpn.startswith(('Hirose', 'OCN')):
        ya, yb = Y(0, h); slab('conn', x, z, bw, bl, min(ya, yb), max(ya, yb), .05e-3)
        # metal hold-downs / contacts on the two short ends and a lighter latch strip
        if bw >= bl:
            for sx in (-1, 1): slab('shell', x+sx*(bw/2-.35e-3), z, .7e-3, bl*.9, min(ya, yb), min(ya, yb)+(h*.5)*(1 if top else 1), 0)
            slab('fpc', x-bw*.15, z, bw*.55, bl*.5, max(ya, yb)-.02e-3, max(ya, yb)+.03e-3, 0)
        n += 0
    elif fpn.startswith(('Oscillator', 'Crystal')):
        ya, yb = Y(0, h); slab('ceramic', x, z, bw, bl, min(ya, yb), max(ya, yb), .05e-3)
        ya2, yb2 = Y(h*.55, h+.01e-3); slab('metal', x, z, bw*.9, bl*.9, min(ya2, yb2), max(ya2, yb2), .03e-3)
    else:                                                            # QFN / SON / TQFN / VSSOP / TDFN ...
        ya, yb = Y(0.03e-3, h); slab('ic', x, z, bw, bl, min(ya, yb), max(ya, yb), .05e-3)
        mp = re.search(r'P(\d+(?:\.\d+)?)mm', fpn); pitch = float(mp.group(1))*1e-3 if mp else .5e-3
        gull = fpn.startswith(('VSSOP', 'SOIC', 'TSSOP', 'MSOP'))
        along_z = bl >= bw
        ln = bl if along_z else bw; k_ = max(int(ln/pitch) - 1, 2)
        for side in (-1, 1):
            for i in range(k_):
                off = (i-(k_-1)/2)*pitch
                if along_z: px, pz, sw, sl = x+side*(bw/2), z+off, (.3e-3 if not gull else .55e-3), pitch*.45
                else: px, pz, sw, sl = x+off, z+side*(bl/2), pitch*.45, (.3e-3 if not gull else .55e-3)
                ys = Y(0, .12e-3 if gull else .18e-3)
                slab('metal', px, pz, sw if not along_z else sw, sl if along_z else sl, min(ys), max(ys), 0) if along_z else slab('metal', px, pz, sw, sl, min(ys), max(ys), 0)
    # pin-1 mark: a small light disc on the top face of the packages
    if not fpn.startswith(('Hirose', 'OCN', 'Oscillator', 'Crystal')):
        yt = Y(0, h)[1] if top else Y(0, h)[0]
        if top: cyl('mark', x-bw/2+.28e-3, z-bl/2+.28e-3, .09e-3 if min(bw, bl) < 2e-3 else .15e-3, yt-.0005e-3, yt+.004e-3, 8)
    n += 1
bins = bytearray(); bv = []; acc = []; mesh_l = []; mat_l = []
for k, (V, I) in meshes.items():
    if not V: continue
    P = np.array(V, dtype='<f4'); idx = np.array(I, dtype='<u4')
    # flat shading: expand to per-face vertices with normals
    tri = P[idx.reshape(-1, 3)]; nrm = np.cross(tri[:, 1]-tri[:, 0], tri[:, 2]-tri[:, 0]); nrm /= np.linalg.norm(nrm, axis=1)[:, None]+1e-30
    pos = tri.reshape(-1, 3).astype('<f4'); nn = np.repeat(nrm, 3, axis=0).astype('<f4')
    def put(a, target):
        off = len(bins); bins.extend(a.tobytes()); bins.extend(b'\0'*((4-len(bins) % 4) % 4))
        bv.append({'buffer': 0, 'byteOffset': off, 'byteLength': a.nbytes, 'target': target}); return len(bv)-1
    ip = put(pos, 34962); inn = put(nn, 34962)
    acc.append({'bufferView': ip, 'componentType': 5126, 'count': len(pos), 'type': 'VEC3', 'min': pos.min(0).tolist(), 'max': pos.max(0).tolist()})
    acc.append({'bufferView': inn, 'componentType': 5126, 'count': len(nn), 'type': 'VEC3'})
    c, r, m = mats[k]
    mat_l.append({'name': 'part_'+k, 'pbrMetallicRoughness': {'baseColorFactor': c, 'roughnessFactor': r, 'metallicFactor': m}})
    mesh_l.append({'name': 'bodies_'+k, 'primitives': [{'attributes': {'POSITION': len(acc)-2, 'NORMAL': len(acc)-1}, 'material': len(mat_l)-1}]})
g = {'asset': {'version': '2.0', 'generator': 'kut1 viewer build_assets.py'}, 'scene': 0, 'scenes': [{'nodes': list(range(len(mesh_l)))}],
     'nodes': [{'mesh': i, 'name': m['name']} for i, m in enumerate(mesh_l)], 'meshes': mesh_l, 'materials': mat_l, 'accessors': acc, 'bufferViews': bv, 'buffers': [{'byteLength': len(bins)}]}
js = json.dumps(g, separators=(',', ':')).encode(); js += b' '*((4-len(js) % 4) % 4)
glb = struct.pack('<III', 0x46546C67, 2, 12+8+len(js)+8+len(bins))+struct.pack('<II', len(js), 0x4E4F534A)+js+struct.pack('<II', len(bins), 0x004E4942)+bytes(bins)
(out/'bodies.glb').write_bytes(glb)
print('parts with a stock model:', len(have), ' box bodies:', n, ' no courtyard:', skipped)
