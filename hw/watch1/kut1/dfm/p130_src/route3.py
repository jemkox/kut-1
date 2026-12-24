"""KUT-1 P129: finish routing with pf8.cpp (negotiated congestion).

    PYTHONPATH=/usr/lib/python3/dist-packages python3 route_pf.py export SRC.kicad_pcb WORK
    WORK/pf8 WORK/in.txt WORK/out.txt 60
    PYTHONPATH=... python3 route_pf.py import WORK OUT.kicad_pcb
    PYTHONPATH=... python3 route_pf.py finish OUT.kicad_pcb dfm/P129/watch1.kicad_pcb
    ART_MAIN=dfm/P129/watch1.kicad_pcb python3 art_a10.py main; python3 route_pf.py seal dfm/P129/watch1.kicad_pcb

SRC keeps its copper; parts are moved to the prototype board's places first. RF, power and
plane nets keep their (wide) tracks as fixed copper, signal nets may be ripped and rerouted.
"""
import collections
import json
import math
import re
import subprocess
import sys
from pathlib import Path
import numpy as np
import pcbnew as k

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "gen"))
import planes
LAYERS = [k.F_Cu, k.In2_Cu, k.In3_Cu, k.In4_Cu, k.In5_Cu, k.B_Cu]
PLANE = {"GND", "3V3_AO", "1V0_SW"}
POWER = PLANE | {"BQ_SYS", "VBAT", "VCHG", "RX_OUT", "RX_RECT", "RX_AC1", "RX_AC2", "RX_L", "BB_LX1", "BB_LX2",
                 "B10_SW", "B18_SW", "3V3_SW", "1V8_SW", "1V2_SW", "LRA_P", "LRA_N", "SPK_P", "SPK_N"}
VIPPO = {"U301", "U801", "U101", "U104", "U106"}      # balls that may carry a filled via at their centre
PRO = HERE / "dfm" / "P129" / "rules.kicad_pro"      # the project rules (KiCad rewrites watch1.kicad_pro)
u = lambda v: v / 25000 - 4000
isvia = lambda t: isinstance(t, k.PCB_VIA)


def sync(b, proto):
    """move parts to the prototype's places; return (old pad boxes of moved parts)"""
    src = {f.GetReference(): f for f in k.LoadBoard(str(proto)).GetFootprints()}
    moved = []
    for f in b.GetFootprints():
        s = src[f.GetReference()]
        if f.GetPosition() != s.GetPosition() or f.GetOrientationDegrees() != s.GetOrientationDegrees():
            moved.append(f.GetReference())
            for p in f.Pads():
                if p.GetNumber():
                    OLD.append((p.GetNetname(), p.GetLayer(), p.GetBoundingBox()))
            f.SetOrientationDegrees(s.GetOrientationDegrees())
            f.SetPosition(s.GetPosition())
    return moved


OLD = []
KEEP = []     # polygons a zone still points into
# FPGA ground balls whose In1/In6 plane piece is cut off by the neighbours' antipads: tie with a track
LONE = [(-3.5, -1.0), (-6.5, -1.0)]
# pins that "pf8 in.txt x 0 diag" reports as walled in by fixed copper
CLEAR = [(-4.8, 4.2), (-9.45, 8.65), (-9.85, 8.65)]


