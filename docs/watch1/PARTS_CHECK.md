# Watch 1 parts and case check (12 Nov 2026)

> **Historical (written 2026-11/12 for the earlier design: EVE PL471822GH 240 mAh cell, BQ25120A charger, 6 layers, Zeblaze donor case).** The current design is board P127 (8 layers) in the CNC case A10, BQ25180 charger, round Ø35 cell: see `docs/watch1/STATUS.md` ("The design") and `hw/watch1/SHOPPING.md`.

Every planned part was looked up for its size and a single-unit price. Prices
are distributor snapshots (mostly LCSC and DigiKey, one-piece quantities)
and move often; heights come from datasheets where found. "Est." marks a
value that is not from a datasheet or a price page.

## Findings that change the design

1. **The display is wider than planned.** Bare 1.43″ 466 × 466 panels with
   on-cell touch and no cover glass (for example Tailor Pixels TOH143XRT-01C)
   are 39.15 × 39.23 mm and 0.52–0.82 mm thick. Modules with their own
   cover glass are ≈ 41.5–42 mm square or Ø43 mm and 2.3–2.5 mm thick. The
   plan assumed ≈ 37.8 mm, so **the panel does not fit the Tandorio case's
   ≈ 38.4 mm dial seat**. Use a bare on-cell panel under the watch crystal
   and a case whose seat is at least ≈ 39.5 mm. Confirm the outline shape
   (round-cut or with a driver ledge) on the seller's drawing.
2. **The FPGA costs ≈ $47**, not $15–25: LCSC C45617374, GW5A-LV25MG121NC1/I0,
   $46.88 at one piece. The PSRAM is ≈ $12 at LCSC (≈ $6.6 at Mouser).
   These two make up most of the board's cost.
3. **Off-the-shelf round cells exist.** LiPol LPR303535 (Ø35 × 3.0–3.2 mm,
   225 mAh) and LPR323535 (Ø35 × 3.2 mm, 305 mAh) fit the round space
   without a custom order: roughly two to two-and-a-half times the
   20 × 25 mm cell.
4. **The vibration motor moves under the battery,** beside the Qi coil. A
   Ø35 cell leaves no room at its side. The back layer then holds the Qi
   coil (Ø20 × 0.6 mm), the heart-rate module in the coil's centre, and
   the Ø8 × 2.5 mm LRA in the ring outside the coil. That layer is set by
   the LRA (2.5 mm), so the case must be deeper than the Tandorio.
5. **The BMI270 is marked "not recommended for new designs" at LCSC.** ST's
   LSM6DSO or LSM6DSV16X (pedometer built in, ≈ 2.5 × 3 × 0.83 mm) are
   drop-in alternatives, and an ST part is a nice talking point with ST.
6. **The ESP32-S3-PICO-1 is 0.96 mm tall nominal, 1.06 mm max,** a little
   over the 1.0 mm component budget. The stack below uses 1.1 mm.

## Parts

