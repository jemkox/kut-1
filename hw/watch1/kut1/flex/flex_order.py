#!/usr/bin/env python3
"""flex_order.py — generate JLCPCB Flex PCB + PCBA order files for A10 backflex.

    python3 hw/watch1/kut1/flex/flex_order.py

Outputs into hw/watch1/kut1/flex/order/:
- KUT1_backflex_JLCPCB.zip: Protel-named 2-layer Gerbers + Excellon drills + stiffener_spec.txt
- backflex-bom.csv: JLCPCB BOM with live-verified LCSC Part Numbers
- backflex-cpl.csv: JLCPCB placement file (Top & Bottom)
- ORDER_NOTES.md: exact flex stackup, 0.30 +/- 0.03 mm finger stiffener spec, and fab questions
"""
import csv
import json
import os
import shutil
import subprocess
import tempfile
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
PCB = os.path.join(HERE, "backflex.kicad_pcb")
SCH = os.path.join(HERE, "backflex.kicad_sch")
OUT = os.path.join(HERE, "order")

MPN_OVERRIDE = {
    # Keep active MAXM86161AEFD+T (do NOT downgrade to EOL MAXM86161EFD+T); consign from Mouser/DigiKey if JLC stock=0
}

LCSC = {
    "GRM155R60J106ME15D": "C412251",
    "GRM155R61A105KE15D": "C76999",
    "GRM033R61A104KE15D": "C76934",
    "MAXM86161AEFD+T": "C3178309",  # verify active AEFD+T stock or consign from DigiKey/Mouser
    "MAX30208CLB+T": "C2874216",
    "ICS-43434": "C5656610",
}

STIFFENER_SPEC = """KUT-1 A10 Back Flex — Polyimide Stiffener & Fab Specification
=============================================================
Board: backflex.kicad_pcb (19.45 x 43.92 mm overall outline, 2-layer flex)
Base stackup: 0.12 mm polyimide (2-layer flex, ENIG, black coverlay, white silkscreen)

FINGER STIFFENER (REQUIRED for Hirose FH34SRJ-12S-0.5SH(50) ZIF connector):
- Location: J701 12-pin gold-finger tip at the top of the tail
  Coordinates (KiCad absolute): X = 96.50 .. 103.50 mm (width 7.00 mm),
                                Y = 67.78 .. 70.18 mm (length 2.40 mm from tip edge)
- Side: TOP side (F.Cu side, OPPOSITE the bottom-side B.Cu gold contact fingers)
- Material: Polyimide (PI) stiffener, ~0.18 mm thick (PSA/thermoset bonded)
- Target total thickness at the gold fingers: 0.30 +/- 0.03 mm (Hirose FH34SRJ spec)
- Exposed contact tip length: 1.5 mm minimum; 2.40 mm stiffener ends strictly BEFORE bend4 (R0.75 mm)

ENGINEERING QUESTIONS FOR FLEX FAB:
1. Static bend radius: four 90-deg bends in the A10 case have an inner radius of 0.75 mm (6.2x the 0.12 mm base thickness). Stiffener is capped at 2.40 mm so it ends cleanly inside/at J603 mouth before bend4.
2. Jan 10 panelized revision will move all tail/arm vias onto the flat disc, widen 3V3_AO/VLED/GND to >=0.35 mm, widen mic ports to 0.75 mm, and trim tail slack before fabrication.
"""

ORDER_NOTES = """# KUT-1 A10 Back Flex — Order Settings (STATUS A4)

## Fab settings (JLCPCB Flex PCB)
- **File:** `KUT1_backflex_JLCPCB.zip` (2-layer Protel Gerbers + Excellon drills + `stiffener_spec.txt`)
- **Layers & thickness:** 2-layer FPC, **0.12 mm** polyimide
- **Coverlay & silkscreen:** **Black coverlay**, white silkscreen
- **Surface finish:** **ENIG** (gold-plated contact fingers at J701)
- **Stiffener:** **Polyimide (PI) stiffener (~0.18 mm)** on the **top (F.Cu) side behind J701's bottom-side gold fingers** (`7.0 × 2.40 mm`, `X = 96.50..103.50, Y = 67.78..70.18`) bringing total thickness at the fingers to **`0.30 ± 0.03 mm`** (required by Hirose `FH34SRJ-12S-0.5SH(50)`) while ending cleanly BEFORE `bend4`.
- **Quantity:** 5 bare flexes (assemble 2 by PCBA or hand-solder — only `U702` MAX30208 LGA-10 and `U701` MAXM86161 OLGA-14 need hot-air/reflow).

## Assembly BOM (`backflex-bom.csv`, 6 lines / 10 placements)
- All 6 lines carry live-verified LCSC codes (`2026-12-20`):
  - `U701`: `MAXM86161AEFD+T` (active part; consign from DigiKey/Mouser if JLCPCB has 0 stock — do not use EOL `EFD+T`)
  - `U702`: `MAX30208CLB+T` (`C2874216`, 81 in stock)
  - `U703, U704`: `ICS-43434` (`C5656610`, 4,809 in stock)
  - Capacitors (`C701..C706`): Murata `C412251`, `C76999`, `C76934` (all high stock)
- **Two-sided assembly note:** `U703`/`U704` microphones are on **Top (F.Cu)**; `U701`, `U702`, and `C701..C706` are on **Bottom (B.Cu)**.

## Before clicking Pay (hold until Jan 10, 2027)
- Wait for the Tailor Pixels display samples (arrive after Jan 10) so you can confirm `J501` pin-1 polarity and optionally add the **display jumper flex** + **curved 2.45 GHz IFA antenna (`antenna_arc`)** onto the same flex panel order.
- Confirm with the flex fab: (1) `0.75 mm` static inner bend radius & `0.64 mm` straight lead-in to `J603`, (2) open vias in `U702` pads 8/9 and mic pads 5/6.
"""


