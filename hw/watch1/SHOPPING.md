# KUT-1: shopping list and parts pass (updated 2026-12-29: board P131, case A10)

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
| Charger's TS/MR, case button | the button on the charger's TS/MR and the expander | **no R106 on P131; the cell must bring an NTC to J101.3; button on the expander only, 100 kΩ pull-up** | P131 has no R106 footprint. With a cell that has no NTC, set `CONFIG_W1_CHG_NO_NTC` (TS_EN off, bench use only) or solder 10 kΩ from J101.3 to GND; BQ25180 refuses to charge with TS/MR open | ≈ $0 |
| Charging pins | exposed external charging pins + PESD5V0S1BL ESD diode | **removed (pin-free Qi inductive charging)** | A10-R2 has no exposed charging pins (`J102` and `D101` removed from P131, avoiding 5 V clamp leakage on `BQ51003` `VCHG`) | ≈ −$0.05 |
| Back-flex socket (J603) | Amphenol F32Q-1A7H1-11012 (2.0 mm tall) | **Hirose FH34SRJ-12S-0.5SH(50)** (`LCSC C424659`) | 1.0 mm tall, dual-contact back-flip, 8.0 × 3.8 mm; 16,800+ in stock at LCSC | ≈ $0.21 |
| Case metal and back (A10-R2) | 316L stainless / black POM, then CuSn8 bronze | **Titanium Gr5** mid-case, crown and `M1.6 × 0.35` axle, whose visible head carries the `OQ` rune (`anodised bronze-gold by us`) + bronze bushing; **tan PEEK** caseback, 5-segment carrier, and `sound_cover.step` | Bronze look at titanium's weight, positive `M1.6 × 0.35` blind thread, plastic back keeps Qi coil and antenna working | PCBWay, see `cnc/a10/QUOTE_REQUEST.md` |
| Case screws (A10-R2) | donor case's M1.2 screws | **4 × M1.6 × 4 mm, titanium (Gr5 or Gr2), low head** (head Ø2.76 × 0.65, 4.00 mm under-head shaft) | The A10-R2 caseback screws into 3.90 mm blind tapped holes in the Ti mid-case (use copper-free anti-seize every time); PCB takes no screws | ≈ $2–4 for a pack |
| Crown sensor (U603) and crown magnet (A10-R2) | U603 not fitted; magnet not listed | **TI TMAG5273A1QDBVR** fitted (`P131` BOM/CPL) + **NdFeB N52 ring, OD 4.9 × ID 2.84 × 0.82 mm, DIAMETRICALLY magnetised** (`cnc/a10/a10.py` `magnet`) | Without U603 the crown turns but nothing reads it. The ring must be magnetised across its diameter; read through the 0.50 mm solid Ti interior wall | ≈ $1 + magnet sample |

**Kept as they are:**

| Part | Why it stays |
|---|---|
| ICS-43434 microphones | Already a good I2S part (65 dB SNR) for about $2 |
| MAX98357A amplifier | Plenty for a 0.7 W speaker |
| MAXM86161A heart rate | The current module, single supply |
| MAX30208 skin temperature | ±0.1 °C; there's no better small part |
| Everything else | Each was chosen for fit and power in the earlier passes |

## Boards (made by a factory)

Main board **P131**: Gerbers `hw/watch1/kut1/dfm/P131/KUT1_P131_JLCPCB.zip`, BOM and placement `kut1/dfm/P131/order/` (`kut1/dfm/order.py`
remakes them). Back flex: `kut1/flex/order/`, ordered with the display cable and the antenna once the displays are here (after 10 January).
Settings and checks before paying: "Ordering the boards", below. Open points and risks: `docs/watch1/STATUS.md` A1 to A5.

| Item | Settings | Estimate |
|---|---|---|
| Main board | 8 layers, **1.0 mm (since 2026-12-30)**, round Ø39 mm, standard through-hole vias (0.10/0.25 mm, no microvias), POFV via-in-pad (mandatory), ENIG, black, 5 pieces | **$191 at JLCPCB (≈$153 with coupons)**, $529 at Sunkey (quotes of 2026-12-17 for the 0.8 mm version; 1.0 mm with 0.10 mm holes: see the site) |
| Assembly of the main board | JLCPCB PCBA, 2 boards (their minimum), top side only | ≈ $100–130. 53 of the 55 part types are "extended" and cost a loading fee each (2026-12-29). The FPGA, a 0.5 mm BGA, can't be soldered by hand |
| Parts for 2 assembled boards | bought through JLCPCB/LCSC with the assembly | **≈ $236** (JLCPCB prices of 2026-12-29 with their spare quantities; FPGA $45.26, PSRAM $19.85, NAND $13.25 each; J501 comes from us) |
| Back flex | 2-layer flex, 0.12 mm, **black coverlay, white silkscreen**, a polyimide stiffener behind the fingers so the tail is **0.30 ± 0.03 mm thick at the fingers** (≈0.18 mm on the 0.12 mm flex; the Hirose FH34SRJ takes a 0.3 mm FPC), ENIG, 5 pieces | ≈ $25–45 |
| Back flex parts | MAXM86161A, MAX30208, 2 × ICS-43434 and 6 capacitors: hand-solderable except the LGA-10, so assembly is easier | ≈ $30 a set (MAXM86161A alone $18.40) |

