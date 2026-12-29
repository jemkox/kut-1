# The watch board: FPGA pins, banks and what the PCB needs

> **2026-12-26:** the board is **P131** (same circuit as the P129 named below; J501 turned, rerouted) and the case is 14.74 mm thick (mid-case 10.82). Current facts: `STATUS.md`.

> **2026-12-21:** the pins and banks below are what the board uses (written on P129, same on P131) (`docs/kut1/FPGA_CHECK.md` checks `fpga/watch/watch.cst` against P131). It is 8 layers (≥ 0.125 mm via-hole-to-copper), BQ25180 power-path (`BQ_SYS`), GPIO48 → `EXP_RST_N`, and 2-pad coax `AE201` on `B.Cu` (STATUS A8).

Status (2026-11-14): a pin and bank plan for the watch's FPGA on its real
package, checked by place and route and against Gowin's pinout workbook
(UG985 1.9.5E, the "Pin List MG121N" and "Power" sheets). It is not a
schematic. What UG985 does not settle is marked **check in UG704** (the
programming and configuration guide).

## The FPGA and its package

**GW5A-LV25MG121** (contract D-11, `PARTS_CHECK.md`): a 6 × 6 mm BGA, 11 × 11
balls at 0.5 mm. The open-source tools know its ball map (`MBGA121N` in
Apicula's database). It has 86 I/O-capable balls:

| Bank | I/O balls | What it holds |
|---|---|---|
| 0 | 6 | the clock input (global clock pins F6/F7, J8/K8) |
| 1 | 10 | the AMOLED's QSPI and TE (3.3 V) |
| 2 | 12 | NAND, UART1 (the ESP32 link), UART0 (test pads) |
| 3 | 4 | spare |
| 4 | 11 | configuration: DONE (D7), READY (E8), CCLK, MCS_N, the MSPI pins |
| 5 | 13 | configuration: SSPI (CLK C1, CS_N B1, SI A3, SO A2), RECONFIG_N (D8), I2C-boot pins |
| 6 | 10 | spare (1.8 V) |
| 7 | 16 | the PSRAM |
| 10 | 4 | JTAG (TCK C1, TMS B1, TDI A3, TDO A2) |

On this package the four JTAG balls are also the SSPI balls (UG985: "the
two pins are shorted together"): C1 is TCK and SSPI_CLK, B1 is TMS and
SSPI_CS_N, A3 is TDI and SI, A2 is TDO and SO. The package also fixes the
configuration mode: MODE1 is grounded inside it, MODE0 tied to VCCIO,
MODE2 not bonded. PUDC_B is grounded too, so **every user I/O has a weak
pull-up while the FPGA configures** (the PSRAM's CE# stays deselected,
which is what it wants).

**What the fixed MODE pins select** (UG704 1.0.9E Table 3-1, the Arora V
138K / 75K guide):
- MODE[2:0] = 001 is MSPI, 010 SSPI, 101 JTAG only. JTAG works in every
  mode.
- UG704 says unbonded MODE pins are grounded, so the MG121 reads 001: MSPI.
- In MSPI mode, *"FPGA automatically enters SSPI mode after MSPI loading,
  regardless of success or failure (CLKHOLD_N must be held high)"*. With
  no flash on the MSPI pins, the FPGA tries for about 32 ms (UG704 3.5.2,
  Tc), gives up, and waits in SSPI mode for the ESP32. That is the
  contract's flow, so it holds.
- The caveat: UG704 says the same MODE value can mean different modes on
  different Gowin parts, and its 25K tables moved to another guide. Check
  it on the devkit (`BRINGUP.md`) before the board is ordered. If it turns
  out different, the ESP32 loads over JTAG on the same four balls instead.

The ESP32's loader follows UG704's SSPI sequence (section 3.5,
`esp32/w1esp/w1_gowin.c`, tested against a model of the configuration
port in `make esp_host_test`):
1. Read ID, then Read Status.
2. Reinit if the status shows an error; Erase SRAM if the FPGA is already
   configured, then 10 ms.
3. Init Address, Write Enable.
4. Write Data: `3Bh` and the bitstream, CS held low.
5. Write Disable.

Each instruction is preceded by clocks with CS high.

## The plan (`fpga/watch/watch.cst`)

| Signals | Bank | VCCIO | Balls |
|---|---|---|---|
| 25 MHz oscillator | 2 | 3.3 V | L4 (GCLKT_4, also RPLL1's input; moved from F7 on 2026-12-06: F7 sits in the BGA's middle and could not reach the oscillator through the via field) |
| PSRAM DQ[7:0] | 7 | 1.8 V | G11, G10, K11, L11, L10, K10, L7, L8 |
| PSRAM DQS, CK, CE# | 7 | 1.8 V | K7, J7, H11 |
| AMOLED SCLK, CS#, D[3:0], TE | 1 | 3.3 V | H5, J5, G7, L5, H7, H8, F5 (D1 moved from G8 to L5, 2026-12-05: G8 is boxed in by the board's vias) |
| NAND SCK, CS#, IO[3:0] | 2 | 3.3 V | L2, L1, K1, K2, J4, K4 |
| UART1 TX / RX (ESP32 link) | 2 | 3.3 V | G1 / G2 |
| UART0 TX / RX (test pads) | 2 | 3.3 V | J1 / J2 |
| SSPI, RECONFIG_N, DONE, READY | 5 / 4 | 3.3 V | C1, B1, A3, A2, D8, D7, E8 |

- **PSRAM placement:** its double-data-rate signals (DQ, DQS, CK) need the
  I/O cells' DDR logic. The corner pair IOT1 (J10 / J11) has none: the
  first run put a DQ there and failed on every seed. They now sit on
  IOT7–IOT23; CE# is a plain output and takes a corner ball.
- **Voltages:** the PSRAM (AP Memory APS512XXN) is 1.8 V only and the NAND
  (W25N04KV) 3.3 V only. UG985 shows the MG121 has five VCCIO balls for its
  nine banks, shared in pairs. The plan fits them:

| Supply ball | Banks | Voltage | On it |
|---|---|---|---|
| VCCIO6_7 (F10) | 6, 7 | 1.8 V | the PSRAM alone; bank 6 spare (1.8 V I/O) |
| VCCIO0_1 (J9) | 0, 1 | 3.3 V | the oscillator and the AMOLED |
| VCCIO2_3 (A4) | 2, 3 | 3.3 V | the NAND and the UARTs; bank 3 spare (3.3 V I/O) |
| VCCIO4 (D4) | 4 | 3.3 V | DONE, READY |
| VCCIO5_10 (D2) | 5, 10 (JTAG) | 3.3 V | SSPI / JTAG, RECONFIG_N: the ESP32's side |

  **Why the AMOLED is at 3.3 V:** in Lite mode the ESP32 drives the same
  panel, and the ESP32-S3's I/O is 3.3 V only. The panel's IOVCC is
  therefore 3.3 V, and the FPGA's side must match. The bus switch passes
  levels; it does not shift them. (The first plan had the AMOLED on bank 6
  at 1.8 V with the PSRAM; found while drafting the power plan.)

## Place and route on the real package

`make watch_timing` builds `fpga/watch/watch_top.sv`: the HOME image with
the PSRAM controller, the NAND controller, the framebuffer display, both
UARTs, and a 25 MHz → 75 MHz PLL. It then places and routes it on
`GW5A-LV25MG121NC1/I0` with these pins:

| | Result |
|---|---|
| Timing | **75.7–83.5 MHz**, every placed seed above 75 MHz: 5 seeds with the first pin plan, 3 more after the AMOLED moved to bank 1 (75.7, 78.3, 79.4) |
| Critical paths | into the PSRAM PHY's read registers (`SOC.RAM.PHY.rd_*`) |
| Logic | 17 476 of 23 040 LUT4s (**75.9 %**), 6 957 flip-flops |
| Block RAM | **50 of 56** BSRAMs |
| Multipliers | 8 of 28 |

**It fits and meets timing, but with little room left.** The devkit's HOME
build is 64 % logic and 44 BSRAMs; the watch adds the PSRAM and NAND
controllers. The gates for this build are raised to 80 % and 52
(`make watch_timing`) so new hardware features show up as they eat into
that. More hardware (a larger accelerator, the GFX engine together with
HOME) does not fit this FPGA. Software can still grow freely: it lives in
the PSRAM.

## The ESP32-S3-PICO-1's pins

From the PICO-1 datasheet (v1.2):
- **Taken inside the package:** GPIO 26 and 33–37 are the N8R8's octal
  PSRAM, which leaves 33 GPIOs (0–21, 38–48). GPIO 15 / 16 go to a 32 kHz
  crystal (`POWER_PLAN.md`), so 31 remain for the contract's 30 signals.
- **Strapping pins:** each carries a signal that sits at the right level
  at reset.
- **SPI2:** on its IO_MUX pins, for full speed to the NAND and the FPGA.
- **Domains:** the switched-domain signals sit together (GPIO 6–14).

| GPIO | Signal | Domain | Why here |
|---|---|---|---|
| 0 | `LCD_CS_N` | always-on | strap: must be high at reset (SPI boot); the CS pull-up does that |
| 1 / 2 | `I2C_SDA` / `I2C_SCL` | always-on | |
| 3 | `IMU_INT1` | always-on | strap (JTAG source, floating by default); RTC GPIO: wakes from deep sleep |
| 4 | `TOUCH_INT` | always-on | RTC GPIO: wake |
| 5 | `EXP_INT_N` | always-on | RTC GPIO: wake |
| 6 | `FPGA_RECONFIG_N` | switched | open-drain |
| 7 | `FPGA_DONE` | switched | |
| 8 / 9 | `LINK_TX` / `LINK_RX` | switched | UART1 |
| 10 | `NAND_CS_N` | switched | FSPICS0 |
| 11 | `SPI2_MOSI` | switched | FSPID (IO_MUX) |
| 12 | `SPI2_SCLK` | switched | FSPICLK (IO_MUX) |
| 13 | `SPI2_MISO` | switched | FSPIQ (IO_MUX) |
| 14 | `FPGA_SSPI_CS_N` | switched | |
| 15 / 16 | 32.768 kHz crystal | always-on | XTAL_32K_P / N |
| 17 / 18 | `I2S_BCLK` / `I2S_WS` | always-on | |
| 19 / 20 | USB D− / D+ | always-on | test pads (USB serial / JTAG) |
| 21 | `I2S_DIN` | always-on | both microphones (L/R pin low / high) |
| 38 | `LCD_CLK` | always-on | SPI3 through the GPIO matrix |
| 39–42 | `LCD_D0`–`LCD_D3` | always-on | (MTCK / MTDO / MTDI / MTMS: free, debugging is over USB) |
| 43 / 44 | `UART0_TX` / `UART0_RX` | always-on | test pads |
| 45 | `FPGA_PWR_EN` | always-on | strap: must be low at reset (3.3 V VDD_SPI); the pull-down that keeps the FPGA off does that |
| 46 | `I2S_DOUT` | always-on | strap: low at reset; the amplifier input idles low |
| 47 | `LCD_TE` | always-on | |
| 48 | spare | | |

`esp32/boards/esp32s3_devkitc_esp32s3_procpu.overlay` (the watch build)
uses this map; the Waveshare board keeps its own (`waveshare_amoled143.overlay`).

## What the PCB needs

- **BGA escape** (superseded 2026-12-06: the board is a standard 6-layer
  one with 0.15 / 0.25 mm through vias filled in the pads, no HDI;
  `hw/watch1/README.md`, "The PCB file"). The first plan: an 11 × 11 full array at 0.5 mm. The two outer rings
  escape on the top layer with 75 µm traces between balls; the inner balls
  need via-in-pad laser microvias. That means an HDI board (1+4+1 or
  similar), not a standard 6-layer one: ask PCBWay for an HDI quote with
  the board outline. The PSRAM (BGA-24) and the ESP32-S3-PICO-1 (LGA) are
  easier.
- **FPGA power** (UG985 "Power" sheet, ranges in volts; balls from the
  MG121 pin list):

| Rail | Balls | Range | Supply |
|---|---|---|---|
| VCC (core, LV) | F4, F8, E9 | 0.87–1.03 | **0.95 V** buck |
| VDDAM, VDDDM (MIPI analog / digital core) | C8, D9 | 0.87–1.0 | from VCC (0.95 V ±2 % is inside both ranges; 1.0 V ±2 % was not) |
| VCCX_VDDXM (auxiliary, shared with MIPI's) | G3, H3, G6, G9 | 2.375–3.465 | 3.3 V |
| VCCLDO (the LDO for the PLLs and SRAM) | J6 | 1.14–3.3 | **1.8 V** (lower is less power, UG985) |
| VDD12M (MIPI low-power) | K3 | 1.14–1.32 | MIPI is unused: **check in UG704** or Gowin's hardware design guide whether it may be left off; else a 1.2 V LDO |
| VEFUSE | D3 | (1.62–1.98) | **GND**: no eFuse programming (UG985 allows GND or open) |
| VCCIO, five balls | above | 1.8 / 3.3 | |
| VSS | B4, C5, C7, C9, F3, F9, F11, H6, H9, J3 | | ground |
| NC | C4, C6 | | |

  The switched rail therefore needs 1.0 V, 1.8 V and 3.3 V (and maybe
  1.2 V). The MIPI pins (A5–A9, B5–B9) are unused. One source gives the
  power-up order as VCC first, then VCC_REG, VCCX and VCCIO: **check in
  UG704**.
- **The switched rail:** the whole FPGA, the PSRAM and the NAND sit behind
  `FPGA_PWR_EN` (contract §7.3). The 1.0 V core needs its own buck: the
  BQ25120A's built-in rail is too small. Size it after measuring the
  FPGA's draw on the devkit (`BATTERY.md`, measurement 1).
- **Clock:** a 25 MHz, 1.8 V oscillator on F7, also on the switched rail.
- **Configuration** (UG704 sections 3.5, 4.1–4.2):
  - **SSPI / JTAG balls:** the four shared balls (A2 SO/TDO, A3 SI/TDI,
    B1 SSPI_CS_N/TMS, C1 SSPI_CLK/TCK) go to the ESP32 and to test pads,
    with 33 Ω series resistors. Put **4.7 kΩ pull-ups on SSPI_CLK and
    SSPI_CS_N** (UG704's advice) to the switched 3.3 V rail.
  - **CLKHOLD_N (D1) must be high**, or the fall from MSPI to SSPI does not
    happen: give it a 4.7 kΩ pull-up too.
  - **SSPI_WPN (E2) must be high** (UG704: "SSPI is valid when the input is
    high, SSPI is invalid when the input is low"): a 4.7 kΩ pull-up, and
    nothing else on E2. Found on the devkit (2026-12-04, `BRINGUP.md` step
    10): the Primer 25K module puts its 50 MHz oscillator on E2 through
    10 nF, and SSPI never answers there. The FPGA does fall from MSPI to SSPI
    (JTAG status `16020238`: bit 17, SSPI mode, set after the module's
    flash was erased), and JTAG reads the ID on the same four balls.
  - **RECONFIG_N (D8)** must stay high from power-up until loading ends;
    it is open-drain from the ESP32, with a pull-up. A pulse of 25 ns or
    more restarts configuration.
  - **DONE (D7)** goes to the ESP32. It is open-drain with a weak
    internal pull-up, so keep the contract's pull-down weak enough not to
    hold it low, or drop it.
  - **READY (E8):** leave it unloaded. It rises 10–23 ms after the rails
    (UG704 Table 4-1); pulling it low delays configuration.
  - **The MSPI pins** (MCS_N E6, CCLK E7, MOSI D6, MISO E5, D01 / D02
    D5 / E4) toggle during the 32 ms MSPI attempt at power-up: leave them
    unconnected.
  - **The MODE pins need nothing:** the package sets them.
  - **The ESP32 waits 60 ms** after RECONFIG_N (`w1_esp.c`: READY plus
    the MSPI attempt) before its first SSPI instruction.
- **Display:** bank 1's seven signals pass through the octal bus switch to
  the panel (D-10). The panel's IOVCC is 3.3 V, the ESP32's level.
- **Test pads:** UART0 (J1 / J2), the four JTAG / SSPI balls, DONE and
  RECONFIG_N, plus the ESP32's USB and UART0 (contract §7.1).

## Since this plan (2026-12-09)

What is still open is only in `STATUS.md` ("Open items"): the MG121's MODE
meaning, the power-up order and VDD12M are B9 there. Settled since:
- SSPI loading from the ESP32: the devkit module ties SSPI_WPN to its
  oscillator, so the ESP32 loaded the FPGA over JTAG on the same four balls
  (`BRINGUP.md`, step 10); the watch board pulls E2 high;
- the FPGA's draw, measured on the devkit (`BATTERY.md`): the TPS62841
  holds;
- the case's inside (D-16), measured by hand (`hw/watch1/fit/`);
- the antenna (D-18): the donor's own FPC antenna on a spring contact;
- the board is standard 6-layer, not HDI (above, "BGA escape").

Settled from UG985 and UG704 (2026-11-14):
- **Supplies:** the VCCIO pairs fit the plan; every power and ground ball
  is known; VEFUSE can be grounded and VCCLDO can be 1.8 V.
- **Configuration pins:** MODE and PUDC_B are fixed by the package; JTAG
  and SSPI share their four balls; the pull-ups, CLKHOLD_N, RECONFIG_N,
  DONE and READY are as listed above.
- **Loading:** the SSPI instructions and their order, and the timing
  after power-up.
