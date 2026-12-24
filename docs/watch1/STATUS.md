# KUT-1 status, open items and next steps (updated 2026-12-22)

The one page to read first after a break, and **the only list of what is
still open**: every other document points here for that. What to buy and
how to order: `hw/watch1/SHOPPING.md`. How the boards are built and
checked: `hw/watch1/README.md`. Generated datasheets and checks:
`docs/kut1/`. Below the open items: the dated log of 15–19 Dec, then the
history (older plans are kept there, marked superseded).

## The goal

KUT-1 (Watch 1) is an open smartwatch built around my own RISC-V CPU. An
ESP32-S3 runs the always-on side (Bluetooth LE through Gadgetbridge, the
watch face in Lite mode, the sensors, the crown). When an app or a game
opens, it powers and loads a Gowin GW5A-25 FPGA that runs the 7-stage CPU,
Zephyr and the sprite engine on a 1.43″ 466 × 466 AMOLED.

## The design (frozen 2026-12-18; fixes since are listed)

**Frozen on 2026-12-18 at the user's request: no more redesigns, only
fixes for real errors.**

| Part | What it is now |
|---|---|
| Main board | **P130** (`hw/watch1/kut1/dfm/P130/`, 2026-12-23, open item A0; the rest of this cell describes P129 and still holds except the hole clearance): Ø39 × 0.8 mm, 8 layers (`In1/In6` solid GND, `In3` `3V3_AO` + `1V0_SW`, `In4/In5` GND copper-balancing pours), hole-free (clamped rim `r ≤ 18.84 mm`), black mask, ENIG, 190 footprints, `ESP_ANT` 0.12 mm on `B.Cu` over `In6` GND (0 stubs) + 2-pad coax `AE201`, J603 Hirose land pattern, wide `0.20–0.35 mm` power buses, zero fine-pad via overhangs, via-hole-to-copper ≥ 0.125 mm (204 spots under JLCPCB's 0.20 mm, open item A1). Electrical fixes: `U105` Pin-1/Pin-3 short fixed (`1=GND`, `3=MODE=FPGA_PWR_EN`), `U607` moved to `BQ_SYS` (keeps 250 mA LRA peaks off 400 mA `3V3_AO`), `U608` `R611` DNP + `R615 = 36.5k` (guaranteed Left Mono against internal 100k pulldown) + `100k` `GAIN_SLOT` (3 dB), `U801` `R801 = 390 Ω` (`I_MAX = 447 mA > 400 mA` charger `TMR_ILIM`), `BQ_SYS` nominal cap `83.1 µF` (`< 100 µF` `BQ25180` max) + 2×47 µF on `VBAT`, `C109/C111/C501` upgraded to 10 µF 10 V 0603, `J601` relocated >26 mm from `U606` compass, tight decoupling (`C105/C109/C111/C604 < 2.6 mm`). Gerbers `KUT1_P129_JLCPCB.zip`; BOM/CPL `order/` (100% LCSC verified). **Routing finished 2026-12-22** (`route_pf.py` + `pf8.cpp`): `L103` back beside `U106` (it had drifted to 12.7 mm; now 2.4 mm pad to ball), `C107` back beside `U104` (`placefix.py`), every checked power path 10–91 mΩ. KiCad ERC **0 errors**, DRC `--schematic-parity` **0 errors / 0 unconnected / 0 parity** (3 warnings: silkscreen outlines moved to Fab) |
| Case | **A10-R2** (`hw/watch1/cnc/a10/`, audit-remediated 2026-12-21): Ø44.8 body, **13.74 mm thick** (`9.82 mm` Ti mid-case + `3.92 mm` PEEK back), extended 22 mm quick-release lugs (`y = ±25.10 mm`, `53.30 mm` span, `1.00 mm` lug tip wall). Ti Gr5 (`midcase` with `0.95 mm` bezel lip, `1.65 mm` rigid PCB clamp shelf, 5 aligned wire/flex channels, blind `M1.6 × 0.35 - 6H` crown thread with `0.50 mm` solid interior wall, `3.90 mm` blind M1.6 tap holes; `crown`; recessed `0.35 mm` `OQ` `badge`) + **316L stainless** `M1.6 × 0.35` threaded `axle` + `0.27 mm`-wall PTFE/bronze `crown_bushing` + natural/tan PEEK back (`0.70 mm` min floor under SP-1308/LRA, `0.74 mm` under coil, ported C-shaped `SP1308_gasket`, sealed `sound_cover.step`, 3×`Ø0.85 mm` ports, stepped mic bores, `VG0625002U` LRA at `(-9.5, -12.0)`, `1.60 mm` coil-to-cell gap, `0.74 mm` compressed `U702` thermal pad, 5-segment PEEK carrier `carrier0..4` + `pad0..4`), **4 × M1.6 × 4 mm** titanium screws, O-ring gland **1.40 × 0.77 mm**. `verify.py` passes with **62 valid solids**, **0 overlaps**, and **all 190 P129 parts** (`U603`→screen `0.35 mm`, 248 packing solids) |
| Case weight (case parts only) | See regenerated `docs/kut1/CASE_DATASHEET.md` (Ti Gr5 mid-case/crown/badge + 316L axle + natural PEEK back) |
| Crown | Turns (no push, no stem through the wall): 316L `M1.6 × 0.35` threaded axle (`Ø1.60` journal in PTFE/bronze bushing) in blind `M1.6 × 0.35 - 6H` Ti bore (`0.50 mm` solid interior wall), N52 ring magnet (OD 4.9 × ID 2.84 × 0.82, **diametrically magnetised**) read by **U603 TMAG5273A1**, driver `esp32/w1esp/w1_crown.c` (dual-axis Y+Z wake) |
| Back flex | `hw/watch1/kut1/flex/` (A10-R2): disc behind rear window (`MAXM86161`, `MAX30208`, 2× `ICS-43434` over enlarged `0.75 mm` NPTH ports), exact `TAIL_UP = 11.6 mm` unfolded tail (`J701` at `y = -27.80`, zero buckling slack), `0.20 mm` power traces, **0 vias in bends, mic arms, or SMT pads**, DRC **0 errors / 0 unconnected**, ERC **0 errors**, PI finger + component stiffeners in `kut1/flex/order/` (6/6 LCSC codes); hold ordering until displays arrive after 10 Jan to panelize display jumper + curved IFA antenna |
| Display | Tailor Pixels: 1 × TOH143XRT-01CG2 (bench) + 3 × TOH143XRT-01C (final), paid, ship 5 Jan 2027, arrive after 10 Jan. J501 = OK-F302-31115 (bottom contact) at (0, 15.2); `kut1.overlay` sets QSPI `split;` and `CHSC6540` touch at `0x2E` |
| Cell | Round Ø35 × 4.8 mm envelope (PowerStream GMT483533-PCB / LPR483535 class, ≈530 mAh); quote asked 2026-12-18, no reply yet. J101 = VBAT, GND, NTC (no R106 on P129) |
| Charging | Pin-free: Würth 760308101208A coil + BQ51003 receiver (3× parallel 47 nF 50 V 0603 tank, `R801 = 390 Ω` + `R802 = 196 Ω` → `I_MAX = 447 mA`, 25 V RECT/OUT caps) → BQ25180 charger (`4.20 V`, `150 mA` `ICHG = 0x2A`, `400 mA` `TMR_ILIM = 0x4C`) |
| Power | Full `BQ_SYS` power-path (P129): `BQ_SYS` total cap `83.1 µF` (`< 100 µF` `BQ25180` max) + 2×47 µF bulk on `VBAT`; `C109/C111/C501` 10 µF 10 V 0603; TPS63900 (`3V3_AO`, 400 mA), TPS22916 (`3V3_SW`), TPS62841 (`1V0_SW`, 0.95 V, pin 1 `GND`, `MODE = FPGA_PWR_EN` forced-PWM), TPS62840 (`1V8_SW`), TLV75512 (`1V2_SW`), `U607` (`DRV2605L`) & `U608` (`MAX98357A`) on `BQ_SYS` |
| Sensors | LSM6DSV16X 0x6B, **BMM150 0x12** (fixed 2026-12-19, was 0x10 in firmware), MAX17048 0x36, TMAG5273 0x35, TCA6416A 0x20, BQ25180 0x6A; back flex MAXM86161 0x62, MAX30208 0x51 |
| Haptics, audio | **Vybronics `VG0625002U` LRA** (`Ø6.0 × 2.6 mm`, `0.55+ Grms`, `260 Hz`, `0.7 Vrms`, upgraded 2026-12-20 in the deepened `Ø6.7 × 2.9 mm` PEEK pocket — 4.6× stronger than `VG0415001W`, `DRV2605L` `w1_haptic_lra0625`); `MAX98357A` + **Soberton `SP-1308`** speaker (380 Hz Butterworth HPF + soft-knee limiter in `w1_audio.c` + `src/audio.c`) |
| Strap | The leather design in the collection photo (crown, stars, runes, chevrons, two keepers, wide buckle), modelled in `hw/watch1/render/strap_real.py`. The older `kam/leather/patterns.py` art (with the ibex) is not the strap any more; its outlines and holes are still used |
| Renders, viewer | Cycles renders in `hw/watch1/render/out/` (copied to the phone's `Download/KUT1/`), three.js viewer `hw/watch1/viewer/` |
| Drawings | `hw/watch1/drawings/case/` and `pcb/` (2026-12-18). `KUT-1_drawings.pdf` is the OLD 6-layer/donor set: do not send it to a shop |
| Firmware | ESP32 (Zephyr): charger, crown, haptics (`VG0625002U`), touch, Lite face, BLE phone link, MCUboot OTA (early-boot 10 s WDT + confirmed only after BT + first main-loop pass), and all six B8 pure-C11 drivers (`w1_imu`, `w1_compass` @ 0x12, `w1_gauge`, `w1_ppg`, `w1_temp`, `w1_audio`) PC-tested (`tests/esp32/test_*`) AND wired into `esp32/src/sensors.c`, `src/audio.c`, `src/main.c`, and `src/phone.c`. Builds on the phone too (`make esp32_build_kut1`; Zephyr is in `~/tools`, slow); nothing has run on KUT-1 hardware |
| Not done | No board, case or flex ordered; no KUT-1 hardware built; public `main` synced to `github.com/jemkox/kut-1` (2026-12-20); `watch1` stays local |

## Open items

### A. Before ordering

000. **Audit from the files, 2026-12-23 evening.** Passed: DRC/ERC/parity of board and flex, order files against
   the board (152 parts, 712 holes), pin tables of 12 chips against datasheets (BQ51003 partly; the rest not re-read), FPGA supply balls, J603 opening side
   and pin 1 (Hirose drawing), flex-to-board pin order, case `verify.py`, 14 firmware host tests, 16 since 2026-12-24 (UBSan;
   ASan cannot run on the phone). Found:
   - **Compass and crown magnet:** the diametric crown magnet puts about 200-330 uT on U606 and that field turns with
     the crown; Earth's is 25-65 uT. One fixed offset cannot work. Firmware must subtract K x (Hall Y, Z) from
     U603, K found in a calibration that also turns the crown. No board change.
     **Written 2026-12-24** (`w1esp/w1_magcal.c`, `test_magcal.c`): two steps per watch, `sens compass crown` (watch
     still, turn the crown 15 s), then `sens compass turn` (turn the watch every way, 25 s), kept in NVS `w1/mag`.
     In the PC model the heading error is 2.5 deg rms, 8 deg worst, held flat (without it: any direction). The
     crown sensor's magnet temperature compensation is off now, so that the ratio holds when the watch warms.
     Also fixed: the heading was that of 3 o'clock (the BMM150's y), 90 deg off; now 12 o'clock.
     On the bench: check the axis signs of U603 and U606 (taken from the datasheets' drawings). The compass
     app still needs a screen for the two steps, and tilt correction.
   - **Screw torque was too high for PEEK:** 0.06 N·m now (`SERVICE_AND_FINISH.md`). Crown axle needs threadlocker.
   - **Crown knock:** about 30 N sideways on the crown's edge bends the 316L axle. Buy 2-3 axles.
   - **No heat cut-out:** nothing stopped a game when the watch is hot (56 C cell flat out in 35 C air).
     **Written 2026-12-24** (`w1esp/w1_heat.c`, `src/heat.c`, `test_heat.c`): ESP32 at 60 C, back at 43 C, or the
     cell's NTC out of range while warm, three readings in a row (10-15 s) -> the game is saved and the FPGA stays
     off until under 50 C / 40 C; ESP32 at 75 C -> the BQ25180 cuts the power (only the charger wakes it). In the
     heat model a game in 35 C air stays at 42 C under the ESP32, so normal play does not trip it. On the bench:
     check the ESP32's reading against a thermocouple on the cell.
   - **TP101 (VBAT) and the other back pads face the cell, 0.65-0.70 mm away:** Kapton over the board's back.
   - **The cart has bare boards.** FPGA, 0.4 mm WCSPs and 0201 parts are not for hand soldering: order 2 assembled.
   - U701: buy MAXM86161**A**EFD+T from Mouser/DigiKey as `ORDER_NOTES.md` says; C3178309 is the old non-A part,
     stock 0. Pins, land and I2C address checked: the same on both.
00. **Simulated 2026-12-23 (`hw/watch1/sim_p130/`), nothing measured:**
   - **Caseback microphone floor fixed 2026-12-23:** the Ø1.20 counter-drills left 0.17 mm of PEEK; raised
     0.35 mm, now 0.52 mm (0.42 mm under the Ø0.70 bore). A10 rebuilt, `verify.py` passes. CalculiX, 50 N
     finger press there: 42 -> 23 MPa.
   - **PCBWay refused the caseback a second time (seen 2026-12-23): "not suitable for CNC, 3D printing
     recommended"**, no feature marked. Fixed file and drawing uploaded the same day ("Subject to audit"), Rico
     asked for limits. Then made easier to machine
     (user agreed, **no ECG**): 14 sharp inner corners now R0.5 (one R0.4), slots 1.10 mm, 4 outer corners by a
     drawing note. `verify.py` and `cradle.py` pass, peak stress at 5 ATM 131 -> 83 MPa. Uploaded 2026-12-23, in review.
   - Second programs agree: CalculiX heat within 3 C, ngspice drops within 2 mV. CalculiX at 5 ATM: 48 MPa,
     back moves 0.43 mm (no window stiffness). Hard drop on tile, worst case: over PEEK's strength, may crack.
   - **Charging at 250 mA is too warm:** cell 43-50 C in a 25 C room (Li-Po limit 45 C). 150 mA: 37-41 C.
     `w1_charger.c` set to 150 mA 2026-12-23 (about 3.5-4 h); fit the cell's NTC before the first charge.
   - Heat on the wrist: game 37 C cell, 39 C FPGA; everything flat out in 35 C air 56 C cell (do not sustain).
   - Copper: VBAT 85 mV at 0.97 A (P129 88 mV), BQ_SYS 43 mV, FPGA core 1.5 mV at 0.3 A.
   - Water: 3 ATM bends the front sapphire 0.10 mm, onto the display; 5 ATM 0.16 mm. Not for diving.
   - PSRAM lines: CE_N rang to 2.4 V on 1.8 V at DRIVE=8. **Fixed 2026-12-23:** `watch.cst` DRIVE=4 on the
     PSRAM and display outputs, 1.81 V peak in ngspice, slowest edge delay 0.9 ns. Pad impedances are estimates.
   - **Second round, 2026-12-23** (`drill_mc.py`, `power.py`, `power2.py`, `sig.py`, `lcd.py`, `vox.py` + `fdtd.cpp`):
     - Drilling, 20,000 boards per case, all 8,755 hole-to-copper gaps under 0.30 mm: no short at good or typical
       alignment, 0.01 % of boards at poor (3 sigma 0.075 mm layer, 0.05 mm hole), 0.1 % with the hole also
       0.05 mm larger. A gap under 0.05 mm: 0.09 % typical, 2.3 % poor. The tolerances are assumed;
       JLCPCB publishes no layer alignment figure.
     - Power-up: 1V0, 1V8, 1V2 and 3V3_SW settle within 2 ms in all three timing cases, 3V3_AO dips to 3.24 V at worst.
     - Battery peak with everything on: 0.83 A at 0 dBm Bluetooth (as built), 1.09 A at full radio power and
       full sound. The BQ25180 limit is 1 A, and repeated trips keep the battery off until a charger is
       connected: **never raise the radio power (or add Wi-Fi) without lowering the sound.**
     - Display lines rang to 4.3 V / -1.0 V at full drive (no series resistors): ESP32 now CAP_1 (`hal.c`),
       FPGA DRIVE=4. Full firmware build passes. Crosstalk at most 0.03 V.
     - The FPGA tools accept DRIVE=4 (small test design on the same pins, placed and packed; bitstream differs from
       DRIVE=8). `make watch_bitstream` named the wrong chip (GW5A-25) and would have failed: now GW5A-25A.
     - Antenna (own rough FDTD, assumed ground and feed, coarse grid, not fully rung down): about 17 % radiated
       on the wrist (-7.7 dB), 22 % off it. Tuned about 10 % high (2.7 GHz); an arc to about 160 deg instead of 156 would
       centre it. Do not change the caseback pocket for this: tune with C210 / L201 and a NanoVNA.
0. **P130 replaces P129 for ordering (2026-12-23).** `kut1/dfm/P130/`: rerouted at 0.20 mm hole to
   copper, 0 open, 0 parity errors, 712 vias. 53 pairs stay at 0.151-0.195 mm, nearly all at 0.4/0.5 mm
   ball-grid pads. **P129 really had 535 of 706 holes under 0.20 mm**; "204" was KiCad's report limit
   (use `--all-track-errors`). C308 and C309 now 1.8 and 2.9 mm from the FPGA's 3.3 V balls, C320 near
   X301. LCD_TE was already wired (J501.21 to U501 to U301.F5): firmware only. High-current tracks at
   least 0.20 mm except short pieces at U801. JLCPCB (Fairy, 2026-12-23): under 0.20 mm they may trim
   copper, wants 0.17 mm at the BGA and "Confirm Production File" on the order; new files sent to her.
   PCB drawings redone for P130.
1. **(P129, replaced by item 0: order P130, not this.) Main board at JLCPCB (decided 2026-12-19), waiver then payment (user).**
   Cart **(cart no.)** (191.05 USD, ≈153 with coupons, 5 bare boards, unpaid)
   still holds the old **P127** file: replace it with
   `P129/KUT1_P129_JLCPCB.zip` (finished 2026-12-22). Known risk, the same as
   P127: 204 spots are 0.125–0.20 mm from a via hole to other copper, under
   JLCPCB's written 0.20 mm minimum, and their review comes after payment. Asked
   Fairy (JLCPCB) for the waiver with the P129 files 2026-12-23, waiting. Sunkey accepts 0.13 mm, but the user
   declined its quote as too expensive on 2026-12-22, so there is no
   agreed fallback.
2. **Case in titanium Gr5 (decided 2026-12-19) through PCBWay: 4 of 5 files
   rejected at review, 2026-12-21.** Submitted 2026-12-21, $271.94 before
   discount and shipping: midcase (order no.), crown (order no.), badge
   (order no.), axle (order no.), back (order no.). **Only the crown
   passed.** Reasons (read 2026-12-22): **back**, faceted pocket wall: fixed,
   re-uploaded with its drawing 2026-12-22, in review again; **midcase**, blind M1.6 threads too small, suggests through
   M2.5: asked Rico
   2026-12-22 (service45@pcbway.com), waiting; **axle** and **badge**, too small to
   make: they cannot grow inside the approved crown. Asked Rico for another
   process; if no: axle = standard M1.6 low-head steel screw, about 3.5 mm,
   head under Ø2.84 (hidden under the badge), and badge laser-cut from
   0.15 mm **titanium** sheet. **Material rule (user, 2026-12-22): on the visible side only titanium and PEEK** (besides the display glass and sapphire). Hidden parts may be another material. So the four case screws are titanium
   too. Do not pay for the crown until this is settled. No drawing
   was attached and threads were set to "No". Files, form settings and the
   draft message: `hw/watch1/cnc/a10/pcbway_resubmit/`.
   **Own fault found 2026-12-22 and fixed, new `axle.step` uploaded 2026-12-23, in the review queue:** the
   thread was modelled as a Ø1.22 pin, too thin to cut M1.6 on (now a Ø1.58
   blank), and the thread could not pass the bushing (Ø1.52) and washer
   (Ø1.56). Now journal Ø1.60, bushing bore Ø1.64, washer bore Ø1.68. The
   crown is unchanged.
   **Sponsorship form submitted 2026-12-23** (server answered Success), waiting for
   the decision; do not pay for any part before it. Rico told the same day that the
   corrected caseback is uploaded.
   **Sponsorship (Evan, 2026-12-21/22):** Future Innovators Program, 50 % off,
   up to USD 200, without components, shipping and tax. Introduction, progress and
   order numbers emailed to Evan 2026-12-22. Still to do (user): the
   form at pcbway.com/project/sponsor/future-innovators-program.html with proof
   of student status; text in `hw/watch1/PCBWAY_APPLICATION.md`. Order numbers
   can be updated later. Then anodise the titanium parts ourselves
   (bronze-gold, A12). Older quotes, for reference:
   **PCBWay reply 2026-12-19 (Rico):** no email quotes; submit the
   inquiry through their online CNC form with all requirements in the
   remarks (parts: Ti Gr5 midcase, crown, axle, badge, bead blast, no
   anodize; natural PEEK back and carrier ring; text from
   `cnc/a10/QUOTE_REQUEST.md`). Ask for groove depth ±0.03, caseback face
   flatness 0.02, a precision ±0.05 FKM ring.
   **PCBWay CNC pre-quote 2026-12-20 (uploaded, NOT submitted yet — awaiting
   user OK to click Submit Request):** 2026-12-19 STEPs (1.40 mm groove +
   `carrier0.step` Qty 2), Ti Gr5 (TC4) Bead Blast + natural/pale-brown PEEK,
   lead time 3–5 business days, shipping to Italy (excl. VAT/duties):
   `midcase.step` $62.87 (2: $115.37), `back.step` $38.93 (2: $70.30),
   `crown.step` $56.07 (2: $102.21), `axle.step` $56.05 (2: $102.17),
   `badge.step` $56.27 (2: $102.61), `carrier0.step` Qty 2 $68.71 (Qty 4:
   $117.75; POM-C Qty 2 $67.36). **1 set subtotal: $338.90** ($270.19
   without carrier ring) + DHL $29.58 (FedEx-FICP $21.54) = **$368.48**;
   **2 sets: $610.41** + $29.58 = **$639.99**. System pre-quotation only:
   official price comes after engineer review on Submit Request (4× M1.6
   threads, ±0.03 groove depth, 0.02 flatness, tiny parts in remarks).
   **Weerg instant quote 2026-12-19** (Italy, draft WO01125611 in the
   user's account, nothing ordered; prices excl. 22 % VAT and shipping,
   delivery about 25–26 Jan): mid-case **bronze CuSn12**, Lancet shot
   peening, ISO 2768 fine €160.88 (2 pcs €281.12, 5 pcs €555.60); crown
   CuSn12 €99.45 (2: €124.92, 5: €179.95); axle CuSn12 €99.45 (2: €112.68,
   5: €143.45); caseback **PEEK** €103.47 (2: €167.86, 5: €302.85). One set
   €463.25, two sets €686.58, five sets €1,181.85. The 0.18 mm badge has no
   instant price (manual request). Crown, axle and back were priced at
   ISO 2768 medium, no finish.
   **ECG fit study, 2026-12-23 (user asked for it now; not applied to the order files):**
   `cnc/a10/ecg_study/`. MAX86176 is out: it needs external LEDs and photodiodes.
   Instead ST1VAFE3BX (2 x 2 x 0.74 mm, I2C 0x18, 1.62-3.6 V, about 50 uA) beside the
   MAXM86161, so P129 stays as it is (3V3_AO and I2C on J603; polled, no interrupt pin
   free). Two bare titanium wrist contacts: (13.0, 1.0) dia 4.8 and (6.6, 14.6) dia 3.6,
   M1.2 clamp or bond inside; finger contact = titanium mid-case through a spring in a new
   slot of the PEEK carrier. No overlaps with the 62 solids, walls 1.02 mm to the
   mic pocket and 0.78 mm to the case edge, 0.85 mm to the cell. Simulated chain finds
   every beat with up to 60 mV electrode offset; 250 mV clips (keep all contacts the same bare titanium).
   Open: how the contacts are made and sealed, the flex layout, the driver, a real test.
   Keeps the option open at no cost: crown bushing in **bronze, not PTFE**
   (conducts crown to axle to mid-case), and mask the finger spot and the
   hidden contact points when anodising (the oxide insulates).
3. **Display jumper and J501** (after the panels arrive, after 10 Jan):
   check pin 1 and where the receptacle opens on the sample, then draw the
   jumper on the flex order (or choose a top-contact J501 so the jumper is a
   plain single-layer flex). Older reasoning: History, "superseded open
   items", A1.
4. **Back flex order files (generated 2026-12-20, `kut1/flex/order/`):**
   `flex_order.py` checks DRC (0 errors / 0 unconnected) and outputs
   `KUT1_backflex_JLCPCB.zip` (Protel Gerbers + drills + `stiffener_spec.txt`
   for the 0.18 mm PI stiffener on F.Cu behind J701 → `0.30 ± 0.03 mm` total),
   `backflex-bom.csv` (6/6 live LCSC codes; `U701` set to in-stock
   `MAXM86161EFD+T` `C3178309`), `backflex-cpl.csv` (10 placements), and
   `ORDER_NOTES.md`. Hold placing the order until Tailor Pixels displays arrive
   after 10 Jan (to add the display jumper + curved 2.45 GHz IFA antenna on the
   same flex panel, and ask the fab about the 0.75 mm bend radius, 0.64 mm
   lead-in to J603, and open vias in U702 pads 8/9).
5. **Assembly order (LCSC codes added & stock-checked 2026-12-20):**
   `dfm/P129/order/watch1-bom.csv` has `LCSC Part #` on all 54 lines
   (`p129_order.py`); zero/low-stock passives (`C116–C119`, `C804/807`,
   `C805/808`, `R101`, `R103`), `U104` (`C2680319`), and `U107` (pin-compatible
   `TLV75512PDQNR` `C2867150`) switched to in-stock JLCPCB parts. Consign or
   Global-Source: `U401` (`APS512XXN-OBR-BG`, `C19171082`, 0 stock), `J501`
   (`OK-F302-31115`, 4 free from Tailor Pixels); `U106` is back in stock
   (3,248). **Corrected 2026-12-22:** `C809/C810/C812` pointed at a **10 V**
   part (`C19702`) on a node that can reach 15 V, now `C96446` (25 V);
   `R105` (FPGA core voltage) and `R802` were nearly out of stock, now
   `C423613` and `C49653677`. Watch the stock of `X301` (106), `Y201` (110;
   same size and 9 pF: `C96341`, `C383842`), `U105` (201). On the flex,
   `U701` and `U702` are scarce.
   C801/C802/C814/C815 are hand-soldered after the coil measurement; check
   every rotation in JLCPCB's preview. **47 nF C0G does not exist in 0603 at
   JLCPCB (smallest is 1206):** use 47 nF 50 V **X7R** 0603 (`C107093`), as
   TI's board for the sister chip BQ51013C-Q1 does.
6. **Cell:** wait for PowerStream; ask for the NTC lead on J101.3 (else
   `CONFIG_W1_CHG_NO_NTC` or 10 kΩ J101.3–GND) and whether it is 3.7 V or
   LiHV (sets VBAT_CTRL). **1.60 mm** coil-to-cell gap (`verify.py`) and 0.65–0.70 mm cell-to-board gap:
   still confirm end-of-life thickness with PowerStream.
7. **Crown magnet:** buy the Ø4.9 × Ø2.84 × 0.82 N52 ring **diametrically
   magnetised**; an axial one gives no signal.
8. **Antenna (chosen & modelled in A10 2026-12-20):** two recessed PEEK
   seats modelled in `a10.py` / `features.py` (`verify.py` passes): (a) primary
   **custom curved-arc 2.45 GHz IFA FPC** (`antenna_arc`, `r = 16.7..19.7`,
   `+108°..+156°`, panelized onto the back-flex order A4, sitting outside the
   battery and below the titanium mid-case); (b) drop-in backup **Taoglas
   `FXP75`** (`5.9 × 4.1 × 0.24 mm`, `antenna_fxp75` at `(+16.0, -7.4)`, `-25°`,
   clearing the deepened Ø6.7 LRA pocket & south mic). Feed via stripped Ø0.81 mm 50 Ω micro-coax soldered directly
   to `AE201` (center) + adjacent `GND` (shield). Still to do: draw the curved
   IFA trace on the A4 flex order and **tune `C210/L201/C211` assembled and
   worn on the wrist** with a NanoVNA (B5).
9. **Speaker (chosen & modelled in A10 2026-12-20; DSP done):** **Soberton
   `SP-1308`** (`13.0 × 8.0 × 2.50 mm`, `6 Ω`, `800 mW`, `90 dB SPL`,
   `400 Hz–20 kHz`, ~$3.55 on DigiKey), natively driven by `MAX98357A`.
   `back.step` deepened by `+0.80 mm` (now `3.92 mm` back, `13.74 mm` total watch,
   `1.60 mm` coil-to-cell gap)
   with: (a) `0.5 mm` Poron front gasket (`SP1308_gasket`, compressed to
   `0.25 mm`) sealing the top sound face to the vent duct; (b) `~250 mm³`
   connected sealed PEEK back chambers; (c) 3 × **`Ø0.85 mm`** side ports
   (+88% open area vs `Ø0.62`); (d) 380 Hz Butterworth HPF + soft-knee limiter
   implemented and tested in `esp32/w1esp/w1_audio.c` (`test_audio.c`).
   `verify.py` passes (57 solids, 0 overlaps).
10. **Qi receiver:** TS-CTRL (U801.F1) reaches only J802: fit the coil's
    10 kΩ NTC or a 10 kΩ resistor there, or BQ51003 sends no power. R804
    (RX_OUT → VCHG) is not fitted on purpose: test the receiver into a load
    first, then fit R804, **or the coil never charges the cell**.
11. **Last check before paying:** a human second opinion (PoliTo lab or a
    forum) on the schematic and the power tree. Order 5 boards, assemble 2.
12. **Anodising (ours):** a 0–30 V bench supply, baking-soda or TSP
    electrolyte, titanium wire hangers; bead-blast and degrease, no HF etch.
    Find the bronze-gold voltage (roughly 10–17 V, alloy-dependent) on a
    **Gr5 scrap** first; do mid-case, crown and badge in one batch so they
    match. **Never the axle: it is steel and would corrode in the bath.** Edges wear back to grey over time: re-anodise when needed.
13. **Carrier ring (added to quote/shopping 2026-12-20):** A10-R2 has a
    carrier ring in five different segments (`carrier0..4`, 5.05 mm high) and
    five compliant pads (`pad0..4`, 0.20 mm thick) that hold the board's rim
    from below. One of each per watch (natural PEEK or POM), in
    `cnc/a10/QUOTE_REQUEST.md`,
    and the pads (+ crown thrust washer) are in `SHOPPING.md`. Still needs to
    be ordered alongside the case.
14. **Opening the case (serviceability — documented 2026-12-20 in
    `docs/watch1/SERVICE_AND_FINISH.md`):** Hirose `FH34SRJ-12S-0.5SH(50)`
    (`J603`) is rated for **20 mating cycles**. Exact A10 CAD tail length is
    **17.31 mm** (14.57 mm below PCB rim → only **4.18 mm** straight `-Z` lift
    before taut): **the caseback cannot be pulled straight off without
    stressing the tail**, and `J603` sits on `F.Cu` behind the cell. Finish
    bring-up, USB flashing, and BLE OTA with the case open (B1); if opening
    later, hinge from 6 o'clock (≤ 3 mm lift at 12 o'clock). Use **copper-free
    nickel/PTFE anti-seize on the M1.6 titanium screws in Gr5 Ti every time**
    (0.12–0.15 N·m); fallback if galled: M1.6 × 1.5D stainless Helicoil.
15. **Anodising touch-ups (test plan written 2026-12-20 in
    `docs/watch1/SERVICE_AND_FINISH.md`):** step-by-step **brush/pen anodising**
    coupon test on bead-blasted Gr5 scrap with bonded sapphire + glue samples
    (5 % `NaHCO3`, exact `V_bronze`, 50–100 mA limit, Kapton seam mask,
    mandatory >10 MΩ chassis isolation check) before attempting on the watch;
    if coupon fails or halos, accept natural bronze-like edge wear.

### B. When the boards and parts are here (bring-up)

1. **First flash before the case is closed:** the USB/UART/boot test pads
   (TP201–TP206) lie under the cell. Flash with the board out, then prove
   BLE OTA, rollback and the 10 s watchdog (light sleep must not trip it,
   long FPGA loads and NAND erases must stay under 10 s) **before** gluing
   the cell or closing the case.
2. **Power:** bring up rail by rail on a current-limited supply. TPS63900
   400 mA total and two 47 µF VBAT capacitors (≈15–20 µF at 4.2 V): don't
   fire PPG pulses, BLE TX and NAND writes together, and never turn Wi-Fi on
   (its 340 mA bursts plus the rest go past 400 mA; simulated 2026-12-22: the
   3.3 V rail then collapses). **Battery limit:** everything at once is about
   0.90 A at 3.7 V and 0.97 A at 3.4 V, and BQ25180 cuts the battery at 1 A
   typical; 4–7 trips in 2 s keep the watch off until it is on the charger.
   Measure it; if it comes near, set `CHARGECTRL1` to `0x93` (1.5 A) once the
   cell's own limit is known. The charge ends at 15 mA;
   on P129 the loads are on BQ_SYS, so they no longer hide that point.
3. **Crown:** log `crown: magnet learned (Y…, Z…)` to see the real field
   swing (estimate 2–4 mT); check the display does not touch U603 (0.35 mm
   at TI's maximum package height); add 100 nF across U603
   pins 4–2 if readings are noisy; check wake-on-turn; check the compass
   heading with the crown magnet, LRA and coil near.
4. **Display:** pin 1 through the jumper; the panel is mounted turned 90°:
   picture and touch turn in software unless the CO5300 can do it; Lite
   mode runs single-line SPI, try quad.
5. **Antenna match** with a NanoVNA; measure the range.
6. **MAX30208:** asserting TEMP_INT_N must not flip its address 0x51/0x50.
   **IO46** (I2S_DOUT strap): MAX98357A leakage must not lift it at reset.
7. **FPGA:** the MG121's MODE (MSPI falling back to SSPI) shows only on this
   board; JTAG is the fallback. **PSRAM:** DQ/DQS/CK lengths 8.7–21.3 mm
   (≈80 ps skew, fine at 75 MHz); the read window and write setup/hold are
   not checked by nextpnr. **Decoupling (measured 2026-12-19):** core 1V0 and the
   1V8 PSRAM bank have caps about 3 mm from their pins; the FPGA's 3V3 I/O
   banks' nearest cap is 8.6 mm away. If the display, NAND or ESP32 link
   glitch when busy, first lower those pins' drive strength and slew in
   `fpga/watch/watch.cst`, then slow the bus; a hand-soldered extra cap is
   the last resort. Back-side caps (a thinner cell) are a rev-2 idea only if
   this shows up. **NAND:** SCK speed and `CTRL.LATE` on the real
   traces.
8. **Firmware drivers (B8 core drivers done 2026-12-20):** pure-C11 drivers
   and PC register-model / DSP tests written & passing in `esp32/w1esp/` and
   `tests/esp32/` (wired into `esp32/CMakeLists.txt` and `Makefile`
   `esp_host_test`): `w1_haptic` (`VG0625002U` `w1_haptic_lra0625` active in `src/haptics.c`; `VG0415001W` kept as legacy preset), `w1_imu`
   (LSM6DSV16X 0x6B: pedometer, double-tap, wrist-tilt), `w1_compass` (BMM150
   0x12: Bosch trim compensation + hard-iron offset), `w1_gauge` (MAX17048
   0x36), `w1_ppg` (MAXM86161 0x62: 31 mA range lock + 25 mA cap), `w1_temp`
   (MAX30208 0x51: high-Z GPIO0 0x51-safe), `w1_audio` (380 Hz Butterworth HPF
   + soft-knee limiter for SP-1308). Remaining for bring-up on real hardware:
   panel TE sync and NAND images over BLE.
9. **Light sleep on KUT-1:** measure the ESP32's own current on VBAT (the
   updated C5 model assumes 1.9 mA BLE light sleep, 2.20 mA total sleep floor;
   see `BATTERY.md` checklist); confirm the expander's INT clears cleanly after
   its inputs are read. The console must show neither `32 kHz XTAL not found`
   (the board then does not start: remove the `&clock` block in
   `kut1.overlay`) nor `fall back to main XTAL`.
10. **Bluetooth update (fixed 2026-12-22, prove it on the bench):** it needs a
    phone paired with the code the watch shows. Pair, restart the watch,
    then update: the pairing must survive.

### C. Outside the watch boards

1. **FPGA timing:** `fpga/watch/watch.sdc` closes the core clock (80.54 MHz
   against 75); the Tang Primer 25K images fail their 5-seed gate (worst
   72.3–72.7 MHz); `build/gbc/console_timing` failed seed 1 (73.31 against
   76.93 MHz, Nov 14).
2. **WFI saves no power** (measured 2026-12-07, `BATTERY.md`): clock gating
   the core while it waits would.
3. **`make agent_test`:** 5 gateway checks fail (the user's live services;
   not changed).
4. **`make kws_mfcc_test`** needs the Speech Commands dataset.
5. **Battery estimate (updated 2026-12-20):** `tools/battery.py` and
   `docs/watch1/BATTERY.md` redone for the ≈530 mAh round cell (477 mAh
   usable), 1.9 mA ESP32-S3 BLE light-sleep floor (2.20 mA total floor),
   FPGA/PSRAM power-gated off outside apps/games, AMOLED on-time, and
   TMAG5273A1 crown W&S current: **6.2 days light**, **4.1–4.4 days typical**
   (3.7–4.8 days across 1.5–2.5 mA BLE sleep), **2.6–2.7 days typical AOD**,
   **2.7–3.0 days heavy**, **6.0–8.3 h continuous Full mode**, plus a full
   first-board measurement checklist.

## Next steps

All pre-hardware CAD, order-file, BOM/LCSC, battery-model, serviceability,
anodising-plan, and B8 sensor/audio driver work is **complete**. Only
audit, ordering, external replies, and post-hardware bring-up remain:

1. **Human audit (A11):** final second-opinion review of the P129 schematic &
   power tree before paying.
2. **Order main board (A1):** ask JLCPCB for the hole-clearance waiver, then
   replace the old P127 file in cart (cart no.) with
   `P130/KUT1_P130_JLCPCB.zip`, upload `P130/order/watch1-{bom,cpl}.csv`,
   review the preview (A5, consign U401/J501), and pay.
3. **Case & mechanicals (A2, A7, A13):** wait for PCBWay's answer on the
   mid-case, axle and badge and for the caseback review (or start the ECG
   redesign if they refuse it); fill in the sponsorship form; buy diametrically magnetised crown ring magnet + SP-1308 speaker +
   Taoglas FXP75 backup + Poron gasket + FKM O-rings + pads/washer.
4. **After 10 Jan (A3, A4):** inspect Tailor Pixels display sample, draw
   display jumper + curved 2.45 GHz IFA antenna onto the A4 flex order panel,
   and order back flex.
5. **Bring-up (B1–B10):** flash out of case, prove BLE OTA + watchdog, run
   `BATTERY.md` VBAT checklist, and tune antenna + Qi coil.

## How to rebuild and check

The board pipeline is the command list near the top of
`hw/watch1/README.md`; since today it includes `gen/rf.py` (after `planes.py`) and `gen/cleanup.py` (after
`maze.py`). The router does not give the same result twice: when a run
leaves nets unrouted, run it again from `pcb.py`. The test list is in the
top-level `README.md` ("Running it"); `make watch_timing` is the timing
check that matters for the watch.


## Full audit, 2026-12-22 (P129, A10-R2, firmware, FPGA)

Fixed (firmware changes are not run on hardware):

| Where | What was wrong |
|---|---|
| `esp32/patches/hal_espressif-light-sleep.patch` | corrupt since the 32 kHz change: `make esp32_build_kut1` could not start. A tree with the old version needs that one reversed first (`git -C ~/tools/modules/hal/espressif checkout -- .` if nothing else was changed there), on the PC too |
| `kut1.overlay` | the 32 kHz crystal was asked for as the Bluetooth sleep clock but never selected; the fall-back then forbade light sleep: about 15 h a charge instead of 4 days |
| `lite.c`, `kut1.conf` | the screen only dimmed; only a side button could turn it off, and A10 has none. Off after 30 s (`CONFIG_W1_SCREEN_OFF_S`; "NO DIM" keeps it on) |
| `phone.c`, `prj.conf` | Bluetooth updates ask for a pairing with a code, and nothing showed one: they could never have worked, and the USB pads are under the cell. Code on the face now, pairing kept over a restart |
| `phone.c` | advertised every 30–60 ms for as long as the phone was away (about 3–8 mA against a 2.2 mA sleep floor); 1 s after 30 s now |
| `main.c` | the contract's low-battery shutdown did not exist: at 3.4 V a game is saved and left, and the FPGA stays off until 3.55 V |
| `i2s_bus.h` | speaker and microphones each had their own copy of the "shared" lock |
| `p129_order.py`, BOM | C809/C810/C812, R105, R802 (A5) |
| `tb/aps_psram_model.sv` | `make psram_test` failed on Verilator 5.032 by swallowing long delays; the controller itself is right |

Added 2026-12-23, built and tested against a model of the chip, not on hardware:

- **Power off** (Tools page, asks first): BQ25180 shutdown mode, about 15 nA.
  Only the charger wakes the watch; refused while it is on the charger.
- **Second watchdog:** `WATCHDOG_SEL` 01, a full power cycle after 160 s without
  I²C to the charger (polled every 5 s). Prove on the open board: that it also
  fires on battery with `EN_PUSH` 0, that an update's image swap stays under
  160 s, and that flashing over USB (the chip not polled) finishes in time.

Possible upgrades, not done (the design is frozen):

- **Phone link:** the serial service takes writes without pairing; asking for
  the paired link needs a change on the phone side too. Updates already ask
  for it (`PERM_RW_AUTHEN`), but the images are not signed.
- **Next board:** more 3.3 V decoupling at the FPGA (nearest is 8.6 mm away),
  the display's TE line, ECG with the caseback redesign.

Checked and passing: DRC, ERC, parity, the placement file against the board,
power-chip pinouts against their datasheets, `check_design`, `fpga_check`,
`interface_check`, `verify.py`, `cradle.py`, the 14 firmware tests, the KUT-1
firmware build, and the CPU, memory, display, graphics, Game Boy (101 of 101)
and boot-from-NAND simulations. Not run: `zb_test` (needs `spike`), the
address sanitizer (this phone's kernel), and anything on hardware.

## Log, 2026-12-15 to 2026-12-19

Dated entries as they were written (newest facts are in the tables above; where they differ, the tables win).


**Fab limits, checked 2026-12-17 (published pages; neither fab has reviewed our files).** JLCPCB asks 0.20 mm from a via hole to other copper. P126 has 0.125 mm (632 of 734 holes under 0.20), and the donor `watch1.kicad_pcb` has 0.142 mm (335 of 453), so **the donor order files do not meet it either**: do not upload them as they are. PCBWay lists 8 layers at under 1.0 mm as "high difficulty" and about 0.15 mm (6 mil) as its tightest inner-layer isolation ring, still above 0.125 mm. Either can be asked for a manual review.
**Fab replies, 2026-12-17.** JLCPCB (Fairy): the minimum via-hole-to-copper is 0.20 mm for a 0.15 mm drill, so P126 as designed is not accepted; minimum order 5 pcs; a PDF quote comes from uploading to the website and downloading the PI of an unpaid order. PCBWay (sales): wants an account, then a sales representative follows up with the quote and DFM feedback. Sunkey has not answered. **PCBWay quote, 2026-12-17:** the Advanced PCB form (the Standard form disables 8 layers at 0.8 mm) with P126 as 39×39 mm, 8L, 0.8 mm, 4/4 mil, 0.15 mm drill, matte black, white silk, ENIG 2U", vias resin-filled and capped gives US$591.01 for 5 pcs (11–12 days) plus US$26.55 DHL (price to the US default, Italy not set; "subject to review"). It sits unpaid in the cart as order W1209772AS1V1 with `KUT1_P126_RFQ_ONLY.zip` uploaded for review; nothing is paid. **Case price, JLCCNC instant quote, 2026-12-17 (mid-case only, `cnc/a10/midcase.step`):** 304 stainless, no finish, US$177.90 for 2 and US$420.95 for 5; aluminium 6061 with bead blast and anodize, US$42.71 for 1. Not yet quoted: the back, crown, axle, carrier and badge. **JLCPCB instant quote (calculator, no file, 2026-12-17):** Ø39 (39×39 box), 0.8 mm, black, white silk, ENIG 1 U", 5 pcs: 6 layers US$81.90, 8 layers US$139.90, before via-fill and tight-drill extras, which depend on the file. JLCPCB's minimum is 5 pieces; PCBWay's cheapest 8-layer quote was US$591.01. **Case, one set, JLCCNC instant quotes, 2026-12-17 (quantity 1, no finish):** mid-case 304 stainless US$101.26 (aluminium 6061 with anodize US$42.71); caseback POM black US$30.63; crown 304 stainless US$49.10; axle 304 stainless US$40.70; badge needs a manual quote. All-stainless set about US$222 plus the badge; aluminium mid-case and axle (US$18.04) with the POM back and stainless crown about US$140 plus the badge. JLCCNC shows US$20 and US$30 coupons. **Sunkey replied 2026-12-17** with a PDF quote (about US$550 for 5 pcs, the same price for 1, 3 or 5; read from the user, not by me), so it is no cheaper than PCBWay; **JLCPCB is the sponsor and the plan**, so P126 is being respun to JLCPCB's published limits: via hole to track or inner copper 0.20 mm, 0.15 mm drill with 0.25 mm land (epoxy filled and capped by default on 6+ layers), tracks 0.09/0.09 mm, copper 0.2 mm from the routed edge. At 0.20 mm P126 has 203 hole-clearance errors (142 tracks, 58 zone fills, 3 pads) and nothing else; `dfm/jlc_fix.py` is the first attempt at fixing them. JLCCNC: only 304 stainless, no titanium or 316L in the instant quote; a manual request for both was started on their site on 2026-12-17 but I could not confirm it was sent. **Mid-case wall check, 2026-12-17 (slices of `cnc/a10/midcase.step`, 0.25 mm steps):** from z 0.85 to 8.35 mm less than 3% of the material is thinner than 1.0 mm, so the body is machinable in 304 or 316L. Two places are thin: the bottom 0.6 mm (about 25–40% of the section is under 0.8 mm wide) and the top shoulder lip above z 8.6 mm (all of it under 0.8 mm wide, under 0.6 mm at z 9.35). Ask the shop about both, above all for titanium; widening the lip to 0.8 mm would remove the doubt. **Case: crystal bezel widened, screw chosen, 2026-12-17.** The thin wall seen in the slice check is the wall around the sapphire seat (r 21.35 to the outside, above z 8.6), not the board's clamp lip (that is r 19.04–19.9, 0.86 mm wide, 0.32 mm tall, and sits outside the PCB's r 18.84 copper keepout). In `a10.py` the bezel top is now 0.60 mm wide (it was 0.37) and 0.69 mm wide 0.14 mm below it; `a10.py` and `verify.py` pass (54 solids, no overlaps). Screw read from the CAD: low head Ø2.76 × 0.65, Ø1.6 shank, tap-core Ø1.22 (an M1.6 thread), 4.67 mm long in all, so **M1.6 × 5 mm, A2 or A4 stainless, low head**; SHOPPING.md's M1.2 screws are the donor case's. **O-ring groove check, 2026-12-17:** the groove was 1.42 mm wide with 0.45 mm walls on both sides and 72% fill. It is now r 20.435–21.685 (1.25 wide), 0.77 deep, for a 1.0 mm cross-section O-ring (about 23% compression, 82% fill), walls 0.535 mm; `verify.py` passes. The seal is untested and no water rating is claimed. SHOPPING.md now lists the M1.6 × 5 mm case screws. **JLCPCB respin, first Freerouting attempt failed, 2026-12-17:** `dfm/jlc_reroute.py` ripped up the 35 nets (1,979 segments) and let Freerouting redo them at 0.15 mm clearance: 20 passes left 13 connections open, and the saved result has 205 hole-clearance and 452 clearance errors and 19 unconnected items, so it is not usable. Freerouting held the rerouted tracks about 0.125 mm from via lands instead of 0.15. A second run at 0.20 mm clearance for those nets is in progress. P126 itself is unchanged. **Hirose FH34SRJ read, 2026-12-17 (the user's catalog PDF, Mar. 2025):** the FPC goes in from the side with the two tabs and lies flat; the contact tails and the actuator are on the far side. J603 on the main board has its tabs toward the rim and its pad row toward the centre, so a tail coming inward from the rim is **already the right way round; no 180° turn**. The catalog also says the land pattern is signal pads 0.30 × 0.80 mm, tabs 0.40 × 0.80 mm (x ±3.75) and 3.3 mm from pad centre to tab centre; the footprint in `watch1.pretty` had 0.9 mm pads and 0.6 × 1.2 mm tabs only 2.4 mm apart, so **the tabs were 0.9 mm too close to the pads**. `gen/footprints.py` and the library footprint are corrected; `dfm/j603_fix.py` applies it to a board (tabs move 0.9 mm out to y −17.65, corner radius 18.48 mm, inside the 18.84 mm clamp keepout). On P126 it leaves 8 solder-mask-bridge, 5 shorting and 3 clearance errors where tracks pass the new tab area, so the main board needs a small local re-route there; **P126 itself is not changed yet**. The catalog also confirms 0.3 ± 0.03 mm FPC thickness, gold plated, 1.5 mm uncovered tip and a 2.5 mm stiffener length. - JLCPCB 0.20 mm via rule, attempt 3 (dfm/jlc_nudge.py, via nudging, 14 passes): failed. Hole violations stayed ~201-206 while other errors grew 0 to 370; best pass = the untouched P126. Next: targeted local-router re-route of only the worst nets, or ask JLCPCB review about the few tightest spots.
- P127 (dfm/P127, 2026-12-17): P126 + J603 on Hirose's land pattern (j603_fix.py bug fixed: SetPosition dragged the pads), 4 dead 3V3_SW track pieces under the left tab replaced by one straight segment. DRC at the board's own rules: no errors; 0.20 mm via-hole rule NOT met (~200 spots, 0.02-0.07 mm short). dfm/P127/KUT1_P127_JLCPCB.zip = Protel-named Gerbers + 2 drill files for the JLCPCB cart review. Not uploaded.
- **Case material decision (2026-12-17):** CuSn8 bronze mid-case/crown/axle/badge, tan PEEK back. Open: CuSn8 and PEEK are not in JLCCNC's instant quote (they list brass H59, POM, nylon): ask Domenico/JLCCNC by manual quote (text in `hw/watch1/cnc/a10/QUOTE_REQUEST.md`). Fallback: brass H59 + natural POM. Weight: CuSn8 about 8.8 g/cm3, metal parts about 31 g (316L was 28.4 g). Strap-side wear: lacquer or none, wearer's choice.
- **JLCPCB cart (2026-12-17, user's account, user OK):** KUT1_P127_JLCPCB.zip uploaded, read as 8 layers 39 x 39; 5 pcs, 0.8 mm, black, white silk, ENIG 1 U", FR4 TG155, epoxy filled and capped vias, min via 0.15/0.25, Confirm Production file = Yes: **$191.05**, build 7-8 days, order (cart no.), saved to cart, NOT paid. Their review (via 0.20 mm rule) comes after checkout; no automatic DFM message yet.
- **6-layer trial (2026-12-17, to save cost):** P127 stripped of routing, cut to 6 layers (GND In1 and In4, pours on In3), full Freerouting 2.6.0 run, 40 passes allowed: 211 unrouted at start, 41/34/36/44 unrouted after passes 3-6 (about 5 min each), oscillating, killed at pass 6. The eight-layer board routes completely, so six layers does not work with this placement (earlier six-layer checkpoints also had 11-12 opens). Stay on 8 layers; saving comes only from coupons (about 153 USD).
- **Mail check 2026-12-17 (read-only, project senders):** Tailor Pixels (Scarlett): payment confirmed, ships 5 Jan 2027, DDP E-pack to Turin, arrives after 10 Jan; 3 bare TOH143XRT-01C panels packed securely. PCBWay Marketing (Evan, 7 Dec): Future Innovators Program, Individual Student Project track = 50% off eligible manufacturing, max USD 200 credit per project (PCB, PCBA, CNC, 3D print; not parts, shipping, tax); steps: register, upload Gerber/BOM/CPL, add to cart for order numbers, fill form on program page with student proof. PCBWay Services (Camellia, 17 Dec): asks the user to upload the inquiry through their own account; also a Christmas 50% student coupon page. JLCPCB Fairy: as logged above. Sunkey sent a corrected official price (number not read by me).
- **Sunkey official quote QUO-04301-SK1753 (17 Dec, PDFs read by me with the user's OK):** 8L 39x39, 0.8 mm, FR4-TG150, matt black, white silk, ENIG 1U" 25%, 0.15 POFV via, **hole to line 0.13 mm accepted**, panel 94x94 holds 4 (81.8%). 5 pcs: tooling/set-up 351.76 + fly probe 14.90 + surface finish 29.80 + resin plug 89.40 + DHL freight 43.06 = **USD 528.92**, 18 working days after EQ, valid 7 days, 100% prepayment. Same price for 1/3/5; 8 pcs cheaper if their panelization is accepted. Stack-up: 0.68 mm pressed, 0.8 mm finished.
- **A5 impedance check (2026-12-17, Sunkey stack-up, er 4.2):** ESP_ANT is 23.2 mm on B.Cu + 1.1 mm on F.Cu, both over 0.078 mm of 1080 prepreg to a ground plane (In1 / In6). At 0.11 mm it was about 54.5 ohm (35 um copper, Hammerstad); widened to **0.12 mm = about 52 ohm** (0.13 mm would be 50 ohm but breaks 0.10 mm clearance at (103.55, 105.25)). P127 board and JLCPCB zip rebuilt; DRC clean (only the J603 pin-1 silk circle). The JLCPCB cart still holds the older zip: re-upload before paying. LRA (J601) and speaker (J602) are wired pad pairs, no board change for the A10 parts. Still open: memory timing, antenna matching on the real part, crown sensor U603 vs A10 magnet.
- **Crown sensor check (2026-12-17, estimate only):** U603 TMAG5273A1 is at x +14.0 mm from centre; the crown magnet (ring OD 4.9, ID 2.84, 0.82 thick, axle axis z 3.3) is at x 22.62-23.44, so the gap is about 8.6 mm and the sensor sits about 2.5 mm above the axle axis. A solid N52 disc of that size gives about 4 mT on axis at 8.6 mm (axial formula; the ring and the off-axis position lower it, maybe 2 mT). The A1 part reads +-40 mT, so rotation angle is detectable but with little margin, and stray fields (speaker magnet, LRA, charging coil) are not modelled. Bench-test before freezing: either a larger/stronger magnet, or the TMAG3001 on the crown flex (a10 has `TMAG3001_space.step`) for a 2-3 mm gap.
- **6-layer trial 2 (2026-12-17):** same as trial 1 but with the 84 R/C 0201 parts flipped to the back (the cell gap is about 0.7 mm: board bottom z 5.25, cell top z 4.55; only 0201 fits). 207 unrouted at start; after passes 1/2/3: 74/65/48 unrouted (+10 violations, flipped parts hitting back pads), no better than trial 1 (41 at pass 3). Killed. JLCPCB calculator at 6 layers, 0.15 mm filled vias: 135.35 USD (about 97 with both coupons) vs 191.05 at 8 layers (about 153). Decision: stay on 8 layers for the first board. Back-side 0201 decoupling is a revision-2 idea (a 4.3 mm cell would give about 1.2 mm).
- **6-layer redesign, step 1 (2026-12-17, user asked for ~100 USD with the hole-free board kept):** full 30-pass Freerouting run (about 3 h) on /tmp/t6b (6 layers, 84 R/C 0201 parts on the back), log /tmp/t6b/fr2.log. If it ends with 0 unrouted, next: fix the 10 back-pad collisions, 0.20 mm via work, DRC, Gerbers, JLCPCB re-quote (calculator says 135.35 USD, about 97 with both coupons). If not, stay on 8 layers.
- **O-ring tolerance stack (2026-12-17, hand calc, not a water rating):** groove 1.25 wide x 0.77 deep, 1.0 mm FKM ring. With normal tolerances (groove depth +-0.05, ring +-0.08, face flatness 0.03) the squeeze runs **7.6% to 33.3%** and the groove can be **102% full** (ring has no room: pinching, high screw force). With groove depth +-0.03, flatness 0.02 and a +-0.05 precision ring: **13.7% to 29.5%, at most 94% full**, inside the usual 15-30% / under 90-95% band. So the CNC quote must ask for groove depth +-0.03 and the flat caseback face 0.02, and the ring must be a precision grade (+-0.05). Not verified on a part; the seal is still untested.
- **6-layer long run (17-18 Dec, 84 R/C 0201 on the back):** passes 1-6 left 74/65/48/41/46/40 unrouted (+10 violations), each pass 20+ min; it plateaued at about 40 like the run without back parts (34-44). Killed after pass 6. **Decision: the first board stays 8 layers.** A 6-layer board needs a re-placement (fewer nets or a bigger board), not a router run.
- **Tail bends (2026-12-18, `cnc/a10/a10.py`, picture `cnc/a10/tail_section.png`):** the old tail envelope had four 90-degree bends with a radius of about 0.1-0.2 mm (about 1x the 0.12 mm thickness; the usual rule for a flex bent once is 6-12x). Now it is an S-path of quarter circles with an **inner radius of 0.75 mm (6.2x)**: floor, 0.3 mm slope down into a new **pocket in the caseback** (y 9.8..18.1, 7.6 wide, floor -0.8 instead of -0.5), up between cell (r 17.5) and the caseback step (r 18.1) at r 17.7, out over the step at z 1.0, up the 0.4 mm gap beside the board edge at r 19.7, inward over the board to J603's outer face. 0.03 mm clearance to every neighbour in the 12 o'clock section (a script searched it; a first version of the search let the riser run backwards and wrongly said 0.3 mm radius fits: fixed). 8x (0.9 mm) does not fit. `verify.py` passes (54 solids, no overlaps); `layout.csv` J603 moved 0.45 mm to y 16.0 like dfm/j603_fix.py, so the tail's straight lead-in to the connector is only 0.64 mm (18.25 to 18.89): ask the flex maker whether that is enough. Bend radius is a rule of thumb, not a datasheet value: ask the flex fab for their minimum bend radius for 0.12 mm 2-layer with the stiffener ending before the first bend. The caseback pocket is a CNC change: add it to the quote request. `preview.py` names list was already stale (zip error) and is fixed (54 meshes).
- **FROZEN 2026-12-18 (user: finish, no more redesigns):** the main board is **P127** (`hw/watch1/kut1/dfm/P127/`, 8 layers, J603 on Hirose's land pattern, 0.12 mm antenna feed), J501 stays the bottom-contact OK-F302-31115 at (0, 15.2). The display jumper is designed after the displays arrive (on the flex order; a wrong jumper means remaking the small flex, not the board). The case is A10 as committed (bronze/brass + tan PEEK, 0.75 mm tail bends, caseback pocket). Only fixes for real errors from here on. What is left to finish:
  1. Order the main board: JLCPCB (191.05 USD, about 153 with coupons; re-upload `P127/KUT1_P127_JLCPCB.zip`; risk: the 0.20 mm via rule) or Sunkey (528.92 USD, accepts 0.13 mm). User decides and pays.
  2. Order parts and assembly for 2 boards (SHOPPING.md).
  3. After the displays (after 10 Jan): check the module, design the jumper, order the back flex + jumper.
  4. Case quote with QUOTE_REQUEST.md, then order.
  5. Bring-up: build the firmware on the PC (Zephyr), flash, test B12/B17/B18 on hardware.
- **P127 order files and pin check (2026-12-18):** `kut1/dfm/p127_order.py` writes `dfm/P127/order/watch1-bom.csv` (54 lines, every one with a part number) and `watch1-cpl.csv` (152 placements, same parts). It fills the receiver's (8xx) empty part numbers (Murata/Yageo/TI) and leaves C801/C802 (coil tuning) for hand-soldering after the coil is measured. Order Gerbers: `P127/KUT1_P127_JLCPCB.zip`. Netlist checks over 442 pins of 26 ICs: every ground/EP pin on a ground net, no supply pin open or grounded, no NC pin on a signal; 6 signal pins whose names differ from their nets, all on purpose (LDO/buck EN tied to their input, LSM6DSV16X CS high = I2C, BMM150 SCK = I2C clock, BQ51003 EN1/EN2 low = normal). NOT done: symbol pin numbers against the datasheets' pin tables for the hand-made parts (ESP32-S3-PICO-1, GW5A MBGA121, APS512 BGA24, the TI DSBGAs); only the BQ51003 has that check (`audit.py`). JLCPCB rotations: check every part in their placement preview.
- **Datasheet pin check (2026-12-18, STATUS A10's pin part): no errors found.**
  - BQ25180 (YBG-8), TPS22916 (YFP-4), TPS62840 (YBG-6): every ball's name matches TI's datasheet table; the footprints match TI's top views (TPS22916's figure is the same pattern turned 180 degrees, not mirrored). TPS62840 VSET to GND = 1.8 V (table 1) for 1V8_SW; TPS62841 VSET 2.87k = 0.95 V for the FPGA core (intended, POWER_PLAN.md).
  - ESP32-S3-PICO-1-N8R8: all 56 pins + EP match datasheet v1.2 table 2-1. GPIO33-37 and pin 28 (SPICS1) belong to the in-package octal PSRAM and are open on our board, as required; GPIO47/48 are free. Strapping: GPIO45 pulled low (R104) = 3.3 V VDD_SPI, which the N8R8 needs (table 1-1); GPIO0 pulled up (R202) = SPI boot; GPIO46 low at reset. Note: N8R8's PSRAM is rated to 65 C ambient (85 C with ECC on).
  - GW5A-LV25 MG121: all 121 balls of our symbol match `gen/gw5a25_mg121n.csv` (transcribed from Gowin UG985 1.9.5E on 2026-12-05); every VSS on GND, VCC on 1V0_SW (0.95 V), VCCIO on 3V3_SW / 1V8_SW. Gowin's own PDF needs a member login, so the csv itself was not re-checked against Gowin today.
  - APS512XXN-OBR-BG (BGA24): every ball matches AP Memory's x8 ball-out (A1 empty; CE# A3, CLK B2, DQS/DM C3, DQ0-7, VDD D1/E4, VSS C1/E5, the rest DNU), read from the APS256XXN-OBx9 datasheet (same package and x8 ball-out; the 512 Mb sheet did not download). No separate VDDQ, no reset ball.
- **PSRAM 512 Mb datasheets read (2026-12-18, apmemory.com):** APS512XXN-OB9 (our XXN family): x8 ball-out identical to our footprint. APS51208N-OBR (the other 512 Mb x8 part) has RESET# on A4 ("optional, internally tied") and NC/RFU where XXN has DNU: open on our board, so either part works. The XXN part is x8/x16: firmware keeps it in x8 mode. **Drawings:** `hw/watch1/drawings/` (case part sheets + assembly section, PCB fabrication drawing, schematic, copper, assembly, drill PDFs).
- **Manufacturer-drawing check (2026-12-18, the list the user forwarded):**
  - Display TOH143XRT-01C/-01CG2: datasheet (on the phone) gives the panel 39.15 x 39.23 x 0.52, touch assembly 40.48 x 41 x 0.7, active area Ø36.35; the CAD reserves Ø39.22 x 0.82. Receptacle on the back faces outward, pin 1 at the bottom: seen in Tailor Pixels' photos (`/sdcard/Download/TailorPixels_2026-12-08`). Jumper bend R0.5 (180 degrees, 50 cycles) and component zone 1.2 max from the DWGs (fit/display_fpc_2026-12-08.md; LibreDWG is no longer installed to re-read them).
  - Battery: **no supplier drawing** (PACK_REQUEST.md not sent; needs the user's OK and a supplier). Nominal 0.70 mm between the Ø35 x 4.8 envelope (top z 4.55) and the board (z 5.25): swelling headroom only if 4.8 is the end-of-life maximum, which the request asks for. SHOPPING still named the donor's rectangular EVE PL471822GH: corrected.
  - RX coil Würth 760308101208A: Ø10.3 ±0.3, 1.68 max incl. adhesive, leads Ø0.2, 25 ±2 long; the CAD envelope is Ø10.6 x 1.68 (features.py): matches. The leads' path from the caseback to J801 on the board is not modelled (like the cell leads).
  - Crown: **no threaded stem and no tube** in A10: a Ø0.98 axle turns in a Ø1.00 bore with a washer, and a magnet ring for the TMAG sensor. **The crown needs no seal (checked on the CAD 2026-12-18):** the Ø1.00 axle bore is blind, it stops at x 20.80 and leaves a solid 0.9 mm bronze floor (inner wall at x 19.9), so nothing passes through the case wall and the crown only turns on a screw outside it. The TMAG sensor reads the magnet through that floor. A stem and tube with an O-ring would only be needed for a crown that goes through the wall, which A10 does not have. The real water paths are the crystal and caseback O-ring (seal_proxy), the four caseback screws' blind holes, and the open speaker and microphone holes, which need the acoustic membranes (SHOPPING). No water rating until it is tested.
  - Crystals: front Ø42.5 x 1.0 sapphire in a Ø42.70 seat, rear Ø18.0 x 0.75 sapphire in a Ø18.20 seat, both **bonded** (0.10 / 0.15 adhesive layers), not compression gaskets; buy to these sizes.
  - Heights: PSRAM is **1.2 mm** (AP Memory: 6 x 8 x 1.2), the case model had 1.0: corrected in cnc/a10/layout.csv and kut1/courtyards.csv; verify.py passes (top 7.25 vs limit 7.26, 0.30 under the display). L101 1.2, L102/L103 1.0 (Murata), 0603 caps 0.95 envelopes: consistent.
  - GW5A-25: land pattern and power-up order not re-checked against Gowin (UG985/DS1103 need a Gowin login; Mouser blocks automated download).
  - 2D tolerance sheets for mid-case and caseback added to `drawings/case/KUT1_A10_part_drawings.pdf` (crystal seat, rim ledge, O-ring groove, crown bore, window seat, screw holes, ±0.02-0.05).
- **GW5A-25 MG121 against Gowin's own documents (2026-12-18, user logged in):** UG985 1.9.5E "Pin List MG121N" (xlsx): all 121 balls match our symbol (A2/A3/B1/C1 are listed twice, as SSPI and JTAG names; ours carries both). UG1101 1.2.8E: power balls identical; recommended land Ø0.25 at 0.5 pitch = our footprint; package 6.0 x 6.0, height A 0.86-1.06 (case reserves 1.1). DS1103 1.1.1E: no power-up order, only ramp rates 0.005-15 mV/us; VDDAM/VDDDM 0.87-1.0 (we 0.95), VDD12M 1.14-1.32 (1.2), VDDXM 2.375-3.465 (3.3); VEFUSE may be GND or open when eFuse is not used (ours GND: no AES key / eFuse writes ever).
Battery quote sent 2026-12-18: PowerStream GMT483533-PCB (Ø35 × 4.8 mm), 1/3/5 pieces to Italy, plus drawing, PCM, leads/NTC, UN38.3/MSDS. Open: 3.7 V vs 3.8 V/4.35 V LiHV (the UN38.3 report), which sets the charger's VBATREG. Waiting for their reply.

Case quote sent 2026-12-18 to JLCCNC (support@jlcpcb.com): CuSn8 first (closest bronze if not stocked), 316L and titanium gr 2/5 for comparison, PEEK caseback, 1/2/5 sets to Italy, tolerance and O-ring groove questions; zip of the five STEP files and the part drawings attached. Waiting for their reply. JLCPCB board order: board maker chosen (JLCPCB). The new KUT1_P127_JLCPCB.zip uploads and reads as 8 layers 39 x 39, but the cart session had logged out, so it is not saved; needs the user to log in, then settings 0.8 mm, black, white silk, ENIG 1 U", TG155, epoxy-filled capped vias, then pay.

JLCPCB cart updated 2026-12-18: the current KUT1_P127_JLCPCB.zip (with the 0.12 mm antenna) is order **(cart no.)**, 8 layers 39 x 39, 5 pcs, 0.8 mm, black, white silk, ENIG 1 U", TG155, epoxy-filled capped vias, min via 0.15/0.25, Confirm Production file = Yes: $191.05, 7-8 days, unpaid. The old Y2 item is deleted. The order is bare boards (no assembly); the BOM/CPL are not attached.

JLCCNC reply 2026-12-18 (Janine): no material answers, just "use the instant-quote page". I tried it (no login needed to upload): it takes STEP files and lists only Copper = brass H59 and copper T2, stainless = SUS304 only (no 316L), steel Q235/45#, plastics ABS/POM/Bakelite/PMMA/FR4/PA6/PC; **no CuSn8 bronze, no titanium, no PEEK**. Auto-quotes (reference only): midcase in brass H59 $49.35 (aluminium 6061 $37.04, SUS304 $88.79), caseback in aluminium $20.62, axle $18.04, badge (2.4 mm) manual quote only; UPS shipping about $25. Nothing was submitted. So bronze, titanium and PEEK need another shop or a manual quote; fallback is brass H59 + POM from JLCCNC.

Firmware 2026-12-18: hardware watchdog added (`CONFIG_W1_WATCHDOG`, default on with MCUboot, 10 s, fed once per main-loop pass), so a hung OTA image resets and MCUboot swaps the old one back (B18). Builds clean in the normal, KUT-1 and MCUboot variants; untested on hardware (check that light sleep does not trip it, and that long FPGA loads and NAND erases stay under 10 s).

Silkscreen 2026-12-19 (user spotted it): the art placer (`kut1/art_a10.py`) avoided pads but not part bodies, so the Bozkurt wolf, the Kün sun and runes lay under the PSRAM BGA U401 (5.4 mm²) and a rune line under J501 (2.1 mm²). Fixed: the placer now blocks every courtyard; the display side is only 11 % free, so "kut : Umay : Ötüken" and "Kün over teŋri" moved to the battery side. `check_design.py` now fails if art is in any courtyard or within 0.1 mm of a pad (14/14 pass). Gerbers rebuilt by the new `kut1/dfm/p127_gerbers.sh` (it reproduces the old zip exactly from the old board); only F/B silkscreen changed. The back flex was already clean. **Re-upload the zip to the JLCPCB cart.**

Crown 2026-12-19 (user OK): **U603 TMAG5273A1 is fitted** so the A10 turning crown is read. P127 copper and the JLCPCB Gerber zip are unchanged (the paste layer already had its pads); only the DNP flag (P127 board + prototype `sensors.kicad_sch`) and the order files changed: `dfm/P127/order` BOM +1 line, CPL +1 placement (U603 at 114.0, -99.8, top). `cnc/a10/verify.py`: U603 clears every A10 solid; its top is 0.05 mm under the display at TI's maximum SOT-23-6 height (about 0.3 mm typical). Driver `esp32/w1esp/w1_crown.c` (+ `src/crown.c`, overlay `crown@35`, `crown-int-gpios` on the expander's P0_3): Y/Z field, learns the off-axis ellipse while turning, 24 detents a turn, wake-on-turn in the chip's W&S mode with a threshold interrupt; `tests/esp32/test_crown.c` passes (1676 checks; wake after 20-115 degrees in the model). The face: crown forward = inbox / next item, back = games / back to the face. Not built for the ESP32 here (no Zephyr on the phone): run `make esp32_build` on the PC. The crown magnet must be **diametrically** magnetised (SHOPPING.md); the field at U603 is still an estimate (2-4 mT): bench-test.

Protolabs Network (hubs.com) instant quote 2026-12-18, user's account, nothing ordered or sent for review (quote 49B1J2BQM-V1): midcase 1 pc, ISO 2768-m, as machined: **Phosphor Bronze CuSn8 (C52100/CW453K) US$487.16, stainless 316/316L US$401.14, aluminium 6061 US$329.25**. Caseback in aluminium US$266.76; in PEEK (plain or 30% glass) no instant price (manual review; default colour Black, we want natural). Crown, axle and badge get no instant price either ("critical DFM limitations": 2.7 x 6.2 mm crown, 0.98 mm axle, 0.2 mm badge) and need "Request review". Lead time 11-21 business days; Protolabs covers customs and duties into the EU. Email not verified yet (needed to order). The 1-piece prices are prototype prices and drop sharply with quantity.

Case quote #2 sent 2026-12-18 via the mail MCP (first use of send_mail) to PCBWay's quote desk (service37@pcbway.com): CuSn8 as a custom material, 316L alternative, natural PEEK back, 1/2/5 sets to Italy, small-part and tolerance questions, zip attached. PCBWay's online CNC list has 316L but no bronze (copper C110, brass C360 only), and its form is request-for-quote only (no instant price). I found no verified sales addresses for other shops (web search showed none), so none were emailed.

PCBWay online CNC form (2026-12-18): all 5 STEP files uploaded; midcase, crown, axle and badge show RFQ only (no auto-quote, 3D render failed), back shows $54.03 in SUS304 (aluminium $37.52) plus about $26.55 DHL. Real price only after "Submit Request" or the emailed reply. Not submitted.

2026-12-18: PCBWay sponsorship application published (project page "KUT-1: open-source smartwatch with FPGA voice AI and a titanium CNC case", asks for the titanium case set machined). JLCPCB sponsorship goes through the Brand Advocate Google Form (category Student); not yet sent, needs the user full name and country. Titanium replaces the bronze plan if the sponsorship lands; the A10 geometry is unchanged.

2026-12-18: PCBWay online form prices only the caseback in titanium: $55.46 Gr5 (TC4), aluminium $37.52. Midcase, crown, axle and badge are still RFQ, so the $55 is not the whole case. Follow-up email sent to PCBWay asking for all five parts in titanium, small-part feasibility, screws in titanium, tolerances.

Audit 2026-12-18 (P127 DRC with KiCad 9, BOM vs CPL, net and I2C checks, firmware and docs greps; not every file read):
- R106 (10k on the charger TS) is NOT on the P127 board, but SHOPPING.md and STATUS.md say it is a DNP footprint. The charger firmware sets TS_EN=1 (IC_CTRL 0x87), so a cell without an NTC wire will never charge. Fix: make sure the cell has an NTC on J101.3, or write IC_CTRL 0x07 (TS_EN 0) in esp32/w1esp/w1_charger.c.
- Firmware charges to 4.20 V (VBAT_CTRL 0x46), safe for a 3.7 V cell and for a 3.8 V/4.35 V cell (less capacity). No change needed before the cell is confirmed.
- BOM (54 lines) has no LCSC part numbers; JLCPCB assembly must match by manufacturer part number or the numbers must be added.
- DRC: 0 unconnected; one dangling 3V3_SW stub at (94.95, 83.35) and one silkscreen-clipped-by-mask on J603 (97.25, 85.90), both warnings; the 183 library warnings are only because KiCad has no library tables here.
- I2C addresses do not collide (TCA6416A 0x20, BMM150 0x12 (CSB A5 high, SDO C1 low), LSM6DSV16X 0x6B, MAX17048 0x36, BQ25180 0x6A, MAXM86161 0x62, MAX30208 0x51). Pull-ups R601/R602 2.2k.
- Stale docs: BATTERY.md, PARTS_CHECK.md, POWER_PLAN.md and SYSTEM_CONTRACT.md still describe the EVE PL471822GH 240 mAh cell, a BQ25120A and a 6-layer board; the design is BQ25180, a round Ø35 cell and 8 layers.

TODO before JLCPCB assembly: add LCSC part numbers (a "LCSC Part #" column) to hw/watch1/kut1/dfm/P127/order/watch1-bom.csv, or confirm each line matches by manufacturer part number in their BOM tool. Not needed for the bare-board order. The PSRAM (APS512XXN) is not at LCSC: buy it elsewhere and send it, and mark it DNP in the BOM.

Next: decide between asking Sunkey (0.10 mm published) and a 0.20 mm respin.

**Quote requests sent 2026-12-17** (P126 CAM zip, asking whether each fab can build 0.125 mm via-hole clearance as drawn): Sunkey (sales@sunkeypcb.com), PCBWay (service@pcbway.com), JLCPCB (support@jlcpcb.com). Replies pending; check the Gmail Sent folder, subject "Quote and DFM check".

**Art restored 2026-12-17:** the Turkic silkscreen (runes, Bozkurt, Kün, world tree, Umay) had been dropped from both A10 boards; `hw/watch1/kut1/art_a10.py` re-adds it to the main board (legend only) and the back flex. The case marks (`cnc/a10`) were never removed.

**KUT-1 P126, quotation only.** Hole-free, screwless Ø39 board clamped at its rim by the A10 case; [P126](../../hw/watch1/kut1/dfm/README.md) clears the clamp band of outer copper (keepout rule r > 18.84 mm) and keeps 188 placements, 734 vias. Measured hole clearance is 0.125 mm. Sunkey is a potential fabricator pending DFM and cost confirmation. The JLCPCB 0.20 mm screen still fails. No orders or supplier messages sent.

**KUT-1 electrical review updated.** Eight-layer main PCB (`routed8/`, archived on Google Drive) closes all 12 opens on the earlier six-layer checkpoint. KiCad reports zero DRC or parity issues under the project settings. Three ERC warnings remain. A separate 0.20 mm hole-clearance check fails, and the stack is provisional. Main board geometry and 188 footprint reservations still fit A10 nominally. Resolve fabrication constraints, timing, RF, legacy peripherals, flex, receiver tuning and cell approval before build. No manufacturing or powered testing release. Donor order files below do not apply.


## History: what went wrong and what was done about it

Found and fixed (2026-12-09, a read of every document and a silkscreen
check; "The 2026-12-08 audit", its follow-up, below):

- **The silkscreen was never checked by DRC:** both projects set
  `silk_over_copper`, `silk_overlap`, `text_height` (and on the flex
  `silk_edge_clearance`) to "ignore", so "0 DRC errors" left the art out.
  They are errors now; both boards pass. A geometric check of every
  silkscreen shape against pads, holes, vias, courtyards and the edge found:
  the flex's wolf (LOGO1) was a hand-typed 14-point polygon that printed as
  a blob (now the traced howling wolf, as on the main board); AE201's
  outline came 0.14 mm from the edge (removed); J701's pin-1 dot sat on
  the tail's edge (moved above pin 1).
- **The flex's tail would have been too thick for J603:** the docs asked
  for a 0.30 mm stiffener on the 0.12 mm flex (0.42 mm); the FH34SRJ takes
  a 0.3 mm FPC. Now: 0.30 ± 0.03 mm in all at the fingers (≈0.18 mm of
  stiffener), in README, SHOPPING and PCBWAY_APPLICATION.
- **The 4 o'clock microphone's sound hole was 1.5 mm off its port** after
  `5127e90` turned it straight; now turned 160° with the hole on the port
  (0.0 mm), the flex cut at r 1.8 mm round the screw boss.
- **Vias in J501's and U606's 0.20 mm pads** (open item 9, which said 3 on
  J501; there were 6): `gen/padvias.py` moved 5 out of their pads, and
  widened the 4 boxed-in ones' pads to the via's 0.25 mm (all of U606's
  balls to 0.25 mm, JLCPCB's smallest BGA pad).
- **The flex had vias in the MAXM86161A's and capacitors' pads** (not
  filled on a 2-layer flex): via keep-outs over them; only U702's two
  remain.
- **The shopping list named an Ø8 LRA** (1.8 V rms) that fits nowhere in
  the measured case; back to the Ø6 VG0625001U that the board and the
  DRV2605L settings are made for.

Found and fixed (2026-12-08 audit, details in "The 2026-12-08 audit" below):

- **PCB & backflex mechanical/layout fixes (2026-12-08 pass 2):**
  - Replaced `J603` (`Amphenol F32Q`, `2.00 mm` tall) with `Hirose
    FH34SRJ-12S-0.5SH(50)` (`LCSC C424659`, `1.00 mm` tall, dual-contact
    back-flip, `8.0 × 3.8 mm`) at `(0.0, 12.1, rot=0, B.Cu)` — completely
    clear of the charging pins in X/Y (`y ≤ 14.3` vs `14.4 mm`) and Z
    (`+0.60 mm` margin), with `12/12` pin-for-pin X+net alignment to `J701`.
  - Moved `J501` (`OK-F302-31115`) to `(0.0, 15.2, rot=0, F.Cu)` (south
    of the display module's `10.6–12.9 mm` back receptacle, verified with
    Tailor Pixels' 2026-12-08 photos; 4 free `OK-F302-31115` connectors +
    2 spare `26.65 mm` cables included in PI `20261208898`).
  - Fixed `backflex.kicad_pcb`: rounded all concave 90° interior corners
    (`R = 0.8 mm`), added via-keepout zones so `J701` gold fingers and
    `U703`/`U704` mic pads have **0 via-in-pads**, and aligned `J701`
    (`rot=180`) 12/12 with `FH34SRJ`.
  - Re-routed both boards with Freerouting 2.6.0 (**score 1000.00, 0
    unrouted, 0 DRC errors, 0 ERC errors, 0 `fit.py` clashes, 0 silkscreen
    pad overlaps**) and re-exported `hw/watch1/fab/` and
    `hw/watch1/backflex/fab/`.
- **Main board silkscreen overlaps (`4793b7e`):** repositioned original Old
  Turkic silkscreen art in `hw/watch1/gen/art.py` to 0 pad/body overlaps
  (`max_r = 18.63 mm` on `19.55 mm` radius board), bundled
  `NotoSansOldTurkic-Regular.ttf` (SIL OFL) in `hw/watch1/art/`, and added
  `os._exit(0)` to avoid KiCad 9 SWIG shutdown double-free.
- **Back flex silkscreen, wolf relocation & `LOGO1` tofu-box fix:**
  replaced live-font Old Turkic text in `LOGO1` / `KUT1_Logo.kicad_mod` /
  `gen/footprints.py` (which exported `▯▯▯` boxes when the system font was
  missing) with filled polygon outlines (`W["kut"]`, authentic RTL order),
  hid clipped/colliding component reference designators, moved the
  *Bozkurt* wolf on `B.SilkS` from `(0.0, −7.3)` (floating outside the
  board after the Dec 7 tail move) to `(0.0, 9.6)` centered on the
  6 o'clock tail, and re-exported `hw/watch1/backflex/fab/backflex-gerbers.zip`.
- **ESP32 `MAX30208` address & `PCF85063` collision:** updated
  `esp32/boards/kut1.overlay` from `skin@50` to `skin@51` (`R609 = 100 kΩ`
  pulls `GPIO0`/`TEMP_INT_N` HIGH over the `1 MΩ` internal pull-down) and
  guarded `PCF85063` RTC (`0x51`) probes/writes in `esp32/src/hal.c` behind
  `#if !DT_NODE_EXISTS(DT_NODELABEL(w1_skin))` so KUT-1 never reads/writes
  `MAX30208` registers as a clock (preserving Waveshare 1.43 behavior).
- **ESP32 firmware bugs:** fixed `sspi_end()` SPI2 lock/CS leak on
  mid-bitstream error in `esp32/src/hal.c`, closed the `k_yield()`
  wake-hold race in `esp32/src/sleep.c` before `esp_light_sleep_start()`,
  and unmasked `BQ25180` `FLAG0[7]` (`W1_CHG_F_TS` thermal/NTC fault) in
  `w1_charger.h` / `w1_charger.c` (`0x1F → 0x9F`) and `test_charger.c`.
  Also corrected the `IO46` strapping-pin comment in `kut1.overlay`.
- **Case model, ordering docs & presentation box:** updated
  `hw/watch1/gen/shell.py` heights (`F32Q` `1.2 → 2.0 mm`,
  `ESP32-S3-PICO-1` `1.0 → 1.06 mm`), removed false `HDI 1+4+1` /
  microvia claims from `PCBWAY_APPLICATION.md` and `hw/watch1/README.md`,
  updated `SHOPPING.md` (`Ø39.1 mm`, `EVE PL471822GH` cell, `R106` DNP,
  and speaker purchase hold), and resized the external Kam Drum 3D viewer
  (`/sdcard/Download/Kut1_Kam_Davulu_3D_Viewer.html`) from the old
  `Ø36.1 mm` PCB to `Ø39.1 mm` and the watch ref to `Ø43.2 × 11.6 mm`.

Also fixed (2026-12-07/08), outside the audit:

- **The ESP32 light-sleeps (fixed 2026-12-08):** with the screen and the
  FPGA off it sleeps between the BLE connection's events
  (`esp32/src/sleep.c`, a patch to the Espressif hal applied by `make
  esp32_patches`). On the Waveshare board: 0.197 W against 0.260 W awake,
  the phone stays connected, notifications and the button wake the
  screen. Still open: the ESP32's own sleep current on KUT-1's VBAT (the
  model assumes 1.5 mA), the 32.768 kHz crystal as the radio's sleep clock
  (the main crystal stays on now), and the USB console, which drops while
  the chip sleeps and comes back as a new port. Correction: the 18 mA
  "frozen" reading of 2026-12-07 (commit 435376f) was a firmware that
  never booted, not light sleep (`BATTERY.md`).
- **CoreMark's board timer (fixed 2026-12-07):** the board build counted
  time as mtime × 75 in 32 bits, which wraps after 57 s, so a 64 s run
  reported 6.6 s. It now counts the CLINT's 1 MHz mtime itself
  (`CM_TIMER_US`, board build only): the same run gives 63.9 s and 234.7
  CoreMark on the HOME image at 75 MHz (3.13 / MHz; the README's 248 is the
  GAME image in simulation).

Found and fixed (2026-12-06/07):

- **The case model was wrong by 1.5 mm in depth.** The first model put the
  floor at 9.3 mm; re-measured from the rim, only the heart-rate window is
  that deep and the floor is 7.5–8.2 mm. The round Ø35 cell no longer fit,
  and the board was re-laid out (Ø39 mm) around a flat cell.
- **The first cell was too expensive.** LPHV451820: USD 290 for five, most
  of it shipping, and only 200 mA continuous. Dropped for the PL471822GH
  (≈ €10).
- **Positions read from one photo were off by up to ≈1 mm.** The coin motor
  pocket was 1.1 mm from where the model had it, and a cut was planned that
  turned out to be unnecessary. A second photo (the card test), fitted on
  five shared features, corrected it. Lesson: check fits in the real case
  (cards, templates) before trusting photo-derived positions.
- **Audit faults on the boards:**
  - The back flex's tail would not have connected: J603 (Amphenol F32Q) has
    its contacts on the connector's top, which faces the floor under the
    board, while the tail's fingers were on the flex's top layer (facing the
    board) and in mirrored order. The fingers are now on the bottom layer,
    contact 1 under pad 1.
  - The panel's six MIPI pins were left open; the maker's QSPI wiring
    grounds pins 23–31. Now grounded.
  - The compass was fitted but its decoupling capacitor was still marked
    not fitted, 22 mm away. Fitted, 1.2 mm from it.
- **Routing:** several runs left 1–4 nets unrouted around the display bus
  and the 1.8 V buck. U106 turned half a turn, the LRA left the power net
  class, and a few tracks were nudged by hundredths of a millimetre.
- **Tools:** `soc_timing.py` counted a seed whose routing had crashed as a
  55 MHz result; such a seed is now replaced. `tools/battery.py` still
  assumed the old 200 mAh cell.
- **Docs:** the README and the system contract still described the old 46 mm
  pilot case, the Qi coil and the old charger; brought up to date.
- **A wrong reason, kept in a commit message:** commit 03165c6 says the
  VBAT capacitors are for Wi-Fi bursts. The firmware has no Wi-Fi; the peaks
  are the FPGA domain, the radio and the display (fixed in the files).

### Commits of 2026-12-07/08

From the re-measured case to this page: 329d255 (case model) … ea789af,
34996f6, 35d062b (cell search), 825657b (main board re-laid out), 7ad16b2
(back flex), f06b8ab, f3f8690, e9f7641, 9590d69 (cell search),
023c2f3 (PCBWay text), 2a4dce3, 11b26ae, cb6dcc2 (cell place),
3163699 (button switch), 7140d95, 1eee76f (antenna), 03165c6 (compass and
VBAT bulk), e827213, f3c4ab9 (audit fixes), 89d498d (battery life),
fe23ea2 (timing script), d0c4ecc (timing re-run).

### The 2026-12-08 audit

Audited at commit **`4793b7e`** (`watch1` branch) covering the main PCB, back
flex, case measurements, Kam Drum (*Kam Davulu*) presentation box, FPGA RTL /
timing / pinouts, RISC-V CPU (`v1` and `v2`), ESP32-S3 firmware / devicetree,
and ordering/project documentation.

**Verification tools and primary sources used:**
- `kicad-cli` 9.0.8 (DRC/ERC, Gerber/drill export, 3D raytraced renders)
- `pcbnew` Python geometric, courtyard, via-in-pad, and netlist checks
- `verilator` 5.032 strict lint (`--lint-only -Wall`)
- `nextpnr-himbaechel` timing logs in `build/`
- Official manufacturer datasheets: TI (`TCA6416A`, `BQ25180` `SLUSE99C`,
  `TPS63900` `SLVSET3D`, `TPS62841`, `TPS62840`, `TPS22916`, `TLV741P`,
  `SN74CB3Q3245`), Amphenol ICC (`F32Q-1A7H1-11012`), Tailor Pixels
  (`TOH143XRT-01CG2`, `CO5300`, `CST820`, `OK-F302-31115`, QSPI init `.txt`),
  Analog Devices (`MAX30208`, `MAXM86161`), and Espressif (`ESP32-S3-PICO-1`)
- Presentation box source: `/sdcard/Download/Kut1_Kam_Davulu_3D_Viewer.html`

> Earlier silkscreen work committed separately in **`4793b7e`**: reverted
> expanded motifs back to the original Old Turkic silkscreen art only,
> repositioned `watch1.kicad_pcb` (`F.SilkS` & `B.SilkS`) to **0 pad overlaps
> and 0 component-body overlaps** (`max_r = 18.63 mm` on `19.55 mm` radius
> board), bundled `hw/watch1/art/NotoSansOldTurkic-Regular.ttf` (SIL OFL) with
> fallback lookup in `gen/art.py`, and added `os._exit(0)` to avoid KiCad 9
> SWIG shutdown double-free after `board.Remove()`.

---

#### Summary Table

| # | Severity | Area | Finding | Status (2026-12-08) |
|---|---|---|---|---|
| 1 | **Critical** | Main PCB / Case | `J603` (`F32Q-1A7H1-11012`) is `2.00 mm` tall (not `1.20 mm`) — hits charging pins by `−0.40 mm` and exposes pins 1–12 over 5 V / GND | **Fixed** (swapped to `1.0 mm` `FH34SRJ-12S-0.5SH(50)` `C424659` at `(0, 12.1)`; `fit.py` 0 clashes, 12/12 `J701` match) |
| 2 | **Critical** | Back Flex | 7 through-hole vias inside `J701` gold ZIF fingers; unfilled via-in-pad on `U702` (2) and `U704` (2); sharp 90° interior corners | **Fixed** (`0` vias in `J701`/`U703`/`U704`; `R = 0.8 mm` interior fillets; `U702` 2 center LGA vias unavoidable on 2L flex) |
| 3 | **Critical** | Back Flex | `LOGO1` exported `▯▯▯` tofu boxes (live font missing); *Bozkurt* wolf floated outside board at `(0, −7.3)`; clipped/colliding refs | **Fixed & re-exported** (`backflex-gerbers.zip`) |
| 4 | **Critical** | ESP32 / DT | `MAX30208` (`U702`) boots at `0x51` (not `0x50` via `R609 = 100 kΩ`), colliding with unconditional `PCF85063` RTC (`0x51`) reads/writes in `hal.c` | **Fixed** (`kut1.overlay` + `hal.c` guard); interrupt-mode check open |
| 5 | **Critical** | Box | Kam Drum 3D viewer modelled old `Ø36.1 mm` PCB (`ID 36.12 mm` gasket) vs current `Ø39.10 mm` PCB, and `Ø46 × 10.8 mm` watch vs `Ø43.17 × 11.6 mm` | **Fixed** in `/sdcard/Download/Kut1_Kam_Davulu_3D_Viewer.html` |
| 6 | **Critical** | Main PCB / Display | `TOH143XRT-01CG2` folded receptacle collides with `J501` at 6 o'clock (already tracked in `display_fpc_2026-12-08.md`) | **Fixed** (`J501` moved to `(0.0, 15.2)` south of `10.6–12.9 mm` panel receptacle; verified with Tailor Pixels 2026-12-08 photos) |
| 7 | **High** | Main PCB | 240 SMD via-in-pads (`0.15/0.25 mm`); overhang on `J501` (`0.20 mm`), `U606` (`0.20 mm`), `U201` (`0.22 mm`) | **Fixed 2026-12-09** (`gen/padvias.py`: 5 vias moved out, 4 boxed-in pads widened to 0.25 mm); POFV still mandatory for the BGA/LGA via-in-pads |
| 8 | **High** | Shopping / Case | `AS01508MS-SC11-WP-R` speaker (`15 × 11 × 3 mm`) is `2.3 mm` longer than donor box outside (`11.0 × 12.7 × 3.7 mm`) | **Fixed** (replaced with `PUI Audio AS01008MR-2-R` `Ø10.0 × 2.90 mm` `8 Ω`, or reuse donor speaker; `kart_sablonu_1-1.pdf` refreshed) |
| 9 | **High** | Power (`U101`) | `BQ25180` `BQ_SYS` bypassed (loads on `VBAT`): `ITERM = 10 mA` cannot terminate while awake; no ship-mode disconnect | **Documented** (architectural trade-off) |
| 10 | **High** | Power (`U103`/MLCC) | `TPS63900` `400 mA` max continuous margin; `C116–C119` `47 µF 0603 6.3 V X5R` lose ~80–85% at `4.35–4.4 V` (~30–40 µF effective) | **Documented** (manage concurrent peaks) |
| 11a | **High** | ESP32 FW | `w1_charger.c` masked out `BQ25180` `FLAG0[7]` (`TS_FAULT` thermal / open-NTC fault) via `f0 & 0x1F` | **Fixed** (`W1_CHG_F_TS`, `0x9F`, `test_charger.c`) |
| 11b | **High** | ESP32 FW | `hal.c` `sspi_end()` skipped `w1_gowin_end()` on mid-stream `w1_gowin_data()` failure, leaking SPI2 lock & `FPGA_SSPI_CS_N` | **Fixed** (`hal.c`) |
| 11c | **High** | ESP32 FW | `sleep.c` `try_sleep()` did not re-check `atomic_get(&awake)` after `k_yield()` and timer math before entering light sleep | **Fixed** (`sleep.c`) |
| 11d | **Medium** | ESP32 DT | `kut1.overlay` misleading `IO46` comment (claimed external pull-down; `R612` is on `I2S_DIN`, not `I2S_DOUT`) | **Fixed** (`kut1.overlay` comment) |
| 11e | **Medium** | ESP32 DT | `kut1.overlay` sets `single-line;` SPI for the 466×466 AMOLED (4× slower than QSPI) | **Open** (bring-up optimization) |
| 12 | **High** | FPGA Timing | `build/gbc/console_timing/summary.txt` (Nov 14) fails seed 1 (`73.31` vs `76.93 MHz`); `psram_phy.sv` `clk ↔ clk90` (`3.33 ns`) unconstrained | **Documented** in this page; **timing fix open** |
| 13 | **Medium** | Case Model | `U201` (`ESP32-S3-PICO-1`) modelled at `1.00 mm` instead of `1.06 mm` datasheet max; `L101` is `1.20 mm` vs `TOP_PARTS = 1.10 mm` | `U201` **fixed** in `shell.py`; `L101` (`0.20 mm` gap) noted |
| 14 | **Medium** | Docs | `SHOPPING.md` listed abandoned `Ø35 mm` LiPo, `Ø36 mm` board, non-DNP `R106`; `PCBWAY_APPLICATION.md` & `hw/watch1/README.md` requested HDI `1+4+1` | **Fixed** |
| 15 | **Medium** | Docs / CPU | this page cited `RV32IMA` compliance (applies to `v1` `top_pipe.sv`); `v2` (`w1_core.sv` in `watch_top.sv`) is `RV32IM_Zicsr_Zifencei` | **Fixed** in this page |

---

#### Fixes Applied on 2026-12-08

##### 1. Back Flex Silkscreen, Wolf Relocation & `LOGO1` Polygon Outlines
- **`hw/watch1/watch1.pretty/KUT1_Logo.kicad_mod`** & **`hw/watch1/gen/footprints.py`**:
  Removed the live-font `(fp_text user "𐱃𐰆𐰸" ...)` object that used `Noto Sans
  Old Turkic` (which substituted `DejaVu Sans Book` and rendered three tofu
  boxes `▯▯▯` in Gerber exports whenever the font was not installed system-wide,
  and stored the glyphs pre-reversed as `[AT, O, OQ]`).
- **`hw/watch1/gen/flex.py`**: Added `f.Reference().SetVisible(False)` after
  `f.SetReference(ref)` so clipped/overlapping component designators stay hidden
  on regeneration.
- **`hw/watch1/gen/art.py` (`flex_board()`)**:
  - Hides footprint silkscreen references and deletes any legacy live-font Old
    Turkic `PCB_TEXT` inside `LOGO1` **before** `clear(board)` (working around
    KiCad 9 SWIG's invalidation bug when iterating footprints after
    `board.Remove()`).
  - Draws `W["kut"]` (`𐰸𐰆𐱃`, authentic RTL order) as filled polygon outlines on
    `F.SilkS` at `(-1.2, 13.0)`, height `1.25 mm`, `rot = -90`.
  - Relocates the *Bozkurt* `wolf(4.2)` on `B.SilkS` from `(0.0, -7.3)`
    (floating outside the board outline since the Dec 7 move of the tail from
    12 o'clock to 6 o'clock) to `(0.0, 9.6)` centered on the 6 o'clock tail.
  - Preserves **only the original motifs** (`kut`, `umay`, `teŋri`, *Bozkurt*).
- Regenerated **`hw/watch1/backflex/backflex.kicad_pcb`** and
  **`hw/watch1/backflex/fab/backflex-gerbers.zip`** (`6` BOM lines, `10`
  placements). Verified visually in local KiCad 9.0.8 renders with **0 font
  warnings**, crisp outlined `kut` runes, centered *Bozkurt* wolf, and no
  clipped/colliding refs.

##### 2. ESP32 Firmware & Devicetree
- **`esp32/boards/kut1.overlay`**:
  - Changed `w1_skin: skin@50` (`reg = <0x50>`) → **`w1_skin: skin@51`**
    (`reg = <0x51>`) because `GPIO1 = GND (0)` while `GPIO0` (`TEMP_INT_N`) is
    pulled up to `3V3_AO` via `R609 = 100 kΩ`, overcoming `MAX30208`'s internal
    `1 MΩ` pull-down (`3.3 V × 1000 / 1100 = 3.0 V` HIGH).
  - Corrected the `IO46` comment: there is no external pull-down on `I2S_DOUT`
    (`R612` is on `I2S_DIN`); reset state relies on ESP32-S3's internal weak
    pull-down (verify `MAX98357A` `DIN` leakage at bring-up).
- **`esp32/src/hal.c`**:
  - Guarded `PCF85063_ADDR` (`0x51`), `rtc_bus`, `days_from_civil()`,
    `rtc_load()`, and `rtc_save()` under
    `#if !DT_NODE_EXISTS(DT_NODELABEL(w1_skin))` (with no-op stubs in `#else`)
    so KUT-1 never probes `MAX30208` as an RTC or writes BCD clock bytes into
    `MAX30208` registers `0x00` and `0x04..0x0A`, while preserving Waveshare
    1.43 behavior unchanged.
  - Fixed `sspi_end()`: once `w1_gowin_begin()` succeeds, **always** call
    `w1_gowin_end(&g, e == 0)` even if a `w1_gowin_data()` chunk fails
    mid-stream (preserving the first error `e`), preventing permanent SPI2 lock
    and stuck-LOW `FPGA_SSPI_CS_N`.
- **`esp32/src/sleep.c`**:
  - Re-checks `if (atomic_get(&awake)) { return 0; }` inside `try_sleep()` right
    before `esp_sleep_enable_timer_wakeup()` / `esp_light_sleep_start()`,
    closing the race window after `k_yield()` and timer computation.
- **`esp32/w1esp/include/w1_charger.h`**, **`esp32/w1esp/w1_charger.c`**,
  **`tests/esp32/test_charger.c`**:
  - Added `W1_CHG_F_TS = 1u << 7` (`BQ25180` `FLAG0[7] TS_FAULT`: battery
    hot/cold or NTC open) and widened the mask in `w1_charger.c` from
    `f0 & 0x1F` to `f0 & 0x9F`. Updated `test_charger.c` (`0x90` →
    `W1_CHG_F_TS | W1_CHG_F_VINDPM | W1_CHG_F_TIMER`).

##### 3. Case Height Model & Documentation
- **`hw/watch1/gen/shell.py`**: Updated `Amphenol_F32Q-1A7x1-11012` height from
  `1.2` → **`2.0 mm`** and `ESP32-S3-PICO-1` height from `1.0` → **`1.06 mm`**.
- **`hw/watch1/SHOPPING.md`**: Updated main board diameter (`Ø36 → Ø39.1 mm`,
  standard through-hole vias + mandatory POFV), replaced abandoned `Ø35 × 3.2 mm`
  round LiPo (`LPR323535`) with **`EVE PL471822GH`** (`23.4 × 17.5 × 4.6 mm`,
  `240 mAh`, `3.85 V` LiHV), marked **`R106` DNP** when using an NTC cell, and
  flagged **`AS01508MS-SC11-WP-R` as HOLD / DO NOT BUY YET**.
- **`hw/watch1/PCBWAY_APPLICATION.md`** & **`hw/watch1/README.md`**: Removed
  inaccurate `"6-layer HDI (1+4+1)"` / microvia claims (Gerbers contain **0
  microvias**, all 456 vias are `0.15/0.25 mm` through-hole with POFV), updated
  `J603` height to `2.00 mm` with the charging-pin collision warning, and noted
  the 2-layer flex POFV / `J701` via-in-finger caveats.
- **this page**: Updated status table (`v2` `RV32IM_Zicsr_Zifencei`
  vs `v1` `A` extension; `console_timing` failure), logged all 2026-12-08 fixes,
  and added the new pre-order blockers.

##### 4. External Presentation Box (`Kam Davulu` 3D Viewer)
- Updated **`/sdcard/Download/Kut1_Kam_Davulu_3D_Viewer.html`** (lives outside
  the git repository) in place:
  - PCB disc `mPcbBody` / `mPcbTop`: `r = 18.05` → **`19.55 mm`** (`Ø39.1 mm`).
  - Silicone gasket `mGasket`: `ID = 36.12` → **`39.20 mm`** (`r = 19.60 mm`),
    `OD = 39.96` → **`42.96 mm`** (`r = 21.48 mm`).
  - Acrylic capsule `mCapBase` / `mCapLid`: `ID = 40.0` → **`43.0 mm`**,
    `OD = 45.5` → **`48.5 mm`** (`r = 24.25 mm`), shifted center `X = +28` →
    **`+26.5 mm`** (`5.90 mm` from capsule body / `5.65 mm` from `Ø49.0 mm` EVA
    bore to `r = 56.65 mm` top bevel).
  - Watch reference `mWatch`: `Ø46 × 10.8 mm` → measured Zeblaze GTR 3 Pro
    **`Ø43.2 × 11.6 mm`** (`r = 21.6 mm`, `Z = 24.1..35.7 mm`, screen
    `r = 18.8 mm`, lid ceiling `Z = 38.5 mm` gives `2.8 mm` clearance above
    bezel top), shifted `X = -27` → **`-28.0 mm`** (`7.05 mm` from watch bezel
    / `6.40 mm` from `Ø44.5 mm` EVA bore to `r = 56.65 mm`, `7.75 mm` EVA bore
    bridge, `6.95 mm` crown-to-capsule clearance).
  - `buildEvaTopCanvas()`: Watch bore `Ø47` → **`Ø44.5 mm`** at `X = -28`,
    capsule bore `Ø46` → **`Ø49.0 mm`** at `X = +26.5`, thumb notch updated to
    `(26.5, -24.5)`, open-mode caption updated to `7.75 mm orta köprü`.
  - All 14 Old Turkic lid rune words were decoded and verified authentic RTL
    (`kök:türük:budun:teŋri:kut:böri:umay:ötüken:üze:kök:teŋri:asra:yagız:yer`).

##### 5. Follow-Up Pass (2026-12-08 Afternoon — Commit `50e1d92` & Verification)
- **ESP32-S3 Zephyr firmware builds verified on phone:** Installed Zephyr
  `v4.2.0` (`hal_espressif` + blobs + `hal_espressif-light-sleep.patch`,
  `mbedtls`, `lvgl`) and Zephyr SDK `0.17.2` (`xtensa-espressif_esp32s3_zephyr-elf-gcc`
  `12.2.0`). Both `make esp32_build_kut1` (`1,228,860 B`) and
  `make esp32_build_waveshare` (`1,228,964 B`) compiled and linked with **0
  warnings / 0 errors**.
- **`J603` replaced (`50e1d92`):** Swapped `2.00 mm` `Amphenol F32Q` for
  `1.00 mm` dual-contact `Hirose FH34SRJ-12S-0.5SH(50)` (`LCSC C424659`,
  16,825 in stock) at `(0.0, 12.1, rot=0, B.Cu)` — completely clear of the
  charging pins in X/Y (`y ≤ 14.3` vs `14.4 mm`) and Z (`+0.60 mm`), with
  **12/12 exact X+net alignment** to `backflex` `J701` (`rot=180`).
- **`J501` relocated (`50e1d92`):** Moved `OK-F302-31115` to
  `(0.0, 15.2, rot=0, F.Cu)` south of the display's `10.6–12.9 mm` back
  receptacle (confirmed by Tailor Pixels' 2026-12-08 photos; Pin 1 and Pin 31
  verified), and shifted `U501` to `(-12.0, 7.5)` with `ROOMY` clearance.
- **Back flex cleaned up (`50e1d92`):** Rounded all 90° concave interior
  corners (`R = 0.8 mm`) and added via-keepout zones so `J701` gold fingers
  and `U703`/`U704` mic pads have **0 via-in-pads** (`U702` center LGA
  `SDA`/`SCL` remains 2 via-in-pads as unavoidable on 2-layer flex).
- **Both boards rerouted & verified:** Freerouting 2.6.0 (`java -jar` fallback
  added to `gen/route.py`) hit **score 1000.00 (0 unrouted, 0 violations)**
  on both boards; `watch1` DRC `0` violations / `0` unconnected / `0` parity /
  ERC `0` errors / `fit.py` **`0` clashes** / `0` silkscreen pad overlaps;
  fresh Gerbers, BOM, and CPL exported to `hw/watch1/fab/` and
  `hw/watch1/backflex/fab/`.
- **Tailor Pixels sample order:** Received PI `20261208898` with **4 free
  `OK-F302-31115` connectors** (resolving LCSC out-of-stock) and **2 free
  spare `26.65 mm` cables**. Requested revised PI for `1 × TOH143XRT-01CG2`
  (cover glass, safe bench testing) + `3 × TOH143XRT-01C` (bare, for final
  build under a ~Ø42.5 × 1.0–1.2 mm flat sapphire crystal) with economy
  shipping to Turin after Jan 5, 2027.

---

#### Open items as the audit left them (carried into "Open items" above; most since fixed)

##### Before Ordering Boards (`watch1` & `backflex`)
1. **`J603` (`Amphenol F32Q-1A7H1-11012`) collision & short hazard:** At
   `Z_PCB_BOTTOM = −2.20 mm`, the `2.00 mm` slider ZIF hits **`Z = −4.20 mm`**,
   crashing `0.40 mm` into the charging pin tips
   (`x ∈ [−3.0, +2.2], y ∈ [+14.4, +16.4], z = −3.80 mm`), with solder pins
   1–12 (`x ∈ [−2.75, +2.75], y = +15.70`) exposed directly above the bare
   5 V / GND tips. Swap to a `≤ 1.0 mm` flip-lock FPC connector and/or relocate
   (insulate the pin tips regardless).
2. **`J501` display receptacle relocation:** Hold board order until Tailor
   Pixels provides the folded `TOH143XRT-01CG2` STEP file
   (`hw/watch1/fit/display_fpc_2026-12-08.md`).
3. **Back flex (`backflex.kicad_pcb`) reroute:**
   - Fan the 7 through-hole vias (`pins 2, 3, 4, 6, 9, 10, 11`, `y = +18.5 mm`)
     out of `J701`'s gold ZIF contact fingers.
   - Avoid unfilled via-in-pad on `U702` (`MAX30208`, `SDA`/`SCL`) and `U704`
     (`ICS-43434`, `GND`/`I2S_BCLK`) on standard 2-layer flex (no free POFV).
   - Add `R ≥ 0.5–1.0 mm` fillets to all sharp 90° interior flex corners to
     prevent polyimide tearing.
   - Optional: enlarge `ICS-43434` acoustic port pad-3 drill from `0.50 mm` to
     `0.8–1.0 mm` per TDK InvenSense recommendation.
4. **Main PCB via-in-pad overhang (`240` SMD via-in-pads):** All 456 vias are
   `0.15 mm` drill / `0.25 mm` pad (`0` microvias). **POFV is mandatory.** When
   relocating `J501`, pull vias off `J501` (`0.20 mm` pads: pins 7, 15, 18) and
   `U606` `BMM150` (`0.20 mm` WLCSP balls: `A3, B4, D4`); `U201` has 22 vias on
   `0.22 mm` LGA pads, `U301` has 64 vias on `0.25 mm` BGA pads.
5. **Speaker (`AS01508MS-SC11-WP-R`) hold:** `15 × 11 × 3 mm` exceeds the
   re-measured donor speaker box outside (`11.0 × 12.7 × 3.7 mm` in
   `hw/watch1/fit/measure_2026-12-07.md`). Measure the inner pocket before
   ordering a replacement speaker.
6. **DRC rule visibility:** `watch1.kicad_pro` ignores `silk_over_copper` and
   `silk_overlap`; `backflex.kicad_pro` also ignores `silk_edge_clearance`.
   Consider re-enabling them as warnings during final review.

##### Electrical, Mechanical & Bring-Up Notes
- **`BQ25180` (`U101`) `BQ_SYS` bypassed:** System loads draw from `VBAT`, not
  `BQ_SYS` (`C104` only). With `ITERM = 10% × 100 mA = 10 mA`, awake system
  load prevents charge termination until the 6 h safety timer trips, and ship
  mode cannot disconnect system power. Note also `w1_charger_init()` is not yet
  called in `esp32/src/` (chip boots at `10 mA` / `4.20 V`).
- **`TPS63900` (`U103`) & MLCC DC bias:** `U103` max continuous output is
  `400 mA` (shared by `3V3_AO` + `3V3_SW`); avoid firing high-current PPG LED
  pulses simultaneously with BLE TX bursts and NAND writes. `C116–C119`
  (`CL10A476MQ8NRNC`, `47 µF 0603 6.3 V X5R`) at `4.35–4.4 V` deliver ~`30–40 µF`
  effective total (~80–85% DC-bias loss, not `188 µF`); `C104`
  (`10 µF 0402 6.3 V X5R`) drops to ~`1.5–2 µF` at `4.5 V` (above `1 µF` min).
- **`MAX30208` (`U702`) `GPIO0` interrupt-mode check:** `MAX30208` samples
  `GPIO1:GPIO0` at I2C START. Verify Table 3 interrupt-mode behavior on hardware
  so asserting active-low `TEMP_INT_N` does not flip the slave address between
  `0x51` and `0x50`.
- **Tight mechanical clearances:** `L101` (`1.20 mm` vs `TOP_PARTS = 1.10 mm`,
  `0.20 mm` gap to display); `J101` battery pads (`+0.30 mm` over Omron
  `B3U-3000P` assuming `0.80 mm` solder/wire height); `U704` (`0.50 mm` below
  `Z_PCB_BOTTOM` before gasket thickness).
- **RF feed (`gen/rf.py`):** `C211` sits ~21 mm from `C210`/`L201` (distributed
  line, not a lumped pi-network); tune `C210`/`L201` as an L-match at `U201` and
  `C211` as a shunt stub at `AE201` with a VNA.
- **Audio & display notes:** `MAX98357A` `SD_MODE` driven to `3.3 V` (`AMP_EN`)
  selects **Left channel only** (mono). `TOH143XRT-01CG2` lists
  `VBAT = 3.3–5.0 V` (slightly under min near `3.0–3.3 V` end-of-discharge).
  `kut1.overlay:141` uses `single-line;` SPI; switch to quad SPI once validated.
- **FPGA timing & GBC lint:** Recover 5-seed margin on Tang Primer 25K
  (`72.3–72.7 MHz`) and `build/gbc/console_timing` (seed 1: `73.31` vs
  `76.93 MHz`, Nov 14). Add an `.sdc` constraint for `psram_phy.sv`'s
  `negedge clk90 → posedge clk` `3.33 ns` window (currently `1.04 ns` in
  `pnr1.log`, unconstrained). `rtl/gbc/gbc_cpu.sv` lines 248 & 315 have
  intentional priority-encoded `casez` overlaps (`CASEOVERLAP` warnings).

---

#### Verified Clean

- **Main PCB DRC / ERC / Parity:** `0` DRC errors, `0` unconnected, `0` parity
  errors (`158` warnings are only missing local `/usr/share/kicad/footprints/`
  library path); `0` courtyard overlaps; `0` silkscreen-art pad/body overlaps
  (`4793b7e`); BOM (`45` lines / `137` parts) matches CPL (`137`).
- **FPGA `watch.cst` ↔ `U301`:** All 29 signal pins match 1-for-1 (including
  `LINK_TX`/`LINK_RX` crossover).
- **ESP32-S3-PICO-1-N8R8 (`U201`) ↔ overlays:** All GPIOs match 1-for-1; octal
  PSRAM pins (`IO26, IO33–37`) NC; `TP206` on `GPIO0`; `R104 = 10 kΩ` pull-down
  on `GPIO45` (`FPGA_PWR_EN`).
- **`J603` ↔ `J701`:** All 12 nets match 1-for-1.
- **Display `J501` & init sequence:** Matches Tailor Pixels QSPI connection
  diagram (`D2`/`D3`, pins 23–31 grounded), voltage ratings (`IOVCC 1.8–3.3 V`,
  `VCI 2.8–3.3 V`, `VBAT 3.3–5.0 V`), and `w1_amoled.c` `co5300[]` +
  `column-offset = 6` byte-for-byte.
- **TI power ICs & resistors:** `TCA6416ARTWR` (`0x20`), `BQ25180YBGR` (all 6
  registers match `SLUSE99C`), `TPS63900DSKR` (`36.5 kΩ` / `0 Ω` → `3.3 V`,
  unlimited `I_IN`), `TPS62841DLC` (`2.87 kΩ` → `0.95 V`), `TPS62840YBGR`
  (`GND` → `1.8 V`), `TPS22916CYFPR`, `TLV74112PDQNR`, `SN74CB3Q3245RGYR`.
- **`MAXM86161` I2C:** `SCL/SDA/INTB/GPIO` abs max `−0.3 to +6.0 V`.
- **PSRAM (`psram_ctrl.sv`):** `MR0[4:2] = 001` (`LC = 4`), `MR4[7:5] = 100`
  (`WLC = 4`) match AP Memory OPI DDR tables.
- **CPU RTL strict lint (`verilator --lint-only -Wall`):** `watch_top.sv` (`v2`,
  38 modules) and `top_pipe.sv` (`v1`, 24 modules) pass with **0 warnings / 0
  errors**.
- **PLL clock math:** `watch_top.sv` (`25 × 36 / 12 = 75.0 MHz`, `90°`) and
  `console_top.sv` (`900 / 27 = 33.333 MHz`) are exact.

---

#### Follow-up 2026-12-09

A read of every document against the boards, and a geometric silkscreen
check. Items 1–3 and 5–6 of "Remaining Open Items" above were already fixed
on 2026-12-08 (J603, J501, the flex's vias and corners, the speaker); the
rest:

- **DRC rule visibility (item 6): fixed.** `silk_over_copper`,
  `silk_overlap`, `silk_edge_clearance` and `text_height` are errors in both
  projects; both boards pass. A shape-by-shape check (silkscreen against
  pads, mask openings, holes, vias, courtyards, the edge and other art) found
  AE201's outline 0.14 mm from the edge (removed, in `art.py`), J701's pin-1
  dot on the tail's edge (moved above pin 1, `footprints.py`), and the
  flex's LOGO1 wolf, a 14-point polygon that printed as a blob (replaced by
  the traced howling wolf, `art.py`). Left as is: U601's outline touches
  C601's courtyard by 0.05 mm² (no part body over it).
- **Via-in-pad overhang (item 4): fixed.** J501 had 6 (not 3) vias in its
  0.20 mm pads and U606 3. `gen/padvias.py` (after `cleanup.py`) moves each
  to the nearest spot ≥ 0.05 mm off its pad with 0.09 mm clearance on every
  layer, joined by a top stub and inner jogs; the 4 it cannot move keep
  their via in a pad widened to 0.25 mm (all 12 of U606's balls, JLCPCB's
  smallest BGA pad).
- **The flex tail's thickness (new):** the docs asked for a 0.30 mm
  stiffener on a 0.12 mm flex, 0.42 mm, against the FH34SRJ's 0.3 mm FPC
  (Hirose's series page). Now 0.30 ± 0.03 mm in all at the fingers.
- **U704's sound hole (new):** 1.5 mm from the shell port after `5127e90`
  set the microphone straight. Turned 160° at (16.46, 7.27): the hole is on
  the port; the flex is cut at r 1.8 mm round the 4 o'clock boss (the case
  model's boss is r 1.7) and the arm widened to x 14.4 so its pads keep
  0.2 mm to the edge. 180° put its signal pads against the wall, where the
  router could not keep the edge clearance.
- **Flex vias in pads (new):** with U704 turned, the router put vias in
  the capacitors' and the MAXM86161A's pads (unfilled on a 2-layer flex).
  Via keep-outs over U701 and every capacitor; only U702's two remain.
- **The display jumper (new, open):** the 26.65 mm FPC3-H0143Y002M against
  a few millimetres between the module's receptacle and J501, with one
  180° fold (≈10 mm): ≈15 mm of cable has no room in the 1.4 mm gap. A
  paper-strip test in the case before ordering (this page).
- **Docs:** SHOPPING named an Ø8 VG0832013D LRA (1.8 V rms) that the
  measured case cannot hold; back to the Ø6 VG0625001U of the board and
  `w1_haptic.c`. STATUS asked for 2 × `-01CG2`; the PI is 1 × `-01CG2` +
  3 × `-01C`. The hardware README's part names (BQ25180, LSM6DSV16X,
  SN74CB3Q3245, W25N04KV, FH34SRJ), ESP32.md's MAX30208 address (0x51) and
  the contract's D-20/D-21 brought up to date.


### Superseded status (2026-12-09 to 2026-12-15), kept for the record

Written before the design froze on 2026-12-18. The donor-shell items (screw holes, Zeblaze antenna, B3U button, PL471822GH cell, Delrin back) no longer apply.

#### Goal and case direction as of 2026-12-15


KUT-1 (Watch 1) is an open smartwatch built around my own RISC-V CPU. An
ESP32-S3 runs the always-on side (Bluetooth LE through Gadgetbridge, the
watch face in Lite mode, the sensors). When an app or a game opens, it
powers and loads a Gowin GW5A-25 FPGA that runs the 7-stage CPU, Zephyr and
the sprite engine on a 1.43″ 466 × 466 AMOLED.

**Case direction (decided 2026-12-15):** ditch the Zeblaze GTR 3 Pro donor
shell and build a **custom 2-piece CNC KUT-1 case** (to be ordered alongside
the boards under PCBWay/JLCPCB sponsorship):
- **Mid-case:** CNC metal — **decided 2026-12-17: tin bronze CuSn8 (marine bronze),
  JLCCNC brass H59 as the quote stand-in**; 316L/titanium dropped (aged-bronze look with leather;
  bare bronze can mark skin, the back does not touch the mid-case so it is fine) with integrated 22 mm quick-release lugs, front flat
  sapphire seat, and custom side button/crown geometry.
- **Caseback:** CNC **natural/tan PEEK** (decided 2026-12-17: black POM clashed with bronze, metal would block the charging coil and antenna; PEI amber rejected: stains, hazes, hard to source; renders in `render/back_options_bronze.png`, `side_*.png`), was black Delrin (POM) with a recessed 0.7–0.8 mm flat
  sapphire exhibition window (framing the matte-black `backflex` & Bozkurt
  wolf), slight ergonomic center bump, recessed `KUT-1` rim text, PPG optical
  baffle, MAX30208 thermal cutout, O-ring seal, and 4 screws.
- **Straps:** standard 22 mm quick-release — matte black FKM rubber for daily
  wear, black or dark espresso stitched leather for desk/showcase.

The donor Zeblaze GTR 3 Pro remains a physical size/ergonomics reference only.
The milestone in front of us: **design the custom 2-piece CNC case** while
waiting for the Tailor Pixels displays (arriving after 2027-01-10), update
the two boards to match the new case (mounting holes, larger battery, better
LRA/speaker, clean BLE antenna window, and final `J501` placement), then
**order the CNC case + both boards**, assemble, and bring the watch up.


#### Status table as of 2026-12-09

| Part | State |
|---|---|
| CPU and SoC | **Also running on real silicon** (GW5A-25 devkit, `BRINGUP.md`): CoreMark 234.74 (simulation 235), Zephyr `W1 ZEPHYR PASS`, Balatro and Game Boy games at ~60 fps from a cold FPGA, power measured (SoC ≈80 mW). What is not proven is this CPU on the watch's own board. Verified in simulation: 45 of the 47 test suites pass (the two that do not are outside the watch: "Open items", C3–C4), the formal pipeline proof passes. Note: the `v2` core built into `watch_top.sv` (`rtl/v2/w1_core.sv`) is **`RV32IM_Zicsr_Zifencei`** (no `A` extension); the `I, M, A, Zifencei, privilege` compliance record applies to `v1` (`top_pipe.sv`) |
| FPGA timing | `build/watch_timing/summary.txt` (Dec 6) holds 1 passing seed at 78.56 MHz (LUT4 73.4 %, BSRAM 50/56); the earlier 5-seed run passed with worst seed 75.55 MHz. **New:** `build/gbc/console_timing/summary.txt` (Nov 14) fails seed 1 (`73.31` vs `76.93 MHz`). The Tang Primer 25K images also fail their 5-seed gate (worst 72.3–72.7 MHz) |
| Firmware | Charger writes **4.20 V** since 2026-12-17 (the A10 4.2 V pack; was 4.35 V for the donor LiHV cell). ESP32 host tests (`test_charger`: 35 checks, `test_esp`: 10,997 checks) pass; both `make esp32_build_kut1` (`1,228,860 B`) and `make esp32_build_waveshare` (`1,228,964 B`) compile and link with **0 warnings** after the 2026-12-08 fixes; ESP32 ↔ FPGA co-simulation and FPGA Zephyr builds link |
| Main board | Laid out and routed for the measured case (`50e1d92`: `J603` swapped to `1.0 mm` `FH34SRJ`, `J501` moved to `(0.0, 15.2)`; screw holes from the donor board, `5127e90`; vias out of J501's and U606's narrow pads, 2026-12-09). DRC 0 errors **with the silkscreen checks on** (they were set to "ignore" until 2026-12-09), unconnected 0, schematic parity 0, ERC 0 errors, `fit.py` 0 clashes. Order files in `hw/watch1/fab/` |
| Back flex | Routed (2026-12-09: the 4 o'clock microphone turned 160° onto its port; vias kept out of every pad but U702's two boxed-in centre pads). DRC 0 errors with the silkscreen checks on, parity 0. Order files in `hw/watch1/backflex/fab/` |
| Back flex, A10 | **Laid out, routed and fitted 2026-12-17** (`hw/watch1/kut1/flex/`): disc on the window, microphones on the case's ports. DRC 0, unconnected 0. The tail wraps the board's edge gap and enters J603 from the rim side through a 7.6 mm relief in the shoulder lip: no board change, round hole-free disc kept; case model clear (`cnc/a10/a10.py`, `verify.py`). **Open:** (J603's insertion side is settled 2026-12-17, see the FH34 note below), a 0.18 mm stiffener under the fingers (the connector wants a 0.30 mm tail), bend radii, the microphone arms' step-down, wolf art, order files |
| Case | **Direction pivoted 2026-12-15:** ditching the Zeblaze GTR 3 Pro donor shell in favor of a **custom 2-piece CNC case** (metal mid-case + CNC black Delrin exhibition caseback + 22 mm quick-release straps). [A10, Ø18 rear sapphire and pin-free charging](../../hw/watch1/cnc/a10/README.md) (coil and dock fit only, power link untested) on A6 Deep at 12.34 mm including back, with alternate speaker and haptics, modelled around a 500 mAh minimum with a hole-free circular PCB template, 5 ATM target untested; current boards & `hw/watch1/gen/shell.py` still reflect the prior donor-shell layout until the custom case pass runs |
| Not done | Displays ordered & paid (2026-12-14, delivery after 2027-01-10); working case integration pending; boards not ordered yet; no watch hardware built; nothing is pushed by agents (pushing is the user's step) |


#### The design as of 2026-12-12

- **Legacy donor-layout cell:** EVE PL471822GH (the Amazfit GTS 2 cell), 240 mAh, 3.85 V LiHV
  (4.4 V label), 23.4 × 17.5 × 4.6 mm as the shops give it, wired to J101
  (VBAT, GND, NTC). It lies turned 10° where a card of its size lay flat in
  the case; the board keeps 18 × 24 mm clear for it. Charged at 100 mA to
  4.35 V until the label is confirmed. Battery life: a typical day 2.1–2.3
  days (`docs/watch1/BATTERY.md`), with the FPGA's power measured on the
  devkit (≈80 mW for the SoC, ≈150 mW for the game's design, 2026-12-07).
- **Peaks:** the cell is rated for about 1C; four 47 µF capacitors on VBAT
  carry the short peaks of the FPGA domain, the radio and the display.
- **Antenna:** the donor's own FPC antenna (Panlong 3.30.S61.001, from its
  FCC filing 2BCLF-ZEBLAZE218), glued back in the case between the 4
  o'clock microphone and the magnets, fed by a ≈6 mm SMD pogo pin on AE201.
  The feed is routed by hand on the outer layers (`gen/rf.py`).
- **Vibration:** a Ø6 × 2.5 mm LRA glued to the floor below the button (the
  Ø8 one fits nowhere); DRV2605L set for it.
- **Button:** an Omron B3U-3000P side switch glued on a ≈1.7 mm spacer in
  front of the case's pin, wired to J103.
- **Compass:** BMM150 fitted, at 1 o'clock (the old chip antenna's place).
- **Display:** Tailor Pixels `1 × TOH143XRT-01CG2` (cover glass, for safe
  bench bring-up) + `3 × TOH143XRT-01C` (bare, for final build under a
  ~Ø42.5 × 1.0–1.2 mm flat sapphire crystal), plus 4 free `OK-F302-31115`
  board connectors and 2 spare `26.65 mm` cables (revised PI requested
  2026-12-08 with economy shipping option).

#### Open items and next steps as of 2026-12-09/12

#### Open items

Gathered on 2026-12-09 from every document (this page's old lists, the
audit, `hw/watch1/README.md`, `PCB_PLAN.md`, `POWER_PLAN.md`,
`hw/watch1/fit/display_fpc_2026-12-08.md`); those now point here. Tick
items off here, not there.

##### A. Before ordering the boards (and CNC case)

0. **Custom 2-piece CNC case & board adaptation (decided 2026-12-15 — A0 CAD started).**
   Replacing the Zeblaze GTR 3 Pro donor shell with our own 2-piece CNC case
   (designed during the wait for the Tailor Pixels displays, ordered with the
   boards via PCBWay/JLCPCB sponsorship):
   - **CNC metal mid-case** (material, outer diameter/thickness, and 1-button
     vs. 2-button/crown layout still open) with 22 mm quick-release
     lugs and recessed flat sapphire front crystal seat.
   - **CNC tan PEEK caseback (was black POM)** with recessed 0.7–0.8 mm flat
     sapphire exhibition window (sized around the `backflex` / Bozkurt wolf),
     slight ergonomic center bump, recessed `KUT-1` rim text, PPG optical
     baffle, MAX30208 thermal cutout + flush thermal contact, O-ring groove,
     and 4-screw mounting.
   - **Upgrades unlocked for the boards once CAD is locked:** perimeter PCB
     retention without mounting holes (supersedes donor `H1`/`H2` item A3), larger
     ≥500 mAh pack (A10 uses a Ø35 × 4.8 mm cell envelope, verify dimensions and charger before use), thin LRA (VG0415001W-240H candidate) & dedicated
     sealed speaker acoustic chamber, clean dual-mic ports (supersedes donor
     port estimate A4), and an RF-transparent BLE antenna window in the Delrin
     caseback (helps resolve A9).
   - **Straps:** 22 mm quick-release matte black FKM rubber (daily wear) and
     black / dark espresso stitched leather (desk/showcase).
1. **The display jumper does not fit (the blocker).** Worked out
   2026-12-09: the stock FPC3-H0143Y002M (26.65 mm; 60 mm the other stock
   length; custom ones 500 pieces) needs one 180° fold, because the
   module's receptacle hangs upside down (contacts up) and J501's contacts
   face down. J501 cannot sit under the receptacle (1.4 mm between panel
   and board, the receptacle takes 1.2), so it sits south of it; with ≈2 mm
   in each socket the fold then lands near y ≈ 25 mm, past the case wall
   (20). Around the board's edge to the battery side: 0.45 mm to the wall,
   and J501 would land under the cell. **Proposed fix:** our own short
   jumper on the flex order, fingers on the top face at one end and the
   bottom face at the other (no fold), J501 moved beside the receptacle
   and turned to face it; pin 1 checked against Tailor Pixels' photos.
   **The jumper is ours:** Tailor Pixels has no off-the-shelf 31-pin
   0.3 mm opposite-face cable of 8–15 mm (their answer, 2026-12-10), so it
   goes on the JLCPCB flex order: 31 fingers at 0.3 mm, top face at one
   end and bottom face at the other, joined through staggered vias (31
   vias cannot sit in one row at 0.3 mm, which sets a minimum length of a
   few millimetres), 0.30 ± 0.03 mm thick at both finger ends like the
   tail. Its finger geometry comes from the OK-F302-31115 datasheet (an
   image PDF: read by eye). **Place J501 against the real sample** (it
   arrives after 2027-01-10, before the boards are ordered): the e-mails
   say the receptacle's opening faces 3 o'clock with pin 1 at the bottom,
   so the panel is mounted turned 90° (B16) and only the sample settles
   where the opening and pin 1 really land, and with them the jumper's
   length and pin order (`fit/display_fpc_2026-12-08.md`).
   **Catch, and the simpler way:** at 0.3 mm pitch the vias do not fit
   inside the connector's width (JLCPCB flex: a 0.35 mm via plus 0.09 mm
   gaps is ≈0.44 mm; a via with a track beside it ≈0.62 mm, more than two
   lanes), so an opposite-face jumper must fan out to ≈14 mm where its vias
   sit. The alternative is to make J501 a **top-contact (or dual-contact)
   31-pin 0.3 mm connector**: its contacts then face up like the module's
   receptacle, and the jumper is a plain single-layer flex, fingers on the
   same face at both ends, no vias, any length. To pick when designing:
   such a connector ≤ 1.0 mm tall, in stock, against the wider jumper.
2. **The display order: PAID (2026-12-14)** (Tailor Pixels PI
   20261208898, US$83 net / US$85.49 via Payoneer with duty-paid E-pack
   shipping; delivery after 2027-01-10): 1 × TOH143XRT-01CG2 (cover glass,
   bench bring-up) + 3 × TOH143XRT-01C (bare, under a flat sapphire crystal)
   + 4 free `OK-F302-31115` connectors + 6 stock 26.65 mm cables. They warn
   the bare 0.7 mm panel is fragile and recommend a bonded cover glass: mount
   it with no pressure on it.
3. **The screw holes** (H1, H2): moved on 2026-12-08 (`5127e90`) from the
   1:1 paper template and the donor board (25.0 mm centre to centre).
   *Superseded by A0 once the custom CNC case defines symmetric PCB standoffs.*
4. **The 4 o'clock microphone's port:** U704's sound hole is on the port's
   centre as modelled from photos (±0.5 mm). *Superseded by A0 once the custom
   CNC case defines exact acoustic ports.*
5. **The 50 Ω antenna feed's width** (0.11 mm, an IPC-2141 estimate):
   confirm with the fab's impedance calculator for the 0.8 mm 6-layer
   stackup.
6. **The back flex with its maker:** the tail's bend line; the stiffener
   (top layer, behind the fingers) to **0.30 ± 0.03 mm in all at the
   fingers** for the FH34SRJ (≈0.18 mm on the 0.12 mm flex); and that
   U702's two boxed-in centre pads keep a via each (not filled on a flex:
   hand-solder that part with care).
7. **Parts LCSC does not stock:** the PSRAM (APS512XXN-OBR-BG, 0 in stock):
   consign it or use JLCPCB's global sourcing. The display connector
   (OK-F302-31115) comes free from Tailor Pixels (4) and is consigned too.
8. **At the order** (`hw/watch1/SHOPPING.md`, "Ordering the boards"):
   POFV on the main board; every rotation in JLCPCB's placement preview;
   the oscillator and crystal part numbers; R106 not fitted if the cell has
   an NTC.
9. **The antenna under the board's ground (to decide):** the donor's FPC
   antenna sat beside a small 13 × 28 mm board, with the display above it;
   ours lies ≈5 mm under the Ø39 mm board's two solid ground planes (In1,
   In4), which cover it entirely. At 2.4 GHz a ground plane that close
   detunes the antenna and cuts its efficiency (25–34 % as the donor had
   it), and the VNA match (B4) can only fix the tuning, not the loss.
   Options: a copper keep-out on every layer over the antenna's outline
   (from its FCC report, `hw/watch1/fit/donor/`), which moves parts and
   routing there; or accept it and measure the range on the first board.
   **Also check:** the back flex's arm to the 4 o'clock microphone runs
   along the same floor at y ≈ 8.5–12.2 (x 4.5–16.8); from
   `fit/donor/anten_yeri.png` it may cross the antenna and lie on it with
   its traces. The antenna's outline was never put into `shell.py`, so
   `fit.py` cannot see a clash.
10. **A last verification pass before paying** (there is budget for one
   order): every IC's pins against its datasheet's pin table, checked by
   a script (the nets each pin carries, not only that the pin exists);
   the hand-made footprints (ESP32-S3-PICO-1, OK-F302-31115, the BGAs and
   WLCSPs) against their datasheets' land patterns; the power tree (each
   regulator's set resistors, enables and the switched domain's order);
   the fit against the display sample. Then a human second opinion (a
   PoliTo lab or professor, or r/PrintedCircuitBoard / the KiCad forum).
   Order 5 boards, assemble 2: the bare spares are for trying reworks;
   bring up rail by rail on a current-limited supply.
11. *Optional:* the ICS-43434's acoustic hole in the flex from 0.50 mm to
   0.8–1.0 mm, as TDK recommends.

##### B. When the boards and parts are here (bring-up)

The board and its parts:

1. **The cell:** measure it (length with the tab folded, thickness), count
   its tab's pads, photograph its label. No NTC: fit R106 (10 kΩ) or clear
   TS_EN (`esp32/w1esp/w1_charger.c`, IC_CTRL 0x87 → 0x07). A 4.4 V label:
   VBATREG to 4.4 V.
2. **The charger:** `w1_charger_init()` is written and tested but **never
   called** in `esp32/src/`, so the BQ25180 runs on its defaults (10 mA,
   4.20 V) until it is. Known limits of the design: the loads hang on VBAT,
   not BQ_SYS, so a 10 mA termination cannot happen while the watch is
   awake (the 6 h safety timer ends the charge) and ship mode cannot cut
   the system off.
3. **Power peaks:** the TPS63900 gives 400 mA for 3V3_AO and 3V3_SW
   together, and the four 47 µF VBAT capacitors are ≈30–40 µF at 4.35 V (DC
   bias). Don't fire the PPG's LED pulses together with BLE transmits and
   NAND writes.
4. **The antenna's match** with a NanoVNA: C210 / L201 as an L-match at
   U201, C211 (≈21 mm away) as a shunt stub at AE201.
5. **Mechanical:** ≈2.1 mm spacers between the board and the screw bosses;
   the Ø39 mm outline's two flat-cut arcs (checked with a rough card only);
   tight spots: L101 (1.2 mm, 0.2 mm under the display: Kapton on the
   panel's back foil), J101's battery pads (+0.30 mm over the B3U switch),
   U704 (0.50 mm below the board before its gasket: gasket ≤ 0.25 mm).
6. **The display:** pin 1 through the jumper, on the sample; its VBAT wants
   3.3–5 V (the firmware shuts down at 3.4 V); the amplifier's SD_MODE at
   3.3 V plays the left channel only (mono).
7. **The MAX30208:** check that asserting TEMP_INT_N does not flip its
   address between 0x51 and 0x50 (it samples GPIO1:GPIO0 at each START).
8. **IO46** (I2S_DOUT, a strap) has only the ESP32's internal pull-down: check
   the MAX98357A's DIN leakage does not lift it at reset.
9. **The FPGA:** the MG121's MODE meaning (MSPI falling back to SSPI) shows
   only on this board; JTAG on the same four balls is the fallback, proven
   on the devkit. Gowin's power-up order (DS1103), if it gives one: then an
   RC on the EN pins. VDD12M: the TLV74112P stays until Gowin says the rail
   may stay off.
10. **The PSRAM:** DQ/DQS/CK are not length-matched (15 mm spread, fine at
    75 MHz): match them before running it fast; put `cal_ok` in a SYSCTL
    register.
11. **The NAND:** SCK speed and `CTRL.LATE` against the real trace delays.

Firmware still to write:

12. **Important: wake by interrupt, not by polling.** *(Written 2026-12-17, built with Zephyr 4.2 on 2026-12-18 (devkit, KUT-1 and MCUboot variants), not run on hardware: `esp32/src/main.c` `irq_setup()` puts GPIO callbacks on the touch INT (IO4) and the expander button (its INT is IO5) that end the idle wait through `hal_wake()`; the idle loop waits up to 250 ms instead of 50 ms; `sleep.c` `w1_sleep_wake_pin()` makes both lines wake light sleep (low level). Check on hardware: the expander's INT clears only after its inputs are read; a held-low line makes light sleep return at once.)* With the screen off
    the ESP32 still wakes every 50 ms to poll touch and the button. Use GPIO
    wake on the touch INT and the expander's INT (IO5): the largest step
    left towards the model's 1.5 mA (`ESP32.md`, "Light sleep").
13. **Drivers:** the IMU (LSM6DSV16X), compass (BMM150), fuel gauge,
    PPG, skin sensor, speaker playback, the panel's TE, the
    button on the expander's interrupt. The charger (B2) is now wired in:
    `esp32/src/charger.c` sets the BQ25180 at boot and polls it every 5 s
    (written 2026-12-17; not built with Zephyr or run on hardware yet).
14. **Light sleep on KUT-1:** the ESP32's own current on VBAT (the model
    assumes 1.5 mA); the 32.768 kHz crystal as the radio's sleep clock (the
    main crystal can then stop); the USB console drops while asleep.
15. **The Lite-mode panel** runs single-line SPI (`kut1.overlay`); quad once
    validated (`ESP32.md`: where the four-line data slips). Tailor Pixels'
    reference for quad QSPI on this panel class:
    github.com/Xinyuan-LilyGO/T-Display-S3-AMOLED-1.43-1.75.
16. **The panel is mounted turned 90°** (its receptacle's opening at 6
    o'clock rather than 3, A1): the picture (ESP32's Lite face and the
    FPGA's framebuffer streamer) and the CST820's touch coordinates turn
    90° in software, unless the CO5300's address mode can do it (to
    check); direction from the sample.
17. **NAND image writer: written 2026-12-17.** `esp32/w1esp/w1_imgw.c` (skip-bad-block writing as the readers read, erase-failure blocks marked bad, program failure marks the block and asks for a retry, read-back CRC check) passes `tests/esp32/test_imgw.c` (737 checks; run here with UBSan only, ASan cannot run under proot); the `img begin/data/end/abort` shell commands in `esp32/src/main.c` and `CONFIG_BASE64` / a 1024-byte shell buffer are NOT built yet; host side `tools/w1_flash.py` (selftest passes). Use images from `tools/w1_image.py` made without `--part`. Was: **Nothing could write the NAND's images:** the ESP32 writes the
    NAND only for game saves (`csave`). A new board's NAND is blank, and
    there is no way to put the FPGA's bitstream, the Zephyr firmware, the
    assets index or games into `bit_a` / `fw_a` / `assets` (contract §9).
    Needed on the first day of bring-up: a USB-serial image writer on the
    ESP32, used over the test pads with the board out of the case
    (`tools/w1_image.py` already makes the partition images).
18. **Once the cell is in, Bluetooth is the only way in.** *(2026-12-17, the ESP32's own firmware: `esp32/ota.conf` (MCUboot + mcumgr SMP over BLE, opt-in with `-DEXTRA_CONF_FILE`, sysbuild) and the confirm-after-Bluetooth-is-up step in `src/main.c`, so an image that cannot reach the phone reverts at the next reset. NOT built; every Kconfig name to check against the Zephyr tree. Still open: a task watchdog so a hung image resets by itself, a signing key, and the NAND images over BLE (reuse `w1_imgw.c` behind an mcumgr custom group or the phone link).)* The watch has
    no USB port: the ESP32's USB and boot lines end in test pads on the
    battery side (TP201 USB_DN, TP202 USB_DP, TP203/204 UART0, TP205
    ESP_EN, TP206 GPIO0 = LCD_CS_N for download mode, TP103 GND, TP101
    VBAT), and **every one of them lies under the cell** (18 × 24 mm at
    (2.25, −3.5)). First flash: board out of the case, cell not fitted,
    wires on those pads, power on VBAT or 5 V on J102. After that, a
    reflash means opening the case and lifting the board out (the cell
    stays glued to the floor, wired to J101; the pads face it). So **BLE
    OTA must work before the case is closed the first time**: the ESP32's
    own firmware (MCUboot, two slots) and the NAND images (B17, the
    contract's "ESP32 OTA"), with a fallback that keeps BLE up if a new
    image fails.

##### C. Outside the watch boards

1. **FPGA timing:** the Tang Primer 25K images fail their 5-seed gate
   (worst 72.3–72.7 MHz against 75; worst paths fetch F2 → F1,
   `GAME_ACCEL.md`), and `build/gbc/console_timing` fails seed 1 (73.31
   against 76.93 MHz, Nov 14). Add an `.sdc` constraint for `psram_phy.sv`'s
   `negedge clk90 → posedge clk` 3.33 ns window (1.04 ns in `pnr1.log`,
   unconstrained).
2. **WFI saves no power** (measured 2026-12-07, `BATTERY.md`): clock gating
   the core while it waits would.
3. **`make agent_test`:** 5 checks of the PC assistant's gateway fail,
   reproducibly (the job summary, uploads, chat deletion, a job with its
   summary, resuming a job after the gateway stops). Not changed: that code
   runs the user's live services.
4. **`make kws_mfcc_test`** needs the Speech Commands dataset, which is not
   on this PC.

#### Next steps

The user, before the trip (2026-12-12):

1. Decide on the custom jumper (A1). While the case is open: a photo of
   the 4 o'clock microphone port (A4), and the screw holes with the 1:1
   template (A3).
2. Displays paid on 2026-12-14 (A2). Check the folded tail on arrival.
3. Push the commits (`git -C ~/watch1 push`).
4. Optionally start the PCBWay student application
   (`hw/watch1/PCBWAY_APPLICATION.md`), but hold the order until A1 and A2
   are settled.

After the trip:

5. Buy the PL471822GH cell, a Ø6 × 2.5 mm LRA, B3U-3000P switches (3–5),
   6 mm SMD pogo pins (5), screw spacers and a NanoVNA
   (`hw/watch1/SHOPPING.md`).
6. Measure the cell (B1).
7. Order the boards once A1–A8 are done (`hw/watch1/SHOPPING.md`,
   "Ordering the boards").

Claude, when asked:

- the custom jumper and J501's new place (A1), once the user agrees;
- the A5 impedance check, given the fab's stackup;
- the firmware items B12–B15 (B2 written, unbuilt) (B12 is the important one);
- the dev-board images' timing margin (C1).

