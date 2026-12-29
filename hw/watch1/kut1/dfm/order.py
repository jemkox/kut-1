#!/usr/bin/env python3
"""order.py — the assembly files (BOM, placement) for the main board P131.

    PYTHONPATH=/usr/lib/python3/dist-packages python3 hw/watch1/kut1/dfm/order.py

Runs gen/fab.py's export on P131 (dfm/P131/watch1.kicad_pcb and its schematics)
and writes dfm/P131/order/: watch1-bom.csv and watch1-cpl.csv in JLCPCB's columns.
The angles are JLCPCB's, not KiCad's (jlc_rot.py).
"""
import csv
import os
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
BOARD = sys.argv[1] if len(sys.argv) > 1 else "P131"      # folder under dfm/
KUT1 = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(KUT1, "..", "gen"))
import fab  # noqa: E402
import jlc_rot  # noqa: E402

MPN = {   # Comment -> (Manufacturer, MPN)
    "10n 25V": ("Murata", "GRM155R71E103KA01D"),
    "470n 25V": ("Samsung", "CL10B474KA8NNNC"),          # JLCPCB Basic C1623
    "22n 25V": ("Yageo", "CC0402KRX7R8BB223"),           # C107019
    "10u 25V": ("Samsung", "CL10A106MA8NRNC"),           # C96446, 25 V. Not C19702: that is CL10A106KP8NNNC, 10 V,
                                                         # and RECT's over-voltage limit is 14.5-15.5 V
    "100n 25V": ("Murata", "GRM155R71E104KE14D"),        # C77014 (25 V X7R 0402)
    "390": ("UNI-ROYAL", "0201WMF3900TEE"),              # C423546 (R801: R_ILIM = 390+196 = 586 ohm -> I_MAX = 447 mA)
    "196": ("GiantOhm", "GR0201F196RTAG00"),             # Yageo's C138167: 0 at LCSC, 16 at JLCPCB (2026-12-22)
    "20k": ("Yageo", "RC0201FR-0720KL"),
    "BQ51003YFPR": ("Texas Instruments", "BQ51003YFPR"),
    "TMAG5273A1QDBVR": ("Texas Instruments", "TMAG5273A1QDBVR"),
}

MPN_OVERRIDE = {
    "CL10A476MQ8NRNC": ("Murata", "GRM188R60J476ME15D"),
    "RC0201FR-0736K5L": ("FH", "RC-01W3652FT"),           # C423557 (UNI-ROYAL): 38 left at JLCPCB (2026-12-29)
    "RC0201FR-0716K2L": ("UNI-ROYAL", "0201WMF1622TEE"),
    "RC0201FR-07390RL": ("UNI-ROYAL", "0201WMF3900TEE"),
    "RC0201FR-072K87L": ("UNI-ROYAL", "0201WMF2871TEE"),  # C138155: 0 at LCSC, 18 at JLCPCB (2026-12-22)
    "TPS22916CYFPT": ("Texas Instruments", "TPS22916CYFPR"),
}

LCSC = {
    "GRM155R61E105KA12D": "C77009",
    "GRM155R61A105KE15D": "C76999",
    "GRM188R61A106KE69D": "C77044",
    "GRM155R60J106ME15D": "C412251",
    "GRM155R60J226ME11D": "C415703",
    "GRM188R60J226MEA0D": "C77042",
    "GRM155R60J475ME47D": "C82453",
    "GRM033R61A104KE15D": "C76934",
    "GRM188R60J476ME15D": "C140782",
    "GRM0335C1H150JA01D": "C85891",
    "GRM155R71E103KA01D": "C77013",
    "CL10B474KA8NNNC": "C1623",
    "CC0402KRX7R8BB223": "C107019",
    "CL10A106MA8NRNC": "C96446",
    "GRM155R71E104KE14D": "C77014",
    "OK-F302-31115": "C9900051647",
    "FH34SRJ-12S-0.5SH(50)": "C424659",
    "DFE252012F-2R2M=P2": "C576403",
    "DFE201610E-2R2M=P2": "C337891",
    "RC0201JR-070RL": "C106228",
    "RC-01W3652FT": "C320869",
    "0201WMF1622TEE": "C784128",
    "0201WMF3900TEE": "C423546",
    "RC0201FR-0710KL": "C106225",
    "0201WMF2871TEE": "C423613",
    "RC0201FR-0733RL": "C295794",
    "RC0201FR-074K7L": "C138135",
    "RC0201FR-071ML": "C295786",
    "RC0201FR-07100KL": "C106224",
    "RC0201FR-072K2L": "C142018",
    "GR0201F196RTAG00": "C49653677",
    "RC0201FR-0720KL": "C295787",
    "BQ25180YBGR": "C3682423",
    "MAX17048G+T10": "C2682616",
    "TPS63900DSKR": "C1518762",
    "TPS22916CYFPR": "C2680319",
    "TPS62841DLCR": "C2860681",
    "TPS62840YBGR": "C2071139",
    "TLV75512PDQNR": "C2867150",
    "ESP32-S3-PICO-1-N8R8": "C7545129",
    "GW5A-LV25MG121NC1/I0": "C45617374",
    "APS512XXN-OBR-BG": "C19171082",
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
# C801, C814, C815 (3 x 47 nF X7R 0603 in parallel, about 141 nF) and C802 (CD_TUNE, about 1.4 nF C0G): hand-tuned after coil Ls' measurement
HAND = {"C801", "C802", "C814", "C815"}


def main():
    work = tempfile.mkdtemp(prefix="p131o")
    shutil.copytree(os.path.join(HERE, BOARD), work, dirs_exist_ok=True)
    fab.export(os.path.join(work, "watch1"))
    src = os.path.join(work, "fab")
    out = os.path.join(HERE, BOARD, "order")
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
    jlc_rot.correct(os.path.join(HERE, BOARD, "watch1.kicad_pcb"), cpl,
                    {x: r["LCSC Part #"] for r in keep for x in r["Designator"].split(",")})
    with open(os.path.join(out, "watch1-cpl.csv"), "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=["Designator", "Mid X", "Mid Y", "Layer", "Rotation"])
        w.writeheader()
        w.writerows(cpl)

    bom_refs = {x for r in keep for x in r["Designator"].split(",")}
    assert bom_refs == {r["Designator"] for r in cpl}, "BOM and CPL differ"
    print(f"{BOARD}: {len(keep)} BOM lines, {len(cpl)} placements, "
          f"{sum(1 for r in keep if r['LCSC Part #'])} with LCSC numbers -> {out}")
    print("hand-soldered after coil Ls' measurement:", ", ".join(sorted(HAND)))


if __name__ == "__main__":
    main()
