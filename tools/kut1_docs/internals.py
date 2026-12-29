#!/usr/bin/env python3
"""Draw docs/kut1/img/internals_plan.png and internals_section.png from the real files:
the case solids (hw/watch1/cnc/a10/KUT1_A10.step) and the part places (hw/watch1/kut1/courtyards.csv).
Run: OPENBLAS_CORETYPE=ARMV8 ~/.venvs/cq/bin/python tools/kut1_docs/internals.py"""
import csv, json, math, pathlib
import cadquery as cq
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
from matplotlib.patches import Rectangle, Circle, Polygon
root = pathlib.Path(__file__).resolve().parents[2]
A = root/'hw/watch1/cnc/a10'
P = dict(zip(json.load(open(A/'parts.json')), cq.importers.importStep(str(A/'KUT1_A10.step')).solids().vals(), strict=True))
BG, FG, TI, PEEK = '#11151c', '#e6e9ee', '#c98a4b', '#d9c39a'
def cut(solid, plane, off, tol=.05):
    """Outer and inner loops of a planar cut, as point lists."""
    o = {'XY': (0, 0, off), 'XZ': (0, off, 0)}[plane]
    f = cq.Workplane(plane, origin=o).rect(120, 120).extrude(.002)
    r = []
    for face in cq.Workplane(obj=solid).intersect(f).faces('<Z' if plane == 'XY' else '<Y').vals():
        loops = []
        for w in [face.outerWire(), *face.innerWires()]:
            pts = []
            for e in w.Edges():
                n = 2 if e.geomType() == 'LINE' else max(8, int(e.Length()/.3))
                q = [e.positionAt(k/(n-1)) for k in range(n)]
                q = [(v.x, v.y) if plane == 'XY' else (v.x, v.z) for v in q]
                if pts and math.dist(pts[-1], q[0]) > math.dist(pts[-1], q[-1]): q = q[::-1]
                elif not pts: first = q
                if len(pts) == len(first) and pts == first and min(math.dist(pts[0], q[0]), math.dist(pts[0], q[-1])) < min(math.dist(pts[-1], q[0]), math.dist(pts[-1], q[-1])):
                    pts = pts[::-1]
                    if math.dist(pts[-1], q[0]) > math.dist(pts[-1], q[-1]): q = q[::-1]
                pts += q
            loops.append(pts)
        r.append(loops)
    return r
def draw(ax, solid, plane, off, col, alpha=.9, z=2):
    from matplotlib.path import Path
    from matplotlib.patches import PathPatch
    for loops in cut(solid, plane, off):
        v, c = [], []
        for i, l in enumerate(loops):
            area = sum(a[0]*b[1]-b[0]*a[1] for a, b in zip(l, l[1:]+l[:1]))
            if (area > 0) != (i == 0): l = l[::-1]
            v += l+[l[0]]; c += [Path.MOVETO]+[Path.LINETO]*(len(l)-1)+[Path.CLOSEPOLY]
        ax.add_patch(PathPatch(Path(v, c), fc=col, ec='#00000088', lw=.5, alpha=alpha, zorder=z))
def label(ax, t, xy, at, col):
    ax.annotate(t, xy, at, color=FG, fontsize=9, ha='center', va='center', zorder=20,
                bbox=dict(boxstyle='round,pad=.3', fc=BG, ec=col, lw=1.1), arrowprops=dict(arrowstyle='-', color=col, lw=1))
def mid(n):
    b = P[n].BoundingBox(); return ((b.xmin+b.xmax)/2, (b.ymin+b.ymax)/2)
def style(ax, title, xl, yl):
    ax.set_facecolor(BG); ax.set_title(title, color=FG, fontsize=13); ax.set_xlim(*xl); ax.set_ylim(*yl); ax.set_aspect('equal'); ax.axis('off')
fig, (a, b) = plt.subplots(1, 2, figsize=(17, 9), facecolor=BG)
style(a, 'Caseback from inside (12 o\'clock up)', (-33, 33), (-33, 33))
draw(a, P['back'], 'XY', -.9, PEEK, .55, 1)
show = [('SP1308_speaker', 'Speaker SP-1308', '#e4685d', (-25, -17)), ('VG0625002U_proxy', 'Vibration motor', '#b57edc', (-22, -26)), ('RX_coil', 'Qi charging coil', '#e39a3b', (2, -30)),
        ('antenna_arc', '2.4 GHz antenna', '#5cc98a', (-25, 24)), ('antenna_fxp75', 'Backup antenna', '#9ccc4e', (27, -15)), ('mic_north', 'Microphone', '#6fb7e8', (28, 14)), ('mic_south', 'Microphone', '#6fb7e8', (26, -24)),
        ('sensor', 'Heart rate, SpO2', '#4fd0d8', (28, 3)), ('U702_space', 'Skin temperature', '#4fd0d8', (-27, 10))]
