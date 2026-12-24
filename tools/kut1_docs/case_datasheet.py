#!/usr/bin/env python3
"""Generate docs/kut1/CASE_DATASHEET.md from the A10 binary STL files (units mm).
Run: python3 tools/kut1_docs/case_datasheet.py"""
import numpy as np, pathlib
root = pathlib.Path(__file__).resolve().parents[2]
A = root/'hw/watch1/cnc/a10'
dens = {'titanium Gr5': 4.43, 'titanium Gr2': 4.51, 'bronze CuSn8': 8.80, '316L steel': 7.99, 'PEEK': 1.30, 'aluminium 6061': 2.70}
def load(p):
    raw = p.read_bytes(); n = int(np.frombuffer(raw[80:84], '<u4')[0])
    if len(raw) != 84 + 50*n: return None
    d = np.frombuffer(raw[84:], dtype=np.dtype([('n', '<f4', 3), ('v', '<f4', (3, 3)), ('a', '<u2')]), count=n)
    return d['v'].astype(float)
def stats(t):
    a, b, c = t[:, 0], t[:, 1], t[:, 2]
    vol = abs(np.einsum('ij,ij->i', a, np.cross(b, c)).sum()/6)
    area = np.linalg.norm(np.cross(b-a, c-a), axis=1).sum()/2
    pts = t.reshape(-1, 3)
    return vol, area, pts.min(0), pts.max(0)
machined = ['midcase', 'back', 'crown', 'axle', 'badge']
o = ['# KUT-1 case A10: generated datasheet\n',
     'Generated from the STL files in `hw/watch1/cnc/a10/` by `tools/kut1_docs/case_datasheet.py`. Coordinates: +Z towards the crystal, +Y towards twelve, the crown on +X. Volumes are from the tessellated mesh (a small error against the STEP).\n',
     '## 1. Machined parts\n',
     '| Part | Size X x Y x Z (mm) | Volume (mm3) | Area (mm2) |', '|---|---|---|---|']
tot = {}
for n in machined:
    t = load(A/f'{n}.stl')
    if t is None: o.append(f'| {n} | unreadable STL | | |'); continue
    v, ar, lo, hi = stats(t); tot[n] = v; s = hi-lo
    o.append(f'| {n} | {s[0]:.2f} x {s[1]:.2f} x {s[2]:.2f} | {v:.1f} | {ar:.1f} |')
o += ['', '## 2. Mass by material (volume x density)\n', 'Mass in grams if the part were made of the material. The caseback is shown in PEEK in the design; the other parts are metal.\n',
      '| Material (g/cm3) | midcase | back | crown | axle | badge | metal set (back in metal) |', '|---|---|---|---|---|---|---|']
for m, d in dens.items():
    g = {k: v*d/1000 for k, v in tot.items()}
    o.append(f'| {m} ({d}) | ' + ' | '.join(f'{g.get(k, 0):.2f}' for k in machined) + f' | {sum(g.values()):.2f} |')
o += ['', '## 3. Other solids in the assembly\n', '| Solid | Size X x Y x Z (mm) |', '|---|---|']
for p in sorted(A.glob('*.stl')):
    if p.stem in machined: continue
    t = load(p)
    if t is None: continue
    v, ar, lo, hi = stats(t); s = hi-lo
    o.append(f'| {p.stem} | {s[0]:.2f} x {s[1]:.2f} x {s[2]:.2f} |')
o += ['', '## 4. Fixed design numbers (from `a10.py` A10-R2 and the README)\n',
      '| Item | Value |', '|---|---|',
      '| Overall dimensions | dia 44.8 mm body, 13.74 mm thick (9.82 mm Ti mid-case + 3.92 mm PEEK back), 53.30 mm lug span (y = ±25.10 mm spring bars) |',
      '| Board | dia 39 mm, 0.8 mm (z 5.25 to 6.05), clamped at rim: 1.65 mm rigid Ti shelf from r 19.04 on top, 5-segment PEEK carrier + compliant pad below |',
      '| Crystal | dia 42.5 x 1.0 mm flat sapphire, z 8.77 to 9.77, protected by 0.95 mm radial Ti bezel lip |',
      '| Fasteners | 4 x M1.6 x 4 mm titanium low-head screws into 3.90 mm blind tapped Ti holes (anti-seize required) |',
      '| O-ring groove | r 20.365 to 21.765 (1.40 wide), 0.77 deep; 1.0 mm precision FKM ring, 23 % nominal squeeze, 73 % fill (84 % worst case) |',
      '| Crown & axle | Ti-6Al-4V crown + 316L stainless axle (M1.6 x 0.35 - 6g into blind M1.6 x 0.35 - 6H bore, 0.50 mm solid interior wall) + PTFE/bronze bushing (OD 2.18 x ID 1.64 x L 1.74 mm) |',
      '| Speaker & LRA | Soberton SP-1308 (0.70 mm PEEK floor, ported C-gasket, sealed sound_cover, 3 x dia 0.85 mm ports) + VG0625002U LRA at (-9.5, -12.0) |',
      '| Open holes needing membranes | speaker (3 x dia 0.85 mm), two microphones (stepped dia 1.20/0.70 mm) |',
      '| Water rating | none until tested |']
out = root/'docs/kut1/CASE_DATASHEET.md'; out.write_text('\n'.join(o)+'\n'); print('wrote', out)
