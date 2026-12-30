# KUT-1 design checks and bug-hunt list

## 1. What `check_design.py` tests (all pass today; the pin and bank checks are in `INTERFACE_CHECK.md` and `FPGA_CHECK.md`)

1. BOM and CPL list the same 152 parts (the four coil capacitors are soldered by hand).
2. Every fitted board part is in the BOM, except eight that are soldered by hand: C801, C802 (coil capacitors), J101 (cell), J103 (bench button; A10 has none), J601 (vibration motor), J602 (speaker), J801 (coil), J802 (coil thermistor).
3. No BOM part is missing from the board.
4. No net has a single pad (a dead-end signal).
5. R106 is absent as documented, and the charger thermistor net reaches J101 pad 3.
6. The I2C addresses in the firmware overlay are unique, both lines have pull-ups, and the BMM150's address in the overlay matches its CSB/SDO straps on the board (0x12; added 2026-12-19).
7. KiCad DRC with `--all-track-errors`: no unconnected items, nothing but library notes and the known copper-to-hole places (at most 75 reports, none under 0.176 mm; 1.0 mm board, 0.10 mm drills).
8. The charger firmware writes 4.20 V.

## 2. Known open items (not bugs in the files, but they can break the build)

| # | Item | Effect if ignored | Fix |
|---|---|---|---|
| 1 | The cell may come without a thermistor wire (R106 is not on P131) | The watch never charges | Ask the supplier for the NTC wire, or build with `CONFIG_W1_CHG_NO_NTC=y` (bench only), or solder 10 kΩ from J101.3 to GND |
| 2 | Cell voltage 3.7 V (page) vs 3.8 V / 4.35 V (test report) | Less capacity only; 4.20 V is safe for both | Confirm with the supplier before raising the charge voltage |
| 3 | BOM LCSC part numbers (`P131` & `backflex`) | Checked again 2026-12-29 (55 lines `P131`, 6 `backflex`) | Stock list in `hw/watch1/SHOPPING.md`; `U401` by global sourcing, `J501` consigned, `U701` from Mouser or DigiKey |
| 4 | PSRAM APS512XXN is not stocked at LCSC | Assembly order stalls | Buy elsewhere, send to the assembler, mark DNP |
| 5 | `3V3_SW` stub near (94.95, 83.35) and a silkscreen circle on J603 | Cosmetic | Leave unless there is a respin |
| 13 | A normal phone pad does not start the wireless receiver (calculated 2026-12-29: 1.1 V at the first ping, 2.7 V needed) | The watch never charges, and it has no other way to charge | Its own dock with the Würth 760308101104 transmitter coil (`SHOPPING.md`); test it before the case is closed |
| 6 | Crown magnet field about 2 to 4 mT at the sensor | Crown sensing may be marginal | Measure on the first unit (see 12) |
| 7 | Coil and cell lead paths are not modelled in the case CAD | Fit may fail on assembly | Check on the first unit |
| 8 | Firmware has built but never run on hardware | Unknown bring-up bugs | Follow `docs/watch1/BRINGUP.md` |
| 9 | Small CNC parts at the shops' limits: M1.6 threads in titanium, 0.98 mm axle tip, 2.7 × 6.2 mm crown | Shop may refuse or parts break | In review at PCBWay (STATUS A2); plain Ø1.30 holes if they cannot cut the threads; anti-seize on the screws |
| 10 | The watch FPGA image had no timing constraints; `fpga/watch/watch.sdc` now exists | Fixed for the core clock; PSRAM pin timing is unchecked | `fpga/watch/watch.sdc` written 2026-12-18 (25 MHz clock, 75 MHz and 75 MHz at 90 degrees, PSRAM read window). Run through nextpnr on 2026-12-18: 80.54 MHz against 75 MHz, PASS (73 % LUT, 50/56 BSRAM). nextpnr only reads clock periods, so the PSRAM read window and write setup/hold are not checked by it; those are still a TODO from the PSRAM datasheet (STATUS C1) |
| 11 | Qi TS-CTRL (U801.F1) reaches only the J802 pads | BQ51003 sends no power with the pin open (TI: "Must be connected to ground through a resistor. If an NTC function is not desired connect to GND with a 10-kΩ resistor") | Fit the coil's 10 kΩ NTC on J802, or a 10 kΩ resistor across J802 |
| 12 | Crown: U603 (TMAG5273) fitted 2026-12-19, driver `esp32/w1esp/w1_crown.c`; field at the sensor only estimated (2–4 mT), clear of the display since the case is 1 mm taller; nearest decoupling C203 is 6.5 mm away | The crown may skip or not wake the watch | Magnet must be diametrically magnetised; on the first unit log the learned Y/Z swing (`crown: magnet learned`); add a 100 nF across U603 pins 4–2 by hand if readings are noisy |

## 3. Bug-hunt checklist (do on the first built unit, in this order)

1. Before power: ohm each rail to GND (VBAT, 3V3_AO, 3V3_SW, 1V8_SW, 1V2_SW, 1V0_SW) and compare with `BOARD_DATASHEET.md` section 3. Any short means stop.
2. Power from a current-limited bench supply at VBAT, 3.8 V, limit 50 mA. Check 3V3_AO first.
3. Charger: read BQ25180 ID (register 0x0C low nibble 0), then check that TS reads a valid thermistor.
4. Scan I2C: expect 0x20, 0x12 (BMM150), 0x35 (TMAG5273), 0x6B, 0x36, 0x6A, and 0x62 and 0x51 on the back flex.
5. ESP32 boots and prints on the console.
6. FPGA powers (FPGA_PWR_EN) and loads an image.
7. Display, then the microphones, speaker, haptics, crown sensor, optical sensor.
8. Case: dry fit before any glue or O-ring; check the crystal seat, flex tail and screw threads.
9. Only then try charging a cell, with the cell on a protected pack and the supply watched.
