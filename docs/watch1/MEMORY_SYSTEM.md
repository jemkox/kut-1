# Watch 1 memory system

Replaces `cache32_fpga.sv`, the iCE40 demo memory (a small on-chip RAM with
the program built in), with real caches, the contract's Wishbone bus and
external RAM. Status: M-A done (`MEM=wb`, see "Results"); M-B to M-E open.

## Goals

1. **Same CPU-facing interface as `cache32`** — `pc_if` / `fetch_insn` /
   `fetch_ready` and `idex_*` / `ea` / `sd_raw` / `ssz` / `ld_raw` /
   `mem_ready` — so `top_pipe` does not change and the whole existing test
   suite (RISCOF, Doom, CoreMark, regress, m7, ...) checks the new memory.
2. **≥ 75 MHz on the GW5A-25** (Tang Primer 25K and the watch), stretch 100 MHz.
3. **Wishbone B4 exactly as contract §3**: 32-bit, 8-beat incrementing bursts,
   ERR, the 1024-cycle watchdog.
4. **One cache design, two RAM back ends**: SDR SDRAM for the Primer 25K
   sandbox, OPI PSRAM for the watch (128 MB, two chips, contract D-22).

## Why the demo memory is slow

The data address comes out of the EX-stage adder and, in the same cycle, goes
through `cache32_fpga`'s compare logic (misaligned-load bookkeeping, pending
checks) before reaching the RAM: about 11 ns of the 18 ns critical path.

## Structure

```
 top_pipe ── fetch ──► icache ──┐
          └─ load/store ► dcache ┤                       ┌─► ram_ctrl ─► SDRAM (sandbox)
                                 ├─► wb_arbiter ─► wb_xbar ┤             └► PSRAM ×2 (watch)
              disp_dma (master) ─┘   (M1 > M0, re-arbitrate  ├─► boot ROM, ITCM, DTCM
                                       after each burst)     └─► peripherals: UART0/1,
                                                                 SYSCTL, DISP_DMA, NAND,
                                                                 GFX, CLINT, PLIC
```

## Cache design

| | Instruction cache | Data cache |
|---|---|---|
| Size | 8 KB (parameter) | 8 KB (parameter) |
| Organisation | direct-mapped, 32-byte lines | direct-mapped, 32-byte lines |
| Writes | — | **write-through** with a 4-entry write buffer |
| Refill | 8-beat Wishbone burst, critical word first not needed in v1 | same |
| Cacheable | RAM, boot ROM | RAM |

**Timing rule:** in EX only the adder's index bits reach the BRAM address
pins. Tag compare, hit/miss, the data mux and load alignment happen in MEM,
from registered values. The EX path becomes forwarding → adder → BRAM address.

**Write-through for v1** keeps the data cache always in step with RAM, so the
display DMA never sees stale framebuffer data (contract §5.3's `cbo.clean`
becomes a harmless no-op). If measurements show store traffic hurting, a
write-back version comes later.

**Misaligned and cross-word accesses** keep the behaviour `cache32` has today,
so RISCOF's privilege suite and the existing directed tests stay valid.

**BRAM budget (GW5A-25, about 126 KB of block RAM):** I$ 8 KB + D$ 8 KB +
tags ≈ 1 KB, register file 2 blocks, boot ROM 16 KB, ITCM 16 KB, DTCM 16 KB,
leaving ≈ 60 KB for the display FIFO and the 2D engine's tile and sprite
memory. Cache sizes stay parameters, measured with CoreMark before fixing.

## RAM back ends

| | Sandbox | Watch |
|---|---|---|
| Board | Tang Primer 25K + Dock | Watch 1 PCB |
| Chip | 32 MB 16-bit SDR SDRAM module on the Dock's 40-pin header | 2 × 512 Mbit OPI PSRAM (AP Memory APS512XXN class, 1.8 V, x8 DDR) |
| Controller | `sdram_ctrl`: open-row, auto-refresh, bursts of 8 | `psram_ctrl`: DDR x8, DQS capture, two chip selects (address bit 26) |
| Verified by | simulation model, then the real board | simulation model, then the big test board |

Both controllers are Wishbone slaves with the same burst behaviour, so the
caches and arbiter never know which RAM is behind them.

## Verification

1. **Unit tests** for each cache against a reference model (random addresses,
   sizes, misalignment, random bus latency, ERR) and for each controller
   against a behavioural memory model.
2. **The full CPU suite** with `top_pipe` on the new memory system in Verilator:
   test (latency 1 and 5), ui/um/mi/ua/si, regress ×500, m7, Doom, mpp_ret,
   RISCOF, CoreMark (performance tracked against 3.193 CoreMark/MHz).
