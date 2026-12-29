# KUT-1

An open-source smartwatch built around my own 7-stage RISC-V CPU. An ESP32-S3 handles the always-on side (Bluetooth LE via Gadgetbridge, Lite watch face, notifications, sensors, turning crown, power management). When an app or game opens, it powers and loads a Gowin GW5A-25 FPGA running my custom RISC-V CPU, Zephyr RTOS, and a hardware sprite engine on a 1.43″ 466 × 466 AMOLED. A second FPGA image turns the watch into a Game Boy Color.

*Named **KUT-1** — "kut" is the blessing Tengri grants in Old Turkic belief; the boards, case, strap, and start-up screen carry Göktürk runes and Turkic art ([hw/watch1/README.md](hw/watch1/README.md)).*

![KUT-1 smartwatch 4K Cycles render — Titanium Gr5 case, natural PEEK exhibition back, and leather strap](hw/watch1/render/out/kut1_hero_full_4k.png)

| Close-up dial & anodized Ti Gr5 bezel | Exhibition PEEK back (Ø18 sapphire) | P131 8-layer PCB & internal stack |
| :---: | :---: | :---: |
| ![Close-up hero](hw/watch1/render/out/kut1_hero_4k.png) | ![Exhibition back](hw/watch1/render/out/kut1_back_4k.png) | ![PCB and internals](hw/watch1/render/out/kut1_internals_4k.png) |

## Status (December 2026)

- **CPU, SoC & timing:** the 7-stage RISC-V core, full SoC, and display engine are verified in Verilator simulation and close timing at **80.54 MHz** on the watch board's real GW5A-LV25 MG121 package and pinout (`fpga/watch/watch.sdc`, against the 75 MHz gate, 73% LUT, 50/56 BSRAM).
- **Devkit hardware bring-up (Tang Primer 25K + ESP32-S3):** the ESP32-S3 loads the 921 KB GW5A-25 bitstream over 4-wire SSPI from a cold FPGA in **1.59 s** (`Wakeup Done`), boots the Game Boy Color core, transfers a test ROM (`Cgb-Acid2`) in 180 ms, and runs at **~59.6 fps** with 0 bad packets ([BRINGUP.md](docs/watch1/BRINGUP.md)).
- **Watch hardware (current state: [STATUS.md](docs/watch1/STATUS.md); locked 2026-12-26: P131 + A10):**
  - **Main board `P131`** ([hw/watch1/kut1/dfm/P131/](hw/watch1/kut1/dfm/P131/)): Ø39 × 0.8 mm, 8-layer hole-free ENIG board with POFV filled vias-in-pad, 0.12 mm (~52 Ω) RF feed on `B.Cu` over `In6` GND, wide power buses (`0.20–0.35 mm`), via-hole-to-copper 0.20 mm except 55 places at 0.151-0.195 mm beside ball-grid pads, 190 footprints (153 top-side placements), passing all automated design checks ([DESIGN_CHECKS.md](docs/kut1/DESIGN_CHECKS.md), [BOARD_DATASHEET.md](docs/kut1/BOARD_DATASHEET.md), [INTERFACE_CHECK.md](docs/kut1/INTERFACE_CHECK.md), [FPGA_CHECK.md](docs/kut1/FPGA_CHECK.md)).
  - **CNC case `A10-R2`** ([hw/watch1/cnc/a10/](hw/watch1/cnc/a10/)): Ø44.8 × 14.74 mm, Titanium Gr5 (Ti-6Al-4V) mid-case, turning and pressable magnetic crown and `M1.6 × 0.35` axle with the `OQ` rune (bead-blasted, home-anodised bronze-gold) in PTFE/bronze bushing + natural PEEK exhibition back (`3.92 mm`, `0.70 mm` min floor) with Ø18 sapphire window, `Soberton SP-1308` speaker + sealed `sound_cover.step` + ported C-gasket + 3× Ø0.85 mm side ports, dual PEEK-rim 2.4 GHz antenna seats, extended lugs (`53.30 mm` span), and 1.40 × 0.77 mm FKM O-ring gland. `verify.py` passes across all 60 solids and all 190 `P131` component courtyards (0 overlaps).
  - **Next:** main board fabrication & assembly, CNC titanium/PEEK case machining, and back-flex order after display samples arrive in January 2027.

### Internal Mechanical Architecture

| Caseback & PCB Top-Down Layout | Vertical X-Z Cutaway (picture of the earlier 13.74 mm case) |
| :---: | :---: |
| ![A10-R2 caseback and P131 top-down internals](docs/kut1/img/internals_plan.png) | ![A10-R2 vertical cross-section cutaway](docs/kut1/img/internals_section.png) |

## The CPU

