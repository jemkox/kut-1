# KUT-1 A10 back flex (locked 2026-12-26)

The KiCad files here are the source; `flex_order.py` remakes `order/`. The old generator is in Google Drive, `KUT-1/archive-2026-12-26/`. Same parts and schematic as the donor flex: MAXM86161A (U701), MAX30208 (U702), two ICS-43434 (U703, U704), six capacitors, a 12-finger tail (J701). 2 layers, 0.12 mm polyimide, KiCad 9: **0 DRC errors, 0 unconnected, 0 schematic differences** (two `lib_footprint_mismatch` notes on the microphones, as on the donor flex).

Flex coordinates: mm from the case centre, display side up, 12 o'clock up; flex (x, y) = A10 case (x, -y).

## Checked
- Microphone ports land at x 9.2, y ±10 mm, exactly where `features.py` drills the case's sound channels.
- The real outline (disc and both microphone arms) is checked against the A10 caseback in `cnc/a10/verify.py` since 2026-12-29. Before that the caseback had no room for the arms (2.5 mm3 of overlap; an older note here wrongly said it was clear); `features.py` now has a pocket for each arm.
- `features.py`'s microphone flex box (4.55 × 3.35, centred on the port) stops 0.2 mm short of the package's far end, because the package centre is 0.71 mm beyond the port. The pad here is 5.0 × 3.35 (x 7.0 to 12.0), 0.2 mm inside the pocket wall.

## How the tail reaches the main board (solved in the case model, 2026-12-17)
No compromise on the board: it stays a hole-free round disc, J603 stays on its front face, nothing is hand-soldered, nothing is added to the board.

The tail (7 mm wide, 0.12 mm) lies flat to r 17.7 mm, climbs between the cell (r 17.5) and the lid wall (r 18.1), runs out under the board to r 19.55 through the carrier's 12 o'clock channel, climbs the 0.4 mm gap between the board edge (r 19.5) and the midcase wall (r 19.9), turns inward over the board's front face and enters J603 from its rim side. The only case change is a **7.6 mm relief in the shoulder lip** at 12 o'clock (`cnc/a10/a10.py`: r 19.04 to 19.9, z 0.78 to 1.16 above the board's underside): the rest of the rim, 98 % of it, is still clamped, and the compliant carrier pad takes up the tail's 0.12 mm. `a10.py` models the path as five thin solids (`tail_*`); all 54 solids and the 166 component envelopes are clear of each other (`verify.py` passes). The flex's flat pattern is 14.5 mm longer than the floor part for this path.

## Still open
1. **J603's insertion side: checked 2026-12-23 on Hirose's drawing, correct as placed (rim side).** Older note: The path assumes J603 takes the tail from its rim side. Its datasheet (insertion side against the solder row, hold-down tab positions) could not be fetched on 2026-12-17. If the mouth faces the board centre, rotate J603 180° on the main board (a placement change on one connector's 12 nets).
2. **Stiffener at the fingers.** The FH34SRJ takes a 0.30 mm thick FPC (DigiKey listing, 2026-12-17); this flex is 0.12 mm, so the finger end (the last ~3.5 mm, under J701's pads) needs a polyimide stiffener of 0.20 mm (the 0.18 mm first asked for is not offered) on the face opposite the contacts. Specify it with the flex order; it is not drawn in the board file.
3. **Bends.** Four bends (radius about 0.7 mm or more, static) are not modelled (the microphone arms lie flat since 2026-12-29, no step-down). Check against the flex maker's minimum bend radius; the curved climb through the cell gap leaves about 0.3 mm each side.
4. Open vias in the microphones' pads 5 and 6 and in U702's 8 and 9 (no way out on one layer); solder wicking risk, as on the donor flex.
5. Order files are ready in `order/`; ordered together with the display cable and the antenna (STATUS A3, A4).

## Art
The Turkic silkscreen art is on again (motifs from `gen/art.py`): skin side (seen through the caseback window, kept off the optical mask ring and the sensors) Bozkurt howling, Umay, teŋri; battery side "kut" beside the KUT-1 logo on the tail.
