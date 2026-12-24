# KUT-1: shopping list and parts pass (updated 2026-12-21 for P129 + A10-R2)

The rule (your call, 2026-12-05): **the best quality per euro.** Spend a
little where it buys a clear improvement; skip premium parts that cost
several times more for a small gain.

Prices are 1-piece prices in US$ from the earlier parts check
(`docs/watch1/PARTS_CHECK.md`, November 2026) and from the listings named
here. **Treat them as estimates:** confirm each one in the cart before you
pay.

## What changed in the parts pass

| Part | Before | Now | Why | Cost difference |
|---|---|---|---|---|
| Motion sensor (U602) | ST LSM6DSO | **ST LSM6DSV16X** | Same package and the same pins used here. On-chip sensor fusion means the ESP32 sleeps more, and its machine-learning core is finer, for gestures and steps | ≈ +$1 |
| Speaker | PUI Audio AS01508MS-SC11-WP-R (15 × 11 × 3 mm) | **Soberton SP-1308** (`13.0 × 8.0 × 2.50 mm`, `6 Ω`, `800 mW`, `90 dB SPL`, `400 Hz–20 kHz`) | Modelled in A10 `back.step` (+0.80 mm deeper PEEK back) with Poron front gasket, ~250 mm³ sealed back chambers, 3×Ø0.85 mm side ports, and 380 Hz HPF + soft limiter (`w1_audio.c`) | ≈ $3.55 |
| Acoustic membranes | none (the holes are open) | **waterproof acoustic vent patches** for the speaker and both mic holes | Keep dust, sweat and water out of the speaker and microphones | ≈ $5 for a sheet |
| Board | 6-layer HDI with blind vias | **standard 6-layer, through vias, filled vias in pads** (then **8 layers** for P127, 2026-12-17: 6 layers did not route) | JLCPCB fills and caps vias in pads for free on 6+ layers. Blind vias need their HDI process, which costs several times more | **saves a lot** (see Boards) |
| NAND (U402) | XTX XT26G08D, 1 GB, ≈ $40 at LCSC | **Winbond W25N04KVZEIR**, 512 MB | Same WSON-8 8 × 6 package and SPI-NAND pins, in stock, and 512 MB is the size you asked for. Both NAND drivers pair its 128 KB blocks into the old 256 KB ones, so the formats are unchanged (`docs/watch1/NAND.md`, tested in simulation) | **≈ −$25 a board** |
| Load switch (U104) | TPS22916CYFPR | **TPS22916CYFPT** | the same chip on a small reel: LCSC has these | ≈ $0 |
| Charger (U101) | TI BQ25120A, ≈ $7, 1 left at LCSC | **TI BQ25180** | in stock (8 000+), TI's newer wearable charger, a third of the price; set over I2C | **≈ −$5 a board** |
| 1.8 V buck (U106) | TPS62840 in SON-8, 0 at LCSC | **TPS62840YBGR** (WCSP-6) | the same chip in its smaller package, in stock | ≈ −$3 |
| Display bus switch (U501) | SN74CBTLV3245A (RGY), 0 at LCSC | **SN74CB3Q3245RGYR** | the same pinout and package, 3.3 V, in stock | ≈ +$0.60 |
| 32 kHz crystal (Y201) | Epson FC-12M, 7 pF | **SJK 7RC32768F09UC**, 9 pF, with 15 pF caps | no FC-12M in stock at LCSC; the same 2.0 × 1.2 mm size, ±20 ppm and 90 kΩ ESR | ≈ $0 |
| 25 MHz oscillator | SiTime SiT1602, 0 at LCSC | **SiTime SiT8008BC-73-33E** | the same maker, 2.0 × 1.6 mm size and pins, in stock | ≈ +$1 |
| Charger's TS/MR, case button | the button on the charger's TS/MR and the expander | **no R106 on P129; the cell must bring an NTC to J101.3; button on the expander only, 100 kΩ pull-up** | P129 has no R106 footprint. With a cell that has no NTC, set `CONFIG_W1_CHG_NO_NTC` (TS_EN off, bench use only) or solder 10 kΩ from J101.3 to GND; BQ25180 refuses to charge with TS/MR open | ≈ $0 |
| Charging pins | exposed external charging pins + PESD5V0S1BL ESD diode | **removed (pin-free Qi inductive charging)** | A10-R2 has no exposed charging pins (`J102` and `D101` removed from P129, avoiding 5 V clamp leakage on `BQ51003` `VCHG`) | ≈ −$0.05 |
| Back-flex socket (J603) | Amphenol F32Q-1A7H1-11012 (2.0 mm tall) | **Hirose FH34SRJ-12S-0.5SH(50)** (`LCSC C424659`) | 1.0 mm tall, dual-contact back-flip, 8.0 × 3.8 mm; 16,800+ in stock at LCSC | ≈ $0.21 |
| Case metal and back (A10-R2) | 316L stainless / black POM, then CuSn8 bronze | **Titanium Gr5** mid-case, crown, recessed `OQ` badge (`anodised bronze-gold by us`); **316L stainless** `M1.6 × 0.35` axle + PTFE/bronze bushing; **tan PEEK** caseback, 5-segment carrier, and `sound_cover.step` | Bronze look at titanium's weight, anti-galling 316L axle + positive `M1.6 × 0.35` blind thread, plastic back keeps Qi coil and antenna working | PCBWay, see `cnc/a10/QUOTE_REQUEST.md` |
| Case screws (A10-R2) | donor case's M1.2 screws | **4 × M1.6 × 4 mm, titanium (Gr5 or Gr2), low head** (head Ø2.76 × 0.65, 4.00 mm under-head shaft) | The A10-R2 caseback screws into 3.90 mm blind tapped holes in the Ti mid-case (use copper-free anti-seize every time); PCB takes no screws | ≈ $2–4 for a pack |
| Crown sensor (U603) and crown magnet (A10-R2) | U603 not fitted; magnet not listed | **TI TMAG5273A1QDBVR** fitted (`P129` BOM/CPL) + **NdFeB N52 ring, OD 4.9 × ID 2.84 × 0.82 mm, DIAMETRICALLY magnetised** (`cnc/a10/a10.py` `magnet`) | Without U603 the crown turns but nothing reads it. The ring must be magnetised across its diameter; read through the 0.50 mm solid Ti interior wall | ≈ $1 + magnet sample |

