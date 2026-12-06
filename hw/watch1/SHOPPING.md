# Watch 1: shopping list and parts pass (2026-12-05)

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
| Speaker | the Zeblaze's own, then "a new one" | **PUI Audio AS01508MS-SC11-WP-R** | 15 × 11 × 3 mm fits the 15 × 11 × 4.9 mm pocket. 600 Hz–20 kHz instead of a buzzer-grade 200 Hz–3.4 kHz part, and it's IP67 | ≈ $2.50 |
| Acoustic membranes | none (the holes are open) | **waterproof acoustic vent patches** for the speaker and both mic holes | Keep dust, sweat and water out of the speaker and microphones | ≈ $5 for a sheet |
| Board | 6-layer HDI with blind vias | **standard 6-layer, through vias, filled vias in pads** | JLCPCB fills and caps vias in pads for free on 6+ layers. Blind vias need their HDI process, which costs several times more | **saves a lot** (see Boards) |
| NAND (U402) | XTX XT26G08D, 1 GB, ≈ $40 at LCSC | **Winbond W25N04KVZEIR**, 512 MB | Same WSON-8 8 × 6 package and SPI-NAND pins, in stock, and 512 MB is the size you asked for. The firmware's NAND driver needs the Winbond's page and block layout | **≈ −$25 a board** |
| Load switch (U104) | TPS22916CYFPR | **TPS22916CYFPT** | the same chip on a small reel: LCSC has these | ≈ $0 |
| Charging pins | no protection | **Nexperia PESD5V0S1BL** ESD diode (SOD-882) on VCHG | The two pins are bare metal on the back of the watch (2026-12-06 audit) | ≈ +$0.05 |
| Board screws | M2, to buy | **the case's own two screws** (M1.2, flat head) | They're made for those bosses | −$1 |

**Kept as they are:**

| Part | Why it stays |
|---|---|
| ICS-43434 microphones | Already a good I2S part (65 dB SNR) for about $2 |
| MAX98357A amplifier | Plenty for a 0.7 W speaker |
| MAXM86161A heart rate | The current module, single supply |
| MAX30208 skin temperature | ±0.1 °C; there's no better small part |
| Epson FC-12M crystal | The phone corrects the time over Bluetooth, so a tighter crystal buys nothing |
| Johanson chip antenna | A known part for about $0.50 |
| Everything else | Each was chosen for fit and power in the earlier passes |

## Boards (made by a factory)

Upload `hw/watch1/watch1.kicad_pcb` (with KiCad's "Fabrication outputs")
and `hw/watch1/backflex/backflex.kicad_pcb` to JLCPCB. Once the last
hand-finished connections and a final DRC are done, ask me to export the
Gerber, drill, BOM and position files.

| Item | Settings | Estimate |
|---|---|---|
| Main board | 6 layers, 0.8 mm, round Ø36 mm, via-in-pad (POFV), ENIG, 5 pieces | ≈ $30–60 |
| Assembly of the main board | JLCPCB PCBA, 2 boards, both sides | ≈ $60–120. Every "extended" part type costs a loading fee of about $3, and this board has ≈30 of them. The FPGA, a 0.5 mm BGA, can't be soldered by hand |
| Parts for 2 assembled boards | bought through JLCPCB/LCSC with the assembly | ≈ $200–240 (≈ $100–120 a board; the FPGA alone ≈ $47) |
| Back flex | 2-layer flex, 0.12 mm, stiffener on the tail, 5 pieces | ≈ $15–30 |
| Back flex parts | MAXM86161A, MAX30208, 2 × ICS-43434 and 6 capacitors: hand-solderable except the LGA-10, so assembly is easier | ≈ $20 a set |

## Bought separately (wired or fitted by you)

| Item | Part | Where | Estimate |
|---|---|---|---|
| Display | Tailor Pixels TOH143XRT-01CG2 (with its OK-F302 tail) | the quote you have | $12 + $38 shipping |
| Battery | LiPo Ø35 × 3.2 mm, ≈305 mAh, with a protection circuit (LPR323535 class) | lipobattery.us or a similar maker | ≈ $8–15 |
| Speaker | PUI Audio AS01508MS-SC11-WP-R | [DigiKey](https://www.digikey.com/en/products/detail/pui-audio-inc/AS01508MS-SC11-WP-R/8021805) | ≈ $2.50 |
| Vibration motor | 8 × 2.5 mm coin LRA (LRA0825 class) | DigiKey or AliExpress | ≈ $2–5 |
| Acoustic vent patches | adhesive waterproof acoustic membrane, ePTFE, a small sheet to cut | AliExpress or Amazon | ≈ $5 |
| Screws | the case's own two M1.2 | already yours | $0 |

## Rough total for the first two watches' boards

About **$350–450**, most of it the assembled main boards. The FPGA and the
factory assembly are the big items, and there's no cheaper way to solder a
0.5 mm BGA.

**To lower it:**
- **Assemble one board instead of two.** The assembly setup cost stays,
  but the parts halve (≈ −$100).
- **Fit the compass later:** it's already marked not fitted.
- **Order the back flex unassembled** and solder it yourself (≈ −$10).
