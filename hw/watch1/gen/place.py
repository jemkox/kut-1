#!/usr/bin/env python3
"""place.py — a first floor plan on watch1.kicad_pcb (watch1 generator; run
after pcb.py). Places the ICs and connectors where FLOORPLAN says, then
each passive as close as it fits to the IC it serves, on the same side.

    python3 hw/watch1/gen/place.py

Board coordinates are millimetres from the board's centre, seen from the
display side, 12 o'clock up (+y is towards 6 o'clock), the side button at
3 o'clock. The case features come from photos of the opened Zeblaze
(2026-12-05, against a caliper): heart-rate window Ø≈20 mm at the centre,
speaker box at 9 o'clock, charging pins at 6 o'clock ≈15 mm out, button at
3 o'clock. Top is the display side (the panel's tail connector, the FPGA
and its memories); bottom is the battery side (power, sensors, pads), parts
there at most ≈1 mm tall (README, "Area").
"""
import math
import os
import re
import sys

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
PCB = os.path.normpath(os.path.join(HERE, "..", "watch1.kicad_pcb"))
CX, CY, R = 100.0, 100.0, 18.0
EDGE = 0.4                           # copper to edge, plus margin
GAP = 0.15                           # between courtyards
# the charger's corner: its 0.5 mm package and its resistors left the router
# no room, so passives there start further out and keep a wider gap
ROOMY = {"U101", "U102", "U103"}
ROOMY_GAP = 0.35
MM = pcbnew.FromMM

# ref: (x, y, rotation, side); "B" is the battery side
FLOORPLAN = {
    # display side
    "U301": (-5.0, -1.0, 0, "F"),      # FPGA
    "U401": (-3.0, -11.0, 90, "F"),    # PSRAM, next to the FPGA's top banks (6/7)
    "U201": (7.5, -3.0, 0, "F"),       # ESP32
    "AE201": (9.7, -11.5, 0, "F"),   # antenna at the edge, 1 o'clock: its keep-out clears J603
    "U402": (6.5, 5.6, 90, "F"),        # NAND
    "J501": (0.5, 12.5, 0, "F"),      # the panel's tail connector, 6 o'clock
    "U501": (-12.5, 6.5, 90, "F"),     # display bus switch
    "U502": (-11.5, 0.0, 0, "F"),
    "X301": (-1.0, 6.5, 0, "F"),       # 25 MHz
    "Y201": (13.5, 1.0, 90, "F"),      # 32 kHz
    # battery side
    "U105": (-6.0, -6.0, 0, "B"),      # 1V0 under the FPGA
    "U106": (3.0, -6.0, 0, "B"),       # 1V8 (right of the 1V0 buck: room for both inductors)
    "U107": (-10.5, -3.0, 0, "B"),     # 1V2
    "U104": (2.0, 3.0, 0, "B"),        # load switch
    "U103": (6.0, 9.0, 0, "B"),        # 3V3_AO buck-boost
    "U101": (-5.5, 9.0, 0, "F"),       # charger: display side, which has more room (its
                                       # 0.5 mm balls choked the battery side); vias to the pins
    "U102": (0.0, 12.0, 0, "B"),       # fuel gauge
    "J102": (-2.5, 15.3, 0, "B"),      # charging pins (6 o'clock)
    "J101": (6.0, 14.0, 0, "B"),       # battery
    "J103": (15.5, 0.0, 90, "B"),      # side button (3 o'clock)
    "U601": (1.5, 6.0, 0, "B"),        # expander, next to the charger whose INT/PG it reads
    "U602": (9.5, 1.0, 0, "B"),        # IMU
    "U603": (13.0, -5.0, 90, "B"),     # hall, by the button
    "U606": (8.0, -11.0, 0, "B"),      # compass (not fitted)
    "U607": (-10.1, 6.5, 0, "B"),      # haptic driver
    "J601": (-4.48, 6.23, 0, "B"),    # LRA
    "U608": (-11.0, -8.5, 0, "B"),     # speaker amplifier, by the speaker (9 o'clock)
    "J602": (-15.5, -2.0, 90, "B"),    # speaker
    "J603": (-1.5, -12.5, 0, "B"),     # the back flex's socket, 12 o'clock edge
}
STAGED_OFF = ()
HOLES_DEG = (27.6, 127.0)
KEEP_ROTATION = {"J501", "J603"}       # connectors whose opening faces their cable              # the screw holes' directions, clockwise from 3 o'clock                        # nothing waits off the board

