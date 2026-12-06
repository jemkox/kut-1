# Watch 1 CPU v2 (`rtl/v2/`)

Status (2026-11-11): **the whole SoC with the v2 core closes timing at 75 MHz
on the GW5A-25** with a 512-entry block-RAM BTB, Zba/Zbb and a pipelined
multiplier (nextpnr, 3 seeds: 79.9 / 80.7 / 76.3 MHz, 13.6k LUT4, 34 of 56
BSRAM), **241 CoreMark** (3.22 / MHz). It
passes the same verification as v1 and boots Zephyr.

## Pipeline

```
F1  fetch PC register -> I$ RAM address
F2  I$ tag compare; miss -> replay + refill
D   decode (ctrl.sv), register file output, JAL redirect,
    forwarding selects and load-use stall for the next X (registered)
X   ALU, branches/JALR, address adder -> D$ RAM address, MUL/DIV (DSP)
M1  D$ tag compare; aligned hits finish here, anything else is flagged slow
M2  commit: traps and interrupts (precise), CSRs (serializing), stores and
    I/O; a sequencer does misses, cross-word, I/O and bus errors
W   register write, retire trace
```

RV32IM + Zba + Zbb + Zicsr + Zifencei, machine mode, misaligned accesses in hardware
(as v1 and the ISS). Bus errors are access faults (cause 1 / 5 / 7), as
contract §3.2.3 requires (v1 returned all-ones).

## What made 75 MHz possible

Every stall comes from registered state; every redirect is registered; the
RAM addresses come straight from registers (F1 PC) or the X adder; F2 and M1
keep their RAM output in a hold register when frozen instead of muxing the
address; the branch outcome only drives 1-bit flags (one target register per
redirect source); exception `tval` is chosen in M1 from registered values;
I$ refill beats and FENCE.I invalidation are registered before they touch the
RAM and valid bits. Two SoC paths were fixed on the way: the PLIC's priority
chain (now a registered tournament tree) and the I$ refill handshake.

| Step | Fmax (3 seeds) |
|---|---|
| v1 SoC | 49.4 – 49.5 MHz |
| v2 first build | 50.7 – 54.5 |
| + fetch no longer killed combinationally, PLIC winner registered | 59.8 – 65.2 |
| + per-source redirect registers, tval in M1, registered refill writes | 61.4 – 61.8 (PLIC-limited) |
| + PLIC tournament tree | **75.6 – 78.7** |
| + pipelined MUL, store-miss fast path (bigger core) | 67.3 – 75.4: placement-dependent fails |
| + responses routed with the registered bus owner; branch outcome only picks between two precomputed redirects; BTB/RAS trained from M1; BTB entry read a cycle ahead (`bq`) | **75.2 – 77.6** |

| + Zba/Zbb, 512-entry BTB in block RAM, Zbb M1 result written from W, W forward taken in D, I$ valid bit read with the tag | **76.3 – 80.7** |

The row before removed three paths that broke with some placements: DMA `CYC`
through both arbiters into the core's ACK; the X compare fanning out
through `x_exc` into every M1 control bit; and the F1 loop through the 16:1
BTB read.

## Zba / Zbb

