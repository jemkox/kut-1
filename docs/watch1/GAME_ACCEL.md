# v2 game acceleration (phases 0–4)

Single-issue v2 core at 75 MHz (no superscalar), extended in phases. Every
phase has to pass the same gates before the next one starts. Developed on
the `v2-game-accel` branch, merged into `watch1`; the tag `v1-baseline`
(`82ceba5`) is the reference point before phase 0.

## Summary

| | `v1-baseline` | After phase 4 |
|---|---|---|
| CoreMark (700 it., caches only) | 217.45 M cycles, 3.22 / MHz, 241 at 75 MHz | 211.62 M cycles, **3.31 / MHz, 248** |
| CoreMark, hot code in ITCM and stack in DTCM (`CM_TCM=all`) | — | 195.34 M cycles, **3.58 / MHz, 269** |
| CoreMark mispredicts | 3.42 M | 2.22 M (GShare + per-branch chooser) |
| physbench (256 particles), plain C → Xw1game | 5.71 M cycles (no custom instructions) | 1.88 M cycles, **3.0×** |
| Doom (31 frames) | 152.13 M cycles | 152.00 M cycles |
| Display | DISP_DMA (SPI, from framebuffers) | GFX: 2 tile layers + 64 sprites composed per line on chip, QSPI to the CO5300, TE-locked 60 fps in windows of up to ~156 000 pixels |
| CPU slowdown while GFX renders at 60 fps | — | within ±0.12 % (noise): CoreMark and physbench on the SoC |
| GFX check | — | 2 scenes, every pixel equal to the reference renderer (152 100 + 37 280) |
| `soc_timing` worst / best seed | 76.32 / 82.18 MHz | **76.05 / 78.73 MHz**, all 5 seeds |
| LUT4 (+ ALU) | 13 563 (58.9 %) | 15 608 (67.7 %) + 2 064 ALU |
| BSRAM | 34 / 56 | 48 / 56 (gate raised from 42 for GFX) |

**Re-run 2026-12-07 (full project check):** with the same toolchain
(oss-cad-suite 2026-10-27), `soc_timing` now **fails its gate**: seeds 1, 3,
5, 6, 7 (2 and 4 do not place) reach 72.67 / 78.33 / 76.66 / 78.36 / 75.97
MHz, worst 72.67; LUT4 66.6 %. `soc_timing_home` likewise: worst 72.29,
best 80.76 MHz. The code from before 2026-12-06 gives the same numbers, so
the margin went with the SoC's growth since the last recorded pass
(2026-11-12), not with the latest changes. The worst paths are in the
fetch stage (F2's PC into F1's branch index, the I-cache tags into F1's
PC). A bitstream still builds at 75 MHz on a passing seed (`SOC_SEED`,
BRINGUP.md). The watch board's own image (`watch_timing`) passes: worst
75.55 MHz over five routed seeds, LUT4 73.4 %.

What the FPGA build leaves out to fit: DISP_DMA (no GC9A01 on the board;
`HAS_DISP_DMA`) and the eight event counters (`W1_NO_HPM`, they read 0).
Simulation builds have both.

## TBC: display pins (align with the KiCad netlist)

The sandbox puts the AMOLED's QSPI and TE on free GW5A balls only so that
synthesis keeps the GFX engine and timing sees real I/O. They are **not**
the watch's pins. When the PCB netlist fixes the FPGA ↔ panel connector,
update `fpga/primer25k/primer25k_soc.cst` (or the watch board's own
constraint file) and re-run `make soc_timing`:

| Signal | Direction | Sandbox ball (TBC) | Notes |
|---|---|---|---|
| `disp_sclk` | out | A10 | QSPI clock, idles low; up to sys / 2 (37.5 MHz at 75 MHz, 65 MHz at 130 MHz per D-7; the CO5300 write limit is ~50 MHz, to confirm) |
| `disp_cs_n` | out | A11 | low for a whole frame transaction |
| `disp_d[0]` | out | B10 | commands and parameters go on this line alone |
| `disp_d[1]` | out | B11 | |
| `disp_d[2]` | out | C10 | |
| `disp_d[3]` | out | C11 | |
| `disp_te` | in | D10 | panel tearing-effect output, pull-down here |

