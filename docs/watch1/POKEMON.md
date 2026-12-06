# Generation 3 and 4 Pokémon on the watch (plan, 2026-11-14)

The goal: Ruby, Sapphire, Emerald, FireRed and LeafGreen (Game Boy Advance)
and, if at all possible, Diamond, Pearl, Platinum, HeartGold and SoulSilver
(Nintendo DS), on Watch 1's own CPU and FPGA, writing the RTL from scratch
where needed.

## The route: a native port, not an emulator

`GBA_FIT.md` measured a GBA emulator core against the GW5A-25: about 41k LUTs
before graphics against 23k, and 64 block RAMs for video RAM and IWRAM
alone against 56. Writing that core from scratch does not change those
numbers: they are the GBA's own hardware.

The way round is the decompilations. `pret/pokeruby`, `pret/pokeemerald` and
`pret/pokefirered` are complete C sources of the three Gen 3 games. Compiled
for `w1_cpu`, the game runs as native RISC-V code, with no ARM CPU to
emulate:
- **The CPU:** `w1_cpu` gets 241 CoreMark at 75 MHz. The GBA's ARM7TDMI runs
  at 16.78 MHz, from slow cartridge ROM, so there is room to spare.
- **The graphics:** a new 2D engine in RTL with the GBA's register model
  (below). Only the game's graphics hardware is reproduced, not the
  console.
- **The sound:** the games mix their own music in software (the m4a
  engine) and hand the result to two DMA FIFOs, so the port only plays out
  finished samples.
- **The saves:** the save data is the game's own 128 KB layout, kept as a
  `w1save` record in `csave`; a cartridge `.sav` can be imported.

**What it is not:** an emulator for any GBA ROM. It runs the games the
decompilations build, and ROM hacks built from them.

## The Gen 3 image

A new console-style image: `w1_cpu` without DOT4, the PSRAM, the NAND
controller, the display and the link, plus the 2D engine, in place of the
`GAME` image's GFX engine.

**The 2D engine ("AGB2D"), from scratch:**
- **Registers:** the GBA's layout, so the game's register writes stay as
  they are: four tiled backgrounds, BG2 and BG3 affine, 128 sprites with 32
  affine sets, windows 0 / 1 / OBJ, alpha blending and fades, mosaic.
- **Memory:** palettes (1 KB) and OAM (1 KB) on chip. The 96 KB of video
  RAM lives in PSRAM. An emulator can't do that, because it reads video
  RAM for every pixel at the GBA's own timing; our renderer works a line
  ahead, fetches the map entries and tile rows it needs in bursts, and
  draws into an on-chip line buffer.
  - **The cost:** about 3 KB a line, 30 MB/s at 60 frames a second. The
    PSRAM moves 150 MB/s at 75 MHz.
- **Output:** 240 × 160, shown 1.5× as 360 × 240 inside the round panel.
  The rectangle's diagonal is 432 pixels against 466. That needs a 3 / 2
  scaler in DISP_QSPI beside SCALE2.
- **Checking it:** a C model of the engine written from the GBA's public
  documentation, and the RTL compared with it frame by frame, as the GBC
  core was checked against acid2.

**The port layer:**
- **Hardware addresses:** VRAM, I/O and palette addresses become our
  engine's window; EWRAM (256 KB) and IWRAM (32 KB) become plain RAM.
- **Interrupts and timers:** VBlank, HBlank and the timers become PLIC
  sources.
- **DMA:** the game's DMA calls become copies or our DMA.
- **The BIOS calls** (division, square root, decompression, affine
  set-up) and the m4a mixer's ARM assembly are rewritten in C.
- **Saves and clock:** flash saves go to `csave`, and the cartridge clock
  comes from `TIME_SYNC`.
- **Input:** buttons come from the `BUTTONS` message.

**Touch controls (planned, in the port layer):** a native port can read the
game's own state, so touch can do more than stand in for buttons:
- **Tap a spot on the map:** the tap becomes a map tile through the camera
  position. A path is found over the map's own collision data (the game's
  walkability checks: walls, water, ledges, people), then walked with the
  D-pad one step at a time, checked against the player's position.
- **Tap a person or object:** walk next to it, face it, press A.
- **Long press:** run (B held) along the path.
- **Text and menus:** a tap during text is A; a tap on a menu item or
  battle option picks it, since the port knows where each item is drawn.
