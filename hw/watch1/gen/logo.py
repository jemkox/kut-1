#!/usr/bin/env python3
"""logo.py — the board's name on its silkscreen (watch1 generator; run last,
after finish.py): KUT-1, "kut" in Old Turkic runes and Bozkurt's head
(footprints.py, KUT1_Logo), on the first free spot of either side.

    python3 hw/watch1/gen/logo.py

Kut is the holy blessing Tengri grants in old Turkic belief; Bozkurt, the
grey wolf, is the mythical ancestor of the Asena and Ergenekon legends.
Silkscreen only: it touches no copper, so the routing stays as it is.
"""
import math
import os
import sys

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from place import CX, CY, R, bbox, inside, overlaps, MM  # noqa: E402

PCB = os.path.normpath(os.path.join(HERE, "..", "watch1.kicad_pcb"))


def main():
    board = pcbnew.LoadBoard(PCB)
    for f in [f for f in board.GetFootprints() if f.GetReference() == "LOGO1"]:
        board.Delete(f)
    taken = {"F": [], "B": []}
    for f in board.GetFootprints():
        b = bbox(f)
        taken["B" if f.IsFlipped() else "F"].append(b)
    logo = pcbnew.FootprintLoad(os.path.join(os.path.dirname(PCB), "watch1.pretty"), "KUT1_Logo")
    logo.SetFPID(pcbnew.LIB_ID("watch1", "KUT1_Logo"))
    logo.SetReference("LOGO1")
    logo.SetBoardOnly(True)
    board.Add(logo)
    for side in ("F", "B"):
        for ring in range(0, 40):
            r = ring * 0.5
            steps = max(1, int(2 * math.pi * r / 0.5))
            for k in range(steps):
                a = 2 * math.pi * k / steps
                if side == "B" and not logo.IsFlipped():
                    logo.Flip(logo.GetPosition(), pcbnew.FLIP_DIRECTION_LEFT_RIGHT)
                logo.SetPosition(pcbnew.VECTOR2I(MM(CX + r * math.cos(a)), MM(CY + r * math.sin(a))))
                b = bbox(logo)
                if inside(b) and not overlaps(b, taken[side]):
                    pcbnew.SaveBoard(PCB, board)
                    print(f"logo on the {'display' if side == 'F' else 'battery'} side at "
                          f"({r * math.cos(a):.1f}, {r * math.sin(a):.1f}) mm from the centre")
                    return
    raise SystemExit("no free 9.2 x 3.6 mm spot on either side")


if __name__ == "__main__":
    main()
