# The watch's RAM: Octal DDR PSRAM controller

Status (2026-11-13): `rtl/soc/psram_ctrl.sv` with its DDR PHY
(`rtl/soc/psram_phy.sv`) passes its unit test and runs the SoC self-test and
CoreMark in simulation against a model written from the datasheet:
**2.90 CoreMark/MHz from PSRAM, against 3.13 from the devkit's SDRAM**. With
the open-source flow it places and routes at 92.7–101.9 MHz on the GW5A-25
(75 MHz needed), with its DDR outputs in the I/O logic and a PLL for the
second clock. Nothing has run on a real PSRAM yet: the Primer 25K has none,
and the watch board doesn't exist yet.

**This concerns the watch board only.** The devkit uses its SDRAM module,
and that path is unchanged.

## The part

Contract D-22: one 512 Mbit (64 MB) x8 Octal DDR PSRAM, AP Memory
APS512XXN class. The controller follows the APS256XXN-OBx9 datasheet (rev
1.2, January 2025); the 512 Mbit part is two of these dies in one package and
uses the same protocol. What the controller relies on:

| Item | Datasheet | Used |
|---|---|---|
| Instruction | 1 byte, latched on the 1st CK rising edge | held for clock 1 |
| Address | 4 bytes, CK edges 3–6 (clocks 2–3) | byte address, even |
| Commands | 20h linear burst read, A0h linear burst write, C0h mode register write, FFh Global Reset | these four |
| Read latency | MR0[4:2]: 4 clocks up to 109 MHz (variable: up to 2 × LC on a refresh) | LC 4, variable |
| Write latency | MR4[7:5]: 4 clocks up to 109 MHz | WLC 4 |
| Refresh | MR4[4:3]: 4x always (default), or 1x when the temperature allows | 1x when allowed: fewer collisions, less standby current |
| Read data | edge-aligned with DQS; DQS high with byte 0 | DQS finds byte 0 |
| Write mask | DQS/DM high masks the byte | word writes with byte enables |
| Page | 2 KB; linear bursts wrap inside it | bursts split at page ends |
| tCEM | CE# low at most 4 µs | longest access well under 1 µs |
| tCPH | CE# high at least 15 ns | 2 cycles (26.7 ns) |
| Power-up | 150 µs, then Global Reset and 2 µs | `INIT_US`, then FFh |

## How it works

**Full-speed DDR pins.** CK runs at the system clock (75 MHz), and every
cycle carries two bytes, so a cache line of 32 bytes takes 16 cycles on the
bus.
- **Outputs:** CE#, DQ0–7 and DQS/DM leave through Gowin ODDR registers in
  the I/O logic. The cycle's first byte goes out in the clock's high half,
  the second in the low half.
- **CK:** an ODDR on a second PLL output, the same 75 MHz shifted by 90°. The
  VCO runs at 900 MHz, so output 1 starts 3 of the 12 VCO periods late. CK
  therefore rises in the middle of the first byte and falls in the middle of
  the second.
- **Inputs:** every DQ and DQS pin is sampled four times a cycle (0°, 90°,
  180° and 270°) by flip-flops on the two clocks, and all four go to the main
  clock. A read byte lasts half a cycle (6.7 ns), so one of the two sample
  pairs, (0°, 180°) or (90°, 270°), always sits at least a quarter of a byte
  (1.7 ns) inside the data window. That holds wherever the PSRAM's 2–6.5 ns
  clock-to-data delay and the board put the window.

The open-source flow only sets the GW5A PLL's phases statically, so a
calibration that slides a clock's phase is not available. The four-phase
sampling gets the same result with ordinary logic. The pin cost is 11:
CE#, CK, DQ0–7 and DQS.

**Reads find their own data.** The PSRAM drives DQS low after the address,
then raises it with byte 0 once its latency is over. That latency is LC
clocks, or up to twice that when an internal refresh gets in the way. The
controller samples DQS together with DQ and counts bytes from the first DQS
high, so refresh pushouts need no special case. A read that never sees DQS
within its limit ends with a bus ERR rather than wrong data.

**Calibration.** At power-up the controller writes four words to the top 64
bytes of the PSRAM and reads them back with each sample pair. Each read must
come back right, and DQS must alternate correctly. It keeps `CAP_PREF`
(90°/270°) if that works, otherwise the other pair. `cal_ok` reports which
pairs passed.

**Bus.** It has the same Wishbone port as `sdram_ctrl`, so the SoC takes
either one: `-DW1_RAM_PSRAM` builds the SoC with the PSRAM.
- Burst reads (the caches' line fills) fetch up to 8 words, continuing in a
  new access at a 2 KB page end.
- Writes are single posted words with byte masks.
- Addresses at or above 64 MB answer ERR, as contract §4 requires.

## Results (simulation)

`make psram_test`:

| Test | Result |
|---|---|
| Unit test (`tb/psram_tb.sv`) | 689 words checked: reads, 8-word bursts (some ended early, one across a page), masked writes, ERR above 64 MB. 0 errors, 0 protocol errors in the model |
| Read delay sweep | the PSRAM's output delay over two whole byte times, with refresh pushouts off, on every 3rd read and on every read |
| Calibration | with 40 % and 50 % of every byte unusable, calibration picks the working pair at every delay, and all 39 runs pass |
| SoC self-test from PSRAM | PASS |
| CoreMark from PSRAM | correct (CRCs), **2.90 CoreMark/MHz** (2.89 with a refresh collision on every 3rd read); the same build from SDRAM gets 3.13 |

The model (`tb/aps_psram_model.sv`) decodes the four commands plus 00h/80h
and register reads. It applies the mode register latencies and the page wrap.
It counts protocol errors: an unknown command, an odd address, a command too
soon after reset, or both sides driving DQ.

## What it costs

The first version ran CK at half the system clock, one byte per cycle, and
lost 25 % on CoreMark (2.36 per MHz). This one moves two bytes per cycle and
is within 7 % of the SDRAM. A line fill takes about 28 cycles against the
SDRAM's 22. What remains is the PSRAM's own access cost: one clock of
instruction, two of address and four of latency before the first byte, and
none of that can be removed. Refresh collisions hardly matter: with none,
CoreMark gets 2.90 per MHz; with one on every third read, 2.89.

## What the devkit can prove before the watch board

The Primer 25K has no PSRAM, but it can confirm what the simulation can't:
that the GW5A's ODDRs and the PLL's 90° output behave on silicon as the
open-source flow configures them. A loopback test can do this: drive a known
DDR pattern out of one PMOD pin, wire it to another, and read it back with
the four-phase sampler. It isn't written yet.

## On the watch board

- The PSRAM is a 1.8 V part, so its FPGA bank runs at 1.8 V.
- CK, DQ and DQS need short, matched traces. Calibration absorbs a constant
  delay, but not skew between the bits.
- The calibration result (`cal_ok`) should go into a SYSCTL register so
  bring-up can read it.

## Files

| File | What |
|---|---|
| `rtl/soc/psram_ctrl.sv` | the controller |
| `rtl/soc/psram_phy.sv` | DDR outputs (ODDR), four-phase input sampling |
| `tb/aps_psram_model.sv` | the PSRAM model |
| `tb/psram_tb.sv` | unit test |
| `fpga/primer25k/psram_timing_top.sv`, `psram_timing.cst` | `make psram_timing`: PLL with the 90° output, IOBUFs, place and route on the GW5A-25 |
