#!/usr/bin/env python3
"""finish.py — after route.py on the main board: refill the planes the
routing cut through and widen any track the router left under the minimum
width (watch1 generator).

    python3 hw/watch1/gen/finish.py

Dangling track stubs are left for KiCad's own Tools > Cleanup Tracks &
Vias. Deleting them by script also cut stubs that end on a plane, which
are real connections.
"""
import os
import sys

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
PCB = os.path.normpath(os.path.join(HERE, "..", "watch1.kicad_pcb"))
MIN = pcbnew.FromMM(0.09)              # JLCPCB's minimum (the router necks down at pads)


def screw_holes(board):
    """the mounting holes as the current footprint (the case's M1.2 screws),
    for a board routed before it changed: same place, smaller hole"""
    lib = os.path.join(os.path.dirname(PCB), "watch1.pretty")
    for old in [f for f in board.GetFootprints() if f.GetReference().startswith("H")]:
        if old.GetFPID().GetLibItemName() == "MountingHole_1.3mm_M1.2":
            continue
        new = pcbnew.FootprintLoad(lib, "MountingHole_1.3mm_M1.2")
        new.SetFPID(pcbnew.LIB_ID("watch1", "MountingHole_1.3mm_M1.2"))
        new.SetReference(old.GetReference())
        new.SetValue("M1.2 screw")
        new.SetBoardOnly(True)
        new.SetPosition(old.GetPosition())
        board.Delete(old)
        board.Add(new)


def values_from_schematic(board):
    """part numbers changed in the schematic since placement (parts pass):
    copy them onto the footprints, no re-placement needed"""
    import sys
    sys.path.insert(0, HERE)
    import pcb
    comps, _ = pcb.netlist()
    n = 0
    for f in board.GetFootprints():
        c = comps.get(f.GetReference())
        if c and f.GetValue() != c["value"]:
            f.SetValue(c["value"])
            n += 1
    return n


def refs_off_silkscreen(board):
    """reference names to the assembly (Fab) layers: on a board this dense
    they would print over each other; the factory places from the position
    file, not from printed names"""
    n = 0
    for f in board.GetFootprints():
        r = f.Reference()
        if r.GetLayer() in (pcbnew.F_SilkS, pcbnew.B_SilkS):
            r.SetLayer(pcbnew.B_Fab if f.IsFlipped() else pcbnew.F_Fab)
            n += 1
    return n


def main():
    board = pcbnew.LoadBoard(PCB)
    screw_holes(board)
    print(f"{refs_off_silkscreen(board)} reference names moved off the silkscreen")
    print(f"{values_from_schematic(board)} part numbers updated from the schematic")
    widened = 0
    for t in board.GetTracks():
        # (not the antenna feed: its pieces sit tight against the match's pads)
        if t.GetClass() == "PCB_TRACK" and t.GetWidth() < MIN and not t.GetNetname().startswith("ESP_"):
            t.SetWidth(MIN)
            widened += 1
    sys.path.insert(0, HERE)
    import planes
    planes.in3_pours(board)
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    pcbnew.SaveBoard(PCB, board)
    print(f"planes refilled (In3: 3V3_AO and the 1V0_SW island), {widened} tracks widened to 0.09 mm")
    import subprocess
    subprocess.run([sys.executable, os.path.join(HERE, "stackup.py"), PCB], check=True)


def widen_only(path):
    """the same minimum width on another board (the back flex)"""
    board = pcbnew.LoadBoard(path)
    n = 0
    for t in board.GetTracks():
        if t.GetClass() == "PCB_TRACK" and t.GetWidth() < MIN:
            t.SetWidth(MIN)
            n += 1
    pcbnew.SaveBoard(path, board)
    print(f"{n} tracks widened to 0.09 mm in {os.path.basename(path)}")


if __name__ == "__main__":
    import sys
    if len(sys.argv) > 1:
        widen_only(sys.argv[1])
    else:
        main()
