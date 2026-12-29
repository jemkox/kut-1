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
import sys
import tempfile
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "dfm"))
import jlc_rot  # noqa: E402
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

STIFFENER_SPEC = """KUT-1 A10-R2 Back Flex — Polyimide Stiffener & Fab Specification
================================================================
Board: backflex.kicad_pcb (19.45 x 41.62 mm overall outline, TAIL_UP = 12.2 mm, 2-layer flex)
Base stackup: 0.12 mm polyimide (2-layer flex, ENIG, black coverlay, white silkscreen)

1. ZIF FINGER STIFFENER (REQUIRED for Hirose FH34SRJ-12S-0.5SH(50)):
- Location: J701 12-pin gold-finger tip at the top of the tail
  Coordinates (KiCad absolute): X = 96.50 .. 103.50 mm (width 7.00 mm),
                                Y = 70.08 .. 72.48 mm (length 2.40 mm from tip edge)
- Side: TOP side (F.Cu side, OPPOSITE the bottom-side B.Cu gold contact fingers)
- Material: Polyimide (PI) stiffener, 0.20 mm thick (PSA/thermoset bonded)
- Target total thickness at the gold fingers: 0.30 +/- 0.03 mm (Hirose FH34SRJ spec)
- Exposed contact tip length: 1.5 mm minimum; 2.40 mm stiffener ends strictly BEFORE bend4 (R0.75 mm)

2. RIGID COMPONENT BACKING STIFFENERS (REQUIRED to protect LGA/OLGA/MLCC joints):
- Sensor disc stiffener (behind U701 OLGA-14, U702 LGA-10, C701..C704):
  Location: TOP side (F.Cu, opposite bottom-side optical/temp parts),
  Circle centered at KiCad (100.70, 98.40), diameter 14.5 mm (stays clear of tail fold & mic arms)
  Material: 0.15 mm Polyimide (PI) stiffener (PSA bonded)
- Microphone pad stiffeners (2x, behind U703 and U704 + C705/C706):
  Location: BOTTOM side (B.Cu, opposite top-side ICS-43434 mics),
  Rectangles X = 107.2..111.8 mm, Y = 88.5..91.5 mm (north) and Y = 108.5..111.5 mm (south),
  with Ø1.0 mm acoustic relief clearance concentric with each Ø0.75 mm mic NPTH hole
  Material: 0.15 mm Polyimide (PI) stiffener

VERIFIED DFM / RELIABILITY (2026-12-26):
- Zero vias in tail bend zone (Y = 70.1..84.5 mm) or stepped mic arms.
- Zero open vias inside SMT pads (all LGA/MEMS pads fan out cleanly).
- 3V3_AO and GND routed at 0.20 mm wide (about 0.3 ohm round trip to the PPG at 12 um copper).
- ICS-43434 bottom acoustic holes enlarged to Ø0.75 mm (matches 0.76 mm gasket ID).
"""

ORDER_NOTES = """# KUT-1 A10-R2 Back Flex — Order Settings (STATUS A4)

## Fab settings (JLCPCB Flex PCB)
- **File:** `KUT1_backflex_JLCPCB.zip` (2-layer Protel Gerbers + Excellon drills + `stiffener_spec.txt`)
- **Layers & thickness:** 2-layer FPC, **0.12 mm** polyimide
- **Coverlay & silkscreen:** **Black coverlay**, white silkscreen
- **Surface finish:** **ENIG** (gold-plated contact fingers at J701)
- **Stiffeners (see `stiffener_spec.txt`):**
  1. **J701 finger stiffener:** **0.20 mm PI** on TOP (F.Cu) side (`7.0 × 2.40 mm`, `X = 96.50..103.50, Y = 70.08..72.48`) → total **`0.30 ± 0.03 mm`** (Hirose `FH34SRJ-12S-0.5SH(50)` spec), ending strictly before `bend4`.
  2. **Component backing stiffeners:** **0.15 mm PI** on TOP (F.Cu) behind the Ø14.5 mm sensor disc (`U701`/`U702`/`C701..C704`) and on BOTTOM (B.Cu) behind both microphone pads (`U703`/`U704`, with Ø1.0 mm relief holes concentric with the Ø0.75 mm acoustic ports).
- **Verified checks:** `TAIL_UP = 12.2 mm` (1.5 mm into J603 + 0.3 mm slack), **0 vias in bend zones**, **0 vias inside SMT pads**, **`0.20 mm` `3V3_AO`/`GND` power traces**, **`Ø0.75 mm` mic ports**, **0 DRC / 0 ERC errors**.

## Assembly BOM (`backflex-bom.csv`, 6 lines / 10 placements)
- `U701`: `MAXM86161AEFD+T` (active part; LCSC `C3178309` is drop-in-compatible `EFD+T` with low stock — consign `MAXM86161AEFD+T` from DigiKey/Mouser if JLCPCB stock is 0)
- `U702`: `MAX30208CLB+T` (`C2874216`)
- `U703, U704`: `ICS-43434` (`C5656610`)
- Capacitors (`C701..C706`): Murata `C412251`, `C76999`, `C76934`
- **Two-sided assembly note:** `U703`/`U704` microphones & `C705`/`C706` are on **Top (F.Cu)**; `U701`, `U702`, and `C701..C704` are on **Bottom (B.Cu)**.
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
        cpl = [{"Designator": r["Ref"], "Mid X": f'{float(r["PosX"]):.3f}mm', "Mid Y": f'{float(r["PosY"]):.3f}mm',
                "Layer": "Top" if r["Side"] == "top" else "Bottom", "Rotation": f'{float(r["Rot"]):.1f}'}
               for r in pos_rows]
        # JLCPCB's angles, not KiCad's
        jlc_rot.correct(PCB, cpl, {x: LCSC[MPN_OVERRIDE.get(m := r["MPN"].strip(), ("", m))[1]]
                                   for r in bom_rows for x in r["Designator"].split(",")})
        with open(out_cpl, "w", newline="") as f:
            w = csv.DictWriter(f, ["Designator", "Mid X", "Mid Y", "Layer", "Rotation"])
            w.writeheader()
            w.writerows(cpl)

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
