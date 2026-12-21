# KUT-1 handoff (updated 2026-12-20 — audit-ready lockdown)

Read this, then `docs/watch1/STATUS.md` (its top table is the frozen design,
its "Open items" A/B/C are the only to-do list). This page says where we
are headed and how to work; STATUS has the detail.

## Where we are

- **The design is frozen (2026-12-18; full audit fixes applied 2026-12-20):** main board **P128**
  (`hw/watch1/kut1/dfm/P128/`, 8 layers, Ø39 × 0.8 mm, hole-free, 0 ERC / 0 DRC / 0 opens / 0 parity) in the
  CNC case **A10** (`hw/watch1/cnc/a10/`, 56 valid solids, 0 overlaps across all 191 P128 parts). No redesigns. Only fixes for
  real, verified errors, each checked against a datasheet or the CAD, and
  logged in STATUS.
- **Nothing is ordered yet.** No KUT-1 hardware exists. The CPU/SoC already
  runs on a Tang Primer 25K devkit.

## Decisions made on 2026-12-19 (do not reopen them)

| Topic | Decision |
|---|---|
| Board maker | **JLCPCB.** Re-upload **`hw/watch1/kut1/dfm/P128/KUT1_P128_JLCPCB.zip`** + **`dfm/P128/order/{watch1-bom.csv, watch1-cpl.csv}`** (54 BOM lines, 154 placements, 54/54 LCSC). Select 8-layer 0.8 mm, matte black mask, ENIG, via-in-pad (filled & capped), "review before payment" (0.125 mm BGA hole-to-copper rule). Sunkey (accepts 0.10–0.13 mm) is the fallback |
| Case material | **Titanium Gr5 (Ti-6Al-4V)** mid-case, crown, axle, badge, bead-blasted, **anodised bronze-gold by the user at home**; **natural/tan PEEK caseback**. Real bronze was dropped for cost (Weerg CuSn12 quote €463 a set, in STATUS) |
| Crown | Turns (no push). **U603 TMAG5273A1 is fitted** (BOM/CPL updated, no Gerber change); driver `esp32/w1esp/w1_crown.c`. The crown magnet must be **diametrically magnetised** |
| Push button | **None** in A10. J103 is for a bench switch only |
| Strap | The leather design in the **collection photo** (crown, stars, runes, chevrons, two keepers, wide buckle), in `hw/watch1/render/strap_real.py`. Not the older ibex art |
| Pushing | The user pushes to GitHub after setting it up. **Agents never push** |

## Fixed today (all committed)

- **BMM150 address:** its straps (CSB high, SDO low) give **0x12**; firmware and docs said 0x10. Fixed, and `check_design.py` now checks it.
- **O-ring gland:** 1.25 mm wide reached 94 % fill at the tolerance corner. Widened to **1.40 × 0.77 mm** (73 % nominal, 84 % worst case); A10 rebuilt.
- **Case fit:** `cnc/a10/verify.py` was checking an old 166-part layout. It now checks all 188 P127 parts (184/185 fitted) and passes.
- **Firmware:** `hal.c` holds FPGA RECONFIG_N low during NAND-only reads. Crown driver plus PC test (`tests/esp32/test_crown.c`, 1676 checks). Lite face: crown forward opens the inbox and steps through it, back opens the games or returns to the face.
- **Docs:**
  - STATUS rewritten (design table, renumbered open items), SYSTEM_CONTRACT rev 1.32, SHOPPING, the READMEs and the power plan.
  - Old studies carry "Superseded" banners.
  - `KUT-1_drawings.pdf` is marked as the OLD 6-layer/donor set.
- **Renders and 3D viewer:** `hw/watch1/render/`, `hw/watch1/viewer/` (see their READMEs).

Gemini's "neon bug findings" audit was checked line by line. The two items
above were real. Several were wrong:
- no display bus contention;
- PSRAM skew is 12.6 mm, ≈80 ps, harmless at 75 MHz;
- `fpga_netlist_check.py` is for the iCE40 CPU build, on purpose;
- AE201 is only the antenna feed.

The rest was already known and logged.

## Waiting on others

