# KUT-1

An open-source smartwatch built around my own RISC-V CPU. An ESP32-S3 handles
the always-on side (Bluetooth LE, notifications, sensors, power management).
When an app or a game opens, it loads a Gowin GW5A FPGA that runs my 7-stage
RISC-V CPU, Zephyr RTOS, and a hardware sprite engine on a 1.43″ 466 × 466
AMOLED. A second FPGA image turns the watch into a Game Boy Color.

*Named **KUT-1** — "kut" is the blessing Tengri grants in Old Turkic belief; the
boards and start-up screen carry Göktürk runes and Turkic art
([hw/watch1/README.md](hw/watch1/README.md)).*

![KUT-1 concept render with its 6-layer ENIG PCB](hw/watch1/kut1_watch_showcase.jpg)
*Concept render of the assembled KUT-1 smartwatch alongside its Ø36 mm 6-layer matte-black ENIG main board.*

| Main board — display side (KiCad) | Main board — battery side (KiCad) | Back sensor flex (2-layer) | Start-up screen |
| :---: | :---: | :---: | :---: |
| ![Main board display side](hw/watch1/kut1_render.png) | ![Main board battery side](hw/watch1/kut1_render_battery_side.png) | ![Back flex](hw/watch1/backflex/kut1_flex_render.png) | ![KUT-1 boot screen](hw/watch1/kut1_logo_screen.png) |

## Status (December 2026)

- **CPU, SoC & timing:** the 7-stage RISC-V core, full SoC, and display engine
  are verified in Verilator simulation and close timing at **78.6 MHz** on the
  watch board's real GW5A-LV25 package and pinout (`make watch_timing`, against
  the 75 MHz gate).
- **Devkit hardware bring-up (Tang Primer 25K + ESP32-S3):** the ESP32-S3 loads
  the 921 KB GW5A-25 bitstream over 4-wire SSPI from a cold FPGA in **1.59 s**
  (`Wakeup Done`), boots the Game Boy Color core, transfers a test ROM
  (`Cgb-Acid2`) in 180 ms, and runs at **~59.6 fps** with 0 bad packets
  ([BRINGUP.md](docs/watch1/BRINGUP.md)).
- **Watch PCB & flex (KiCad 9):** both the **Ø36 mm 6-layer 0.8 mm main board**
  (ENIG, via-in-pad / POFV, solid `In1`/`In4` ground planes, 0 DRC violations,
  0 unconnected pads, 0 ERC errors) and the **2-layer sensor back flex** are
  completely routed with Gerbers, drills, BOM, and CPL files ready for
  fabrication ([hw/watch1/](hw/watch1/README.md),
  [SHOPPING.md](hw/watch1/SHOPPING.md)).

## The CPU

| | |
|---|---|
| Pipeline | 7 stages, in order (F1 F2 D X M1 M2 W), one instruction per cycle |
| ISA | RV32IM + Zba + Zbb + Zicsr + Zifencei + **Xw1game** (four custom 2D-math instructions for games) + **Xw1ai** (`DOT4`, an int8 dot product for neural networks: 3.8× on a keyword-spotting network) |
| Branch prediction | 512-entry BTB, GShare (8192 counters), per-branch chooser, 8-entry return stack |
| Memory | 8 KB instruction and data caches, 8 KB ITCM and 8 KB DTCM, 12 KB boot ROM |
| Clock | **78.6 MHz** on the watch board's GW5A-LV25MG121 (nextpnr, open-source flow; 75 MHz gate) |
| CoreMark | **248** at 75 MHz (3.31 / MHz), **269** with hot code in the ITCM (3.58 / MHz) |
| DOOM | the shareware demo at about 30 fps (simulated, cycle-accurate) |
| Power | WFI stops the core until an interrupt; the display engine sends a frame only when the picture changed |

The GFX engine composes two tile layers and 64 sprites one line at a time
and streams them to the AMOLED over QSPI, locked to the panel's tearing
signal: 60 fps in a 390 × 390 window, with no measurable cost to the CPU.

## Hardware