`sh1add`/`sh2add`/`sh3add` (a second adder beside the ALU's), `andn`/`orn`/
`xnor` and `sext.b`/`sext.h`/`zext.h` finish in X. `clz`/`ctz`/`cpop`,
`min`/`max`(`u`), `rol`/`ror`/`rori`, `orc.b` and `rev8` run in M1
(`w1_bmu.sv`) from the operand registers the multiplier already has; their
result is written from W like MUL, so a dependent instruction waits two
cycles (CoreMark hardly uses them: `zext.h` and `sext.h` are 90 % of its
bit-manipulation instructions).

The ISS has them behind `--zb`; `tools/zb_check.py` runs every op on edge
and random operands on spike and on the ISS (7807 register writes agree),
and `make CPU=v2 zb_test` runs that program on the RTL. `make CPU=v2 regress`
mixes them into the random programs (`GEN_ZB=1`).

## Xw1game (custom-0 game instructions, contract §18)

`PADD16`/`PSUB16` (two 16-bit adders on X's side result path, beside the
sign/zero extends, so not in the ALU's 16-way select), `PMUL16_SHR` (the
MUL pipeline's two DSPs, one 16 x 16 lane each: the lanes go in
zero-extended like MUL's operands, the signed correction is formed in M1 and
subtracted in M2, then the shift) and `DIST_APPROX` (`w1_dist.sv` in M1,
written from W like the Zbb M1 ops). None of them touches the X forwarding /
branch-compare path. The C reference model and the `.insn` wrappers are in
`include/w1/custom_isa.h`.

Checks: `tools/xg_check.py` compares the ISS (`--xg`) with the C model
(1512 results, including results used by the next instruction right away);
`make CPU=v2 xg_test` runs that program on the RTL; `make CPU=v2 regress`
mixes the four instructions into the random programs (`GEN_XG=1`).
`make CPU=v2 physbench`: a 256-particle simulation (gravity, Q8.8 damping,
edge and obstacle bounces, 48-particle contact test, 64 steps) takes
5.71 M cycles in plain C and 1.88 M with Xw1game (3.0x), same checksum.

## Event counters in the FPGA build

`mhpmcounter3..10` (see Performance) exist in simulation; the FPGA build
(`make soc_timing`, `TIMING_DEFS = -DW1_NO_HPM`) leaves them out to make
room for the GFX engine, and they read 0 there (Zihpm allows it).

## ITCM / DTCM

8 KB each (`GAME_ACCEL.md`, phase 3): instruction fetch from the ITCM never
misses; an aligned DTCM load or store takes the fast path with no bus
traffic. Placement: `include/w1/tcm.h`. With CoreMark's stack in the DTCM
and its hot functions in the ITCM: 3.58 CoreMark/MHz (269 at 75 MHz).

## WFI sleep

In the SoC (`SOC = 1`) a WFI waits in M2 until an interrupt enabled in `mie`
is pending (whatever `mstatus.MIE` says), then commits as a no-op; every
stage holds meanwhile, so the core's logic stops switching. An interrupt
already pending and enabled traps on the WFI itself, as before (`t18`); one
that arrives while it waits is not taken on the WFI, so the trap lands on the
next instruction (`mepc` = WFI + 4). The core's `sleep` output marks those
cycles; the SoC testbench prints them (`#SLEEP`), and a clock gate on the
GW5A could use it (the open-source flow has no GW5A clock-gate cell yet:
`DQCE`/`DHCEN` exist only for GW1N/GW2A). Outside the SoC (the ISS-compare
bench, whose `mtime` counts retired instructions) WFI stays a no-op, as on
the ISS and spike. Benchmarks without WFI run to the same cycle.

## Branch prediction

Since the `v2-game-accel` branch (`GAME_ACCEL.md`, phase 2): a branch's
direction is its BTB entry's 2-bit counter or GShare (8192 counters, 9
history bits, two block-RAM copies read a cycle ahead), chosen per branch by
a 2-bit chooser in the BTB entry. F2 fills in branches the BTB has no entry
for. CoreMark mispredicts 3.42 M → 2.22 M. The description below is the
BTB as it was before.


512-entry BTB in two block RAMs (one reads the entry for PC + 4, the other
for the predicted target, a cycle ahead; the taken bit picks one), 2-bit
counters, 8-entry return stack. An entry is 32 bits (tag, target[21:2],
type, counter) with no valid bit: an all-zero entry never predicts taken.
The counter seen at fetch travels with the instruction, so training writes
without reading. Simulated CoreMark mispredicts by BTB size: 16 → 5.31 M,
32 → 4.43 M, 64 → 3.77 M, 128 → 3.46 M, 512 → 3.42 M (the rest are
directions a 2-bit counter cannot learn).

## Verification

| Check | Result |
|---|---|
| `make v2_test` (directed + rv32ui + rv32um vs the ISS), memory latency 1 and 5 | pass; only the 10 M-mode-only tests in `tools/watch_expected_fail.txt` differ |
| `make CPU=v2 regress N=1000` | 1000/1000 random programs (with Zba/Zbb) |
| `make CPU=v2 zb_test` | every Zba/Zbb op vs the ISS (ISS checked against spike) |
| `make SOC_CPU=v2 soc_test` | pass (precise load access fault on an unmapped address) |
| `make SOC_CPU=v2 zephyr_test` | hello_world and w1_selftest pass |

