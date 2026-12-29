# KUT-1 A10-R2 case: manual quote request (no personal details)

Please quote 1 set (and 2 and 5 sets), STEP files attached (`midcase.step`, `crown.step`, `axle.step`, `back.step`, `crown_bushing.step`, `carrier0.step`..`carrier4.step`, `sound_cover.step`):

1. **Mid-case (`midcase.step`), crown (`crown.step`)** (1 each per set): **Titanium Grade 5 (Ti-6Al-4V / TC4)**. Finish: fine bead blast, no coating, no anodize (we anodise them ourselves).
   - Mid-case holes, thread M1.6 × 0.35 - 6H if the shop can cut it (thread milling), else plain Ø1.30 as drawn in the STEP:
     - **4 × blind** on the back face at `(±13.30, ±20.50)`, full thread ≥ 3.2 mm.
     - **1 × blind** at the 3 o'clock crown bore (`z = 3.45` from the mating face, `x = 20.40..22.40`, 2.00 mm deep, full thread ≥ 1.20 mm from the spot face, flat bottom, 0.50 mm solid wall to the interior).
   - Front bezel lip is **0.95 mm** (`r = 21.35..22.30`); internal PCB clamp shelf is **1.65 mm** thick (`z = 6.05..7.70`).
   - Extended lugs (`y_tip = ±26.65`, R1.0 where they meet the wall, strap bar Ø1.10 holes straight through at `y = ±25.10, z = 1.72`, `1.00 mm` lug tip wall, `1.80 mm` strap clearance for Ø1.8 quick-release bars).
2. **Crown axle (`axle.step`)** (1 per set): **Titanium Grade 5**, as machined, no coating (since 2026-12-25; threadlocker keeps the Ti-in-Ti thread from galling). Its head is visible in the crown and replaces the badge.
   - External thread **`M1.6 × 0.35 - 6g`** (`x = 21.10..22.30`), modelled as its Ø1.58 blank, behind a plain Ø1.15 tip (`x = 20.50..21.10`), Ø1.60 −0.02/−0.04 journal (`x = 22.30..24.43`), Ø2.52 slotted head (`x = 24.42..25.24`), slot 0.30 wide x 0.35 deep.
3. **Crown anti-galling sleeve bushing (`crown_bushing.step`)** (1 per set): **phosphor bronze C51000** (`OD 2.18 × ID 1.64 × L 1.74 mm`, `0.27 mm` wall).
4. **Caseback (`back.step`)** (1 per set): **PEEK, natural/tan, unfilled**, machined, matte (fallback: natural POM). **3.92 mm** overall height (`≥ 0.70 mm` PEEK floor under SP-1308 speaker, LRA, rear expansion chamber, and RX coil; 3 × Ø0.85 mm side speaker vents, 2 × straight blind Ø1.20 side microphone bores, 0.32 mm deep flex tail pocket at 12 o'clock).
5. **Segmented PEEK PCB carrier ring (`carrier0.step`..`carrier4.step`)** (1 complete set of 5 arc segments per watch, 0.90 mm wall × 5.05 mm height, leaving open wire passages at 12oc, 6oc, −50°, −128°, and +176°): **PEEK, natural/tan, unfilled** (fallback: natural POM).
6. **Acoustic chamber lid (`sound_cover.step`)** (1 per set): **0.12 mm rigid stainless 304 / FR4 / PEEK shim** (laser-cut or CNC, flat).
7. **Critical O-ring & mating tolerances:**
   - O-ring groove (`1.40 mm` wide × `0.77 mm` deep, `r = 20.365..21.765` for Ø1.0 mm FKM O-ring): hold depth to `±0.03 mm` and flatness of both mating faces to `0.02 mm`.

Note: engineering prototype, not water rated. Delivery to Italy. Use the current STEP files.