| Job | Part | Size (mm) | ≈ USD, 1 pc | Source / note |
|---|---|---|---|---|
| FPGA | Gowin GW5A-LV25MG121NC1/I0 | 6 × 6, 0.5 pitch, height TBC (UG985) | 47 | LCSC C45617374 |
| Always-on MCU | ESP32-S3-PICO-1-N8R8 | 7 × 7 × 0.96 (1.06 max) | 4–6 est. | Espressif datasheet; price not found for N8R8 |
| RAM 64 MB | AP Memory APS512XXN-OBR-BG (OPI) | 6 × 8 BGA-24 | 12 (LCSC) / 6.6 (Mouser) | LCSC C19171082 |
| Storage 512 MB | Winbond W25N04KVZEIR (3.3 V; was the XTX XT26G08DWSIGA, $40) | 8 × 6 WSON-8 | ≈ 15 | LCSC C6750381 |
| Steps, tilt | Bosch BMI270, or ST LSM6DSO / LSM6DSV16X | 2.5 × 3.0 × 0.83 | 1.3–6 | BMI270 LCSC C2836813 (not for new designs) |
| Crown | TI TMAG5273 | 2.9 × 1.6 (SOT-23) | 0.6–1.0 | LCSC C3715882 |
| Haptics driver | TI DRV2605L | 3 × 3 (MSOP-10) | 1–2 est. | LCSC C425927 |
| Vibration motor | 6 × 2.5 mm coin LRA (INEED LRA0625 class, Vybronics VG0625002U / 001U), 2026-12-07: the Ø8 one finds no room in the case | Ø6 × 2.6 | 4–5 | DigiKey VG0625001U US$3.41 (854 in stock, 2026-12-07) |
| Charger + rails | TI BQ25120A | 2.5 × 2.5 WCSP | 4 | LCSC C2861317 |
| Qi receiver IC | TI BQ51003 | 1.9 × 3.0 DSBGA | 1.7 | LCSC C134093 |
| Qi coil | TDK WR202020-18M8-G | Ø20 × 0.6 | 3 | DigiKey (€2.89) |
| Fuel gauge | MAX17048 | 2 × 2 | 1.2 | LCSC C2682616 |
| GPIO expander | TI TCA6416A | 3 × 3 QFN | 1–2 est. | price not found |
| Bus switch, load switch, buck, LDO | SN74CBTLV3245A, TPS22916, TPS6284x | small | 3–5 est. | |
| Crystals, FPC connector, antenna, ≈150 passives | | | 4–6 est. | |
| **Biometrics:** heart rate, SpO2 | Analog Devices MAXM86161 | 2.9 × 4.3 × 1.4 | 10.4 | DigiKey (US$, qty 1) |
| **Biometrics:** skin temperature | Analog Devices MAX30208 | 2 × 2 LGA | 3.7 | DigiKey / LCSC C2874216 |
| Compass (fitted, rev 1.31) | Bosch BMM150 | 1.6 × 1.6 | 1–2 est. | |
| Display | 1.43″ 466 × 466 AMOLED, CO5300, on-cell touch (CST820). Quoted: TOH143XRT-01CG2 with bonded 0.7 mm cover glass; the bare TOH143XRT-01C if sold | 40.48 × 41 × 1.58 with cover glass (panel 39.15 × 39.23) | 12 per sample + 38 shipping to Italy (quote 2026-11-13) | Tailor Pixels |
| Battery | EVE PL471822GH (Amazfit GTS 2 / 2E cell), 3.85 V LiHV (4.4 V), 240 mAh, PCM and flex tab (rev 1.31; LPHV451820 dropped: USD 290 for five) | 23.4 × 17.5 × 4.6 (shops; TBC in hand) | ≈ 9–10 € | AliExpress (EOBATACC, TWD Original Battery store) |
| Speaker amplifier (rev 1.12) | Analog Devices MAX98357A, I2S class D | 1.35 × 1.44 WLP or 3 × 3 TQFN | 1–2 est. | |
| Microphones × 2 (rev 1.20) | TDK InvenSense ICS-43434, I2S MEMS | 3.5 × 2.65 × 0.98 each | 4–6 est. for two | bottom port, one at each of the case's two mic holes |
| Speaker | A new one the size of the Zeblaze's, behind its grille (2026-12-05: the old one is replaced) | to measure once out | 1–2 est. | |

**Board parts, one board, with biometrics: ≈ $110–120** (≈ $95 without).
The FPGA and PSRAM alone are ≈ $60.

## Stack with the round cell and biometrics

