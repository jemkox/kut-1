# KUT-1 A10 case (frozen 2026-12-18)

Use KUT1_A10_marked.glb to see the marks on the assembled case. KUT1_A10_marked_exploded.glb separates the groups. KUT1_A10.step is the unmarked mechanical assembly. Surface artwork is separate in millimetre SVG files. A10_envelopes.step adds the fitted P127 component boxes (from `kut1/courtyards.csv`). Materials: titanium Gr5 (Ti-6Al-4V) mid-case, crown, axle and badge, bead-blasted and anodised bronze-gold by us; natural PEEK caseback (QUOTE_REQUEST.md, decided 2026-12-19). Board: P127 (`kut1/dfm/P127/`). No water rating until tested. Open items: `docs/watch1/STATUS.md`.

**Checked 2026-12-19:** `verify.py` passes: 54 valid solids, no overlaps, O-ring gland 1.40 × 0.77 (73 % fill, 84 % worst case), all 185 fitted P127 parts clear of the case and of each other (U603 0.05 mm under the display at TI's maximum package height), crown rotation, strap rotation, acoustic paths.

## What changed

- The paid Tailor Pixels order is recorded in docs/watch1/STATUS.md, item A3. One covered TOH143XRT-01CG2 for bench work and three bare TOH143XRT-01C for the final front. No replacement screen or new display expense. The reference illustration guided ornament only. Keep the Ø44.8 body, Ø39 hole-free PCB, 22 mm straps, 49.9 lug span, four case screws, 12.34 overall thickness, pin-free charging and a turning crown (titanium, a diametrically magnetised ring on its axle read by U603 on the board). Over the removable badge, width is now 47.88.
- Rear sapphire Ø15 → Ø18, same 0.75 thickness. Aperture Ø12.2 → Ø15.2 gives 181.46 instead of 116.90 mm² before masking, a 55.2% increase. The radial bond shelf remains 1.4. At the same pressure the load on the clear span rises by the same 55.2%. Verify deflection, adhesive stress, impact and optical isolation before committing to this thickness.
- From the display side, place the new window centre 0.70 toward the crown and 1.60 toward 12. From the rear, it is left of centre. A centred Ø18.2 seat overlaps the existing coil pocket. Offset leaves about 0.57 between those two cuts in plan and 0.55 to the standard speaker pocket. Confirm with tolerances. The 0.15 coil-to-cell gap remains an open concern.
- A Ø16.2 central flex disc sits behind the glass with a centred PPG package, isolation mask, U702 space and four capacitor envelopes. The illustrated traces, test dots and optical colours are proposed artwork. This displays the sensor flex. The main PCB remains on the other side of the battery. Redesign and route the flex, its thermal contact and bends before ordering. Check optical cross-talk, adhesive coverage and flex registration.
- The titanium crown cap carries a custom ibex silhouette inspired by the [mountain goat motif documented on the Kül Tigin monument, pp. 81–82](https://dspace.cuni.cz/bitstream/handle/20.500.11956/72956/140036093.pdf#page=81). The profile is a modern drawing. No exact clan attribution is asserted. The cap sits over the screw head, 0.17 mm thick with a 0.03 mm nominal bond. Remove before driver access. Check retention, sweat resistance and service method.
- The value study uses the A9 sourcing options. It moves the Ø6 speaker toward six o'clock to clear the new recess and adjusts the acoustic connection. These are nominal package checks only. Verify driver, output orientation and sound pressure. The original A9 charging and electrical cautions still apply.

## Marking artwork

These files are visual marking masks. They do not specify material removal, laser power or any production depth. Request a coupon on the actual natural PEEK and a separate anodised titanium coupon. Confirm contrast, edge quality, material compatibility and legibility first. The 0.20 and 0.15 depths shown in the supplied illustration have not been adopted.

- back_mark.svg is 44.8 × 44.8, rear view with crown on left. Register the artboard centre to case centre, not to glass centre. Use the flat rear annulus. Raster verification at 62.5 px/mm finds more than 1 mm clear of both window recess and outer fine groove. The lower wing motif has 2.52 mm of clearance to the recess.
- crown_ibex.svg is a 2.42 mm square registered to the fixed crown cap centre. Orient with the display up. The sign has 0.17 mm minimum nominal radial margin. Check fine detail at actual size on a scrap coupon.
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

Run bash build.sh in the project for nominal CAD and checks (it expects CadQuery in `~/tools/cad/venv`; on the phone it is `~/.venvs/cq`: run `~/.venvs/cq/bin/python a10.py` then `verify.py`). Run marks.py with system Python for the SVGs, then decorate.py for marked GLBs. The marks script reads ../../art/NotoSansOldTurkic-Regular.ttf and ../../gen/art.py from the repository. The exported SVGs contain outlines. Use Blender 5 with -b -P rear.py or -b -P flank.py to render. Run value_study.py to derive the optional value/ scripts, then run a10.py and verify.py in that directory with CadQuery 2.8. No physical performance is implied by a clean solid check.

## O-ring groove (2026-12-17)

The mid-case face groove is r 20.365–21.765 (1.40 wide) and 0.77 deep (`GROOVE_*` in `a10.py`; `verify.py` reads them). `seal_proxy` is a Ø1.0 mm cross-section O-ring squeezed to 0.77, about 23% compression and 73% groove fill; at the tolerance corner (1.05 mm cord, 0.75 deep, 1.38 wide) fill is 84%, under the 85% rule. The 2026-12-17 narrowing to 1.25 wide (82% nominal) reached 94% at that corner and could stop the caseback seating, so it was widened again on 2026-12-19; the walls are now about 0.46 mm (0.535 at 1.25, 0.45 at the original 1.42). Material 1.0 × about 41.1 mm ID FKM, not yet sourced; the seal is not tested and no water rating is claimed.
