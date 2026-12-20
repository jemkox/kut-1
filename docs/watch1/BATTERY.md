# Battery life (estimate)

> **Historical (written 2026-11/12 for the earlier design: EVE PL471822GH 240 mAh cell, BQ25120A charger, 6 layers, Zeblaze donor case).** The current design is board P127 (8 layers) in the CNC case A10, BQ25180 charger, round Ø35 cell: see `docs/watch1/STATUS.md` ("The design") and `hw/watch1/SHOPPING.md`.

Status (2026-12-07): an estimate from datasheets and assumptions, not a
measurement. `python3 tools/battery.py` computes it; every input there is
marked D (datasheet or maker), M (measured here) or A (assumed, to be
measured on the board).

## Result

The 240 mAh cell (D-19, rev 1.31: EVE PL471822GH, the Amazfit GTS 2 cell,
23.4 × 17.5 × 4.6 mm, 3.85 V LiHV), 90 % of it usable, charged to 4.35 V:

| Day | Screen (Lite) | Full mode | Always-on | mAh a day | Battery life |
|---|---|---|---|---|---|
| Light: checks the time | 30 min | 0 min | no | 65 | 3.3 days |
| Typical: notifications, a few apps | 45 min | 20 min | no | 94–101 | 2.1–2.3 days |
| Typical with always-on face | 45 min | 20 min | yes | 162–169 | 31–32 h |
| Heavy: an hour of games | 60 min | 60 min | no | 141–162 | 32–37 h |

- A game without a break (Full mode) runs **2.9–4.0 h**.
- The Lite-mode face on without a break runs **4.4 h**.
- **Without light sleep, a typical day lasts about 7 h**: the ESP32 idles
  at tens of mA instead of ≈1.5 mA. The firmware light-sleeps since
  2026-12-08 (`esp32/src/sleep.c`, measurement 2 below); what the ESP32
  itself draws asleep is still to be measured on KUT-1's VBAT, since the
  Waveshare board's own parts hide it.

Why 240 mAh and not the 305 mAh round cell: the case, re-measured on
2026-12-07, has 7.5–8.2 mm under the display's ledge, not 9.3, and the
largest flat space beside the speaker box, the button and the charging
pins takes a 17.5 × 23.4 mm cell (`hw/watch1/fit/measure_2026-12-07.md`;
a card that size lay flat in the real case). The cell is rated for about
1C; the watch's short peaks pass that, and four 47 µF capacitors on VBAT
carry them. Charged to 4.35 V instead of its 4.4 V, it gives a few percent
less than these figures until its label is confirmed.

"Screen" is Lite mode: the ESP32 draws the face while the FPGA is off.
"Full mode" means the FPGA is on, for apps and games.

Each range comes from the FPGA's power, **measured 2026-12-07** on the Tang
Primer 25K with a USB meter at the board's 5 V input:

| FPGA state | W at the input |
|---|---|
| erased, the board's USB chip held off (devkit game wiring) | 0.422 |
| the devkit game's design, its menu | 0.595 |
| a blink design, the USB chip on | 0.506 |
| the SoC at 75 MHz (HOME), the loader waiting | 0.608 |
| the same, CoreMark running | 0.600 |
| the same, the W1 Clock on Zephyr, the CPU in WFI between seconds | 0.596 |

So the SoC costs about 0.09–0.10 W at the input, ≈80 mW at the FPGA's rails,
and the game's design about 0.17 W, ≈150 mW. The model uses 80–150 mW (it
was an assumed 80–200 mW). **WFI saves nothing measurable:** the clock in
WFI, CoreMark and the loader's busy loop all draw the same, so the power is
the clock tree and the always-running blocks, not the CPU's work. Clock
gating the core in WFI is the place to save. On a light day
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
| Conversion | 88 % | A: the FPGA rails' converters (TPS62841 and TPS62840 bucks, TPS63900 buck-boost); the BQ25180 only charges |

## What to measure first (on the boards)

1. **FPGA power: done 2026-12-07** (above): WFI saves nothing without
   clock gating.
2. **ESP32-S3 asleep with a BLE connection** to a phone (Gadgetbridge), at
   the connection interval it will use: a 1 s interval against 100 ms
   changes the light day by about a day. **Light sleep works since
   2026-12-08** on the Waveshare board, the whole board at its 5 V input,
   the panel off, the phone connected: **0.197 W (41 mA), against 0.260 W
   (53 mA) awake**. Gadgetbridge stays connected, a notification and the
   button wake the screen. The sleep counter showed 3920 sleeps and 48.6 s
   asleep over the minute or so the screen was off (2290 times the radio
   was awake and it waited). The rest of the 41 mA is the board's own:
   its regulators, the 8 MB PSRAM, the panel's supply, the touch chip, and
   the ESP32 waking every 50 ms to poll touch and the button. KUT-1's VBAT
   pin will show what the ESP32 itself draws.

   How it got there (`ESP32.md`, "Light sleep"): Zephyr 4.2's ESP32-S3 BT
   controller has modem sleep hardcoded off, and its own standby state
   light-sleeps with no wake-up source. A first try on 2026-12-07 with only
   `CONFIG_PM=y` did not boot at all: the sleep library put a few bytes in
   RTC memory, which Zephyr's simple boot cannot load. The face that
   "froze at 22:49" was the panel keeping the last frame of the previous
   firmware, and the 0.089 W (18 mA) read then was a chip stuck before its
   first line, **not a light-sleep figure** (as commit 435376f wrongly
   says).
3. **The display: done 2026-12-07** on the Waveshare board (its CO5300,
   the same controller), the whole board at its 5 V input with the phone
   connected: panel off 0.260 W, the W1 Clock face 0.280 W, full white at
   100 % 0.361–0.386 W; with the phone's Bluetooth off (the ESP32
   advertising) 0.284 W. So the face costs ≈4 mA and full white ≈26–33 mA
   above the panel off, far below the old "65 mA at 40 %" reading; the
   model now runs from 8 mA (black, still assumed) to 38 mA (white). Still
   to measure: the black screen and idle mode against the panel off, on
   the panel's own VBAT pin.

The CPU waits in WFI between redraws. The start-up simulation spends only
11 % of its cycles there, because it is mostly booting and drawing the
first screens (`#SLEEP` in `esp_cosim_test`). Once the face is up, one
redraw a second costs about 33 ms on the v2 core, so the CPU sleeps about
97 % of the time.
Whether WFI saves power depends on clock gating the bitstream does not do
yet; measurement 1 shows it.