**Kept as they are:**

| Part | Why it stays |
|---|---|
| ICS-43434 microphones | Already a good I2S part (65 dB SNR) for about $2 |
| MAX98357A amplifier | Plenty for a 0.7 W speaker |
| MAXM86161A heart rate | The current module, single supply |
| MAX30208 skin temperature | ±0.1 °C; there's no better small part |
| Everything else | Each was chosen for fit and power in the earlier passes |

## Boards (made by a factory)

Main board **P130**: Gerbers `hw/watch1/kut1/dfm/P130/KUT1_P130_JLCPCB.zip`,
BOM and placement `kut1/dfm/P130/order/` (`kut1/dfm/p129_order.py` rewrites
them; all LCSC codes verified, including `R801 = 390 Ω` `C423546`). The A10-R2
back flex order package is in `hw/watch1/kut1/flex/order/` (`flex_order.py`:
DRC 0 errors / 0 unconnected, 0 vias in bends or SMT pads, `0.20 mm` power
traces, `0.75 mm` mic ports, `TAIL_UP = 11.6 mm`, 6/6 LCSC codes; hold ordering
until Tailor Pixels displays arrive after 10 Jan to panelize the display jumper
+ curved IFA antenna). Superseded P127/P128 and donor boards were archived to
Google Drive (`KUT-1/archive-2026-12-21/`). The settings and checks before
paying are in "Ordering the boards", below.