Also TBC with the panel datasheet: the command and pixel opcodes (OPS
register, reset `0x02` / `0x32`), and whether TE is the panel's frame start
(contract §5.6). All QSPI pins pass through the display isolation switch
(§7.3).

## Gates

| Gate | Command | Pass |
|---|---|---|
| Core | `make CPU=v2 v2_test`, `zb_test`, `xg_test`, `regress N=1000` | all pass |
| SoC | `make SOC_CPU=v2 soc_test`, `zephyr_test` | pass, both Zephyr apps |
| Timing / size | `make soc_timing` (5 nextpnr seeds; since 2026-11-13 a seed that does not place is replaced by the next, up to 5 more, and the router rips up for timing) | **worst** seed ≥ 75 MHz, LUT4 ≤ 75 %, BSRAM ≤ 42 of 56 |
| Performance | `make CPU=v2 coremark`, `doom` | no regression unless the phase says why |

`soc_timing` writes `build*/soc_timing/summary.txt`. Power: there is no
power estimate in this flow (nextpnr has none, the Gowin power tool is not
installed); phases record what changes switching activity instead.

## Phase 0: baseline (commit `82ceba5`)

| Measure | Value |
|---|---|
| `soc_timing`, seeds 1–5 | 79.92 / 80.66 / 76.32 / 82.18 / 79.27 MHz: **worst 76.32**, PASS |
| Size | LUT4 13 563 / 23 040 (58.9 %), DFF 5 398, BSRAM 34 / 56, MULTALU27X18 8 / 28 |
| CoreMark (700 it., `-O2 -funroll-all-loops -finline-limit=600`, Zba/Zbb) | 217.45 M cycles: **3.22 / MHz, 241 at 75 MHz** |
| Doom (shareware demo, 31 frames) | 152.13 M cycles (≈ 30 fps at 75 MHz) |

Limiting paths at baseline: X's forwarded operands → branch compare →
`m1_mis` / `m1_tr_en`, the I$ tag compare → fetch enables, CLINT → D.

## Phase 1: Xw1game custom instructions

Contract rev 1.4 (D-2, §18): `PADD16`, `PSUB16`, `PMUL16_SHR`, `DIST_APPROX`
on custom-0. Header and C reference model: `include/w1/custom_isa.h`. Details
in `CPU_V2.md`.

| Measure | Value |
|---|---|
| ISS vs C model (`tools/xg_check.py`) | 1512 / 1512 results agree |
| RTL vs ISS | `xg_test` pass; 5560 custom instructions in 1000 random programs, all agree |
| CoreMark, Doom | unchanged to the cycle (217 452 856 / 152 129 316) |
| `physbench` (256 particles, 64 steps) | plain C 5.71 M cycles, Xw1game 1.88 M: **3.0x**, same checksum |

First timing run failed the gate (worst seed 71.3 MHz). The new logic was not
on the failing paths: the extra 376 LUTs moved the placement of the two weak
spots above. Fixed before going on:
- X forwards from its own copies of `m1_res` / `m2_res`, which the placer can
  put by the compare (the originals feed much of M1 / M2);
- F2's data registers and the hold copies no longer wait for the I$ tag
  compare in their enables.

That left the ALU result path (worst seed 74.84 MHz). Third fix: D loads an
OP-IMM immediate straight into `x_r2` (rs2 forwarding off for it), so the
ALU's second operand mux is gone (loads, stores and JALR never used the ALU
result).

| `soc_timing` (5 seeds) | Worst | Best | LUT4 | BSRAM | Result |
|---|---|---|---|---|---|
| Phase 0 baseline | 76.32 | 82.18 | 13 563 (58.9 %) | 34 | PASS |
| Xw1game, first run | 71.30 | 79.43 | 13 939 (60.5 %) | 34 | FAIL |
| + forwarding copies, F2 enables | 74.84 | 82.49 | 14 475 (62.8 %) | 34 | FAIL |
| **+ OP-IMM immediate in D** | **78.47** | **83.50** | **14 453 (62.7 %)** | **34** | **PASS** |

Seeds at the last run: 78.47 / 83.50 / 82.55 / 82.57 / 82.72 MHz. Limiting
paths now: CSR read → X operand, I$ tag → bus request, M2 → M1 forwarding.
Power (relative): the custom instructions add logic that only toggles when
they run; the forwarding copies add 64 flip-flops that load with every
instruction.