- **Other controls:** the crown scrolls lists (bag, PC, party); swipe down
  is B.
- **Fallback:** the on-screen buttons stay available.

It costs no FPGA logic, and it can be tried with a mouse in the PC build
first.

**Building a game:** the decompilation is built on the user's machine from
the user's own checkout, and the result is installed on the watch's NAND
like any other game. No game code, graphics or ROM ever enters this
repository.

**Fit (an estimate, to be measured first):**

| | LUT4 + ALU |
|---|---|
| The `GAME` image | 15 600 + 2 064 ALU, BSRAM 48 / 56 |
| Its GFX engine (out) | ≈ 2 000, 14 BSRAM |
| AGB2D (in) | ≈ 5 000–8 000 |
| The total | ≈ 20 000–24 000 of 23 040 |

That is tight. Placement gets unreliable at about 85 % of the GW5A's LUT
sites (`GAME_ACCEL.md`), so the first milestone is AGB2D synthesized next to
the CPU, before anything else is built on it.

**Order:**
1. AGB2D: its C model, the RTL, and the fit measured.
2. The port on the PC: the decompilation built for x86 with the port layer
   and the C model of the engine, writing frames to PNG. This proves the
   port before any hardware.
3. The same on `w1_cpu` in Verilator, then on the devkit over USB-C (like
   `gbc_dev`), then the watch.

## Gen 4: not on the GW5A-25

The DS needs, in one way or another, all of this:
- **The CPUs:** an ARM946E-S at 67 MHz and an ARM7TDMI at 33 MHz.
- **Memory:** 4 MB of RAM and 656 KB of video RAM.
- **Graphics:** two 2D engines, a GBA superset each.
- **3D:** a geometry engine (matrix stacks, lighting, clipping) and a
  scanline 3D rasterizer (textures in seven formats, a depth buffer, alpha,
  fog, toon shading, edge marking).
- **Screens:** two 256 × 192 screens with touch. Stacked, they would fit
  inside the round panel at 1:1 (a 461-pixel diagonal against 466).
- **Gen 4's world is 3D:** the overworld is drawn by the 3D engine.

**A native port with a 3D engine of our own on the GW5A-25:**
- **The CPU is not the problem.** By CoreMark, `w1_cpu` at 75 MHz is
  roughly twice the DS's main CPU, and the board targets 130 MHz. A
  "slightly better CPU" would spend LUTs where they are least needed.
- **Logic is the problem.** The Gen 3 image already fills the chip, by the
  estimate above. A minimal textured, depth-tested scanline rasterizer is
  another 6–10k LUTs, plus 12–16 block RAMs for its line buffers, texture
  cache and polygon lists, plus a second 2D engine for the second screen
  (or the one engine shared, at more PSRAM bandwidth).
- **Memory bandwidth is the second wall.** Textures, two screens of 2D,
  the CPU's misses and the panel's updates all share one 150 MB/s PSRAM.
  At 30 frames a second it might fit; at 60 it does not.
- **The source is the third wall.** `pret/pokeplatinum`, `pokediamond` and
  `pokeheartgold` are works in progress. Any ARM assembly still in them
  can't run on RISC-V, and a native port also needs the DS libraries the
  game calls (NitroSDK and NitroSystem: the 3D model renderer, the sound
  sequencer, the file system) written again. One effort to port
  Platinum to PCs (`pokeplatinum-portable`) had 2D graphics working and
  audio, file system and 3D not started at the time of writing.

**Verdict:** Gen 4 does not fit the GW5A-25, however the work is divided.
**What would change that:**
- a GW5AT-60-class FPGA (see `GBA_FIT.md` for its package and board cost);
- a finished decompilation;
- about a year of work on the 3D engine and the libraries.

The Gen 3 work is the first half of it either way: the DS's 2D engines are
GBA engines with more memory, and the port layer's approach carries over.

