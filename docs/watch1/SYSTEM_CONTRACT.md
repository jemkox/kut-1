# Watch 1 — System Contract

> **2026-12-26:** the board is **P131** (same circuit as the P129 named below; J501 turned, rerouted) and the case is 14.74 mm thick (mid-case 10.82). Current facts: `STATUS.md`.

> **Rev 1.34 (2026-12-21):** full technical audit remediated — board **P129** (8 layers, via-hole clearance ≥ 0.125 mm, `U105` Pin-1/3 fixed, `U607` on `BQ_SYS`, `R611` DNP + `R615 = 36.5k` Left Mono, `R801 = 390 Ω` `I_MAX = 447 mA`, `BQ_SYS` ≤ 85 µF + 2×47 µF `VBAT`, `ESP_ANT` on `B.Cu` over `In6` GND) in CNC case **A10-R2** (`14.74 mm` total since 2026-12-26, `3.92 mm` PEEK back, `0.70 mm` min floor, `M1.6 × 0.35` blind crown thread + titanium axle + bronze bushing, `4 × M1.6 × 4 mm` screws, extended lugs `y = ±25.10 mm`, `0.95 mm` bezel lip, `1.65 mm` PCB clamp shelf, `sound_cover.step` + ported C-gasket). Open hardware items: `docs/watch1/STATUS.md`.

| | |
|---|---|
| Document | `docs/SYSTEM_CONTRACT.md` |
| Revision | **1.36 (2026-12-30)**: the rev 1.0 interface freeze, plus additions the freeze rules allow (§16). |
| Scope | FPGA SoC memory map, Wishbone bus rules, interrupt map, ESP32-S3 ↔ FPGA configuration, link and power protocols, NAND layout, case |
| Consumers | CPU/SoC RTL and peripheral RTL (Claude; Qwen retired 2026-11-11), ESP32-S3 Zephyr firmware, FPGA Zephyr SoC/board port, FPGA boot ROM, PCB schematic |
| OS | **Zephyr on both processors.** The FPGA CPU runs Zephyr in M-mode; there is no Linux. |

The words **SHALL**, **SHOULD** and **MAY** are normative. Anything marked **TBC** must be confirmed before it is relied on, and every TBC is listed in §14. Changing anything marked SHALL means bumping the revision and noting it in §16.

**Freeze rules (rev 1.0).** §4 (memory map), §6 (interrupt map), §8 (configuration sequence; its timing values follow D-5) and §10 (link protocol v1) are frozen. These are allowed without a major revision: new regions in reserved gaps, new PLIC sources in reserved IDs, new link message types (older receivers ACK them with `status = 1`), and filling in TBC values. Anything else, such as moving a region, changing a register or changing an existing message payload, needs revision 2.0 and, for the link, `proto_version = 2`.

---

## 1. System topology

```
 always-on domain                                        │  switched domain (FPGA_PWR_EN)
                                                         │
 I2C: LSM6DSO · CST820 · DRV2605L · MAX17048 · TCA6416A  │  Gowin FPGA  GW5A-25 (Primer 25K sandbox and watch)
      TMAG5273 · MAXM86161 · MAX30208 · (BMM150, opt.)   │   w1_cpu · I$/D$ · ITCM/DTCM · CLINT · PLIC
      BQ25120A                                           │   UART0 (console) · UART1 (link)
        │                                                │   NAND_CTRL · DISP_DMA · DISP_QSPI · 2D engine
        ▼                                                │
 ┌──────────────────────────┐                            │
 │ ESP32-S3 (Zephyr)        │── SPI2 (boot) ─────────────┼──► SSPI config port
 │  power manager, BLE /    │── SPI2 (boot) ─────────────┼──► QSPI NAND ◄── NAND_CTRL
 │  Gadgetbridge, Wi-Fi     │◄─ UART1 link ──────────────┼──► UART1
 │  sync, FPGA loader,      │                            │
 │  Lite UI, sensors        │── SPI3 QSPI (Lite) ──┐     │
 └──────────────────────────┘                      ▼     │
                                   1.43″ AMOLED + touch ◄── bus switch ◄── DISP_QSPI
                                   (always-on rail)        (closed only while the FPGA is powered)
```

The whole stack sits in our own CNC case, A10: titanium Gr5 mid-case and crown anodised bronze-gold, tan PEEK back (§17, rev 1.32; it was the Zeblaze GTR 3 Pro donor case in rev 1.31).

```

**Lite mode:** FPGA off, ESP32 drives the display. **Full mode:** FPGA on, FPGA drives the display. Full mode runs one of two kinds of bitstream:

- **Mode 1, home bitstream:** `w1_cpu` + Zephyr. Apps, native games, Game Boy Color in software.
- **Mode 2, console bitstream:** no CPU. A hardware console core wrapped in the W1 shell, chosen with `BOOT_SELECT` (§13). The first and only planned console is **Game Boy Color** (`GBC1`, §13.5). GBA is out of scope for Watch 1.

**HOME is the ESP32's (rev 1.25).** Lite mode is the home screen: the watch face, notifications and the game list are drawn by the ESP32, and the FPGA is powered only while a game runs. A tap in the game list starts the game's console image directly (§13.2), and when the game ends the FPGA goes off again. Mode 1 stays in the contract and in the firmware behind `CONFIG_W1_HOME_FPGA` (default off) for apps that need the FPGA's CPU, such as the voice and AI work; nothing boots it by default.

### 1.1 Ownership rules

| Resource | Owner | Rule |
|---|---|---|
| FPGA power, configuration, reset | ESP32 | The FPGA never controls its own power. It *asks* through the link (§10). |
| I2C devices: LSM6DSO IMU (rev 1.9, was BMI270), CST820 touch (rev 1.10, was FT3168), DRV2605L haptic, MAX17048 fuel gauge, TCA6416A expander, TMAG5273 crown sensor, BQ25120A charger, MAXM86161 PPG and MAX30208 skin temperature (back in, rev 1.9), and optionally a BMM150 compass | ESP32 | They have to work while the FPGA is off. The FPGA receives sensor data, touch and crown input, and requests haptic effects, through link messages (§10.4). |
| Charger, battery, Qi status | ESP32 | |
| Display brightness | ESP32 | The AMOLED has no backlight; brightness is a panel register. The FPGA asks for a level with `BACKLIGHT` (§10.4). |
| Phone (BLE, Gadgetbridge) | ESP32 | Notifications, calls and weather are forwarded to the FPGA in Full mode (§10.4). |
| Wall-clock time | ESP32 | The ESP32 keeps the RTC. The FPGA is synchronised with `TIME_SYNC`. |
| QSPI NAND | **Exclusive, handed over** | The ESP32 owns it while the FPGA is off or configuring. The FPGA owns it from `HELLO_RSP` (§8, step 6) until power-off. **The two SHALL never drive the bus at the same time.** |
| Display (1.43″ AMOLED; GC9A01 on the sandbox) | **Exclusive, handed over** | ESP32 in Lite mode. FPGA in Full mode, from power-on until `PWR_DOWN_ACK`. The FPGA's display pins pass through a bus switch that is closed only while the FPGA is powered (§7.3). |

---

## 2. Clocks and resets

| Item | Sandbox (Tang Primer 25K) | Final (GW5A) |
|---|---|---|
| Reference | 50 MHz oscillator (TBC from the board schematic) | TBC |
| `sys_clk` | **75 MHz** (PLL, 50 × 3 / 2) | **130 MHz target**, 100 MHz fallback (D-7) |
| `mtime` tick | 1 MHz (÷75) | 1 MHz (÷130) |

- The CPU, the Wishbone interconnect and every peripheral SHALL run in the single `sys_clk` domain. Only the RAM controller MAY have its own PHY clock, and it SHALL do its own clock-domain crossing internally, with its Wishbone port on `sys_clk`.
- `SYSCTL.SYS_CLK_HZ` (§5.1) SHALL report the real `sys_clk` value, so firmware never hard-codes it.
- Reset: `rst` is synchronous and active-high. It is asserted from configuration-done until the PLL locks, then for at least 16 more cycles, and it is released synchronously. `SYSCTL.SOFT_RESET` resets the CPU and all peripherals without reconfiguring the FPGA.
- The reset vector SHALL be `0x0001_0000` (boot ROM).
- **WFI (rev 1.7).** The CPU MAY wait in WFI: it stops until an interrupt enabled in `mie` is pending, whatever `mstatus.MIE` says, then continues with the next instruction. An interrupt that is pending and enabled when WFI is reached is taken on the WFI (`mepc` = the WFI). One that becomes pending while it waits wakes it; if `mstatus.MIE` is set the trap is taken on the next instruction (`mepc` = WFI + 4). Software SHALL NOT rely on WFI returning without an enabled interrupt. Zephyr's idle loop meets this (its timer is always enabled).

---

## 3. Wishbone bus contract

### 3.1 Signals

Wishbone B4, **classic cycles** (not pipelined), using registered-feedback tags for bursts.

| Signal | Width | Notes |
|---|---|---|
| `ADR` | 32 | **Byte address.** Slaves ignore `ADR[1:0]`. |
| `DAT_MOSI` / `DAT_MISO` | 32 | Little-endian. |
| `SEL` | 4 | `SEL[0]` = byte at address `+0`. |
| `WE`, `CYC`, `STB`, `ACK` | 1 | |
| `ERR` | 1 | Required on every slave and on the interconnect. |
| `CTI` | 3 | `000` classic, `010` incrementing burst, `111` end of burst. |
| `BTE` | 2 | Only `00` (linear) is used. |
| `RTY` | — | Not used. |

### 3.2 Rules

1. **Masters:** M0 = CPU (instruction and data, arbitrated inside the CPU or by the interconnect); M1 = display DMA (read-only).
2. **Arbitration:** fixed priority, M1 above M0, re-arbitrated **after every burst**. Bursts SHALL be at most 8 beats. This bounds how long the CPU can be stalled by the DMA. The grant is registered (rev 1.16): it changes only on a cycle where the owner's `CYC` is low, so a master that does not hold the grant waits one cycle; no master's `CYC` reaches the other master's signals combinationally.
3. **Decoding:** an address outside every region in §4 SHALL return `ERR` in one cycle. RAM beyond the populated size SHALL also return `ERR` and SHALL NOT alias. The CPU SHALL turn `ERR` into an access-fault exception (instruction, load or store), with the faulting address in `mtval`, so Zephyr's fatal-error handler can report it.
4. **Watchdog:** if a slave gives no `ACK`/`ERR` within 1024 cycles of `STB`, the interconnect SHALL return `ERR` and set `SYSCTL.BUS_TIMEOUT`.
5. **Peripheral registers** SHALL be accessed as 32-bit words (`SEL = 4'b1111`). Sub-word accesses to registers are undefined, except for the UARTs (§5.2).
6. **Unused offsets** inside a peripheral's 4 KB window SHALL read as 0 and ignore writes (with `ACK`, not `ERR`).
7. **Atomics:** the CPU does not implement the A extension (D-2), and the bus has no locked cycles.

---

## 4. FPGA memory map (frozen, rev 0.4)

This map applies to the home bitstream. Console bitstreams have no CPU and no memory map (§13). **Freeze rule:** adding a region inside a reserved gap is a minor revision; moving or resizing an existing region needs a major revision.

| Base | End | Size | Region | Notes |
|---|---|---|---|---|
| `0x0000_0000` | `0x0000_FFFF` | 64 KB | — | Unmapped, so null dereferences fault. |
| `0x0001_0000` | `0x0001_3FFF` | 16 KB | **BOOT_ROM** | BRAM, initialised from the bitstream, read-only (writes return `ERR`). Reset vector. **12 KB populated** (`0x0001_0000`–`0x0001_2FFF`, rev 1.5); the rest of the window returns `ERR`. |
| `0x0002_0000` | `0x0002_3FFF` | 16 KB | **ITCM** | Instruction TCM (BRAM): single-cycle fetch, also readable and writable from the data side so code can be loaded into it. Size is an RTL parameter: **8 KB** (rev 1.5); the rest of the window returns `ERR`. Data-side access is uncached and slow (for loading code); software SHALL execute `FENCE.I` after writing it. Not visible to bus masters other than the CPU. |
| `0x0003_0000` | `0x0003_3FFF` | 16 KB | **DTCM** | Data TCM (BRAM): single-cycle, never misses. Boot ROM stack, emulator hot data. Size is an RTL parameter: **8 KB** (rev 1.5); the rest of the window returns `ERR`. Aligned accesses take one cycle; a word-crossing access is slower. Not visible to bus masters other than the CPU (no DMA from DTCM). |
| `0x0200_0000` | `0x0200_FFFF` | 64 KB | **CLINT** | SiFive layout: `msip` +0x0000, `mtimecmp` +0x4000, `mtime` +0xBFF8. |
| `0x0C00_0000` | `0x0FFF_FFFF` | 64 MB | **PLIC** | `riscv,plic0` layout, 7 sources, 1 context (§6). |
| `0x1000_0000` | `0x1000_0FFF` | 4 KB | **UART0** | Debug console, ns16550a. |
| `0x1000_1000` | `0x1000_1FFF` | 4 KB | **UART1** | ESP32 link, ns16550a (§10). |
| `0x1000_2000` | `0x1000_2FFF` | 4 KB | **DISP_DMA** | Display SPI DMA (§5.3). |
| `0x1000_3000` | `0x1000_3FFF` | 4 KB | **NAND_CTRL** | QSPI NAND controller registers (§5.4). |
| `0x1000_4000` | `0x1000_4FFF` | 4 KB | reserved | Was PWM; removed in rev 0.3 (§5.5). |
| `0x1000_5000` | `0x1000_5FFF` | 4 KB | **SYSCTL** | ID, clock, soft reset, debug (§5.1). |
| `0x1000_6000` | `0x1000_6FFF` | 4 KB | **GFX** | Line-compositing tile and sprite engine with the AMOLED QSPI output (§5.7, rev 1.6). |
| `0x1000_7000` | `0x1000_7FFF` | 4 KB | **DISP_QSPI** | AMOLED QSPI display engine (§5.6, added rev 1.1). |
| `0x1000_8000` | `0x1000_8FFF` | 4 KB | **NAND_BUF** | NAND page buffer window (§5.4). |
| `0x1100_0000` | `0x1103_FFFF` | 256 KB | **GFX_VRAM** | 2D engine tile maps, sprite table and tile / sprite pixels (BRAM). **8 KB populated** (rev 1.6); the rest of the window returns `ERR`. |
| `0x8000_0000` | `0x87FF_FFFF` | 128 MB | **RAM** | Final: **64 MB populated**, one 512 Mbit OPI PSRAM (D-22, rev 1.8); the window stays 128 MB. Sandbox: 32 MB SDRAM module (ends `0x81FF_FFFF`). Addresses beyond the populated RAM return `ERR`. |

