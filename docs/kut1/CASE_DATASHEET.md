# KUT-1 case A10: generated datasheet

Generated from the STL files in `hw/watch1/cnc/a10/` by `tools/kut1_docs/case_datasheet.py`. Coordinates: +Z towards the crystal, +Y towards twelve, the crown on +X. Volumes are from the tessellated mesh (a small error against the STEP).

## 1. Machined parts

| Part | Size X x Y x Z (mm) | Volume (mm3) | Area (mm2) |
|---|---|---|---|
| midcase | 44.80 x 49.90 x 9.52 | 3475.2 | 4154.5 |
| back | 44.44 x 45.30 x 3.62 | 3168.4 | 4126.4 |
| crown | 2.74 x 6.18 x 6.18 | 56.3 | 151.8 |
| axle | 4.28 x 2.52 x 2.52 | 8.2 | 30.9 |
| badge | 0.17 x 2.42 x 2.42 | 0.8 | 10.3 |

## 2. Mass by material (volume x density)

Mass in grams if the part were made of the material. The caseback is shown in PEEK in the design; the other parts are metal.

| Material (g/cm3) | midcase | back | crown | axle | badge | metal set (back in metal) |
|---|---|---|---|---|---|---|
| titanium Gr5 (4.43) | 15.40 | 14.04 | 0.25 | 0.04 | 0.00 | 29.72 |
| titanium Gr2 (4.51) | 15.67 | 14.29 | 0.25 | 0.04 | 0.00 | 30.26 |
| bronze CuSn8 (8.8) | 30.58 | 27.88 | 0.50 | 0.07 | 0.01 | 59.04 |
| 316L steel (7.99) | 27.77 | 25.32 | 0.45 | 0.07 | 0.01 | 53.60 |
| PEEK (1.3) | 4.52 | 4.12 | 0.07 | 0.01 | 0.00 | 8.72 |
| aluminium 6061 (2.7) | 9.38 | 8.55 | 0.15 | 0.02 | 0.00 | 18.11 |

## 3. Other solids in the assembly

| Solid | Size X x Y x Z (mm) |
|---|---|
| C701 | 1.00 x 0.50 x 0.55 |
| C702 | 1.00 x 0.50 x 0.55 |
| C703 | 1.00 x 0.50 x 0.55 |
| C704 | 0.60 x 0.30 x 0.33 |
| U702_space | 2.00 x 2.00 x 0.90 |
| flex | 16.20 x 16.20 x 0.12 |
| optical_mask | 3.90 x 5.25 x 0.25 |
| screw0 | 2.76 x 2.76 x 4.65 |
| screw1 | 2.76 x 2.76 x 4.65 |
| screw2 | 2.76 x 2.76 x 4.65 |
| screw3 | 2.76 x 2.76 x 4.65 |
| sensor | 2.90 x 4.30 x 1.40 |
| window | 18.00 x 18.00 x 0.75 |

## 4. Fixed design numbers (from `a10.py` and the README)

| Item | Value |
|---|---|
| Board | dia 39 mm, 0.8 mm, held at the rim: midcase shoulder from r 19.04 on top, split carrier pad from r 18.96 below |
| Crystal | dia 42.5 x 1.0 mm, z 8.46 to 9.46 |
| Fasteners | 4 x M1.6 |
| O-ring groove | r 20.365 to 21.765 (1.40 wide), 0.77 deep; 1.0 mm cross-section ring, about 23 % squeeze, 73 % fill (84 % worst case) |
| Crown axle | blind bore from x 20.80, 0.9 mm floor; no seal needed |
| Open holes needing membranes | speaker, two microphones |
| Water rating | none until tested |
