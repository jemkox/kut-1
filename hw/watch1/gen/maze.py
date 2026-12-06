#!/usr/bin/env python3
"""maze.py — route the connections Freerouting gives up on, with a grid
A* search over the board's copper layers (watch1 generator; after fix.py).

    python3 hw/watch1/gen/maze.py [board.kicad_pcb]

Each copper layer becomes a 0.05 mm grid. Every other net's copper, grown
by the clearance plus half a track, is blocked, and so are the board's
edge and the unplated holes. The search may change layer through a via
where the via itself fits. It routes on the signal layers (F.Cu, In2, In3,
B.Cu) only: the ground planes In1 and In4 stay whole.
Each route is kept only if KiCad's DRC (fix.drc) shows no new violation.
"""
import heapq
import math
import os
import sys

import numpy as np
import pcbnew
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import fix  # noqa: E402

PCB = sys.argv[1] if len(sys.argv) > 1 else os.path.normpath(os.path.join(HERE, "..", "watch1.kicad_pcb"))
CX, CY, R = 100.0, 100.0, 18.0
RES = 20                                   # grid cells per mm (0.05 mm)
N = int(2 * (R + 1) * RES)
CLR, TW, VIA = 0.09, 0.1, 0.25
LAYERS = fix.COPPER
# the signal layers; In1 and In4 are solid ground, crossed only by vias
COST = {pcbnew.F_Cu: 1, pcbnew.In2_Cu: 1, pcbnew.In3_Cu: 1, pcbnew.B_Cu: 1}
VIA_COST = 30
SAFE = 0.03                                # grid rounding margin
HOLE_CLR = 0.2                             # copper to an unplated hole (the board's rule)
HOLE_GAP = 0.2 + 0.15 + 0.02               # hole to hole: the rule plus a drill, centre to centre


def near_holes(board):
    """cells where a new via's hole would sit too close to any existing
    hole, its own net's vias included"""
    m = Image.new("1", (N, N), 0)
    d = ImageDraw.Draw(m)
    r = HOLE_GAP * RES
    pts = [t.GetPosition() for t in board.GetTracks() if t.GetClass() == "PCB_VIA"]
    pts += [p.GetPosition() for f in board.GetFootprints() for p in f.Pads()
            if p.GetAttribute() in (pcbnew.PAD_ATTRIB_PTH, pcbnew.PAD_ATTRIB_NPTH)]
    for q in pts:
        cx, cy = px(pcbnew.ToMM(q.x), pcbnew.ToMM(q.y))
        d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=1)
    return np.array(m, dtype=bool)


def px(x, y):
    return (x - CX + R + 1) * RES, (y - CY + R + 1) * RES


def blocked(board, net, grow):
    """per layer, a boolean grid: True where a track of this net may not go"""
    masks = {l: Image.new("1", (N, N), 0) for l in LAYERS}
    draws = {l: ImageDraw.Draw(m) for l, m in masks.items()}
    g = grow * RES

    def poly_on(layer, ps):
        for i in range(ps.OutlineCount()):
            o = ps.COutline(i)
            pts = [px(pcbnew.ToMM(o.CPoint(k).x), pcbnew.ToMM(o.CPoint(k).y)) for k in range(o.PointCount())]
            if len(pts) > 2:
                draws[layer].polygon(pts, fill=1)

    for t in board.GetTracks():
        if t.GetNetname() == net:
            continue
        if t.GetClass() == "PCB_VIA":
            x, y = (pcbnew.ToMM(t.GetPosition().x), pcbnew.ToMM(t.GetPosition().y))
            r = (pcbnew.ToMM(t.GetWidth(pcbnew.F_Cu)) / 2) * RES + g
            for l in LAYERS:
                if t.IsOnLayer(l):
                    cx, cy = px(x, y)
                    draws[l].ellipse((cx - r, cy - r, cx + r, cy + r), fill=1)
            continue
        a, b = t.GetStart(), t.GetEnd()
        w = pcbnew.ToMM(t.GetWidth()) * RES + 2 * g
        p0 = px(pcbnew.ToMM(a.x), pcbnew.ToMM(a.y))
        p1 = px(pcbnew.ToMM(b.x), pcbnew.ToMM(b.y))
        draws[t.GetLayer()].line([p0, p1], fill=1, width=max(1, int(round(w))))
        for p in (p0, p1):
            draws[t.GetLayer()].ellipse((p[0] - w / 2, p[1] - w / 2, p[0] + w / 2, p[1] + w / 2), fill=1)
    for f in board.GetFootprints():
        for pad in f.Pads():
            if pad.GetNetname() == net and pad.GetNetname():
                continue
            npth = pad.GetAttribute() == pcbnew.PAD_ATTRIB_NPTH
            for l in LAYERS:
                if pad.IsOnLayer(l) or npth:
                    ps = pcbnew.SHAPE_POLY_SET()
                    # an unplated hole keeps the hole-clearance rule (0.2 mm), not 0.09
                    g2 = grow - CLR + HOLE_CLR if npth else grow
                    pad.TransformShapeToPolygon(ps, l, int(MMi(g2)), MMi(0.005), pcbnew.ERROR_INSIDE)
                    poly_on(l, ps)
    for z in board.Zones():                 # keep-outs, and other nets' planes on their layers
        if z.GetIsRuleArea():
            if z.GetDoNotAllowTracks():
                for l in LAYERS:
                    if z.IsOnLayer(l):
                        poly_on(l, z.Outline())
            continue
    grids = {l: np.array(m, dtype=bool) for l, m in masks.items()}
    yy, xx = np.mgrid[0:N, 0:N]
    out = np.hypot(xx / RES - (R + 1), yy / RES - (R + 1)) > (R - 0.2 - TW / 2 - 0.05)
    for l in grids:
        grids[l] |= out
    return grids