New peripherals SHALL take the next free 4 KB slot from `0x1000_9000` upwards (`0x1000_8000` is NAND_BUF).

**Cacheability:** RAM and BOOT_ROM are cacheable. Everything else is uncached and strongly ordered. The TCMs are not cached (they are already single-cycle).

---

## 5. Peripheral register summaries

All registers are 32-bit, reset to 0 unless stated otherwise. RO = read-only, W1C = write 1 to clear, WO = write-only.

### 5.1 SYSCTL — `0x1000_5000`

| Offset | Name | Access | Description |
|---|---|---|---|
| 0x00 | `ID` | RO | `0x5731_0001` ("W1", platform rev 1). |
| 0x04 | `VERSION` | RO | Bitstream build: `[31:24]` major, `[23:16]` minor, `[15:0]` build. |
| 0x08 | `SYS_CLK_HZ` | RO | Frequency of `sys_clk` in Hz. |
| 0x0C | `STATUS` | RO/W1C | `[0]` `BUS_TIMEOUT` (W1C), `[1]` `RAM_READY` (RO). |
| 0x10 | `SOFT_RESET` | WO | Writing `0xDEAD_0001` resets the CPU and peripherals. |
| 0x14 | `SCRATCH` | RW | Survives soft reset. |
| 0x18 | `LEDS` | RW | `[5:0]` drives the sandbox LEDs (active-high in software). No-op on final hardware. |

### 5.2 UART0 / UART1 — `0x1000_0000` / `0x1000_1000`

- They SHALL be **ns16550a-compatible**: 16-byte TX and RX FIFOs, the standard register set (`RBR/THR/IER/IIR/FCR/LCR/MCR/LSR/MSR/SCR`, DLL/DLM through `LCR.DLAB`). This lets Zephyr's upstream `ns16550` driver use them with **no custom driver**.
- Register stride is 4 bytes (`reg-shift = 2`, `reg-io-width = 4`). Only byte lane 0 carries data.
- UART clock = `sys_clk`. Baud = `sys_clk / (16 × divisor)`.

| UART | Use | Sandbox (75 MHz) | Final (130 MHz) |
|---|---|---|---|
| UART0 | Console | 115 200 (div 41, −0.8 %) | 115 200 (div 71, −0.7 %) |
| UART1 | ESP32 link | **937 500** (div 5, exact) | **1 015 625** (div 8, exact) |

The link rate only has to match at both ends. The ESP32 UART uses its fractional divider to reach the same value; it is not a standard baud rate.

### 5.3 DISP_DMA — `0x1000_2000`

Drives the **sandbox GC9A01** (1-bit SPI with a D/C pin). The final AMOLED uses DISP_QSPI (§5.6). The register map is defined in the Qwen DMA prompt (rev 1) and is **frozen**:
`CTRL 0x00`, `STATUS 0x04`, `SRC 0x08`, `LEN 0x0C`, `CLKDIV 0x10`, `PIO 0x14`, `GPIO 0x18`.

Additions at system level:

- `irq` → PLIC source 3.
- `GPIO[0]` (`lcd_rst_n`) and `GPIO[1]` (`lcd_bl_en`) stay in the register map, but their pins are not connected. The panel reset is on the GPIO expander and the backlight belongs to the ESP32 (rev 0.3).
- `lcd_sclk`, `lcd_mosi`, `lcd_cs_n` and `lcd_dc` reach the panel through the isolation bus switch (§7.3).
- The panel's tearing-effect output `LCD_TE` goes to an FPGA input through the same switch. The 2D engine and the W1 shell use it to time frames; DISP_DMA rev 1 ignores it.
- Before starting a DMA from a framebuffer, software SHALL clean the D-cache over it (`cbo.clean`).
- Framebuffers SHALL be in RAM and 4-byte aligned. The recommended layout is two 115 200-byte buffers at the top of RAM (double-buffering), reserved in the device tree.

### 5.4 NAND_CTRL — `0x1000_3000` (register map rev 1.11)

The watch's SPI NAND, Winbond **W25N04KV** (D-3, rev 1.29): 2048 + 128-byte
pages, 64 pages a block, 4096 blocks, on-die ECC (8 bits per 512 bytes, on
from power-up). The controller pairs the chip's blocks, so software sees
the geometry of §9.1: **4096 + 256-byte pages, 64 pages a block, 2048
blocks**. Logical block L is chip blocks 2L and 2L + 1, and every command
runs on both. Logical page p is page p of each: bytes 0–2047 and spare 0–127
from block 2L, bytes 2048–4095 and spare 128–255 from block 2L + 1.
Requirements, unchanged since rev 0.4:

- It SHALL keep **all NAND pins high-Z after configuration** until software sets `CTRL.BUS_EN`. The boot ROM sets that bit **only after** it receives `HELLO_RSP` (§8). This is the hardware half of the NAND handover.
- `irq` → PLIC source 4 when an operation completes.
- No hardware ECC: the controller reports the NAND's ECC status bits.

It is command based: software writes `ROW` (and `FEAT`), then `CMD`. The controller runs the whole SPI sequence, polls the NAND's status until it is ready (20 ms timeout) and sets `STATUS.DONE`. A page moves between the NAND and an on-chip page buffer. **Bytes 0–4095 are at `NAND_BUF` (`0x1000_8000`); the 256 spare bytes 4096–4351 are at NAND_CTRL + `0x100`** (rev 1.11: a 4 KB page does not leave room for its spare area in the 4 KB NAND_BUF window). The buffer belongs to the controller while `BUSY`.