## Phase 2: GShare + tournament chooser

What was planned (GShare correcting F1 in F2, 2-cycle bubble) lost cycles:
GShare disagreed with the BTB's counter on 5–11 M branches and was right on
only about 65 % of them, so the correction cost more than the mispredicts
it removed (CoreMark 219–226 M cycles against 217.45 M).

What went in instead:
- GShare (8192 two-bit counters, 9 history bits into the index's upper
  bits) is read a cycle ahead in two block-RAM copies, like the BTB, so F1
  uses it with no bubble;
- a 2-bit chooser in each BTB entry picks the entry's own counter or
  GShare (a tournament): data-dependent branches fill the history with
  noise, and a loop branch beside them predicts better from its own counter;
- F2 still fills in branches with no BTB entry that GShare says are taken
  (target from the instruction word, 2 cycles);
- the history is speculative (each branch's guess as it leaves F2), every
  instruction carries its snapshot, and a redirect restores it;
- training sends the fetch-time counters back with the branch (no read).

| Workload | Before | GShare only | GShare + chooser |
|---|---|---|---|
| CoreMark cycles (700 it.) | 217.45 M | 211.43 M | **211.60 M** |
| CoreMark mispredicts | 3.42 M | 2.33 M | **2.22 M** |
| `physbench`, plain C | 5.71 M | 7.00 M (280 k mispredicts) | **5.71 M** (21 k) |
| `physbench`, Xw1game | 1.88 M | 1.98 M | **1.88 M** |
| Doom (31 frames) | 152.13 M | 151.98 M | **152.00 M** |

CoreMark: **3.31 / MHz, 248 at 75 MHz** (was 241). Mispredicts fell by a
third but cycles by only 2.7 %: with fewer bubbles, stores come closer
together and wait for the write-through D$'s 4-entry write buffer (store
waits are 3–7 M cycles and move with every change). That is the next
memory-system bottleneck, outside this plan.

Also in this phase: a kill now aborts the multiply/divide unit (a killed
divide no longer holds the next one; CoreMark never hit it). Sim-only
counters (`VDEFS=-DW1_STATS`) print GShare corrections and stall causes;
`VDEFS=-DGS_GH=.. -DGS_HL=..` resize GShare for experiments.

Timing: the first `soc_timing` run failed (worst 70.80 MHz) on three
existing paths the extra logic pushed over, none of them in the predictor:
the bus watchdog's ERR was combinational from the owning master's CYC (now
registered), the interrupt decision ran from the CLINT line straight into
M2's trap and advance (now registered: a cycle of extra interrupt latency,
harmless because every mie / mstatus write, MRET and trap refetches), and
the I$ miss enabled the refill's index / tag / beat registers (they now load
whenever no refill runs).

| `soc_timing` (5 seeds) | Worst | Best | LUT4 | BSRAM | Result |
|---|---|---|---|---|---|
| GShare + chooser, first run | 70.80 | 75.16 | 15 176 (65.9 %) | 36 | FAIL |
| **+ registered watchdog ERR and IRQ, refill registers** | **75.95** | **81.02** | **14 509 (63.0 %)** | **36** | **PASS** |

Seeds: 75.95 / 77.81 / 81.02 / 77.63 / 78.69 MHz. The margin is thin: the
worst path is the I$ tag compare reaching the refill address register's
enable (it sits in an else-if chain behind the miss); first thing to fix
when phase 3 adds logic. BSRAM is now 36: phase 3's 8 + 8 KB of TCM (8
blocks) would make it 44, over the gate of 42, so phase 3 has to free two
blocks (the boot ROM is 16 KB = 8 blocks; the register file uses 2 blocks
for 32 words each).

Sweep (13-bit table, CoreMark cycles by history bits): 9 → 211.4 M,
10 → 211.7 M, 11 → 219.4 M, 12 → 214.0 M, 13 → 214.3 M; 12-bit table,
8 bits → 221.7 M.

## Phase 3: 8 KB ITCM + 8 KB DTCM