Sources: [pret/pokeplatinum](https://github.com/pret/pokeplatinum),
[pokeplatinum-portable](https://github.com/arcanite24/pokeplatinum-portable),
`docs/watch1/GBA_FIT.md`, `docs/watch1/GAME_ACCEL.md`, `docs/watch1/CPU_V2.md`.

## The port on the PC: Emerald plays to Littleroot Town (2026-11-20)

Step 2 of the order above. `pret/pokeemerald`, the user's own checkout
outside the repo (`~/src/pokeemerald`), builds as a 32-bit x86 Linux
program, boots, and AGB2D's C model draws every frame: the intro, the title
screen, Birch's speech with its text boxes, the van, Littleroot Town, the
house. Nothing of the game is in the repo: its objects stay in the checkout,
and the frames in the git-ignored `build/pokeport`.

```bash
make pokeport POKE=~/src/pokeemerald     # build/pokeport/pokeemerald
make pokeport_frames                     # a new game, every 200th frame as PNG
```

**Who wrote it:** the port layer was written by the local models from specs
and checked here (built, tested, read). The first files came from Qwen 3.6
35B-A3B; at the user's word the rest went to the big brother, Strata
(Qwen3.8-Flash-Next coder). Every file says which, and what review changed.
- **Bugs the review caught:** LZ77 flags inverted and its size read from the
  wrong bits; ObjAffineSet's stride; the save file wiped on creation and the
  flash functions never defined; the PNG's zlib stream; the line timer's IF
  acknowledge; the fault handler's argument order.
- **What went wrong with the models:** the 35B lost its way on one large job
  (the whole hardware shim): it doubted the interrupt design, looped in its
  notes and ran out of tokens. Cut into three smaller jobs, it did them.

### Why 32-bit x86

Pointers stay 4 bytes, so the game's data in ARM assembly (maps, scripts,
music: `.4byte symbol`) assembles unchanged, and the structs keep the GBA's
layout. Every struct written in assembly has explicit padding, so i386's
smaller struct rounding does not show.

### The build (`common/agbport/build`)

- **No root:** Ubuntu has no 32-bit libc without gcc-multilib; `sysroot.sh`
  unpacks it, and libpng's headers for the decompilation's tools, from the
  distribution's packages into `deps/sysroot32`.
- **The decompilation's own Makefile** (`port.mk` includes it), with stand-ins
  for the ARM tools: `cc1-x86` (gcc -m32) and `as-x86`, whose `asfilter.py`
  turns the ARM data dialect into i386: `.align N` is a power of two, `.word`
  is 4 bytes, `@` starts a comment (but not a macro's `\@`).
- **ARM inline assembly in three C files:** `fixups/*.sed` replace it with C
  at build time (tail calls in the wireless library, a delay loop, an unused
  BIOS call).
- **Left out and replaced:** the start-up code, the ROM header, the m4a
  engine's assembly, the GameCube link library, the RTC and flash drivers.
- **Linking:** static, code at 0x40000000, the game's `ewram_data` at
  0x02000000 (below).

### The port layer (`common/agbport`)

- **Memory:** the GBA's regions mapped at their own addresses, so the
  game's register and VRAM pointers work. EWRAM is mapped twice (the GBA
  mirrors it every 256 KB).
- **One SIGALRM per display line** (a 73 us POSIX timer, `--period-us` per
  frame): the line is drawn by AGB2D's model, and the game's VCount, HBlank
  and VBlank handlers run inside the signal as interrupts do on the GBA.
  The game busy-waits on VCOUNT and on its own VBlank flag, so a whole frame
  in one signal hung it.
- **DMA** (`port_dma.c`): the game's DMA macro also calls the port (a wrapper
  of `gba/macro.h`); VBlank and HBlank DMAs run at their lines.
- **Timers** (`port_timer.c`), once per line: the wireless adapter's reset
  waits on one.