## Ordering the boards (JLCPCB)

**State (2026-12-29): do not order yet.** It waits for an outside review of the board. Then upload
`P131/KUT1_P131_JLCPCB.zip` and `P131/order/watch1-{bom,cpl}.csv`, and make sure no older zip is left in the cart.

`C801/C802/C814/C815` (coil tuning) are left out of the BOM for hand-soldering after the coil is measured in the case (BQ51003 datasheet, 9.2.1.2.2).
- `C801/C814/C815`, in series with the coil: 141 nF together for 18 µH at 100 kHz. Buy **47 nF 50 V X7R 0603** (`C107093`; C0G does not exist in
  this size at JLCPCB) and a few smaller values (4.7, 10, 22 nF) to tune with.
- `C802`, across the receiver: about **1.4 nF** for 1 MHz. Buy 1.0, 1.5 and 2.2 nF, 50 V **C0G** 0603.

Main board settings at JLCPCB:
- **8 layers, 0.8 mm**, 39 × 39 mm, FR4 TG155, 4/4 mil;
- **via-in-pad, epoxy filled and capped (POFV)**, minimum via 0.10 / 0.25 mm,
  55 places are 0.151-0.195 mm from a hole to copper, under their 0.20 mm: they refused that once (24 December). They review only after the
  order; if they ask for 1.0 mm board and 0.10 mm drills, see STATUS A1; select **"Confirm Production File"** on the order;
- ENIG, matte black mask, white silkscreen;
- assembly on **the top side only** (the underside has only test and coax pads).

Back flex settings (A10-R2):
- 2-layer flex, 0.12 mm, **black coverlay, white silkscreen**, ENIG;
- polyimide stiffeners per `kut1/flex/order/stiffener_spec.txt`: `0.20 mm` PI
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
- **AE201** is only a pad: the antenna's coax is soldered to it by hand.
- Checked and **not** usable: Epson X1A000141000600 (2 700 at LCSC) is an
  FC-135R, 3.2 x 1.5 mm with 6 pF, too big for the crystal's pads.
The charger (BQ25180), the 1.8 V buck (TPS62840 WCSP-6), the bus switch
(SN74CB3Q3245), the load switch (TPS22916CYFPR), the 32 kHz
crystal (SJK 7RC32768F09UC, with 15 pF caps) and the 25 MHz
oscillator (SiT8008BC-73-33E) were changed to parts LCSC
stocks; the NAND is a 512 MB Winbond W25N04KV.

**Stock at JLCPCB on 2026-12-29:** PSRAM 0 (global sourcing); 25 MHz oscillator 106, crystal 109, TPS62841 179, BMM150 200 (sold from 7 pieces),
BQ51003 334, FPGA 448, ESP32 474; for the flex MAXM86161 2 (old part: buy the A version at Mouser or DigiKey) and MAX30208 64. The rest is plentiful.
`R101/R615` moved to FH `RC-01W3652FT` (`C320869`): 38 of the old one were left.

Check before paying:
1. **Rotations** in JLCPCB's placement preview. The placement files carry JLCPCB's own angles since 2026-12-29 (`kut1/dfm/jlc_rot.py` lays
   LCSC's footprint of every part on our pads; with KiCad's angles 15 chips would have shown up turned). Look at pin 1 of each chip all the same,
   above all the BGAs (U301, U401), the chip-scale parts (U101, U104, U106, U801), the ESP32 (U201) and the connectors (J501, J603).
2. **Part numbers to confirm by hand:** that the matcher picked LCSC
   C17661849 for the oscillator (SIT8008BC-73-33E-25.000000) and C54221337
   for the crystal (7RC32768F09UC).