def export(src, work, free=()):
    b = k.LoadBoard(src)
    moved = sync(b, HERE / "prototype" / "watch1.kicad_pcb")
    print("moved", moved)
    for z in list(b.Zones()):
        if not z.GetIsRuleArea() and z.GetLayer() in (k.In4_Cu, k.In5_Cu):
            b.Delete(z)
    fixednet = lambda n: (n in POWER or n in planes.RF_NETS) and n not in free
    pads = [p for p in b.GetPads() if p.GetNumber() and p.GetNetname()]
    allpads = [p for p in b.GetPads() if p.GetNumber()]
    # power copper that ended on a moved pad, or now lies under one, goes (plain numbers: SWIG loops are slow)
    kill = set()
    tr = {t.m_Uuid.AsString(): t for t in b.GetTracks()}
    rect = lambda q: (q.GetX(), q.GetY(), q.GetRight(), q.GetBottom())
    lay = lambda p: k.F_Cu if p.IsOnLayer(k.F_Cu) else k.B_Cu
    AP = [(p.GetNetname(), lay(p), rect(p.GetBoundingBox())) for p in allpads]
    names = [p[0] for p in AP]
    PA = np.array([p[2] for p in AP], float); PL = np.array([p[1] for p in AP]); PN = np.array(names, dtype=object)
    PM = np.array([p.GetParentFootprint().GetReference() in moved for p in allpads])
    old = [(n, l, rect(bb)) for n, l, bb in OLD]
    G = {}      # id: (net, layer or None, x0, y0, x1, y1, halfwidth)
    for i, t in tr.items():
        s, e = t.GetStart(), t.GetEnd()
        G[i] = (t.GetNetname(), None if isvia(t) else t.GetLayer(), s.x, s.y, e.x, e.y, 70000 if isvia(t) else t.GetWidth() / 2)
    def onpad(x, y, m, extra):
        return m & (PA[:, 0] - extra <= x) & (x <= PA[:, 2] + extra) & (PA[:, 1] - extra <= y) & (y <= PA[:, 3] + extra)
    for i, (n, l, x0, y0, x1, y1, w) in G.items():
        if l is None:
            if onpad(x0, y0, PM & (PN != n), 215000).any(): kill.add(i)
            continue
        if any(on == n and ol == l and any(r[0] <= x <= r[2] and r[1] <= y <= r[3] for x, y in ((x0, y0), (x1, y1))) for on, ol, r in old): kill.add(i)
        m = PM & (PN != n) & (PL == l)
        near = m & (PA[:, 0] - 3e5 <= max(x0, x1)) & (min(x0, x1) <= PA[:, 2] + 3e5) & (PA[:, 1] - 3e5 <= max(y0, y1)) & (min(y0, y1) <= PA[:, 3] + 3e5)
        if near.any():
            js = max(2, int(math.hypot(x1 - x0, y1 - y0) / 50000) + 2)
            for j in range(js):
                x, y = x0 + (x1 - x0) * j / (js - 1), y0 + (y1 - y0) * j / (js - 1)
                q = PA[near]; d = np.hypot(np.maximum(0, np.maximum(q[:, 0] - x, x - q[:, 2])), np.maximum(0, np.maximum(q[:, 1] - y, y - q[:, 3])))
                if d.min() < w + 89000: kill.add(i); break
    # power stubs that wall in a pin go too: the router redraws them (widen() makes them wide again)
    for cx, cy in CLEAR:
        for i, (n, l, x0, y0, x1, y1, w) in G.items():
            if not fixednet(n) or n in planes.RF_NETS: continue
            dx, dy = x1 - x0, y1 - y0; q = dx * dx + dy * dy
            x, y = (cx + 100) * 1e6 - x0, (cy + 100) * 1e6 - y0
            t = max(0, min(1, (x * dx + y * dy) / q)) if q else 0
            if math.hypot(x - t * dx, y - t * dy) < w + 330000: kill.add(i)
    # prune loose ends of fixed nets
    bynet = collections.defaultdict(dict)
    for i, g in G.items():
        if i not in kill and fixednet(g[0]): bynet[g[0]][i] = g
    for n, items in bynet.items():
        def held(i, x, y, l):
            m = (PN == n) if l is None else (PN == n) & (PL == l)
            if onpad(x, y, m, 0).any(): return True
            for j, (_, m2, a, c, d, e, w) in items.items():
                if j == i or not (l is None or m2 is None or l == m2): continue
                dx, dy = d - a, e - c; q = dx * dx + dy * dy
                t = max(0, min(1, ((x - a) * dx + (y - c) * dy) / q)) if q else 0
                if math.hypot(x - a - t * dx, y - c - t * dy) <= max(w, 45000): return True
            return False
        while True:
            dead = [i for i, (_, l, x0, y0, x1, y1, w) in items.items()
                    if (n != "GND" and not held(i, x0, y0, None) if l is None else not (held(i, x0, y0, l) and held(i, x1, y1, l)))]
            if not dead: break
            for i in dead: del items[i]
            kill |= set(dead)
    for i in kill: b.Delete(tr[i])
    print("fixed copper removed around moved parts:", len(kill), dict(collections.Counter(G[i][0] for i in kill)))
    codes = b.GetNetInfo().NetsByNetcode()
    out = ["N %d" % max(codes)]
    isl = next(z for z in b.Zones() if z.GetNetname() == "1V0_SW").GetBoundingBox()
    out.append("I %f %f %f %f" % (u(isl.GetX()) + 8, u(isl.GetY()) + 8, u(isl.GetRight()) - 8, u(isl.GetBottom()) - 8))
    tracks = collections.defaultdict(list)
    for t in b.GetTracks(): tracks[t.GetNetname()].append(t)
    for c, ni in codes.items():
        n = ni.GetNetname()
        if not c or not n: continue
        cntp = names.count(n)
        rip = cntp > 1 and n in free      # pf8 finds the open nets itself
        out.append("n %d %s %d %d" % (c, n.replace(" ", "_"), n in PLANE, bool(rip)))
        for t in tracks[n]:
            fx = fixednet(n) or cntp < 2
            if isvia(t): out.append("V %d %.3f %.3f %d" % (c, u(t.GetPosition().x), u(t.GetPosition().y), 2 if fx and t.GetWidth(k.F_Cu) > 260000 else fx))
            elif t.GetLayer() in LAYERS:
                out.append("S %d %d %.3f %.3f %.3f %.3f %.3f %d" % (c, LAYERS.index(t.GetLayer()), u(t.GetStart().x), u(t.GetStart().y), u(t.GetEnd().x), u(t.GetEnd().y), t.GetWidth() / 50000, fx))
            else: raise SystemExit("track on plane layer")
    for p in b.GetPads():
        if not (p.IsOnLayer(k.F_Cu) or p.IsOnLayer(k.B_Cu)) or (p.GetNumber() == "" and p.GetAttribute() != k.PAD_ATTRIB_NPTH): continue
        q = p.GetBoundingBox(); w, h = q.GetWidth() / 50000, q.GetHeight() / 50000
        r = min(w, h) if p.GetShape() == k.PAD_SHAPE_CIRCLE else 0
        if p.GetNumber() == "": raise SystemExit("npth pad: not handled")
        if p.GetOrientationDegrees() % 90:       # diamond (U107 centre pad): slices as obstacles, inner square as pad
            half = min(p.GetSize().x, p.GetSize().y) / 50000 * math.sqrt(2)
            for j in range(-int(half), int(half) + 1):
                out.append("O %d %d %.3f %.3f %.3f %.3f 0 0 0" % (p.GetNetCode(), 0 if p.IsOnLayer(k.F_Cu) else 5, u(q.GetCenter().x), u(q.GetCenter().y) + j, max(.1, half - abs(j)), .5))
            w = h = half / 2; r = 0
        ref = p.GetParentFootprint().GetReference()
        out.append("P %d %d %.3f %.3f %.3f %.3f %.3f %d %d" % (p.GetNetCode() or 30000, 0 if p.IsOnLayer(k.F_Cu) else 5, u(q.GetCenter().x), u(q.GetCenter().y), w - r, h - r, r,
                   min(p.GetSize().x, p.GetSize().y) < 280000, ref in VIPPO))
    out += ["L %g %g" % (x * 40, y * 40) for x, y in LONE]
    (Path(work) / "in.txt").write_text("\n".join(out).replace("P 30000", "P -5") + "\n")
    k.SaveBoard(str(Path(work) / "base.kicad_pcb"), b)


