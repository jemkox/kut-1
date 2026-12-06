#!/usr/bin/env python3
"""planes.py — the main board's planes and BGA fan-out before autorouting
(watch1 generator; run after place.py, before route.py).

    python3 hw/watch1/gen/planes.py

- In1 and In4 are ground planes over the whole board, kept solid: the
  router may only reach them with vias (place.py makes them "power"
  layers). In3 is a signal layer; in3_pours() fills its free copper with
  3V3_AO and the 1V0_SW island after routing (finish.py).
- Every FPGA ball that carries a net gets a via in its pad: 0.25 / 0.15
  mm, filled and capped (JLCPCB's free via-in-pad). At JLCPCB's 0.09 mm
  rules no track fits between two balls, and with the outer ring escaping
  on the top layer its tracks fenced in some edge balls (L5, L11).
- The ESP32's centre pad gets a 3 × 3 grid of ground vias.

All vias are through vias (a standard 6-layer board); place.py keeps the
battery side clear under these via fields.
"""
import math
import os

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
PCB = os.path.normpath(os.path.join(HERE, "..", "watch1.kicad_pcb"))
CX, CY, R = 100.0, 100.0, 18.0
MM = pcbnew.FromMM
KEEP = []


def disc(inset):
    poly = pcbnew.SHAPE_POLY_SET()
    poly.NewOutline()
    for i in range(96):
        a = 2 * math.pi * i / 96
        poly.Append(MM(CX + (R - inset) * math.cos(a)), MM(CY + (R - inset) * math.sin(a)))
    return poly


def plane(board, layer, net, name, rect=None, priority=0):
    z = pcbnew.ZONE(board)
    z.SetLayer(layer)
    z.SetNet(board.FindNet(net))
    z.SetZoneName(name)
    z.SetLocalClearance(MM(0.09))       # the fab minimum: 0.15 chopped the planes up between the BGA vias
    z.SetMinThickness(MM(0.09))
    z.SetThermalReliefGap(MM(0.1))
    z.SetThermalReliefSpokeWidth(MM(0.15))
    z.SetAssignedPriority(priority)
    if rect:
        x0, y0, x1, y1 = rect
        shape = pcbnew.SHAPE_POLY_SET()
        shape.NewOutline()
        for x, y in ((x0, y0), (x1, y0), (x1, y1), (x0, y1)):
            shape.Append(MM(CX + x), MM(CY + y))
    else:
        shape = disc(0.3)
    ol = z.Outline()
    ol.AddOutline(shape.COutline(0))
    KEEP.append(shape)                  # the zone may still point into it
    board.Add(z)
    return z


def via(board, pos, net, d=0.25, drill=0.15, bottom=None):
    """a filled via in a pad, through all six layers"""
    v = pcbnew.PCB_VIA(board)
    # through vias only: a standard 6-layer board (JLCPCB fills and caps
    # vias in pads for free; blind vias need their pricier HDI process).
    # place.py keeps the battery side clear under these via fields
    v.SetPosition(pos)
    v.SetWidth(MM(d))
    v.SetDrill(MM(drill))
    v.SetNet(net)
    v.SetLocked(True)
    board.Add(v)


# nets that carry current get 0.3 mm tracks (the router's default is 0.1 mm):
# the cell, the charger, every regulator's input, switch node and output,
# the LRA and the speaker
# (not the FPGA's rails: a 0.3 mm track can't reach its 0.5 mm balls. 1V0_SW
# gets a plane island under the FPGA; 1V8_SW and 3V3_SW draw <100 mA)
POWER_NETS = ["VBAT", "VCHG", "BQ_PMID", "BQ_SW", "BQ_SYS", "BB_LX1", "BB_LX2", "B10_SW",
              "B18_SW", "LRA_P", "LRA_N", "SPK_P", "SPK_N"]
# the 1V0_SW island on In3: the FPGA (top) and its buck U105 (bottom) lie
# inside it; mm from the board's centre
CORE_ISLAND = (-11.0, -9.5, 1.0, 4.0)


