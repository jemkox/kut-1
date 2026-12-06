#!/usr/bin/env python3
"""replace_part.py — move one boxed-in part next to copper of its net and
reconnect it (watch1 generator; used once routing is otherwise complete).

    python3 hw/watch1/gen/replace_part.py C303

The part's tracks are removed. It is then tried at spots around the vias
of its first pad's net, on its own side, nearest first. A spot is kept
when maze.py connects both pads and KiCad's DRC shows no new violation.
"""
import math
import os
import sys

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import fix  # noqa: E402
import maze  # noqa: E402

# fix.py and maze.py read the board from argv[1]; here that is the part
fix.PCB = maze.PCB = os.path.normpath(os.path.join(HERE, "..", "watch1.kicad_pcb"))
import numpy as np  # noqa: E402


def main(ref):
    b = pcbnew.LoadBoard(fix.PCB)
    f = [x for x in b.GetFootprints() if x.GetReference() == ref][0]
    net1 = [p for p in f.Pads() if p.GetNumber() == "1"][0].GetNetname()
    pads = {(p.GetPosition().x, p.GetPosition().y) for p in f.Pads()}
    for t in list(b.GetTracks()):            # its tracks: anything touching its pads
        if t.GetClass() == "PCB_TRACK" and ((t.GetStart().x, t.GetStart().y) in pads or (t.GetEnd().x, t.GetEnd().y) in pads):
            b.Delete(t)
    base, unc, _ = fix.drc(b)
    side_layer = f.GetLayer()
    others = [maze_bbox(x) for x in b.GetFootprints() if x.GetLayer() == side_layer and x.GetReference() != ref]
    vias = [v for v in b.GetTracks() if v.GetClass() == "PCB_VIA" and v.GetNetname() == net1]
    spots = []
    for v in vias:
        vx, vy = pcbnew.ToMM(v.GetPosition().x), pcbnew.ToMM(v.GetPosition().y)
        for r in (0.6, 0.8, 1.0, 1.3, 1.6, 2.0, 2.5):
            for k in range(16):
                a = 2 * math.pi * k / 16
                spots.append((r, vx + r * math.cos(a), vy + r * math.sin(a)))
    spots.sort()
    tried = 0
    for r, x, y in spots:
        for rot in (0, 90):
            f.SetOrientationDegrees(rot)
            f.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(x), pcbnew.FromMM(y)))
            bb = maze_bbox(f)
            if any(not (bb[2] + 0.15 <= o[0] or o[2] + 0.15 <= bb[0] or bb[3] + 0.15 <= o[1] or o[3] + 0.15 <= bb[1]) for o in others):
                continue
            if math.hypot(max(abs(bb[0] - 100), abs(bb[2] - 100)), max(abs(bb[1] - 100), abs(bb[3] - 100))) > 17.6:
                continue
            counts, n, pairs = fix.drc(b)
            tried += 1
            if any(k not in ("unconnected_items",) and v > base.get(k, 0) for k, v in counts.items()):
                continue
            added = []
            for a_, c_ in pairs:
                if a_[3] != c_[3]:
                    continue
                net = a_[3]
                grids = maze.blocked(b, net, maze.CLR + maze.TW / 2)
                vg = maze.blocked(b, net, maze.CLR + maze.VIA / 2)
                via_ok = ~np.logical_or.reduce([vg[l] for l in maze.LAYERS])
                path = maze.astar(grids, via_ok, maze.cells_of(b, a_, net), maze.cells_of(b, c_, net))
                if path:
                    added += maze.commit(b, path, net)
            counts, n, _ = fix.drc(b)
            worse = [k for k, v in counts.items() if k != "unconnected_items" and v > base.get(k, 0)]
            if n == 0 and not worse:
                fix.drc(b)
                pcbnew.SaveBoard(fix.PCB, b)
                print(f"{ref} at ({x - 100:.2f}, {y - 100:.2f}) mm, rotation {rot}: all connected after {tried} spots")
                return
            for it in added:
                b.Delete(it)
            if tried >= 60:
                print(f"{ref}: no spot in {tried} tries")
                return
    print(f"{ref}: no free spot")


def maze_bbox(f):
    c = f.GetCourtyard(f.GetLayer() == pcbnew.B_Cu and pcbnew.B_CrtYd or pcbnew.F_CrtYd)
    bb = c.BBox() if c.OutlineCount() else f.GetBoundingBox(False)
    return (pcbnew.ToMM(bb.GetX()), pcbnew.ToMM(bb.GetY()), pcbnew.ToMM(bb.GetRight()), pcbnew.ToMM(bb.GetBottom()))


if __name__ == "__main__":
    main(sys.argv[1])