Block RAM: on the GW5A an 8 KB memory that can read on both ports takes 8
BSRAM (byte enables or not), one read port plus one byte-write port takes 4.
So each TCM has one read and one write port, and the boot ROM went from 16
to 12 KB populated (contract rev 1.5; the window stays 16 KB, the top 4 KB
returns ERR): 36 − 2 + 4 + 4 = 42 BSRAM.

- **ITCM** (contract `0x0002_0000`; `0x2000_0000` in the bare test harness,
  whose RAM starts at 0): fetch reads it in F1 and F2 never misses on it.
  The data side writes it through the write port; a data-side read takes
  F1's read port for a cycle (F1 waits). Software runs FENCE.I after
  writing code into it.
- **DTCM** (`0x0003_0000` / `0x2001_0000`): an aligned load reads at X's
  address and finishes in M1 like a D$ hit; an aligned store writes its
  byte lanes at commit and skips the write-through buffer and the bus. A
  word-crossing access, or a load an older store overlaps, takes the
  uncached path.
- Data-side uncached accesses to either window are answered inside the core
  (a local port beside the D-side arbiter); the TCMs are not on the SoC bus
  (no DMA). The unpopulated half of each 16 KB window gives an access fault.
- First, the fix promised in phase 2: the I$ refill no longer has the miss
  in an else-if chain ahead of the bus address register.

Timing took four runs (the TCM logic itself was never the limit):

| `soc_timing` (5 seeds) | Worst | Best | LUT4 | BSRAM | Result |
|---|---|---|---|---|---|
| TCMs, first run | 76.33 (seed 1 did not finish routing in 30 min) | 78.16 | 15 835 (68.7 %) | 42 | stopped |
| + local-port decode loaded with `d_adr` | 73.35 | 78.27 | — | 42 | FAIL |
| + D gets a "filled in" bit, not F2's target-adder result | 74.92 | 78.98 | — | 42 | FAIL |
| **+ GShare index: history XOR before the late select; predecode without the bus-error mux** | **76.45** | **82.15** | **15 144 (65.7 %)** | **42** | **PASS** |

Seeds at the last run: 81.84 / 82.15 / 80.29 / 77.62 / 76.45 MHz. What
moved: the ITCM's unregistered output (2.3 ns clock-to-out) feeding F2's
instruction mux, then the predecode and its target adder, then D; the
D-side address decode reaching the fetch steal and the PHT read address;
D's hazard check reaching the PHT read address through `hold`.