| Item | Settings | Estimate |
|---|---|---|
| Main board | 8 layers, 0.8 mm, round Ø39 mm, standard through-hole vias (0.15/0.25 mm, no microvias), POFV via-in-pad (mandatory), ENIG, black, 5 pieces | **$191 at JLCPCB (≈$153 with coupons)**, $529 at Sunkey (quotes of 2026-12-17) |
| Assembly of the main board | JLCPCB PCBA, 2 boards, both sides | ≈ $60–120. Every "extended" part type costs a loading fee of about $3, and this board has ≈30 of them. The FPGA, a 0.5 mm BGA, can't be soldered by hand |
| Parts for 2 assembled boards | bought through JLCPCB/LCSC with the assembly | ≈ $200–240 (≈ $100–120 a board; the FPGA alone ≈ $47) |
| Back flex | 2-layer flex, 0.12 mm, **black coverlay, white silkscreen**, a polyimide stiffener behind the fingers so the tail is **0.30 ± 0.03 mm thick at the fingers** (≈0.18 mm on the 0.12 mm flex; the Hirose FH34SRJ takes a 0.3 mm FPC), ENIG, 5 pieces | ≈ $25–45 |
| Back flex parts | MAXM86161A, MAX30208, 2 × ICS-43434 and 6 capacitors: hand-solderable except the LGA-10, so assembly is easier | ≈ $20 a set |

## Ordering the boards (JLCPCB)

**State (2026-12-23):** **P130** (P129 rerouted with wider hole clearance) is the board to order. P129 supersedes P127/P128 (all critical electrical
& DFM audit fixes applied: `U105` pin-1/3 fix, `U607` on `BQ_SYS`, `R611` DNP +
`R615 = 36.5k` Left Mono, `R801 = 390 Ω` `I_MAX = 447 mA`, `BQ_SYS` ≤ 85 µF +
2×47 µF on `VBAT`, 10 µF 10 V 0603 `C109/C111/C501`, `ESP_ANT` on `B.Cu` over
`In6` GND with 0 stubs, wide `0.20–0.35 mm` power buses, via-hole-to-copper
0.20 mm, 53 spots at 0.15-0.195 mm beside BGA pads). **Upload `P130/KUT1_P130_JLCPCB.zip` and
`P130/order/watch1-{bom,cpl}.csv` before paying** — replace the old P127 file in
the JLCPCB cart.

`PYTHONPATH=/usr/lib/python3/dist-packages python3 hw/watch1/kut1/dfm/p129_order.py`
writes P129's BOM (JLCPCB's columns plus MPN and LCSC Part #) and placement file
(all top-side placements); it asserts BOM and CPL match identically.
`C801/C802/C814/C815` (coil tuning) are left out for hand-soldering after the
coil `Ls'` is measured in the A10-R2 stack. Buy **47 nF 50 V X7R 0603**
(`C107093`; the schematic's "C0G" does not exist in this size at JLCPCB) and a few
smaller values (4.7, 10, 22 nF) to tune with.

Main board settings at JLCPCB:
- **8 layers, 0.8 mm**, 39 × 39 mm, FR4 TG155, 4/4 mil;
- **via-in-pad, epoxy filled and capped (POFV)**, minimum via 0.15 / 0.25 mm,
  **wait for JLCPCB's yes before paying** (asked 2026-12-23): P130 has 0.20 mm hole to copper except 53
  spots of 0.15-0.195 mm beside BGA pads; select **"Confirm Production File"** on the order;
  Sunkey accepts 0.13 mm;
- ENIG, matte black mask, white silkscreen;
- assembly on **the top side only** (the underside has only test and coax pads).

Back flex settings (A10-R2):
- 2-layer flex, 0.12 mm, **black coverlay, white silkscreen**, ENIG;
- polyimide stiffeners per `kut1/flex/order/stiffener_spec.txt`: `0.18 mm` PI
  on `F.Cu` behind `J701` fingers (`0.30 ± 0.03 mm` total for Hirose `FH34SRJ`),
  plus `0.15 mm` PI component backing stiffeners under the sensor disc (`U701`,
  `U702`, `C701..C704`) and mic pads (`U703`, `U704`);
- **zero vias in bends, mic arms, or SMT pads** (all `U702` pads escape cleanly
  on `B.Cu` with zero via-in-pad).

**Parts LCSC doesn't have (checked 2026-12-06):**
- **Send to JLCPCB yourself** ("parts consignment") or use their global
  sourcing: the PSRAM (APS512XXN-OBR-BG, 0 in stock, no drop-in) and the
  display's connector (OK-F302-31115, not listed; Tailor Pixels sends 4
  free with the displays).
