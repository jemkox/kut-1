# KUT-1: shopping list and parts pass (2026-12-05, updated 2026-12-19 for P127 + A10)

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
| Charger's TS/MR, case button | the button on the charger's TS/MR and the expander | **no R106 on P127; the cell must bring an NTC to J101.3; button on the expander only, 100 kΩ pull-up** | P127 has no R106 footprint (checked 2026-12-18). With a cell that has no NTC, set `CONFIG_W1_CHG_NO_NTC` (TS_EN off, bench use only) or solder 10 kΩ from J101.3 to GND; BQ25180 refuses to charge with TS/MR open, and saw no press shorter than 300 ms | ≈ $0 |
| Charging pins | no protection | **Nexperia PESD5V0S1BL** ESD diode (SOD-882) on VCHG | The two pins are bare metal on the back of the watch (2026-12-06 audit) | ≈ +$0.05 |
| Back-flex socket (J603) | Amphenol F32Q-1A7H1-11012 (2.0 mm tall; collided with charging pins) | **Hirose FH34SRJ-12S-0.5SH(50)** (`LCSC C424659`) | 1.0 mm tall, dual-contact back-flip, 8.0 × 3.8 mm; clears charging pins in X/Y and Z; 16,800+ in stock at LCSC (2026-12-08) | ≈ $0.21 |
| Case metal and back (A10) | 316L stainless / black POM, then CuSn8 bronze (17–19 Dec) | **Titanium Gr5** mid-case, crown, axle, badge, **anodised bronze-gold by us**; **tan PEEK** caseback (decided 2026-12-19) | The bronze look at titanium's weight (20 g), no green skin, covered by the PCBWay sponsorship; real CuSn8 was €463 a set at Weerg; a plastic back keeps the coil and antenna working | PCBWay (sponsorship), see `cnc/a10/QUOTE_REQUEST.md` |
| Case screws (A10) | donor case's M1.2 screws | **4 × M1.6 × 4 mm, A2 or A4 stainless, low head** (head Ø2.76 × 0.65, 4.00 mm under-head shaft, tap-core Ø1.22), read from `cnc/a10/a10.py` | The A10 caseback screws into 3.80 mm blind tapped holes in the mid-case; the PCB itself takes no screws | ≈ $2–4 for a pack |
| Crown sensor (U603) and crown magnet (A10) | U603 not fitted; magnet not listed | **TI TMAG5273A1QDBVR** fitted (in the P127 BOM/CPL since 2026-12-19) + **NdFeB N52 ring, OD 4.9 × ID 2.84 × 0.82 mm, DIAMETRICALLY magnetised** (`cnc/a10/a10.py` `magnet`) | Without U603 the crown turns but nothing reads it. The ring must be magnetised across its diameter: an axially magnetised ring gives no signal as it turns. Field at U603 is an estimate (2–4 mT): bench-test, and a stronger or thicker magnet is a case-parts change only | ≈ $1 + magnet sample |

**Kept as they are:**

| Part | Why it stays |
|---|---|
| ICS-43434 microphones | Already a good I2S part (65 dB SNR) for about $2 |
| MAX98357A amplifier | Plenty for a 0.7 W speaker |
| MAXM86161A heart rate | The current module, single supply |
| MAX30208 skin temperature | ±0.1 °C; there's no better small part |
| Everything else | Each was chosen for fit and power in the earlier passes |

## Boards (made by a factory)

Main board P127: Gerbers `hw/watch1/kut1/dfm/P127/KUT1_P127_JLCPCB.zip`,
BOM and placement `kut1/dfm/P127/order/` (`kut1/dfm/p127_order.py` rewrites
them; 55/55 LCSC codes live-verified). The A10 back flex order package is in
`hw/watch1/kut1/flex/order/` (`flex_order.py`: DRC clean, 6/6 LCSC codes;
hold ordering until Tailor Pixels displays arrive after 10 Jan to panelize
the display jumper + curved IFA antenna). `hw/watch1/fab/` and
`backflex/fab/` are the **old donor-shell boards: do not order them.** The
settings and the checks before paying are in "Ordering the boards", below.