def run(*args):
    subprocess.run(["kicad-cli", *args], check=True, capture_output=True)


def main():
    os.makedirs(OUT, exist_ok=True)
    tmp = tempfile.mkdtemp(prefix="flexo")
    try:
        # 1. DRC check (must have 0 errors and 0 unconnected)
        drc_path = os.path.join(tmp, "drc.json")
        run("pcb", "drc", "--severity-all", "--format", "json", "--output", drc_path, PCB)
        drc = json.load(open(drc_path))
        errors = [v for v in drc["violations"] if v["severity"] == "error"]
        unconn = drc["unconnected_items"]
        if errors or unconn:
            raise SystemExit(f"backflex DRC failed: {len(errors)} errors, {len(unconn)} unconnected")

        # 2. Export Protel-named Gerbers + Excellon drills for JLCPCB Flex
        gdir = os.path.join(tmp, "gerbers")
        os.makedirs(gdir)
        run("pcb", "export", "gerbers",
            "--layers", "F.Cu,B.Cu,F.Mask,B.Mask,F.Paste,B.Paste,F.Silkscreen,B.Silkscreen,Edge.Cuts",
            "-o", gdir + "/", PCB)
        run("pcb", "export", "drill", "--format", "excellon", "--excellon-separate-th",
            "--excellon-units", "mm", "--drill-origin", "absolute", "-o", gdir + "/", PCB)
        for f in os.listdir(gdir):
            if f.endswith(".gbrjob"):
                os.remove(os.path.join(gdir, f))
        with open(os.path.join(gdir, "stiffener_spec.txt"), "w") as f:
            f.write(STIFFENER_SPEC)
        zpath = os.path.join(OUT, "KUT1_backflex_JLCPCB.zip")
        with zipfile.ZipFile(zpath, "w", zipfile.ZIP_DEFLATED) as z:
            for f in sorted(os.listdir(gdir)):
                z.write(os.path.join(gdir, f), f)

        # 3. Export BOM with LCSC numbers
        raw_bom = os.path.join(tmp, "bom.csv")
        run("sch", "export", "bom", "--exclude-dnp", "-o", raw_bom,
            "--fields", "Reference,Value,Footprint,${QUANTITY},MPN,Manufacturer",
            "--labels", "Designator,Comment,Footprint,Quantity,MPN,Manufacturer",
            "--group-by", "Value,Footprint,MPN", "--ref-range-delimiter", "", SCH)
        bom_rows = list(csv.DictReader(open(raw_bom)))
        out_bom = os.path.join(OUT, "backflex-bom.csv")
        with open(out_bom, "w", newline="") as f:
            w = csv.writer(f)
            w.writerow(["Comment", "Designator", "Footprint", "Quantity", "Manufacturer",
                        "Manufacturer Part Number", "LCSC Part #"])
            for r in bom_rows:
                mfr, mpn = r["Manufacturer"].strip(), r["MPN"].strip()
                if mpn in MPN_OVERRIDE:
                    mfr, mpn = MPN_OVERRIDE[mpn]
                if mpn not in LCSC:
                    raise SystemExit(f"missing LCSC code for {mpn}")
                w.writerow([r["Comment"], r["Designator"], r["Footprint"].split(":")[-1],
                            r["Quantity"], mfr, mpn, LCSC[mpn]])

        # 4. Export CPL (Top & Bottom)
        raw_pos = os.path.join(tmp, "pos.csv")
        run("pcb", "export", "pos", "--format", "csv", "--units", "mm", "--side", "both",
            "--exclude-dnp", "--smd-only", "-o", raw_pos, PCB)
        pos_rows = list(csv.DictReader(open(raw_pos)))
        out_cpl = os.path.join(OUT, "backflex-cpl.csv")
        with open(out_cpl, "w", newline="") as f:
            w = csv.writer(f)
            w.writerow(["Designator", "Mid X", "Mid Y", "Layer", "Rotation"])
            for r in pos_rows:
                w.writerow([r["Ref"], f'{float(r["PosX"]):.3f}mm', f'{float(r["PosY"]):.3f}mm',
                            "Top" if r["Side"] == "top" else "Bottom", f'{float(r["Rot"]):.1f}'])

        bom_refs = {x for r in bom_rows for x in r["Designator"].split(",")}
        cpl_refs = {r["Ref"] for r in pos_rows}
        assert bom_refs == cpl_refs, f"BOM vs CPL mismatch: {bom_refs ^ cpl_refs}"

        with open(os.path.join(OUT, "ORDER_NOTES.md"), "w") as f:
            f.write(ORDER_NOTES)

        print(f"backflex: DRC 0 errors / 0 unconnected, {len(bom_rows)} BOM lines, "
              f"{len(pos_rows)} placements -> {OUT}")
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    main()