| Subsystem | Choice |
|---|---|
| Main PCB | Ø36.1 mm, 6-layer FR-4 (`0.8 mm`), ENIG, via-in-pad (POFV), 0.09 mm tracks/gaps, 0.15 / 0.25 mm vias ([hw/watch1/](hw/watch1/README.md)) |
| Back flex PCB | 2-layer polyimide flex (`0.12 mm`), stiffened 12-pin F32Q tail ([hw/watch1/backflex/](hw/watch1/README.md)) |
| Always-on MCU | ESP32-S3-PICO-1-N8R8 (Zephyr RTOS, BLE via Gadgetbridge, 4-wire SSPI FPGA loader) |
| FPGA & memory | Gowin GW5A-LV25MG121 (6 × 6 mm 0.5 mm BGA), 64 MB OPI PSRAM (`APS512XXN-OBR-BG`), 512 MB SPI-NAND (`W25N04KVZEIR`) |
| Display | 1.43″ 466 × 466 AMOLED (`TOH143XRT-01CG2`), CO5300 QSPI driver, on-cell touch |
| Sensors | ST `LSM6DSV16X` (6-axis IMU + sensor fusion), `TMAG5273` (magnetic crown scroll wheel), `MAXM86161` (HR/SpO2), `MAX30208` (skin temp) |
| Audio & haptics | Dual `ICS-43434` I2S mics, `MAX98357A` I2S amp, `PUI Audio AS01508MS-SC11-WP-R` IP67 speaker, `DRV2605L` + LRA |
| Power | `BQ25120A` PMIC/charger (`PESD5V0S1BL` ESD), `MAX17048` fuel gauge, `TPS63900` / `TPS62840` / `TPS62841` rails, ≈305 mAh round Li-Po |

Full BOM, schematic PDF, PCB PDF, Gerbers, and sourcing notes:
[hw/watch1/README.md](hw/watch1/README.md),
[hw/watch1/SHOPPING.md](hw/watch1/SHOPPING.md),
[PARTS_CHECK.md](docs/watch1/PARTS_CHECK.md).

## Documentation

- Architecture & CPU: [CPU_V2.md](docs/watch1/CPU_V2.md), [GAME_ACCEL.md](docs/watch1/GAME_ACCEL.md), [AI.md](docs/watch1/AI.md), [SYSTEM_CONTRACT.md](docs/watch1/SYSTEM_CONTRACT.md)
- Memory & peripherals: [PSRAM.md](docs/watch1/PSRAM.md), [NAND.md](docs/watch1/NAND.md), [ESP32.md](docs/watch1/ESP32.md), [ZEPHYR.md](docs/watch1/ZEPHYR.md)
- Hardware & power: [hw/watch1/README.md](hw/watch1/README.md), [PCB_PLAN.md](docs/watch1/PCB_PLAN.md), [POWER_PLAN.md](docs/watch1/POWER_PLAN.md), [BATTERY.md](docs/watch1/BATTERY.md)
- Bring-up & games: [BRINGUP.md](docs/watch1/BRINGUP.md), [GBC.md](docs/watch1/GBC.md), [GBA_FIT.md](docs/watch1/GBA_FIT.md), [POKEMON.md](docs/watch1/POKEMON.md), [AGB2D.md](docs/watch1/AGB2D.md)

## Running it

