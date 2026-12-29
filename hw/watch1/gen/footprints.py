"""footprints.py — the footprints KiCad's library lacks, from the makers'
package drawings (watch1 schematic generator). Writes hw/watch1/watch1.pretty.

Each footprint's description names its drawing and says what to check
before the board is ordered.
"""
import os

LIB = "watch1.pretty"
ROWS = "ABCDEFGHJKLMNPRTUVWY"         # JEDEC ball rows: no I, O, Q, S, X, Z


def _f(v):
    return f"{v:.4f}".rstrip("0").rstrip(".")


def _rect(x0, y0, x1, y1, layer, w):
    return (f'(fp_rect (start {_f(x0)} {_f(y0)}) (end {_f(x1)} {_f(y1)}) '
            f'(stroke (width {w}) (type solid)) (fill no) (layer "{layer}"))')


def _write(outdir, name, descr, pads, body, court, pin1, attr="smd"):
    bx, by = body
    cx, cy = court
    out = [f'(footprint "{name}" (version 20241229) (generator "watch1_gen") (generator_version "1")',
           '(layer "F.Cu")', f'(descr "{descr}")', f'(attr {attr})',
           f'(property "Reference" "REF**" (at 0 {_f(-cy - 0.6)} 0) (layer "F.SilkS") '
           '(effects (font (size 0.5 0.5) (thickness 0.08))))',
           f'(property "Value" "{name}" (at 0 {_f(cy + 0.6)} 0) (layer "F.Fab") '
           '(effects (font (size 0.5 0.5) (thickness 0.08))))',
           _rect(-bx, -by, bx, by, "F.Fab", 0.1),
           _rect(-cx, -cy, cx, cy, "F.CrtYd", 0.05),
           f'(fp_circle (center {_f(pin1[0])} {_f(pin1[1])}) (end {_f(pin1[0] + 0.1)} {_f(pin1[1])}) '
           '(stroke (width 0.1) (type solid)) (fill yes) (layer "F.SilkS"))']
    out += pads
    out.append(")")
    open(os.path.join(outdir, LIB, name + ".kicad_mod"), "w").write("\n".join(out) + "\n")


def _pad(num, x, y, w, h, shape="roundrect", paste=True, extra=""):
    layers = '"F.Cu" "F.Paste" "F.Mask"' if paste else '"F.Cu" "F.Mask"'
    rr = " (roundrect_rratio 0.25)" if shape == "roundrect" else ""
    return (f'(pad "{num}" smd {shape} (at {_f(x)} {_f(y)}) (size {_f(w)} {_f(h)}) '
            f'(layers {layers}){rr}{extra})')


def bga(outdir, name, descr, rows, cols, pitch, pad, body, skip=()):
    """a full ball grid, A1 top left, pads non-solder-mask-defined"""
    pads = []
    for r in range(rows):
        for c in range(cols):
            num = f"{ROWS[r]}{c + 1}"
            if num in skip:
                continue
            x = (c - (cols - 1) / 2) * pitch
            y = (r - (rows - 1) / 2) * pitch
            pads.append(_pad(num, x, y, pad, pad, "circle"))
    bx, by = body
    x1 = -((cols - 1) / 2) * pitch
    y1 = -((rows - 1) / 2) * pitch
    _write(outdir, name, descr, pads, (bx / 2, by / 2), (bx / 2 + 0.25, by / 2 + 0.25),
           (x1 - pitch * 0.7 - 0.1, y1 - pitch * 0.7 - 0.1))


def esp32_s3_pico(outdir):
    """LGA56 7 × 7 mm, 0.4 mm pitch, 14 pads a side, 4 × 4 mm centre pad
    (ESP32-S3-PICO-1 datasheet v1.2, figure 6-1: b 0.20, L 0.325, L1 0.075)"""
    pads, e, n = [], 0.4, 14
    edge = 3.5 - 0.075 - 0.325 / 2          # pad centre from the package centre
    lx, ly = 0.45, 0.22                     # 0.1 mm longer outwards than the land
    c = edge + 0.05
    for i in range(n):
        o = (i - (n - 1) / 2) * e
        pads.append(_pad(1 + i, -c, o, lx, ly))                  # left, top to bottom
        pads.append(_pad(15 + i, o, c, ly, lx))                   # bottom, left to right
        pads.append(_pad(29 + i, c, -o, lx, ly))                  # right, bottom to top
        pads.append(_pad(43 + i, -o, -c, ly, lx))                 # top, right to left
    pads.append(_pad(57, 0, 0, 3.9, 3.9, "roundrect", paste=False))
    for px in (-1.0, 1.0):
        for py in (-1.0, 1.0):
            pads.append(f'(fp_rect (start {_f(px - 0.7)} {_f(py - 0.7)}) (end {_f(px + 0.7)} {_f(py + 0.7)}) '
                        '(stroke (width 0) (type solid)) (fill yes) (layer "F.Paste"))')
    _write(outdir, "ESP32-S3-PICO-1_LGA56_7x7mm_P0.4mm",
           "Espressif ESP32-S3-PICO-1 LGA56 (datasheet v1.2 fig. 6-1); check against Espressif's own land pattern",
           pads, (3.5, 3.5), (3.85, 3.85), (-3.9, -3.2))


