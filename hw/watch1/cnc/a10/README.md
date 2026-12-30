# KUT-1 A10 case (locked 2026-12-26)

**2026-12-26, 1 mm taller (`lift=1.0` in `a10.py`):** total 14.74 mm, mid-case 10.82 mm, 2.80 mm between the board and the display panel, plus two
8.6 mm wide pockets at 3 and 9 o'clock for the display's folded flexes. Needed because the display carries parts on its back (`docs/watch1/STATUS.md`,
open item 3). Only `midcase`, `crystal`, `front_bond` and `screen` changed; `jumper` replaces `socket`. **`lift` is final since 2026-12-28**
(real heights from the display maker, tightest gap 0.30 mm).

`KUT1_A10.step` is the unmarked mechanical assembly (62 solids, 0 overlaps). Surface artwork is separate in millimetre SVG files (`crown_oq.svg`, `back_mark.svg`, `flank_mark.svg`, `flank_right.svg`). `A10_envelopes.step` adds the fitted P131 component boxes (from `kut1/courtyards.csv`). Materials: titanium Gr5 (Ti-6Al-4V) mid-case, crown and axle, bead-blasted and anodised bronze-gold by us; bronze bushing; natural PEEK caseback, 5-segment carrier ring, and acoustic `sound_cover.step` (`QUOTE_REQUEST.md`). Board: **P131** (`kut1/dfm/P131/`). No water rating until tested. Open items: `docs/watch1/STATUS.md`.