- **PCBWay (titanium case):** 2026-12-19 STEPs (`midcase`, `crown`, `axle`,
  `badge` in Ti Gr5 bead blast, no anodize; `back` + `carrier0` ×2 in natural
  PEEK) uploaded to PCBWay's online CNC form on 2026-12-20 with all remarks
  from `hw/watch1/cnc/a10/QUOTE_REQUEST.md` — **NOT submitted yet** (needs
  user OK). System pre-quote (excl. VAT/duties): **$338.90** for 1 set
  ($270.19 without carrier) + $29.58 DHL to Italy (**$368.48**; FedEx-FICP
  $21.54); 2 sets **$610.41** + $29.58 (**$639.99**). Official price follows
  engineer review after Submit Request. May go through PCBWay sponsorship
  (application sent 2026-12-18).
- **PowerStream:** quote for the Ø35 × 4.8 mm GMT483533-PCB cell (NTC lead,
  3.7 V or LiHV).
- **Tailor Pixels:** displays ship 5 Jan, arrive after 10 Jan 2027. Then the
  display jumper and J501 pin 1 are settled on the sample (STATUS A3).

## Useful work while waiting (STATUS numbers; suggested order)

1. **A8 antenna and A9 speaker (CAD & parts locked 2026-12-20; `verify.py` 57 solids PASS):**
   - **A8:** modelled both a custom curved-arc 2.45 GHz IFA (`antenna_arc`, `r = 16.7..19.7`, `+108°..+156°`, to panelize on the A4 back-flex order) and a drop-in **Taoglas `FXP75`** backup (`antenna_fxp75`, `5.9 × 4.1 × 0.24 mm` at `(+16.0, -7.4)`, `-25°`) in `back.step`. Feed via stripped Ø0.81 mm 50 Ω micro-coax to `AE201` + `GND`; tune `C210/L201/C211` **assembled and on the wrist** with a NanoVNA.
   - **A9:** **Soberton `SP-1308`** (`13.0 × 8.0 × 2.50 mm`, `6 Ω`, `800 mW`, `90 dB SPL`, `400 Hz–20 kHz`) modelled in a `+0.80 mm` deeper PEEK `back.step` (`13.14 mm` total watch; also boosts Qi-coil-to-cell gap from `0.15` to **`0.95 mm`**!), with `0.5 mm` Poron front gasket (`0.25 mm` squeezed), `~250 mm³` sealed PEEK back chambers, and enlarged **3 × `Ø0.85 mm`** side ports. **DSP done:** 380 Hz Butterworth HPF + soft-knee limiter implemented in `esp32/w1esp/w1_audio.c` and wired into `esp32/src/audio.c`. Remember to re-upload the updated `back.step` (2026-12-20) to PCBWay when submitting!
2. **A4 back-flex order files (done 2026-12-20, `hw/watch1/kut1/flex/order/`):**
   `flex_order.py` generated `KUT1_backflex_JLCPCB.zip` (with `stiffener_spec.txt`
   to `0.30 ± 0.03 mm` at J701), `backflex-bom.csv` (6/6 LCSC codes),
   `backflex-cpl.csv` (10 placements), and `ORDER_NOTES.md`. Ready to order once
   Tailor Pixels panels arrive after Jan 10 (panelize display jumper + curved
   2.45 GHz IFA antenna).
3. **A5 LCSC part numbers (done 2026-12-20):** all 55 lines in
   `hw/watch1/kut1/dfm/P127/order/watch1-bom.csv` carry live-verified LCSC codes
   (`p127_order.py`); zero/low-stock parts swapped to in-stock drop-ins. Note:
   consign `U401` (PSRAM), `J501` (from Tailor Pixels), and Global-Source/consign
   `U106` (`TPS62840YBGR`, only 1 left at JLC).
4. **Haptics upgraded 4.6× (2026-12-20):** deepened A10's `(14, 0)` LRA pocket
   by `0.30 mm` (`Ø6.7 × 2.9 mm`, `0.47 mm` PEEK floor, `0.25 mm` below cell)
   to fit the wire-lead **Vybronics `VG0625002U`** (`Ø6.0 × 2.6 mm`,
   **`0.55+ Grms`**, `260 Hz`, `0.7 Vrms`, vs `0.12 Grms` on `VG0415001W`);
   shifted backup `FXP75` seat slightly to `(+16.0, -7.4, -25°)`; `verify.py`
   57 solids / 0 overlaps PASS; `esp32/src/haptics.c` uses `w1_haptic_lra0625`.
