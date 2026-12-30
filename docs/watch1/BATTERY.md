# KUT-1 Battery Life Estimate (P131 / A10-R2, 450 mAh round cell)

Status (2026-12-30): estimate for the audit-fixed **P131** main board and **A10-R2**
case with a round **Ø35 mm, 4.4–4.6 mm, ≈450 mAh** Li-Po cell (what can really be
bought; the 530 mAh planned before is not for sale in ones), computed by `python3 tools/battery.py`.
Every input is tagged **D** (datasheet / manufacturer), **M** (measured on
devkit / Waveshare panel), or **A** (assumption to replace with a measurement
on the first KUT-1 board).

> *Historical note:* the earlier 240 mAh donor-case estimate (`EVE PL471822GH`,
> 3.3 days light / 2.1–2.3 days typical) is superseded by this page.

## Result

Assumes **450 mAh nominal, 90 % usable (405 mAh)** at 3.7 V nominal (charged to
4.20 V by `BQ25180`), a realistic **1.9 mA ESP32-S3 BLE light-sleep floor**
(total sleep floor **2.83 mA** including sensors, crown W&S, PMIC quiescent,
and the sleeping panel), and **FPGA + PSRAM power-gated off** (`TPS22916` / `FPGA_PWR_EN`
low) outside Full mode (apps and games):

| Day | Screen (Lite) | Full mode | Always-on | mAh / day | Battery life |
|---|---|---|---|---|---|
| Light: checks the time | 30 min | 0 min | no | 92 | **4.4 days** |
| Typical: notifications, a few apps | 45 min | 20 min | no | 123–130 | **3.1–3.3 days** |
| Typical with always-on face (AOD) | 45 min | 20 min | yes | 176–183 | **2.2–2.3 days** |
| Heavy: an hour of games | 60 min | 60 min | no | 171–193 | **2.1–2.4 days** |

- **BLE light-sleep sensitivity (typical day):** spanning 1.5 mA (optimistic)
  to 2.5 mA (pessimistic) gives **2.8–3.6 days**.
- **Continuous Full mode (a game without a break):** **5.1–7.0 h** with the panel current
  we measured; 4.5–5.9 h with its maker's 80 mA for a full-white screen at 700 cd/m².
- **Changed 2026-12-29:** the sleeping panel now counts 0.68 mA (the module maker's typical
  standby current) instead of an assumed 0.05 mA. Before that day the firmware did not put
  the panel to sleep at all, it only switched the picture off.
- **Continuous Lite-mode watch face:** **7.9 h**.
- **Without light sleep (ESP32 awake/idle at ~30 mA):** a typical day drops to
  **~13 h** — proving BLE light sleep (`esp32/src/sleep.c`) is mandatory.
- **Charging (`BQ25180` + `BQ51003`):** `w1_charger.c` sets `ICHG = 150 mA`
  (`0x2A`) and `TMR_ILIM = 400 mA` (`0x4C`, safely below P131 `BQ51003`
  `I_MAX = 447 mA` from `R801 = 390 Ω` + `R802 = 196 Ω`) with a 6 h safety
  timer. On a 450 mAh cell, 0→100 % takes ~3.7 h. Verify coil temperature rise
  on the Qi bench test before increasing further.

"Screen (Lite)" means the ESP32-S3 draws the watch face over QSPI while the
FPGA, PSRAM, and NAND rails are completely power-gated off. "Full mode" means
`FPGA_PWR_EN` is high and the GW5A-25 + APS512 PSRAM are running an app or game.

## Inputs (`tools/battery.py`)

| Subsystem / State | Current at VBAT | Source & Basis |
|---|---|---|
| Cell capacity | 450 mAh (405 mAh usable) | **D / A:** Ø35 mm round Li-Po, 4.4–4.6 mm, 3.7 V nom, 90 % usable |
| ESP32-S3 BLE light sleep | **1.90 mA** | **A:** 380 µA datasheet light sleep + BLE connection events + `TPS63900` overhead (range 1.5–2.5 mA) |
| ESP32-S3 active (Lite mode) | 40.0 mA | **A:** 160 MHz drawing face over SPI3 |
| ESP32-S3 beside FPGA (Full mode) | 15.0 mA | **A:** UART link + BLE active |
| AMOLED (`TOH143XRT-01C`, W1 Clock) | 9.0 mA | **M + A:** 8 mA black floor + `30 mA × APL` (3.19 % linear APL, 15.5 % pixels lit); Waveshare CO5300 measured +4 mA face, +26–33 mA full white |
| AMOLED (apps / games, 25 % APL) | 15.5 mA | **M + A:** `8 + 30 × 0.25` mA |
| AMOLED always-on (AOD idle) | 3.0 mA | **A:** CO5300 8-colour low-refresh idle mode |
| AMOLED asleep (sleep-in) | 0.68 mA | **D:** `TOH143XRT-01C` standby, typical; the CO5300 alone 0.11–0.14 mA |
| FPGA + PSRAM (Full mode only) | 25–46 mA | **M:** 80–150 mW at rails (Tang Primer 25K USB measurement 2026-12-07) ÷ 3.7 V ÷ 88 % buck efficiency; **0 mA** outside Full mode |
| `LSM6DSV16X` IMU (30 Hz LP1) | 0.065 mA | **D:** pedometer + double-tap + wrist-tilt wake |
| `TMAG5273A1` crown Hall (W&S) | 0.030 mA | **D:** wake-up & sleep @ 100 ms interval (~18–30 µA); rises to **2.30 mA** (16× low-noise continuous) only while screen is awake |
| `MAXM86161` PPG (periodic HR) | 0.100 mA | **A:** 15 s reading every 10 min (~2.5 % duty @ ~4 mA avg with 15 mA LED pulses) |
| `MAX30208` skin temp | 0.001 mA | **D:** single-shot every 10 min (~0.5 µA standby) |
| `BMM150` compass | 0.001 mA | **D:** suspended (~1 µA) outside compass app |
| `CST820` touch standby | 0.010 mA | **D:** standby between touches |
| `MAX17048` fuel gauge | 0.023 mA | **D:** active (3 µA in hibernate) |
| `TCA6416A` + `BQ25180` + `TPS63900` + `3V3_SW` off-leakage | 0.020 mA | **D:** combined always-on quiescent floor |
| **Total sleep floor (panel asleep)** | **2.83 mA** | `1.90` ESP + `0.25` sensors/PMIC + `0.68` panel (**67.9 mAh/day** if asleep 24 h) |