| Offset | Name | Bits |
|---|---|---|
| `0x000` | CTRL | `[0]` BUS_EN (drive the pins), `[1]` QUAD (page data on four lines: `6Bh` reads, `32h` loads; always available on the W25N04KV while its WP-E bit is 0, the default), `[2]` IRQ_EN, `[3]` LATE (sample read data at the end of SCK high instead of its rising edge), `[15:8]` DIV: SCK = sys_clk / (2 (DIV + 1)) |
| `0x004` | STATUS | `[0]` BUSY (RO), `[1]` DONE (W1C), `[2]` FAIL (W1C: program or erase failed, timeout, or a command with BUS_EN clear), `[3]` TIMEOUT (W1C), `[7:4]` ECCS of the last page read, the worse of its two halves (RO: `0000` clean, `xx01` corrected, `xx10` uncorrectable, `xx11` corrected above the chip's bit-flip threshold: refresh the block), `[15:8]` last NAND status byte (`C0h`) |
| `0x008` | CMD | write starts: 1 PAGE_READ, 2 PAGE_PROGRAM (the whole page buffer), 3 BLOCK_ERASE, 4 READ_ID, 5 GET_FEATURE, 6 SET_FEATURE, 7 RESET |
| `0x00C` | ROW | `[17:0]` logical page address: block × 64 + page (block < 2048) |
| `0x010` | FEAT | `[7:0]` feature address, `[15:8]` value to set, `[23:16]` value read (RO) |
| `0x014` | ID | `[7:0]` manufacturer (`EFh`), `[15:8]` device (`AAh`) |
| `0x100`–`0x1FC` | SPARE | page bytes 4096–4351 |

The NAND powers up with the whole array protected (status register `A0h` = `7Ch`): software writes `A0h` = `00h` before programming or erasing. `B0h` = `18h` (ECC on, buffer read mode) is its power-up value; software that writes `B0h` keeps BUF (bit 3) set, because the controller's reads need a column address. Rev 1.29: FEAT's "features" are the W25N04KV's status registers, at the same addresses.

### 5.5 PWM — removed

Removed in rev 0.3. In dual mode the backlight has to work while the FPGA is off, so it moved to the ESP32's LEDC PWM. In Full mode the FPGA asks for a level with `BACKLIGHT` (§10.4), and dimming on idle is decided in software. `0x1000_4000` stays reserved.

### 5.6 DISP_QSPI — `0x1000_7000` (added rev 1.1; framebuffer streamer rev 1.16)

Present in the `HOME` image (§13.1), which has no GFX engine; in `GAME` the
window returns `ERR` and GFX drives the panel. Streams a window of an RGB565
framebuffer in RAM to the CO5300-class panel over QSPI, with the panel frame
of §5.7 (CASET / RASET with PANEL_OFS, the pixel header, then the pixels on
four lines, high byte first) and the same registers where the meaning is the
same, so one driver serves both images.

**Framebuffer.** Two pixels a 32-bit word, the left one in `[15:0]`.
FB_ADDR is the byte address of pixel (x0, y0), word aligned; each line of
the window starts FB_STRIDE bytes after the previous one (for a full
466-pixel-wide buffer, 932). The window rules of §5.7 apply (even x0, y0,
width and height), which also makes every line a whole number of words.
The frame is read as bursts of up to 8 beats into a 16-word FIFO; if RAM
falls behind, SCLK pauses. Rate as §5.7: a full screen is about 43 fps at
SCLK 37.5 MHz, at a RAM read load of about 19 MB/s.

**Registers** (32-bit, word access only):

| Offset | Name | Bits |
|---|---|---|
| `0x000` | CTRL | `[0]` EN, `[1]` TE_SYNC (each frame starts on a TE rising edge), `[2]` CONT (start the next frame after each one), `[3]` IRQ_EN, `[4]` SCALE2 (rev 1.22: each framebuffer pixel twice across and each line twice down, for the GBC console; the framebuffer holds half the window's width and height) |
| `0x004` | START | write 1: send one frame (with EN set) |
| `0x008` | STATUS | `[0]` BUSY (frame or command in progress, RO), `[1]` DONE (frame finished, W1C), `[4]` BUS_ERR (a framebuffer read got `ERR`; the frame ended early, W1C) |
| `0x00C` | WIN_X | as §5.7 |
| `0x010` | WIN_Y | as §5.7 |
| `0x018` | FB_ADDR | byte address of pixel (x0, y0), in RAM: `[26:2]` are kept, the read address is `0x8000_0000` + that; write only |
| `0x01C` | FB_STRIDE | `[15:2]`: bytes from one line to the next, a multiple of 4 (reset 932); write only |
| `0x02C` | PANEL_OFS | as §5.7; write only |
| `0x034` | FRAME | `[15:0]` frames completed (RO) |
| `0x038` | DCLK | `[7:0]` DIV, as §5.7; write only |
| `0x050` | CMD | as §5.7 |
| `0x054` | CMD_P | as §5.7 |
| `0x058` | OPS | as §5.7 |

Write-only registers and other offsets read as 0. `irq` (PLIC source 6): DONE with IRQ_EN.
Pins pass through the isolation bus switch (§7.3).

---

### 5.7 GFX — `0x1000_6000` (added rev 1.6)

Composes the display one line at a time from on-chip memory and streams it
to the CO5300-class panel over QSPI. Two tile layers and up to 64 sprites,
all 16 × 16-pixel tiles with 4-bit colour indices, 16 palettes of 16 RGB565
colours. Nothing is read from RAM while it renders; a VRAM DMA copies tile
sheets from RAM into GFX_VRAM.

**Clock and rate.** One clock domain. SCLK = `sys_clk / (2 × (DCLK.DIV + 1))`
(§D-7). A pixel is 16 bits on four lines, 4 SCLK periods. At the sandbox's
75 MHz (SCLK 37.5 MHz) a 60 fps frame holds about 156 000 pixels (390 × 390,
466 × 335); the full 466 × 466 screen runs at about 43 fps. Windows (WIN_X,
WIN_Y) are what makes a locked 60 fps possible.

**Panel rules (rev 1.14, CO5300 datasheet).** SCLK at most 50 MHz (D-7).
A window's first column and row, and its width and height, must be even
(CASET / RASET restriction); the Zephyr driver widens a window to the even
pair around it. The panel refreshes from its own memory at a fixed 60 Hz
(no frame-rate register); power is saved by sending fewer frames (SKIP),
by brightness (`51h`) and by idle mode (`39h`: 8 colours, for the
always-on face).

**Unchanged frames (SKIP, rev 1.7).** The panel keeps the last frame in its
own memory and refreshes itself from it, so a frame that would draw the same
picture need not be sent. With CTRL.CONT and CTRL.SKIP set, GFX starts a
frame only when something it draws from was written since the last frame
started: GFX_VRAM (bus or VRAM DMA), the palette, or CTRL, WIN_X, WIN_Y,
BACKDROP, BGn_CFG, BGn_SCROLL, SPR_CFG or KEY. Writing the same value counts
as a change. The picture on the panel is the same as with SKIP clear; while
nothing changes, the compositor, the serializer and the QSPI pins stay idle.
A START write still sends one frame. Software MAY combine SKIP with a WIN_X /
WIN_Y window around the part that changed.

**Registers** (32-bit, word access only):

| Offset | Name | Bits |
|---|---|---|
| `0x000` | CTRL | `[0]` EN, `[1]` TE_SYNC (each frame starts on a TE rising edge), `[2]` CONT (start the next frame after each one), `[3]` IRQ_EN, `[4]` SPR_EN, `[5]` BG0_EN, `[6]` BG1_EN, `[7]` SKIP (with CONT: send a frame only when the picture changed, below; rev 1.7) |
| `0x004` | START | write 1: render one frame (with EN set) |
| `0x008` | STATUS | `[0]` BUSY (frame or command in progress, RO), `[1]` DONE (frame finished, W1C), `[2]` DMA_BUSY (RO), `[3]` DMA_DONE (W1C), `[4]` DMA_ERR (bus error, W1C) |
| `0x00C` | WIN_X | `[8:0]` x0, `[24:16]` x1 (inclusive, x1 ≥ x0, x1 ≤ 465) |
| `0x010` | WIN_Y | `[8:0]` y0, `[24:16]` y1 |
| `0x014` | BACKDROP | `[15:0]` RGB565 where BG0 is transparent or off; write only |
| `0x018` | BG0_CFG | `[10:9]` map base (VRAM word index, a multiple of 512); write only |
| `0x01C` | BG0_SCROLL | `[8:0]` sx, `[24:16]` sy (the 512 × 512 layer wraps); write only |
| `0x020` | BG1_CFG | as BG0_CFG |
| `0x024` | BG1_SCROLL | as BG0_SCROLL |
| `0x028` | SPR_CFG | `[10:7]` sprite table base (a multiple of 128 words), `[22:16]` count (0–64); write only |
| `0x02C` | PANEL_OFS | `[8:0]` column, `[24:16]` row of the panel's first pixel in the driver's memory, added to the window in CASET / RASET only (reset 0; rev 1.10: the TOH143XRT-01CG2 module starts at column 6) |
| `0x030` | KEY | `[3:0]` transparent colour index (reset 0) |
| `0x034` | FRAME | `[15:0]` frames completed (RO) |
| `0x038` | DCLK | `[7:0]` DIV |
| `0x040` | DMA_SRC | RAM byte address (word aligned); write only |
| `0x044` | DMA_DST | VRAM word index; write only |
| `0x048` | DMA_LEN | `[11:0]` words; writing starts the copy (bursts of up to 8 within aligned 32-byte blocks); write only |
| `0x050` | CMD | send panel command `[7:0]` with `[10:8]` parameter bytes (0–4) from CMD_P; write only |
| `0x054` | CMD_P | parameter bytes, `[7:0]` first; write only |
| `0x058` | OPS | `[7:0]` command opcode (reset `0x02`), `[15:8]` pixel opcode (reset `0x32`); write only |
| `0x400`–`0x7FC` | PAL[0..255] | `[15:0]` RGB565 (write only); colour = PAL[palette × 16 + index] |

**VRAM layout** (word indices). A tile number is a VRAM slot: tile *t* is
the 32 words at 32·*t* (64 slots in 8 KB; maps and the sprite table occupy
some of them). A map is 32 × 32 entries of 16 bits on a 512-word boundary,
two per word (even column in `[15:0]`): `[8:0]` tile, `[12:9]` palette,
`[13]` h-flip, `[14]` v-flip. A tile is 16 rows of two words, pixel *i* of
a word in bits `[4i+3:4i]`. The sprite table is on a 128-word boundary; a
sprite is two words: w0 `[9:0]` x, `[25:16]` y (signed, top-left; the
sprite may be partly off screen), w1 `[8:0]` tile, `[12:9]` palette, `[13]`
h-flip, `[14]` v-flip, `[15]` enable.

**Composition**, per pixel: BG0 (its KEY index shows BACKDROP), then BG1,
then sprites 0, 1, … (a later sprite covers an earlier one); KEY is
transparent for BG1 and sprites.

**Panel frame.** CASET (`0x2A`) x0, x1 and RASET (`0x2B`) y0, y1 as
commands (1 line: opcode, `0x00`, command, `0x00`, parameters), then the
pixel opcode on 1 line with `0x00 0x2C 0x00`, then the window's pixels on 4
lines, RGB565 high byte first, CS low throughout. SCLK idles low, data
changes on its falling edge. If composition falls behind, SCLK pauses.
`irq` (PLIC source 5): DONE or DMA_DONE, with IRQ_EN.

## 6. Interrupt map (frozen, rev 0.4)

### 6.1 PLIC sources

| ID | Source | Notes |
|---|---|---|
| 0 | — | Reserved by the PLIC spec. |
| 1 | UART0 | Console |
| 2 | UART1 | ESP32 link |
| 3 | DISP_DMA | DONE / BUS_ERR |
| 4 | NAND_CTRL | Operation complete / error |
| 5 | GFX | Frame done / VRAM DMA done (§5.7, rev 1.6) |
| 6 | DISP_QSPI | Frame done / error (added rev 1.1) |
| 7 | reserved | Tie to 0. `riscv,ndev = 7`. |

All sources are level-triggered and active-high. Priorities are 1–7 and thresholds are per context.

### 6.2 PLIC contexts (hart 0)

| Context | Target | CPU interrupt |
|---|---|---|
| 0 | M-mode | MEIP (11) |

Zephyr runs entirely in M-mode, so only context 0 is implemented.

### 6.3 CLINT

`msip[0]` → MSIP (3), `mtimecmp[0]` → MTIP (7). `mtime` is 64-bit, ticks at 1 MHz, and SHALL be read safely on RV32 with the hi–lo–hi sequence. Zephyr's `riscv,machine-timer` driver uses `mtime` / `mtimecmp` directly.

---

## 7. ESP32-S3 ↔ FPGA hardware interface

### 7.1 Signal list

The ESP32-S3-PICO-1-N8R8 keeps its flash and octal PSRAM inside the package, which uses GPIO26–37. That leaves **about 30 usable GPIOs** (exact list per the PICO-1 datasheet). The S3 has two general-purpose SPI controllers, so the boot bus (SPI2) and the Lite-mode display (SPI3) no longer share one controller. The FPGA control lines move back to direct GPIOs; the TCA6416A keeps resets and slow interrupts.

| # | Signal | Dir (ESP) | Domain | Notes |
|---|---|---|---|---|
| 1 | `SPI2_SCLK` | out | switched | Boot bus: NAND + FPGA SSPI (§7.2) |
| 2 | `SPI2_MOSI` | out | switched | → NAND IO0, FPGA SSPI SI |
| 3 | `SPI2_MISO` | in | switched | ← NAND IO1 |
| 4 | `NAND_CS_N` | out | switched | Driven by both sides, pull-up to the switched rail |
| 5 | `FPGA_SSPI_CS_N` | out | switched | Pull-up to the switched rail |
| 6 | `LINK_TX` | out | switched | → FPGA UART1 RX |
| 7 | `LINK_RX` | in | switched | ← FPGA UART1 TX |
| 8 | `FPGA_PWR_EN` | out | always-on | External pull-down, so the FPGA is off at reset |
| 9 | `FPGA_RECONFIG_N` | out, open-drain | switched | Pull-up to the switched rail |
| 10 | `FPGA_DONE` | in | switched | Pull-down |
| 11 | `LCD_CLK` | out | always-on | SPI3, Lite-mode display |
| 12 | `LCD_CS_N` | out | always-on | Pull-up |
| 13–16 | `LCD_D0`–`LCD_D3` | io | always-on | QSPI data |
| 17 | `LCD_TE` | in | always-on | Tear-free Lite redraws |
| 18 | `I2C_SDA` | io | always-on | §7.4 |
| 19 | `I2C_SCL` | out | always-on | §7.4 |
| 20 | `IMU_INT1` | in | always-on | Wrist tilt; deep-sleep wake pin |
| 21 | `TOUCH_INT` | in | always-on | Direct for lowest touch latency |
| 22 | `EXP_INT_N` | in | always-on | All other sensor interrupts via the expander; wake pin |
| 23–24 | `USB_D-`, `USB_D+` | io | always-on | Test pads: flashing and console before BLE works |
| 25–26 | `UART0_TX`, `UART0_RX` | io | always-on | Test pads: boot log |
| 27 | `I2S_BCLK` | out | always-on | Audio bit clock, shared by the amplifier and both microphones (rev 1.12, 1.20) |
| 28 | `I2S_WS` | out | always-on | Audio word select, shared |
| 29 | `I2S_DOUT` | out | always-on | → speaker amplifier |
| 30 | `I2S_DIN` | in | always-on | ← both microphones: left and right slots of one stereo frame (rev 1.20) |

That is 30 of the PICO-1-N8R8's 31 free GPIOs (rev 1.12: the four spare pins became the audio bus). **Rev 1.19: GPIO numbers assigned** from the PICO-1 datasheet (GPIO 26 and 33–37 are its PSRAM's; 15 / 16 take a 32 kHz crystal); the table is in `docs/watch1/PCB_PLAN.md`. The strapping pins carry signals at the level the strap needs: GPIO0 `LCD_CS_N` (high), GPIO45 `FPGA_PWR_EN` (low), GPIO46 `I2S_DOUT` (low), GPIO3 `IMU_INT1`.

### 7.2 Shared NAND / SSPI bus

The NAND's `SCK`, `IO0`, `IO1` and `CS#` nets connect to three parties: the ESP32 SPI2 pins, the FPGA's NAND controller pins (user I/O), and the FPGA's SSPI pins (dedicated). `IO2` and `IO3` connect to the FPGA only, with pull-ups so `WP#` and `HOLD#` are inactive in 1-bit mode.

| Phase | ESP32 pins | FPGA NAND pins | FPGA SSPI pins |
|---|---|---|---|
| OFF | **Driven low or high-Z** (§7.3) | unpowered | unpowered |
| CONFIG | ESP is master (NAND reads, SSPI writes) | high-Z (not yet configured) | config input |
| HANDOFF → RUN | **high-Z** | high-Z until `CTRL.BUS_EN`, then master | regular I/O, inputs only in the RTL |

- The bitstream SHALL enable the "SSPI as regular I/O" dual-purpose pin option, and the RTL SHALL leave those pins as inputs (TBC per Gowin docs).
- Put a 33 Ω series resistor on every shared, actively driven net, close to each driver. That limits the current if a contention bug ever happens.

### 7.3 Back-powering rule (hardware and firmware)

While `FPGA_PWR_EN = 0`, the ESP32 **SHALL NOT drive high** any net in the switched domain. Doing so would power the FPGA and NAND through their ESD diodes. Firmware SHALL set those pins to input or low *before* clearing `FPGA_PWR_EN`. Every pull-up on a switched-domain net SHALL go to the switched rail. **The NAND SHALL be on the switched rail.**

**Display isolation.** The AMOLED and its touch controller are on the always-on rail, because the ESP32 drives them in Lite mode. The FPGA's seven display pins (QSPI `CLK`, `CS_N`, `D0`–`D3` and the panel's `TE` output) SHALL connect to the display nets through an octal bus switch that is closed only while `FPGA_PWR_EN = 1` (part TBC, D-10). Without it, Lite-mode drawing would back-power the unpowered FPGA through those pins.

### 7.4 I2C bus (always-on, 400 kHz)