5. **B8 drivers + Zephyr wiring + brick-hardening (done 2026-12-20):** all six
   pure-C11 drivers + PC register-model / DSP tests written, wired into
   `esp32/CMakeLists.txt` and `Makefile` (`esp_host_test`), passing under
   `-Werror -fsanitize=undefined`, AND wired into `esp32/src/sensors.c` (IMU
   wrist-tilt/double-tap wake + pedometer, fuel gauge, on-demand compass/PPG,
   polled 0x51-safe skin temp + `sens` shell), `esp32/src/audio.c` (I2S0 TX
   `AMP_EN` gated chimes + `audio tone` shell), `src/phone.c`, and `src/main.c`
   (10 s hardware WDT now armed FIRST thing in `main()`, MCUboot confirms OTA
   only after BT + first main-loop pass).
6. **C5 battery estimate (done 2026-12-20):** `tools/battery.py` and
   `docs/watch1/BATTERY.md` updated for the 530 mAh round cell (477 mAh usable)
   with 1.9 mA BLE light sleep (2.20 mA total floor), FPGA/PSRAM power-gated
   off outside apps/games, AMOLED on-time, and TMAG5273 W&S: **6.2 days light**,
   **4.1–4.4 days typical**, **2.6–2.7 days AOD**, **2.7–3.0 days heavy**,
   **6.0–8.3 h continuous gaming**, plus an 8-point first-board measurement
   checklist.
7. **A13 carrier ring (docs updated 2026-12-20):** `carrier0.step` (Qty 2 per
   set, PEEK or POM) is now in `cnc/a10/QUOTE_REQUEST.md` and the two compliant
   pads (`pad0/1`) + crown thrust washer are in `SHOPPING.md`; still needs to
   be ordered with the case.
8. **A14 serviceability (done 2026-12-20, `docs/watch1/SERVICE_AND_FINISH.md`):**
   Hirose `FH34SRJ` rated **20 mating cycles**; CAD tail path = **17.31 mm**
   (only **4.18 mm** vertical lift before taut → hinge from 6 o'clock, never
   yank straight off); mandatory copper-free nickel/PTFE anti-seize on M1.6
   stainless screws in Ti Gr5 every time; M1.6 × 1.5D Helicoil fallback.
9. **A15 anodising touch-up (done 2026-12-20, `docs/watch1/SERVICE_AND_FINISH.md`):**
   full coupon validation test plan for brush/pen anodising on bead-blasted Gr5
   scrap with bonded sapphire + glue samples before trying on the watch.
10. **Answered critiques (do not redo):** an outside review raised rev-1
    risk, ESP32 power, RF in titanium, opening the case, PSRAM supply,
    acoustics and the leather strap. What is real is in A8, A9, A13–A15 and C5.
    The rest is already covered: bring-up out of the case, rail by rail, 2
    of 5 boards assembled; FPGA/PSRAM power-gated by design; PSRAM
    consigned; a rubber strap for workouts, where the leather strap's
    looser fit would hurt heart-rate readings. P127 is standard 8-layer,
    not HDI.

## How to work here

- **Machine:** an Android phone (proot Ubuntu, arm64). **RAM is tight:**
  - A runaway command can make Android kill all of Termux. Keep builds light (-j2, small batches).
  - If something ends with "Killed"/137, read `~/.cache/mobile-ai/ram-guard.log`, then make the job lighter. Do not rerun it unchanged.
- **Checks to run after a change:**
  - `PYTHONPATH=/usr/lib/python3/dist-packages python3 tools/kut1_docs/check_design.py` (13/13 today)
  - `…/board_datasheet.py`, `…/interface_check.py`, `…/fpga_check.py`
  - `python3 tools/kut1_docs/case_datasheet.py`
  - Case fit: `cd hw/watch1/cnc/a10 && ~/.venvs/cq/bin/python a10.py && ~/.venvs/cq/bin/python verify.py` (CadQuery 2.8 is in `~/.venvs/cq`; run long jobs detached)
- **ESP32 tests:**
  - ASan cannot run under proot, so compile with `-fsanitize=undefined` only, e.g. `cc -std=c11 -Wall -Wextra -Werror -fsanitize=undefined -Iesp32/w1esp/include tests/esp32/test_crown.c esp32/w1esp/w1_crown.c -lm`.
  - Zephyr is not installed on the phone: the firmware builds only on the user's PC (`make esp32_build`).
- **Browser:** the user's real Brave, driven over CDP. **Never bring it to
  the front**; open background tabs (`context.newPage()`).
- **Rules:**
  - Ask before sending emails, submitting forms, buying or paying anything.
  - No personal details in outside requests.
  - Commit with clear messages; never push.
  - The `agent/` and `phone/` changes in the working tree are the user's own work: leave them alone.