| | |
|---|---|
| Pipeline | 7 stages, in order (F1 F2 D X M1 M2 W), one instruction per cycle |
| ISA | RV32IM + Zba + Zbb + Zicsr + Zifencei + **Xw1game** (four custom 2D-math instructions for games) + **Xw1ai** (`DOT4`, int8 dot product for neural networks: 3.8× speedup on keyword spotting) |
| Branch prediction | 512-entry BTB, GShare (8192 counters), per-branch chooser, 8-entry return stack |
| Memory | 8 KB instruction and data caches, 8 KB ITCM and 8 KB DTCM, 12 KB boot ROM |
| Clock | 75 MHz target — closes at **80.54 MHz** on GW5A-LV25 MG121 (open-source Yosys + nextpnr-himbaechel flow) |
| CoreMark | **248** at 75 MHz (3.31 / MHz), **269** with hot code in ITCM (3.58 / MHz) |
| DOOM | Shareware demo at ~30 fps (cycle-accurate simulation) |
| Power | WFI stops the core until an interrupt; the display engine streams a frame only when pixels change |

The GFX engine composes two tile layers and 64 sprites one line at a time and streams them to the AMOLED over QSPI, locked to the panel's tearing signal (`TE`): 60 fps in a 390 × 390 window with no measurable CPU overhead.

## The Watch Hardware

| Subsystem | Design |
|---|---|
| Always-on MCU | ESP32-S3-PICO-1-N8R8 (Zephyr RTOS, BLE via Gadgetbridge, MCUboot OTA + 10 s hardware watchdog) |
| FPGA & memory | Gowin GW5A-LV25 (MG121 6 × 6 mm BGA), 64 MB OPI PSRAM (`APS512XXN`), 512 MB SPI-NAND (`W25N04KVZEIR`) |
| Display | 1.43″ 466 × 466 AMOLED (`TOH143XRT-01C`, CO5300 QSPI driver, on-cell touch) under Ø42.5 × 1.0 mm flat sapphire |
| Crown & haptics | Hole-free turning magnetic crown (diametrically magnetised N52 ring on titanium Gr5 `M1.6 × 0.35` threaded axle read through 0.50 mm solid Ti wall by `TMAG5273A1` at `0x35`), `DRV2605L` (on `BQ_SYS`) + `VG0625002U` LRA (`0.55+ Grms`) |
| Sensors & audio | `LSM6DSV16X` IMU (`0x6B`), `BMM150` compass (`0x12`), `MAX17048` fuel gauge (`0x36`), `MAXM86161` PPG (`0x62`), `MAX30208` skin temp (`0x51`), 2× `ICS-43434` I2S mics, `MAX98357A` amp + `Soberton SP-1308` speaker |
| Power & wireless | Ø35 × 4.8 mm round Li-ion (~530 mAh), pin-free Qi charging (`760308101208A` + `BQ51003` → `BQ25180`), `TPS63900` / `TPS62840` / `TPS62841` rails; 2.4 GHz curved PEEK-rim IFA + `Taoglas FXP75` backup (`AE201`) |
| Main board & flex | `P131` Ø39 × 0.8 mm 8-layer hole-free ENIG PCB + 2-layer 0.12 mm rear sensor flex (`hw/watch1/kut1/`) |
| Case | `A10-R2` CNC Titanium Gr5 mid-case/crown/axle + natural PEEK caseback (`44.8 × 14.74 mm`, 22 mm lugs, 53.30 mm span, [CASE_DATASHEET.md](docs/kut1/CASE_DATASHEET.md)) |

### Design Documentation

- **Generated & verified KUT-1 datasheets:** [docs/kut1/README.md](docs/kut1/README.md) ([BOARD_DATASHEET.md](docs/kut1/BOARD_DATASHEET.md), [CASE_DATASHEET.md](docs/kut1/CASE_DATASHEET.md), [INTERFACE_CHECK.md](docs/kut1/INTERFACE_CHECK.md), [FPGA_CHECK.md](docs/kut1/FPGA_CHECK.md), [DESIGN_CHECKS.md](docs/kut1/DESIGN_CHECKS.md))
- **Architecture & subsystems:** [SYSTEM_CONTRACT.md](docs/watch1/SYSTEM_CONTRACT.md), [CPU_V2.md](docs/watch1/CPU_V2.md), [GAME_ACCEL.md](docs/watch1/GAME_ACCEL.md), [AI.md](docs/watch1/AI.md), [PSRAM.md](docs/watch1/PSRAM.md), [NAND.md](docs/watch1/NAND.md), [ESP32.md](docs/watch1/ESP32.md), [GBC.md](docs/watch1/GBC.md), [AGB2D.md](docs/watch1/AGB2D.md), [POKEMON.md](docs/watch1/POKEMON.md), [GBA_FIT.md](docs/watch1/GBA_FIT.md)
- **Hardware & bring-up:** [hw/watch1/README.md](hw/watch1/README.md), [SHOPPING.md](hw/watch1/SHOPPING.md), [PCB_PLAN.md](docs/watch1/PCB_PLAN.md), [POWER_PLAN.md](docs/watch1/POWER_PLAN.md), [BATTERY.md](docs/watch1/BATTERY.md), [BRINGUP.md](docs/watch1/BRINGUP.md)