| Item | Settings | Estimate |
|---|---|---|
| Main board | 8 layers, 0.8 mm, round Ø39 mm, standard through-hole vias (0.15/0.25 mm, no microvias), POFV via-in-pad (mandatory), ENIG, black, 5 pieces | **$191 at JLCPCB (≈$153 with coupons)**, $529 at Sunkey (quotes of 2026-12-17) |
| Assembly of the main board | JLCPCB PCBA, 2 boards, both sides | ≈ $60–120. Every "extended" part type costs a loading fee of about $3, and this board has ≈30 of them. The FPGA, a 0.5 mm BGA, can't be soldered by hand |
| Parts for 2 assembled boards | bought through JLCPCB/LCSC with the assembly | ≈ $200–240 (≈ $100–120 a board; the FPGA alone ≈ $47) |
| Back flex | 2-layer flex, 0.12 mm, **black coverlay, white silkscreen**, a polyimide stiffener behind the fingers so the tail is **0.30 ± 0.03 mm thick at the fingers** (≈0.18 mm on the 0.12 mm flex; the Hirose FH34SRJ takes a 0.3 mm FPC), ENIG, 5 pieces | ≈ $25–45 |
| Back flex parts | MAXM86161A, MAX30208, 2 × ICS-43434 and 6 capacitors: hand-solderable except the LGA-10, so assembly is easier | ≈ $20 a set |

## Ordering the boards (JLCPCB)

**State (2026-12-19):** P127 is frozen (8 layers; a 6-layer route failed
twice) and the current zip (with the 0.12 mm antenna feed) is in the
JLCPCB cart as **Y3-14333003A, unpaid**. The display jumper is on the flex
order, so the panels' arrival no longer holds the main board. The one risk:
JLCPCB's 0.20 mm via-hole rule is not met (about 200 spots, 0.02–0.07 mm
short) and their review comes after payment; Sunkey accepts 0.13 mm.
**Board maker: JLCPCB (decided 2026-12-19).** The payment is yours
(STATUS A1). **Re-upload `P127/KUT1_P127_JLCPCB.zip` first:** it was rebuilt
on 2026-12-19 (silkscreen art moved off the parts; nothing else changed).

Quotes, 5 boards, 8 layers, 39 x 39 mm, 0.8 mm, matt black, ENIG, 0.15 mm filled vias:
| Fab | Price | Notes |
|---|---|---|
| JLCPCB (cart Y3-14333003A, unpaid) | **191.05 USD**, about **153** with the 30 + 8 USD coupons; 7-8 days | 0.20 mm rule: risk that their engineers bounce it after payment |
| Sunkey (QUO-04301-SK1753) | **528.92 USD** incl. DHL; 18 working days | accepts 0.13 mm hole to line; 100% prepayment; quote valid 7 days from 17 Dec |
| PCBWay | 591 USD (+27 shipping) | student programme: 50% off up to 200 USD credit (not worth it here) |
At 6 layers JLCPCB would be 135.35 USD (about 97 with coupons), but this placement does not route on 6 layers.

What is still open before ordering is `docs/watch1/STATUS.md`, "Open
items", A.

`python3 hw/watch1/kut1/dfm/p127_order.py` writes P127's BOM (JLCPCB's
columns plus the maker's part number, 55 lines) and placement file (153
parts, all on top); it stops if the two list different parts. C801/C802
(coil tuning) are left out for hand-soldering after the coil is measured.

Main board settings at JLCPCB:
- **8 layers, 0.8 mm**, 39 × 39 mm, FR4 TG155, 4/4 mil (as quoted:
  JLCPCB Y3-14333003A, Sunkey QUO-04301-SK1753);
- **via-in-pad, epoxy filled and capped (POFV)**, minimum via 0.15 /
  0.25 mm;