def MMi(v):
    return pcbnew.FromMM(v)


def astar(grids, via_ok, start, goal):
    """start, goal: lists of (x, y, layer) cells; returns a list of cells"""
    goals = set(goal)
    gx = sum(g[0] for g in goal) / len(goal)
    gy = sum(g[1] for g in goal) / len(goal)
    openq, came, cost = [], {}, {}
    for s in start:
        cost[s] = 0
        heapq.heappush(openq, (0, s))
    steps = [(1, 0, 1), (-1, 0, 1), (0, 1, 1), (0, -1, 1), (1, 1, 1.414), (1, -1, 1.414),
             (-1, 1, 1.414), (-1, -1, 1.414)]
    seen = 0
    while openq and seen < 25_000_000:
        _, cur = heapq.heappop(openq)
        seen += 1
        if cur in goals:
            path = [cur]
            while path[-1] in came:
                path.append(came[path[-1]])
            return path[::-1]
        x, y, l = cur
        moves = [((x + dx, y + dy, l), c * COST[l]) for dx, dy, c in steps] if l in COST else []
        if via_ok[y, x]:
            moves += [((x, y, m), VIA_COST) for m in COST if m != l]
        for nxt, c in moves:
            nx_, ny_, nl = nxt
            if not (0 <= nx_ < N and 0 <= ny_ < N) or (grids[nl][ny_, nx_] and nxt not in goals):
                continue
            nc = cost[cur] + c
            if nc < cost.get(nxt, 1e18):
                cost[nxt] = nc
                came[nxt] = cur
                heapq.heappush(openq, (nc + math.hypot(nx_ - gx, ny_ - gy), nxt))
    return None


def cells_of(board, item, net):
    """grid cells (on their layers) an endpoint offers; for a plane, all of
    its filled copper (DRC names a zone by one corner point)"""
    if "Zone" in item[2]:
        out = []
        for z in board.Zones():
            if z.GetIsRuleArea() or z.GetNetname() != net:
                continue
            for l in LAYERS:
                if not z.IsOnLayer(l):
                    continue
                m = Image.new("1", (N, N), 0)
                d = ImageDraw.Draw(m)
                fp = z.GetFilledPolysList(l)
                for i in range(fp.OutlineCount()):
                    o = fp.COutline(i)
                    pts = [px(pcbnew.ToMM(o.CPoint(k).x), pcbnew.ToMM(o.CPoint(k).y)) for k in range(o.PointCount())]
                    if len(pts) > 2:
                        d.polygon(pts, fill=1)
                ys, xs = np.nonzero(np.array(m, dtype=bool))
                out += [(int(x), int(y), l) for x, y in zip(xs[::3], ys[::3])]
        return out
    pts = fix.ends(board, item)
    layers = fix.layers_of(item)
    out = []
    for x, y in pts:
        c, r = px(x, y)
        out += [(int(round(c)), int(round(r)), l) for l in layers]
    return out


def commit(board, path, net):
    """the path as tracks and vias; returns the items added"""
    added, seg_start = [], path[0]
    netinfo = board.FindNet(net)
    width = MMi(0.3) if netinfo.GetNetClassName() == "Power" else MMi(TW)

    def mm(c):
        return (c[0] / RES - R - 1 + CX, c[1] / RES - R - 1 + CY)

    for i in range(1, len(path)):
        prev, cur = path[i - 1], path[i]
        nxt = path[i + 1] if i + 1 < len(path) else None
        if cur[2] != prev[2]:                              # a via
            if (prev[0], prev[1]) != (seg_start[0], seg_start[1]):
                added.append(fix.track(board, mm(seg_start), mm(prev), prev[2], netinfo, width))
            added.append(fix.via(board, mm(cur), netinfo))
            seg_start = cur
            continue
        straight = nxt and nxt[2] == cur[2] and (nxt[0] - cur[0], nxt[1] - cur[1]) == (cur[0] - prev[0], cur[1] - prev[1])
        if not straight:
            added.append(fix.track(board, mm(seg_start), mm(cur), cur[2], netinfo, width))
            seg_start = cur
    return added


def main():
    board = pcbnew.LoadBoard(PCB)
    base, unc, pairs = fix.drc(board)
    print(f"start: {unc} unconnected")
    for a, b in pairs:
        if a[3] != b[3]:
            continue
        net = a[3]
        grow = CLR + TW / 2 + SAFE
        grids = blocked(board, net, grow)
        vgrids = blocked(board, net, CLR + VIA / 2 + SAFE)
        via_ok = ~np.logical_or.reduce([vgrids[l] for l in LAYERS]) & ~near_holes(board)
        path = astar(grids, via_ok, cells_of(board, a, net), cells_of(board, b, net))
        if not path:
            print(f"{net}: no path")
            continue
        added = commit(board, path, net)
        counts, n, _ = fix.drc(board)
        worse = {k: (base.get(k, 0), v) for k, v in counts.items()
                 if k != "unconnected_items" and v > base.get(k, 0)}
        if n < unc and not worse:
            base, unc = counts, n
            print(f"{net}: routed ({len(added)} items), {unc} left")
        else:
            for it in added:
                board.Delete(it)
            print(f"{net}: path found but DRC refused it: {worse or 'no fewer unconnected'}")
    fix.drc(board)
    pcbnew.SaveBoard(PCB, board)
    print(f"end: {unc} unconnected")


if __name__ == "__main__":
    main()
