#!/usr/bin/env python3
"""flex.py — the back flex's board, backflex/backflex.kicad_pcb (watch1
generator; run after gen_watch1.py).

    python3 hw/watch1/gen/flex.py

The flex lies on the back shell's floor. Coordinates are millimetres from
the case's centre, seen from the display side like the main board, 12
o'clock up. Positions were read from the photo of the opened shell
(2026-12-05, scaled by the 43.2 mm bezel). Treat them as ±1 mm until
checked against the shell itself:
- the heart-rate window's sensor pocket (-2.4, -0.6);
- the oval window beside it (4.9, -0.6), for the skin temperature sensor;
- the microphone ports at 10-11 o'clock (-13.2, -11.8) and 4 o'clock
  (15.8, 6.0), confirmed by you;
- the speaker box (x -19 to -8.3, y -8.4 to 3.6) and the charging pins
  (around (-1, 14)), which the flex avoids.

Sides: the sensors face the window, on the bottom layer. The microphones
sit on the top layer (the battery side), each over a hole in the flex,
and their gaskets seal the holes to the shell's ports. The tail runs out
at 12 o'clock, folds up past the battery's edge, and plugs into J603 on
the main board. Its fingers are on the top layer, flat out.
"""
import os
import sys

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import pcb  # noqa: E402

OUT = os.path.normpath(os.path.join(HERE, "..", "backflex"))
CX, CY = 100.0, 100.0
MM = pcbnew.FromMM

# (x0, y0, x1, y1) rectangles whose union is the outline
OUTLINE = [
    (-6.0, -4.5, 8.5, 3.5),            # the sensor pad under the window
    (-3.5, -26.0, 3.5, -4.0),          # the tail, out past 12 o'clock and up past the battery
    (-15.0, -13.8, -3.0, -9.8),        # arm to the 10-11 o'clock microphone
    (8.0, 1.5, 17.6, 7.6),             # arm to the 4 o'clock microphone (tight to the wall)
]
PLACE = {
    "U701": (-2.4, -0.6, 0, "B"),      # MAXM86161A under the window
    "U702": (4.9, -0.6, 0, "B"),       # MAX30208 in the oval window
    "U703": (-13.2, -11.8, 0, "F"),    # left microphone
    "U704": (15.6, 6.0, 0, "F"),        # right microphone
    "J701": (0.0, -24.0, 0, "F"),      # the tail's fingers
}
# the capacitors beside their parts (the Back flex sheet's order)
CAPS = {
    "C701": (-4.7, 2.6, "B"),          # VLED 10 µF, in a row under the module
    "C702": (-2.5, 2.6, "B"),          # VLDO
    "C703": (-0.3, 2.6, "B"),          # VREF
    "C704": (4.9, 2.6, "B"),           # MAX30208 VDD
    "C705": (-9.8, -11.8, "F"),        # left microphone
    "C706": (12.6, 5.6, "F"),          # right microphone
}


def outline(board):
    """the outline on Edge.Cuts; returns the polygon"""
    poly = pcbnew.SHAPE_POLY_SET()
    for x0, y0, x1, y1 in OUTLINE:
        r = pcbnew.SHAPE_POLY_SET()
        r.NewOutline()
        for x, y in ((x0, y0), (x1, y0), (x1, y1), (x0, y1)):
            r.Append(MM(CX + x), MM(CY + y))
        poly.BooleanAdd(r)
    shape = pcbnew.PCB_SHAPE(board)
    shape.SetShape(pcbnew.SHAPE_T_POLY)
    shape.SetPolyShape(poly)
    shape.SetLayer(pcbnew.Edge_Cuts)
    shape.SetWidth(MM(0.05))
    shape.SetFilled(False)
    board.Add(shape)
    return poly


def edge_band(board, poly, width):
    """a keep-out band just inside the outline, so the router keeps its
    copper the edge clearance away (Freerouting ignores the board rule)"""
    inner = poly.CloneDropTriangulation()
    inner.Deflate(MM(width), pcbnew.CORNER_STRATEGY_ROUND_ALL_CORNERS, MM(0.01))
    band = poly.CloneDropTriangulation()
    band.BooleanSubtract(inner)
    for i in range(band.OutlineCount()):
        z = pcbnew.ZONE(board)
        z.SetIsRuleArea(True)
        z.SetDoNotAllowTracks(True)
        z.SetDoNotAllowVias(True)
        z.SetDoNotAllowCopperPour(True)
        z.SetDoNotAllowPads(False)
        z.SetDoNotAllowFootprints(False)
        ls = pcbnew.LSET()
        ls.AddLayer(pcbnew.F_Cu)
        ls.AddLayer(pcbnew.B_Cu)
        z.SetLayerSet(ls)
        z.SetZoneName("edge clearance")
        ol = z.Outline()                # the zone's own polygon (SetOutline would keep a
        ol.AddOutline(band.COutline(i))  # pointer to a Python temporary)
        for h in range(band.HoleCount(i)):
            ol.AddHole(band.CHole(i, h))
        board.Add(z)


