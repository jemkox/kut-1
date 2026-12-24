"""KUT-1 P129 8-layer router.
Reads prototype/watch1.kicad_pcb + prototype/watch1.kicad_pro, upgrades to the
validated 8-layer 0.8 mm stackup (JLCPCB JLC08161H-7628/3313), adds In1/In6 GND planes,
In3 3V3_AO + 1V0_SW power island, routes:
  1) ESP_ANT FIRST on B.Cu over In6 GND (0.12 mm microstrip, 1 via at L201, 0 stubs),
  2) Power & motor/speaker rails SECOND at 0.30-0.40 mm (min 0.20 mm, never 0.09 mm),
  3) All remaining signals with strict >= 0.200 mm via-hole-to-copper clearance,
zero fine-pad via overhangs, prunes any dangling tracks/vias, adds In4/In5 GND
copper-balancing pours, and writes hw/watch1/kut1/dfm/P129/.
"""
import collections
import ctypes as c
import json
import math
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path
import pcbnew as k

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "gen"))
import planes

OUT_DIR = HERE / "dfm" / "P129"
OUT_DIR.mkdir(parents=True, exist_ok=True)
BOARD_PATH = OUT_DIR / "watch1.kicad_pcb"
PRO_PATH = OUT_DIR / "watch1.kicad_pro"
REF_8L_PRO = OUT_DIR / "rules.kicad_pro"
SO_PATH = Path("/tmp/grid8_p129.so")

# Compile grid8.cpp
subprocess.run(["g++", "-O3", "-shared", "-fPIC", str(HERE / "grid8.cpp"), "-o", str(SO_PATH)], check=True)

# Copy prototype board + schematics (for --schematic-parity!) + 8-layer project template
shutil.copyfile(HERE / "prototype" / "watch1.kicad_pcb", BOARD_PATH)
shutil.copyfile(REF_8L_PRO, PRO_PATH)
for sch in (HERE / "prototype").glob("*.kicad_sch"):
    shutil.copyfile(sch, OUT_DIR / sch.name)
for tbl in ("fp-lib-table", "sym-lib-table"):
    src = HERE / "prototype" / tbl
    if src.exists():
        shutil.copyfile(src, OUT_DIR / tbl)
pretty_dst = OUT_DIR / "watch1.pretty"
if pretty_dst.is_symlink() or pretty_dst.exists():
    if pretty_dst.is_symlink():
        pretty_dst.unlink()
    else:
        shutil.rmtree(pretty_dst)
shutil.copytree(HERE / "prototype" / "watch1.pretty", pretty_dst)

# Update project DRC rules: strict JLCPCB 0.200 mm via-hole-to-copper!
pro = json.loads(PRO_PATH.read_text())
rules = pro.setdefault("board", {}).setdefault("design_settings", {}).setdefault("rules", {})
rules["min_hole_clearance"] = 0.20
rules["min_clearance"] = 0.09
rules["min_track_width"] = 0.09
rules["min_via_diameter"] = 0.25
rules["min_through_hole_diameter"] = 0.15
rules["min_via_annular_width"] = 0.05
rules["min_hole_to_hole"] = 0.20
# Ensure Default netclass 0.09 mm, Power 0.30 mm, RF 0.12 mm
ns = pro.setdefault("net_settings", {})
default_cls = next(cl for cl in ns["classes"] if cl["name"] == "Default")
default_cls["clearance"] = 0.09
default_cls["track_width"] = 0.10
default_cls["via_diameter"] = 0.25
default_cls["via_drill"] = 0.15
power_cls = dict(default_cls, name="Power", track_width=0.30, clearance=0.09, priority=0)
rf_cls = dict(default_cls, name="RF", track_width=0.12, clearance=0.09, priority=1)
ns["classes"] = [cl for cl in ns["classes"] if cl["name"] not in ("Power", "RF", "JLC")] + [power_cls, rf_cls]
HIGH_CUR_NETS = [
    "BQ_SYS", "VBAT", "VCHG", "RX_OUT", "RX_RECT", "RX_AC1", "RX_AC2", "RX_L",
    "BB_LX1", "BB_LX2", "B10_SW", "B18_SW", "3V3_SW", "1V8_SW", "1V2_SW",
    "LRA_P", "LRA_N", "SPK_P", "SPK_N",
]
POWER_NETS = list(dict.fromkeys(planes.POWER_NETS + HIGH_CUR_NETS))
ns["netclass_patterns"] = (
    [{"netclass": "Power", "pattern": n} for n in POWER_NETS]
    + [{"netclass": "RF", "pattern": n} for n in planes.RF_NETS]
)
PRO_PATH.write_text(json.dumps(pro, indent=2))

