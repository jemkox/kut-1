# Qwen prompt: `w1_cpu` RISC-V core

> Historical: this is the milestone plan written for a local coding model (Qwen) before the core was built. The core that exists is the one in `rtl/v2/`, described in [CPU_V2.md](CPU_V2.md).

**How to use this.** Give Qwen the *Common context* block together with `docs/SYSTEM_CONTRACT.md` (rev 1.0), then **one milestone at a time**. Don't start the next milestone until the current gate passes. A whole CPU in one prompt fails; a pipeline that is proven correct at each step doesn't.

Keep a copy of every gate report. The Fmax and CoreMark/MHz table across milestones is portfolio material on its own.

---

## Common context (send with every milestone)

```text
ROLE
You are a senior CPU microarchitect and RTL engineer. You are building `w1_cpu`, an
in-order, single-issue RISC-V core for a smartwatch SoC, in synthesizable
SystemVerilog. Read docs/SYSTEM_CONTRACT.md (rev 1.0) first. It is binding: do not
change anything it defines (memory map, bus rules, interrupt map).

TARGETS
- Sandbox: Gowin GW2AR-18 (Tang Nano 20K). Must close timing at 75 MHz; 90 MHz stretch.
- Final:   Gowin GW5A-25. Target 130 MHz.
- Software: Zephyr RTOS in M-mode, a Game Boy emulator, and 2D games. Optimise for
  interpreter-style code: dense branches, indirect jumps, byte loads and stores.

ISA
RV32I + M + C + Zicsr + Zifencei + Zicntr + Zihpm + Zba + Zbb + Zicbom.
M-mode only. NOT implemented: A, F/D, MMU, S-mode, U-mode, PMP.
- Misaligned loads/stores trap (cause 4 / 6) with the address in mtval.
- Illegal instructions trap (cause 2) with the instruction bits in mtval.
- ECALL (cause 11), EBREAK (cause 3), MRET. WFI stalls until an enabled interrupt is
  pending, then continues even if mstatus.MIE = 0 (per spec).
- FENCE.I invalidates the I-cache and flushes the pipeline. FENCE drains the
  pipeline and the store buffer.
- Zicbom: CBO.CLEAN / CBO.FLUSH / CBO.INVAL act on one 32-byte D-cache line. They
  are required because the display DMA reads framebuffers from RAM.

CSRs
misa, mvendorid = 0, marchid = 0, mimpid (build ID), mhartid = 0, mstatus (MIE,
MPIE; MPP reads as 11), mtvec (direct and vectored), mepc, mcause, mtval, mie, mip
(MSIP / MTIP / MEIP only), mscratch, mcountinhibit, mcycle(h), minstret(h), and
mhpmcounter3..10(h) with FIXED events (mhpmevent3..10 read-only):
   3 branch mispredicts      4 I-cache misses        5 D-cache misses
   6 load-use stall cycles   7 mul/div stall cycles  8 bus wait cycles
   9 BTB hits               10 taken branches
Unimplemented CSRs trap as illegal instructions.

PIPELINE (7 stages, baseline)
F1  Next-PC select (redirect > prediction > sequential). BTB/BHT lookup. Issue the
    I-cache / ITCM BRAM address.
F2  I-cache tag compare / ITCM data. 16-bit realignment buffer for RVC, so a 32-bit
    instruction may straddle a 4-byte boundary.
D   RVC expansion; decode into registered one-hot control; register-file read
    (2R1W, distributed RAM, duplicated per read port); immediates. JAL targets are
    computed here, so a BTB miss on JAL costs 2 cycles, not 3.
X   ALU (including Zba/Zbb), branch compare and resolve, mispredict redirect, AGU,
    multiplier stage 1 (DSP inference), CSR access.
M1  D-cache / DTCM BRAM address, store-data alignment, multiplier stage 2.
M2  D-cache tag compare, load align and sign-extend, multiply result. Exceptions
    and interrupts are taken here, precisely, on the oldest instruction; every
    younger instruction is flushed.
W   Register-file write.
- Forwarding into X from M1, M2 and W.
- Load-use: an instruction that uses a load result right after the load stalls 2
  cycles; with one instruction in between, 1 cycle.
- Divide: iterative radix-2 (radix-4 optional), stalling X. Divide-by-zero and
  overflow results per spec.
- If timing reports show D (RVC expand + decode + register read) is the critical
  path, you MAY add an align/expand stage F3 behind a parameter. Report what it
  costs in CoreMark/MHz.

BRANCH PREDICTION (parameterised; off = predict not-taken)
- BTB: 64 entries, direct-mapped, tagged; stores target and type
  (branch / jal / jalr / call / ret). Distributed RAM, so it can be read in F1.
- Direction: gshare, 512 x 2-bit counters, 8-bit global history.
- RAS: 8 entries. Push on call (JAL/JALR with rd = x1 or x5), pop on return.
- If the F1 next-PC loop (PC -> BTB -> next PC) fails timing, move prediction to F2
  and accept one bubble on predicted-taken. Report both options.

MEMORY SYSTEM
- I-cache: 8 KB, direct-mapped (ways parameterised), 32-byte lines.
- D-cache: 8 KB, direct-mapped, write-back, write-allocate, 32-byte lines, a one-line
  write-back buffer, and a 1-entry store buffer so store hits don't stall.
- ITCM 16 KB at 0x0002_0000 and DTCM 16 KB at 0x0003_0000: BRAM, single cycle,
  sizes parameterised. ITCM is also readable and writable from the data side.
- Cacheable: RAM (0x8000_0000 and up) and BOOT_ROM (instruction side). Everything
  else is uncached and strongly ordered, one access at a time.
- Line refills and write-backs are 8-beat Wishbone incrementing bursts (CTI = 010,
  last beat 111). Uncached accesses are single classic cycles.

BUS
One Wishbone B4 classic master, exactly per contract §3. An internal arbiter
chooses between I-side refills and D-side traffic, D-side first. ERR becomes an
access fault (instruction 1, load 5, store 7) with mtval = address.

INTERRUPTS
Level inputs msip, mtip, meip. Build the CLINT and PLIC as separate modules at the
addresses in contract §4 and §6 (1 PLIC context, 7 sources).

VERIFICATION HOOKS
- RVFI port (riscv-formal) behind `ifdef RISCV_FORMAL`.
- A Verilator commit log in the same format as `spike --log-commits`, so traces
  can be diffed against Spike.

FMAX RULES (as important as correctness)
- Synchronous active-high reset on control state only; no reset on datapath
  registers.
- No latches, no gated clocks, no `initial` in logic, no vendor primitives
  (inference only, including DSP and BRAM).
- Stall and flush are the usual critical paths. Derive them from registered
  signals where you can, and keep their logic shallow.
- ALU operand forwarding mux at most 4:1. Branch compare uses its own comparator,
  not the ALU result.
- Decode control is one-hot and registered at the end of D.
- After every milestone, run Yosys `synth_gowin` and report LUT / FF / BSRAM / DSP
  use, plus Fmax from nextpnr-himbaechel (GW2A-18) or Gowin EDA if available. Keep
  a table of Fmax and CoreMark/MHz per milestone in docs/cpu/RESULTS.md.

SV SUBSET
logic, always_ff, always_comb, enum, localparam, parameters. Packed structs only if
both Verilator and Gowin EDA accept them. No interfaces or classes, and no
assertions in synthesised code (assertions are allowed under `ifdef FORMAL`).
`verilator --lint-only -Wall` must be clean, with no blanket waivers.

GENERAL
Work one milestone at a time. Do not start the next milestone until the current
gate passes. When a gate fails, fix the RTL, not the test.
```