def main():
    comps, nets = pcb.netlist(os.path.join(OUT, "backflex.kicad_sch"))
    board = pcbnew.BOARD()
    board.SetCopperLayerCount(2)
    ds = board.GetDesignSettings()
    ds.SetBoardThickness(MM(0.12))
    ds.m_TrackMinWidth = MM(0.09)       # JLCPCB flex, 0.5 oz: 0.09 / 0.09 mm
    ds.m_MinClearance = MM(0.09)
    ds.m_CopperEdgeClearance = MM(0.2)
    nc = ds.m_NetSettings.GetDefaultNetclass()
    nc.SetClearance(MM(0.09))
    nc.SetTrackWidth(MM(0.1))
    nc.SetViaDiameter(MM(0.35))         # JLCPCB flex regular via: 0.15 / 0.35 mm
    nc.SetViaDrill(MM(0.15))
    ds.m_ViasMinSize = MM(0.35)
    ds.m_MinThroughDrill = MM(0.15)
    ds.m_HoleClearance = MM(0.1)
    ds.m_HoleToHoleMin = MM(0.2)
    ds.m_ViasMinAnnularWidth = MM(0.1)
    poly = outline(board)
    edge_band(board, poly, 0.2)
    netinfo = {}
    for n in sorted(set(nets.values())):
        netinfo[n] = pcbnew.NETINFO_ITEM(board, n)
        board.Add(netinfo[n])

    fps = {}
    for ref, c in sorted(comps.items()):
        if ref.startswith("#"):
            continue
        f = pcb.load(c["fp"])
        f.SetFPID(pcbnew.LIB_ID(*c["fp"].split(":", 1)))
        f.SetReference(ref)
        f.SetValue(c["value"])
        if ref in ("U703", "U704"):     # their outlines reach past the arms' edges
            for g in f.GraphicalItems():
                if g.GetLayer() == pcbnew.F_SilkS and g.GetClass() != "PCB_TEXT":
                    g.SetLayer(pcbnew.F_Fab)
        if c["no_bom"]:             # the tail's fingers: part of the flex, nothing to place
            f.SetAttributes(f.GetAttributes() | pcbnew.FP_EXCLUDE_FROM_BOM | pcbnew.FP_EXCLUDE_FROM_POS_FILES)
        f.SetPath(pcbnew.KIID_PATH(c["path"]))
        for p in f.Pads():
            n = nets.get((ref, p.GetNumber()))
            if n:
                p.SetNet(netinfo[n])
        board.Add(f)
        fps[ref] = f

    def put(f, x, y, rot, side):
        if side == "B" and not f.IsFlipped():
            f.Flip(f.GetPosition(), pcbnew.FLIP_DIRECTION_LEFT_RIGHT)
        f.SetOrientationDegrees(rot)
        f.SetPosition(pcbnew.VECTOR2I(MM(CX + x), MM(CY + y)))

    for ref, (x, y, rot, side) in PLACE.items():
        if ref in fps and not ref.startswith("C"):
            put(fps[ref], x, y, rot, side)
    for ref, (x, y, side) in CAPS.items():
        put(fps[ref], x, y, 0 if side == "B" else 90, side)
    # the MAX30208's middle column is boxed in by its side pads: a via in
    # each of those pads (0.35 / 0.15 mm, JLCPCB's regular flex via) takes it to the
    # other layer
    for p in fps["U702"].Pads():
        if p.GetNumber() in ("8", "9"):     # SDA, SCL: the router reaches 7 and 10 itself
            v = pcbnew.PCB_VIA(board)
            v.SetPosition(p.GetPosition())
            v.SetWidth(MM(0.35))
            v.SetDrill(MM(0.15))
            v.SetNet(p.GetNet())
            v.SetLocked(True)
            board.Add(v)
    # the board's name along the tail (logo.py found no free spot on the
    # crowded main board): KUT-1, "kut" in Old Turkic runes, Bozkurt's head
    logo = pcbnew.FootprintLoad(os.path.join(OUT, "..", "watch1.pretty"), "KUT1_Logo")
    logo.SetFPID(pcbnew.LIB_ID("watch1", "KUT1_Logo"))
    logo.SetReference("LOGO1")
    logo.SetBoardOnly(True)
    board.Add(logo)
    logo.SetOrientationDegrees(90)        # reads from the tail's end towards the sensors
    logo.SetPosition(pcbnew.VECTOR2I(MM(CX), MM(CY - 14.5)))
    path = os.path.join(OUT, "backflex.kicad_pcb")
    pcbnew.SaveBoard(path, board)
    import json
    pro_path = os.path.join(OUT, "backflex.kicad_pro")
    pro = json.load(open(pro_path))
    pro.setdefault("erc", {}).setdefault("rule_severities", {}).update(
        {"lib_symbol_issues": "ignore", "lib_symbol_mismatch": "ignore",
         "footprint_link_issues": "ignore", "single_global_label": "ignore"})
    pro.setdefault("board", {}).setdefault("design_settings", {}).setdefault("rule_severities", {}).update(
        {"text_height": "ignore", "silk_overlap": "ignore", "silk_over_copper": "ignore",
         "silk_edge_clearance": "ignore"})
    json.dump(pro, open(pro_path, "w"), indent=2)
    print(f"{len(fps)} parts on the back flex")


if __name__ == "__main__":
    main()