| Layer | mm |
|---|---|
| Bare AMOLED with on-cell touch (under the crystal) | 0.8 (1.58 for the quoted -01CG2 with cover glass) |
| Air gap | 0.3 |
| Top-side components (ESP32-S3-PICO-1 up to 1.06) | 1.1 |
| PCB, 6 layers | 0.8 |
| Battery Ø35 × 3.2 | 3.2 |
| Back layer: Qi coil 0.6 with PPG (1.4) inside it and the LRA (2.5) beside it | 2.5 |
| Gaps, adhesive | 0.2 |
| **Inside depth needed (crystal underside to caseback glass)** | **≈ 8.9** |
| Inside diameter needed at the display (bare panel + clearance) | ≥ 39.5 |
| Clear opening over the active area | ≥ 36.6 |

With the 3.0 mm cell: ≈ 8.7 mm. Without biometrics nothing changes, since
the LRA sets the back layer either way.

## Case options (real cases only)

Requirements from the stack: inner diameter at the display ≥ 39.5 mm,
clear opening ≥ 36.6 mm, inside depth ≈ 8.7–8.9 mm, and a glass or plastic
back (Qi charging and the heart-rate light pass through it).

| Option | Display fit | Depth | Charging, sensors | ≈ USD | Risks |
|---|---|---|---|---|---|
| **A. Budget 1.43″ AMOLED smartwatch as the donor case** (stainless or zinc-alloy versions on Amazon / AliExpress; for example listings with a Sifli SF32LB56x chip) | Built for this exact panel size | Built for a panel, board and ≈ 300–400 mAh cell | Back sensor window, charging contacts and buttons already there | 30–45 | Internal sizes unknown until opened; build quality varies. These watches often drive the panel over QSPI, so their panel may even work with our GFX engine (check the driver chip once opened) |
| **B. Classic pilot case for the ETA 6497 / ST3600 pocket movement**, 44–47 mm steel, sapphire front, often an exhibition (glass) back | Listings disagree: 44 mm cases take 38.3–39 mm dials (borderline), 47 mm cases 37–41 mm dials | 44 mm cases are 11–14.5 mm thick; 47 mm ≈ 12 mm+ | Glass back works for Qi and the heart-rate sensor; no buttons | 30–70 | Must get the bore and inside depth from the seller in writing; 47 mm is a big watch |
| **C. Branded smartwatch as the donor** (Huawei Watch GT 3 46 mm, Amazfit GTR 4, Xiaomi Watch S1 Active: all 1.43″ 466 × 466) | Built for this panel size | Built for it (GTR 4 has a ≈ 475 mAh cell) | Sensor window and charger in the back cover; GT 3 back covers sell for ≈ $15–17 | 40–90 used or broken | Display glued to the glass and most likely MIPI (not usable with our QSPI engine); frames are not sold separately; harder to open |
| Tandorio 43 mm pilot (38 mm dial) | No: ≈ 38.4 mm seat | ≈ 7.2 mm est. | Glass back | 51 | Don't buy |

**Recommendation: A first.** It is the cheapest real case, it is made for
this display, and it brings the back window, charging contacts and buttons
with it. Buy one, open it, measure it, and lay the round board out to its
inside. Keep B as the classic-watch alternative if you can get the seller
to confirm a bore of at least 39.5 mm and about 9 mm of inside depth.

### Sapphire 46 mm cases for the ETA 6497: the best match (listing specs, unverified)

46 mm cases for the 6497 come with 40–41.6 mm dial seats: ≈ 1 mm more
than our 39.15–39.23 mm panel needs, so the fit no longer depends on the
panel's outline shape.

| Listing | Listed specs | Confirm |
|---|---|---|
| **Parnis 46 mm sapphire case for ST3600/3620/6497/6498** (parniswatch.com) | 46 mm (no crown) × 14 mm, sapphire crystal | Dial seat (40–41.6 mm per a similar listing), back type, inside depth, lug width |
| eBay "46.4mm sapphire watch case Unitas ETA 6497 6498, screws and crown included" (item 154510967580) | 46.4 mm, sapphire | Thickness, back, dial seat |
| eBay "46mm watch case fit 6498 6497 hand winding movement, clear case back" (item 353324387206) | 46 mm, clear back | Crystal material (sapphire?), thickness, dial seat |
| eBay "46MM stainless steel polished watch case fit ETA 6497 6498" (item 303561839861) | 46 mm | Everything |