3. **The display's FPC:** contact 1 is on the 3 o'clock side on the display and on the board (maker's drawing, 2026-12-29); a straight folded
   cable is right. LCSC counts this socket's contacts from the other end: the pads are the same, only the names run backwards.
4. **POFV** is on for the main board (never open or tented vias in pads),
   and the flex's finger thickness reads 0.30 mm.
5. **R106** does not exist on P131. The cell must have an NTC on J101.3; for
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
| Side button switch | **Not needed for A10** (the crown turns and presses, touch does the rest). J103 can take a bench switch for testing; the B3U-3000P listed before was for the donor case | — | — |
| Vibration motor | **Vybronics `VG0625002U`** (`Ø6.0 × 2.6 mm` coin LRA, **`0.55+ Grms`**, `260 Hz`, `0.7 Vrms`), seated in A10-R2's `Ø6.7 × 2.9 mm` PEEK pocket at **`(-9.5, -12.0)`** (`0.70 mm` PEEK floor, `0.72 mm` clear of cell, `~29 mm` from `U603` & `~26 mm` from `U606`) and wired to `J601`. Firmware (`esp32/src/haptics.c`) uses `w1_haptic_lra0625` (`0.7 Vrms`, `260 Hz`) | DigiKey (`VG0625002U` / `VG0625001U`) | ≈ $3.50 |
| Acoustic vent patches & gaskets | Adhesive waterproof ePTFE acoustic membrane + **ported C-shaped `0.5 mm` Poron speaker gasket** (compressed to `0.25 mm`, open toward the front acoustic duct) + thin `0.15–0.25 mm` double-sided adhesive mic rings (`Ø0.76 mm` ID matching `0.75 mm` flex port) + **opaque optical isolation mask** (`0.25 mm` black foam/silicone baffle between `U701` LED and photodiode) | AliExpress / DigiKey | ≈ $8 |
| Thermal pad (`U702` skin temp) | **1.0 mm compressible silicone thermal pad** (`≥ 3 W/m·K`, compressed to `0.74 mm` in A10-R2, `2.0 × 2.0 mm` square) bridging `U702` (`MAX30208`) to the rear sapphire window | DigiKey / AliExpress | ≈ $3 |
| Qi charging dock | **First try a bought watch charger with a small coil on the bench (not tested, may refuse).** Otherwise: **Würth `760308101104`** transmitter coil (Ø20.5 × 2.8 mm, 6.5 µH, 0.125 Ω, 2.5 A; DigiKey `732-9677-ND`, over 1,000 in stock) + a **5 V Qi transmitter board of type A11** (made for a 6.3 µH coil with 400 nF; its own coil is taken off and the Würth one soldered on; choose one whose foreign-object limit can be adjusted) + 3D-printed or CNC `cradle.step` (pocket Ø21.5 for this coil). **A normal phone pad will not charge the watch:** its Ø44 coil gives the Ø10 receiver 1.1 V at the first ping and 2.7 V are needed (calculated 2026-12-29); the Würth coil gives 4.1–4.9 V. Try it with the receiver before the case is closed | DigiKey + AliExpress | ≈ $20–25 |
| Case screws & O-ring (A10-R2) | **4 × M1.6 × 4 mm low-head screws, titanium (Gr5 or Gr2; visible on the back, so no steel: user rule 2026-12-22)** (head Ø2.76 × 0.65 mm, 4.00 mm under-head length; do **not** use 5 mm — they bottom out in the 3.90 mm blind Ti holes); buy 8. Plus **1 × FKM O-ring, 1.0 mm cross-section, ~41.1 mm ID, precision grade (±0.05)** per watch for the `1.40 × 0.77 mm` gland | AliExpress / Amazon + O-ring shop | ≈ $3–6 |
| Carrier ring pads, crown bushing & washer (A10-R2) | **5 × compliant carrier pads (`pad0..4`)** cut from `0.20 mm` silicone/PORON sheet (on top of the 5-segment CNC PEEK carrier ring `carrier0..4` + CNC PEEK `sound_cover.step` in `QUOTE_REQUEST.md`). Plus **1 × bronze crown bushing** (`OD 2.18 × ID 1.64 × L 1.74 mm`, `0.27 mm` wall) + **1 × crown spring washer** for the pressable crown (wave or cone, bronze or beryllium copper foil `0.05-0.08 mm`, **not steel**: the sensor sees it; ID ≥ 1.68, OD ≤ 3.4, `0.32 mm` high free, `0.10 mm` pressed; buy or cut 3-4) + **1 × flat washer as fallback** (`OD 2.56 × ID 1.68 × 0.20 mm`, PTFE; then the crown only turns) | AliExpress / McMaster / Misumi | ≈ $5 |
| Anodising kit | **0–30 V DC bench power supply** (≥1 A), baking soda or trisodium phosphate, titanium wire for hanging, a titanium or stainless sheet as cathode, a glass or plastic tub, Scotch-Brite, isopropyl alcohol, nitrile gloves; **a Gr5 scrap** to find the bronze-gold voltage | AliExpress / Amazon; titanium wire and scrap from eBay or AliExpress | ≈ €40–55 |
| Thread anti-seize | a small tube of copper-free anti-seize (or Tef-Gel) for the titanium M1.6 screws in the titanium mid-case (Ti on Ti galls: use it every time) | Amazon / hardware shop | ≈ €8 |
| Insulation tape | **Thin `0.05 mm` Kapton (polyimide) tape** — one strip across the conductive back foil of the bare `-01C` AMOLED, over the tall parts under it (`L101`, the PSRAM, U603: 0.05–0.30 mm gaps) | AliExpress / Amazon | ≈ $2 |

## Cost

Main boards (5 bare, 2 assembled, with parts) about $490-560, back flex with display cable and antenna about $100, the parts under "Bought
separately" about $100, plus the case and 22 % import VAT. Estimates of 2026-12-29.
