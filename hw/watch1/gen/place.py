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
CX, CY, R = 100.0, 100.0, 19.5
EDGE = 0.4                           # copper to edge, plus margin
GAP = 0.15                           # between courtyards
# the charger's corner: its 0.5 mm package and its resistors left the router
# no room, so passives there start further out and keep a wider gap
ROOMY = {"U101", "U102", "U103", "U501"}
ROOMY_GAP = 0.35
MM = pcbnew.FromMM

# ref: (x, y, rotation, side); "B" is the battery side
FLOORPLAN = {
    # display side
    "U301": (-5.0, -1.0, 0, "F"),      # FPGA
    "U401": (-3.0, -11.0, 90, "F"),    # PSRAM, next to the FPGA's top banks (6/7)
    "U201": (7.5, -3.0, 0, "F"),       # ESP32
    # the antenna's feed: a spring contact over the case's FPC antenna pad
    # (the donor's own antenna; its place from the user's photo, 2026-12-07)
    "AE201": (10.35, 14.4, 0, "B"),  # 0.5 mm in from the pad's centre (10.65, 14.82), clear of the edge
    "U402": (6.5, 5.6, 90, "F"),        # NAND
    "J501": (0.0, 15.2, 0, "F"),      # display 31-pin connector, 6 o'clock (south of panel's 10.6-12.9 mm receptacle)
    "U501": (-12.0, 7.5, 90, "F"),     # display bus switch
    "U502": (-11.5, 0.0, 0, "F"),
    "X301": (-1.0, 6.5, 0, "F"),       # 25 MHz
    "Y201": (13.5, 1.0, 90, "F"),      # 32 kHz
    # the regulators and most chips moved up here (2026-12-07): the cell
    # (CELL) takes the middle of the battery side
    "U105": (-9.5, -6.5, 0, "F"),      # 1V0, beside the FPGA
    "U106": (-12.5, -4.0, 180, "F"),   # 1V8, turned so SW (B2) and VOUT (A2) face L103
    "U107": (-9.5, -2.3, 0, "F"),      # 1V2
    "U104": (1.5, 2.5, 0, "F"),        # load switch
    "U103": (9.5, 10.5, 0, "F"),       # 3V3_AO buck-boost
    "U101": (-5.5, 9.0, 0, "F"),       # charger (BQ25180, two columns of balls: no vias)
    "U102": (-9.5, 11.0, 0, "F"),      # fuel gauge
    "U601": (-12.5, 3.5, 0, "B"),      # expander, beside the cell
    "U602": (10.5, 3.5, 90, "F"),      # IMU (shifted 2 mm north to clear H1 at (13.3, 6.5))
    "U606": (7.0, -13.0, 0, "F"),      # compass (fitted, rev 1.31): the chip antenna's old place, far from the LRA
    "U607": (-14.0, 7.5, 0, "B"),      # haptic driver, beside the cell
    # battery side: around the cell, the speaker's side (9 o'clock), the
    # band by the charging pins (6 o'clock) and the strip by the button
    "J603": (0.0, 12.1, 0, "B"),       # back flex FH34SRJ (1.0 mm tall, dual contact): entry north (y=10.9), pin 1 at +2.75 matching J701 12/12
    "J102": (-9.0, 11.5, 0, "B"),      # charging pins' wires
    "J101": (10.0, 12.5, 0, "B"),      # battery: the cell's wires
    "J103": (13.5, 2.5, 90, "B"),      # side button: the switch's wires (clear north of H1 at (13.3, 6.5))
    "J601": (14.5, -8.5, 90, "B"),     # LRA's wires: it is glued to the floor below the button
    "U603": (-14.0, -12.0, 0, "B"),    # hall (not fitted)
    "U608": (-11.0, -8.5, 0, "B"),     # speaker amplifier, by the speaker (9 o'clock)
    "J602": (-15.5, -2.0, 90, "B"),    # speaker
}
STAGED_OFF = ()
HOLES = ((13.3, 6.5), (-10.2, 15.0))   # the case's screws (2026-12-08 1:1 paper + donor PCB caliper 28.3 mm outer-to-outer = 25.0 mm c-to-c)
KEEP_ROTATION = {"J501", "J603"}       # connectors whose opening faces their cable
# the cell under the board's battery side, where the user's 23.4 x 17.5 mm
# card lay flat in the real case (2026-12-07 photo, fitted to the model's
# screws, microphones and pins within 1.1 mm): centre (2.1, -3.35), turned
# 10 deg, clear of the coin motor pocket. Kept 18 x 24 mm, 0.25-0.3 mm more
# each way, for the PL471822GH and its tab; moved 0.8 mm toward 12 o'clock
# (where the card had 1-2 mm to spare) to keep it off the FPC antenna;
# test pads, flat, may sit under it
CELL = (2.39, -4.29, 10.0, 18.0, 24.0)
CELL_MARGIN = 0.5
# the button's plastic housing rises to 0.5 mm under the board: nothing there
HOUSING = (15.6, -2.45, 20.0, 5.05)