def widen(b):
    """make thin tracks of power nets as wide as their neighbours allow (0.09 mm clearance)"""
    A = lambda v: np.array(v, float).reshape(-1, len(v[0]) if v else 4) / 1e6
    pads = [p for p in b.GetPads() if p.GetNumber()]
    pr = A([(q.GetX(), q.GetY(), q.GetRight(), q.GetBottom()) for q in (p.GetBoundingBox() for p in pads)])
    pn = np.array([p.GetNetCode() for p in pads]); pf = np.array([p.IsOnLayer(k.F_Cu) for p in pads])
    vs = [t for t in b.GetTracks() if isvia(t)]; sg = [t for t in b.GetTracks() if not isvia(t)]
    vp = A([(t.GetPosition().x, t.GetPosition().y) for t in vs]); vn = np.array([t.GetNetCode() for t in vs])
    S = A([(t.GetStart().x, t.GetStart().y, t.GetEnd().x, t.GetEnd().y) for t in sg])
    sn = np.array([t.GetNetCode() for t in sg]); sl = np.array([t.GetLayer() for t in sg]); sw = np.array([t.GetWidth() / 2e6 for t in sg])
    got = collections.Counter()
    for i, t in enumerate(sg):
        n = t.GetNetname()
        if n not in POWER or sw[i] > .101: continue
        x0, y0, x1, y1 = S[i]; m = max(2, int(math.hypot(x1 - x0, y1 - y0) / .02) + 2)
        P = np.stack([np.linspace(x0, x1, m), np.linspace(y0, y1, m)], 1)[:, None, :]
        lim = [.15 if n not in PLANE else .10]
        q = pr[(pn != sn[i]) & (pf if sl[i] == k.F_Cu else ~pf if sl[i] == k.B_Cu else pf & ~pf)][None]
        if q.size: lim.append(np.hypot(np.maximum(0, np.maximum(q[..., 0] - P[..., 0], P[..., 0] - q[..., 2])), np.maximum(0, np.maximum(q[..., 1] - P[..., 1], P[..., 1] - q[..., 3]))).min() - .092)
        lim.append(np.hypot(*(vp[vn != sn[i]][None] - P).transpose(2, 0, 1)).min() - .275 - .002)
        o = (sn != sn[i]) & (sl == sl[i]); q = S[o][None]
        if q.size:
            d = q[..., 2:] - q[..., :2]; l2 = (d ** 2).sum(-1); l2[l2 == 0] = 1e-12
            r = np.clip(((P - q[..., :2]) * d).sum(-1) / l2, 0, 1)
            lim.append((np.hypot(*(P - q[..., :2] - r[..., None] * d).transpose(2, 0, 1)) - sw[o][None]).min() - .092)
        lim.append(18.80 - np.hypot(P[..., 0] - 100, P[..., 1] - 100).max())
        w = max(sw[i], math.floor(min(lim) * 200) / 200)
        if w > .045: sw[i] = w; t.SetWidth(k.FromMM(float(2 * w)))
        got[round(2 * w, 2)] += 1
    print("power segments by final width:", dict(sorted(got.items())))


