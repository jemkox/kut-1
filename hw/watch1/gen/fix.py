#!/usr/bin/env python3
"""fix.py — close the connections the router left open, one at a time,
keeping only changes KiCad's own DRC accepts (watch1 generator; run after
finish.py).

    python3 hw/watch1/gen/fix.py [board.kicad_pcb]

For each pair of items DRC reports as unconnected, it tries, in order:
- a straight track between them on each layer they both reach;
- the two L-shaped paths;
- the same with a via at the corner, to change layer.

A try is kept only if, after refilling the planes, no DRC rule counts more
violations than before and the unconnected count drops. Otherwise it is
undone.
"""
import os
import re
import sys
import tempfile

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
PCB = sys.argv[1] if len(sys.argv) > 1 else os.path.normpath(os.path.join(HERE, "..", "watch1.kicad_pcb"))
MM = pcbnew.FromMM
COPPER = [pcbnew.F_Cu, pcbnew.In1_Cu, pcbnew.In2_Cu, pcbnew.In3_Cu, pcbnew.In4_Cu, pcbnew.B_Cu]
LAYER = {"F.Cu": pcbnew.F_Cu, "B.Cu": pcbnew.B_Cu, "In1.GND": pcbnew.In1_Cu, "In2.Sig": pcbnew.In2_Cu,
         "In3.Sig": pcbnew.In3_Cu, "In3.Power": pcbnew.In3_Cu, "In4.GND": pcbnew.In4_Cu}


def drc(board):
    """(counts of each violation type, unconnected count, unconnected pairs)"""
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    with tempfile.NamedTemporaryFile(suffix=".rpt", delete=False) as t:
        path = t.name
    pcbnew.WriteDRCReport(board, path, pcbnew.EDA_UNITS_MM, True)
    text = open(path, encoding="utf-8").read()
    os.remove(path)
    counts = {}
    for k in re.findall(r"^\[(\w+)\]", text, re.M):
        counts[k] = counts.get(k, 0) + 1
    unc = int(re.search(r"Found (\d+) unconnected", text).group(1))
    pairs = []
    for block in text.split("[unconnected_items]")[1:]:
        items = re.findall(r"@\(([\d.,]+) mm, ([\d.,]+) mm\): (.*?) \[([^\]]+)\](?:.*? on ([\w.]+))?", block.split("\n[")[0])
        if len(items) >= 2:
            pairs.append([(float(x.replace(",", ".")), float(y.replace(",", ".")), kind, net, lay)
                          for x, y, kind, net, lay in items[:2]])
    return counts, unc, pairs


def layers_of(item):
    """the copper layers an endpoint offers"""
    x, y, kind, net, lay = item
    if kind.startswith("Via") or kind.startswith("Blind") or "Zone" in kind:
        return COPPER
    return [LAYER.get(lay, pcbnew.F_Cu)]


def track(board, a, b, layer, net, width):
    t = pcbnew.PCB_TRACK(board)
    t.SetStart(pcbnew.VECTOR2I(MM(a[0]), MM(a[1])))
    t.SetEnd(pcbnew.VECTOR2I(MM(b[0]), MM(b[1])))
    t.SetLayer(layer)
    t.SetWidth(width)
    t.SetNet(net)
    board.Add(t)
    return t


def via(board, p, net):
    v = pcbnew.PCB_VIA(board)
    v.SetPosition(pcbnew.VECTOR2I(MM(p[0]), MM(p[1])))
    v.SetWidth(MM(0.25))
    v.SetDrill(MM(0.15))
    v.SetNet(net)
    board.Add(v)
    return v


def ends(board, item):
    """the points an item can be joined at: a track's two ends (DRC names a
    track by its start, but its loose end may be the other one), else the
    reported point"""
    x, y = item[0], item[1]
    if item[2] == "Track":
        for t in board.GetTracks():
            if t.GetClass() == "PCB_TRACK" and t.GetNetname() == item[3]:
                s = t.GetStart()
                if abs(pcbnew.ToMM(s.x) - x) < 0.002 and abs(pcbnew.ToMM(s.y) - y) < 0.002:
                    e = t.GetEnd()
                    return [(x, y), (pcbnew.ToMM(e.x), pcbnew.ToMM(e.y))]
    return [(x, y)]


def tries(board, a, b):
    """lists of items to add for one unconnected pair, cheapest first"""
    net = board.FindNet(a[3])
    width = MM(0.3) if net.GetNetClassName() == "Power" else MM(0.1)
    la, lb = layers_of(a), layers_of(b)
    pa, pb = min(((p, q) for p in ends(board, a) for q in ends(board, b)),
                 key=lambda pq: (pq[0][0] - pq[1][0]) ** 2 + (pq[0][1] - pq[1][1]) ** 2)
    common = [l for l in la if l in lb]
    for layer in common:                                    # straight, then L-shapes
        yield lambda l=layer: [track(board, pa, pb, l, net, width)]
        for corner in ((pa[0], pb[1]), (pb[0], pa[1])):
            yield lambda l=layer, c=corner: [track(board, pa, c, l, net, width),
                                             track(board, c, pb, l, net, width)]
    for l1 in la:                                           # change layer at a corner via
        for l2 in lb:
            if l1 == l2:
                continue
            for corner in ((pa[0], pb[1]), (pb[0], pa[1]), ((pa[0] + pb[0]) / 2, (pa[1] + pb[1]) / 2)):
                yield lambda c=corner, x=l1, y=l2: [track(board, pa, c, x, net, width), via(board, c, net),
                                                    track(board, c, pb, y, net, width)]


def main():
    board = pcbnew.LoadBoard(PCB)
    base, unc, pairs = drc(board)
    print(f"start: {unc} unconnected")
    for a, b in pairs:
        if a[3] != b[3]:
            continue
        done = False
        for make in tries(board, a, b):
            added = make()
            counts, n, _ = drc(board)
            worse = [k for k, v in counts.items() if k != "unconnected_items" and v > base.get(k, 0)]
            if n < unc and not worse:
                base, unc, done = counts, n, True
                print(f"{a[3]}: closed ({len(added)} items), {unc} left")
                break
            for item in added:
                board.Delete(item)
        if not done:
            print(f"{a[3]}: no simple path from {a[:2]} to {b[:2]}")
    drc(board)
    pcbnew.SaveBoard(PCB, board)
    print(f"end: {unc} unconnected")


if __name__ == "__main__":
    main()
