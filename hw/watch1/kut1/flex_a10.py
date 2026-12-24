#!/usr/bin/env python3
"""flex_a10.py — the back flex for the A10 case (DRAFT), kut1/flex/backflex.kicad_pcb.

    python3 hw/watch1/kut1/flex_a10.py              # place and outline
    python3 hw/watch1/gen/route.py hw/watch1/kut1/flex/backflex.kicad_pcb

Same parts and schematic as the donor flex (kut1/prototype/backflex.kicad_sch),
laid out on the A10 caseback's geometry (cnc/a10/a10.py, features.py). Flex
coordinates are millimetres from the case centre as seen from the display
side with 12 o'clock up, so flex (x, y) = A10 case (x, -y).

- the central disc (r 8.1) is centred on the optical window (0.70, 1.60 in
  case coordinates): MAXM86161A (U701) centred on it, MAX30208 (U702) at
  case (-3.95, 1.60), three 0402 capacitors in a row 3.85 mm toward 12 and
  one 0201 beside U702, all on the window side (bottom layer), as a10.py's
  envelopes have them;
- two ICS-43434 microphones on the battery side (top layer), each over a
  0.64 mm hole: the port is at x = 9.2, y = +-10 (features.py), the package
  centre 0.71 mm beyond it (rot 270 gives that offset);
- an arm from the disc to each microphone pad, and the tail toward 12 o'clock
  through the carrier's channel (x +-5.5, y 17..21).

NOT SETTLED (STATUS.md, "Back flex"): how the tail reaches the main board.
J603 sits on the board's display-side face at 12 o'clock, but the board is a
hole-free disc held at its rim, so the tail would have to wrap the board edge
inside the shoulder (r 19.04..19.9), where A10 has no notch. The fingers here
are placed for a rear-face landing; see kut1/flex/README.md.
The microphone pads sit 1.1 mm lower (z -1.57) than the disc (z -0.47): the
arms need a step-down. The wolf art (gen/art.py) and a bend model are not
added yet.
"""
import json
import math
import os
import sys

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "gen"))
import pcb  # noqa: E402
import flex as base  # noqa: E402

OUT = os.path.join(HERE, "flex")
pcb.OUT = os.path.join(HERE, "prototype")        # watch1.pretty of the A10 project
CX, CY = 100.0, 100.0
MM = pcbnew.FromMM

WX, WY = 0.70, -1.60                              # optical window centre (flex coordinates)
DISC_R = 8.1
MIC_PORT_X = 9.2
MIC_Y = (-10.0, 10.0)                             # north, south
MIC_PAD = (4.55, 3.35)                            # flex under each microphone (features.py)
TAIL_FOLD = -17.7                                 # the floor ends at r 18.1 (a10.py): the tail lies flat to here, x +-3.5
TAIL_UP = 11.6                                    # exact unfolded 19.6 mm path matching a10.py (no +2.87 mm buckling slack)
TAIL = (-3.5, TAIL_FOLD - TAIL_UP, 3.5, -8.0)
WALL = 19.7

RECTS = [
    (5.0, -9.5, 8.4, -4.5),                       # arm to the north microphone
    (5.0, 4.5, 8.4, 9.5),                         # arm to the south microphone
]
for y in MIC_Y:
    RECTS.append((MIC_PORT_X - MIC_PAD[0] / 2 + 0.0, y - MIC_PAD[1] / 2, MIC_PORT_X + MIC_PAD[0] / 2 + 0.0, y + MIC_PAD[1] / 2))
# the package (3.5 x 2.65) is centred 0.71 beyond the port, so the pad is wider
# than features.py's 4.55 x 3.35 box (which stops 0.2 mm short of the package's far end);
# 7.0..12.0 leaves 0.2 mm to the pocket wall at x 12.2 and room for the 0201 beside it
RECTS[2] = (7.0, -11.675, 12.0, -8.325)
RECTS[3] = (7.0, 8.325, 12.0, 11.675)

