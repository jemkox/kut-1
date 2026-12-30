# P131 main board (locked 2026-12-26)

8 layers, **1.0 mm, 0.10 mm via holes** (since 2026-12-30; a zip with 0.15 mm holes is the old 0.8 mm version), POFV, ENIG, black.
Ask for an 8-layer 1.0 mm stack with **1080 outer prepreg (about 0.076 mm)**, so that the 0.12 mm antenna track stays right; the core
thickness in the KiCad file (0.167 mm) is a placeholder until JLCPCB names its stack. `KUT1_P131_JLCPCB.zip` = Gerbers and drills; `order/` = parts and placement.
It is the previous board with one change: the display socket J501 (OK-F302-31115) turned 180 degrees at (-0.2, 13.5), measured from the
board centre, y towards 6 o'clock. The display's own socket opens towards the 6 o'clock wall, so the short 31-way cable folds once and pin n
meets pin n.

The first zip of 2026-12-26 kept unused via rings on the inner layers; the one here has them removed (inner layers of about 80 to 290 flashes, not 703).

**Do not order yet:** see `docs/watch1/STATUS.md`, items A1 and A3 (display heights, display cable).
