#!/usr/bin/env python3
"""fab.py — the order files for both boards (watch1 generator; run last,
after art.py), in hw/watch1/fab/ and hw/watch1/backflex/fab/:

- <board>-gerbers.zip: every copper, mask, paste, silkscreen and outline
  layer, and the drill files (plated and unplated apart), for the board
  order;
- <board>-bom.csv: JLCPCB's BOM columns (Comment, Designator, Footprint)
  plus the maker and part number; one line per part number, fitted parts
  only (DNP parts, test pads, wire pads and the flex's tail are left out);
- <board>-cpl.csv: JLCPCB's placement columns (Designator, Mid X, Mid Y,
  Layer, Rotation), for the same parts.

    python3 hw/watch1/gen/fab.py

KiCad's rotations are written as they are: check each part's orientation
in JLCPCB's placement preview before paying (README, "Ordering").
"""
import csv
import os
import shutil
import subprocess
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
BOARDS = [os.path.normpath(os.path.join(HERE, "..", "watch1")),
          os.path.normpath(os.path.join(HERE, "..", "backflex", "backflex"))]


def run(*args):
    subprocess.run(["kicad-cli", *args], check=True, capture_output=True)


def export(base):
    name = os.path.basename(base)
    out = os.path.join(os.path.dirname(base), "fab")
    shutil.rmtree(out, ignore_errors=True)
    tmp = os.path.join(out, "gerbers")
    os.makedirs(tmp)
    pcb, sch = base + ".kicad_pcb", base + ".kicad_sch"
    run("pcb", "export", "gerbers", "--no-protel-ext", "-o", tmp + "/", pcb)
    run("pcb", "export", "drill", "--excellon-separate-th", "-o", tmp + "/", pcb)
    # everything the fab needs: copper (outer and inner), mask, paste,
    # silkscreen, outline, drills, the job file; not the assembly drawings
    skip = ("Fab", "Courtyard", "Adhesive", "Margin", "User", "map")
    with zipfile.ZipFile(os.path.join(out, f"{name}-gerbers.zip"), "w", zipfile.ZIP_DEFLATED) as z:
        for f in sorted(os.listdir(tmp)):
            if not any(k in f for k in skip):
                z.write(os.path.join(tmp, f), f)
    shutil.rmtree(tmp)

    raw = os.path.join(out, "bom-raw.csv")
    run("sch", "export", "bom", "--exclude-dnp", "-o", raw,
        "--fields", "Reference,Value,Footprint,${QUANTITY},MPN,Manufacturer",
        "--labels", "Designator,Comment,Footprint,Quantity,MPN,Manufacturer",
        "--group-by", "Value,Footprint,MPN", "--ref-range-delimiter", "", sch)
    rows = list(csv.DictReader(open(raw)))
    os.remove(raw)
    with open(os.path.join(out, f"{name}-bom.csv"), "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["Comment", "Designator", "Footprint", "Quantity", "Manufacturer", "Manufacturer Part Number"])
        for r in rows:
            w.writerow([r["Comment"], r["Designator"], r["Footprint"].split(":")[-1], r["Quantity"],
                        r["Manufacturer"], r["MPN"]])

    raw = os.path.join(out, "pos-raw.csv")
    run("pcb", "export", "pos", "--format", "csv", "--units", "mm", "--side", "both", "--exclude-dnp",
        "--smd-only", "-o", raw, pcb)
    pos = list(csv.DictReader(open(raw)))
    os.remove(raw)
    with open(os.path.join(out, f"{name}-cpl.csv"), "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["Designator", "Mid X", "Mid Y", "Layer", "Rotation"])
        for r in pos:
            w.writerow([r["Ref"], f'{float(r["PosX"]):.3f}mm', f'{float(r["PosY"]):.3f}mm',
                        "Top" if r["Side"] == "top" else "Bottom", f'{float(r["Rot"]):.1f}'])
    bom_refs = {x for r in rows for x in r["Designator"].split(",")}
    cpl_refs = {r["Ref"] for r in pos}
    if bom_refs != cpl_refs:
        raise SystemExit(f"{name}: BOM and CPL differ: only in BOM {sorted(bom_refs - cpl_refs)}, "
                         f"only in CPL {sorted(cpl_refs - bom_refs)}")
    print(f"{name}: {len(rows)} BOM lines, {len(pos)} placements -> {out}")


if __name__ == "__main__":
    for b in BOARDS:
        export(b)