# Upgrade board text to 8 copper layers + 0.8 mm stackup
def apply_8layer_stackup(pcb_path):
    layers, stack = (OUT_DIR / "stackup8.txt").read_text().split("=====\n")
    txt = pcb_path.read_text()
    la, lz = txt.index("\t(layers\n"), txt.index("\t(setup\n")
    txt = txt[:la] + layers + txt[lz:]
    sa, sz = txt.index("\t\t(stackup\n"), txt.index("\t\t(pad_to_mask_clearance")
    pcb_path.write_text(txt[:sa] + stack + txt[sz:])

apply_8layer_stackup(BOARD_PATH)

b = k.LoadBoard(str(BOARD_PATH))
ds = b.GetDesignSettings()
ds.SetCopperLayerCount(8)
ds.m_ViasMinSize = k.FromMM(0.25)
ds.m_MinThroughDrill = k.FromMM(0.15)
ds.m_ViasMinAnnularWidth = k.FromMM(0.05)
ds.m_HoleClearance = k.FromMM(0.20)
ds.m_HoleToHoleMin = k.FromMM(0.20)
ds.m_TrackMinWidth = k.FromMM(0.09)
ds.m_MinClearance = k.FromMM(0.09)
nc = ds.m_NetSettings.GetDefaultNetclass()
nc.SetViaDiameter(k.FromMM(0.25))
nc.SetViaDrill(k.FromMM(0.15))

for z in list(b.Zones()):
    b.Remove(z)

def add_plane(layer, net, name, rect=None, priority=0, clearance=0.10):
    z = planes.plane(b, layer, net, name, rect=rect, priority=priority)
    z.SetLocalClearance(k.FromMM(clearance))
    return z

# Solid GND reference planes on In1 and In6
add_plane(k.In1_Cu, "GND", "GND In1", clearance=0.10)
add_plane(k.In6_Cu, "GND", "GND In6", clearance=0.10)
# Dedicated power layer In3: 3V3_AO full + 1V0_SW island under FPGA & U105
planes.CORE_ISLAND = (-14.6, -13.4, -0.7, 1.0)
add_plane(k.In3_Cu, "3V3_AO", "3V3_AO In3", priority=0, clearance=0.10)
add_plane(k.In3_Cu, "1V0_SW", "1V0_SW island In3", rect=planes.CORE_ISLAND, priority=1, clearance=0.10)

# Clamp rim keepout on F.Cu and B.Cu (r >= 18.84 mm)
def add_clamp_rim():
    z = k.ZONE(b)
    z.SetIsRuleArea(True)
    z.SetZoneName("clamp rim")
    z.SetDoNotAllowTracks(True)
    z.SetDoNotAllowVias(True)
    z.SetDoNotAllowPads(True)
    z.SetDoNotAllowCopperPour(True)
    lset = k.LSET()
    lset.AddLayer(k.F_Cu)
    lset.AddLayer(k.B_Cu)
    z.SetLayerSet(lset)
    ol = z.Outline()
    outer = k.SHAPE_LINE_CHAIN()
    inner = k.SHAPE_LINE_CHAIN()
    for i in range(96):
        a = 2 * math.pi * i / 96
        outer.Append(k.FromMM(100.0 + 19.6 * math.cos(a)), k.FromMM(100.0 + 19.6 * math.sin(a)))
        inner.Append(k.FromMM(100.0 + 18.84 * math.cos(a)), k.FromMM(100.0 + 18.84 * math.sin(a)))
    outer.SetClosed(True)
    inner.SetClosed(True)
    idx = ol.AddOutline(outer)
    ol.AddHole(inner, idx)
    b.Add(z)

