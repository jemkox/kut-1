# KUT-1 case A10: generated datasheet

Generated from the STL files in `hw/watch1/cnc/a10/` by `tools/kut1_docs/case_datasheet.py`. Coordinates: +Z towards the crystal, +Y towards twelve, the crown on +X. Volumes are from the tessellated mesh (a small error against the STEP).

## 1. Machined parts

| Part | Size X x Y x Z (mm) | Volume (mm3) | Area (mm2) |
|---|---|---|---|
| midcase | 44.80 x 53.30 x 9.82 | 3883.7 | 4406.8 |
| back | 44.44 x 45.30 x 3.92 | 3612.7 | 4132.2 |
| crown | 2.74 x 6.18 x 6.18 | 51.9 | 153.1 |
| axle | 4.38 x 2.52 x 2.52 | 9.8 | 33.3 |
| badge | 0.35 x 2.42 x 2.42 | 1.6 | 11.7 |

## 2. Mass by material (volume x density)

Mass in grams if the part were made of the material. The caseback is shown in PEEK in the design; the other parts are metal.

| Material (g/cm3) | midcase | back | crown | axle | badge | metal set (back in metal) |
|---|---|---|---|---|---|---|
| titanium Gr5 (4.43) | 17.20 | 16.00 | 0.23 | 0.04 | 0.01 | 33.49 |
| titanium Gr2 (4.51) | 17.52 | 16.29 | 0.23 | 0.04 | 0.01 | 34.09 |
| bronze CuSn8 (8.8) | 34.18 | 31.79 | 0.46 | 0.09 | 0.01 | 66.53 |
| 316L steel (7.99) | 31.03 | 28.87 | 0.41 | 0.08 | 0.01 | 60.40 |
| PEEK (1.3) | 5.05 | 4.70 | 0.07 | 0.01 | 0.00 | 9.83 |
| aluminium 6061 (2.7) | 10.49 | 9.75 | 0.14 | 0.03 | 0.00 | 20.41 |

## 3. Other solids in the assembly

| Solid | Size X x Y x Z (mm) |
|---|---|
| C701 | 1.00 x 0.50 x 0.55 |
| C702 | 1.00 x 0.50 x 0.55 |
| C703 | 1.00 x 0.50 x 0.55 |
| C704 | 0.60 x 0.30 x 0.33 |
| U702_space | 2.00 x 2.00 x 0.75 |
| flex | 16.20 x 16.20 x 0.12 |
| optical_mask | 3.90 x 5.25 x 0.25 |
| screw0 | 2.76 x 2.76 x 4.65 |
| screw1 | 2.76 x 2.76 x 4.65 |
| screw2 | 2.76 x 2.76 x 4.65 |
| screw3 | 2.76 x 2.76 x 4.65 |
| sensor | 2.90 x 4.30 x 1.40 |
| window | 18.00 x 18.00 x 0.75 |

## 4. Fixed design numbers (from `a10.py` A10-R2 and the README)

| Item | Value |
|---|---|
| Overall dimensions | dia 44.8 mm body, 13.74 mm thick (9.82 mm Ti mid-case + 3.92 mm PEEK back), 53.30 mm lug span (y = ±25.10 mm spring bars) |
| Board | dia 39 mm, 0.8 mm (z 5.25 to 6.05), clamped at rim: 1.65 mm rigid Ti shelf from r 19.04 on top, 5-segment PEEK carrier + compliant pad below |
| Crystal | dia 42.5 x 1.0 mm flat sapphire, z 8.77 to 9.77, protected by 0.95 mm radial Ti bezel lip |
| Fasteners | 4 x M1.6 x 4 mm titanium low-head screws into 3.90 mm blind tapped Ti holes (anti-seize required) |
| O-ring groove | r 20.365 to 21.765 (1.40 wide), 0.77 deep; 1.0 mm precision FKM ring, 23 % nominal squeeze, 73 % fill (84 % worst case) |
| Crown & axle | Ti-6Al-4V crown + 316L stainless axle (M1.6 x 0.35 - 6g into blind M1.6 x 0.35 - 6H bore, 0.50 mm solid interior wall) + PTFE/bronze bushing (OD 2.18 x ID 1.64 x L 1.74 mm) |
| Speaker & LRA | Soberton SP-1308 (0.70 mm PEEK floor, ported C-gasket, sealed sound_cover, 3 x dia 0.85 mm ports) + VG0625002U LRA at (-9.5, -12.0) |
| Open holes needing membranes | speaker (3 x dia 0.85 mm), two microphones (stepped dia 1.20/0.70 mm) |
| Water rating | none until tested |