3. **Timing** with `make gowin_timing` on the GW5A-25 after each step.

## Steps

| Step | Delivers | Done when |
|---|---|---|
| M-A | icache, dcache, write buffer, Wishbone master, a simulation RAM model | full CPU suite green on the new memory |
| M-B | arbiter + crossbar with DISP_DMA and the peripherals | DMA draws from RAM in simulation while the CPU runs |
| M-C | `sdram_ctrl` | unit tests green; runs on the Primer 25K |
| M-D | `psram_ctrl` for two chips | unit tests green against the PSRAM model |
| M-E | core timing (see below) | full suite green; core EX path under 13.3 ns |

## M-A results and what they changed

`make MEM=wb ...` builds every testbench with `rtl/mem/` (I$, D$ with write
buffer, `wb_arb2`, and a Wishbone RAM slave standing in for SDRAM/PSRAM, with
`CACHE_LAT-1` wait states). Its array is still called `rw`, so testbenches that
peek at `T.MM.rw` work unchanged. riscof, m7 and doom hard-code `build/`, so
run them with `MEM=wb` in a separate checkout.

Verified with `MEM=wb`: test (latency 1 and 5), ui/um/mi/ua/si, regress ×500,
mpp_ret, CoreMark, RISCOF (I, M, A, Zifencei, privilege), m7, Doom 31 frames.

| Benchmark | `cache32` model (0-wait, 1-cycle loads) | `MEM=wb` |
|---|---|---|
| CoreMark, 500 iterations | 180.7 M cycles, IPC 0.867 | 270.2 M cycles, IPC 0.580 |
| Doom, 31 frames | 123.8 M cycles | 204.7 M cycles |

The loss is the second cycle on every load and store (39 M of the 90 M extra
CoreMark cycles are memory stalls) and a fetch bubble after every redirect;
steps 4 and 5 of M-E remove both.

**The old Gowin numbers were optimistic.** `cache32_fpga`'s program memory is
never written in the FPGA build, so yosys turned it into a ROM holding the
23-word test program and removed every part of the CPU that program never
uses. With the program memory writable (`GOWIN_TIMING` now does this for every
timing run) the full CPU is about 12.7k LUT4 and **≈ 40 MHz on GW5A**, with
either memory system. The new memory system costs no Fmax; the core does.

Where the core's area and delay go (yosys, unflattened, GW5A):

| Block | LUT4 | Note |
|---|---|---|
| `csrs` | ≈ 2200 + 3700 mux cells, 793 flip-flops | Linux/Spike CSR set: S-mode, satp, delegation, Spike-only CSRs, `keep` attributes |
| `mdiu_fpga` | ≈ 1200 | |
| `dcache` / `icache` | ≈ 980 / 840 | mostly the 256-bit valid arrays |
| `btb` | ≈ 800 | in flip-flops |
| `alu` | ≈ 600 | |

Critical path: decoded CSR number → CSR read mux of the MEM-stage
instruction → write arithmetic → "after" value → second CSR read mux for the
EX-stage instruction → stall/kill → `idex_valid` → multiplier operands.

## The watch CPU configuration (`CPU=watch`)

The FPGA build of `top_pipe` had only ever run four small gate programs.
`make CPU=watch ...` now simulates exactly the watch build (FPGA + GOWIN
defines, machine-mode CSRs, GW5A MDU, `MEM=wb`) with the normal testbenches:

- `make watch_test`: the full directed suite plus rv32ui/um; the ten tests in
  `tools/watch_expected_fail.txt` (atomics, S/U-mode, Sv32, Spike vendor CSRs)
  are the only ones allowed to differ from the ISS.
- `make CPU=watch regress N=500`: random programs without atomics or paging
  (`GEN_WATCH=1` in `tools/gen.py`).
- `make mdiu_gw5a_test`: the GW5A MDU against the RV32M definitions.

Bugs this found in the FPGA build, all fixed:

1. The block-RAM register file returned the old value when the register was
   written in the read cycle; reads happen at fetch, so an instruction four
   behind its producer used a stale operand (failed `add` and branch tests).
   A registered write-through bypass fixes it.
2. The FPGA CLINT was a stub (`pending = 0`): no timer or software
   interrupts. The watch build now uses the same CLINT model as the tested
   CPU (real-time `mtime` arrives with the peripheral bus in M-B), plus the
   `mip` and `time` CSRs.
3. WFI decoded as illegal; Zephyr's idle loop needs it. It is a no-op now.

## M-B: the SoC (`rtl/soc/`, `make soc_test`)

Decision (2026-11-11): bring the system up on the current core first (bus,
SDRAM, Zephyr on the Primer 25K), then build the timing-first 7-stage core
as v2 behind the same interfaces. **75 MHz stays a hard requirement for v2.**

