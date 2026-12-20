#!/usr/bin/env python3
"""p127_order.py — the assembly files for the frozen main board P127.

    python3 hw/watch1/kut1/dfm/p127_order.py

Runs gen/fab.py's export on P127 (dfm/P127/watch1.kicad_pcb with the
prototype schematic) and writes dfm/P127/order/: watch1-bom.csv and
watch1-cpl.csv in JLCPCB's columns. The Gerbers for the order are
P127/KUT1_P127_JLCPCB.zip (Protel names, JLCPCB's preference).

Two fixes on the way (the schematic is left as it is; the design is frozen):
- part numbers for the wireless receiver's (8xx) generic parts, which the
  schematic leaves empty, in the same families as the rest of the board;
- C801 / C802 (CS_TUNE, CD_TUNE) are left out of machine assembly: their
  values come from the measured receive coil (routed8/REVIEW.md, "Before a
  physical prototype"), so they are hand-soldered after measuring.
"""
import csv
import os
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
KUT1 = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(KUT1, "..", "gen"))
import fab  # noqa: E402

MPN = {   # Comment -> (Manufacturer, MPN)
    "10n 25V": ("Murata", "GRM155R71E103KA01D"),
    "470n 25V": ("Murata", "GRM188R61E474KA12D"),
    "22n 25V": ("Murata", "GRM155R71E223KA61D"),
    "10u 16V": ("Murata", "GRM188R61C106MA73D"),
    "100n 16V": ("Murata", "GRM155R71C104KA88D"),
    "845": ("Yageo", "RC0201FR-07845RL"),
    "196": ("Yageo", "RC0201FR-07196RL"),
    "20k": ("Yageo", "RC0201FR-0720KL"),
    "BQ51003YFPR": ("Texas Instruments", "BQ51003YFPR"),
    "TMAG5273A1QDBVR": ("Texas Instruments", "TMAG5273A1QDBVR"),  # crown sensor, fitted 2026-12-19
}
HAND = {"C801", "C802"}


def main():
    work = tempfile.mkdtemp(prefix="p127o")
    shutil.copytree(os.path.join(KUT1, "prototype"), work, dirs_exist_ok=True)
    for f in ("watch1.kicad_pcb", "watch1.kicad_pro"):
        shutil.copy(os.path.join(HERE, "P127", f), work)
    fab.export(os.path.join(work, "watch1"))
    src = os.path.join(work, "fab")
    out = os.path.join(HERE, "P127", "order")
    os.makedirs(out, exist_ok=True)

    rows = list(csv.DictReader(open(os.path.join(src, "watch1-bom.csv"))))
    keep = []
    for r in rows:
        refs = [x for x in r["Designator"].split(",") if x not in HAND]
        if not refs:
            continue
        r["Designator"] = ",".join(refs)
        r["Quantity"] = str(len(refs))
        if not r["Manufacturer Part Number"].strip():
            if r["Comment"] not in MPN:
                raise SystemExit(f"no part number for {r['Comment']} {r['Designator']}")
            r["Manufacturer"], r["Manufacturer Part Number"] = MPN[r["Comment"]]
        keep.append(r)
    with open(os.path.join(out, "watch1-bom.csv"), "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
        w.writeheader()
        w.writerows(keep)

    cpl = [r for r in csv.DictReader(open(os.path.join(src, "watch1-cpl.csv")))
           if r["Designator"] not in HAND]
    with open(os.path.join(out, "watch1-cpl.csv"), "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=["Designator", "Mid X", "Mid Y", "Layer", "Rotation"])
        w.writeheader()
        w.writerows(cpl)

    bom_refs = {x for r in keep for x in r["Designator"].split(",")}
    assert bom_refs == {r["Designator"] for r in cpl}, "BOM and CPL differ"
    print(f"P127: {len(keep)} BOM lines, {len(cpl)} placements, "
          f"{sum(1 for r in keep if r['Manufacturer Part Number'])} with part numbers -> {out}")
    print("hand-soldered after the coil is measured:", ", ".join(sorted(HAND)))


if __name__ == "__main__":
    main()
