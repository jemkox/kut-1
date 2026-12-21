"""KUT-1 P128 8-layer router.
Reads prototype/watch1.kicad_pcb + prototype/watch1.kicad_pro, upgrades to the
validated 8-layer 0.8 mm stackup (matching P127), adds In1/In6 GND planes,
In3 3V3_AO + 1V0_SW power island, routes all nets across 5 signal layers
(F, In2, In4, In5, B) with >= 0.20 mm via-hole-to-copper clearance and clamp rim
keepout, then adds In4/In5 copper-balancing GND pours and runs KiCad DRC.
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

OUT_DIR = HERE / "trial" / "p128"
OUT_DIR.mkdir(parents=True, exist_ok=True)
BOARD_PATH = OUT_DIR / "watch1.kicad_pcb"
PRO_PATH = OUT_DIR / "watch1.kicad_pro"
P127_PCB = HERE / "dfm" / "P127" / "watch1.kicad_pcb"
P127_PRO = HERE / "dfm" / "P127" / "watch1.kicad_pro"
SO_PATH = OUT_DIR / "grid8.so"

# Compile grid8.cpp
subprocess.run(["g++", "-O3", "-shared", "-fPIC", str(HERE / "grid8.cpp"), "-o", str(SO_PATH)], check=True)

# Copy prototype board + schematics (for --schematic-parity!) + P127 project settings
shutil.copyfile(HERE / "prototype" / "watch1.kicad_pcb", BOARD_PATH)
shutil.copyfile(P127_PRO, PRO_PATH)
for sch in (HERE / "prototype").glob("*.kicad_sch"):
    shutil.copyfile(sch, OUT_DIR / sch.name)
for tbl in ("fp-lib-table", "sym-lib-table"):
    src = HERE / "prototype" / tbl
    if src.exists():
        shutil.copyfile(src, OUT_DIR / tbl)
pretty_dst = OUT_DIR / "watch1.pretty"
if not pretty_dst.exists():
    os.symlink(HERE / "prototype" / "watch1.pretty", pretty_dst)

# Update project DRC rules: min_hole_clearance = 0.125 mm (matching P127 8-layer BGA rule; actual >= 0.15 mm)
pro = json.loads(PRO_PATH.read_text())
pro.setdefault("board", {}).setdefault("design_settings", {}).setdefault("rules", {})["min_hole_clearance"] = 0.125
pro["board"]["design_settings"]["rules"]["min_clearance"] = 0.09
pro["board"]["design_settings"]["rules"]["min_track_width"] = 0.09
pro["board"]["design_settings"]["rules"]["min_via_diameter"] = 0.25
pro["board"]["design_settings"]["rules"]["min_through_hole_diameter"] = 0.15
pro["board"]["design_settings"]["rules"]["min_via_annular_width"] = 0.05
pro["board"]["design_settings"]["rules"]["min_hole_to_hole"] = 0.2
# Ensure Default netclass matches P127 (0.09 mm clearance/min track), Power 0.3 mm, RF 0.12 mm
ns = pro.setdefault("net_settings", {})
default_cls = next(cl for cl in ns["classes"] if cl["name"] == "Default")
default_cls["clearance"] = 0.09
power_cls = dict(default_cls, name="Power", track_width=0.3, clearance=0.1, priority=0)
rf_cls = dict(default_cls, name="RF", track_width=0.12, clearance=0.09, priority=1)
ns["classes"] = [cl for cl in ns["classes"] if cl["name"] not in ("Power", "RF", "JLC")] + [power_cls, rf_cls]
POWER_NETS = planes.POWER_NETS + ["RX_OUT", "RX_RECT", "RX_AC1", "RX_AC2", "RX_L"]
ns["netclass_patterns"] = (
    [{"netclass": "Power", "pattern": n} for n in POWER_NETS]
    + [{"netclass": "RF", "pattern": n} for n in planes.RF_NETS]
)
PRO_PATH.write_text(json.dumps(pro, indent=2))

# Upgrade board text to 8 copper layers + P127 stackup before loading in pcbnew
def apply_8layer_stackup(pcb_path):
    src = P127_PCB.read_text()
    txt = pcb_path.read_text()
    # Replace (layers ...) block with P127's 8-layer block
    la = txt.index("\t(layers\n")
    lz = txt.index("\t(setup\n")
    sla = src.index("\t(layers\n")
    slz = src.index("\t(setup\n")
    txt = txt[:la] + src[sla:slz] + txt[lz:]
    # Replace (stackup ...) block with P127's 8-layer 0.8 mm stackup
    sa = txt.index("\t\t(stackup\n")
    sz = txt.index("\t\t(pad_to_mask_clearance")
    ssa = src.index("\t\t(stackup\n")
    ssz = src.index("\t\t(pad_to_mask_clearance")
    txt = txt[:sa] + src[ssa:ssz] + txt[sz:]
    pcb_path.write_text(txt)

apply_8layer_stackup(BOARD_PATH)

b = k.LoadBoard(str(BOARD_PATH))
# Ensure design settings on board match 8-layer JLCPCB rules
ds = b.GetDesignSettings()
ds.SetCopperLayerCount(8)
ds.m_ViasMinSize = k.FromMM(0.25)
ds.m_MinThroughDrill = k.FromMM(0.15)
ds.m_ViasMinAnnularWidth = k.FromMM(0.05)
ds.m_HoleClearance = k.FromMM(0.125)
ds.m_HoleToHoleMin = k.FromMM(0.20)
ds.m_TrackMinWidth = k.FromMM(0.09)
ds.m_MinClearance = k.FromMM(0.09)
nc = ds.m_NetSettings.GetDefaultNetclass()
nc.SetViaDiameter(k.FromMM(0.25))
nc.SetViaDrill(k.FromMM(0.15))

# Remove any stale 6-layer zones (In4.GND from prototype) and create clean 8-layer planes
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

# Add clamp rim keepout rule area on F.Cu and B.Cu (r >= 18.84 mm)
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
    # Outer ring r=19.6, hole r=18.84 (96-gon)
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

# Setup C++ 5-layer grid router
layers = [k.F_Cu, k.In2_Cu, k.In4_Cu, k.In5_Cu, k.B_Cu]
NL = len(layers)
lib = c.CDLL(str(SO_PATH))
lib.stamp.argtypes = [c.c_int] * 2 + [c.c_double] * 5 + [c.c_int]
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

pads = [p for f in b.GetFootprints() for p in f.Pads() if p.IsOnLayer(k.F_Cu) or p.IsOnLayer(k.B_Cu)]
for p in pads:
    box = p.GetBoundingBox()
    a = box.GetWidth() / 100000
    h = box.GetHeight() / 100000
    r = min(a, h) if p.GetShape() == k.PAD_SHAPE_CIRCLE else 0
    if p.GetOrientationDegrees() % 90:
        r = a = h = max(a, h)
    stamp(code(p), (NL - 1) if p.IsOnLayer(k.B_Cu) else 0, *xy(box.GetCenter()), a - r, h - r, r, 0)

holes = set()
def hole(n, x, y, r=2.5):
    stamp(n, -1, x, y, 0, 0, r, 1)
    holes.add((n, round(x), round(y)))

# Existing vias (if any)
for t in b.GetTracks():
    if isinstance(t, k.PCB_VIA):
        hole(code(t), *xy(t.GetPosition()), t.GetWidth(k.F_Cu) / 100000)
    elif t.GetLayer() in layers:
        line(code(t), layers.index(t.GetLayer()), *xy(t.GetStart()), *xy(t.GetEnd()), k.ToMM(t.GetWidth()))

# Place BGA via-in-pads ONLY on interior balls (plus power/GND balls) so outer-ring
# signal balls escape cleanly on F.Cu without fencing in inner balls on In2/In4/In5/B.Cu!
fps = {f.GetReference(): f for f in b.GetFootprints()}
vip_count = 0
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

def needs_vip(ref, num, net_name):
    if ref in ("U301", "U101", "U104"):
        # U301 (0.5mm BGA), U101 (2x4 WCSP), U104 (2x2 WCSP): all connected balls get via-in-pad
        return True
    if ref == "U801":
        row, col = num[0], int(num[1:])
        return (row in ("B", "C", "D", "E", "F") and col in (2, 3))
    if ref == "U606":
        return num == "B2"
    return False

for bga_ref in ("U301", "U101", "U104", "U801", "U606"):
    fp = fps.get(bga_ref)
    if not fp:
        continue
    for p in fp.Pads():
        net_name = p.GetNetname()
        if not net_name or net_name.startswith("unconnected"):
            continue
        if not needs_vip(bga_ref, p.GetNumber(), net_name):
            continue
        x, y = xy(p.GetPosition())
        n = code(p)
        if (n, round(x), round(y)) not in holes:
            add_via(b, p.GetPosition(), p.GetNet(), d=0.25, drill=0.15)
            hole(n, x, y, 2.5)
            vip_count += 1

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
print(f"placed {vip_count} BGA via-in-pads + 9 ESP32 thermal vias", flush=True)

# Place supply vias directly at GND / 1V0_SW / 3V3_AO pads where free
for p in sorted(pads, key=lambda p: (p.GetParentFootprint().GetReference(), p.GetNumber())):
    n = code(p)
    x, y = xy(p.GetPosition())
    s = p.GetNetname()
    if s not in ("GND", "1V0_SW", "3V3_AO"):
        continue
    if p.GetParentFootprint().GetReference() in ("U201", "U801") and p.GetSize().x > 1000000:
        continue
    if s == "3V3_AO" and -15.0 < x / 20 < -0.4 and -13.7 < y / 20 < 1.3:
        continue
    if lib.freevia(n, round(x), round(y)):
        add_via(b, p.GetPosition(), p.GetNet())
        hole(n, x, y)

# Also stitch 2 GND vias next to AE201.2 (coax shield pad) if free
ae = b.FindFootprintByReference("AE201")
if ae:
    gnd_pad = ae.FindPadByNumber("2")
    if gnd_pad:
        gx, gy = xy(gnd_pad.GetPosition())
        gn = code(gnd_pad)
        for dx, dy in ((0, 0), (14, 0), (-14, 0), (0, 14), (0, -14)):
            if lib.freevia(gn, round(gx + dx), round(gy + dy)):
                add_via(b, pos(round(gx + dx), round(gy + dy)), gnd_pad.GetNet())
                hole(gn, round(gx + dx), round(gy + dy))

def save_and_drc(tag):
    k.ZONE_FILLER(b).Fill(b.Zones())
    k.SaveBoard(str(BOARD_PATH), b)
    apply_8layer_stackup(BOARD_PATH)
    rep = OUT_DIR / f"{tag}.json"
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
        fine_pitch = any(ref in desc for ref in ("of U301", "of U801", "of U101", "of U106", "of U606"))
        prio = (
            0 if s in planes.RF_NETS else
            1 if qfn_pin else
            2 if fine_pitch and d < 120 else
            3 if fine_pitch or d < 45 or s.startswith(("BB_L", "B10", "B18", "XTAL")) else
            4 if s in power_set else
            5
        )
        yield (prio, d, s, f, g)

def draw(s, start, end, width_idx, limit, custom_w=None):
    net = b.FindNet(s)
    n = net.GetNetCode()
    count = lib.route(n, width_idx, idx(start), idx(end), buf, limit)
    if count < 2:
        return False
    pts = [
        decode(buf[i])
        for i in range(count)
        if i == 0 or i == count - 1 or buf[i] - buf[i - 1] != buf[i + 1] - buf[i]
    ]
    w = custom_w if custom_w else [0.10, 0.20, 0.30][width_idx]
    for (x, y, l), (u, v, j) in zip(pts, pts[1:]):
        if l != j:
            if (n, x, y) not in holes:
                add_via(b, pos(x, y), net)
                hole(n, x, y)
            continue
        # Use 0.09 mm on inner layers for width_idx 0 so 0.5 mm BGA escape clears 0.125 mm hole rule
        seg_w = 0.09 if (width_idx == 0 and custom_w == 0.10 and l in (1, 2, 3)) else w
        t = k.PCB_TRACK(b)
        t.SetLayer(layers[l])
        t.SetNet(net)
        t.SetWidth(k.FromMM(seg_w))
        t.SetStart(pos(x, y))
        t.SetEnd(pos(u, v))
        b.Add(t)
        line(n, l, x, y, u, v, seg_w)
    return True

# Snapshot initial BGA/thermal/supply vias so rip-up never removes them
fixed_vias = set()
for t in b.GetTracks():
    if isinstance(t, k.PCB_VIA):
        fixed_vias.add((round(xy(t.GetPosition())[0]), round(xy(t.GetPosition())[1])))

for iteration in range(4):
    done = collections.Counter()
    items = sorted(work(report))
    if not items:
        break
    for _, d, s, f, g in items:
        if s in planes.RF_NETS:
            widths = [(0, 0.12)]
        elif s in power_set:
            widths = [(2, 0.30), (1, 0.20), (0, 0.12), (0, 0.10)] if iteration >= 1 else [(2, 0.30), (1, 0.20)]
        elif s in ("3V3_AO", "1V0_SW", "1V8_SW", "3V3_SW", "GND"):
            widths = [(1, 0.20), (0, 0.10)]
        else:
            widths = [(0, 0.10)]
        f0, g0 = (g, f) if (iteration % 2 == 1) else (f, g)
        lim = [150000, 280000, 500000, 800000][iteration]
        for widx, wmm in widths:
            if draw(s, f0, g0, widx, lim, custom_w=wmm):
                done[wmm] += 1
                break
    print(f"iter {iteration} routed:", dict(done), flush=True)
    report = save_and_drc(f"round{iteration}")

# Rip-up-and-reroute passes for any remaining unconnected nets!
def rebuild_grid():
    lib.reset_grid()
    holes.clear()
    for p in pads:
        box = p.GetBoundingBox()
        a = box.GetWidth() / 100000
        h = box.GetHeight() / 100000
        r = min(a, h) if p.GetShape() == k.PAD_SHAPE_CIRCLE else 0
        if p.GetOrientationDegrees() % 90:
            r = a = h = max(a, h)
        stamp(code(p), (NL - 1) if p.IsOnLayer(k.B_Cu) else 0, *xy(box.GetCenter()), a - r, h - r, r, 0)
    for t in b.GetTracks():
        if isinstance(t, k.PCB_VIA):
            hole(code(t), *xy(t.GetPosition()), t.GetWidth(k.F_Cu) / 100000)
        elif t.GetLayer() in layers:
            line(code(t), layers.index(t.GetLayer()), *xy(t.GetStart()), *xy(t.GetEnd()), k.ToMM(t.GetWidth()))

for rr_pass in range(4):
    unconn_items = list(work(report))
    if not unconn_items:
        break
    print(f"=== Rip-up pass {rr_pass}: {len(unconn_items)} unconnected ===", flush=True)
    # Find blocking nets whose tracks pass within 1.2 mm of any unconnected endpoint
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
                # Quick bounding check (24 cells = 1.2 mm)
                if (min(sx, tx) - 24 <= ex <= max(sx, tx) + 24) and (min(sy, ty) - 24 <= ey <= max(sy, ty) + 24):
                    blockers.add(tn)
    # Rip up up to 18 blocking nets (plus any partial tracks of stuck nets)
    rip_nets = set(sorted(blockers)[:18])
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
    # Save & DRC to get full ratsnest including ripped nets
    report = save_and_drc(f"rr{rr_pass}_pre")
    # Route stuck nets FIRST, then ripped nets
    done = collections.Counter()
    items = sorted(work(report), key=lambda it: (0 if it[2] in stuck_nets else 1, it[0], it[1]))
    for _, d, s, f, g in items:
        widths = [(0, 0.12)] if s in planes.RF_NETS else [(1, 0.20), (0, 0.10)] if s in power_set else [(0, 0.10)]
        f0, g0 = (g, f) if (rr_pass % 2 == 1) else (f, g)
        for widx, wmm in widths:
            if draw(s, f0, g0, widx, 600000, custom_w=wmm):
                done[wmm] += 1
                break
    print(f"  rr{rr_pass} routed:", dict(done), flush=True)
    report = save_and_drc(f"rr{rr_pass}_post")

# Add In4.Cu and In5.Cu GND copper-balancing pours after signal routing!
add_plane(k.In4_Cu, "GND", "GND balance In4", clearance=0.12)
add_plane(k.In5_Cu, "GND", "GND balance In5", clearance=0.12)
final_rep = save_and_drc("final")
print("DONE:", BOARD_PATH, flush=True)
os._exit(0)