`w1_soc` = CPU (`top_pipe`, SOC build) + `w1_bus` + slaves, per contract §2–§6:

| Slave | Module | Notes |
|---|---|---|
| BOOT_ROM 0x0001_0000 | `wb_mem` READONLY | 16 KB, image from hex; writes → ERR; reset vector |
| RAM 0x8000_0000 | `sdram_ctrl` | 32 MB SDRAM (M-C); PSRAM (M-D) replaces it on the watch |
| CLINT 0x0200_0000 | `clint_wb` | 64-bit mtime at 1 MHz, mtimecmp, msip |
| PLIC 0x0C00_0000 | `plic` | 7 level sources, 1 context, claim/complete |
| UART0/1 0x1000_0000/1000 | `uart16550` | ns16550a, 16-byte FIFOs |
| DISP_DMA 0x1000_2000 | `disp_dma` | also bus master M1 (priority) |
| SYSCTL 0x1000_5000 | `sysctl` | ID, clock, BUS_TIMEOUT, SOFT_RESET, SCRATCH, LEDs |

`w1_bus`: two masters (CPU, DMA with priority, re-arbitrated after every
burst), memory-map decode, ERR for unmapped addresses, 1024-cycle watchdog.
CPU side: the D$ caches only RAM and boot ROM; other addresses are uncached
single accesses that wait for the write buffer (strong ordering). No
interrupt is taken while the D$ is busy with the EX instruction, so an
uncached load (UART RBR) is never repeated after a handler.

`tests/soc/soc_selftest.S` (boot ROM) checks: SYSCTL ID, cached RAM with
byte/half stores, uncached write-then-read, unmapped address → ERR, CLINT
timer interrupt, and a 256-byte DMA from RAM over SPI with its PLIC
interrupt while the CPU keeps working. The testbench decodes the SPI stream.

**v1 deviations from the contract** (closed by the v2 core / later steps):
- a bus ERR does not raise an access fault: loads read all-ones, writes are
  dropped, an instruction fetch gets an illegal instruction (contract §3.2.3);
- not yet present (their windows return ERR): ITCM, DTCM, NAND_CTRL,
  NAND_BUF, GFX, GFX_VRAM, DISP_QSPI;

## M-C: SDRAM (`rtl/soc/sdram_ctrl.sv`, `make sdram_test`)