# parts that must sit at one pin (the datasheets' layout rules): input caps,
# inductors and output caps of each converter, set resistors, the ESP32's
# VDD_SPI and RF parts, the memories' and FPGA's supply caps. Placed before
# the other passives, as close to that pin as they fit, in this order.
ANCHOR = {
    "L101": ("U101", "A4"), "C102": ("U101", "A3"), "C101": ("U101", "A2"), "C103": ("U101", "B1"),
    "C105": ("U101", "B5"), "C106": ("U101", "C4"), "C107": ("U101", "C5"),
    "L102": ("U103", "9"), "C108": ("U103", "10"), "C109": ("U103", "6"),
    "R106": ("U103", "3"), "R107": ("U103", "4"), "R108": ("U103", "5"),
    "L103": ("U105", "7"), "C112": ("U105", "2"), "C113": ("U105", "8"), "R110": ("U105", "5"),
    "L104": ("U106", "7"), "C114": ("U106", "2"), "C115": ("U106", "8"),
    "C116": ("U107", "4"), "C117": ("U107", "1"), "C110": ("U104", "A2"), "C111": ("U104", "A1"),
    "D101": ("J102", "1"),
    "L201": ("U201", "1"), "C210": ("U201", "1"), "C211": ("AE201", "1"),
    "C206": ("U201", "29"), "C207": ("U201", "4"), "C208": ("Y201", "1"), "C209": ("Y201", "2"),
    "C302": ("U301", "E9"), "C303": ("U301", "F4"), "C304": ("U301", "F8"), "C305": ("U301", "C8"),
    "C306": ("U301", "D9"), "C301": ("U301", "F4"), "C319": ("U301", "K3"), "C316": ("U301", "J6"),
    "C317": ("U301", "F10"), "C318": ("U301", "J6"),
    "C402": ("U401", "D1"), "C403": ("U401", "E4"), "C401": ("U401", "E4"),
    "C405": ("U402", "8"), "C404": ("U402", "8"),
    "C606": ("U607", "10"), "C607": ("U607", "1"), "C608": ("U608", "7"), "C609": ("U608", "8"),
}
KEEPOUT_MARGIN = 1.5                  # the antenna's clearance around its body, to the edge

RAILS = {"GND", "VBAT", "3V3_AO", "3V3_SW", "1V0_SW", "1V8_SW", "1V2_SW", "I2C_SDA", "I2C_SCL"}


def bbox(f):
    c = f.GetCourtyard(pcbnew.F_CrtYd if not f.IsFlipped() else pcbnew.B_CrtYd)
    b = c.BBox() if c.OutlineCount() else f.GetBoundingBox(False)
    return (pcbnew.ToMM(b.GetX()) - CX, pcbnew.ToMM(b.GetY()) - CY,
            pcbnew.ToMM(b.GetRight()) - CX, pcbnew.ToMM(b.GetBottom()) - CY)


def inside(b):
    return all(math.hypot(x, y) <= R - EDGE for x in (b[0], b[2]) for y in (b[1], b[3]))


def overlaps(b, others, gap=None):
    g = GAP if gap is None else gap
    return any(not (b[2] + g <= o[0] or o[2] + g <= b[0] or b[3] + g <= o[1] or o[3] + g <= b[1])
               for o in others)


def put(f, x, y, rot, side):
    if (side == "B") != f.IsFlipped():          # flip to the asked side, either way
        f.Flip(f.GetPosition(), pcbnew.FLIP_DIRECTION_LEFT_RIGHT)
    f.SetOrientationDegrees(rot)
    f.SetPosition(pcbnew.VECTOR2I(MM(CX + x), MM(CY + y)))