| Device | 7-bit address | Function | Where |
|---|---|---|---|
| LSM6DSV16X | 0x6B (SA0 high; 0x6A is the charger) | IMU with a hardware step counter: wrist tilt, tap, steps, motion, gesture samples (rev 1.9 LSM6DSO, replacing the BMI270; LSM6DSV16X since the 2026-12-05 parts pass, same package and pins) | Main board |
| CST820 | 0x15 (confirmed by the module maker, rev 1.14) | Touch, on the display FPC (rev 1.10, was FT3168 at 0x38). Read 15 bytes from register `00h`: byte 2 is the number of fingers, then 6 bytes each with 12-bit x and y (Hynitron driver `hyn_cst8xxT.c`); register `A7h` is chip and firmware info, command `E503h` deep sleep. Over 100 Hz reports; 1.9 mA active, 10 µA standby (it enters standby after 2 s without touch), 2 µA asleep | Display |
| DRV2605L | 0x5A | Haptic driver for the LRA | Main board |
| MAX17048 | 0x36 | Fuel gauge | Main board |
| TCA6416A | 0x20 | 16-bit GPIO expander | Main board |
| BQ25180 | 0x6A | Charger (rev 1.29, was BQ25120A) | Main board |
| BMM150 | **0x12** on P131 (CSB high, SDO low) | Compass | Main board at 1 o'clock (`(10.5, -12.0)`), >26 mm from `J601` LRA and speaker; hard-iron offsets calibrated in firmware |
| TMAG5273A1 | 0x35 (the A1's default) | Crown magnet angle (U603, reads diametrically magnetised ring on A10-R2 titanium threaded crown axle; `esp32/w1esp/w1_crown.c`) | Main board, separated from magnet by 0.50 mm solid Ti interior wall |

| MAXM86161A | 0x62 | PPG: heart rate, SpO2, HRV (back in, rev 1.9) | Back layer, centre of the Qi coil, under the caseback window |
| MAX30208 | 0x50 (0x51 until GPIO0 is set to INTB) | Skin temperature (back in, rev 1.9) | Back layer, beside the PPG |

Addresses are the parts' defaults; confirm them against the exact variants ordered. **No two defaults clash** (the IMU is strapped to 0x6B to stay clear of the BQ25180 at 0x6A).

| Expander pin | Signal | Dir | Notes |
|---|---|---|---|
| P0_0 | `LCD_RST_N` | out | |
| P0_1 | `TOUCH_RST_N` | out | |
| P0_2 | `PPG_INT` | in | MAXM86161 interrupt (back in use, rev 1.9) |
| P0_3 | `HALL_INT` | in | Crown turned (TMAG5273 threshold interrupt while the watch sleeps, rev 1.32) |
| P0_4 | `CHG_INT` | in | BQ25180 interrupt (rev 1.28) |
| P0_5 | spare | — | was the charger's power-good; the BQ25180 reports it over I2C (rev 1.28) |
| P0_6 | `FG_ALRT_N` | in | MAX17048 alert (rev 1.26; was `BARO_INT`, the barometer is dropped) |
| P0_7 | `MAG_DRDY` | in | |
| P1_0 | `TEMP_INT` | in | |
| P1_1 | `AMP_EN` | out | Speaker amplifier on (rev 1.12); off unless sound is playing |
| P1_2 | `LCD_VCI_EN` | out | The panel's VBAT supply on (its VCI_EN pin, rev 1.26) |
| P1_3 | `PPG_LDO_EN` | out | MAXM86161A's internal LDO on (rev 1.26) |
| P1_4 | `HAPTIC_EN` | out | DRV2605L EN (rev 1.26) |
| P1_5 | spare | — | was the BQ25120A's CD (rev 1.27); the BQ25180 has none (rev 1.28) |
| P1_6 | `BTN_N` | in | J103, 100 kΩ to 3V3_AO. **A10 has no separate button (the crown presses, read by U603)**: J103 takes a bench switch only (rev 1.29: no longer on the charger's TS/MR) |
| P1_7 | spare | — | |

Touch latency through the expander (interrupt, expander read, touch read) is roughly 0.2 ms, well under a 16 ms frame.

### 7.5 Audio (rev 1.12; two microphones since rev 1.20)

*(Rev 1.32: A10 has its own speaker vent and two microphone ports; the speaker part is TBC, STATUS A9. The donor text follows.)* The case (Zeblaze GTR 3 Pro) has a speaker grille (two slots, on the side opposite the button) and **two microphone holes**, one on each side (one beside the grille, one beside the button), so the watch gets a speaker and two microphones, all on the ESP32-S3's I2S bus (they share the clocks):

| Part | Job |
|---|---|
| I2S class-D amplifier, MAX98357A class | Drives the speaker: alarms, timers, notification tones, game sound. Enabled by `AMP_EN` only while playing |
| Two I2S MEMS microphones, ICS-43434 class | Voice: push-to-talk commands on the watch (ESP-SR), recordings sent to the phone for speech-to-text and an assistant. Both drive `I2S_DIN`: one with its L/R pin low (left slot), one high (right slot), so the second microphone costs no GPIO. ESP-SR's front end takes two microphones on the ESP32-S3 and uses the pair for noise suppression and beamforming, which helps with the wrist moving and wind on one side |
| Speaker | The Zeblaze's own, behind its grille (size to measure) |

- **No phone calls:** the ESP32-S3 has Bluetooth LE only; calls need Classic Bluetooth (HFP) or LE Audio.
- **Push-to-talk, not always listening:** a wake word keeps the ESP32 busy all the time (tens of mA), which the battery cannot afford.
- **Game sound in Full mode:** the FPGA sends audio to the ESP32 over the link (message to be defined with the SDK, D-8).
- **Power:** about 0.5 mA per microphone, only while push-to-talk is held. The ICS-43434 drops into power-down when its clock stops, so stopping the I2S clocks turns both off; no supply switch is needed.
- **Mounting (rev 1.26):** both microphones sit on the back flex (`hw/watch1`, sheet "Back flex"), each over a hole in the flex sealed with an acoustic gasket to the back shell's port (10–11 o'clock by the speaker, 4 o'clock by the button); the ICS-43434 is bottom-ported. The flex also carries the PPG and skin-temperature sensors and plugs into the main board with 12 contacts.
- Keep the case's waterproof membranes behind all three openings.



---

## 8. FPGA configuration sequence (owned by the ESP32; frozen, timing values per D-5)

| Step | Action | Timeout / failure |
|---|---|---|
| 1 | Stop Lite-mode drawing and set the ESP32's LCD pins to high-Z (the panel keeps its image). Put the pins in the safe state (§7.3). Set `FPGA_PWR_EN = 1` (direct GPIO since rev 1.1). | — |
| 2 | Wait for rails: 5 ms (or `PGOOD`, if one is added). | — |
| 3 | Pulse `FPGA_RECONFIG_N` low (UG704: ≥ 25 ns; the firmware holds it 1.5 ms), then release. Wait `T_INIT` = 60 ms (rev 1.18, UG704: READY rises within 23 ms of the rails, then the MG121's fixed MSPI mode tries its absent flash for about 32 ms before it falls to SSPI). | — |
| 4 | Pick the image: the home slot (§9.3), or the console image chosen by `BOOT_SELECT` (§13). Read the image header and check `magic`, `header_crc32` and `image_type` (1 home, 4 console). | Invalid → next slot (home) or back to HOME (console) |
| 5 | Read the bitstream into PSRAM with its CRC-32, then write it over SSPI (`FPGA_SSPI_CS_N`) with Gowin's sequence (rev 1.18, UG704 §3.5): clocks with CS high before each instruction, Read ID `11000000h` and Read Status `41000000h`, Reinit `3F00h` after an error or Erase SRAM `0500h` (then ≥ 10 ms) if configured, Init Address `1200h`, Write Enable `1500h`, Write Data `3Bh` and the bitstream with CS held low, Write Disable `3A00h`. Rev 1.17: the whole bitstream is read first because write-SRAM holds SSPI's CS low for the whole stream and the NAND shares SCK and MOSI (§7.2), so NAND reads cannot come in between; nothing is sent to the FPGA unless the CRC matches. | CRC mismatch → abort, next slot |
| 6 | Wait for `FPGA_DONE = 1`. Then set every ESP NAND/SSPI pin to **high-Z**, configure UART1 and send `HELLO_RSP` (§10.4) as soon as `HELLO` arrives. | `DONE` not high within 200 ms → power-cycle, next slot |
| 7 | Boot ROM `HELLO(stage=0)`. | Not within 500 ms of `DONE` → failed boot |
| 8 | Zephyr application or console shell `HELLO(stage=2)`. | Not within 2 s → failed boot |
| 9 | Enter RUN (§11). | |

The boot ROM SHALL NOT touch NAND until it has received `HELLO_RSP`. That message is the software half of the NAND handover.

---

## 9. NAND layout and image format

### 9.1 Geometry (rev 1.29: Winbond W25N04KV, as NAND_CTRL presents it)

4096-byte page + 256-byte spare, 64 pages per block (256 KB block), 2048 blocks (512 MB), on-die ECC on. Each block is a pair of the chip's 128 KB blocks (§5.4); the ESP32's NAND driver pairs them the same way, so both sides see one layout. A block is **bad if either chip block is**: the chip's factory mark is spare byte 0 of its page 0, so the pair's marks are spare bytes **0 and 128** of page 0. The chip has at least 4016 good blocks of 4096 (so at most 80 bad pairs); chip block 0 is good. The partition offsets of §9.2 are all multiples of 256 KB and end below 512 MB, so they are unchanged; `assets` ("rest") is about 368 MB.

### 9.2 Fixed partition layout

| Offset | Size | Partition | Written by |
|---|---|---|---|
| `0x0000_0000` | 1 MB | `ident`: serial number, hardware revision, calibration | factory |
| `0x0010_0000` | 4 MB | `bit_golden`: recovery bitstream | factory only |
| `0x0050_0000` | 4 MB | `bit_a`: bitstream, slot A | ESP32 OTA |
| `0x0090_0000` | 4 MB | `bit_b`: bitstream, slot B | ESP32 OTA |
| `0x00D0_0000` | 4 MB | `fw_a`: Zephyr firmware, slot A | ESP32 OTA |
| `0x0110_0000` | 4 MB | `fw_b`: Zephyr firmware, slot B | ESP32 OTA |
| `0x0150_0000` | 11 MB | reserved | — |
| `0x0200_0000` | 32 MB | `save`: home-bitstream game saves and settings | FPGA only |
| `0x0400_0000` | 64 MB | `bit_apps`: 16 console-bitstream slots × 4 MB (§13) | ESP32 OTA |
| `0x0800_0000` | 16 MB | `csave`: console save files (§13.4) | ESP32 only |
| `0x0900_0000` | rest | `assets`: asset packs (games, GIFs, your own ROM dumps) | ESP32 (upload over BLE) |

- Every partition except `save` uses **skip-bad-block** linear storage. A block whose factory bad-block markers (spare bytes 0 and 128 of page 0, page bytes 4096 and 4224) are not both `0xFF` is skipped, and the image continues in the next good block. Partition sizes leave at least 3× headroom over the expected image size (bitstream: about 1 MB on the GW5A-25).
- The ESP32 SHALL write only `bit_*`, `bit_apps`, `fw_*`, `csave` and `assets`, and only while the FPGA is off. **The ESP32 never touches `save`.**
- The `assets` index format and the `save` slot format are defined with the SDK (D-8).

### 9.3 Slot selection

A slot pair is A = (`bit_a`, `fw_a`) or B = (`bit_b`, `fw_b`); they are updated together. The ESP32 keeps `{active_slot, boot_attempts[2], slot_bad[2]}` in **its own NVS**, not in NAND.

1. Use the slot with the highest `generation` whose headers are valid and whose flag is not `slot_bad`.
2. Each failed boot (§8 steps 5–8) increments `boot_attempts`. After 3 failures, set `slot_bad` and switch to the other slot.
3. If both slots are bad, load `bit_golden`. Its boot ROM shows a recovery screen and waits for BLE OTA.
4. `HELLO(stage=2)` resets `boot_attempts` for that slot to 0.

### 9.4 Image header (64 bytes, little-endian, at the first page of each raw image)

| Offset | Field | Type | Value |
|---|---|---|---|
| 0x00 | `magic` | u32 | `0x4D49_3157` ("W1IM") |
| 0x04 | `header_version` | u16 | 1 |
| 0x06 | `image_type` | u16 | 1 = home bitstream, 2 = Zephyr firmware, 3 = asset pack, 4 = console bitstream |
| 0x08 | `length` | u32 | Payload bytes (the header is not included) |
| 0x0C | `crc32` | u32 | CRC-32/IEEE of the payload |
| 0x10 | `generation` | u32 | Monotonic, higher wins |
| 0x14 | `version` | u32 | `[31:24]` major, `[23:16]` minor, `[15:0]` build |
| 0x18 | `flags` | u32 | `[0]` golden |
| 0x1C | `load_addr` | u32 | Firmware: RAM address to copy the payload to. Otherwise 0. |
| 0x20 | `entry` | u32 | Firmware: jump address. Otherwise 0. |
| 0x24 | `image_id` | u32 | Four-character ID, for example `HOME` or `GBC1` (§13.1). 0 for firmware and asset packs. |
| 0x28 | reserved | 20 B | 0 |
| 0x3C | `header_crc32` | u32 | CRC-32/IEEE over 0x00–0x3B |

The payload starts at the **next page**.

**Firmware payload** (`image_type = 2`) is a flat `zephyr.bin`. The boot ROM copies it to `load_addr` (normally `0x8000_0000`), checks `crc32`, then jumps to `entry` in M-mode with interrupts disabled.

---

## 10. ESP32 ↔ FPGA link protocol (UART1): protocol v1, frozen

### 10.1 Physical layer

8N1, no hardware flow control, at the rates in §5.2. On the FPGA side the 16550 has a 16-byte FIFO, which at 937 500 baud gives about **170 µs** of RX interrupt-latency budget. A missed byte only costs a retransmission (§10.3).

### 10.2 Framing

Each frame is **COBS-encoded** and ends with a `0x00` delimiter. Before encoding, a frame looks like this:

```
| type u8 | seq u8 | len u16 LE | payload[len] | crc16 u16 LE |
```

- `len` ≤ 256.
- `crc16` is CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF) over `type..payload`.
- A receiver drops any frame that has a bad CRC, a bad length or a COBS error, and does not reply.

### 10.3 Reliability

- **Stop-and-wait, independently in each direction.** Every frame except `ACK` SHALL be acknowledged with an `ACK` carrying its `seq` within 20 ms. Otherwise the sender retransmits, up to 3 times, and then reports a link error.
- `seq` increments by 1 per new frame in each direction (and wraps). A receiver that sees the same `seq` twice in a row ACKs it again but does not deliver it twice.
- The sender resets `seq` to 0 on `HELLO` / `HELLO_RSP`.
- (Rev 1.17, clarifying) A receiver always delivers `HELLO` and `HELLO_RSP`, even with the same `seq` as the frame before: a restarted FPGA sends `HELLO` with `seq` 0 again. Sending `HELLO` / `HELLO_RSP`, or receiving `HELLO`, drops whatever the side still had queued for the old session.

### 10.4 Messages

| Type | Name | Dir | Payload |
|---|---|---|---|
| 0x00 | `ACK` | ↔ | `acked_seq u8, status u8` (0 = ok, 1 = unknown type, 2 = busy, 3 = unknown image, 4 = invalid image) |
| 0x01 | `HELLO` | F→E | `stage u8` (0 = boot ROM, 1 = Zephyr kernel up, 2 = application ready), `sysctl_version u32`, `image_id u32`, `proto_version u8` (= 1) |
| 0x02 | `HELLO_RSP` | E→F | `boot_slot u8` (0 = A, 1 = B, 2 = golden, 3 = console), `esp_fw_version u32`, `unix_ms u64`, `wake_reason u8`, `proto_version u8` (= 1) |
| 0x10 | `TIME_SYNC` | E→F | `unix_ms u64, tz_offset_min i16` |
| 0x11 | `BATTERY` | E→F | `mv u16, soc_pct u8, flags u8` (`[0]` charging, `[1]` Qi present, `[2]` low) |
| 0x12 | `IMU_EVENT` | E→F | `event u8` (1 wrist tilt, 2 tap, 3 double tap, 4 any motion, 5 no motion), `t_ms u32` |
| 0x13 | `IMU_SAMPLES` | E→F | `count u8, odr_hz u16, {ax,ay,az,gx,gy,gz i16} × count` (count ≤ 21) |
| 0x14 | `IMU_STREAM_CTRL` | F→E | `enable u8, odr_hz u16` (gesture input for apps) |
| 0x15 | `TOUCH_EVENT` | E→F | `event u8` (1 down, 2 up, 3 move, 4 long press, 5–8 swipe up/down/left/right), `x u8, y u8, t_ms u32`. Rev 1.17: `x` and `y` are panel pixels / 2 (0–232), since a u8 cannot hold 466; a swipe carries where the finger went down |
| 0x16 | `HAPTIC` | F→E | `effect u8` (DRV2605L library effect ID, LRA library), `repeat u8` (plays repeat + 1 times, 100 ms apart; rev 1.18: 255 = until a `HAPTIC` with repeat 254, which stops it) |
| 0x17 | `BACKLIGHT` | F→E | `level u8, fade_ms u16`. On the AMOLED this sets the panel brightness register; the name is kept from rev 1.0. |
| 0x18 | `WEATHER` | E→F | `temp_c_x10 i16, condition u16` (as sent by Gadgetbridge), `humidity u8`, then UTF-8 location |
| 0x19 | `BUTTONS` | E→F | `buttons u16` (bit 0 up, 1 down, 2 left, 3 right, 4 A, 5 B, 6 X, 7 Y, 8 L, 9 R, 10 start, 11 select), `source u8` (1 touch overlay, 2 BLE gamepad, 3 tilt, 4 crown). Sent on every change. The ESP32 does all input mapping. |
| 0x1A | `BIOMETRICS` | E→F | `hr_bpm u8, spo2_pct u8, hrv_ms u16, skin_c_x100 i16, quality u8` (0 = no reading) |
| 0x1B | `ENVIRONMENT` | E→F | `pressure_pa u32, altitude_dm i16, heading_deg_x10 u16` (0xFFFF = no compass fix) |
| 0x1C | `ACTIVITY` | E→F | `steps_today u32, floors_today u16, active_min u16, sleep_state u8` |
| 0x1D | `CROWN` | E→F | `delta i8` (detents since the last message, positive = clockwise), `t_ms u32` |
| 0x20 | `BLE_RX` | E→F | `channel u8, data[]` |
| 0x21 | `BLE_TX` | F→E | `channel u8, data[]` |
| 0x22 | `NOTIFICATION` | E→F | `id u32, kind u8` (1 message, 2 incoming call, 3 other), `n_replies u8`, then NUL-separated UTF-8 fields: app, title, body (truncated to fit) |
| 0x24 | `MUSIC` | ↔ | E→F: `state u8, position_s u16`, then UTF-8 artist, NUL, title. F→E: `action u8` (1 play/pause, 2 next, 3 previous, 4 volume up, 5 volume down) |
| 0x25 | `FIND_PHONE` | F→E | `on u8` |
| 0x26 | `NOTIFY_DELETE` | E→F | `id u32`: the phone took the notification away, or the call (id `0xFFFF_FFFE`) was answered, rejected or ended (rev 1.18) |
| 0x23 | `NOTIFY_ACTION` | F→E | `id u32, action u8` (1 dismiss, 2 accept call, 3 reject call, 4 canned reply), `reply_index u8` |
| 0x30 | `PWR_DOWN_REQ` | E→F | `reason u8` (1 battery low, 2 sleep accepted, 3 user, 4 OTA, 5 bitstream swap, 6 exit console), `grace_ms u16` |
| 0x31 | `PWR_DOWN_ACK` | F→E | empty. Save data is flushed, so it is safe to cut power. |
| 0x32 | `SLEEP_REQ` | F→E | `wake_mask u32` (`[0]` tilt, `[1]` tap, `[2]` BLE, `[3]` Qi, `[4]` timer), `wake_after_s u32` |
| 0x33 | `HEARTBEAT` | F→E | `uptime_s u32, load_pct u8` |
| 0x34 | `BOOT_SELECT` | F→E | `image_id u32`, `asset_id u32` (game to load, 0 = none), `flags u8` (`[0]`: after the game the FPGA stays off, Lite mode, instead of booting `HOME` again; rev 1.24). With an `asset_id`, the ESP32 finds the game in the assets index and its console image by the entry's `image_id` |
| 0x35 | `CONSOLE_START` | E→F | `asset_nand_offset u32, asset_len u32, save_len u32` |
| 0x36 | `SAVE_CHUNK` | ↔ | `offset u32, last u8, data[]` (≤ 248 bytes) |
| 0x40 | `LOG` | F→E | UTF-8 text. The ESP32 forwards it over BLE. **This is the only console on the portless watch.** |
| 0x7F | `ERROR` | ↔ | `code u16, detail[]` |

Unknown types SHALL be ACKed with `status = 1` and ignored, so either side can add messages without breaking the other.

### 10.5 Minimum profile for console bitstreams

A console shell SHALL implement `ACK`, `HELLO` (stage 2 only), `HEARTBEAT`, `PWR_DOWN_REQ` / `PWR_DOWN_ACK`, `BUTTONS`, `CONSOLE_START`, `SAVE_CHUNK`, `BOOT_SELECT` and `TIME_SYNC` (needed for cartridge real-time clocks, §13.5). Every other type SHALL be ACKed with `status = 1` and ignored. A side that receives a `HELLO` / `HELLO_RSP` with a different `proto_version` SHALL report `ERROR` and SHALL NOT continue.

---

## 11. Power state machine (ESP32)

```
            wake: tilt / tap / BLE / Qi / timer
   ┌─────┐ ─────────────────────────────────► ┌──────────┐  DONE   ┌─────────┐ HELLO(2) ┌─────┐
   │ OFF │                                    │ CONFIG   │ ──────► │ BOOTING │ ───────► │ RUN │
   └─────┘ ◄──────────────┐                   │ (§8 1–6) │         │ (§8 7–8)│          └─────┘
      ▲                   │ fail ×3 → next    └──────────┘         └─────────┘            │
      │                   │ slot / golden          │ fail               │ fail            │
      │                   └────────────────────────┴────────────────────┘                 │
      │   PWR_EN=0     ┌──────────┐   PWR_DOWN_REQ   (SLEEP_REQ, battery low,             │
      └─────────────── │ SHUTDOWN │ ◄────────────────  OTA, or 5 heartbeats missed) ──────┘
                       └──────────┘
```

- **RUN:** `HEARTBEAT` every 1 s. If 5 are missed in a row, the ESP32 treats it as a hang: hard power-cycle, counted as a failed boot.
- **SHUTDOWN:** send `PWR_DOWN_REQ` (default `grace_ms` = 2000). On `PWR_DOWN_ACK`, or when the grace period runs out, apply the §7.3 safe pin state, then `FPGA_PWR_EN = 0`. The `save` area uses copy-on-write slots, so a timeout loses at most the save in progress, never an older one.
- **OFF = Lite mode:** the FPGA is unpowered. The ESP32 owns the display (watch face, notifications, weather, call screen, the game list) and the BLE connection, sleeps lightly between updates, and wakes on `EXP_INT_N` (tilt, touch, charger), BLE and its RTC timer. Opening a game goes to CONFIG with its console image; with `CONFIG_W1_HOME_FPGA`, so does opening an app with the `HOME` image.
- **The game list while OFF (rev 1.25):** the NAND is on the switched rail, so the ESP32 raises `FPGA_PWR_EN` for the read only, leaves the FPGA unconfigured, and lowers it again (`w1_esp_scan_games`). It reads the assets index and the `bit_apps` headers at boot and keeps them; the state stays OFF throughout.
- **Display handover on shutdown:** before sending `PWR_DOWN_ACK`, the FPGA SHALL finish any display DMA and stop driving the display. After `FPGA_PWR_EN = 0`, the ESP32 takes the display back.

---

## 12. Zephyr port (FPGA side)

### 12.1 Port structure

| Piece | Path | Status |
|---|---|---|
| SoC | `soc/watch1/` | New. Kconfig selects the RISC-V ISA extensions the CPU actually implements; no MMU, no S-mode. |
| Board | `boards/watch1/sandbox/`, later `boards/watch1/watch/` | New |
| Timer, PLIC, UART | — | **Upstream drivers**: `riscv,machine-timer`, `sifive,plic-1.0.0`, `ns16550` |
| Display | `drivers/mipi_dbi/` | New: a **MIPI-DBI driver for DISP_DMA**. Zephyr's upstream `galaxycore,gc9x01x` panel driver then works on top of it, and so does LVGL. |
| NAND | `drivers/flash/` | New: `watch1,spinand-ctrl` |
| ESP32 link | `modules/w1link/` | New: §10 protocol over UART1. Shared C code with the ESP32 side. |
| TCM placement | SoC linker script | `.itcm` / `.dtcm` output sections for hot code and data |
| 2D graphics engine | TBC | Pending its spec |

### 12.2 Sandbox devicetree skeleton

Property names follow current upstream bindings; check them against the Zephyr version you pin.

```dts
/dts-v1/;
#include <zephyr/dt-bindings/display/panel.h>

/ {
	#address-cells = <1>;
	#size-cells = <1>;
	compatible = "watch1,sandbox";
	model = "Watch 1 sandbox (Tang Primer 25K)";

	chosen {
		zephyr,console = &uart0;
		zephyr,shell-uart = &uart0;
		zephyr,sram = &ram;
		zephyr,display = &lcd;
	};

	cpus {
		#address-cells = <1>;
		#size-cells = <0>;
		cpu0: cpu@0 {
			device_type = "cpu";
			compatible = "watch1,rv32", "riscv";
			reg = <0>;
			riscv,isa = "rv32imc_zicsr_zifencei_zba_zbb";
			clock-frequency = <75000000>;
			cpu0_intc: interrupt-controller {
				compatible = "riscv,cpu-intc";
				#address-cells = <0>;
				#interrupt-cells = <1>;
				interrupt-controller;
			};
		};
	};

	soc {
		#address-cells = <1>;
		#size-cells = <1>;
		compatible = "simple-bus";
		ranges;

		ram: memory@80000000 {
			compatible = "mmio-sram";
			reg = <0x80000000 0x02000000>;   /* 32 MB SDRAM module */
		};

		mtimer: timer@200bff8 {
			compatible = "riscv,machine-timer";
			reg = <0x0200bff8 0x8 0x02004000 0x8>;
			reg-names = "mtime", "mtimecmp";
			interrupts-extended = <&cpu0_intc 7>;
		};

		plic: interrupt-controller@c000000 {
			compatible = "sifive,plic-1.0.0";
			reg = <0x0c000000 0x00001000
			       0x0c002000 0x00001000
			       0x0c200000 0x00010000>;
			reg-names = "prio", "irq_en", "reg";
			#address-cells = <0>;
			#interrupt-cells = <2>;
			interrupt-controller;
			interrupts-extended = <&cpu0_intc 11>;
			riscv,max-priority = <7>;
			riscv,ndev = <7>;
		};

		uart0: serial@10000000 {
			compatible = "ns16550";
			reg = <0x10000000 0x1000>;
			reg-shift = <2>;
			clock-frequency = <75000000>;
			current-speed = <115200>;
			interrupt-parent = <&plic>;
			interrupts = <1 1>;
		};

		uart1: serial@10001000 {
			compatible = "ns16550";
			reg = <0x10001000 0x1000>;
			reg-shift = <2>;
			clock-frequency = <75000000>;
			current-speed = <937500>;
			interrupt-parent = <&plic>;
			interrupts = <2 1>;
		};

		dbi: mipi-dbi@10002000 {
			compatible = "watch1,disp-dma";
			reg = <0x10002000 0x1000>;
			interrupt-parent = <&plic>;
			interrupts = <3 1>;
			#address-cells = <1>;
			#size-cells = <0>;

			lcd: display@0 {
				compatible = "galaxycore,gc9x01x";
				reg = <0>;
				mipi-max-frequency = <37500000>;
				pixel-format = <PANEL_PIXEL_FORMAT_RGB_565>;
				width = <240>;
				height = <240>;
			};
		};

		nand: flash-controller@10003000 {
			compatible = "watch1,spinand-ctrl";
			reg = <0x10003000 0x1000 0x10008000 0x1000>;
			reg-names = "regs", "buf";
			interrupt-parent = <&plic>;
			interrupts = <4 1>;
		};
	};
};
```

---

## 13. Bitstream catalog and console mode (Mode 2)

### 13.1 Images

| `image_id` | Kind | Stored in | Notes |
|---|---|---|---|
| `HOME` | Home / AI bitstream: `w1_cpu` **with DOT4** (§18.1) + Zephyr (Mode 1); the display through a framebuffer streamer in RAM (DISP_QSPI, `0x1000_7000`, §5.6), **no GFX engine** (rev 1.15) | `bit_a` / `bit_b` + `fw_a` / `fw_b` | Default image: home screen, apps, voice and AI |
| `GAME` | Games bitstream: `w1_cpu` **without DOT4** + the GFX tile and sprite engine (§5.7) + Zephyr (Mode 1, rev 1.15) | `bit_apps` (one slot), with the same `fw_*` firmware | Own games; started from `HOME` with `BOOT_SELECT {GAME, asset_id}`, back to `HOME` on exit |
| `GOLD` | Recovery | `bit_golden` | §9.3 |
| any other | Console bitstream (Mode 2) | `bit_apps`, slots 0–15 | No CPU; a console core inside the W1 shell (§13.3) |

**Why separate images (rev 1.15, D-23):** the GW5A-25 does not
place the CPU with both DOT4 and the GFX engine at 75 MHz (`docs/watch1/AI.md`).
Turning a block off does not free its logic; only another bitstream does.
So `HOME` carries the AI instruction and a small framebuffer display path
(what UI libraries such as LVGL expect), and `GAME` carries the tile and
sprite engine for 60 fps games. Firmware tells them apart by the image ID
(`HELLO`) and uses whichever display block the image has.

At power-up the ESP32 reads the 16 `bit_apps` slot headers (`image_type = 4`) and caches a table from `image_id` to slot. **Images are always chosen by ID, never by NAND address:** physical addresses shift with bad blocks, and no app may point the loader at arbitrary NAND.

### 13.2 Swap sequence

1. The user picks a console game. From the ESP32's game list (rev 1.25) the ESP32 goes straight to step 4 with `flags[0] = 1`, the FPGA off before and after. In Mode 1, the app sends `BOOT_SELECT {image_id, asset_id, flags}`.
2. The ESP32 checks that the image exists and its header is valid, and ACKs with status 0. Otherwise it ACKs with 3 or 4 and the app keeps running.
3. The ESP32 sends `PWR_DOWN_REQ` (reason 5) and runs the normal SHUTDOWN (§11).
4. CONFIG with the console image (§8). If it fails, the ESP32 boots `HOME` again and reports the failure.
5. The shell sends `HELLO(stage = 2, image_id)`. The ESP32 answers with `HELLO_RSP`, then `CONSOLE_START`, then the existing save in `SAVE_CHUNK`s.
6. The shell copies the game from NAND into RAM itself, then releases the console core from reset.
7. **Exit:** the ESP32 owns the exit gesture (TBC, D-12) and sends `PWR_DOWN_REQ` (reason 6). The shell pauses the core, uploads its save RAM in `SAVE_CHUNK`s, then sends `PWR_DOWN_ACK`. With the FPGA off, the ESP32 writes the save to `csave` and boots `HOME` again, unless `BOOT_SELECT` set `flags[0] = 1`.

A console bitstream MAY also return home itself by sending `BOOT_SELECT {image_id = HOME}`.

### 13.3 W1 shell (required in every console bitstream)

A console core is wrapped in a fixed shell, so that the ESP32 treats every bitstream the same way. The shell SHALL provide:

- **Link:** UART1 at the §5.2 rates, with the §10.5 minimum profile.
- **Memory:** the RAM controller, with the console core's memory behind it.
- **ROM loader:** read-only NAND logic that copies `asset_len` bytes from `asset_nand_offset` into RAM, skipping bad blocks by the §9.2 rule. NAND pins stay high-Z until `CONSOLE_START` arrives (the same handover rule as §8).
- **Input:** `BUTTONS` mapped onto the core's button inputs.
- **Display:** a line or frame buffer and scaler feeding the panel through the same output engine as the home bitstream: DISP_QSPI for the AMOLED (§5.6), DISP_DMA for the sandbox GC9A01 (§5.3). The shell sends the panel init sequence after power-up.
- **Saves:** restore and upload of the core's save RAM over `SAVE_CHUNK`.
- **Heartbeat** every 1 s.

Console cores keep their own licences (most MiSTer cores are GPL), and the published bitstream and shell SHALL comply with them. System ROMs and game ROMs are never shipped in the repository: games come from your own cartridge dumps, and cores that need a BIOS use an open-source replacement.

### 13.4 Console saves

`csave` holds one save file per `asset_id`. The ESP32 is the only writer and writes only while the FPGA is off, so the shell never needs NAND write logic. **Rev 1.24:** the records are `common/w1save`'s (the same copy-on-write store as `save`), keyed by `asset_id`, over the partition's 64 blocks; a save's contents are the console's own format (§13.5 for the GBC).

### 13.5 Game Boy Color console (`GBC1`)

| Item | Specification |
|---|---|
| Core | **Rev 1.21: Watch 1's own core** (`rtl/gbc/`, Apache-2.0, `docs/watch1/GBC.md`), GB + GBC, inside the W1 shell. MiSTer's Gameboy core (GPL-3.0) was used only to measure the size; none of its code is in the repo |
| Fabric | **Measured (rev 1.21):** our core places on the watch's GW5A-LV25MG121 at 10 136 LUT4 (44 %), 27 BSRAM (all 48 KB of WRAM and VRAM inside), 41.3–43.0 MHz, and passes all 100 public tests in `make gbc_test` against the 33.5 MHz it needs (MiSTer's, for comparison: 47 %, 19 BSRAM, 48.9 MHz). With the shell, about 60–70 % expected |
| Memory | Core memories (32 KB WRAM, 16 KB VRAM, OAM, HRAM) in BRAM. Cartridge ROM (up to 8 MB, MBC5) and cartridge RAM (up to 128 KB) in RAM. |
| Boot ROM | An open-source GBC boot ROM (for example SameBoy's, MIT-licensed) or the core's skip-boot option. Nintendo's boot ROM is never shipped. |
| Display | **Final, 466 × 466 AMOLED:** exact 2×, 320 × 288 at columns 72–391, rows 88–375 (rev 1.22: the panel takes windows that start on an even pixel, so one pixel off the centre's 73 / 89), through DISP_QSPI's SCALE2 mode from three 160 × 144 frames in PSRAM; its corners are 215 px from the centre, inside the 233 px circle. 184 320 bytes per frame, about 9 ms over QSPI at 40 MHz, comfortably within the GBC's 59.7 fps. **Sandbox, 240 × 240 GC9A01:** 1×, columns 40–199, rows 48–191, 46 080 bytes per frame (11.3 ms at 32.5 MHz). The border is drawn once at start; frame writes are timed from `TE` to avoid tearing. |
| Colour | 15-bit GBC colour converted to RGB565 in the shell, with an optional colour-correction lookup table. |
| Input | `BUTTONS` bits 0–5, 10 and 11 → D-pad, A, B, Start, Select. |
| Real-time clock | Pokémon Gold, Silver and Crystal use the MBC3 cartridge clock. The shell seeds it from `TIME_SYNC`, stores its registers in the save file, and on load advances it by the wall-clock time since the save. |
| Save file | **Rev 1.22:** the cartridge RAM (MBC2: 512 bytes), then for MBC3 carts with a clock 6 bytes `{s, m, h, dl, dh, 0}` and `unix_ms` u64 at save time, in `csave`. On load the shell moves the clock on by the time since then. |
| Audio | The core's sound goes to the ESP32 over the link and out of the speaker (§7.5; message with the SDK, D-8) |
| Speed | Native GBC speed (4.19 / 8.39 MHz), cycle-accurate in hardware; no dependence on `w1_cpu`. |

---

## 14. Open decisions and TBCs

| ID | Item | Recommendation |
|---|---|---|
| **D-1** | Idle power / dual mode | **Adopted (rev 0.3).** Lite mode: FPGA off, ESP32 drives the display. Full mode: FPGA + Zephyr for games and apps. See §1, §7, §11. |
| D-2 | CPU ISA and modes | **RV32IMC + Zicsr, Zifencei, Zicntr, Zihpm, Zba, Zbb, Zicbom + Xw1game** (custom-0 game instructions, §18, added rev 1.4), M-mode only. No A (Zephyr runs without it, as it does on the RV32IMC ESP32-C3), no F, no MMU. The original milestone plan is `docs/watch1/CPU_PLAN_FROM_SCRATCH.md`; the core that was built is described in `CPU_V2.md`. |
| D-3 | NAND part number and geometry | **Decided (rev 1.29):** Winbond W25N04KV (3.3 V, 4 Gbit, WSON-8 8 × 6 mm, same pins as the XT26G08D of rev 1.11, which cost $40 at LCSC): 2048 + 128-byte pages paired into the 4096 + 256-byte pages and 256 KB blocks of rev 1.11; on-die ECC; bad-block marks at page bytes 4096 and 4224 (§9.1). Winbond lists the W25N04KV as not recommended for new designs (the W25N04LV replaces it, not sold by LCSC); fine for the first boards. |
| D-4 | Sandbox SSPI access | Check the Primer 25K / Dock schematic for the MODE and SSPI pins. Fallback: the ESP32 configures over JTAG (same image format, different transport), or the on-board flash during early bring-up. |
| D-5 | Gowin SSPI details | **Rev 1.18: from UG704 1.0.9E (the Arora V 138K / 75K guide):** the SSPI instructions and order (§8 step 5), the `RECONFIG_N` pulse (≥ 25 ns), `T_INIT` 60 ms, 4.7 kΩ pull-ups on SSPI_CLK / SSPI_CS_N, CLKHOLD_N high. To confirm on the GW5A-25 devkit, since UG704's 25K tables moved elsewhere. On the MG121 the SSPI balls are also the JTAG balls (`PCB_PLAN.md`). |
| D-6 | Sandbox RAM | **Resolved (rev 1.3):** 32 MB SDRAM module on the Primer 25K Dock. |
| D-7 | Final `sys_clk` and display clock | **130 MHz target on GW5A**, 100 MHz fallback. `CLKDIV` stays an integer divider: SCLK = `sys_clk / (2 × (DIV+1))`. **Revised rev 1.14: the CO5300 datasheet limits the QSPI write clock to 50 MHz (cycle ≥ 20 ns, high and low ≥ 6.5 ns), so 65 MHz is out.** At 75 MHz `DIV = 0` gives 37.5 MHz; at 100 MHz `DIV = 0` gives exactly 50 MHz; at 130 MHz `DIV = 1` gives 32.5 MHz. The panel refreshes at a fixed 60 Hz. |
| D-8 | `assets` and `save` formats | **Decided (rev 1.24):** the assets index v1 (`common/w1assets/w1_assets.h`: one page, a §9.4 header with `image_id` "AIDX" and up to 63 64-byte entries: `asset_id`, kind, console `image_id`, logical offset, length, crc32, name; each asset from its own block, skip-bad-block), built by `tools/w1_assets.py`. `save` and `csave`: `common/w1save` records. |
| D-9 | Phone protocol | Android (Galaxy S25 FE) through **Gadgetbridge**. Pick the Gadgetbridge device protocol the ESP32 implements (for example the Bangle.js JSON-over-Nordic-UART protocol) and check that it supports canned replies **and turn-by-turn navigation** (Gadgetbridge forwards the next turn, distance and street from the phone's navigation app; rev 1.8). The Bangle.js protocol is the first candidate. |
| D-10 | Display isolation switch | **Octal** FET bus switch (SN74CBTLV3245 class) for the AMOLED's QSPI `CLK`, `CS_N`, `D0`–`D3` and `TE`: 7 of 8 channels. Its enable is active-low, so drive it from an inverted `FPGA_PWR_EN`. |
| D-11 | Final FPGA size and GBA | **Resolved (rev 1.0):** GBA is dropped from Watch 1. Mode 2 targets Game Boy Color on the GW5A-25 (§13.5). **Measured (rev 1.23, `docs/watch1/GBA_FIT.md`):** GBATang's blocks other than graphics come to about 41k LUTs against the GW5A-25's 23k, and VRAM plus IWRAM alone need 64 block RAMs against 56. Cutting unused features cannot close that; a GBA would need the GW5AT-60 (13 × 13 mm) or larger. |
| D-12 | W1 shell and exit gesture | **Done:** a GBC core fits (rev 1.21), the shell is built (rev 1.22), and the exit gesture is holding the band over the game for 1.5 s (rev 1.24, `esp32/w1esp/w1_console.c`), which ends the game with `PWR_DOWN_REQ` (reason 6). |
| D-13 | Console screen fit | **Resolved:** GBC 160 × 144 fits at exact 2× on the 466 × 466 AMOLED and at 1× on the sandbox GC9A01 (§13.5). |
| D-14 | `TE` routing | Route the panel's TE output to the FPGA through the octal switch and to the ESP32 directly. **Confirmed (rev 1.10):** the TOH143XRT-01CG2 brings TE out on FPC pin 21; it runs only after TEON (35h), which the init sequence sends. |
| D-15 | DISP_QSPI register map | **Decided (rev 1.16):** §5.6, the framebuffer streamer of the `HOME` image. |
| D-16 | Case dimensions | **CNC case A10** (`hw/watch1/cnc/a10/`): Ø44.8 × **14.74 mm** (`10.82 mm` Ti Gr5 mid-case + `3.92 mm` tan PEEK back for `SP-1308` speaker + `sound_cover.step` + `0.70 mm` min floor + `1.60 mm` Qi-coil-to-cell gap + `VG0625002U` LRA at `(-9.5, -12.0)`), Ti Gr5 mid-case, crown and `M1.6 × 0.35` axle (its head is the `OQ` rune) + bronze bushing, extended 22 mm lugs (`53.30 mm` span), hole-free Ø39 board clamped on `1.65 mm` Ti shelf (§17). |
| D-17 | Barometer vent | **Resolved (rev 1.8): barometer dropped.** The case stays sealed; weather and pressure come from the phone through Gadgetbridge. |
| D-18 | Radio path | **Rev 1.33: PEEK-rim dual antenna seats modelled in A10 `back.step`.** Primary custom curved-arc 2.45 GHz IFA FPC (`antenna_arc`, `r = 16.7..19.7`, `+108°..+156°`, to panelize on back-flex order A4) + drop-in backup **Taoglas `FXP75`** (`5.9 × 4.1 × 0.24 mm`, `antenna_fxp75` at `(+16.0, -7.4)`, `-25°`). Fed by stripped Ø0.81 mm 50 Ω coax to `AE201` + `GND`; match `C210/L201/C211` tuned on the wrist with a NanoVNA. |
| D-19 | Battery | **Rev 1.36: a round Ø35 mm, 4.4–4.6 mm protected Li-Po, ≈450 mAh** (the 4.8 mm, 530 mAh cell of rev 1.32 is not for sale in ones; envelope stays Ø35 × 4.8), NTC on J101.3, charged to 4.20 V by the BQ25180 (VBATREG to match the confirmed cell). Earlier: **Rev 1.31: EVE PL471822GH (the Amazfit GTS 2 / 2E cell), 3.85 V LiHV (4.4 V charge), 240 mAh, with its PCM and a flex tab** (shops give 23.4 × 17.5 × 4.6 mm; TBC on a cell in hand), in an 18 × 24 mm space turned 10° under the main board's battery side, where a 23.4 × 17.5 mm card lay flat in the real case (2026-12-07). The case's coin motor pocket stays; the LRA moves to the floor below the button (a 6 × 2.5 mm LRA, D-19 rev 1.31). The charger stays at 4.35 V until the cell is measured. Any cell that fits 17.5 × 23.4 × 4.6 mm with its PCM may replace it (4.5 × 17 × 22 mm ones do). Rev 1.30: LiPol LPHV451820 (4.5 × 18 × 20 mm, 200 mAh), dropped for its price (USD 290 for five). Was: a Ø35 × 3.2 mm round cell, 305 mAh (rev 1.9), which the re-measured case cannot hold. |
| D-20 | Thin LRA | **Rev 1.34: Vybronics `VG0625002U`** (`Ø6.0 × 2.6 mm` wire-lead coin LRA, **`0.55+ Grms`**, `260 Hz`, `0.7 Vrms`), seated in A10-R2's `Ø6.7 × 2.9 mm` PEEK pocket at **`(-9.5, -12.0)`** (`0.70 mm` PEEK floor, `0.72 mm` clear of cell, ~29 mm from `U603`, ~26 mm from `U606`). Driven by `U607` (`DRV2605L`) on `BQ_SYS`; firmware uses `w1_haptic_lra0625`. |
| D-21 | Component height | **Rev 1.34 (P131): every assembled part on the display side**, only test and coax pads underneath; all 190 footprints verified against A10-R2 by `cnc/a10/verify.py` (smallest gap to the display's back 0.30 mm). |
| D-22 | RAM size | **64 MB, decided (rev 1.8, was 128 MB in rev 1.2):** one 512 Mbit OPI PSRAM (AP Memory APS512XXN class, exact part TBC) on an 8-bit DDR bus, about 12 FPGA pins. Enough for Zephyr, the apps, frame buffers and the largest (8 MB) Game Boy Color cartridge. The window stays 128 MB; addresses above 64 MB return `ERR`. The RAM is on the switched rail, so it costs nothing in Lite mode. |
| D-23 | FPGA images for Mode 1 | **Decided (rev 1.15):** `HOME` (CPU with DOT4, framebuffer display, voice and AI) and `GAME` (CPU with the GFX engine) instead of one image, because both do not fit at 75 MHz; `GBC*` console images unchanged (§13.1). |

---

## 15. Sandbox deviations (Tang Primer 25K, since rev 1.3)

| Area | Final | Sandbox |
|---|---|---|
| FPGA | GW5A-25 | **The same GW5A-25** on the Tang Primer 25K + Dock. Timing measured here is the watch's timing. (The earlier Tang Nano 20K, GW2AR-18, remains a `GOWIN_BOARD=tangnano20k` option.) |
| RAM | 64 MB: 1 × 512 Mbit OPI PSRAM | 32 MB 16-bit SDR SDRAM module on the Dock's 40-pin header, behind the same caches and Wishbone bus (`docs/watch1/MEMORY_SYSTEM.md`) |
| Power gating | Load switch on `FPGA_PWR_EN` | Not physical. A RECONFIG_N pulse stands in for a power cycle. |
| Configuration | ESP32 → SSPI | SSPI if reachable, otherwise JTAG or on-board NOR (D-4) |
| NAND | On the PCB | none yet: the Primer build leaves NAND_CTRL out (`HAS_NAND = 0`); an SPI-NAND breakout on a PMOD header could take it later |
| Console | `LOG` over BLE | UART0 through the on-board BL616 USB-UART |
| ESP32 | ESP32-S3-PICO-1 on the PCB | **Waveshare ESP32-S3-Touch-AMOLED-1.43** board: the same chip family, the real 1.43″ AMOLED and FT3168 touch. All Lite-mode work happens here. |
| Display | 1.43″ AMOLED via GFX (§5.7) | GFX's QSPI and TE pins on the Dock's PMOD headers J5 and J4 (`primer25k_soc.cst`). The Waveshare board's panel is wired to its own ESP32, so FPGA display tests need a bare CO5300 panel and adapter (TBC). Bring-up steps: `docs/watch1/BRINGUP.md`. |
| I2C devices | On the watch PCB | Breakout boards: LSM6DSO, DRV2605L + LRA, MAX17048, MAXM86161; the rest as the project needs them |
| Console mode | `GBC1` on GW5A-25 | Same chip; ROM in the 32 MB SDRAM. Display clock 37.5 MHz maximum on a GC9A01 test panel, which is still enough (§13.5). |

---

## 17. Case and mechanical stack (added rev 1.1)

**Case (rev 1.34): A10-R2, our own CNC case** (`hw/watch1/cnc/a10/`, audit-fixed
2026-12-21; datasheet `docs/kut1/CASE_DATASHEET.md`). Ø44.8 mm body, **14.74 mm**
with the 3.92 mm PEEK back (`0.70 mm` min floor under Soberton `SP-1308` speaker
and `VG0625002U` LRA at `(-9.5, -12.0)`, sealed `sound_cover.step` + ported C-gasket,
3 × Ø0.85 mm side ports, `1.60 mm` Qi-coil-to-cell gap), extended 22 mm quick-release
lugs (`53.30 mm` span, `y = ±25.10 mm`). Titanium Gr5 mid-case, crown and
`M1.6 × 0.35` axle (its head is the `OQ` rune), anodised bronze-gold, bronze bushing; natural PEEK caseback with Ø18 × 0.75 bonded
sapphire window, held by **4 × M1.6 × 4 mm** low-head titanium screws, sealed by a 1.0 mm FKM
O-ring in a 1.40 × 0.77 mm gland; front Ø42.5 × 1.0 sapphire, bonded. The Ø39
× 1.0 mm hole-free board is clamped at its rim (r 19.04–19.9); the display
sits above it, the Ø35 × 4.8 cell below, the back flex and the Qi coil in the
caseback. The crown turns a magnet ring in a blind bore (no stem through the
wall) read by U603 and presses in 0.22 mm as the button. Not water-rated.

*Superseded, kept for the record:* **Case (rev 1.31): the Zeblaze GTR 3 Pro's.** The watch goes into the donor's
own case, opened and measured by hand (`hw/watch1/fit/measure_2026-12-07.md`;
the model is `hw/watch1/gen/shell.py`, its 3D view `hw/watch1/fit/`):
42.1 mm outside, ≈40 mm inside where the board sits, the display's ledge
0.4 mm under the steel rim, the floor 7.5–8.2 mm under the ledge and the
heart-rate window's recess 9.3 mm. Inside: the speaker box, two magnetic
charging pins with their magnets, two screws, the coin motor's pocket, two
microphone ports and the side button's plunger. The stack, from the ledge
down: the TOH143XRT-01CG2 display (with cover glass) on the ledge · 0.3
air · top-side parts ≤ 1.1 · the Ø39 mm, 0.8 mm main board (its underside
2.2 under the ledge) · the cell, 17.5 × 23.4 × 4.6 mm, beside the case's
features · the back flex on the floor. The rest of this section (rev
1.9–1.10) is the earlier plan for a Parnis pilot case and stays for its
display and interface notes.

**Case (rev 1.9, pending the seller's measurements):** Parnis 46 mm case for the Seagull ST3600 / ETA 6497 pocket movement. Solid 316L steel, 46 × 14 mm, fits 40–41.6 mm dials, see-through back, 22 mm lugs, about $60. The listing's title says sapphire but its description says mineral glass; if it is mineral, a flat sapphire crystal of the same size can be pressed in.

| Dimension | Value | Source |
|---|---|---|
| Outside | 46 × 14 mm | Seller |
| Dial fit | 40–41.6 mm | Seller |
| Inside depth, crystal to caseback glass | TBC (≈8–9.5 mm expected) | Asked |
| Caseback | See-through glass, window TBC | Seller / asked |
| Bore without the movement ring | TBC | Asked |

**Display (rev 1.10):** Tailor Pixels quoted the **TOH143XRT-01CG2**: the 1.43″ 466 × 466 CO5300 AMOLED with on-cell touch (CST820) and a bonded 0.7 mm Dragontrail cover glass. The panel is 39.15 × 39.23 mm; with the cover glass the module is **40.48 × 41 × 1.58 mm**. That is smaller than the ≈42 × 2.3–2.5 mm this contract assumed for cover-glass modules, so it fits the Parnis 40–41.6 mm dial seat (41 mm against 41.6: 0.3 mm a side). It adds ≈0.8 mm to the stack against the bare panel. The bare panel (TOH143XRT-01C, 0.52–0.82 mm) stays the first choice if they sell it. Interface (31-pin FPC, OK-F302-31115 connector; maker's QSPI diagram, rev 1.14): pin 15 CS, 16 D0, 17 D1, 18 SCL, 20 D2, 19 D3 (note the order), 21 TE, 14 RESET, 2–6 touch INT / RST / SDA / SCL / 3.3 V, 8 IOVCC, 9 VCI, 10 VBAT, 11 VCI_EN, 23–31 ground in QSPI use; VBAT 3.3–5 V straight from the cell, VCI 2.8–3.3 V, IOVCC 1.8–3.3 V; 65 mA typical from VBAT in normal display. Init: the maker's QSPI sequence (in the GFX driver), column offset 6 (PANEL_OFS).

**Stack inside, top to bottom (rev 1.9):** bare AMOLED 0.8 mm (1.58 with the -01CG2's cover glass: 9.7 mm in all, rev 1.10) · air gap 0.3 · top-side components 1.1 (the ESP32-S3-PICO-1 is up to 1.06) · PCB 0.8 · battery Ø35 × 3.2 · back layer 2.5 (Qi coil Ø20 × 0.6 with the PPG in its centre and the Ø8 × 2.5 mm LRA beside it) · gaps 0.2 = **8.9 mm** (8.7 with the 3.0 mm cell). **Board:** Ø37.5 mm until the bore is known, 6 layers, components on the top side only. **Inner frame:** a printed part replaces the movement cushion ring and holds the display and board.

These numbers SHALL be replaced by the seller's drawing or caliper measurements before the round board is laid out.

**Measured (2026-11-19):** the donor case in hand is the Zeblaze GTR 3 Pro's (§7.5, `PARTS_CHECK.md`): **11.1 mm** thick from the screen to the flat of the back, **11.6 mm** to the sensor bump (listed: 10.7 mm). That leaves an estimated ≈8–8.5 mm between the display's back and the back shell's inside, against the 5.6 mm the stack above needs under the display. The inside depth, inner diameter and display opening are still to be measured with the case open.

---

## 18. Custom instructions: Xw1game v1.0 (added rev 1.4)

Four R-type instructions on the **custom-0** major opcode (`0x0B`) for 2D game
maths. Operands are packed vectors: bits [15:0] are lane 0 (x), bits [31:16]
lane 1 (y), each a signed 16-bit value. Every other encoding with opcode
`0x0B` SHALL raise an illegal-instruction exception. Software uses them
through `include/w1/custom_isa.h`, which also holds the C reference model
that defines the results below.

| Instruction | funct7 | funct3 | Result (per lane i, wrapping to 16 bits unless stated) |
|---|---|---|---|
| `PADD16 rd, rs1, rs2` | `0000000` | `000` | `rd.i = rs1.i + rs2.i` |
| `PSUB16 rd, rs1, rs2` | `0000000` | `001` | `rd.i = rs1.i − rs2.i` |
| `PMUL16_SHR rd, rs1, rs2, sh` | `000` + `sh[3:0]` | `010` | `rd.i = (rs1.i × rs2.i) >> sh`: the exact signed 32-bit product, arithmetic shift by `sh` (0–15), low 16 bits kept (sh = 8: Q8.8, sh = 15: Q15) |
| `DIST_APPROX rd, rs1, rs2` | `0000000` | `011` | `dx = rs1.0 − rs2.0`, `dy = rs1.1 − rs2.1` (exact, 17-bit signed); with `M = max(|dx|,|dy|)` and `m = min(|dx|,|dy|)`, `rd = M + (m >> 2) + (m >> 3)` (zero-extended, at most 90 109). Error against the true distance: −2.8 % … +6.8 %. |

Timing on the v2 core (informative): `PADD16`/`PSUB16` finish in X like an
ALU instruction; `PMUL16_SHR` uses the multiplier pipeline and
`DIST_APPROX` runs in M1. Both issue one per cycle, and an instruction that
uses their result right away waits up to two cycles.

### 18.1 Xw1ai: `DOT4` (added rev 1.13)

One more instruction on custom-0, for int8 neural networks (voice commands,
gestures). Operands are packed 4 × int8 vectors: byte *i* is bits
[8i+7:8i], a signed 8-bit value.

| Instruction | funct7 | funct3 | Result |
|---|---|---|---|
| `DOT4 rd, rs1, rs2` | `0000000` | `100` | `rd = Σ_{i=0..3} rs1.i × rs2.i`, the exact signed sum as a 32-bit value (range −65 024 … 65 536) |

`DOT4` uses the multiplier pipeline like `PMUL16_SHR` (four 8 × 8 products
registered into M2, summed there). It issues one per cycle; a use of its
result right away waits up to two cycles. Software: `w1_dot4()` and
`w1_pack8()` in `include/w1/custom_isa.h`.

`DOT4` is optional (rev 1.14): an FPGA image built with `W1_NO_DOT4` treats
the encoding as illegal. The home image leaves it out for now (the GW5A-25
does not place it reliably at 75 MHz, `docs/watch1/AI.md`). Software that
uses it is built for an image that has it.

## 16. Revision history

| Rev | Date | Change |
|---|---|---|
| 0.1 | 2026-11-10 | First draft |
| 0.2 | 2026-11-10 | Linux dropped; Zephyr on the FPGA (M-mode only, 1 PLIC context). Boot bundle replaced by a flat Zephyr image (`load_addr` / `entry` added to the header). NAND: `boot_*` → `fw_*` (4 MB), `ubi` → `save` + `assets`. Linux DT replaced by the Zephyr port plan and devicetree. |
| 0.3 | 2026-11-10 | Dual mode adopted. Touch, haptic, fuel gauge and GPIO expander added on I2C. Backlight moved to the ESP32 (PWM block removed). ESP32 pin list rewritten (15/15), display isolation switch, ITCM/DTCM replace SRAM, cacheability rule, ISA set to RV32IMC + Zba/Zbb/Zicbom without A, 130 MHz final target, link messages for touch, haptics, backlight, weather and notifications. |
| 0.4 | 2026-11-10 | §4 and §6 frozen; GFX registers, GFX_VRAM and PLIC source 5 reserved for the 2D engine. New §13: bitstream catalog, `BOOT_SELECT` swap, console mode and W1 shell. NAND: `bit_apps` (16 × 4 MB) and `csave` added, `assets` moved to `0x0900_0000`. Image header gains `image_id` and image type 4. Link: `BUTTONS`, `BOOT_SELECT`, `CONSOLE_START`, `SAVE_CHUNK`, console minimum profile. Display clock decision: 65 MHz = `DIV = 0` at 130 MHz. Sections 13–15 renumbered to 14–16. |
| **1.0** | 2026-11-10 | **Interface freeze** of §4, §6, §8 and §10 (link protocol v1, `proto_version` added to `HELLO` / `HELLO_RSP`). Mode 2 locked to Game Boy Color (§13.5); GBA dropped (D-11). `LCD_TE` routed to the FPGA, so the isolation switch becomes octal (D-10, D-14). `TIME_SYNC` added to the console minimum profile for the MBC3 clock. |
| 1.1 | 2026-11-11 | ESP32-C3 → **ESP32-S3-PICO-1**: pin list rewritten (26 of ≈30 used), display on SPI3, FPGA control lines back on direct GPIOs. Display → **1.43″ 466 × 466 AMOLED**: new DISP_QSPI block at `0x1000_7000`, PLIC source 6; DISP_DMA stays for the sandbox GC9A01. I2C devices added: FT3168, BQ25120A, MAXM86161, MAX30208, BMP581, BMM150, TMAG5273. Link messages added: `BIOMETRICS`, `ENVIRONMENT`, `ACTIVITY`, `CROWN`, `MUSIC`, `FIND_PHONE`; `BUTTONS` source 4 = crown. GBC at exact 2× on the AMOLED. New §17: case and mechanical stack. Decisions D-15 to D-21. |
| 1.2 | 2026-11-11 | RAM fixed at 128 MB (two 512 Mbit PSRAMs, D-22); the RAM window becomes `0x8000_0000`–`0x87FF_FFFF`. This fills in the rev 1.0 "PSRAM size TBC", which the freeze rules allow. |
| 1.36 | 2026-12-30 | Main board P131: thickness 0.8 to 1.0 mm, via drills 0.15 to 0.10 mm, copper unchanged (what the board maker can build). The top of the board stays at z 6.05, its underside goes to 5.05; the inner PEEK carrier and pads are 0.2 mm lower. Watch height unchanged. The cell should be 4.6 mm thick at most. |
| 1.35 | 2026-12-29 | Audit against the makers' files. **Touch is the CST820 at 0x15** (rev 1.14; the CHSC6540 at 0x2E of rev 1.34 had no source). **The panel sits a quarter turn anticlockwise in the case** and cannot scan reversed: panel x = 465 − y, panel y = x, for the picture and the touch points. Done in the ESP32's firmware; the FPGA's own pictures (HOME, games, GBC) still need the same turn. FPGA supply capacitors C110 and C112 are 22 µF and C113 is 10 µF, so that the supplies rise slower than Gowin's 15 mV/µs. No interface, register or protocol change. |
| 1.34 | 2026-12-21 | Full audit remediation: RTL (`HAS_A=0` in `misa`, non-cacheable ROM/out-of-range store traps, 64 MiB `RAM_BYTES`, PSRAM `S_FAIL` & runtime read error, `console.sdc` `SHELL.PS.PHY.clk90`), ESP32 firmware (`kut1.overlay` duplicate label & QSPI `split;` fix, GPIO48 `exp-rst-gpios`, `CONFIG_W1_EXT_32K_XTAL`, I2S0 shared BCLK/WS GPIO matrix mux + non-blocking chime, sleep level-IRQ storm fix, CHSC6540 `0x2E` parser, `ASSETS_BLOCKS=512MB`, contiguous save tracking, `TMR_ILIM=400mA`, dual-axis crown wake), A10-R2 case (`13.74 mm`, `M1.6 × 0.35` positive blind crown thread + 316L axle + standard PTFE/bronze bushing, `0.95 mm` bezel lip, `1.65 mm` PCB clamp shelf, `y=±25.10` extended lugs, `0.70 mm` min PEEK floor, ported C-gasket + `sound_cover.step`, aligned Ti+PEEK wire channels, `0.35 mm` `U603`→screen clearance), A10-R2 back-flex (`TAIL_UP=11.6 mm`, `0.75 mm` mic ports, 0 vias in bends/pads, `0.20 mm` power traces), and P129 main PCB (`U105` pin-1/3 fix, `U607` on `BQ_SYS`, `R611` DNP + `R615=36.5k` Left Mono, `R801=390 Ω`, `BQ_SYS` ≤ 85 µF + 2×47 µF `VBAT`, 10 µF 10 V 0603 `C109/C111/C501`, `J601` relocated >26 mm from `U606`, `ESP_ANT` on `B.Cu`, wide power buses, via-hole clearance ≥ 0.125 mm). |
| 1.33 | 2026-12-20 | Pre-audit lockdown: A10 `back.step` deepened `+0.80 mm` (`3.62 mm` back, `13.14 mm` total, `0.95 mm` coil-to-cell gap) for Soberton `SP-1308` speaker + ~250 mm³ back chambers + 3 × Ø0.85 mm side ports + dual PEEK-rim 2.45 GHz antennas (`antenna_arc` + `FXP75` at `(+16.0, -7.4)`, `-25°`); LRA upgraded 4.6× to `VG0625002U` (`w1_haptic_lra0625`); `U107` BOM swapped to pin-identical `TLV75512PDQNR`; `crown_oq` replaces `crown_ibex`; B8 drivers written, PC-tested, and wired into `esp32/src/`; early-boot 10 s WDT + MCUboot confirmation hardened; C5 battery model & A14/A15 docs complete. No interface, register or protocol change. |
| 1.32 | 2026-12-19 | Hardware follows the frozen design: board P127 in the CNC case A10 (D-16, §17); BMM150 at 0x12 (its straps on P127); TMAG5273 (U603) fitted for the turning crown, HALL_INT as its wake interrupt; IMU is the LSM6DSV16X; no push button; D-18 antenna and the speaker TBC; D-19 round Ø35 cell at 4.20 V; D-20 VG0415001W pocket; D-21 one-sided assembly. No interface, register or protocol change. |
| 1.31 | 2026-12-07 | The compass (BMM150) is fitted, and four 47 µF capacitors on VBAT carry the short current peaks the 240 mAh cell is not rated for. The radio uses the donor's own FPC antenna through a spring contact (D-18). The cell is the PL471822GH (240 mAh, D-19): the board's cell keep-out becomes 18 × 24 mm turned 10°, where the user's card lay flat in the case, and the LRA is a 6 × 2.5 mm one on the floor below the button (DRV2605L: rated 27, clamp 39, drive time 14). |
| 1.30 | 2026-12-07 | Case re-measured: the battery is a 4.5 × 18 × 20 mm, 200 mAh LiHV cell (D-19); the main board grows to Ø39 mm for the case's screws; the hall sensor (U603) is not fitted, as the case's button is a 0.8 mm push plunger; the button is a side switch at the plunger, wired to J103. |
| 1.29 | 2026-12-06 | The NAND is a Winbond W25N04KV (512 MB; D-3): NAND_CTRL and the ESP32's driver pair its 128 KB blocks, so the page, block and partition layout is unchanged; bad-block marks at spare bytes 0 and 128 (§9.1); ID `EFh AAh`; `B0h` = `18h`. The case button is on P1_6 only, with a 100 kΩ pull-up; the charger's TS/MR has a 10 kΩ to ground. |
| 1.28 | 2026-12-06 | LCSC stock: the charger is a BQ25180 (6Ah, set over I2C at start-up; INT on P0_4, the button on its TS/MR and on P1_6), so P0_5 and P1_5 are spare. |
| 1.27 | 2026-12-06 | Pre-fab audit: the expander's P1_5 drives the charger's CD (tied low before, which left its I2C off on battery) and P1_6 reads the case button directly. The FPGA core rail is 0.95 V (VDDAM/VDDDM max 1.0 V). |
| 1.26 | 2026-12-05 | First schematic (`hw/watch1`, generated by `hw/watch1/gen/gen_watch1.py`): the expander's P0_6 becomes the fuel gauge's alert, P1_2 the panel supply enable, P1_3 the PPG module's LDO, P1_4 the haptic driver's EN (§7.4). The PPG part is the MAXM86161A (single 3.0–5.5 V supply, 62h confirmed); the MAX30208 answers at 50h once its GPIO0 is the interrupt (51h before). |
| 1.25 | 2026-11-14 | HOME moves to the ESP32 (§1, §11, §13.2): Lite mode is the home screen with the game list, the FPGA is powered only for games, and Mode 1 sits behind `CONFIG_W1_HOME_FPGA`. The game list is read with the NAND's rail raised and the FPGA left unconfigured. No format changes. |
| 1.24 | 2026-11-14 | Console sessions end to end on the ESP32 (§13.2–§13.4): the assets index format (D-8), console saves as `w1save` records in `csave`, BOOT_SELECT's flag 0 made exact, touch as the game's buttons and the exit gesture (D-12); HOME's face lists the games (swipe up) and starts one. |
| 1.23 | 2026-11-14 | GBA fit measured (D-11, `docs/watch1/GBA_FIT.md`): it does not fit the GW5A-25 in logic or block RAM, with or without cuts. |
| 1.22 | 2026-11-14 | The W1 shell for the GBC console (§13.3, §13.5; `docs/watch1/GBC.md`): `fpga/watch/console_top.sv`, a small RV32I controller running the link, ROM loader and saves, the core on its own 33.33 MHz clock; DISP_QSPI gains SCALE2 (2× for the console); GBC window at columns 72–391, rows 88–375; GBC save format. |
| 1.21 | 2026-11-14 | Game Boy Color (§13.5): a GBC core fits the GW5A-25 (measured with MiSTer's core: 47 % LUT4, 19 BSRAM, 48.9 MHz); Mode 2 uses Watch 1's own core instead (`docs/watch1/GBC.md`), whose SM83 CPU passes all 498 000 SingleStepTests; game sound goes to the speaker. |
| 1.20 | 2026-11-14 | Two microphones (§7.5): the case has a microphone hole on each side; both ICS-43434s share `I2S_DIN` as the left and right slots, no extra GPIO. |
| 1.19 | 2026-11-14 | Filling in: the ESP32-S3-PICO-1's GPIO numbers (§7.1, `PCB_PLAN.md`); the FPGA's pins and banks on the MG121 (`fpga/watch/watch.cst`), with the AMOLED's FPGA side at 3.3 V like the ESP32's; the power plan (`POWER_PLAN.md`). |
| 1.18 | 2026-11-13 | Additive, for the phone (Gadgetbridge): new `NOTIFY_DELETE` (0x26). An incoming call is a `NOTIFICATION` of kind 2 with id `0xFFFF_FFFE`. `MUSIC` (E→F) `state` is 0 stopped, 1 playing, 2 paused. `WEATHER.condition` is the OpenWeatherMap code Gadgetbridge sends. `LOG` reaches the phone as Gadgetbridge `info` lines. `HAPTIC.repeat` 255 plays until stopped by repeat 254. §8 steps 3 and 5 and D-5 filled in from Gowin's UG704 (`T_INIT` 60 ms, the SSPI instruction sequence). Custom read-only CSR `0xFC0` is the platform ID on both cores; every boot ROM and Zephyr's start-up check it (additive: it trapped before). |
| 1.17 | 2026-11-13 | Filling in, no format change: §8 step 5 reads the whole bitstream into the ESP32's PSRAM before SSPI (the NAND shares the bus); §10.3 says how `HELLO` resets a session; `TOUCH_EVENT` coordinates are pixels / 2. |
| 1.16 | 2026-11-13 | DISP_QSPI register map (§5.6): the `HOME` image's framebuffer streamer, GFX's panel protocol and registers plus FB_ADDR / FB_STRIDE. Bus grant registered (§3.2). |
| 1.15 | 2026-11-13 | Three image kinds (§13.1, D-23): `HOME` = CPU with DOT4 and a framebuffer display streamer (DISP_QSPI window, spec TBC), no GFX; new `GAME` = CPU with the GFX engine; console images unchanged. |
| 1.14 | 2026-11-13 | From the display maker's CO5300 datasheet, CST820 datasheet and QSPI diagram: QSPI clock at most 50 MHz (D-7 revised: no 65 MHz), windows with even starts and sizes (§5.7, enforced by the driver), fixed 60 Hz refresh, idle mode for the always-on face; CST820 at 0x15 confirmed with its report format (§7.4); FPC pin map in §17. |
| 1.13 | 2026-11-13 | ISA gains **Xw1ai** `DOT4` (custom-0, funct3 `100`, §18.1): int8 dot product of the four byte lanes. Additive: the encoding was illegal before. |
| 1.12 | 2026-11-13 | Audio (§7.5): speaker amplifier and microphone on the ESP32-S3's I2S bus, using the case's grille and microphone hole; the four spare ESP32 pins become the audio bus (§7.1), `AMP_EN` on expander P1_1; `QI_PRESENT` renamed `CHG_PRESENT` (charging through the case's pins). |
| 1.11 | 2026-11-13 | NAND_CTRL register map (§5.4, was TBC); NAND part decided: XTX XT26G08D, 4096 + 256-byte pages and 256 KB blocks (§9.1, D-3); the spare bytes are at NAND_CTRL + `0x100` because a 4 KB page fills NAND_BUF. |
| 1.10 | 2026-11-13 | Additive: GFX `PANEL_OFS` at `0x02C` (§5.7, was reserved). Display module confirmed from the maker's datasheet (§17): TOH143XRT-01CG2, 40.48 × 41 × 1.58 mm with cover glass, TE on FPC pin 21 (D-14), touch CST820 replacing FT3168 (§7.4), column offset 6, maker's QSPI init sequence. |
| 1.9 | 2026-11-12 | Parts check (`docs/watch1/PARTS_CHECK.md`): case → Parnis 46 mm for the ST3600/6497 (D-16, pending measurements), since the 39.2 mm bare display panel does not fit the Tandorio's 38.4 mm seat; battery → off-the-shelf round Ø35 × 3.2 mm, ≈305 mAh, LRA moved to the back layer (D-19); heart rate, SpO2 and skin temperature back in (`BIOMETRICS` sent again); IMU → ST LSM6DSO at 0x6B. Stack 8.9 mm. |
| 1.8 | 2026-11-12 | Watch 1 revision 1 scope: RAM 64 MB (one PSRAM, D-22); barometer dropped, weather from the phone (D-17 resolved); heart rate, SpO2 and skin temperature (MAXM86161, MAX30208, back flex) dropped, steps stay on the BMI270; compass optional; off-the-shelf 20 × 25 mm battery, about half the capacity (D-19); navigation through Gadgetbridge (D-9). NAND stays 1 GB. `BIOMETRICS` and the pressure fields of `ENVIRONMENT` stay in the frozen link protocol but are not sent. |
| 1.7 | 2026-11-12 | Power, additive: GFX CTRL bit 7 SKIP (§5.7) sends a frame only when the picture changed; the CPU waits in WFI until an enabled interrupt is pending (§2) instead of running it as a no-op. |
| 1.6 | 2026-11-12 | DISP_DMA (§5.3) is a SoC build option: present with the sandbox's GC9A01 panel, left out of builds without it (its window then returns `ERR`). New §5.7 GFX: line-compositing tile / sprite engine with the AMOLED QSPI output (2 tile layers, 64 sprites, 16 × 16 tiles, 4-bit colour, 16 palettes, TE sync, windows, VRAM DMA); GFX_VRAM populated 8 KB; PLIC source 5 defined. DISP_QSPI (§5.6) folded into GFX; its window stays reserved. |
| 1.5 | 2026-11-12 | BOOT_ROM populated size 12 KB (window unchanged, the top 4 KB returns `ERR`): frees two BSRAMs for the TCMs. ITCM and DTCM populated at 8 KB each (their sizes were already RTL parameters; the rest of each 16 KB window returns `ERR`). |
| 1.4 | 2026-11-12 | ISA (D-2) gains **Xw1game** v1.0: `PADD16`, `PSUB16`, `PMUL16_SHR`, `DIST_APPROX` on custom-0, new §18. Additive: no existing encoding changes meaning. |
| 1.3 | 2026-11-11 | Sandbox moves to the **Tang Primer 25K** (GW5A-25, the watch's FPGA) with a 32 MB SDRAM module; §15 rewritten. Memory system design in `MEMORY_SYSTEM.md`. |