def imp(work, dst):
    b = k.LoadBoard(str(Path(work) / "base.kicad_pcb"))
    nets = {n.GetNetCode(): n for n in b.GetNetInfo().NetsByNetcode().values()}
    lines = (Path(work) / "out.txt").read_text().split("\n")
    fixed = set()
    for l in (Path(work) / "in.txt").read_text().split("\n"):
        t = l.split()
        if t and t[0] in "SV" and t[-1] == "0": fixed.add(int(t[1]))
    for t in list(b.GetTracks()):
        if t.GetNetCode() in fixed: b.Delete(t)
    for t in list(b.GetTracks()):
        if not isvia(t) and t.GetNetname() == "1V8_SW" and t.GetLayer() == k.F_Cu and min(math.hypot(q.x / 1e6 - 100 + 13.45, q.y / 1e6 - 100 + 4.3) for q in (t.GetStart(), t.GetEnd())) < .35: b.Delete(t)
    P = lambda x, y: k.VECTOR2I(round((float(x) + 4000) * 25000), round((float(y) + 4000) * 25000))
    nw = 0
    for l in lines:
        t = l.split()
        if not t: continue
        if t[0] == "S":
            s = k.PCB_TRACK(b); s.SetLayer(LAYERS[int(t[2])]); s.SetStart(P(t[3], t[4])); s.SetEnd(P(t[5], t[6])); s.SetWidth(round(float(t[7]) * 50000)); s.SetNet(nets[int(t[1])]); b.Add(s); nw += 1
        elif t[0] == "V":
            v = k.PCB_VIA(b); v.SetPosition(P(t[2], t[3])); v.SetWidth(k.FromMM(.25)); v.SetDrill(k.FromMM(.15)); v.SetNet(nets[int(t[1])]); v.SetRemoveUnconnected(True); v.SetKeepStartEnd(True); b.Add(v)
        elif t[0] != "C": print(l)
    if len(sys.argv)<5: widen(b)
    b.BuildConnectivity(); k.ZONE_FILLER(b).Fill(b.Zones())
    k.SaveBoard(dst, b)
    Path(dst).with_suffix(".kicad_pro").write_text(PRO.read_text())
    print("segments", nw)


def save(b, dst):
    """fill, save, then put back what SaveBoard loses: the 8-layer stackup and the project rules"""
    b.BuildConnectivity(); k.ZONE_FILLER(b).Fill(b.Zones()); k.SaveBoard(str(dst), b)
    dst = Path(dst); ref = (HERE / "dfm" / "P129" / "stackup8.txt").read_text().split("=====\n"); t = dst.read_text()
    a, z = t.index("\t(layers\n"), t.index("\t(setup\n"); t = t[:a] + ref[0] + t[z:]
    a, z = t.index("\t\t(stackup\n"), t.index("\t\t(pad_to_mask_clearance"); t = t[:a] + ref[1] + t[z:]
    dst.write_text(t); dst.with_suffix(".kicad_pro").write_text(PRO.read_text())


def drc(pcb):
    out = Path(str(HERE / "D" / "fdrc.json"))
    subprocess.run(["kicad-cli", "pcb", "drc", "--schematic-parity", "--severity-all", "--all-track-errors", "--format", "json", "-o", str(out), str(pcb)], stdout=subprocess.DEVNULL, check=False)
    return json.loads(out.read_text())