PLACE = {
    "U701": (WX, WY, 0, "B"),                     # PPG, centred on the window
    "U702": (WX - 4.65, WY, 0, "B"),              # MAX30208 (a10.py U702_space)
    "U703": (MIC_PORT_X + 0.71, MIC_Y[0], 270, "F"),
    "U704": (MIC_PORT_X + 0.71, MIC_Y[1], 270, "F"),
    "J701": (0.0, TAIL_FOLD - TAIL_UP + 1.5, 0, "B"),   # fingers 0.5 mm short of the end
}
CAPS = {
    "C701": (WX - 2.5, WY - 3.85, "B"),
    "C702": (WX, WY - 3.85, "B"),
    "C703": (WX + 2.5, WY - 3.85, "B"),
    "C704": (WX - 4.65, WY + 1.65, "B"),
    "C705": (7.55, MIC_Y[0], "F"),
    "C706": (7.55, MIC_Y[1], "F"),
}


def poly_rect(x0, y0, x1, y1):
    r = pcbnew.SHAPE_POLY_SET()
    r.NewOutline()
    for x, y in ((x0, y0), (x1, y0), (x1, y1), (x0, y1)):
        r.Append(MM(CX + x), MM(CY + y))
    return r


def poly_disc(x, y, r, n=96):
    d = pcbnew.SHAPE_POLY_SET()
    d.NewOutline()
    for k in range(n):
        a = 2 * math.pi * k / n
        d.Append(MM(CX + x + r * math.cos(a)), MM(CY + y + r * math.sin(a)))
    return d


def outline(board):
    poly = poly_disc(WX, WY, DISC_R)
    for r in RECTS:
        poly.BooleanAdd(poly_rect(*r))
    poly.BooleanIntersection(poly_disc(0, 0, WALL))
    poly.BooleanAdd(poly_rect(*TAIL))               # the tail is unfolded: it leaves the wall circle
    # polyimide does not like sharp inside corners: round them (R 0.8 mm)
    poly.Inflate(MM(0.8), pcbnew.CORNER_STRATEGY_ROUND_ALL_CORNERS, MM(0.02))
    poly.Deflate(MM(0.8), pcbnew.CORNER_STRATEGY_ROUND_ALL_CORNERS, MM(0.02))
    shape = pcbnew.PCB_SHAPE(board)
    shape.SetShape(pcbnew.SHAPE_T_POLY)
    shape.SetPolyShape(poly)
    shape.SetLayer(pcbnew.Edge_Cuts)
    shape.SetWidth(MM(0.05))
    shape.SetFilled(False)
    board.Add(shape)
    return poly


