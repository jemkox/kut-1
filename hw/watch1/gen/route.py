#!/usr/bin/env python3
"""route.py — autoroute a board with Freerouting (watch1 generator).

    python3 hw/watch1/gen/route.py hw/watch1/backflex/backflex.kicad_pcb [passes]

Exports the board as Specctra DSN, runs Freerouting headless, imports the
session back and saves the board. Freerouting 2.6.0's Linux build, with
its own runtime, lives in ~/tools/freerouting (from its GitHub release;
the jar alone needs Java 25).
"""
import os
import subprocess
import sys
import tempfile

import pcbnew

FREEROUTING = os.path.expanduser(
    "~/tools/freerouting/linux-x64/freerouting-2.6.0-linux-x64/bin/freerouting")


def main(path, passes=40):
    board = pcbnew.LoadBoard(path)
    with tempfile.TemporaryDirectory() as tmp:
        dsn, ses = os.path.join(tmp, "board.dsn"), os.path.join(tmp, "board.ses")
        if not pcbnew.ExportSpecctraDSN(board, dsn):
            raise SystemExit("DSN export failed")
        # the router's log streams through, so a long run can be watched
        # -mt 0: no post-routing optimizer (it only straightens tracks, and
        # on the main board each of its passes took ~20 minutes)
        run = subprocess.Popen([FREEROUTING, "-de", dsn, "-do", ses, "-mp", str(passes), "-mt", "0",
                                "--gui.enabled=false"], stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT, text=True)
        for line in run.stdout:
            if any(k in line for k in ("pass #", "incomplete connections", "finished", "Saving")):
                print(line.split("INFO", 1)[-1].strip()[:180], flush=True)
        run.wait()
        if not os.path.exists(ses):
            raise SystemExit("Freerouting wrote no session")
        if not pcbnew.ImportSpecctraSES(board, ses):
            raise SystemExit("SES import failed")
    pcbnew.SaveBoard(path, board)
    print(f"{len(board.GetTracks())} tracks and vias in {os.path.basename(path)}")


if __name__ == "__main__":
    main(sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 40)