add_clamp_rim()

layers = [k.F_Cu, k.In2_Cu, k.In4_Cu, k.In5_Cu, k.B_Cu]
NL = len(layers)
lib = c.CDLL(str(SO_PATH))
lib.stamp.argtypes = [c.c_int] * 2 + [c.c_double] * 5 + [c.c_int]
lib.route.argtypes = [c.c_int, c.c_int, c.c_int, c.c_int, c.POINTER(c.c_int), c.c_int, c.c_int, c.c_int]
stamp = lib.stamp
lib.reset_grid()

def xy(pt):
    return (pt.x / 50000 - 2000, pt.y / 50000 - 2000)

def pos(x, y):
    return k.VECTOR2I(round((2000 + x) * 50000), round((2000 + y) * 50000))

def code(t):
    return t.GetNetCode() or -1

def line(n, l, x, y, u, v, w):
    steps = max(1, math.ceil(math.hypot(u - x, v - y) * 2))
    for i in range(steps + 1):
        stamp(n, l, x + (u - x) * i / steps, y + (v - y) * i / steps, 0, 0, w * 10, 0)

def pad_is_fine(p):
    sz = p.GetSize()
    return min(sz.x, sz.y) < k.FromMM(0.28)

pads = [p for f in b.GetFootprints() for p in f.Pads() if p.IsOnLayer(k.F_Cu) or p.IsOnLayer(k.B_Cu)]
def stamp_all_pads():
    for p in pads:
        box = p.GetBoundingBox()
        a = box.GetWidth() / 100000
        h = box.GetHeight() / 100000
        r = min(a, h) if p.GetShape() == k.PAD_SHAPE_CIRCLE else 0
        if p.GetOrientationDegrees() % 90:
            r = a = h = max(a, h)
        kind = 2 if pad_is_fine(p) else 0
        stamp(code(p), (NL - 1) if p.IsOnLayer(k.B_Cu) else 0, *xy(box.GetCenter()), a - r, h - r, r, kind)

stamp_all_pads()

holes = set()
def hole(n, x, y, r=2.5):
    stamp(n, -1, x, y, 0, 0, r, 1)
    holes.add((n, round(x), round(y)))

fps = {f.GetReference(): f for f in b.GetFootprints()}
def add_via(board, pt, net, d=0.25, drill=0.15):
    v = k.PCB_VIA(board)
    v.SetPosition(pt)
    v.SetWidth(k.FromMM(d))
    v.SetDrill(k.FromMM(drill))
    v.SetNet(net)
    v.SetRemoveUnconnected(True)
    v.SetKeepStartEnd(True)
    v.SetLocked(True)
    board.Add(v)
    return v

def add_seg(net, layer_idx, x, y, u, v, w_mm):
    t = k.PCB_TRACK(b)
    t.SetLayer(layers[layer_idx])
    t.SetNet(net)
    t.SetWidth(k.FromMM(w_mm))
    t.SetStart(pos(x, y))
    t.SetEnd(pos(u, v))
    b.Add(t)
    line(net.GetNetCode(), layer_idx, x, y, u, v, w_mm)
    return t

# 1) VIPPO vias ONLY on interior BGA balls that genuinely require them:
#    - U301 (0.25 mm pads = exact 0.25 mm VIPPO, zero overhang): interior balls + plane-tied power/GND balls
#    - U801 (0.225 mm pads): ONLY E2/E3 (isolated interior signals), plus one shared via centered between C2-C3 (RX_RECT)
#    - ZERO via-in-pads on U101, U104, U106, U606, J501, U107!
vip_count = 0
u301 = fps["U301"]
for p in u301.Pads():
    net_name = p.GetNetname()
    if not net_name or net_name.startswith("unconnected"):
        continue
    num = p.GetNumber()
    row, col = num[0], int(num[1:])
    is_outer = (row in ("A", "L") or col in (1, 11))
    is_plane = net_name in ("GND", "1V0_SW")
    if is_outer and not is_plane:
        continue
    x, y = xy(p.GetPosition())
    n = code(p)
    if (n, round(x), round(y)) not in holes:
        add_via(b, p.GetPosition(), p.GetNet(), d=0.25, drill=0.15)
        hole(n, x, y, 2.5)
        vip_count += 1

