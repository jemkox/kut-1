# The watch board's power supply (plan)

> **2026-12-26:** the board is **P131** (same circuit as the P129 named below; J501 turned, rerouted) and the case is 14.74 mm thick (mid-case 10.82). Current facts: `STATUS.md`.

> **Current power tree (board P131, same as P129; read from the board's nets).** Most of this page was written for the earlier design (240 mAh cell, BQ25120A, 6 layers) and is kept for its reasoning. Now:
> - **Cell** (round Ø35 mm, 4.4–4.6 mm, ≈450 mAh, TBC) on **VBAT**, through J101 (VBAT, GND, NTC) with 2 × 47 µF bulk caps (`C117/C118`) and fuel gauge **MAX17048** (`U102`).
> - **Charging:** Würth `760308101208A` coil → **BQ51003** (`U801`, 3 × parallel 0603 C0G resonant tank `C801/C814/C815`, `R801 = 390 Ω` + `R802 = 196 Ω` → `I_MAX = 447 mA`; `R804` to `VCHG` left open DNP until load-tested) → **BQ25180** (`U101`) charger on `VCHG`, `4.20 V` / `150 mA` `ICHG` / `400 mA` `TMR_ILIM`.
> - **BQ_SYS power-path:** All system loads hang on **`BQ_SYS`** (total nominal capacitance `83.1 µF`, safely below `BQ25180`'s `100 µF` `C_SYS` max; `C109/C111/C501` upgraded to 10 µF 10 V 0603): **TPS63900** buck-boost (`3V3_AO`), **TPS62841** (`1V0_SW`), **TPS62840** (`1V8_SW`), **J501** AMOLED `VCI`, **DRV2605L** (`U607` haptic — kept off 400 mA `3V3_AO`), and **MAX98357A** (`U608` audio amp).
> - **3V3_AO:** **TPS63900** buck-boost from `BQ_SYS` (400 mA): ESP32, I2C devices, expander, display logic, back-flex sensors/mics.
> - **FPGA_PWR_EN** switches the rest: **TPS22916** load switch `3V3_AO` → **3V3_SW** (FPGA I/O, NAND); **TPS62841** (`U105`, Pin 1 `GND`, Pin 3 `MODE = FPGA_PWR_EN` forced-PWM) `BQ_SYS` → **1V0_SW** (0.95 V core); **TPS62840** `BQ_SYS` → **1V8_SW**; **TLV75512** `1V8_SW` → **1V2_SW**.
> - Open power items: `docs/watch1/STATUS.md` (A6, A10, B2).

Status (2026-11-14): a plan for the schematic, from the parts' datasheets:
- UG985 / UG704 for the FPGA (`PCB_PLAN.md`);
- the ESP32-S3-PICO-1 datasheet v1.2;
- the parts list in `PARTS_CHECK.md`.

The FPGA core regulator is sized with margin until its draw is measured
on the devkit (`BATTERY.md`, measurement 1). Part numbers marked "class"
are suggestions to check for stock and size.

## Two domains

The contract splits the board in two (§7.3):
- **always-on:** the ESP32, the display, touch, the sensors;
- **switched:** the FPGA, its PSRAM and the NAND, powered only while
  `FPGA_PWR_EN` (ESP32 GPIO45) is high. Lite mode runs with the switched
  domain off.

```
Li-Po 3.0–4.35 V ──┬── BQ25120A: charger (case pins), fuel gauge MAX17048 on the cell
                   │
                   ├── 3V3_AO   buck-boost, TPS63900 class (400 mA, nA quiescent)
                   │      ESP32-S3-PICO-1, display VCI / IOVCC, CST820, sensors,
                   │      I2C pull-ups, TCA6416A, DRV2605L, microphone, amplifier logic,
                   │      the display bus switch and its inverter
                   │      └── 3V3_SW  load switch TPS22916 (EN = FPGA_PWR_EN, quick discharge)
                   │             FPGA VCCX/VDDXM and VCCIO0_1, 2_3, 4, 5_10; NAND;
                   │             25 MHz oscillator; the switched pull-ups
                   │
                   ├── 1V0_SW   buck TPS62841 (750 mA), EN = FPGA_PWR_EN
                   │      FPGA VCC, VDDAM, VDDDM
                   │
                   ├── 1V8_SW   buck TPS62840 class (750 mA), EN = FPGA_PWR_EN
                   │      PSRAM (APS512XXN), FPGA VCCIO6_7, VCCLDO
                   │      └── 1V2_SW  LDO TLV741P class (1 × 1 mm), FPGA VDD12M (place, DNP
                   │                  if Gowin confirms it may stay off: MIPI is unused)
                   │
                   └── display VBAT (the panel's own supply, from the cell)
```

Three regulators for the FPGA domain look like a lot. They fit in about
2 × 2 mm each, and the bucks are far more efficient than one 3.3 V rail
with LDOs below it. The FPGA's 1.0 V core and the 1.8 V PSRAM are where the
switched domain's power goes.

## The rails

| Rail | Source | Loads | Peak (estimate) |
|---|---|---|---|
| 3V3_AO | TPS63900 class buck-boost, 400 mA | ESP32-S3 (BLE TX about 130 mA), display VCI / IOVCC, touch 2 mA, IMU, haptics logic, expander, microphone 1 mA, everything 3V3_SW draws | ESP32 + 3V3_SW: about 250 mA |
| 3V3_SW | TPS22916 load switch from 3V3_AO | VCCX (tens of mA), 3.3 V VCCIOs, NAND (25 mA reading), oscillator (5 mA) | about 60 mA |
| 1V0_SW | TPS62841, 750 mA | FPGA core and the MIPI cores (unused) | 50–150 mA (80–200 mW estimate), 750 mA for margin |
| 1V8_SW | TPS62840 class, 750 mA | PSRAM (tens of mA at 150 MHz DDR), VCCIO6_7, VCCLDO | about 80 mA |
| 1V2_SW | TLV741P class LDO from 1V8_SW | FPGA VDD12M | microamps (MIPI unused) |
| display VBAT | the cell | the AMOLED (65 mA typical) | 65 mA |

**Why a buck-boost for 3V3_AO:** a Li-Po sags to 3.0 V. A buck (like the
BQ25120A's own 300 mA buck) drops out below about 3.4 V and leaves the
ESP32 under its 3.0 V minimum near the end. A buck-boost holds 3.3 V
across the whole charge. The BQ25120A then only charges; its buck and LDO
stay off.

**The display's VBAT:** the panel wants 3.3–5 V, straight from the cell
(contract §17). Below 3.3 V the cell is nearly empty (a few percent of
its charge), so the ESP32 shuts the watch down at 3.4 V (`PWR_DOWN_REQ`
battery low) before the panel leaves its range.

## Switching the FPGA domain on and off

- **On:** `FPGA_PWR_EN` high enables 1V0_SW, 1V8_SW and the 3V3_SW load
  switch together. UG704's power-on reset waits until VCC, VCCX and every
  VCCIO are up, and READY rises 10–23 ms later. If Gowin's datasheet
  (DS1103) asks for an order (one source says VCC first), delay the other
  two enables with an RC on their EN pins.
- **Off:** the ESP32 first sets every switched-domain pin to an input
  (§7.3; `hal.c` does), then drops `FPGA_PWR_EN`. The load switch's quick
  discharge and the bucks' discharge (check the part's) empty the rails
  rather than leaving them half up.
- **The display bus switch** (SN74CBTLV3245, D-10) runs from 3V3_AO, so it
  is really open while the FPGA is off. Its active-low `OE` comes through
  a 74LVC1G04 inverter from `FPGA_PWR_EN`, so it closes only while the FPGA
  is powered.
- **`FPGA_PWR_EN` has a pull-down** (10 kΩ): the FPGA stays off from reset
  until the ESP32 decides. It also holds GPIO45 low at reset, which is the
  strap for the PICO-1's 3.3 V flash.

## Clocks

- **25 MHz oscillator** (3.3 V, 2016 size) on the switched rail, into the
  FPGA's F7 (bank 0, `fpga/watch/watch.cst`).
- **32.768 kHz crystal** on the ESP32's GPIO15 / 16 (XTAL_32K). This keeps
  the time accurate through Lite mode's deep sleep, which the internal RC
  oscillator would not (percent-level drift).

## In the schematic (2026-12-05)

`hw/watch1` (`hw/watch1/README.md`) follows this plan, with what the
datasheets changed:
- **1V0_SW is a TPS62841DLC**, not a TPS62840: the TPS62840 sets 1.8–3.3 V
  only (SLVSEC6D table 1). The TPS62841 covers 0.8–1.55 V; 2.87 kΩ on VSET
  gives 0.95 V ±2 % (2026-12-06 audit: 1.0 V ±2 % went past the MIPI
  cores' 1.0 V maximum, UG985 'Power'; 0.95 V suits VCC's 0.87–1.03 V too). 1V8_SW stays a TPS62840DLC with VSET grounded.
- **3V3_AO (TPS63900):** 3.3 V whichever way SEL reads: CFG1 36.5 kΩ and
  CFG2 0 Ω (SEL high, no input current limit), CFG3 16.2 kΩ (SEL low).
- **No always-on 1.8 V rail:** the current heart-rate part, the
  MAXM86161A, has its own LDO and runs from one 3.0–5.5 V supply (VLED,
  from 3V3_AO). The expander turns its LDO on (`PPG_LDO_EN`).
- **The charger is now a BQ25180** (2026-12-06: the BQ25120A was out of
  stock at LCSC). A linear charger with a power path, 8 balls, set over I2C
  (6Ah): at start-up the firmware (`esp32/w1esp/w1_charger.c`) turns its
  I2C watchdog off and sets 150 mA charge, 4.20 V, 10 % termination,
  VINDPM 4.5 V and the TS function off; until then it charges at its
  10 mA default. TS/MR has the fixed 10 kΩ to ground the datasheet asks for
  without a thermistor (SLUSE99C 8.3.13.1): left open, the pin reads as
  too cold and the charger would not charge a flat cell before the
  firmware runs. The case button is on the expander's P1_6 only, with a
  100 kΩ pull-up (2026-12-06): on TS/MR a press under 300 ms raised
  nothing, and ship mode and the long-press reset cannot switch the watch
  off anyway, because SYS carries only its 10 µF and the system runs from
  the cell. The 1.8 V buck is the TPS62840 in its WCSP-6 for the same
  reason. What follows describes the BQ25120A it replaced. CD comes
  from the expander's P1_5 (low: Hi-Z on battery, charging on the charger;
  high: active battery mode, where its I2C runs — table 1 and §9.3.2);
  LSCTRL is grounded; its 1.8 V buck keeps the inductor and capacitors the
  datasheet asks for but powers nothing.
- **The case button** (until 2026-12-06) went to the BQ25120A's MR: a long
  press reset, a short one woke the watch from ship mode or interrupted the
  ESP32 through `CHG_INT_N`.

## Since this plan (2026-12-09)

Settled: the FPGA's draw, measured on the devkit (`BATTERY.md`: ≈80 mW
for the SoC, ≈150 mW for the game's design), confirms 1V0_SW; the parts
were changed to ones LCSC stocks (`hw/watch1/SHOPPING.md`). Still open,
in `STATUS.md` ("Open items"): DS1103's power-up order and VDD12M (B9),
the charger's start-up settings, which the firmware does not apply yet
(B2), and the 400 mA buck-boost's peaks (B3).
