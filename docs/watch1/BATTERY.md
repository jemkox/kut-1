# Battery life (estimate)

Status (2026-11-13): an estimate from datasheets and assumptions, not a
measurement. `python3 tools/battery.py` computes it; every input there is
marked D (datasheet or maker), M (measured here) or A (assumed, to be
measured on the board).

## Result

The 305 mAh round cell (D-19), 90 % of it usable:

| Day | Screen (Lite) | Full mode | Always-on | mAh a day | Battery life |
|---|---|---|---|---|---|
| Light: checks the time | 30 min | 0 min | no | 67 | 4.1 days |
| Typical: notifications, a few apps | 45 min | 20 min | no | 107–119 | 2.3–2.6 days |
| Typical with always-on face | 45 min | 20 min | yes | 174–186 | 35–38 h |
| Heavy: an hour of games | 60 min | 60 min | no | 174–209 | 31–38 h |

- A game without a break (Full mode) runs **2.3–3.3 h**.
- The Lite-mode face on without a break runs **5.2 h**.

"Screen" is Lite mode: the ESP32 draws the face while the FPGA is off.
"Full mode" means the FPGA is on, for apps and games.

Each range comes from the FPGA's unknown power (80–200 mW). On a light day
the biggest single cost is the ESP32 keeping its BLE link asleep:
1.5 mA, 36 of the 67 mAh. Next is the display.

## The inputs

| Part | Current | Source |
|---|---|---|
| Display, W1 Clock face | 13 mA | M + A. The face lights 15.5 % of the panel's pixels, an average picture level of 3.5 % (linear light, measured on the simulated panel's picture). The maker gives 65 mA "typical"; the model assumes 8 mA for a black screen, rising linearly to 65 mA at a 40 % picture level |
| Display, apps and games | 44 mA | A: 25 % picture level |
| Display, always-on (idle mode) | 3 mA | A: the CO5300's idle mode, 8 colours at a low refresh rate |
| ESP32-S3 asleep with BLE | 1.5 mA | A. The datasheet gives 380 µA in light sleep, plus the BLE connection events. Bench reports range from 0.7 to 2.9 mA depending on flash power-down |
| ESP32-S3 drawing Lite mode | 40 mA | A |
| ESP32-S3 beside the FPGA | 15 mA | A: the link and BLE |
| FPGA, PSRAM, NAND at 75 MHz | 80–200 mW (24–60 mA from the cell) | A. nextpnr has no power estimator, and Gowin's datasheet figures for the GW5A-25 were not reachable from here |
| Sensors | 0.17 mA | D / A: LSM6DSO pedometer, heart rate every 10 min, CST820 standby, fuel gauge, expander |
| Conversion | 88 % | A: the BQ25120A's buck |

## What to measure first (on the boards)

1. **FPGA power.** On the Tang Primer 25K, measure the board's USB current
   with the HOME bitstream showing the clock (the CPU waits in WFI between
   seconds), then running CoreMark. Subtract the board with the FPGA
   unconfigured. This pins down the widest range in the table.
2. **ESP32-S3 asleep with a BLE connection** to a phone (Gadgetbridge), at
   the connection interval it will use: a 1 s interval against 100 ms
   changes the light day by about a day.
3. **The display**, through its VBAT pin: a black screen, the W1 Clock face,
   full white, and idle mode. This replaces the four display assumptions.

The CPU waits in WFI between redraws. The start-up simulation spends only
11 % of its cycles there, because it is mostly booting and drawing the
first screens (`#SLEEP` in `esp_cosim_test`). Once the face is up, one
redraw a second costs about 33 ms on the v2 core, so the CPU sleeps about
97 % of the time.
Whether WFI saves power depends on clock gating the bitstream does not do
yet; measurement 1 shows it.