Depth: a 14 mm case gives an estimated 8–9 mm inside, borderline for the
8.7–8.9 mm stack. If the seller says ≈ 8 mm, use a 2.5–3.0 mm cell or move
the LRA off the back layer.

### Pilot-case candidates to check (listing specs, unverified)

The ETA 6497 dial is ≈ 38.8 mm, so these cases are made for 38.1–39.5 mm
dials, against our 39.15–39.23 mm panel: tight even in the best case.

| Listing | Ø | Thickness | Dial fit | Back | Verdict |
|---|---|---|---|---|---|
| Magconn "47mm carve pattern 604" (magconn.com) | 47 | 15 | 38.8–39.5 | carved pattern: probably solid steel | Best dial fit; ask whether a glass back exists |
| MLKOSS 47 mm, Amazon B0H741XFKB | 47 | 15 | not stated | not stated | Ask dial seat and back |
| eBay 47 mm case / case kit for 6497 (items 295185962352, 384823174784) | 47 | not stated | not stated | one lists a flat mineral-glass back | Ask all |
| Newegg 47 mm for 6497 (2S7-07JP-0SGP7) | 47 | 17.5 | not stated | not stated | Deepest; ask dial seat |
| Parnis bare 47 mm case (eBay, parnistime) | 47 | 15 | 38.5–38.9 | not stated | Dial seat likely too small |
| NATEFEMIN / ZHENSIW 44 mm (Amazon) | 44 | ≈ 11 | 38.5–39.0 | screw-in solid | Too thin, no glass back |
| lindawang 44 mm (Amazon B09X6RSFMD) | 44 | 12.2 | 38.3–39.0 | not stated | Too thin |

## Rough total for revision 1 (one assembled board, with biometrics)

| Item | ≈ USD |
|---|---|
| Board parts | 110–120 |
| Display panel | 15–35 |
| Battery, LRA, Qi coil | 15–25 |
| 6-layer PCB + small flex | 30–60 |
| Assembly (one board, PCBWay) | 40–80 |
| Shipping, customs, VAT | 30–50 |
| Case (donor smartwatch or pilot case) | 30–70 |
| **Total** | **≈ 270–440** |

Without biometrics ≈ $15–20 less. A sponsorship or university assembly
brings it back under $300; the FPGA price sets the floor.

## Sources