## Performance

CoreMark (500 iterations, `make CPU=v2 coremark`, memory latency 5, real
caches; the score line printed by the harness uses an instruction-count
timer, so cycles below are from the harness):

| CPU | Cycles | CoreMark/MHz | Clock | CoreMark |
|---|---|---|---|---|
| v1 (`MEM=wb`) | 274.6 M | 1.82 | ~49 MHz | ~89 |
| v2, no prediction | 264.4 M | 1.89 | 75 MHz | 142 |
| v2 + 32-entry BTB, mispredict resolved in X | 207.6 M | 2.41 | (did not meet 75 MHz) | — |
| v2 + 16-entry BTB + return stack, resolved in M1 | 215.0 M | 2.33 | 75 MHz | 174 |
| + pipelined MUL (2 DSPs, result in M2), store-miss fast path | 205.6 M | 2.43 | 75 MHz | 182 |

From here on: 700 iterations, `-O2 -funroll-all-loops -finline-limit=600`
(see below).

| CPU | Cycles (700 it.) | CoreMark/MHz | Clock | CoreMark |
|---|---|---|---|---|
| same core, unrolled build | 232.2 M | 3.02 | 75 MHz | 226 |
| + Zba/Zbb (`-march=rv32im_zba_zbb`) | 228.7 M | 3.06 | 75 MHz | 230 |
| **+ 512-entry BTB in block RAM** | **217.5 M** | **3.22** | **75 MHz** | **241** |

Compiler flags count as much as the core. With
`-O2 -funroll-all-loops -finline-limit=600` (now the `make coremark` default,
700 iterations so the run lasts the required 10 s of harness time), the same
core does 232.2 M cycles for 700 iterations: **3.02 CoreMark/MHz → 226 at
75 MHz**. GCC 13.2, `-march=rv32im_zicsr`; CRCs validated. (`-O3` alone: 2.59;
`-mtune=sifive-7-series` is worse.)

Doom (shareware WAD, `make CPU=v2 doom`): 152.9 M cycles for the first 31
frames of the demo (≈ 2.49 M per frame after start-up) → ≈ 30 fps at 75 MHz
(320×200 software renderer; heavier scenes may be slower). It was ≈ 25 fps
before store misses stopped taking the slow path: a store that misses the
write-through D$ now commits into the write buffer like a hit.

Performance counters `mhpmcounter3..10` (0xB03..0xB0A) count, in order:
fetch bubbles, D kills, M2 stalls, X stalls, load-use stalls, D$ refills,
I$ misses, mispredicts. CoreMark: 4.19 M mispredicts (≈ 21 M cycles) and
19.8 M load-use/MUL-use stall cycles are the largest losses left.

Prediction: a correctly predicted jump costs nothing; a mispredict costs 5
cycles; a JAL the BTB missed costs 2.

## Next

1. Direction prediction: 3.42 M mispredicts (≈ 17 M of 217 M cycles) are
   left; a history-indexed table (gshare) correcting the BTB's counter in F2.
2. The remaining stalls: load-use 10.1 M, multiply/divide and M2 9.6 M.
3. Wire the `time` CSR to the bus CLINT in the SoC; gate the core clock with `sleep` once the GW5A flow has a clock-gate cell.
4. Close the remaining paths (DMA bus grant into the CPU arbiter, the M2
   forwarding mux) for margin above 75 MHz.

## Clock ceiling on the GW5A-25 (nextpnr)

Single blocks in an otherwise empty chip, register to register: 32-bit add
~240 MHz, block RAM read ~250 MHz, forward mux + add ~174–184 MHz, forward
mux + signed compare + 32-bit select (one execute stage deciding a branch)
~102–112 MHz. With the full design routing roughly doubles, so 130–135 MHz
(contract D-7 target) needs a different core: branch decisions and
forwarding spread over more stages, and the slower clock-to-IPC trade-off
measured first. 100 MHz is the realistic next step for this design.