---

## Milestones (send one at a time)

### M1: Pipeline skeleton

```text
MILESTONE M1
Implement RV32I + Zicsr (the CSRs needed for traps) with all 7 stages, full
forwarding and hazard handling, predict-not-taken, and no caches: fetch and data
go to ITCM / DTCM, everything else over Wishbone, uncached.
Testbench (Verilator, C++): ELF loader, Wishbone RAM model with random 0-7 cycle
ACK latency, an ns16550 UART model printing to stdout.
GATE
1. riscv-arch-test rv32i_m/I and the M-mode privilege tests pass via RISCOF
   (reference: Sail or Spike).
2. riscv-formal: insn_*, reg, pc_fwd, pc_bwd, causal and liveness checks pass at
   depth >= 20.
3. A 1M-instruction random program (riscv-dv or a torture generator): Verilator
   commit log identical to Spike's.
4. Synthesis report (utilisation + Fmax).
```

### M2: M extension, interrupts, CLINT, PLIC, WFI

```text
MILESTONE M2
Add the M extension (DSP multiplier, iterative divider), full trap and interrupt
handling, CLINT, PLIC and WFI.
GATE
1. riscv-arch-test rv32i_m/M passes.
2. Interrupt tests: timer and external (through the PLIC), enable/disable while
   pending, WFI wake, interrupt arriving during a divide.
3. Zephyr samples/hello_world and samples/philosophers run on the Verilator SoC
   model using the provided Zephyr board port.
4. Synthesis report.
```