def main():
    comps, nets = pcb.netlist(os.path.join(OUT, "backflex.kicad_sch"))
    board = pcbnew.BOARD()
    board.SetCopperLayerCount(2)
    ds = board.GetDesignSettings()
    ds.SetBoardThickness(MM(0.12))
    ds.m_TrackMinWidth = MM(0.09)
    ds.m_MinClearance = MM(0.09)
    ds.m_CopperEdgeClearance = MM(0.2)
    nc = ds.m_NetSettings.GetDefaultNetclass()
    nc.SetClearance(MM(0.085))
    nc.SetTrackWidth(MM(0.09))
    nc.SetViaDiameter(MM(0.35))
    nc.SetViaDrill(MM(0.15))
    pwr_nc = pcbnew.NETCLASS("Power")
    pwr_nc.SetClearance(MM(0.085))
    pwr_nc.SetTrackWidth(MM(0.20))
    pwr_nc.SetViaDiameter(MM(0.35))
    pwr_nc.SetViaDrill(MM(0.15))
    ds.m_NetSettings.SetNetclass("Power", pwr_nc)
    ds.m_NetSettings.SetNetclassPatternAssignment("3V3_AO", "Power")
    ds.m_NetSettings.SetNetclassPatternAssignment("GND", "Power")
    ds.m_MinClearance = MM(0.085)
    ds.m_TrackMinWidth = MM(0.085)
    ds.m_ViasMinSize = MM(0.35)
    ds.m_MinThroughDrill = MM(0.15)
    ds.m_HoleClearance = MM(0.1)
    ds.m_HoleToHoleMin = MM(0.2)
    ds.m_ViasMinAnnularWidth = MM(0.1)
    poly = outline(board)
    base.edge_band(board, poly, 0.2)

    def via_keepout(name, x0, y0, x1, y1):
        z = pcbnew.ZONE(board)
        z.SetIsRuleArea(True)
        z.SetDoNotAllowTracks(False)
        z.SetDoNotAllowVias(True)
        z.SetDoNotAllowCopperPour(False)
        z.SetDoNotAllowPads(False)
        z.SetDoNotAllowFootprints(False)
        ls = pcbnew.LSET()
        ls.AddLayer(pcbnew.F_Cu)
        ls.AddLayer(pcbnew.B_Cu)
        z.SetLayerSet(ls)
        z.SetZoneName(name)
        ol = z.Outline()
        ol.NewOutline()
        for x, y in ((x0, y0), (x1, y0), (x1, y1), (x0, y1)):
            ol.Append(MM(CX + x), MM(CY + y))
        board.Add(z)

    x, y, _, _ = PLACE["J701"]
    via_keepout("J701 fingers no-via", x - 3.4, y - 1.5, x + 3.4, y + 1.5)
    # (no keepout over the microphones: their 5 and 6 pads sit on the outer column with
    # no way out on the top layer, so they get a via each, below)
    x, y, _, _ = PLACE["U701"]
    via_keepout("U701 PPG no-via", x - 1.25, y - 2.3, x + 1.25, y + 2.3)
    for ref, (x, y, _) in CAPS.items():
        via_keepout(f"{ref} no-via", x - 0.7, y - 0.45, x + 0.7, y + 0.45)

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
        f.Reference().SetVisible(False)
        f.SetValue(c["value"])
        if ref in ("U703", "U704"):
            for g in f.GraphicalItems():
                if g.GetLayer() == pcbnew.F_SilkS and g.GetClass() != "PCB_TEXT":
                    g.SetLayer(pcbnew.F_Fab)
        if c["no_bom"]:
            f.SetAttributes(f.GetAttributes() | pcbnew.FP_EXCLUDE_FROM_BOM | pcbnew.FP_EXCLUDE_FROM_POS_FILES)
        f.SetPath(pcbnew.KIID_PATH(c["path"]))
        for p in f.Pads():
            n = nets.get((ref, p.GetNumber()))
            if n:
                p.SetNet(netinfo[n])
            # Enlarge ICS-43434 bottom acoustic port NPTH from 0.50 -> 0.75 mm (TDK spec, matches 0.76 mm gasket ID)
            if ref in ("U703", "U704") and p.GetAttribute() == pcbnew.PAD_ATTRIB_NPTH:
                p.SetSize(pcbnew.VECTOR2I(MM(0.75), MM(0.75)))
                p.SetDrillSize(pcbnew.VECTOR2I(MM(0.75), MM(0.75)))
            # Trim MAX30208 LGA-10 land pattern to ADI datasheet spec (0.45x0.35 outer, 0.22x0.25 center)
            # so I2C_SDA/SCL (pads 8,9) escape cleanly on B.Cu with 0.09/0.09 mm rules and ZERO via-in-pad!
            if ref == "U702":
                pn = p.GetNumber()
                if pn in ("1", "2", "3", "4", "5", "6"):
                    p.SetSize(pcbnew.VECTOR2I(MM(0.45), MM(0.35)))
                elif pn in ("7", "8", "9", "10"):
                    p.SetSize(pcbnew.VECTOR2I(MM(0.22), MM(0.25)))
        board.Add(f)
        fps[ref] = f

    def put(f, x, y, rot, side):
        if side == "B" and not f.IsFlipped():
            f.Flip(f.GetPosition(), pcbnew.FLIP_DIRECTION_LEFT_RIGHT)
        f.SetOrientationDegrees(rot)
        f.SetPosition(pcbnew.VECTOR2I(MM(CX + x), MM(CY + y)))

    for ref, (x, y, rot, side) in PLACE.items():
        put(fps[ref], x, y, rot, side)
    for ref, (x, y, side) in CAPS.items():
        put(fps[ref], x, y, 0 if side == "B" else 90, side)
    # Keep ALL SMT pads on U702, U703, U704 100% free of open unfilled vias on 2-layer flex!
    for r in ("U702", "U703", "U704"):
        for q in fps[r].Pads():
            if q.GetAttribute() == pcbnew.PAD_ATTRIB_SMD:
                pos = q.GetPosition()
                px, py = pos.x / 1e6 - CX, pos.y / 1e6 - CY
                sx, sy = q.GetSize().x / 2e6 + 0.15, q.GetSize().y / 2e6 + 0.15
                via_keepout(f"{r} pad {q.GetNumber()} no-via", px - sx, py - sy, px + sx, py + sy)
    # Keep ALL bends, stiffener hinge, and stepped mic arms 100% free of vias
    via_keepout("tail_bend_and_stiffener_no_via", -3.6, TAIL_FOLD - TAIL_UP - 0.5, 3.6, -15.5)
    via_keepout("mic_arm_north_no_via", 4.6, -9.9, 8.6, -4.1)
    via_keepout("mic_arm_south_no_via", 4.6, 4.1, 8.6, 9.9)
    # the board's name along the tail: KUT-1, "kut" in Old Turkic runes (the donor flex's logo)
    logo = pcbnew.FootprintLoad(os.path.join(HERE, "prototype", "watch1.pretty"), "KUT1_Logo")
    logo.SetFPID(pcbnew.LIB_ID("watch1", "KUT1_Logo"))
    logo.SetReference("LOGO1")
    logo.SetBoardOnly(True)
    board.Add(logo)
    logo.SetOrientationDegrees(270)
    logo.SetPosition(pcbnew.VECTOR2I(MM(CX), MM(CY - 11.5)))
    path = os.path.join(OUT, "backflex.kicad_pcb")
    pcbnew.SaveBoard(path, board)
    base.apply_flex_stackup(path)
    # report where each microphone's sound port landed
    b = pcbnew.LoadBoard(path)
    for f in b.GetFootprints():
        if f.GetReference() in ("U703", "U704"):
            for p in f.Pads():
                if p.GetAttribute() == pcbnew.PAD_ATTRIB_NPTH:
                    q = p.GetPosition()
                    print(f.GetReference(), "port at", round(q.x / 1e6 - CX, 3), round(q.y / 1e6 - CY, 3))
    pro_path = os.path.join(OUT, "backflex.kicad_pro")
    pro = json.load(open(pro_path))
    ns = pro.setdefault("net_settings", {})
    default_cls = next(cl for cl in ns.get("classes", [{"name": "Default"}]) if cl["name"] == "Default")
    default_cls.update(clearance=0.085, track_width=0.09, via_diameter=0.35, via_drill=0.15)
    pwr_cls = dict(default_cls, name="Power", track_width=0.20, clearance=0.085, priority=0)
    ns["classes"] = [cl for cl in ns.get("classes", []) if cl["name"] not in ("Default", "Power")] + [default_cls, pwr_cls]
    ns["netclass_patterns"] = [{"netclass": "Power", "pattern": "3V3_AO"}, {"netclass": "Power", "pattern": "GND"}]
    pro.setdefault("erc", {}).setdefault("rule_severities", {}).update(
        {"lib_symbol_issues": "ignore", "lib_symbol_mismatch": "ignore",
         "footprint_link_issues": "ignore", "single_global_label": "ignore"})
    pro.setdefault("board", {}).setdefault("design_settings", {}).setdefault("rule_severities", {}).update(
        {"text_height": "error", "silk_overlap": "error", "silk_over_copper": "error",
         "silk_edge_clearance": "error"})
    json.dump(pro, open(pro_path, "w"), indent=2)
    print(f"{len(fps)} parts on the A10 back flex")
    sys.stdout.flush()
    os._exit(0)


if __name__ == "__main__":
    main()