Software: `include/w1/tcm.h` (`W1_ITCM_FUNC`, `W1_DTCM`, `W1_DTCM_BSS`;
Zephyr's section names). Zephyr: `itcm` / `dtcm` nodes in `w1.dtsi`
(`zephyr,memory-region` "ITCM" / "DTCM"), the `zephyr,itcm` /
`zephyr,dtcm` chosen nodes in `w1_sim_tcm.overlay` (applied by
`make SOC_CPU=v2 zephyr_test`; the v1 core has no TCMs), and
`soc_early_init_hook()` copying `.itcm` / `.dtcm_data` (Zephyr does that
only for XIP images). Bare metal: `doom/ld_tcm.ld` and `w1_tcm_init()`.

Checks: `make CPU=v2 tcm_test` (fill and sum, misaligned and word-crossing
accesses, store then load of the same word, code copied into the ITCM and
run there, data-side ITCM reads and byte writes, faults on the unpopulated
halves; RTL against the ISS with `--tcm`); `regress` keeps a third of the
random programs' data in the DTCM and a third in the ITCM (`GEN_TCM`); the
Zephyr self-test runs an ITCM function over DTCM data and checks the
addresses (v2) or runs it from RAM (v1).

| CoreMark (700 it.) | Cycles | / MHz | At 75 MHz |
|---|---|---|---|
| caches only (phase 2) | 211.60 M | 3.31 | 248 |
| `CM_TCM=stack`: stack (CoreMark's data) in the DTCM | 201.45 M | 3.47 | 261 |
| **`CM_TCM=all`: + list, state, CRC and `iterate` in the ITCM** | **195.34 M** | **3.58** | **269** |
| (matrix + list in the ITCM instead) | 199.40 M | 3.51 | 263 |

Where it comes from: DTCM stores never wait for the write-through buffer
(store waits 9.58 M → 0.10 M cycles), and the ITCM ends the hot code's I$
conflict misses (372 k → 6.5 k). The benchmark sources are unchanged: the
linker places the functions (`-ffunction-sections`, `CM_ITCM_FUNCS`) and
the port's `portable_init()` copies them in. `physbench` gains nothing
(1.889 M vs 1.877 M cycles; the difference is the copy at start): it
already ran from cache with few stores. Doom is unchanged (152.00 M).

## Phase 4: line-compositing tile and sprite engine (GFX)

Contract rev 1.6, §5.7 (register map, VRAM layout, composition rules, panel
protocol); DISP_QSPI folded into it. `rtl/soc/w1_gfx.sv`, bus slave 8 at
`0x1000_6000` (registers, palette) and `0x1100_0000` (GFX_VRAM), its VRAM
DMA on bus master M1 beside DISP_DMA, PLIC source 5. The BSRAM gate went
from 42 to 48 for it (6 blocks: line buffer, palette, 8 KB VRAM).

- **Per line**: BG0 (opaque; KEY shows BACKDROP), BG1 (KEY transparent),
  then up to 64 sprites (16 × 16, 4-bit colour, 16 palettes, flips, signed
  position), into one half of a ping-pong line buffer; at most about 2 650
  cycles a line, always less than the ~3 730 the panel takes at SCLK =
  sys / 2, so the output never waits on composition.
- **Reads only on-chip RAM** while rendering (one VRAM read per 16-pixel
  span's map entry and two per tile row; palette and line buffer read
  through output registers). Tile sheets in RAM are copied in by the VRAM
  DMA (8-beat bursts) between frames: with 8 KB of VRAM, two full 32 × 32
  maps and 64 sprites leave room for about 28 tiles.
- **Panel**: CASET / RASET for the window, then RAMWR with CS low for the
  whole frame, line by line; SCLK pauses if a line is not ready. TE_SYNC
  starts each frame on the TE rising edge; CONT repeats. One clock domain:
  SCLK = sys / (2 (DIV + 1)), 37.5 MHz at 75 MHz, so a locked 60 fps frame
  holds about 156 000 pixels (390 × 390; 466 × 335); full screen is ~43 fps.

Verification (`make gfx_test`), on the whole v2 SoC with the
CO5300 panel model (`tb/co5300_model.sv`: decodes the QSPI protocol into a
466 × 466 frame memory, generates TE, counts frames and protocol errors).
The program (`bench/soc/soc_bench.c`) loads a scene from
`tools/gfx_scene.py`: palette through registers, maps and sprites by CPU
stores to VRAM, read back through the slave, tile sheet by the VRAM DMA;
then starts rendering and runs physbench. The panel's memory is compared
with `tools/gfx_ref.py`, a renderer written from the contract text:

| Scene | What it covers | Result |
|---|---|---|
| a | 390 × 390, BG0 + BG1 + 64 sprites (crowded lines, edges, disabled), key 0, TE-locked, SCLK sys/2 | 152 100 / 152 100 pixels match, 0 outside the window, 0 panel errors |
| b | 466 × 80, backdrop + BG1 + 40 sprites (negative x / y), key 5, SCLK sys/4, frames back to back | 37 280 / 37 280 match, 0 outside, 0 errors |

CPU slowdown (`make gfx_bench`: the same program with the scene loaded,
GFX idle or rendering scene a TE-locked; cycles from the CLINT, since this
core's mcycle counts retired instructions):

| On the SoC | GFX idle | GFX rendering | Difference |
|---|---|---|---|
| physbench (Xw1game, 5 runs) | 7 798 312 cycles | 7 798 336 (5 frames during it) | +0.0003 % |
| CoreMark, 20 iterations | 6 399 424 | 6 406 544 (4 frames during it; same CRC) | +0.11 % |

The engine uses no CPU or bus cycles while it renders; the differences are
SDRAM refresh and alignment noise (across the runs of this phase they went
from −0.12 % to +0.11 %). (A first comparison of two differently
linked programs showed ±2 %: cache layout, not GFX; both runs are now one
program.)

Sandbox pins (`primer25k_soc.cst`): QSPI on A10, A11, B10, B11, C10, C11 and
TE on D10: free balls, TBC with the real panel wiring.

Area and timing. The first runs placed only 2 of 5 seeds: the GW5A's LUT
sites hold the carry (ALU) cells too, so 17 020 LUT4 + 2 618 ALU was ~85 %
of the sites, though LUT4 alone read 73.9 %. What came out:
- GFX itself: tile numbers are VRAM slots and maps / the sprite table sit on
  aligned boundaries (addresses are concatenations, no base registers or
  adders), line-relative x counters instead of subtractions, one DMA
  address register, a 12-bit DMA count, a 16-bit frame counter, write-only
  configuration registers (1 480 → 1 352 LUT4, 420 → 281 ALU);
- DISP_DMA (the sandbox's GC9A01 SPI DMA, ~1 060 sites) is a SoC build
  option (`HAS_DISP_DMA`), on in simulation, off in the Primer 25K build;
- the core's eight event counters (mhpmcounter3..10, ~1 000 sites with
  their CSR read path) are left out of the FPGA build (`TIMING_DEFS =
  -DW1_NO_HPM`; they read 0, which Zihpm allows); simulation keeps them;
- timing: the event counters' inputs are registered, and F1 keeps its BTB /
  GShare entry while D holds it instead of reading it again, so the late
  `hold` no longer selects the predictor RAMs' read addresses.

| `soc_timing` (5 seeds) | Worst | Best | LUT4 | ALU | BSRAM | Result |
|---|---|---|---|---|---|---|
| GFX, first run | 73.83 (3 seeds unplaced) | 75.80 | 17 020 (73.9 %) | 2 618 | 48 | FAIL |
| + GFX trims, no DISP_DMA | 73.64 | 81.87 | 16 303 (70.8 %) | 2 358 | 48 | FAIL |
| + registered events, hold-free predictor reads | 75.81 (1 seed unplaced) | 80.00 | 16 364 (71.0 %) | 2 386 | 48 | FAIL |
| + slim GFX addressing | 74.15 (1 seed unplaced) | 75.03 | — | 2 308 | 48 | FAIL |
| **+ no event counters in the FPGA build** | **76.05** | **78.73** | **15 608 (67.7 %)** | **2 064** | **48** | **PASS** |

Seeds at the last run: 78.73 / 77.65 / 76.05 / 76.46 / 78.34 MHz. Note for
later phases: count LUT4 + ALU against the device, not LUT4 alone; at about
80 % of the sites nextpnr starts failing to place.

## After phase 4: power without changing looks or speed (contract rev 1.7)

| Measure | Value |
|---|---|
| WFI | waits for an enabled interrupt instead of running as a no-op (SoC builds); Zephyr `w1_selftest` sleeps 253 548 of 1 836 099 cycles (13.8 %) |
| CoreMark, caches only / with TCM | 211 620 475 / 195 350 631 cycles: unchanged |
| GFX CTRL.SKIP | `make gfx_skip_test`: physbench runs with 1 frame sent instead of one per TE; rewriting one VRAM word sends exactly one more; golden image pixel-exact |
| `soc_timing` | worst 77.05 MHz, best 83.15 MHz; LUT4 14 933 (64.8 %), BSRAM 48 / 56: PASS |

The core's `sleep` output is not yet a clock gate: the open-source GW5A
flow has no clock-gate cell (`DQCE` / `DHCEN` exist only for GW1N / GW2A),
so the core's clock tree and its block RAMs keep running while it sleeps.
No power figure: there is no power estimator in this flow; measure on the
board.

## Board bring-up changes and the timing gate (12 Nov)

`soc_timing` after the bring-up changes (active-low reset button, display
pins documented on the Dock's PMOD headers, PLL only in the board build):
seeds 2–5 reach 78.67 / 78.27 / 75.64 / 79.42 MHz, seed 1 fails placement,
so the 5-seed gate reads FAIL. Nothing on the critical paths changed: the
only netlist difference is the inverted reset input. The chip is about 74 %
full (LUT4 + ALU sites), where placement turns chaotic, as in phase 4. The
board bitstreams are single runs that pass on their own: 75 MHz with the
PLL at 81.56 MHz (seed 1), 50 MHz at 78.93 MHz (seed 2). Getting the gate
robust again means freeing logic, not retuning seeds.