Audio (`MAX98357A` + `SP-1308`) and haptics (`DRV2605L` + `VG0625002U`) run for
seconds per day (~0.5–1 mAh/day total) and are negligible in the daily budget.

## Earlier Bench Measurements (retained as baseline)

1. **FPGA power (2026-12-07, Tang Primer 25K, 5 V USB input):**
   - Erased (USB chip held off): `0.422 W`; devkit game menu: `0.595 W` → **~150 mW** at rails.
   - Blink design (USB chip on): `0.506 W`; HOME SoC at 75 MHz (loader / CoreMark / W1 Clock in WFI): `0.596–0.608 W` → **~80 mW** at rails.
   - **WFI saves nothing measurable** without clock gating the core clock tree (`STATUS C2`).
2. **Waveshare CO5300 panel (2026-12-07, 5 V USB input):** panel off `0.260 W`,
   W1 Clock face `0.280 W` (+4 mA), full white `0.361–0.386 W` (+26–33 mA).
3. **Waveshare ESP32-S3 light sleep (2026-12-08, 5 V USB input):** BLE connected
   with Gadgetbridge, panel off: `0.197 W` (41 mA) asleep vs `0.260 W` (53 mA)
   awake (board regulators/PSRAM/touch mask the ESP32's own floor; must be
   measured directly on KUT-1's VBAT).

## First-Board Measurement Checklist (KUT-1 rev 1 bring-up)

Measure each item directly on **VBAT** (J101 in series with a µA-capable meter
or Nordic PPK2, bench supply at 3.70 V, Qi receiver disconnected) before gluing
the cell or closing the case:

1. **True BLE light-sleep floor (`ESP_SLEEP + SENSORS_SLEEP`):**
   - Panel off (`LCD_VCI_EN` low), FPGA off (`FPGA_PWR_EN` low), BLE connected
     to Gadgetbridge at target connection interval (compare 100 ms vs 500 ms vs
     1000 ms), `LSM6DSV16X` in 30 Hz LP1, `TMAG5273A1` in 100 ms W&S, `BMM150`
     suspended, `MAXM86161` in shutdown.
   - **Target:** ≤ 2.5 mA average with the panel off (the model has 2.15 mA without the panel). If > 3 mA, check
     `ESP32-S3` flash/PSRAM power-down in light sleep, `EXP_INT_N` stuck low,
     or pull-ups draining through low-driven GPIOs.
2. **Power-gating leakage (`3V3_SW` / `FPGA_PWR_EN` low):**
   - Confirm `TPS22916`, `TPS62841`, `TPS62840`, and `TLV75512` draw < 20 µA
     combined when `FPGA_PWR_EN = 0`, and check for any back-feeding through
     the FPGA UART/SPI/display lines (`hal.c` Hi-Z check).
3. **AMOLED true black & AOD idle current (`TOH143XRT-01C`):**
   - Measure VBAT delta for: panel VCI off vs sleep-in vs active 0 % black vs
     W1 Clock face vs AOD idle mode vs 100 % white at 50 % and 100 % brightness.
   - If sleep-in really takes about 0.68 mA, try the CO5300's deep standby (`4Fh`; it leaves it by a
     reset pulse of at least 3 ms and the whole start-up sequence): up to half a day more on a typical day.
4. **Crown sensor (`U603` `TMAG5273A1`):**
   - Verify W&S current delta (target ≤ 35 µA) and active 16× low-noise delta
     (target ≤ 2.5 mA), and confirm `HALL_INT_N` cleanly wakes ESP32 from light
     sleep without extra polling.
5. **Full mode (GW5A-25 + APS512 PSRAM + NAND):**
   - Measure total VBAT current at 75 MHz running W1 Clock, a sprite game, and
     during FPGA bitstream load / NAND read; confirm peak stays safely below
     `TPS63900` 400 mA and `BQ25180` 1 A discharge limits (`STATUS B2`).
6. **PPG + BLE + NAND peak coexistence:**
   - Measure VBAT voltage sag across the two 47 µF caps (`C117/C118`) during
     25 mA green LED pulses + BLE TX burst (`STATUS B2`).
7. **Qi charging thermal & current test (`BQ51003` + `BQ25180`):**
   - Measure wireless charge current at 150 mA, check caseback
     temperature rise, and verify `BQ25180` termination vs 6 h safety timer
     (since system loads sit on VBAT, 10 mA termination will not trigger while
     awake).
8. **Update `tools/battery.py`:** replace every `A` constant with the measured
   KUT-1 rev 1 values and re-run `python3 tools/battery.py`.