### M3: Caches, Zifencei, Zicbom

```text
MILESTONE M3
Add the I-cache, D-cache, store buffer, FENCE.I and Zicbom.
GATE
1. All earlier tests pass with code and data in RAM (cached).
2. CoreMark runs and validates in Verilator. Report CoreMark/MHz.
3. Cache stress test: random addresses and bus latency, self-modifying code with
   FENCE.I, and a DMA-coherence test (CPU writes, CBO.CLEAN, a bus-master model
   reads RAM and checks the data).
4. Hit rates from the hpm counters. Synthesis report.
```

### M4: Branch prediction

```text
MILESTONE M4
Add the BTB, gshare and RAS.
GATE
1. All earlier tests pass.
2. CoreMark/MHz before and after; mispredict rate.
3. A jump-table micro-benchmark: a 256-case switch in a loop, the same shape as an
   emulator's opcode dispatch. Report cycles per dispatch.
4. Synthesis report, including whether prediction stayed in F1.
```

### M5: C, Zba, Zbb

```text
MILESTONE M5
Add the C extension (fetch realignment + expander) and Zba / Zbb.
GATE
1. riscv-arch-test rv32i_m/C and the Zba / Zbb suites pass.
2. CoreMark built with -march=rv32im vs -march=rv32imc_zba_zbb: code size and score.
3. Synthesis report.
```

### M6: Timing closure

```text
MILESTONE M6
Close timing.
GATE
1. 75 MHz met on GW2AR-18 with Gowin EDA sign-off (all paths, slow corner).
2. The 10 worst paths documented, with the fixes tried and their effect.
3. GW5A-25: achieved Fmax reported against the 130 MHz target.
4. Final docs/cpu/RESULTS.md: Fmax, CoreMark/MHz, utilisation per milestone.
```

---

## Notes for you (not for Qwen)

- **A rough target is CoreMark/MHz ≥ 1.8 after M5**, typical for a well-built in-order single-issue core with branch prediction. At 130 MHz that is about 230 CoreMark.
- **A deeper pipeline is a trade-off, not a free win.** Each extra stage raises Fmax but adds branch and load-use penalties. Performance is CoreMark/MHz × MHz, so measure both; the milestone table shows whether a change paid off.
- **Tools Qwen's environment needs:** Verilator, a `riscv32-unknown-elf` GCC (or the Zephyr SDK), Spike, RISCOF with Sail or Spike, SymbiYosys + riscv-formal, Yosys + nextpnr-himbaechel, and Gowin EDA for timing sign-off.
- **The M2 Zephyr board port** (`soc/watch1`, `boards/watch1/sandbox`) is on my side, ready before Qwen reaches M2.