def ok_f302_31115(outdir):
    """OCN OK-F302-31115: 31 contacts, 0.3 mm pitch FPC, 1.0 mm high, front
    flip, bottom contacts. Two staggered rows at 0.6 mm (the drawing's top
    view: C 9.00 and B 8.40 for 31 pins, pads 0.20 wide, 3.40 overall)."""
    pads = []
    w = 0.20
    top_y, bot_y = -1.70 + 0.75 / 2, 1.70 - 0.55 / 2
    for i in range(16):                                         # odd contacts
        pads.append(_pad(1 + 2 * i, -4.5 + 0.6 * i, top_y, w, 0.75, "rect"))
    for i in range(15):                                         # even contacts
        pads.append(_pad(2 + 2 * i, -4.2 + 0.6 * i, bot_y, w, 0.55, "rect"))
    # No solder tabs: the maker's land pattern, STEP and contact count show
    # metal at the 31 contacts only (2026-12-25).
    _write(outdir, "OCN_OK-F302-31115_1x31_P0.30mm",
           "OCN OK-F302-31115 FPC connector, 0.3 mm (the Tailor Pixels TOH143XRT tail); "
           "no solder tabs; which row holds contact 1: check on the display",
           pads, (5.5, 1.75), (6.0, 2.1), (-4.5, -2.0))


def pads2(outdir):
    pads = [_pad(1, -1.0, 0, 1.2, 1.6, paste=False), _pad(2, 1.0, 0, 1.2, 1.6, paste=False)]
    _write(outdir, "Pads_2_P2.0mm_1.2x1.6mm",
           "two solder pads for wires or spring contacts (battery, charging pins, button, LRA, speaker)",
           pads, (1.8, 1.0), (2.1, 1.3), (-2.0, -1.1))


def pads3(outdir):
    pads = [_pad(i + 1, -2.0 + 2.0 * i, 0, 1.2, 1.6, paste=False) for i in range(3)]
    _write(outdir, "Pads_3_P2.0mm_1.2x1.6mm",
           "three solder pads for wires (the battery with its NTC)",
           pads, (2.8, 1.0), (3.1, 1.3), (-3.0, -1.1))


def max30208(outdir):
    """MAX30208CLB+, 2 x 2 mm thin LGA-10 (package L1022+2): pad positions
    and sizes from the maker's CAD model (SamacSys, 2026-12-05)"""
    pads = [_pad(1 + i, -0.6, -0.65 + 0.65 * i, 0.55, 0.45, "rect") for i in range(3)]
    pads += [_pad(4 + i, 0.6, 0.65 - 0.65 * i, 0.55, 0.45, "rect") for i in range(3)]
    pads += [_pad(7 + i, 0.0, -0.75 + 0.5 * i, 0.25, 0.30, "rect") for i in range(4)]
    _write(outdir, "Maxim_LGA-10_2x2mm_L1022",
           "MAX30208CLB+ thin LGA-10 2 x 2 mm (L1022+2); pads as in the maker's CAD model",
           pads, (1.0, 1.0), (1.25, 1.25), (-1.2, -1.15))


def maxm86161a(outdir):
    """MAXM86161AEFD+, 14-pin OLGA 2.9 x 4.3 mm (package F142A4-1): two rows
    of seven at 0.6 mm, 1.9 mm apart, from the maker's CAD model"""
    pads = [_pad(1 + i, -0.95, -1.8 + 0.6 * i, 0.66, 0.40, "rect") for i in range(7)]
    pads += [_pad(8 + i, 0.95, 1.8 - 0.6 * i, 0.66, 0.40, "rect") for i in range(7)]
    _write(outdir, "Maxim_OLGA-14_2.9x4.3mm_F142A4",
           "MAXM86161AEFD+ OLGA-14 2.9 x 4.3 mm (F142A4-1); pads as in the maker's CAD model; optics face away from the board",
           pads, (1.45, 2.15), (1.7, 2.4), (-1.6, -2.3))