The sandbox module (Sipeed TANG_SDRAM on the Dock's 40-pin header) carries a
W9825G6KH-class x16 SDR SDRAM: 4 banks × 8192 rows × 512 columns = 32 MB,
143 MHz grade, CKE tied high on the module. Pins come from Sipeed's NESTang
constraints (`fpga/primer25k/primer25k_soc.cst`).

- Burst length 2 (one 32-bit word per command), CAS latency 2, read data
  captured CL + 1 cycles after the READ (`RD_EXTRA` adds cycles if the board
  needs them). The SDRAM clock is the inverted system clock from an ODDR.
- One ACTIVATE per access; bursts issue a READ every 2 cycles ahead of the
  acknowledgements (8-word line ≈ 22 cycles); a burst past the end of a row
  continues in a new access. Single-word writes with byte masks. Explicit
  precharge, refresh every 7.8 µs, JEDEC power-up; `ready` drives
  `SYSCTL.RAM_READY` and software waits for it.
- `tb/sdram_model.sv` checks power-up order, tRCD, tRP, tRAS, tRC, tWR, tMRD,
  closed/open-bank errors, read DQM masking and the refresh interval.
  `make sdram_test`: 2,228 writes and 16,801 words read (2,316 bursts, some
  across a row edge) against a reference copy, 246 refreshes, no errors.
  Deliberately breaking the capture delay or tRCD makes it fail.
- `make soc_test` now runs on the SDRAM model.

**Whole SoC on GW5A-25** (`fpga/primer25k/primer25k_top.sv`, nextpnr, 2
seeds): 49.4–49.5 MHz, 11.7k LUT4 (51 %), 26/56 BSRAM, 4 DSP. The worst path
is inside the v1 CPU (branch target → redirect PC); the bus, SDRAM
controller and peripherals are not limiting.

Board bring-up still needs: the PLL (v1 runs below the 50 MHz input; pick
about 40 MHz until the v2 core), the real read-capture delay on hardware
(`RD_EXTRA`, SDRAM clock phase), and the LCD/UART1 pins on the header.

## M-E progress (core timing)

GW5A-25 post-route Fmax, two placement seeds, `make MEM=wb gowin_timing`:

| Step | Fmax (MHz) | LUT4 |
|---|---|---|
| Honest baseline, old memory | 39.7 – 41.0 | 13.4k |
| `MEM=wb` (M-A) | 38.0 – 40.5 | 14.9k |
| + machine-mode CSR file | 38.8 – 39.7 | 11.8k |
| + MDU on DSPs | 41.0 – 42.3 | 10.0k |
| + CLINT interrupts, register-file bypass | 40.9 – 42.2 | 11.2k |
| + register file read every cycle, ID keeps operands | 45.6 – 46.4 | 11.7k |
| + data/control register split, D$ request check without the address | 43.4 – 45.7 | 10.6k |
| + forwarding selects and load-use stall registered | 46.5 – 48.6 | 10.1k |
| + redirect registered | 43.0 – 46.5 | 10.7k |
| + CLINT compare precomputed, registered interrupt enables, FENCE.I refetch instead of the store/fetch address check, D$ word address registered | 40.3 – 42.6 | 10.0k |
| + BTB trained one cycle late (3 seeds) | 43.0 – 44.5 | 10.0k |

Seed-to-seed spread is about ±3 MHz, and routing is about half of every
critical path. nextpnr's placer options move the result by about 2 MHz.
The last four rows are within noise: each fix moves the worst path
somewhere else (CLINT write data, the redirect target mux, the BTB update,
the IF/ID enable), because the core resolves memory access, branches, the
CSR bypass and interrupts all in EX.

**Conclusion:** this pipeline organisation tops out in the mid-40s MHz on the
GW5A-25 with the open-source flow. 75 MHz needs the timing-first pipeline
from `CPU_PLAN_FROM_SCRATCH.md` (separate fetch, D$ access and exception
stages), reusing the verified units (decoder, ALU, `csrs_m`, `mdiu_gw5a`,
caches, CLINT) and the whole test infrastructure (`watch_test`, regress,
RISCOF, Doom, CoreMark).

FENCE.I now refetches from the next instruction (the same path as
SFENCE.VMA), so instruction fetch sees earlier stores after FENCE.I as the
ISA requires; the EX-stage store-address vs `pc_if` check is gone.

What each structural change did:

- **Register file read every cycle.** The block-RAM register file used to
  pick its read address from the pipeline's stall decision, so all hazard
  logic ended at a RAM address pin. Now it always reads the fetched word's
  fields and ID keeps its own copy of the operands while it is held,
  patched by write-back.
- **Data/control split.** Pipeline data registers (PC, instruction,
  operands, results) load on simple conditions (EX/MEM every cycle, ID/EX
  when EX moves, IF/ID when EX moves and a fetch lands); branch flushes and
  traps only clear valid bits. Cycle-exact: CoreMark and Doom cycle counts
  unchanged.
- **Hazards decided a cycle early.** EX forwarding selects and the load-use
  stall are computed for the instruction about to enter EX and registered.
- **Registered redirect.** Mispredicts, traps and MRET redirect fetch one
  cycle after EX decides; that cycle's fetch is dropped. +1 cycle per
  redirect: CoreMark 180.7 M → 185.1 M cycles (+2.5 %), Doom +0.15 %.
- **Interrupt path.** The CLINT compare `mtime ≥ mtimecmp` is precomputed for
  both retire cases (exact); the watch build checks interrupt enables against
  registered mstatus/mie and takes no interrupt while a CSR write is in MEM,
  so disabling stays exact and enabling lands one cycle later.

## M-E plan (core timing)

1. **Machine-mode CSR file for the watch** (`rtl/csrs_m.sv`, FPGA builds):
   mstatus, misa, mie, mip, mtvec, mscratch, mepc, mcause, mtval,
   mcycle/minstret (+h), time; no S-mode, satp, delegation or Spike-only
   registers. The Linux CPU keeps the full file. **Done: −3k LUT4.**
1b. **MDU on GW5A DSPs** (`rtl/mdiu_gw5a.sv`): the start cycle only
   registers operands; two `MULT27X36` multiply non-negative slices so DSP
   signedness cannot matter. yosys does not infer GW5A DSPs, so they are
   instantiated (`GOWIN_DSP`); nextpnr places them. **Done: −1.8k LUT4.**
2. **No CSR-to-CSR bypass**: an instruction in EX that reads CSRs, or an
   MRET/ECALL, waits one cycle while a CSR write is in MEM; interrupt and trap
   decisions use registered CSR state.
3. **Forwarding selects decided in ID** (registered), so EX sees a 2:1 mux.
4. **Load data in MEM**: the D$ RAM address is the EX adder output, the data
   arrives in MEM, and the load-use stall stays one cycle. This removes the
   second cycle every load and store costs today.
5. **Fetch with next-PC**: the I$ reads with the predicted next PC so taken
   branches stop costing a bubble.
6. Valid bits move into the tag RAMs (cleared by a 256-cycle sweep on flush).