## Running Tests & Checks

Tools: [OSS CAD Suite](https://github.com/YosysHQ/oss-cad-suite-build) (Verilator, Yosys, nextpnr-himbaechel, Apicula, openFPGALoader), `riscv64-unknown-elf-gcc` with picolibc, Python 3, KiCad 9 (for PCB checks), CadQuery 2.8 (for `A10` case checks), and Zephyr 4.2 ([ZEPHYR.md](docs/watch1/ZEPHYR.md)).

```bash
make deps                     # riscv-tests, CoreMark, FreeRTOS (pinned)
make CPU=v2 v2_test           # directed and official tests on the 7-stage core
make CPU=v2 regress           # 200 random programs against the Python ISS
make CPU=v2 coremark          # CoreMark
make CPU=v2 aibench           # int8 keyword-spotting network, plain C vs DOT4
make SOC_CPU=v2 soc_test      # full SoC with SDRAM and boot ROM
make psram_test               # OPI PSRAM controller, standalone and in SoC
make nand_test                # SPI-NAND controller, standalone and in SoC
make gfx_test                 # GFX sprite engine against golden reference
make watch_timing             # GW5A-LV25 MG121 place-and-route on real watch pins
make esp_host_test            # ESP32 link, charger, crown & FPGA logic on host
make esp32_build_kut1         # ESP32-S3 firmware for KUT-1 (Zephyr SDK)

# KUT-1 hardware & case verification
PYTHONPATH=/usr/lib/python3/dist-packages python3 tools/kut1_docs/check_design.py
PYTHONPATH=/usr/lib/python3/dist-packages python3 tools/kut1_docs/interface_check.py
PYTHONPATH=/usr/lib/python3/dist-packages python3 tools/kut1_docs/fpga_check.py
python3 tools/kut1_docs/case_datasheet.py
cd hw/watch1/cnc/a10 && python3 a10.py && python3 verify.py
```

## Repository Layout

| Path | What |
|---|---|
| `rtl/v2/`, `rtl/soc/`, `rtl/` | 7-stage RISC-V core, SoC, PSRAM/NAND controllers, GFX sprite engine, original 5-stage core |
| `fpga/` | Tang Primer 25K devkit & KUT-1 GW5A-LV25 watch top-level, pin constraints (`watch.cst`, `watch.sdc`) |
| `esp32/` | Zephyr ESP32-S3 firmware (BLE, Lite watch face, crown, charger, haptics, FPGA loader, OTA) |
| `hw/watch1/kut1/` | Audit-fixed 8-layer `P131` main PCB, Gerbers, BOM/CPL, schematics, and A10-R2 rear sensor flex |
| `hw/watch1/cnc/a10/` | Titanium Gr5 + PEEK CNC case, **earlier 13.74 mm revision** (CadQuery scripts, STEP models, verification) |
| `hw/watch1/render/out/` | 4K Cycles OptiX showcase renders (`kut1_hero_full_4k.png`, `kut1_hero_4k.png`, `kut1_back_4k.png`, `kut1_internals_4k.png`) & 360° turntable viewer |
| `iss/`, `tests/`, `tb/`, `tools/` | Python reference ISS, testbenches, verification suites, and KUT-1 design checkers |
| `zephyr/`, `doom/`, `bench/` | Zephyr SoC/board/GFX module, DOOM port, and CoreMark/physics/AI benchmarks |
| `docs/kut1/`, `docs/watch1/` | Generated datasheets, pin checks, and architecture specifications |

## How It Was Built

KUT-1 grew out of [rv32cpu](docs/rv32cpu/README.md) (also published as [agent-riscv-doom](https://github.com/jemkox/agent-riscv-doom)). I set the architecture, hardware constraints, part selections, case/power/cost trade-offs, and verification gates, collaborating with AI coding agents (Claude and Gemini) on RTL, tests, KiCad/CadQuery generation scripts, and documentation.

## Honest Limits

- **Hardware bring-up status:** The CPU, SoC, and Game Boy Color core run on real silicon on a **Tang Primer 25K + ESP32-S3** devkit, and the watch FPGA image closes timing at 80.54 MHz. The custom **KUT-1 `P131` boards and `A10-R2` CNC case** have not yet been fabricated or brought up on hardware.
- **Open-source GW5A toolchain:** `nextpnr-himbaechel` checks clock periods (80.54 MHz vs 75 MHz) but not OPI PSRAM I/O timing windows, and has no GW5A clock-gate cell yet (WFI stops issue, not the clock tree).
- **To be verified on first unit:** Display jumper pin-1 polarity after panels arrive (Jan 2027), `U603` crown magnetic field swing, on-wrist NanoVNA antenna matching (`C210/L201/C211`), `SP-1308` acoustic tuning, and real light-sleep battery draw.

## License

MIT, see [LICENSE](LICENSE). Third-party components keep their own licences: [THIRD_PARTY.md](THIRD_PARTY.md).