Tools: [OSS CAD Suite](https://github.com/YosysHQ/oss-cad-suite-build)
(Verilator, Yosys, nextpnr-himbaechel, Apicula, openFPGALoader), a
`riscv64-unknown-elf-gcc` with picolibc, Python 3, KiCad 9 (for `hw/watch1/`),
and Zephyr 4.2 for the Zephyr targets ([ZEPHYR.md](docs/watch1/ZEPHYR.md)).

```bash
make deps                     # riscv-tests, CoreMark, FreeRTOS (pinned)
make CPU=v2 v2_test           # directed and official tests on the 7-stage core
make CPU=v2 regress           # 200 random programs against the Python ISS
make CPU=v2 coremark          # CoreMark
make CPU=v2 aibench           # int8 keyword-spotting network, plain C against DOT4
make SOC_CPU=v2 soc_test      # the whole SoC with SDRAM and boot ROM
make loader_test              # programs sent over the UART to the boot loader
make psram_test               # the watch's PSRAM controller, alone and under the SoC
make nand_test                # the watch's SPI NAND controller, alone and under the SoC
make zephyr_test              # Zephyr: boot, timers, threads, the GFX driver and its demo
make gfx_test                 # GFX engine against a reference renderer, pixel for pixel
make soc_timing               # place and route on the GW5A-25, 5 seeds (GAME image)
make soc_timing_home          # the same for the HOME image (DOT4, framebuffer display)
make watch_timing             # the watch board's FPGA on its real package and pins
make fbq_test                 # HOME's framebuffer display streamer, pixel for pixel
make nand_boot_test           # the watch's boot ROM: ESP32 handshake, firmware from NAND
make zephyr_clock_test        # W1 Clock, the LVGL watch face on the HOME display
make esp_host_test            # the ESP32 firmware's link and FPGA logic, on the PC
make esp_cosim_test           # power-on to watch face: ESP32 code, boot ROM, NAND, Zephyr
make esp32_build              # the ESP32-S3 firmware (Zephyr SDK Xtensa toolchain needed)
make esp32_build_waveshare    # the same for the Waveshare ESP32-S3 AMOLED board: phone link, Lite-mode face
make amoled_test              # the ESP32's panel driver against the AMOLED model, pixel for pixel
make save_host_test           # the save partition's record store, power cut at every step
make zephyr_save_test         # the save partition through Zephyr's NAND driver on the SoC
make zephyr_boards            # Zephyr apps built for the Tang Primer 25K and the watch boards
make CPU=v2 kws_test          # the trained voice model on the core, plain C and DOT4, against the PC
make CPU=v2 platform_id_test  # the CPU's platform ID register, RTL against the ISS
make platform_guard_test      # a core without the platform ID does not boot
```

On a Tang Primer 25K, bring-up goes from blinking an LED to ESP32-S3 SSPI
bitstream loading and the Game Boy Color core: [BRINGUP.md](docs/watch1/BRINGUP.md).

## Repository layout

| Path | What |
|---|---|
| `hw/watch1/` | KiCad 9 schematics, 6-layer main PCB, 2-layer back flex, generators, renders, and fab files (Gerbers, BOM, CPL) |
| `rtl/v2/` | the 7-stage RISC-V core |
| `rtl/soc/` | the SoC: bus, SDRAM and PSRAM controllers, NAND controller, UARTs, CLINT, PLIC, GFX & AGB2D engines |
| `rtl/gbc/` | Game Boy Color FPGA core and devkit bridge |
| `rtl/` | the original 5-stage core (v1) and shared blocks |
| `esp32/` | ESP32-S3 Zephyr firmware (SSPI FPGA loader, AMOLED driver, BLE/Gadgetbridge link, voice KWS) |
| `zephyr/` | Zephyr module for the FPGA SoC: board, drivers (GFX, FBQ, SPI-NAND, link), apps |
| `fpga/primer25k/` | Tang Primer 25K top level, pins and bring-up designs |
| `fpga/watch/` | Watch board GW5A-LV25MG121 top level and pin constraints |
| `iss/` | Python instruction-set simulator, the reference for every test |
| `tests/`, `tb/`, `tools/` | tests, testbenches, generators and checkers |
| `bench/` | CoreMark, physics benchmark, keyword-spotting benchmark, SoC harness |
| `doom/` | DOOM ported to the CPU |
| `common/`, `include/` | shared link protocol, save store, KWS model, C headers |
| `sim/antenna/` | openEMS 2.4 GHz radio simulation |
| `docs/watch1/` | architecture, bring-up, and design documents |

## How it was built

KUT-1 started from [rv32cpu](docs/rv32cpu/README.md), a 5-stage RISC-V CPU
that runs DOOM, which a local AI coding agent built under rules I set up (also
published as [agent-riscv](https://github.com/jemkox/agent-riscv)).

For KUT-1 I worked with Claude Code (Anthropic) as the main engineer on the
RTL, tests, KiCad generators, tools, and documents. I set the goals and the
constraints, made the design decisions (the parts, the case, the power and cost
trade-offs, which upgrades to pursue and which to drop), required every change
to pass the simulation, DRC, and timing gates, and do the hardware bring-up.

## Honest limits

- The custom Ø36 mm KUT-1 main PCB and back flex are routed and ready to order,
  but have not yet been fabricated or assembled; real-hardware testing so far
  is on the Tang Primer 25K + ESP32-S3 devkit setup (`BRINGUP.md`).
- From about 60 % use of the FPGA, nextpnr's placer cannot legalise some
  seeds at all (its other placer crashes on this design). The timing gate
  therefore replaces a seed that does not place with the next one, up to 5
  more, and lists them; it still needs 5 placed seeds at 75 MHz or better.
- The open-source toolchain has no clock-gate cell for the GW5A yet, so the
  sleeping core's clock still runs.
- In `hw/watch1/fab/watch1-bom.csv`, LCSC part numbers (`JLCPCB Part #`) are
  still being finalized before ordering factory assembly.

## License

MIT, see [LICENSE](LICENSE). Third-party parts keep their own licences:
[THIRD_PARTY.md](THIRD_PARTY.md).