- FPGA: https://www.lcsc.com/product-detail/C45617374.html
- ESP32-S3-PICO-1 datasheet: https://documentation.espressif.com/esp32-s3-pico-1_datasheet_en.html
- PSRAM: https://www.lcsc.com/product-detail/C19171082.html, https://www.findchips.com/search/APS512
- NAND: https://lcsc.com/product-detail/NAND-FLASH_XTX-XT26G08DWSIGA_C41408409.html
- BMI270: https://jlcpcb.com/partdetail/BMI270/C2836813
- TMAG5273: https://www.lcsc.com/product-image/C3715882.html
- DRV2605L: https://www.lcsc.com/product-detail/C425927.html
- BQ25120A: https://www.lcsc.com/product-image/C2861317.html
- BQ51003: https://www.lcsc.com/product-image/C134093.html
- MAX17048: https://www.lcsc.com/product-image/C2682616.html
- MAXM86161: https://www.digikey.com.br/en/products/detail/analog-devices-inc-maxim-integrated/MAXM86161EFD-T/11484753
- MAX30208: https://www.lcsc.com/product-detail/C2874216.html
- LRA: https://www.digikey.my/en/products/detail/ineed-motor/LRA0825BC-0167F/21840080, https://leader-w.com/lra-linear-resonant-actuator.html
- Qi coil: https://www.digikey.es/en/products/detail/tdk/WR202020-18M8-G/8019503
- Display panels: https://tailorpixels.com/product/1-43-inch-amoled-display-on-cell-touch-466x466-mipi-qspi/, https://ifan-display.com/product/1-43-inches-circle-touch-screen-am-oled-assembly-466x466/
- Round cells: https://www.lipobattery.us/round-lipo-battery-lpr303535-3-7v-225mah-0-83wh-with-protection-circuit-and-wires-50mm/, https://www.lipobattery.us/round-lithium-polymer-battery/
- 6497 cases: https://www.amazon.com/Sapphire-Compatible-ETA6497-ST3600-Movement/dp/B09X6RSFMD, https://www.ebay.com/itm/305896258073
- Budget 1.43″ AMOLED smartwatches: https://www.amazon.com/watch1-43-inch-high-definition-smartwatches-exercise-pedometer/dp/B0DFH8M71X, https://staranb.en.made-in-china.com/product/zErYRctlmuUq/China-2024-Luxury-Water-Proof-Smartwatch-with-Stainless-Steel-Amoled-Screen-Bt-Calling-Round-Dial.html
- 1.43″ smartwatch models: https://www.cashify.in/compare-smartwatches/amazfit-gtr-4-vs-huawei-watch-gt-3-vs-huawei-watch-gt-3-46mm
- Huawei GT 3 back cover: https://www.ebay.de/itm/135020356032; opening guide: https://www.ifixit.com/Guide/How+to+open+the+Huawei+Watch+GT+3+(46mm)+for+Repairs/150198
- 47 mm 6497 cases: https://www.aliexpress.com/w/wholesale-47mm-watch-case.html

## Smartwatch donor case: Zeblaze GTR 3 Pro (2026-11-13)

A smartwatch case solves the double-glass problem: the display module's own
cover glass is the front, with no case crystal above it.

| | |
|---|---|
| Case | 316L stainless steel, 45 mm, 10.7 mm thick, 22 mm lugs, IP68, Gorilla Glass front |
| Display | 1.43″ 466 × 466 AMOLED |
| Price | €27.99 with VAT (Tradeinn, EU) |
| Same inside | FCC ID 2BCLF-ZEBLAZE218: the GTR 3 Pro, Stratos 3, Ares 3 Pro, Btalk 2 Lite and Vibe 7 Pro share one board and layout (Zeblaze model letter, 2023-08-28) |