def fpc_tail(outdir):
    """a flex's contact fingers for a 0.5 mm FPC socket: 0.3 mm wide, 2.0 mm
    long, exposed copper; the stiffener and the tail's outline go on the
    flex's own drawing"""
    n = 12
    pads = [_pad(i + 1, (i - (n - 1) / 2) * 0.5, 0, 0.3, 2.0, "rect", paste=False) for i in range(n)]
    half = n * 0.25 + 0.25
    _write(outdir, "FPC_Tail_1x12_P0.5mm",
           "FPC tail, 12 fingers at 0.5 mm, for the Hirose FH34SRJ-12S-0.5SH (0.3 mm wide, 2 mm long, no paste)",
           # pin-1 dot above finger 1, not outboard of it: there it sat on the
           # tail's edge (0.15 mm wide margin either side of the fingers)
           pads, (half, 1.25), (half + 0.25, 1.5), (-(n - 1) / 4, -1.45))


def fh34srj_12(outdir):
    """Hirose FH34SRJ-12S-0.5SH(50) (LCSC C424659): 12-pin 0.5 mm pitch,
    1.0 mm tall, top+bottom dual-contact back-flip FPC connector (0.3 mm FPC).
    Land pattern from Hirose's FH34 catalog (Mar. 2025, "Recommended PCB
    Mounting Pattern"): signal pads 0.30 x 0.80 mm, tabs 0.40 x 0.80 mm
    (E 7.1 / F 7.9 mm, so x = +-3.75), 3.3 mm from the pads' outer edge to
    the tabs' outer edge, so the pad and tab centres are 2.5 mm apart (read as
    3.3 mm from 2026-12-17 to 2026-12-26: the tabs' feet missed their pads,
    see kut1/dfm/j603_tabs.py). Pin 1 at +2.75 mm, pin 12 at -2.75 mm. The
    FPC enters from the tab side (+y, unflipped top view) and the contact
    tails and actuator are at the pads' side."""
    n = 12
    pads = [_pad(i + 1, ((n - 1) / 2 - i) * 0.5, -1.25, 0.3, 0.8, "rect") for i in range(n)]
    pads += [_pad("MP", -3.75, 1.25, 0.4, 0.8, "rect"), _pad("MP", 3.75, 1.25, 0.4, 0.8, "rect")]
    _write(outdir, "Hirose_FH34SRJ-12S-0.5SH_1x12-1MP_P0.5mm_Horizontal",
           "Hirose FH34SRJ-12S-0.5SH(50), 12-pin 0.5 mm pitch, 1.0 mm tall, dual-contact back-flip FPC",
           pads, (4.0, 2.0), (4.3, 2.05), (2.75, -1.9))


def screw_hole(outdir):
    """the case's own screws (measured 2026-12-05: flat head 1.8 mm, 3.5 mm
    long, about M1.2 self-tapping): a 1.3 mm unplated hole, with copper kept
    out to 2.6 mm across so the head sits on bare board"""
    out = ['(footprint "MountingHole_1.3mm_M1.2" (version 20241229) (generator "watch1_gen") (generator_version "1")',
           '(layer "F.Cu")', '(descr "M1.2 self-tapping screw of the Zeblaze case: 1.3 mm hole, head 1.8 mm")',
           '(attr exclude_from_pos_files exclude_from_bom)',
           '(property "Reference" "REF**" (at 0 -2 0) (layer "F.SilkS") (effects (font (size 0.5 0.5) (thickness 0.08))))',
           '(property "Value" "MountingHole_1.3mm_M1.2" (at 0 2 0) (layer "F.Fab") (effects (font (size 0.5 0.5) (thickness 0.08))))',
           '(fp_circle (center 0 0) (end 0.9 0) (stroke (width 0.1) (type solid)) (fill no) (layer "F.Fab"))',
           '(fp_circle (center 0 0) (end 1.3 0) (stroke (width 0.05) (type solid)) (fill no) (layer "F.CrtYd"))',
           '(fp_circle (center 0 0) (end 1.3 0) (stroke (width 0.05) (type solid)) (fill no) (layer "B.CrtYd"))',
           '(pad "" np_thru_hole circle (at 0 0) (size 1.3 1.3) (drill 1.3) (layers "*.Cu" "*.Mask") '
           '(clearance 0.2))',
           ')']
    open(os.path.join(outdir, LIB, "MountingHole_1.3mm_M1.2.kicad_mod"), "w").write("\n".join(out) + "\n")