**Checked 2026-12-29:** `verify.py` passes: **62 valid solids**, **0 overlaps** across 1,891 pairs, O-ring gland 1.40 × 0.77 (23% nominal squeeze, 73% fill, 84% worst case), all **190 P131 parts** (186 fitted + 4 DNP) clear of the case and of each other (smallest gap to the display's back 0.30 mm), positive `M1.6 × 0.35 - 6H`/`6g` crown retention with `0.50 mm` solid interior Ti wall, extended lugs (`y = ±25.10 mm`, `1.00 mm` lug tip wall, 3.0 mm straps clear 0–90°), `0.95 mm` front Ti bezel lip, `1.65 mm` rigid Ti PCB clamp shelf, `0.70 mm` min PEEK floor under SP-1308 & LRA, `1.60 mm` Qi-coil-to-cell gap, ported C-shaped `SP1308_gasket`, 3 × Ø0.85 mm speaker ports, and aligned Ti + PEEK wire channels.

## What changed

- **2026-12-29, mid-case:** the four shelf openings end flush with the bore (no undercut), corners R0.75, 8.40 wide at 12 o'clock; the line under the
  bezel is a plain round groove R0.50, 0.40 deep. Five plain Ø1.30 holes, to be tapped M1.6. Drawing Rev E.
- **2026-12-29, caseback:** each microphone bore is one straight blind Ø1.20 hole (the old stepped one broke through beside the vent, a leak), deeper
  microphone pockets, and room for the back flex's two arms. Outside shape unchanged. `verify.py` checks all three now.
- **2026-12-26, PCBWay changes to the mid-case:** R1.0 where the lugs meet the wall (`lug.py`), strap-bar holes Ø1.10 straight through, the five M1.6 holes drawn plain Ø1.30 (thread milling asked from the shop; see STATUS A2). Drawing Rev D (2026-12-28) has all of it.
- Fixed sizes: Ø44.8 body, Ø39 hole-free board, 22 mm straps, 53.30 mm lug span (`y = ±25.10 mm` spring bars), four `M1.6 × 4 mm` titanium screws, 14.74 mm thick (10.82 mid-case + 3.92 back), `SP-1308` speaker under the sealed `sound_cover.step`, 0.70 mm minimum floor, 1.60 mm coil-to-cell gap, `VG0625002U` motor at `(-9.5, -12.0)`, no charging pins, a crown that turns and presses (titanium crown and axle, bronze bushing, diametrically magnetised N52 ring read by `U603`). Display order: `docs/watch1/STATUS.md` A3.
- Rear sapphire Ø15 → Ø18, same 0.75 thickness. Aperture Ø12.2 → Ø15.2 gives 181.46 instead of 116.90 mm² before masking, a 55.2% increase. The radial bond shelf remains 1.4. At the same pressure the load on the clear span rises by the same 55.2%. Verify deflection, adhesive stress, impact and optical isolation before committing to this thickness.
- From the display side, place the new window centre 0.70 toward the crown and 1.60 toward 12. From the rear, it is left of centre. A centred Ø18.2 seat overlaps the existing coil pocket. Offset leaves about 0.57 between those two cuts in plan and 0.55 to the standard speaker pocket. Confirm with tolerances. The coil-to-cell swelling gap is now **1.60 mm**.
- A Ø16.2 central flex disc sits behind the glass with a centred PPG package, isolation mask, U702 space and four capacitor envelopes. The illustrated traces, test dots and optical colours are proposed artwork. This displays the sensor flex. The main PCB remains on the other side of the battery. The flex is routed (`kut1/flex/`). Check optical cross-talk, adhesive coverage and flex registration.
- The head of the titanium crown axle carries the single Old Turkic **`OQ` rune** (`𐰸`, `U+10C38`, initial of *kut*): its screwdriver slot is the rune's shaft, the two side strokes are laser-engraved (since 2026-12-25; it replaced a glued badge). The head is Ø2.52 and sits 0.06 mm below the crown face.
- Two recessed PEEK-rim 2.45 GHz antenna seats are modelled in `back.step`: primary custom curved IFA (`antenna_arc`, `r = 16.7..19.7`, `+108°..+156°`) and drop-in backup **Taoglas `FXP75`** (`antenna_fxp75` at `(+16.0, -7.4)`, `-25°`). The older `value/` case study was archived to Google Drive on 2026-12-20.

## Marking artwork

These files are visual marking masks. They do not specify material removal, laser power or any production depth. Request a coupon on the actual natural PEEK and a separate anodised titanium coupon. Confirm contrast, edge quality, material compatibility and legibility first. The 0.20 and 0.15 depths shown in the supplied illustration have not been adopted.

- back_mark.svg is 44.8 × 44.8, rear view with crown on left. Register the artboard centre to case centre, not to glass centre. Use the flat rear annulus. Raster verification at 62.5 px/mm finds more than 1 mm clear of both window recess and outer fine groove. The lower wing motif has 2.52 mm of clearance to the recess.
- crown_oq.svg is a 2.42 mm square registered to the fixed crown cap centre (replacing the retired ibex). Orient with the display up. Check fine detail at actual size on a scrap coupon.
- flank_mark.svg is 8 × 3. Wrap the horizontal direction onto R22.4, centred at arc length −8 from the crown towards six o'clock and Z 3.45. View the crown directly with the display up. flank_right.svg uses the same dimensions at arc length +8 towards twelve o’clock. It reads Umay. Both words have the same glyph height and spacing. Keep outlines as supplied.
- The diamond braid and winged Umay mark are original ornaments. The project [howling wolf by choochus](https://freesvg.org/howling-wolf-silhouette-vector-image) is CC0. It belongs on the rear flex. Keep its silkscreen outside the optical baffle and component pads.
- The project words come from gen/art.py, using the Noto Sans Old Turkic outlines. Read right to left with each word upright. The layout already accounts for reading direction. Do not mirror it again. The lower word faces the reader with the watch upright. Code points below are in reading order.

| Rear position | Reading | Code points | Reference |
|---|---|---|---|
| 12 and left flank | Kut / qut | 10C38 10C06 10C43 | [Orkhon spelling](https://en.wiktionary.org/wiki/%F0%90%B0%B8%F0%90%B0%86%F0%90%B1%83) |
| 3 | Teŋri | 10C45 10C2D 10C3C 10C03 | [Türk Tili](https://turk-tili.com/lexicon/t%C3%A4%C5%8Bri) |
| 6 and right flank | Umay | 10C06 10C22 10C16 | [Turkic Atlas](https://turkicatlas.org/names/) |
| 9 | Böri, wolf | 10C0B 10C07 10C3C 10C03 | [Türk Tili](https://turk-tili.com/lexicon/b%C8%ABri) |

## Rebuild

Run bash build.sh in the project for nominal CAD and checks (on the phone: run `~/.venvs/cq/bin/python a10.py` then `verify.py`). Run marks.py with system Python for the SVGs, then decorate.py for marked GLBs. The marks script reads ../../art/NotoSansOldTurkic-Regular.ttf and ../../gen/art.py from the repository. The exported SVGs contain outlines. Use Blender 5 with -b -P rear.py or -b -P flank.py to render. No physical performance is implied by a clean solid check.

## O-ring groove (2026-12-17)

The mid-case face groove is r 20.365–21.765 (1.40 wide) and 0.77 deep (`GROOVE_*` in `a10.py`; `verify.py` reads them). `seal_proxy` is a Ø1.0 mm cross-section O-ring squeezed to 0.77, about 23% compression and 73% groove fill; at the tolerance corner (1.05 mm cord, 0.75 deep, 1.38 wide) fill is 84%, under the 85% rule. The 2026-12-17 narrowing to 1.25 wide (82% nominal) reached 94% at that corner and could stop the caseback seating, so it was widened again on 2026-12-19; the walls are now about 0.46 mm (0.535 at 1.25, 0.45 at the original 1.42). Material 1.0 × about 41.1 mm ID FKM, not yet sourced; the seal is not tested and no water rating is claimed.