**Inside, from the FCC internal photos** (estimates from the photos' rulers):
- Battery 552024 (5.5 × 20 × 24 mm, 260 mAh) beside a ≈20 × 10 mm board,
  not stacked. The cavity under the display is at least 5.5 mm deep.
- Inner diameter ≈38 mm.
- The plastic back shell holds two magnetic charging pins, the heart-rate
  window, a coin motor, a speaker, the antenna and screw bosses.

**Our board against it:**
- **Area.** Our parts need ≈640 mm² on one side, ≈800 mm² with routing.
  - Side by side with a cell, as Zeblaze does it, leaves ≈650 mm². Too
    tight unless parts go on both sides.
  - Stacked, as planned, gives a Ø36 board of ≈1000 mm². That fits.
- **Depth.** PCB 0.8 + top parts 1.1 + Ø35 × 3.2 cell = 5.1 mm, inside the
  ≥5.5 mm cavity. The display module with its cover glass is the front.
  The ≈305 mAh round cell holds more than Zeblaze's 260 mAh.
- **Back shell.** Qi goes. Charging uses the case's magnetic pins, and the
  motor and PPG sit in the back shell's recesses.

**Measured on the real one (2026-11-19, digital caliper, closed case):**
- **Overall thickness 11.1 mm** from the screen to the flat of the back,
  **11.6 mm** to the sensor bump. Zeblaze lists 10.7 mm; the difference
  is most likely the knurled bezel's raised rim, which the listing leaves
  out.
- **Front diameter 43.17 mm** across the outside of the bezel (listed:
  45 mm, most likely with the button or lugs).
- **What that leaves for us (estimate until the case is opened):** the
  front is the display module with its glass (ours: 1.58 mm), the back is
  the plastic shell's wall (≈1–1.5 mm). That leaves ≈8–8.5 mm between the
  display's back and the shell's inside, against the 5.6 mm our stack
  needs there (gap 0.3, top parts 1.1, PCB 0.8, Ø35 × 3.2 cell, gaps 0.2),
  so ≈2.5 mm to spare. The motor and PPG still go in the back shell's
  recesses, the 0.5 mm bump giving the PPG its window.

**Still to measure on a real one** (opened):
- the real cavity depth, from the display's seat to the inside face of the
  back shell, and the shell's wall thickness;
- the inner diameter;
- whether the screw bosses intrude where the round cell would sit;
- the display opening for the 40.48 × 41 mm module;
- the antenna path.

**Measured opened (2026-11-24, digital caliper).** Opening it broke the
Zeblaze display, so its panel is not reusable (the plan never used it).
- **Its display module: Ø42.5 mm, 3.1 mm thick** with its glass, round;
  the flex is marked C143C1307-A (a 1.43″ panel).
- **The steel ring the module sits on: Ø40.6 mm outside** (41.8 mm lower
  down the case).
- **Depth from where the module sits to the back shell's inside: 8–10 mm**,
  depending on the spot.

**What that means for us:**
- **Depth fits with room to spare.** Below the display our stack needs
  5.6 mm (gap, top parts, PCB, Ø35 × 3.2 cell, gaps); the case gives 8–10.
  Our module is 1.58 mm against Zeblaze's 3.1, so it needs ≈1.5 mm of
  spacer (foam tape or a printed ring) to sit flush with the bezel.
- **The opening is bigger than our module.** 42.5 mm round against
  40.48 × 41 mm leaves ≈0.75–1 mm a side: fill it with a printed ring, or
  put the bare panel under a Ø42.5 round cover glass cut to the opening.
- Still open: whether the screw bosses intrude where the Ø35 cell would
  sit, and the antenna path.

**Measured stripped (2026-12-06, caliper and photo).**
- **Speaker box: 4 mm tall** from the shell floor, at 9 o'clock (x −19 to
  −8.3, y −8.4 to 3.6).
- **Charging pins and magnets: 4.5 mm tall**, 3.5 mm in from the wall
  (about 16.5 mm from the centre), at 6 o'clock.
- **Inside diameter where the board sits: about 40 mm** (the board is 36).

**What that means: the Ø35 × 3.2 mm round cell does not fit.** It would
cover both the speaker box and the pins, so it would rest 4.5 mm up, and
the stack from the floor becomes 4.5 + 3.2 + 0.2 + 1.0 (the board's
battery-side parts) + 0.8 + 1.1 + 0.3 = 11.1 mm against 8–10. The board
itself clears them: its battery-side parts end 4.8–6.8 mm above the floor
(depth 8–10 less 0.3 + 1.1 + 0.8 + 1.0), above the 4.5 mm pins, by only
0.3 mm where the depth is 8. A flat cell that misses the speaker box,
the pins, the screw bosses and the mic ports is at most about 18 × 26 mm
(or 15 × 29), about 4.3–6.3 mm thick before margins: roughly 150–200 mAh
in place of 305 (fit search 2026-12-06; the coin motor's pocket was not
modelled).

**Stripped (2026-12-05).** The case is empty: board, 552024 cell (drained
before opening), coin motor and display module out. The back shell's own
heart-rate module (the square metal plate) and the speaker lost their
wires on the way out. Neither matters for the plan: the heart rate is our
MAXM86161, and the speaker is replaced by a new one of the same size
(the user's choice), measured once the old one is out of the shell. The two
magnetic charging pins stay in the shell for our charger.