- ENIG, black mask, white silkscreen;
- assembly on **the top side only** (153 parts; the underside has only test and antenna pads).

Back flex settings:
- 2-layer flex, 0.12 mm, **black coverlay, white silkscreen**, ENIG;
- a polyimide stiffener on the tail (top layer, behind the fingers, which
  are on the bottom) bringing it to **0.30 ± 0.03 mm at the fingers**
  (≈0.18 mm of stiffener): the FPC thickness the Hirose FH34SRJ takes;
- tell them U702's two centre pads keep a via each (no filled vias on a
  2-layer flex).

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
5. **R106** does not exist on P127. The cell must have an NTC on J101.3; for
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
| Vibration motor | **Vybronics `VG0625002U`** (wire-lead version of `VG0625001U`: `Ø6.0 × 2.6 mm` coin LRA, **`0.55+ Grms`**, `260 Hz`, `0.7 Vrms`, **4.6× stronger** than the earlier 0.12 Grms `VG0415001W`), seated in A10's deepened `Ø6.7 × 2.9 mm` PEEK pocket at `(14, 0)` (`VG0625002U_proxy`, `0.47 mm` PEEK floor, `0.25 mm` clear of the cell) and wired to `J601`. Firmware (`esp32/src/haptics.c`) uses `w1_haptic_lra0625` (`0.7 Vrms`, `260 Hz`) | DigiKey (`VG0625002U` / `VG0625001U`) | ≈ $3.50 |
| Acoustic vent patches & thin mic gaskets | adhesive waterproof acoustic membrane, ePTFE (a small sheet to cut) + thin `0.15–0.25 mm` double-sided adhesive rings for sealing the two mic ports (keep 4 o'clock mic `U704` gasket ≤ `0.25 mm` for `0.50 mm` PCB clearance) | AliExpress or Amazon | ≈ $5 |
| Case screws (A10) | **4 × M1.6 × 4 mm low-head screws, A2 or A4 stainless** (head Ø2.76 × 0.65 mm, 4.00 mm under-head length, 4.65 mm overall in CAD; do **not** use 5 mm — they bottom out in the 3.80 mm blind Ti holes); buy 8 (spares for stripped heads). The board is held by the case's lip and the carrier pad, with no screws or spacers through it. The donor case's M1.2 screws and nylon spacers no longer apply. Plus one **FKM O-ring, 1.0 mm cross-section, about 41.1 mm ID, precision grade (±0.05)** per watch for the 1.40 × 0.77 mm gland (see the A10 README); buy several. | AliExpress / Amazon (M1.6 stainless screw assortment), O-ring from an O-ring shop | ≈ $3–6 |
| Carrier ring pads & crown washer (A10) | **2 × compliant carrier pads (`pad0/1`)** per watch: `0.20 mm` thin silicone or PORON sheet, cut to `cnc/a10/pad0.step` (two identical 14.2 × 37.8 mm arc strips, 0.74 mm radial width), seated on top of the CNC-machined PEEK/POM split carrier ring (`carrier0.step` × 2, included in `cnc/a10/QUOTE_REQUEST.md`). Plus **1 × crown thrust washer** (`washer.step`: OD 2.56 × ID 1.68 × 0.20 mm, PTFE/nylon) between the crown and mid-case | AliExpress / Amazon (0.2 mm silicone/PORON sheet, M1.6 PTFE/nylon washers) | ≈ $3–5 |
| Anodising kit | **0–30 V DC bench power supply** (≥1 A), baking soda or trisodium phosphate, titanium wire for hanging, a titanium or stainless sheet as cathode, a glass or plastic tub, Scotch-Brite, isopropyl alcohol, nitrile gloves; **a Gr5 scrap** to find the bronze-gold voltage | AliExpress / Amazon; titanium wire and scrap from eBay or AliExpress | ≈ €40–55 |
| Thread anti-seize | a small tube of copper-free anti-seize (or Tef-Gel) for the stainless M1.6 screws in the titanium mid-case | Amazon / hardware shop | ≈ €8 |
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