# parts that must sit at one pin (the datasheets' layout rules): input caps,
# inductors and output caps of each converter, set resistors, the ESP32's
# VDD_SPI and RF parts, the memories' and FPGA's supply caps. Placed before
# the other passives, as close to that pin as they fit, in this order.
ANCHOR = {
    "R106": ("U101", "D1"),
    "C101": ("U101", "A2"), "C102": ("U101", "C2"), "C103": ("U101", "C2"), "C104": ("U101", "B2"),
    "L101": ("U103", "9"), "C105": ("U103", "10"), "C106": ("U103", "6"),
    "C116": ("U103", "10"), "C117": ("U101", "C2"), "C118": ("J101", "1"),
    "R101": ("U103", "3"), "R102": ("U103", "4"), "R103": ("U103", "5"),
    "L102": ("U105", "7"), "C109": ("U105", "2"), "C110": ("U105", "8"), "R105": ("U105", "5"),
    "L103": ("U106", "B2"), "C111": ("U106", "B1"), "C112": ("U106", "A2"),
    "C113": ("U107", "4"), "C114": ("U107", "1"), "C107": ("U104", "A2"), "C108": ("U104", "A1"),
    "D101": ("J102", "1"),
    "L201": ("U201", "1"), "C210": ("U201", "1"), "C211": ("AE201", "1"),
    "C206": ("U201", "29"), "C207": ("U201", "4"), "C208": ("Y201", "1"), "C209": ("Y201", "2"),
    "C302": ("U301", "E9"), "C303": ("U301", "F4"), "C304": ("U301", "F8"), "C305": ("U301", "C8"),
    "C306": ("U301", "D9"), "C301": ("U301", "F4"), "C319": ("U301", "K3"), "C316": ("U301", "J6"),
    "C317": ("U301", "F10"), "C318": ("U301", "J6"),
    "C402": ("U401", "D1"), "C403": ("U401", "E4"), "C401": ("U401", "E4"),
    "C405": ("U402", "8"), "C404": ("U402", "8"),
    "C605": ("U606", "A5"), "C606": ("U607", "10"), "C607": ("U607", "1"), "C608": ("U608", "7"), "C609": ("U608", "8"),
}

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


def in_cell(b):
    """does box b overlap the cell (with its margin)? separating axes"""
    cx, cy, a, w, l = CELL
    ca, sa = math.cos(math.radians(a)), math.sin(math.radians(a))
    hw, hl = w / 2 + CELL_MARGIN, l / 2 + CELL_MARGIN
    corners = [(cx + u * hw * ca - v * hl * sa, cy + u * hw * sa + v * hl * ca)
               for u, v in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    xs, ys = [c[0] for c in corners], [c[1] for c in corners]
    if b[2] <= min(xs) or b[0] >= max(xs) or b[3] <= min(ys) or b[1] >= max(ys):
        return False
    for ax, ay in ((ca, sa), (-sa, ca)):
        pc = [(x - cx) * ax + (y - cy) * ay for x in (b[0], b[2]) for y in (b[1], b[3])]
        half = hw if (ax, ay) == (ca, sa) else hl
        if max(pc) <= -half or min(pc) >= half:
            return False
    return True


def blocked(ref, b, side, others, gap=None):
    return not inside(b) or overlaps(b, others, gap) or (side == "B" and not ref.startswith("TP") and in_cell(b))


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
    # the case's two screw holes, at its screw bosses (4 o'clock by mic 2's
    # port, 7 o'clock by the charging pins): holes for the case's own M1.2
    # screws, kept clear on both sides
    placed["B"].append(HOUSING)
    for i, (x, y) in enumerate(HOLES):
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
    for ref, half, other in (("U301", 2.9, "B"), ("U201", 1.6, "B")):
        x, y = FLOORPLAN[ref][:2]
        placed[other].append((x - half, y - half, x + half, y + half))
    # the antenna's feed pad first: it must sit over the antenna's pad
    ax, ay, arot, aside = FLOORPLAN["AE201"]
    put(fps["AE201"], ax, ay, arot, aside)
    placed[aside].append(bbox(fps["AE201"]))
    side_of["AE201"] = aside
    for ref, (x, y, rot, side) in FLOORPLAN.items():
        if ref == "AE201":
            continue
        f = fps[ref]
        put(f, x, y, rot, side)
        b = bbox(f)
        if blocked(ref, b, side, placed[side]):
            # blocked: the nearest free spot on a spiral around the planned one
            found = None
            for ring in range(1, 30):
                r = ring * 0.4
                for k in range(max(8, int(2 * math.pi * r / 0.4))):
                    a = 2 * math.pi * k / max(8, int(2 * math.pi * r / 0.4))
                    for rr in ((rot,) if ref in KEEP_ROTATION else (rot, (rot + 90) % 180)):
                        put(f, x + r * math.cos(a), y + r * math.sin(a), rr, side)
                        b = bbox(f)
                        if not blocked(ref, b, side, placed[side]):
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
                    if not blocked(ref, b, side, placed[side], ROOMY_GAP if host in ROOMY else None):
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
                      if not blocked(ref, b, side, placed[side], ROOMY_GAP if host in ROOMY else None):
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
