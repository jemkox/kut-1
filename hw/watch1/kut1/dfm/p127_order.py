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
    "470n 25V": ("Samsung", "CL10B474KA8NNNC"),          # JLCPCB Basic C1623 (was 0-stock GRM188R61E474KA12D)
    "22n 25V": ("Yageo", "CC0402KRX7R8BB223"),           # C107019 in stock (was 0-stock GRM155R71E223KA61D)
    "10u 16V": ("Murata", "GRM188R61C106MA73D"),
    "100n 16V": ("Murata", "GRM155R71C104KA88D"),
    "845": ("Yageo", "RC0201FR-07845RL"),
    "196": ("Yageo", "RC0201FR-07196RL"),
    "20k": ("Yageo", "RC0201FR-0720KL"),
    "BQ51003YFPR": ("Texas Instruments", "BQ51003YFPR"),
    "TMAG5273A1QDBVR": ("Texas Instruments", "TMAG5273A1QDBVR"),  # crown sensor, fitted 2026-12-19
}

# Verified in-stock drop-in MPN overrides where schematic MPN had 0 or <=3 stock at JLCPCB (checked 2026-12-20):
MPN_OVERRIDE = {
    "CL10A476MQ8NRNC": ("Murata", "GRM188R60J476ME15D"),          # 47u 0603 6.3V X5R (C140782, 166k stock)
    "RC0201FR-0736K5L": ("UNI-ROYAL", "0201WMF3652TEE"),          # 36.5k 0201 1% (C423557, 10k stock; Yageo had 3)
    "RC0201FR-0716K2L": ("UNI-ROYAL", "0201WMF1622TEE"),          # 16.2k 0201 1% (C784128, 29k stock; Yageo had 0)
    "TPS22916CYFPT": ("Texas Instruments", "TPS22916CYFPR"),      # same IC larger reel (C2680319, 27 stock vs 1)
    "TLV74112PDQNR": ("Texas Instruments", "TLV75512PDQNR"),      # pin-compatible 1.2V X2SON-4 LDO (C2867150, 1915 stock vs 1)
}

# Live-verified JLCPCB/LCSC Part Numbers (checked 2026-12-20 via JLCPCB SMT API):
LCSC = {
    "GRM155R61E105KA12D": "C77009",
    "GRM155R61A105KE15D": "C76999",
    "GRM188R61A106KE69D": "C77044",
    "GRM155R60J106ME15D": "C412251",
    "GRM188R60J226MEA0D": "C77042",
    "GRM155R60J475ME47D": "C82453",
    "GRM033R61A104KE15D": "C76934",
    "GRM188R60J476ME15D": "C140782",
    "GRM0335C1H150JA01D": "C85891",
    "GRM155R71E103KA01D": "C77013",
    "CL10B474KA8NNNC": "C1623",           # JLCPCB Basic
    "CC0402KRX7R8BB223": "C107019",
    "GRM188R61C106MA73D": "C86277",
    "GRM155R71C104KA88D": "C71629",
    "PESD5V0S1BL,315": "C84374",
    "OK-F302-31115": "C9900051647",       # 0 stock at LCSC: consign (4 free from Tailor Pixels)
    "FH34SRJ-12S-0.5SH(50)": "C424659",
    "DFE252012F-2R2M=P2": "C576403",
    "DFE201610E-2R2M=P2": "C337891",
    "RC0201JR-070RL": "C106228",
    "0201WMF3652TEE": "C423557",
    "0201WMF1622TEE": "C784128",
    "RC0201FR-0710KL": "C106225",
    "RC0201FR-072K87L": "C138155",
    "RC0201FR-0733RL": "C295794",
    "RC0201FR-074K7L": "C138135",
    "RC0201FR-071ML": "C295786",
    "RC0201FR-07100KL": "C106224",
    "RC0201FR-072K2L": "C142018",
    "RC0201FR-07845RL": "C474846",
    "RC0201FR-07196RL": "C138167",
    "RC0201FR-0720KL": "C295787",
    "BQ25180YBGR": "C3682423",
    "MAX17048G+T10": "C2682616",
    "TPS63900DSKR": "C1518762",
    "TPS22916CYFPR": "C2680319",
    "TPS62841DLCR": "C2860681",
    "TPS62840YBGR": "C2071139",           # low stock (1 at JLC on 2026-12-20): use Global Sourcing/consign for 2+ boards
    "TLV75512PDQNR": "C2867150",
    "ESP32-S3-PICO-1-N8R8": "C7545129",
    "GW5A-LV25MG121NC1/I0": "C45617374",
    "APS512XXN-OBR-BG": "C19171082",      # 0 stock at LCSC: buy & consign
    "W25N04KVZEIR": "C6750381",
    "SN74CB3Q3245RGYR": "C201559",
    "SN74LVC1G04DCKR": "C8207",
    "TCA6416ARTWR": "C182336",
    "LSM6DSV16XTR": "C5267406",
    "TMAG5273A1QDBVR": "C3716049",
    "BMM150": "C171681",
    "DRV2605LDGSR": "C527464",
    "MAX98357AETE+T": "C910544",
    "BQ51003YFPR": "C134093",
    "SIT8008BC-73-33E-25.000000": "C17661849",
    "7RC32768F09UC": "C54221337",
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
        mpn = r["Manufacturer Part Number"].strip()
        if mpn in MPN_OVERRIDE:
            r["Manufacturer"], mpn = MPN_OVERRIDE[mpn]
            r["Manufacturer Part Number"] = mpn
        if mpn not in LCSC:
            raise SystemExit(f"no LCSC code for {mpn} ({r['Designator']})")
        r["LCSC Part #"] = LCSC[mpn]
        keep.append(r)
    fields = list(rows[0].keys())
    if "LCSC Part #" not in fields:
        fields.append("LCSC Part #")
    with open(os.path.join(out, "watch1-bom.csv"), "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=fields)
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
          f"{sum(1 for r in keep if r['LCSC Part #'])} with LCSC numbers -> {out}")
    print("hand-soldered after the coil is measured:", ", ".join(sorted(HAND)))


if __name__ == "__main__":
    main()