- **The antenna's spring contact** (AE201) is not in the BOM: it is
  soldered by hand once its height is known (the antenna's pad depth).
- Checked and **not** usable: Epson X1A000141000600 (2 700 at LCSC) is an
  FC-135R, 3.2 x 1.5 mm with 6 pF, too big for the crystal's pads.
The charger (BQ25180), the 1.8 V buck (TPS62840 WCSP-6), the bus switch
(SN74CB3Q3245), the load switch's reel (TPS22916CYFPT), the 32 kHz
crystal (SJK 7RC32768F09UC, 167 in stock, with 15 pF caps) and the 25 MHz
oscillator (SiT8008BC-73-33E, 106 in stock) were changed to parts LCSC
stocks; the NAND is a 512 MB Winbond W25N04KV.

Check before paying:
1. **Rotations** in JLCPCB's placement preview, above all the BGAs
   (U301, U401), the chip-scale parts (U101, U104), the ESP32 (U201), the
   connectors (J501, J603) and the antenna's feed pad.
2. **Part numbers to confirm by hand:** that the matcher picked LCSC
   C17661849 for the oscillator (SIT8008BC-73-33E-25.000000) and C54221337
   for the crystal (7RC32768F09UC).
3. **The display's FPC:** which end of the OK-F302-31115 holds contact 1
   (STATUS A3, B4).
4. **POFV** is on for the main board (never open or tented vias in pads),
   and the flex's finger thickness reads 0.30 mm.
5. **R106** does not exist on P129. The cell must have an NTC on J101.3; for
   one without, set `CONFIG_W1_CHG_NO_NTC` or add 10 kΩ J101.3 to GND by hand
   (STATUS A6).

## Bought separately (wired or fitted by you)

| Item | Part | Where | Estimate |
|---|---|---|---|
| Display | **Tailor Pixels `1 × TOH143XRT-01CG2` (with cover glass, bench testing) + `3 × TOH143XRT-01C` (bare, for final sapphire build + spares)** — 4 free `OK-F302-31115` board connectors and 6 `26.65 mm` FPC cables (one with each display, 2 extra); PI 20261208898, **PAID 2026-12-14**, ships 2027-01-05, arrives in Turin after 2027-01-10 | Tailor Pixels (`tailor@tailorpixels.com`) | $12 each; US$83 in all with E-pack shipping ($35, duties included) |
| Sapphire crystals | **Front: flat sapphire Ø42.5 × 1.0 mm** (A10 seat Ø42.70, bonded with a 0.10 mm adhesive layer, not a gasket) + thin matte-black masking ring (ID 36.4 / OD 42.3 mm) over the bare `-01C` panel. **Back: flat sapphire Ø18.0 × 0.75 mm** (seat Ø18.20, bonded, 0.15 mm layer) for the caseback window | AliExpress / Cousins UK (`cousinsuk.com`) / Esslinger | ≈ €5–15 (AliExpress) or £20–38 (Cousins UK) |
| Battery | **Round protected Li-ion pack, Ø35.0 × 4.8 mm envelope (with protection, wrap and tabs), ≥ 500 mAh**, e.g. LPR483535, with leads for +, GND and a separate NTC. The A10 case is built around that envelope. **No supplier drawing yet:** the quote request `kut1/PACK_REQUEST.md` (dimensioned drawing, max thickness at full charge and end of life, PCM position, lead exit) was sent on 2026-12-18 to PowerStream (`2friends@powerstream.com`) for their **GMT483533-PCB** (Ø35 × 4.8 mm, protected; $12 for 1–19 pieces). The request asks for 1/3/5 pieces to Italy plus the drawing, leads and NTC, PCM thresholds, UN38.3 and MSDS. Their page says 3.7 V / 490 mAh, but the UN38.3 report says GMBT483533 is 3.8 V / 550 mAh with a 4.35 V charge limit (LiHV); set the BQ25180 VBATREG to match the answer. Enix has no Ø35 pack (MOQ 500+), and GMB's pages return 404. The EVE PL471822GH listed here before (23.4 × 17.5 × 4.6 mm) was the donor case's cell and does not fit A10. | PowerStream (quote asked), else another round-cell maker | ≈ €10–20 |
| Speaker | **Soberton `SP-1308`** (`13.0 × 8.0 × 2.50 mm`, `6 Ω`, `800 mW`, `90 dB SPL`, `400 Hz–20 kHz`) wired to `J602` (`MAX98357A`), seated in A10 `back.step` (updated 2026-12-20) with a **`0.5 mm` Poron front gasket** (compressed to `0.25 mm`), `~250 mm³` sealed PEEK back chambers, and **3 × `Ø0.85 mm` side ports** | DigiKey (`433-1143-ND` / `SP-1308`) | ≈ $3.55 |
| Antenna and its coax feed | **Primary:** custom curved-arc 2.45 GHz IFA FPC (`r = 16.7..19.7`, `+108°..+156°`, `0.15 mm`) panelized onto the back-flex order (`hw/watch1/kut1/flex/`), seated in A10's PEEK rim pocket (outside battery, below Ti wall). **Drop-in backup:** **Taoglas `FXP75`** ("Atom", `5.9 × 4.1 × 0.24 mm`, 36% eff.) seated in its `back.step` recess at `(+16.0, -7.4)`, rotated `-25°`. Strip the U.FL plug off the Ø0.81 mm 50 Ω micro-coax and solder center → `AE201`, shield → adjacent `GND`; tune `C210/L201/C211` on the wrist with a NanoVNA | DigiKey / Mouser (`Taoglas FXP75`) + back-flex order | ≈ $5 |
| Qi receive coil and its thermistor | **Würth 760308101208A** (Ø10.3, 18 µH; the A10 caseback pocket is drawn for it) wired to J801, and a **10 kΩ NTC** (or a plain 10 kΩ) across J802 for the BQ51003's TS-CTRL, which must not be left open | Würth / DigiKey / Mouser | ≈ $3–5 |
| NanoVNA | for the antenna match (C210 / L201 / C211) and to check the coil tuning | AliExpress / official resellers | ≈ $50–70 |
| Side button switch | **Not needed for A10** (no push button: the crown turns, touch does the rest). J103 can take a bench switch for testing; the B3U-3000P listed before was for the donor case | — | — |
| Vibration motor | **Vybronics `VG0625002U`** (`Ø6.0 × 2.6 mm` coin LRA, **`0.55+ Grms`**, `260 Hz`, `0.7 Vrms`), seated in A10-R2's `Ø6.7 × 2.9 mm` PEEK pocket at **`(-9.5, -12.0)`** (`0.70 mm` PEEK floor, `0.72 mm` clear of cell, `~29 mm` from `U603` & `~26 mm` from `U606`) and wired to `J601`. Firmware (`esp32/src/haptics.c`) uses `w1_haptic_lra0625` (`0.7 Vrms`, `260 Hz`) | DigiKey (`VG0625002U` / `VG0625001U`) | ≈ $3.50 |
| Acoustic vent patches & gaskets | Adhesive waterproof ePTFE acoustic membrane + **ported C-shaped `0.5 mm` Poron speaker gasket** (compressed to `0.25 mm`, open toward the front acoustic duct) + thin `0.15–0.25 mm` double-sided adhesive mic rings (`Ø0.76 mm` ID matching `0.75 mm` flex port) + **opaque optical isolation mask** (`0.25 mm` black foam/silicone baffle between `U701` LED and photodiode) | AliExpress / DigiKey | ≈ $8 |
| Thermal pad (`U702` skin temp) | **1.0 mm compressible silicone thermal pad** (`≥ 3 W/m·K`, compressed to `0.74 mm` in A10-R2, `2.0 × 2.0 mm` square) bridging `U702` (`MAX30208`) to the rear sapphire window | DigiKey / AliExpress | ≈ $3 |
| Qi charging dock electronics | **5 W Qi transmitter coil + driver PCB** (`Ø10–15 mm` small wearable TX coil matching `cradle.step` `Ø11 mm` seat, USB-C 5 V input, e.g. Würth `760308101219` / TI `BQ500212A` or wearable Qi TX module) + 3D-printed/CNC `cradle.step` | DigiKey / AliExpress | ≈ $8–15 |
| Case screws & O-ring (A10-R2) | **4 × M1.6 × 4 mm low-head screws, titanium (Gr5 or Gr2; visible on the back, so no steel: user rule 2026-12-22)** (head Ø2.76 × 0.65 mm, 4.00 mm under-head length; do **not** use 5 mm — they bottom out in the 3.90 mm blind Ti holes); buy 8. Plus **1 × FKM O-ring, 1.0 mm cross-section, ~41.1 mm ID, precision grade (±0.05)** per watch for the `1.40 × 0.77 mm` gland | AliExpress / Amazon + O-ring shop | ≈ $3–6 |
| Carrier ring pads, crown bushing & washer (A10-R2) | **5 × compliant carrier pads (`pad0..4`)** cut from `0.20 mm` silicone/PORON sheet (on top of the 5-segment CNC PEEK carrier ring `carrier0..4` + CNC PEEK `sound_cover.step` in `QUOTE_REQUEST.md`). Plus **1 × bronze crown bushing** (not PTFE: it must conduct for a possible ECG, STATUS A2) (`OD 2.18 × ID 1.64 × L 1.74 mm`, `0.27 mm` wall) + **1 × crown thrust washer** (`OD 2.56 × ID 1.68 × 0.20 mm`, PTFE) | AliExpress / McMaster / Misumi | ≈ $5 |
| Anodising kit | **0–30 V DC bench power supply** (≥1 A), baking soda or trisodium phosphate, titanium wire for hanging, a titanium or stainless sheet as cathode, a glass or plastic tub, Scotch-Brite, isopropyl alcohol, nitrile gloves; **a Gr5 scrap** to find the bronze-gold voltage | AliExpress / Amazon; titanium wire and scrap from eBay or AliExpress | ≈ €40–55 |
| Thread anti-seize | a small tube of copper-free anti-seize (or Tef-Gel) for the titanium M1.6 screws in the titanium mid-case (Ti on Ti galls: use it every time) | Amazon / hardware shop | ≈ €8 |
| Insulation tape | **Thin `0.05 mm` Kapton (polyimide) tape** — one strip across the conductive back foil of the bare `-01C` AMOLED, over the tall parts under it (`L101`, the PSRAM, U603: 0.05–0.30 mm gaps) | AliExpress / Amazon | ≈ $2 |

## Rough total for the first two watches' boards

About **$350–450**, most of it the assembled main boards. The FPGA and the
factory assembly are the big items, and there's no cheaper way to solder a
0.5 mm BGA.

**To lower it:**
- **Assemble one board instead of two.** The assembly setup cost stays,
  but the parts halve (≈ −$100).
- **Leave the compass off** (≈ −$2–3 a board): mark U606 not fitted again
  in `gen/gen_watch1.py` (it is fitted since 2026-12-07).
- **Order the back flex unassembled** and solder it yourself (≈ −$10).