def finish(src, dst):
    """what is left after import: narrow power tracks that miss 0.09 mm by a hair, loose stubs, silkscreen
    outlines that collide, then the In4/In5 GND balance pours. dst must be P129/watch1.kicad_pcb (parity)."""
    save(k.LoadBoard(src), dst)
    pours = False; gap = []
    for n in range(16):
        rep = drc(dst); v = [x for x in rep["violations"] if x["type"] != "lib_footprint_mismatch"]     # (outlines moved to Fab below)
        print("pass", n, "open", len(rep["unconnected_items"]), "parity", len(rep["schematic_parity"]), dict(collections.Counter(x["type"] for x in v)), flush=True)
        if not v and pours: break
        b = k.LoadBoard(dst); idx = {t.m_Uuid.AsString(): t for t in b.GetTracks()}; kill = set(); refs = set()
        for x in v:
            ty = x["type"]; ts = [idx[i["uuid"]] for i in x["items"] if i["uuid"] in idx]
            if ty in ("track_dangling", "via_dangling"): kill |= {i["uuid"] for i in x["items"]}
            elif ty == "clearance":
                a = float(re.search(r"actual (-?[\d.]+)", x["description"]).group(1))
                w = [t for t in ts if not isvia(t) and t.GetNetname() in POWER and t.GetWidth() > 180000]
                if a > 0.06 and w: w[0].SetWidth(w[0].GetWidth() - k.FromMM(2 * (0.0915 - a)))
                elif pours and [t for t in ts if isvia(t) and t.GetNetname() == "GND"]: gap += [t.GetPosition() for t in ts if isvia(t)]
                else: print("  LEFT:", x["description"], [i["description"] for i in x["items"]])
            elif ty.startswith("silk"): refs |= set(re.findall(r" of ([A-Z]+\d+) on", " ".join(i["description"] for i in x["items"][:1])))
            else: print("  LEFT:", ty, [i["description"] for i in x["items"]])
        for i in kill:
            if i in idx: b.Delete(idx[i])
        for r in refs:
            for g in b.FindFootprintByReference(r).GraphicalItems():
                if g.GetLayer() in (k.F_SilkS, k.B_SilkS): g.SetLayer(k.F_Fab if g.GetLayer() == k.F_SilkS else k.B_Fab)
        if refs: print("  silkscreen outline to Fab:", sorted(refs))
        if not kill and not pours:
            pours = True
            for l, name in ((k.In4_Cu, "GND balance In4"), (k.In5_Cu, "GND balance In5")): planes.plane(b, l, "GND", name).SetLocalClearance(k.FromMM(.12))
        if gap:     # a GND via that the pour touches gets its inner pad back: keep the pour off where a track needs that space
            for z in list(b.Zones()):
                if z.GetZoneName() == "pour gap": b.Delete(z)
            ps = k.SHAPE_POLY_SET()
            for p in gap:
                ps.NewOutline()
                for i in range(16): ps.Append(int(p.x + 260000 * math.cos(i * math.pi / 8)), int(p.y + 260000 * math.sin(i * math.pi / 8)))
            ps.Simplify(); KEEP.append(ps)
            for i in range(ps.OutlineCount()):      # one area each: KiCad saves only the first outline of a zone
                z = k.ZONE(b); z.SetIsRuleArea(True); z.SetZoneName("pour gap"); ls = k.LSET(); ls.AddLayer(k.In4_Cu); ls.AddLayer(k.In5_Cu); z.SetLayerSet(ls)
                z.SetDoNotAllowTracks(False); z.SetDoNotAllowVias(False); z.SetDoNotAllowPads(False); z.SetDoNotAllowFootprints(False)
                (z.SetDoNotAllowZoneFills if hasattr(z, "SetDoNotAllowZoneFills") else z.SetDoNotAllowCopperPour)(True)
                z.Outline().AddOutline(ps.COutline(i)); b.Add(z)
        save(b, dst)


if __name__ == "__main__":
    if sys.argv[1] == "export": export(sys.argv[2], sys.argv[3], set(sys.argv[4:]))
    elif sys.argv[1] == "finish": finish(sys.argv[2], sys.argv[3])
    elif sys.argv[1] == "seal":      # after art_a10.py: stackup and rules back, then the full DRC
        save(k.LoadBoard(sys.argv[2]), sys.argv[2]); r = drc(sys.argv[2])
        print("open", len(r["unconnected_items"]), "parity", len(r["schematic_parity"]), dict(collections.Counter(x["severity"] + " " + x["type"] for x in r["violations"])))
    else: imp(sys.argv[2], sys.argv[3])
    sys.stdout.flush(); import os; os._exit(0)