def power_class():
    """the Power net class in the project file, read when the board loads"""
    import json
    path = PCB[:-len(".kicad_pcb")] + ".kicad_pro"
    pro = json.load(open(path))
    ns = pro.setdefault("net_settings", {})
    default = next(c for c in ns["classes"] if c["name"] == "Default")
    power = dict(default, name="Power", track_width=0.3, clearance=0.1, priority=0)
    ns["classes"] = [c for c in ns["classes"] if c["name"] != "Power"] + [power]
    ns["netclass_patterns"] = [{"netclass": "Power", "pattern": n} for n in POWER_NETS]
    json.dump(pro, open(path, "w"), indent=2)


def in3_pours(board):
    """after routing: In3's free copper as 3V3_AO, with the 1V0_SW island
    under the FPGA on top of it"""
    names = {z.GetZoneName() for z in board.Zones()}
    if "3V3_AO In3" not in names:           # once: a later run only refills them
        plane(board, pcbnew.In3_Cu, "3V3_AO", "3V3_AO In3")
    if "1V0_SW island In3" not in names:
        plane(board, pcbnew.In3_Cu, "1V0_SW", "1V0_SW island In3", CORE_ISLAND, 1)


def main():
    power_class()
    board = pcbnew.LoadBoard(PCB)
    ds = board.GetDesignSettings()
    ds.m_ViasMinSize = MM(0.25)
    ds.m_MinThroughDrill = MM(0.15)
    ds.m_ViasMinAnnularWidth = MM(0.05)    # JLCPCB: 0.25 mm via, 0.15 mm hole
    ds.m_HoleClearance = MM(0.1)
    ds.m_HoleToHoleMin = MM(0.2)
    nc = ds.m_NetSettings.GetDefaultNetclass()
    nc.SetViaDiameter(MM(0.25))
    nc.SetViaDrill(MM(0.15))
    # run on a fresh board from pcb.py and place.py: it has no planes or tracks yet
    zones = [plane(board, pcbnew.In1_Cu, "GND", "GND In1"),
             plane(board, pcbnew.In4_Cu, "GND", "GND In4")]
    fps = {f.GetReference(): f for f in board.GetFootprints()}
    n = 0
    for p in fps["U301"].Pads():
        num = p.GetNumber()
        # at 0.09 mm rules no track fits between two balls, and the outer
        # ring's escapes fence each other in: every ball with a net gets a via
        if True:
            net = p.GetNetname()
            if net and not net.startswith("unconnected"):
                # the core rail's balls go one layer deeper, to its island
                via(board, p.GetPosition(), p.GetNet())
                n += 1
    # the charger (U101, a 0.5 mm 5 x 5 chip-scale package): vias only in its
    # inner 3 x 3 balls. The outer ring escapes on the surface; with vias in
    # every ball, an inner ball's via was ringed by eight others on every
    # layer and could not get out (the middle one, TS, leaves through the
    # unused RESET ball's gap at D3)
    for p in fps["U101"].Pads():
        net = p.GetNetname()
        num = p.GetNumber()
        if num[0] in "BCD" and num[1] in "234" and net and not net.startswith("unconnected"):
            via(board, p.GetPosition(), p.GetNet())
            n += 1
    ep = [p for p in fps["U201"].Pads() if p.GetNumber() == "57"][0]
    c = ep.GetPosition()
    for dx in (-1.2, 0.0, 1.2):
        for dy in (-1.2, 0.0, 1.2):
            via(board, pcbnew.VECTOR2I(c.x + MM(dx), c.y + MM(dy)), ep.GetNet(), 0.3, 0.15)
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    pcbnew.SaveBoard(PCB, board)
    print(f"planes: {len(zones)}; vias in the FPGA's and the charger's balls: {n}; ESP32 centre pad: 9")


if __name__ == "__main__":
    main()