def main():
    board = pcbnew.LoadBoard(PCB)
    fps = {f.GetReference(): f for f in board.GetFootprints()}
    placed = {"F": [], "B": []}
    side_of = {}
    n = 0
    # the case's two screw holes (measured 2026-12-05: 15 mm from the centre,
    # at about 4 o'clock by mic 2's port and 7 o'clock by the charging pins):
    # holes for the case's own M1.2 screws, kept clear on both sides
    for i, ang in enumerate(HOLES_DEG):
        x, y = 15.0 * math.cos(math.radians(ang)), 15.0 * math.sin(math.radians(ang))
        h = pcbnew.FootprintLoad(os.path.join(os.path.dirname(PCB), "watch1.pretty"), "MountingHole_1.3mm_M1.2")
        h.SetFPID(pcbnew.LIB_ID("watch1", "MountingHole_1.3mm_M1.2"))
        h.SetReference(f"H{i + 1}")
        h.SetValue("M1.2 screw")
        h.SetBoardOnly(True)
        h.SetPosition(pcbnew.VECTOR2I(MM(CX + x), MM(CY + y)))
        board.Add(h)
        b = bbox(h)
        placed["F"].append(b)
        placed["B"].append(b)
    # the through vias in the FPGA's inner balls and under the ESP32's centre
    # pad (planes.py) come out on the battery side: keep it clear there
    for ref, half, other in (("U301", 2.9, "B"), ("U201", 1.6, "B"), ("U101", 1.5, "B")):
        x, y = FLOORPLAN[ref][:2]
        placed[other].append((x - half, y - half, x + half, y + half))
    # the antenna first, then its keep-out: nothing else on either side from
    # its body to the edge (its matching parts sit outside, at the ESP32)
    ax, ay, arot, aside = FLOORPLAN["AE201"]
    put(fps["AE201"], ax, ay, arot, aside)
    ab = bbox(fps["AE201"])
    keepout = (ab[0] - KEEPOUT_MARGIN, -R - 1, ab[2] + KEEPOUT_MARGIN, ab[3] + KEEPOUT_MARGIN)
    placed["F"] += [ab, keepout]
    placed["B"].append(keepout)
    side_of["AE201"] = aside
    for ref, (x, y, rot, side) in FLOORPLAN.items():
        if ref == "AE201":
            continue
        f = fps[ref]
        put(f, x, y, rot, side)
        b = bbox(f)
        if not inside(b) or overlaps(b, placed[side]):
            # blocked: the nearest free spot on a spiral around the planned one
            found = None
            for ring in range(1, 30):
                r = ring * 0.4
                for k in range(max(8, int(2 * math.pi * r / 0.4))):
                    a = 2 * math.pi * k / max(8, int(2 * math.pi * r / 0.4))
                    for rr in ((rot,) if ref in KEEP_ROTATION else (rot, (rot + 90) % 180)):
                        put(f, x + r * math.cos(a), y + r * math.sin(a), rr, side)
                        b = bbox(f)
                        if inside(b) and not overlaps(b, placed[side]):
                            found = (round(x + r * math.cos(a), 2), round(y + r * math.sin(a), 2), rr)
                            break
                    if found:
                        break
                if found:
                    break
            if found:
                print(f"{ref}: moved from ({x}, {y}) to ({found[0]}, {found[1]}), rotation {found[2]}")
                FLOORPLAN[ref] = (found[0], found[1], found[2], side)
            else:
                print(f"{ref}: no room near ({x}, {y})")
        placed[side].append(b)
        if any(pd.GetAttribute() == pcbnew.PAD_ATTRIB_NPTH for pd in f.Pads()):
            placed["F" if side == "B" else "B"].append(b)    # a sound port goes through
        side_of[ref] = side

    # which IC each passive serves: a signal net first, else a rail on its sheet
    nets_of = {r: {p.GetNetname() for p in f.Pads() if p.GetNetname()} for r, f in fps.items()}
    ics = [r for r in FLOORPLAN if r.startswith(("U", "X", "Y"))]
    sheet = lambda r: re.sub(r"\D", "", r)[:1]           # noqa: E731 (refs are numbered by sheet)
    failed = []
    # the anchored parts: rings around their pin, nearest free spot first
    for ref, (host, num) in ANCHOR.items():
        f = fps[ref]
        pin = [pd for pd in fps[host].Pads() if pd.GetNumber() == num][0].GetPosition()
        px_, py_ = pcbnew.ToMM(pin.x) - CX, pcbnew.ToMM(pin.y) - CY
        side = FLOORPLAN[host][3]
        best = None
        for ring in range(1, 60):
            r = ring * 0.2
            steps = max(8, int(2 * math.pi * r / 0.2))
            for k in range(steps):
                a = 2 * math.pi * k / steps
                for rot in (0, 90):
                    put(f, px_ + r * math.cos(a), py_ + r * math.sin(a), rot, side)
                    b = bbox(f)
                    if inside(b) and not overlaps(b, placed[side], ROOMY_GAP if host in ROOMY else None):
                        best = (px_ + r * math.cos(a), py_ + r * math.sin(a), rot, b)
                        break
                if best:
                    break
            if best:
                break
        if not best:
            print(f"{ref}: no room by {host}.{num}")
            sys.exit(1)
        put(f, *best[:3], side)
        placed[side].append(best[3])
        n += 1
        print(f"{ref}: {math.hypot(best[0] - px_, best[1] - py_):.1f} mm from {host}.{num}")
    passives = sorted((r for r in fps if r not in FLOORPLAN and r not in STAGED_OFF
                       and r not in ANCHOR and not r.startswith("H")),
                      key=lambda r: (not r.startswith(("L", "C")), r))
    for ref in passives:
        f = fps[ref]
        mine = nets_of[ref]
        sig = mine - RAILS
        cands = [i for i in ics if sig & nets_of[i]] or \
                [i for i in ics if (mine & nets_of[i]) and sheet(i) == sheet(ref)] or \
                [i for i in ics if sheet(i) == sheet(ref)] or ["U301"]
        host = max(cands, key=lambda i: (len(sig & nets_of[i]), len(mine & nets_of[i])))
        hx, hy, _, side = FLOORPLAN[host]
        sides = [side]
        if ref.startswith("TP"):
            sides = ["B", "F"]                  # test pads: battery side first
        ok = False
        for side in sides:
          if ok:
              break
          for ring in range(1, 40):
              r = (3.5 if host in ROOMY else 2.5) + ring * 0.5
              steps = max(8, int(2 * math.pi * r / 0.8))
              for k in range(steps):
                  a = 2 * math.pi * k / steps
                  x, y = round(hx + r * math.cos(a), 2), round(hy + r * math.sin(a), 2)
                  for rot in (0, 90):
                      put(f, x, y, rot, side)
                      b = bbox(f)
                      if inside(b) and not overlaps(b, placed[side], ROOMY_GAP if host in ROOMY else None):
                          placed[side].append(b)
                          ok = True
                          break
                  if ok:
                      break
              if ok:
                  break
        if ok:
            n += 1
        else:
            failed.append(ref)
            put(f, 30.0 + 2 * len(failed), 30.0, 0, "F")
    for ref in [r for r in STAGED_OFF if r in fps]:
        put(fps[ref], -30.0 if ref == "U604" else -24.0, 0.0, 0, "B")
    # the antenna's keep-out: no copper pour and no vias on any layer from
    # the antenna to the board's edge, 1.5 mm around its body (Johanson's
    # layout keeps ground away from the chip; the feed track may cross)
    # (2026-12-06 audit: the old one allowed tracks, pads and parts, and 3V3_AO,
    # GND, a UART, MAG_DRDY, I2C_SCL, the compass and a test pad ended up in it)
    for name, layers, top in (("antenna keep-out", (pcbnew.In1_Cu, pcbnew.In2_Cu, pcbnew.In3_Cu,
                                                     pcbnew.In4_Cu, pcbnew.B_Cu), False),
                              ("antenna keep-out (top: feed only)", (pcbnew.F_Cu,), True)):
        zone = pcbnew.ZONE(board)
        zone.SetIsRuleArea(True)
        zone.SetDoNotAllowCopperPour(True)
        zone.SetDoNotAllowVias(True)
        zone.SetDoNotAllowTracks(not top)      # the top keeps the antenna's feed track
        zone.SetDoNotAllowPads(not top)
        zone.SetDoNotAllowFootprints(not top)
        ls = pcbnew.LSET()
        for layer in layers:
            ls.AddLayer(layer)
        zone.SetLayerSet(ls)
        zone.SetZoneName(name)
        ol = zone.Outline()
        ol.NewOutline()
        x0, _, x1, y1 = keepout
        for x, y in ((x0, -R - 1), (x1, -R - 1), (x1, y1), (x0, y1)):
            ol.Append(MM(CX + x), MM(CY + y))
        board.Add(zone)
    # the 6 layers' jobs
    # In1 and In4 are solid ground: "power" layers, which the router leaves
    # alone (it reaches them only with vias). Signals use F, In2, In3 and B;
    # In3's free copper becomes the 3V3_AO and 1V0_SW pours after routing
    # (2026-12-06 audit: routed signals had cut the old planes into pieces)
    for layer, name, kind in ((pcbnew.In1_Cu, "In1.GND", pcbnew.LT_POWER), (pcbnew.In2_Cu, "In2.Sig", pcbnew.LT_SIGNAL),
                              (pcbnew.In3_Cu, "In3.Sig", pcbnew.LT_SIGNAL), (pcbnew.In4_Cu, "In4.GND", pcbnew.LT_POWER)):
        board.SetLayerName(layer, name)
        board.SetLayerType(layer, kind)
    pcbnew.SaveBoard(PCB, board)
    area = {s: sum((b[2] - b[0]) * (b[3] - b[1]) for b in placed[s]) for s in placed}
    disc = math.pi * R * R
    print(f"placed {len(FLOORPLAN)} ICs and connectors, {n} passives; "
          f"display side {area['F']:.0f} mm² ({100 * area['F'] / disc:.0f} %), "
          f"battery side {area['B']:.0f} mm² ({100 * area['B'] / disc:.0f} %)")
    if failed:
        print("no room for:", " ".join(failed))
        sys.exit(1)


if __name__ == "__main__":
    main()