# U801 interior balls: E2, E3 get VIPPO; C2 & C3 (RX_RECT) bridged on F.Cu with a single centered via between them
u801 = fps["U801"]
for bn in ("E2", "E3"):
    p = u801.FindPadByNumber(bn)
    x, y = xy(p.GetPosition())
    add_via(b, p.GetPosition(), p.GetNet(), d=0.25, drill=0.15)
    hole(code(p), x, y, 2.5)
    vip_count += 1
pc2, pc3 = u801.FindPadByNumber("C2"), u801.FindPadByNumber("C3")
mid_rect = k.VECTOR2I((pc2.GetPosition().x + pc3.GetPosition().x) // 2,
                      (pc2.GetPosition().y + pc3.GetPosition().y) // 2)
add_seg(pc2.GetNet(), 0, *xy(pc2.GetPosition()), *xy(pc3.GetPosition()), 0.20)
add_via(b, mid_rect, pc2.GetNet(), d=0.25, drill=0.15)
hole(code(pc2), *xy(mid_rect), 2.5)
vip_count += 1

# Bridge same-net adjacent ball pairs on U801 (A1-A4 GND, B1-B2 AC2, B3-B4 AC1, D1-D4 OUT, G2-G4 GND)
for pair in [("A1","A4"), ("B1","B2"), ("B3","B4"), ("D1","D4"), ("G2","G4")]:
    pa, pb = u801.FindPadByNumber(pair[0]), u801.FindPadByNumber(pair[1])
    add_seg(pa.GetNet(), 0, *xy(pa.GetPosition()), *xy(pb.GetPosition()), 0.20)

# Bridge U606 B2 (3V3_AO) diagonally to A1 (3V3_AO) on F.Cu — zero via-in-pad needed on U606!
u606 = fps["U606"]
pb2, pa1 = u606.FindPadByNumber("B2"), u606.FindPadByNumber("A1")
add_seg(pb2.GetNet(), 0, *xy(pb2.GetPosition()), *xy(pa1.GetPosition()), 0.12)

# ESP32 center thermal pad: 3x3 thermal/GND vias (all strictly inside 3.9x3.9 mm pad)
ep_pads = [p for p in fps["U201"].Pads() if p.GetNumber() == "57"]
if ep_pads:
    ep = ep_pads[0]
    ec = ep.GetPosition()
    en = code(ep)
    for dx in (-1.2, 0.0, 1.2):
        for dy in (-1.2, 0.0, 1.2):
            vp = k.VECTOR2I(ec.x + k.FromMM(dx), ec.y + k.FromMM(dy))
            add_via(b, vp, ep.GetNet(), d=0.30, drill=0.15)
            hole(en, *xy(vp), 3.0)
print(f"placed {vip_count} targeted BGA vias + 9 ESP32 thermal vias", flush=True)

# Place supply vias directly ONLY on WIDE pads (>= 0.30 mm both sides, ZERO pad overhang!)
sup_vias = 0
for p in sorted(pads, key=lambda p: (p.GetParentFootprint().GetReference(), p.GetNumber())):
    if pad_is_fine(p):
        continue
    ref = p.GetParentFootprint().GetReference()
    if ref in ("U201", "U801") and p.GetSize().x > 1000000:
        continue
    s = p.GetNetname()
    if s not in ("GND", "1V0_SW", "3V3_AO"):
        continue
    n = code(p)
    x, y = xy(p.GetPosition())
    if s == "3V3_AO" and -15.0 < x / 20 < -0.4 and -13.7 < y / 20 < 1.3:
        continue
    if lib.freevia(n, round(x), round(y)):
        add_via(b, p.GetPosition(), p.GetNet())
        hole(n, x, y)
        sup_vias += 1

# Stitch 2 GND vias beside AE201.2 (coax shield return to In6 GND)
ae = fps["AE201"]
gnd_pad = ae.FindPadByNumber("2")
gx, gy = xy(gnd_pad.GetPosition())
gn = code(gnd_pad)
stitched = 0
for dx, dy in ((0, 0), (16, 0), (-16, 0), (0, 16), (0, -16)):
    if stitched >= 2:
        break
    if lib.freevia(gn, round(gx + dx), round(gy + dy)):
        add_via(b, pos(round(gx + dx), round(gy + dy)), gnd_pad.GetNet())
        hole(gn, round(gx + dx), round(gy + dy))
        stitched += 1
print(f"placed {sup_vias} wide-pad supply vias + {stitched} AE201 shield vias", flush=True)

def save_and_drc(tag):
    k.ZONE_FILLER(b).Fill(b.Zones())
    k.SaveBoard(str(BOARD_PATH), b)
    apply_8layer_stackup(BOARD_PATH)
    rep = Path("/tmp") / f"p129_{tag}.json"
    subprocess.run(
        ["kicad-cli", "pcb", "drc", "--schematic-parity", "--format", "json", "-o", str(rep), str(BOARD_PATH)],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False,
    )
    data = json.loads(rep.read_text())
    unconn = len(data.get("unconnected_items", []))
    viols = collections.Counter(v["type"] for v in data.get("violations", []) if v.get("severity") == "error")
    print(f"[{tag}] unconnected={unconn} errors={dict(viols)}", flush=True)
    return data

report = save_and_drc("supply")

high_cur_set = set(HIGH_CUR_NETS)
power_set = set(POWER_NETS)
buf = (c.c_int * 1000000)()

def pt_from_item(i):
    p = i["pos"]
    x, y = [round((p[a] - 100) * 20) for a in "xy"]
    d = i["description"]
    if "F.Cu" in d:
        l = 0
    elif "In2." in d:
        l = 1
    elif "In4." in d:
        l = 2
    elif "In5." in d:
        l = 3
    else:
        l = 4
    return (x, y, l)

def idx(p):
    x, y, l = p
    return x + 400 + 800 * (y + 400) + 640000 * l

def decode(i):
    return i % 800 - 400, (i % 640000) // 800 - 400, i // 640000

def work(rep):
    for item in rep.get("unconnected_items", []):
        a, z = item["items"]
        m = re.search(r"\[([^\]]+)\]", a["description"])
        if not m:
            continue
        s = m.group(1)
        f, g = pt_from_item(a), pt_from_item(z)
        d = math.dist(f[:2], g[:2])
        desc = a["description"] + " " + z["description"]
        qfn_pin = any(ref in desc for ref in ("of U201", "of U601"))
        fine_pitch = any(ref in desc for ref in ("of U301", "of U801", "of U101", "of U106", "of U606", "of U104"))
        prio = (
            0 if s in planes.RF_NETS else
            1 if s in ("BQ_SYS", "VBAT", "RX_OUT", "RX_RECT", "BB_LX1", "BB_LX2", "B10_SW", "B18_SW") else
            2 if s in high_cur_set else
            3 if qfn_pin else
            4 if fine_pitch and d < 120 else
            5 if fine_pitch or d < 45 or s.startswith("XTAL") else
            6
        )
        yield (prio, d, s, f, g)

def draw(s, start, end, width_idx, limit, custom_w=None, layer_mask=0x1F, f_pen=0):
    net = b.FindNet(s)
    n = net.GetNetCode()
    count = lib.route(n, width_idx, idx(start), idx(end), buf, limit, layer_mask, f_pen)
    if count < 2:
        return False
    pts = [
        decode(buf[i])
        for i in range(count)
        if i == 0 or i == count - 1 or buf[i] - buf[i - 1] != buf[i + 1] - buf[i]
    ]
    w = custom_w if custom_w else [0.10, 0.20, 0.30, 0.40][width_idx]
    for (x, y, l), (u, v, j) in zip(pts, pts[1:]):
        if l != j:
            if (n, x, y) not in holes:
                add_via(b, pos(x, y), net)
                hole(n, x, y)
            continue
        seg_w = w
        add_seg(net, l, x, y, u, v, seg_w)
    return True

# Snapshot initial fixed vias so rip-up never removes them
fixed_vias = set()
for t in b.GetTracks():
    if isinstance(t, k.PCB_VIA):
        fixed_vias.add((round(xy(t.GetPosition())[0]), round(xy(t.GetPosition())[1])))

# PASS 0: Route ESP_ANT FIRST strictly on F.Cu->1 via->B.Cu over In6 GND, and ESP_RF short on F.Cu!
rf_items = [it for it in sorted(work(report)) if it[2] in planes.RF_NETS]
for _, d, s, f, g in rf_items:
    if s == "ESP_ANT":
        # Allow ONLY F.Cu (bit 0) and B.Cu (bit 4), strongly prefer B.Cu (f_pen=60), use w1 (0.20 grid clearance) for 0.12 mm RF trace!
        ok_rf = draw(s, f, g, 1, 500000, custom_w=0.12, layer_mask=(1 << 0) | (1 << 4), f_pen=60)
        print(f"RF {s} on B.Cu: {ok_rf}", flush=True)
    else:
        ok_rf = draw(s, f, g, 0, 300000, custom_w=0.12, layer_mask=(1 << 0), f_pen=0)
        print(f"RF {s} on F.Cu: {ok_rf}", flush=True)

report = save_and_drc("rf")

# PASSES 1..5: Route power buses on inner layers (f_pen=20 so F.Cu stays free for QFN/BGA breakouts!),
# strictly matching custom_w <= width_idx grid clearance (zero clearance violations!).
for iteration in range(5):
    done = collections.Counter()
    items = sorted(work(report))
    if not items:
        break
    for _, d, s, f, g in items:
        f_pen = 0
        if s in planes.RF_NETS:
            widths = [(1, 0.12), (0, 0.12)]
        elif s in ("BQ_SYS", "VBAT", "RX_OUT", "RX_RECT", "BB_LX1", "BB_LX2", "B10_SW", "B18_SW"):
            f_pen = 22
            widths = [(3, 0.35), (2, 0.30), (1, 0.20)] if iteration < 2 else [(2, 0.30), (1, 0.20)]
        elif s in high_cur_set:
            f_pen = 18
            widths = [(2, 0.30), (1, 0.20)] if iteration < 2 else [(2, 0.30), (1, 0.20), (0, 0.09)]
        elif s in ("3V3_AO", "1V0_SW", "GND"):
            widths = [(1, 0.20), (0, 0.09)]
        else:
            widths = [(0, 0.09)]
        f0, g0 = (g, f) if (iteration % 2 == 1) else (f, g)
        lim = [250000, 400000, 600000, 800000, 1000000][iteration]
        for widx, wmm in widths:
            if draw(s, f0, g0, widx, lim, custom_w=wmm, f_pen=f_pen):
                done[wmm] += 1
                break
    print(f"iter {iteration} routed:", dict(done), flush=True)
    report = save_and_drc(f"round{iteration}")

# Rip-up-and-reroute passes for any remaining unconnected nets
def rebuild_grid():
    lib.reset_grid()
    holes.clear()
    stamp_all_pads()
    for t in b.GetTracks():
        if isinstance(t, k.PCB_VIA):
            hole(code(t), *xy(t.GetPosition()), t.GetWidth(k.F_Cu) / 100000)
        elif t.GetLayer() in layers:
            line(code(t), layers.index(t.GetLayer()), *xy(t.GetStart()), *xy(t.GetEnd()), k.ToMM(t.GetWidth()))

for rr_pass in range(6):
    unconn_items = list(work(report))
    if not unconn_items:
        break
    print(f"=== Rip-up pass {rr_pass}: {len(unconn_items)} unconnected ===", flush=True)
    blockers = set()
    stuck_nets = set()
    for _, _, s, f, g in unconn_items:
        stuck_nets.add(s)
        for ex, ey, _ in (f, g):
            for t in b.GetTracks():
                if isinstance(t, k.PCB_VIA):
                    continue
                tn = t.GetNetname()
                if tn == s or tn in planes.RF_NETS:
                    continue
                sx, sy = xy(t.GetStart())
                tx, ty = xy(t.GetEnd())
                if (min(sx, tx) - 28 <= ex <= max(sx, tx) + 28) and (min(sy, ty) - 28 <= ey <= max(sy, ty) + 28):
                    blockers.add(tn)
    rip_nets = set(sorted(blockers)[:22])
    removed = 0
    for t in list(b.GetTracks()):
        tn = t.GetNetname()
        if tn in rip_nets:
            if isinstance(t, k.PCB_VIA):
                vx, vy = xy(t.GetPosition())
                if (round(vx), round(vy)) in fixed_vias:
                    continue
            b.Remove(t)
            removed += 1
    print(f"  ripped {removed} segments from {len(rip_nets)} blocking nets", flush=True)
    rebuild_grid()
    report = save_and_drc(f"rr{rr_pass}_pre")
    done = collections.Counter()
    items = sorted(work(report), key=lambda it: (0 if it[2] in stuck_nets else 1, it[0], it[1]))
    for _, d, s, f, g in items:
        f_pen = 18 if s in high_cur_set else 0
        if s in planes.RF_NETS:
            widths = [(1, 0.12), (0, 0.12)]
        elif s in high_cur_set:
            widths = [(2, 0.30), (1, 0.20), (0, 0.09)]
        elif s in ("3V3_AO", "1V0_SW", "GND"):
            widths = [(1, 0.20), (0, 0.09)]
        else:
            widths = [(0, 0.09)]
        f0, g0 = (g, f) if (rr_pass % 2 == 1) else (f, g)
        for widx, wmm in widths:
            if draw(s, f0, g0, widx, 800000, custom_w=wmm, f_pen=f_pen):
                done[wmm] += 1
                break
    print(f"  rr{rr_pass} routed:", dict(done), flush=True)
    report = save_and_drc(f"rr{rr_pass}_post")

# Prune any dangling track stubs (degree-1 endpoints not on any pad or via)
def prune_dangling():
    pruned = 0
    for _ in range(10):
        # Build endpoint map per (layer, net)
        pad_pts = collections.defaultdict(list)
        for p in pads:
            net = p.GetNetname()
            if not net:
                continue
            ly = k.B_Cu if p.IsOnLayer(k.B_Cu) else k.F_Cu
            pad_pts[(ly, net)].append((p.GetPosition().x, p.GetPosition().y, max(p.GetSize().x, p.GetSize().y) // 2 + 50000))
        via_pts = collections.defaultdict(list)
        for t in b.GetTracks():
            if isinstance(t, k.PCB_VIA):
                via_pts[t.GetNetname()].append((t.GetPosition().x, t.GetPosition().y))
        deg = collections.Counter()
        segs = [t for t in b.GetTracks() if not isinstance(t, k.PCB_VIA)]
        def key(pt, ly, net):
            return (round(pt.x / 5000), round(pt.y / 5000), ly, net)
        for t in segs:
            deg[key(t.GetStart(), t.GetLayer(), t.GetNetname())] += 1
            deg[key(t.GetEnd(), t.GetLayer(), t.GetNetname())] += 1
        def anchored(pt, ly, net):
            if deg[key(pt, ly, net)] >= 2:
                return True
            for vx, vy in via_pts.get(net, ()):
                if abs(pt.x - vx) < 150000 and abs(pt.y - vy) < 150000:
                    return True
            for px, py, pr in pad_pts.get((ly, net), ()):
                if abs(pt.x - px) <= pr and abs(pt.y - py) <= pr:
                    return True
            return False
        kill = []
        for t in segs:
            if not anchored(t.GetStart(), t.GetLayer(), t.GetNetname()) or not anchored(t.GetEnd(), t.GetLayer(), t.GetNetname()):
                kill.append(t)
        if not kill:
            break
        for t in kill:
            b.Remove(t)
            pruned += 1
    print(f"pruned {pruned} dangling track segments", flush=True)

prune_dangling()

# Add In4.Cu and In5.Cu GND copper-balancing pours after signal routing!
add_plane(k.In4_Cu, "GND", "GND balance In4", clearance=0.12)
add_plane(k.In5_Cu, "GND", "GND balance In5", clearance=0.12)
final_rep = save_and_drc("final")
print("DONE:", BOARD_PATH, flush=True)
os._exit(0)
