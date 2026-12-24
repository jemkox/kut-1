# KUT-1 • board fabrication files (P129)

> **Current board: P129 (audit-remediated 2026-12-21)** (`P129/`: Gerbers `KUT1_P129_JLCPCB.zip`, BOM/CPL in `order/`, made by `p129_order.py` and `p129_gerbers.sh`). Supersedes P127/P128 (archived to Google Drive `KUT-1/archive-2026-12-21/`) with all critical electrical & layout fixes (`U105` pin-1/3 fix, `U607` on `BQ_SYS`, `R611` DNP + `R615 = 36.5k` Left Mono, `R801 = 390 Ω` `I_MAX = 447 mA`, `BQ_SYS` ≤ 85 µF + 2×47 µF `VBAT`, 10 µF 10 V 0603 `C109/C111/C501`, `J601` relocated >26 mm from `U606`, `ESP_ANT` on `B.Cu` over `In6` GND with 0 stubs, wide `0.20–0.35 mm` power buses, zero fine-pad via overhangs). Open items: `docs/watch1/STATUS.md`.


**P125 plus a copper-free clamp rim. Bare-board quotation and engineering review only; do not power.**

The board has no holes and no screws through it. A10 holds the full Ø39 disc at its edge: the mid-case shoulder bears on the top face from r 19.04 mm outward, and the split carrier's compliant pad bears on the bottom face from r 18.96 mm outward (`cnc/a10/a10.py`). Both are metal or pressed against metal. The placement reserved the outer 0.66 mm for this, but P125's routing had 14 outer-layer segments and one via in it (out to r 19.15 mm: NAND_IO2, NAND_IO3, PPG_INT_N, RX_L).

`dfm/rim.py` fixes that and makes it permanent:

- NAND_IO2 (B.Cu) and RX_L (F.Cu) rerouted inside the rim; the grid router's zigzags there became straight runs.
- NAND_IO3's In2-to-B.Cu via moved from r 18.97 to (111.3, 85.3); both legs rerouted.
- PPG_INT_N left the crowded rim corridor on F.Cu past R403/R404 for In5 (beside the In6 ground), with one new via at (113.025, 86.7) and a short F.Cu hop to R605. It is a slow open-drain interrupt line, so the layer change does not matter.
- A keepout rule area ("clamp rim") on F.Cu and B.Cu from r 18.84 mm outward: no tracks, vias, pads or pours. KiCad's DRC now enforces the clamp band for any later edit.

| Check | P125 | P126 |
|---|---:|---:|
| Outer copper, max radius | 19.148 mm | 18.825 mm |
| Vias, max radius (land edge) | 19.096 mm | 18.741 mm |
| Vias (0.25 / 0.30 mm lands) | 733 (724 / 9) | 734 (725 / 9) |
| Minimum hole edge to other-net copper | 0.125 mm | 0.125 mm |
| KiCad opens / DRC violations / parity (all track errors, all severities) | 0 / 0 / 0 | 0 / 0 / 0 |
| Independent X2 screen (736 + 24 pads, all drills) | pass | pass |