for n, t, c, at in show:
    for f in cut(P[n], 'XY', P[n].Center().z): a.add_patch(Polygon(f[0], fc=c, ec='k', lw=.4, zorder=5))
    label(a, t, mid(n), at, c)
a.add_patch(Circle(mid('window'), 9, fill=False, ec='#8fd3ff', lw=1.4, zorder=4)); label(a, 'Sapphire window Ø18', (mid('window')[0]+3, mid('window')[1]+8.4), (14, 29), '#8fd3ff')
label(a, 'Flex tail to the board', (0, 14.5), (-8, 29), '#888')
style(b, 'Board P131 in the titanium case (display side)', (-33, 33), (-33, 33))
draw(b, P['midcase'], 'XY', 5.6, TI, .8, 1); draw(b, P['crown'], 'XY', 3.45, TI, 1, 1); draw(b, P['magnet'], 'XY', 3.45, '#e4685d', 1, 2)
b.add_patch(Circle((0, 0), 19.5, fc='#151d1a', ec='#5cc98a', lw=1, zorder=3))
rows = {r['ref']: r for r in csv.DictReader(open(root/'hw/watch1/kut1/courtyards.csv'))}
main = {'U301': ('FPGA', '#e4685d'), 'U201': ('ESP32-S3', '#5aa2e8'), 'U401': ('PSRAM', '#b57edc'), 'U402': ('NAND', '#37b3a2'), 'J501': ('Display', '#e06a9a'), 'J603': ('Back flex', '#c79be0'),
        'U603': ('Crown\nsensor', '#e8d45a'), 'U606': ('Compass', '#9ccc4e'), 'U602': ('Motion', '#5cc98a'), 'U801': ('Qi', '#e39a3b'), 'U608': ('Amp', '#e39a3b'), 'U101': ('Chg', '#e39a3b')}
for r, v in rows.items():
    if v['side'] != 'F': continue
    x, y, w, l = float(v['x']), float(v['y']), float(v['width']), float(v['length'])
    t, c = main.get(r, ('', '#46535f'))
    b.add_patch(Rectangle((x-w/2, -y-l/2), w, l, fc=c, ec='#0008', lw=.4, zorder=5 if t else 4))
    if t and w*l > 14: b.text(x, -y, t, ha='center', va='center', fontsize=8, color='#0b0e12', weight='bold', zorder=6)
    elif t: label(b, t.replace('\n', ' '), (x, -y), (x*1.0+(9 if x > 0 else -9), -y+(9 if -y > 0 else -9)) if abs(x) < 15 else (28 if x > 0 else -28, -y+3), c)
label(b, 'Crown, turns and presses', (24, 1.5), (27, 12), TI)
fig.tight_layout(); fig.savefig(root/'docs/kut1/img/internals_plan.png', dpi=120, facecolor=BG); plt.close(fig)
fig, ax = plt.subplots(figsize=(17, 7.2), facecolor=BG)
style(ax, "Cut through the middle, 9 o'clock left, 3 o'clock right (14.74 mm thick)", (-30, 34), (-9, 16))
col = {'midcase': TI, 'crown': TI, 'axle': '#a86f38', 'back': PEEK, 'crystal': '#9fd8f5', 'window': '#9fd8f5', 'screen': '#3a4a78', 'board': '#2f7d57', 'cell': '#5a86b8', 'SP1308_speaker': '#e4685d', 'magnet': '#e4685d', 'flex': '#c79be0', 'sensor': '#4fd0d8'}
for n, s in P.items():
    bb = s.BoundingBox()
    if bb.ymin < 0 < bb.ymax: draw(ax, s, 'XZ', 0, col.get(n, '#8a93a0'), 1, 3)
for t, xy, at in [('Sapphire', (-8, 10.3), (-14, 13.5)), ('Display', (0.5, 8.6), (0, 13.5)), ('Board P131', (8, 5.6), (13, 13.5)), ('Battery', (-4, 2.5), (-27, 9)), ('Titanium case, bronze-gold', (21, 8), (28, 12)),
                  ('Magnet', (23.3, 5.2), (30, 7.5)), ('Crown', (25.4, 1.2), (31, -3)), ('PEEK back', (17, -2.5), (20, -7)), ('Heart-rate sensor', mid('sensor')[:1]+(-2.3,), (5, -7)), ('Speaker', (-13, -2.3), (-16, -7))]:
    label(ax, t, xy, at, '#aab3c0')
fig.tight_layout(); fig.savefig(root/'docs/kut1/img/internals_section.png', dpi=120, facecolor=BG)