- **BIOS** (`bios.c`), **save flash and RTC** (`save_rtc.c`: the 128 KB in
  `W1_SAVE`, the PC's clock in BCD), **frames to PNG** (`png.c`).
- **Stray NULL reads** (`port_fault.c`): the game reads through NULL now and
  then (the naming screen's cursor after its data is freed); on the GBA that
  is BIOS ROM. A SIGSEGV below 0x02000000 skips the load and gives 0.
- **Sound:** `m4a_stub.c` stands in for the engine's assembly, silent: the
  music counts as playing (the title screen returns to the intro when it
  stops), effects and cries end at once.
- **Input:** `--input FILE`, buttons by frame number;
  `common/agbport/emerald_newgame.txt` plays a new game into the house.

### Found on the way

- **The game checks buffer addresses against the GBA's RAM ranges**
  (`IsTileMapOutsideWram`): with the heap at 0x40000000 no text box was ever
  copied to VRAM. Hence `ewram_data` at 0x02000000.
- **The GBA's start-up code calls RegisterRamReset** before `AgbMain`; it
  leaves the display in forced blank, which the first register writes rely
  on. That reset must not clear KEYINPUT: zeros read as all four buttons of
  the soft-reset combination.
- **A blank save** makes the game checksum garbage lengths past the end of
  EWRAM; the mirror absorbs it.

### Still open

- **Sound:** done since (below).
- **Speed:** measured only as "keeps up at twice the GBA's speed"
  (`--period-us 8000`); not profiled.
- **Rendering:** not compared with an emulator frame by frame. One frame
  of the town showed the map twice during a scroll; the cause is not known.
- **Ruby/Sapphire and FireRed/LeafGreen:** not tried.
- **Then step 3:** the same on `w1_cpu` in Verilator.

## Step 3 on `w1_cpu`: the plan (2026-11-20)

The same port, compiled for RV32IM, on the Gen 3 image (`w1_soc` with
`HAS_AGB`, `fpga/primer25k/primer25k_top.sv` under `W1_GEN3`) in Verilator.
What changes from the PC:

**Addresses, at compile time.** The FPGA build has no MMU, so the GBA's
addresses are moved by wrapper headers. Every fixed address in the game goes
through a few macros (`REG_BASE`, `PLTT`, `VRAM`, `OAM`, `EWRAM_START`,
`IWRAM_START`, the BIOS words at 0x03007FFx); only `gpu_regs.c` uses
`REG_BASE` directly, and only with display offsets.
- **Display registers, palette, OAM:** AGB2D's window, `0x1100_0000`
  (+0x0000, +0x1000, +0x2000). `REG_BASE` points there.
- **Every other I/O register** (sound, DMA, timers, serial, keys,
  IE / IF / IME): AGB2D decodes only address bits [6:2] there, so 0xB0 would
  alias onto BG3PA. Their `REG_ADDR_*` macros are redirected to a 1 KB
  shadow in RAM, handled in software as on the PC. The redirected header is
  generated from the checkout's own `io_reg.h` at build time.
- **VRAM:** `AGB_VRAM` (`0x8100_0000`, in RAM; AGB2D's cache watches
  writes).
- **EWRAM, then IWRAM:** in RAM, in that order, so the game's "below
  IWRAM_END" checks hold.

**Hardware the port no longer fakes:** the line timing, VCOUNT and DISPSTAT
(live in AGB2D), the drawing, and VBlank / HBlank / VCount interrupts
(AGB2D's IRQ through the PLIC; the trap handler plays IntrMain).

**Still software:** DMA (copies; HBlank DMA from the HBlank interrupt, which
the port keeps enabled), the four timers (advanced in the HBlank
interrupt), the save (RAM), the clock, input, stray NULL reads (an access
fault on a load gives 0, as `port_fault.c` does on x86 — much simpler to
decode on RISC-V).

**The data dialect:** RISC-V's `.align` is a power of two and `.word` is 4
bytes, like ARM's; only the `@` comments and `.include` inlining of
`asfilter.py` are needed.

**Pieces, in order:**
1. The RV32 build links (`make pokeport_rv`), with the port layer split into
   what both builds share (BIOS, DMA, timers, m4a stand-in, misc) and what
   each owns (start-up, interrupts, memory).
2. A fast first run on a software RISC-V model with AGB2D's C model as the
   display (Spike or the repo's ISS), to find port bugs at full speed.
3. The Gen 3 SoC in Verilator (`w1_soc_tb` with `HAS_AGB`), the game loaded
   into RAM as Doom's watch build is, frames from DISP_QSPI's panel model.
   The title is about 1 000 frames in, about 1.3 G cycles at 75 MHz.
4. Then the devkit over USB-C, then the watch.

## Step 3: Emerald boots on `w1_cpu` with AGB2D (2026-11-20)

```bash
make pokeport_rv POKE=~/src/pokeemerald   # the RV32 image for the Gen 3 SoC
make pokeport_rv_sim                      # it, on the SoC in Verilator
```

**What runs:** the v2 core, AGB2D, DISP_QSPI and the panel model (`w1_soc`
with `HAS_AGB`, the testbench's `-DW1_GEN3`), the game preloaded into the
SDRAM model. It boots, AGB2D's interrupts reach the game through the PLIC,
and its lines reach the panel at 3/2: the copyright screen at frame 155,
1.29 M cycles a frame (about 1 M cycles a second in Verilator), no panel
protocol errors.

**The image:** 3.3 MB of code, 11.3 MB of data, 0.4 MB of bss: 14.6 MB,
below VRAM at `0x8100_0000`. The game's EWRAM data is 0x3CD92 of 256 KB.

**The port layer (`common/agbport/rv`):** `crt0.S`, `gen3.ld` and
`port_rv.c`, written by the big brother from a spec and reviewed: the trap
handler plays IntrMain, runs the timers and HBlank DMA in the HBlank
interrupt (which the port keeps on) and turns a fault on a low address into
a 0. The shared files (BIOS, DMA, timers, save, the m4a stand-in) find the
GBA's memory through `port_addr.h`.

**The title screen on the SoC:** a 1.5 G-cycle run (about 25 minutes in
Verilator, 1 191 frames) goes through the intro (the Game Freak logo and
its sprites), the logo, and the full title screen (Rayquaza, the clouds,
"PRESS START", its palette animation); the scripted START reaches the main
menu at frame 1 140. Every frame came from AGB2D's RTL through DISP_QSPI.

**Found on the way:**
- **Strata's dispatch was wrong** in three ways (a variable named `if`,
  interrupts raised into IF, the priority order ignored), and none of its
  MMIO pointers were volatile; both fixed in review.
- **The UART:** word accesses, and the divisor set when the boot ROM set
  none, as Doom's build does.
- **RISC-V has no 16-bit data relocation:** `mystery_gift.s` uses one for
  each special script it calls; the filter gives that file the numbers.
- **The PC port draws the copyright screen black:** its DISPCNT ends up 0
  (a queued `SetGpuReg(DISPCNT, 0)` lands after the game's direct write);
  the SoC shows the screen. Most likely the PC's line timing against the
  much faster game; not chased yet.
- **Strata's engine aborted** (exit -6, with RAM free) on the first big
  request after waking, three times; it worked after a restart.

## Sound: the m4a engine in C (2026-11-20)

The engine's ARM assembly (`m4a_1.s`) is now C, used by both builds:
`common/agbport/m4a_seq.c` (the sequencer: MPlayMain, the ply_* commands,
ply_note) and `m4a_mix.c` (the mixer: SoundMain, SoundMainRAM). On the PC,
`W1_WAV=FILE` writes what the mixer makes as an 8-bit stereo WAV at the
game's 13 379 Hz (`port_wav.c`); the intro and title music come out. The
GBA's PSG channels (CgbSound writing the sound registers) are not played.

**Written by the big brother** in five jobs: the mixer (cut off once,
finished in a second request, then one fix round), the sequencer (its first
answer fell into a loop of numbered variables; redone in three parts), and
the two uncompressed mixing loops again from a plain description.

**What review and testing found**, mostly by tracing the game's state:
- **Word copies made byte copies:** the assembly moves whole words
  (`ldr` / `str`); the C copied one field. ply_voice lost most of the
  instrument, ply_note lost the velocity and the envelope: every channel's
  volume was 0.
- **Loops off by one or the wrong shape:** MPlayMainTrack's loops visited one
  track too many; the command reader read on while a track waited and past
  a track's end; MPlayJumpTableCopy copied every second entry.
- **Memory corruption that stopped the music:** the mixer's frame position
  was taken at a DMA counter of 1 (the assembly skips 0 and 1), so it wrote
  224 samples past the PCM buffer, over the cry players; the music player
  chain stopped there. Found by wrapping each engine entry point with a check.
- **The reverb pass moved the frame pointer**, so every channel was mixed one
  frame further on than the frame sent out.
- **The register-level mixing loops wrote nothing**; rewritten from a plain
  description they work.
- **Small ones:** SoundMainBTM zeroes its 64 bytes, m4aSoundVSync uses
  32-bit DMA words, a duplicate draft function, MidiKeyToFreq's argument
  order, a sample read that cast the address instead of loading.

**Not checked yet:** whether it matches the GBA sample for sample (no
reference recording to compare against), the compressed and reversed sample
paths (Strata's register-level code, unused by the intro), the cries, and
its CPU cost on `w1_cpu` (the next Verilator run).

### Playing it, and the engine's cost (2026-11-20)

**`make pokeport_play`** opens the PC port in a window with sound (SDL2,
`common/agbport/viewer/pokeview.c`): X or Space = A, Z = B, Return = START,
Backspace = SELECT, arrows, A = L, S = R, Escape quits; the save is kept in
`build/pokeport/emerald.sav`. The game (32-bit, static) and the viewer
(64-bit, SDL2) share the frame, the keys and a sound ring through a file in
`/dev/shm` (`port_live.h`).

**The sound engine on `w1_cpu`** (the Gen 3 SoC in Verilator, the intro
music, `mcycle` around every `SoundMain` call, 793 frames):

| | cycles a frame |
|---|---|
| The frame in this configuration | about 862 000 |
| The m4a engine, average over 60 frames | 27 000 – 37 000 (3–4 %) |
| The m4a engine, longest frame | 38 906 (4.5 %) |
| All interrupts (the engine, 228 HBlanks, the game's VBlank work) | 120 000 – 135 000 (about 15 %) |

**The hiss:** the engine makes 8-bit samples at 13 379 Hz, as the GBA's
does, so an 8-bit noise floor about 28 dB under the music is part of the
sound. The reverb and the mixing loops follow the assembly; no extra noise
source was found. To compare: a rip of the game's own sound driver,
OverClocked ReMix's Emerald chiptune set (ocremix.org/chip/9102).

**First play test (the user):** a constant "prrrr" behind the music. The
game ran about 4 % slow live (its line timer re-armed after each line's
work, which added up over 228 lines), so it made sound slower than the
device played it, and the viewer fed the device just in time. Now the line
timer keeps an absolute schedule (59.70 frames a second measured) and the
viewer plays with an 80 ms cushion. Menus need A (X or Space); Enter is
START.

**Second play test:** an "electrical" buzz remained. The game's stream was
clean (the WAV, and SDL's disk-driver capture of what reached the device:
no wraparound, no clicks, no gaps). It was the system's conversion of a
13 378 Hz 8-bit stream; the viewer now converts to 48 kHz 16-bit itself,
with interpolation and a low-pass at about 7 kHz. The user confirmed the
buzz is gone.

## Step 3 on the board: Emerald runs on the FPGA (2026-11-20)

The Gen 3 image on the Tang Primer 25K devkit (`W1_GEN3_DEV`: UART0 kept
for the loader and the console; `HAS_UART1` lets the unused ESP32 link go
when room is needed). It needs `SOC_SYNTH_OPTS=-nolutram` (the small CPU
tables in flip-flops) and a lucky placement seed: seed 2 would not place,
seed 3 failed routing, **seed 1 meets 65.6 MHz against 64**.

```bash
make soc_bitstream B=build/gen3s1 SOC_ROM=loader SOC_MHZ=64 LOADER_BAUD=2000000 SOC_SEED=1 \
  SOC_SYNTH_OPTS=-nolutram TIMING_DEFS="-DW1_NO_HPM -DW1_NO_DOT4 -DW1_GEN3 -DW1_GEN3_DEV -DW1_NO_ZB -DW1_NO_XGAME -DGS_GH=2 -DW1_BTB_N=4"
make flash_soc B=build/gen3s1 SOC_ROM=loader SOC_MHZ=64
make pokeport_rv
python3 tools/w1view.py build/pokeport/rv/pokeemerald.elf --size 240x160
```

The 14.3 MB program loads in 74 s. The game runs on `w1_cpu` with AGB2D in
the FPGA and plays its built-in button script through the intro, the
title, Birch and into the naming screen; the console shows it frame by frame.

**Measured on the board** (the 1 MHz `mtime`; `mcycle` undercounts, it
skips stalled cycles):

| | |
|---|---|
| Frame rate | 50.9 fps: AGB2D's line is 5 507 cycles, right for 75 MHz, at 64 MHz |
| The m4a engine | 525–610 us a frame, 2.6–3.1 % of real time |
| All interrupts | about 15 % |

**Not there yet:** the picture. On the devkit nothing is on DISP_QSPI's
pins, and the CPU cannot read AGB2D's lines back. Next: a CPU-readable copy
of DISP_QSPI's line ring (`LINE_CAP`, one block RAM), AGB2D's line length
from the clock, and the lines streamed to `tools/w1view.py` as Doom's are.
