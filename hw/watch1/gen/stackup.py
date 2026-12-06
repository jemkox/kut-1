#!/usr/bin/env python3
"""stackup.py — the board's stackup and colours in a .kicad_pcb (watch1
generator; run after the other steps): 6 layers, 0.8 mm, ENIG, matte black
solder mask with white silkscreen. These are what KiCad's 3D view and
renders show, and the order's colour choice at JLCPCB.

    python3 hw/watch1/gen/stackup.py [board.kicad_pcb] [mask colour]
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PCB = sys.argv[1] if len(sys.argv) > 1 else os.path.normpath(os.path.join(HERE, "..", "watch1.kicad_pcb"))
MASK = sys.argv[2] if len(sys.argv) > 2 else "Black"

CU = 0.035
# 0.8 mm board: 6 copper layers, 5 dielectrics (JLCPCB's 6-layer 0.8 mm class)
DIEL = [("prepreg", 0.08), ("core", 0.175), ("prepreg", 0.08), ("core", 0.175), ("prepreg", 0.08)]
THICKNESS = 0.8         # 6 x 0.035 copper + 0.59 dielectric (the old 0.1/0.18 set summed to 0.87)


def stackup(mask):
    lines = ['\t\t(stackup',
             '\t\t\t(layer "F.SilkS" (type "Top Silk Screen") (color "White"))',
             '\t\t\t(layer "F.Paste" (type "Top Solder Paste"))',
             f'\t\t\t(layer "F.Mask" (type "Top Solder Mask") (color "{mask}") (thickness 0.01))']
    cu = ["F.Cu", "In1.Cu", "In2.Cu", "In3.Cu", "In4.Cu", "B.Cu"]
    for i, name in enumerate(cu):
        lines.append(f'\t\t\t(layer "{name}" (type "copper") (thickness {CU}))')
        if i < len(DIEL):
            kind, t = DIEL[i]
            lines.append(f'\t\t\t(layer "dielectric {i + 1}" (type "{kind}") (thickness {t}) '
                         '(material "FR4") (epsilon_r 4.5) (loss_tangent 0.02))')
    lines += [f'\t\t\t(layer "B.Mask" (type "Bottom Solder Mask") (color "{mask}") (thickness 0.01))',
              '\t\t\t(layer "B.Paste" (type "Bottom Solder Paste"))',
              '\t\t\t(layer "B.SilkS" (type "Bottom Silk Screen") (color "White"))',
              '\t\t\t(copper_finish "ENIG")', '\t\t\t(dielectric_constraints no)', '\t\t)']
    return "\n".join(lines)


def main():
    text = open(PCB, encoding="utf-8").read()
    text = re.sub(r"\n\t\t\(stackup\n.*?\n\t\t\)(?=\n)", "", text, flags=re.S)
    text = text.replace("\t(setup\n", "\t(setup\n" + stackup(MASK) + "\n", 1)
    # the board thickness KiCad writes into the Gerber job file (was 1.6)
    text = re.sub(r"(\(general\s*\n\s*\(thickness )[\d.]+\)", rf"\g<1>{THICKNESS})", text, count=1)
    open(PCB, "w", encoding="utf-8").write(text)
    print(f"{os.path.basename(PCB)}: {MASK} mask, white silkscreen, ENIG")


if __name__ == "__main__":
    main()