def kut_logo(outdir):
    """the board's name, KUT-1, in silkscreen. The howling wolf beside it
    (and "kut" in runes) are traced from art/ by art.py, which draws them
    on the board: a hand-typed 14-point wolf here printed as a blob"""

    out = ['(footprint "KUT1_Logo" (version 20241229) (generator "watch1_gen") (generator_version "1")',
           '(layer "F.Cu")', '(descr "KUT-1 name (silkscreen); art.py adds the wolf and the runes")',
           '(attr board_only exclude_from_pos_files exclude_from_bom)',
           '(property "Reference" "LOGO1" (at 0 0 0) (layer "F.Fab") (hide yes) '
           '(effects (font (size 0.5 0.5) (thickness 0.08))))',
           '(property "Value" "KUT1_Logo" (at 0 0 0) (layer "F.Fab") (hide yes) '
           '(effects (font (size 0.5 0.5) (thickness 0.08))))',
           '(fp_text user "KUT-1" (at 2.6 -0.9 0) (layer "F.SilkS") '
           '(effects (font (face "DejaVu Sans") (size 1.4 1.4) (thickness 0.2) (bold yes))))',
           '(fp_rect (start -6.3 -2.6) (end 6.3 2.6) (stroke (width 0.05) (type solid)) (fill no) (layer "F.CrtYd"))',
           ')']
    text = "\n".join(out)
    open(os.path.join(outdir, LIB, "KUT1_Logo.kicad_mod"), "w", encoding="utf-8").write(text + "\n")


def main(outdir):
    os.makedirs(os.path.join(outdir, LIB), exist_ok=True)
    esp32_s3_pico(outdir)
    ok_f302_31115(outdir)
    pads2(outdir)
    pads3(outdir)
    max30208(outdir)
    maxm86161a(outdir)
    fpc_tail(outdir)
    fh34srj_12(outdir)
    screw_hole(outdir)
    kut_logo(outdir)
    bga(outdir, "Gowin_MBGA-121_6x6mm_Layout11x11_P0.5mm",
        "Gowin GW5A-25 MG121N, 11 x 11 balls at 0.5 mm; 0.25 mm NSMD pads (JLCPCB's minimum BGA pad), "
        "vias in the inner pads", 11, 11, 0.5, 0.25, (6.0, 6.0))
    bga(outdir, "TI_DSBGA-25_2.5x2.5mm_Layout5x5_P0.5mm",
        "TI YFP DSBGA-25 (BQ25120A), 0.5 mm pitch; pad 0.25 mm NSMD", 5, 5, 0.5, 0.25, (2.5, 2.5))
    bga(outdir, "TI_DSBGA-4_0.78x0.78mm_Layout2x2_P0.4mm",
        "TI YFP DSBGA-4 (TPS22916), 0.4 mm pitch; pad 0.2 mm NSMD", 2, 2, 0.4, 0.2, (0.78, 0.78))
    bga(outdir, "TI_DSBGA-8_1.1x1.6mm_Layout2x4_P0.4mm",
        "TI YBG DSBGA-8 (BQ25180), 1.6 x 1.1 mm body, 0.4 mm pitch; pad 0.2 mm NSMD", 4, 2, 0.4, 0.2, (1.1, 1.6))
    bga(outdir, "TI_DSBGA-6_0.97x1.47mm_Layout2x3_P0.4mm",
        "TI YBG WCSP-6 (TPS62840YBG), 1.47 x 0.97 mm body, 0.4 mm pitch; pad 0.2 mm NSMD", 3, 2, 0.4, 0.2, (0.97, 1.47))
    bga(outdir, "APMemory_BGA-24_6x8mm_Layout5x5_P1.0mm",
        "AP Memory 24-ball BGA (APS512XXN-OBR-BG, package BG), 1.0 mm pitch, A1 empty, "
        "0.37 mm pads as in the maker's CAD model", 5, 5, 1.0, 0.37, (6.0, 8.0), skip=("A1",))


if __name__ == "__main__":
    main(os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")))