Inner ground and power planes still reach r 19.2–19.3 mm, 0.2 mm from the edge, inside the laminate; that is intended (a ground ring under the clamp). Silkscreen ends by r 18.78 mm. **Legend art added 2026-12-17** (after the quote requests were sent; copper, mask and drills unchanged): `kut1/art_a10.py main` puts the Turkic art back (the donor board's motifs, fitted into free silkscreen space on both faces): Kül Tigin's opening in two lines, kut : Umay : Ötüken, Bozkurt, Kün over teŋri on the display side; the world tree, a large Bozkurt and teŋri, böri, Ötüken on the battery side. DRC with the silkscreen checks stays 0. Rebuild with `bash dfm/check_p126.sh` (from the saved P125). The RFQ text (`dfm/RFQ.txt`) and the package names now describe P126.

# Previous: P125

**Bare-board quotation and engineering review only.** No assembly or production release. Do not power this prototype. The supplier has not reviewed or priced it.

Open KUT1/watch1.kicad_pro in the engineering archive. Keep the separate RFQ archive for a board house. It contains X2 copper, mask, legend, profile, drill plots and job metadata. X2 includes net names and pad references. Nothing was transmitted.

## Changes and checks

The 39 mm circular outline, eight layers, 0.8 mm nominal thickness, all 188 components and 733 through vias were retained. Fifteen routes on three inner layers were redrawn between existing vias. Power and ground zones were refilled. Minimum hole clearance rose from 0.100 to 0.125 mm. Silk clearance went from 0 to 0.100 mm. No rules were relaxed. In1 and In6 are ground reference layers.

| Measurement | Previous | P125 |
|---|---:|---:|
| Minimum hole edge to other-net copper across all plots | 0.100499 mm | 0.125000 mm |
| Minimum hole edge to other-net traces | 0.107843 mm | 0.125000 mm |
| Straight trace segments | 4,576 | 4,542 |
| Holes with a different-net trace under 0.20 mm | 634 | 632 |
| KiCad opens / DRC violations / schematic differences | 0 / 0 / 0 | 0 / 0 / 0 |

KiCad 9 checked all track errors and severities. The independent X2 screen matched 736 front and 24 rear pads by reference, pin, net and coordinates, and all 733 plated drill positions and diameters. It compared copper outlines, trace capsules, flashes and zones, including nonfunctional via pad removal. The six disconnected features labelled N/C are the four J501 and two J603 mechanical pads. Other plotted labels form one connected group each, including labels that belong to just a single pad. No different-net copper contact was detected. The 39.1 mm Gerber job bounding box includes the 0.1 mm profile stroke. Route on the 39.0 mm centreline.

## Supplier choice

[Sunkey rigid-board capabilities](https://www.sunkeypcb.com/pcb-capability.html) specify a 0.100 mm hole-to-copper minimum for six to eight layers, a 0.0711 mm mask dam and support for resin filling and capping. The P125 plots give 0.125 mm and 0.075 mm respectively. Mask margin is only 0.0039 mm. Confirm the complete combination, including matt black mask, 0.05 mm nominal annular rings, drill tolerances, filled and capped vias, selective annulus removal and an achievable stack. The proposed 35 µm outer and 18 µm inner copper stack is provisional.

[JLCPCB's published limits](https://jlcpcb.com/capabilities/pcb-capabilities) include a 0.20 mm via-hole-to-track gap. P125 fails that screen. Do not use the previous six-layer or donor order files. Price, student sponsorship and supplier acceptance are unconfirmed.

## Remaining engineering work

- The schematic has zero ERC errors and three inherited warnings. Review U608 exposed pad and the grounded U606 SDO and U702 GPIO1 pins. The electronics still include provisional donor peripheral choices.
- Verify the clock and data timing on the actual stack. PSRAM data traces range from 8.67 to 21.25 mm, with a 9.34 mm clock. nets.csv totals planar lengths without via barrels. ESP_ANT is 24.27 mm with one transition. Resolve matching, return paths and antenna placement in the steel case.
- Validate the Tailor Pixels flex orientation, back flex, speaker, haptics, crown sensor and assembly tolerances. The STEP file shows nominal package envelopes in A10. It is not a machining release or evidence of a water rating.
- Keep R804 unpopulated. Confirm the protected battery envelope and charge limits. The previous donor profile is unapproved. The wireless tuning parts need in-case measurements before component values can be fixed.

## Reproduction from the repository

From hw/watch1/kut1, install gerbonara 1.6.3 and shapely 2.2.0 in trial/camenv or set CAM_PYTHON to an equivalent interpreter compatible with the system pcbnew module. Run bash dfm/check.sh with an optional output directory. This uses KiCad 9, system Python with NumPy, Pillow, Lato and g++. The A* search runs on a 0.0125 mm grid. Its inputs are the original routed8 snapshot, via_track.csv and prototype project. The saved P125 snapshot is in dfm/P125. Rebuilding writes to a new trial directory. The independent checks target these KiCad X2 conventions and do not replace the supplier's CAM analysis.
