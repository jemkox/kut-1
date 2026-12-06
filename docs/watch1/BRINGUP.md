# Bringing up Watch 1 on the Tang Primer 25K

Each step proves one layer before the next one depends on it. Do them in
order, and don't skip ahead when a step fails: a CPU problem and a clock
problem look the same from the outside.

| Step | Proves | Command | You should see |
|---|---|---|---|
| 1 | Tools, bitstream, programming | `make flash STEP=blink` | READY blinking, 4× faster while S1 is held (DONE stays lit) |
| 2 | Clock and the serial link to the PC, both ways | `make flash STEP=uart_hello` | One line per second in the terminal; what you type comes back |
| 3 | The PLL makes 75 MHz | `make flash STEP=pll_check` | `PLL 75 MHz: 047868C0 (want 047868C0) lock=1` every second |
| 4 | The CPU, boot ROM, caches, bus, SDRAM, timer interrupt | `make soc_bitstream` then `make flash_soc` | `W1 SoC` then `PASS` |
| 5 | Programs over USB; all 30 MB of the SDRAM | `make soc_bitstream SOC_ROM=loader`, `make flash_soc SOC_ROM=loader`, `make load` | `SDRAM PASS 30656 KB` |
| 6 | Speed on real silicon; Zephyr | `make load PROG=coremark`, `make load ELF=...` | `CoreMark 1.0 : ...` close to 248; `W1 ZEPHYR PASS` |
| 7 | The watch RAM's DDR pins and 90° clock | two jumper wires, `make flash STEP=ddr_loop` | `DDR p0 ... p1 ... PASS` |
| 8 | The GBC core on silicon, played from the PC | `make flash_gbc_dev`, `tools/gbc_dev.py play ROM` | The game in the browser |
| 9 | The RISC-V CPU running Doom | the 64 MHz loader SoC, `make doom_board`, `tools/w1view.py ELF` | `timed 5026 gametics ...`; Doom in the browser |
| 10 | The ESP32 loads the FPGA over SSPI, as on the watch (D-4) | six wires, `make esp32_sspi_load`, `west flash -d build/esp32_sspi`, `sspi load` | `id 0001281B: GW5A-25`, then the blinking design from the ESP32 |

## Before you start

- **Hardware:** the Primer 25K module seated in the Dock, and the SDRAM module
  on the Dock's 40-pin header (J3). Connect the Dock's **USB-C debug port** to
  the PC. Nothing else is needed for steps 1–4.
- **Tools:** everything comes from the OSS CAD Suite already in
  `~/tools/oss-cad-suite-20261027`: yosys, nextpnr-himbaechel, gowin_pack
  (Apicula) and openFPGALoader.
- **Check the board is seen:** `~/tools/oss-cad-suite-20261027/bin/openFPGALoader --detect`.
  It should report a GW5A-25. If it says "permission denied", run it once
  with `sudo` to confirm the board works, then install openFPGALoader's udev
  rules so you don't need `sudo`.
- **Serial terminal** for steps 2–4: `picocom -b 115200 /dev/ttyUSB1`
  (quit with Ctrl-A Ctrl-X). The Dock's USB chip shows up as two ports; the
  UART is usually the second one. Check with `ls /dev/ttyUSB*`.

`make flash ...` loads the design into the FPGA's configuration memory: it
starts at once and is gone when you unplug the board. Add `FLASH=1` to write
it to the on-board flash instead, so it survives power-off. Use that only
once a design works.

## Fitting the SDRAM module (Tang SDRAM V1.3)

Unplug the USB first. A reversed module puts 5 V and ground on the wrong
pins, and both directions fit mechanically.
- **The chips face up**: the side printed "THIS SIDE FACES DOWNWARD" goes
  toward the Dock.
- **Pin 1 to pin 1.** The Dock's pin 1 is at the header's USB-A end, on the
  inner row (the "1" and "2" by the MODE button; the square pad on the
  back, where every pin is labelled with its ball). The module prints "1"
  and "2" at one end of its chip side.
- That leaves **the module sticking out past the Dock's edge**, away from
  the FPGA, like a shelf. Lying over the Dock instead puts its pin 1 on the
  Dock's pin 40.
- The module carries two Winbond W9825G6KH-6.

## Results on the real board (2026-11-19)

| Step | Result |
|---|---|
| 1 | Programs (GW5A-25 found, idcode 0x1281b). READY blinks; DONE stays lit; the buttons needed pull-downs (below) |
| 2 | `Watch 1 bring-up: UART OK 115200` once a second on `/dev/ttyUSB1` (the Debugger's interface 1), and the echo works |
| 3 | `PLL 75 MHz: 047868C0 (want 047868C0) lock=1`: exact |
| 4 | `W1 SoC` / `PASS` at 75 MHz (the build routed at 77.66 MHz), with the SDRAM module fitted as above. **This did not prove the SDRAM** (below) |
| 5 | `SDRAM PASS 30656 KB in 470 M` cycles: all four passes over the whole 30 MB (after the DQ12 fix below) |
| 6 | CoreMark **234.74** (3.13 per MHz), `Correct operation validated`, all CRCs right, matching the SoC simulation's 235; Zephyr 4.2 `W1 ZEPHYR PASS` (sleeps 6 ms, 6 timer callbacks, 20 thread rounds, TCM) |
| 7 | `DDR p0 D=07 err=00000 hits=1 ck=FF/00  p1 D=07 err=00000 hits=1 ck=00/FF  PASS` every second: both halves pass (the guide's example shows the ck pairs the other way round, which is equally right); two male-to-male jumpers on J4's top row at the USB-C end, G11–D11 and B11–C11 |
| 8 | cgb-acid2 matches its reference; Blargg's cpu_instrs passes; Tobu Tobu Girl Deluxe (256 KB, MBC1) plays at 57-60 fps with the buttons working, after two fixes (below). Lost packets show up in `bad packets` (about 400 in the first minute at 2 Mbaud); the picture heals by itself |
| SDRAM probe | First: 148 760 of 262 144 words wrong, always bit 12 of a half-word (DQ12) in both directions. After releasing the I2C configuration pins: 0 wrong, bytes and halves right |

**DQ12 and the I2C configuration pins.** The self-test's RAM check (step 4,
check 2) writes 64 words and reads them back from the cache, so it never
reaches the chips. Programs loaded into SDRAM then never ran. The SDRAM
probe (`make soc_bitstream SOC_ROM=probe`, then `make flash_soc
SOC_ROM=probe`; `tests/soc/sdram_probe.S`) runs from the boot ROM, writes
1 MB, far more than the caches, and reads it back: DQ12, on ball B2, floated.
B2 is one of the GW5A's I2C configuration pins, which stay reserved unless
both nextpnr (`--vopt i2c_as_gpio`) and gowin_pack (`--i2c_as_gpio`)
release them; the Makefile now does for every Primer 25K design with the
SDRAM (`PRIMER_PNR_PINS`, `PRIMER_PACK_PINS`). LiteX's board file releases
them too, with the comment "SDRAM / J3".

**The loader writes whole words** since then (`tests/soc/boot_loader.S`):
it gathers four bytes and stores a word, so loading a program no longer
depends on the RAM's byte masks; the program it loads tests those.

**Placement seeds:** with the loader or the probe in the ROM, seed 1 did not
place at 75 MHz; seeds 2 and 3 did (80.92 and 77.07 MHz). Running two seeds
at once, each with its own `B=`, saves a round.

**Step 8's two fixes (2026-11-20).**
- *The SDRAM read capture at 36 MHz.* The cartridge read back with each
  32-bit word's low half-word replaced by its high one: the capture came a
  clock too late. The SoC at 75 MHz is right with `RD_EXTRA` 0; the console
  at 36 MHz needs -1, now the default (`GBC_DEV_RD_EXTRA` in the Makefile).
  Then a 256 KB cartridge reads back with 0 bytes wrong, also while the game
  runs. `tb/gbc_dev_tb.sv` built with `-DSD_RD_EARLY=1` simulates the board's
  timing (the SDRAM model answers an edge early and the controller reads a
  clock early); acid2 and Tobu both pass that way.
- *A CPU bug: EI then HALT with an interrupt pending* (docs/watch1/GBC.md,
  "How the CPU works"). The game crashed after its credits in simulation as
  well; the earlier simulation runs stopped before that point.

The SoC's SDRAM probe at 50 MHz showed bit errors on DQ11-13 too, so the
right capture point depends on the clock: a new clock for the SDRAM needs
the probe again.

Reading the serial port without a terminal (`picocom` was not installed):
`python3` with pyserial opened `/dev/ttyUSB1` at 115200 and read the lines;
plain `stty` + `cat` showed nothing.

## Step 1: blink

```
make flash STEP=blink
```

Expected: READY blinks at about 0.75 Hz, four times faster while S1 is
held. DONE stays lit.

**Measured on the board (2026-11-19):**
- **The buttons are high while pressed** and have no resistor on the Dock,
  so every design gives them a pull-down (`PULL_MODE=DOWN`) and reads
  pressed as 1. The first version assumed the opposite (low while pressed,
  pull-up), and the buttons did nothing; with no pull at all they float.
- **DONE cannot be used as an LED** with the open toolchain: it stays lit
  even with every `*_as_gpio` option LiteX uses (`--cpu_as_gpio`,
  `--i2c_as_gpio`, `--mspi_as_gpio`, `--sspi_as_gpio` in `gowin_pack`, and
  `sspi_as_gpio`/`i2c_as_gpio` given to nextpnr as well, which `gowin_pack`
  insists on for those two). Nothing here needs it; READY carries the
  signals.

If nothing blinks:
- Does `openFPGALoader --detect` see the chip? If not, it's the cable, the
  port (use the debug port) or permissions.
- If it programs but no LED blinks: the LEDs share the FPGA's READY and DONE
  pins, which only become normal pins with `gowin_pack --ready_as_gpio
  --done_as_gpio` (the Makefile does this). Tell me the exact output.

## Step 2: UART hello

```
make flash STEP=uart_hello
picocom -b 115200 /dev/ttyUSB1
```

Expected: `Watch 1 bring-up: UART OK 115200` once a second, and every key you
press echoes back. READY toggles once per line, DONE once per received
character.

If you see garbage: wrong baud rate in the terminal, or the wrong port. If
you see nothing at all: try the other `/dev/ttyUSB*` port.

## Step 3: PLL check

```
make flash STEP=pll_check
```

Expected, once a second:

```
PLL 75 MHz: 047868C0 (want 047868C0) lock=1
```

That hex number is how many 75 MHz cycles fit into one second of the 50 MHz
oscillator; 047868C0 is exactly 75 000 000. A value within a few counts is
fine. READY (from 75 MHz) and DONE (from 50 MHz) should blink in step.

If the number is far off or `lock=0`: the open-source toolchain's GW5A PLL
support is new, and this is the step most likely to fail. Send me the line.
Step 4 can then run without the PLL at 50 MHz (`SOC_MHZ=50`, below), which
is still a full test of the CPU.

## Step 4: the SoC self-test

```
make soc_bitstream          # takes about 8 minutes
make flash_soc
picocom -b 115200 /dev/ttyUSB1
```

Press **S2** (the reset button) after the terminal is open to rerun the test.

Expected:

```
W1 SoC
PASS
```

The boot ROM's self-test (`tests/soc/soc_selftest.S`, board build) checks:
1. the SoC ID register;
2. writing and reading back RAM through the caches (this is the SDRAM);
3. uncached write ordering;
4. a bus error on an unmapped address;
5. a timer interrupt.

The display DMA test (step 6 of the simulation version) is left out: the
FPGA build has no display DMA. After `PASS` the CPU stops on purpose.

If it prints `FAIL <n>`, `n` is the check that failed; send me the number.
If nothing appears at all, try the 50 MHz build:

```
make soc_bitstream SOC_MHZ=50 SOC_SEED=2
make flash_soc SOC_MHZ=50
```

(Seed 2 because seed 1 doesn't place for the 50 MHz build; the 75 MHz build
places with the default seed 1 and reaches 81.56 MHz after routing. The 50
MHz one reaches 78.93 MHz.)

If 50 MHz works and 75 MHz doesn't, the problem is the PLL or timing, not
the CPU.

If a build stops with `Unable to find legal placement`, the chip is nearly
full and that placement attempt failed. Run it again with another seed,
for example `make soc_bitstream SOC_SEED=2`.

The HOME image (contract §13.1: `DOT4` and the framebuffer display
streamer, no GFX engine) builds with `make soc_bitstream_home`; on
2026-11-13 seeds 3 and 5 did not place and `SOC_SEED=6` did (76.5 MHz), so
start with `make soc_bitstream_home SOC_SEED=6`. Its file is
`build/home/socbit/w1_soc_75mhz.fs` (`make flash_soc B=build/home`).

## Step 5: the program loader and the full SDRAM test

From here on the boot ROM holds a serial loader instead of the self-test
(`tests/soc/boot_loader.S`): it prints `W1 loader ready`, takes a program
over the same USB serial port at 115200 baud, checks its CRC-32 and runs it.
`tools/w1load.py` is the PC side. Close picocom first: the port can only be
open once.

```
make soc_bitstream SOC_ROM=loader      # about 8 minutes, once
make flash_soc SOC_ROM=loader
make load                              # sends the SDRAM test
```

Expected (sending 20 KB takes about 2 seconds, the test about a minute):

```
W1 loader ready
OK
SDRAM test 0x80010000..0x81E00000
1 address  ok
2 inverted ok
3 random   ok
4 lanes    ok
SDRAM PASS 30656 KB in ... M cycles
```

The four passes write every word of the RAM between the program and its
stack and read it back: each word's own address (address lines), the
inverted address (every data bit both ways), a pseudo-random sequence, then
bytes and halfwords (the byte enables). On a failure it prints the address,
what it wrote and what it read; send me those lines.

`make load` waits up to 10 seconds for the prompt. If it says `no prompt
seen`, press S2 and run it again. `OK` and then nothing means the program
was received but doesn't run; `BAD CRC` means bytes were lost on the way
(another USB port, or `LOADER_BAUD=57600` in both the bitstream and the
load). The port is `/dev/ttyUSB1` unless you give `PORT=...`. Quit with
Ctrl-C.

## Step 6: CoreMark and Zephyr on the board

```
make load PROG=coremark
```

It runs 3100 iterations, about 12 seconds at 75 MHz (CoreMark needs at
least 10 for a valid result), then prints its report. Expected: `Correct
operation validated` and `CoreMark 1.0 :` between about 235 and 248. The
core with an ideal 5-cycle memory gives 248 (3.31 per MHz, `make CPU=v2
coremark`); the whole SoC with the SDRAM model gives 235 (3.13 per MHz,
`make gfx_bench`, a short run where cold caches weigh more).

If you used the 50 MHz build in step 4, add `SOC_MHZ=50` to every command in
steps 5 and 6 (`make soc_bitstream SOC_ROM=loader SOC_MHZ=50 SOC_SEED=2`,
`make flash_soc SOC_ROM=loader SOC_MHZ=50`, `make load SOC_MHZ=50
PROG=...`), so the programs know their clock. Expected CoreMark there: about
157–165 (3.13–3.31 per MHz).

Zephyr goes the same way. Build the self-test for the board once
(`make zephyr_boards` builds it with the board `w1_primer25k`), then send
it:

```
make load ELF=build/zboards/w1_primer25k_w1_selftest/zephyr/zephyr.elf
```

Expected: `*** Booting Zephyr OS build v4.2.0 ***`, the self-test's lines
and `W1 ZEPHYR PASS`. Its timings are real milliseconds on the board (in
simulation they run about 9 times faster). Zephyr images assume 75 MHz, so this
one needs the 75 MHz bitstream.

`make loader_test` runs this whole path in simulation (the loader ROM, the
packet fed into the UART, the SDRAM test and a short CoreMark).

## Step 7: the watch RAM's DDR pins (two jumper wires)

The watch's 64 MB PSRAM runs on DDR output registers and a second clock
shifted by 90° (`docs/watch1/PSRAM.md`). The simulation can't prove the
GW5A does both the way the open-source tools set them up; this step does,
using the PSRAM's own pin logic (`rtl/soc/psram_phy.sv`).

**Wiring.** On the Dock's PMOD header J4, put two male-to-male jumper
wires between **pin 1 and pin 2**, and between **pin 3 and pin 4**. Pins 1–4
are the four signal pins of the top row; pin 5 is GND and pin 6 is 3.3 V.
Never jumper to those two. (The Dock's PMOD headers are sockets, so the
wires need pins at both ends; on the back, J4's two rows are labelled
G11 D11 B11 C11 GND 3V3 and G10 D10 B10 C10 GND 3V3.)

```
make flash STEP=ddr_loop
picocom -b 115200 /dev/ttyUSB1
```

Expected, once a second:

```
DDR p0 D=03 err=00000 hits=1 ck=00/FF  p1 D=03 err=00000 hits=1 ck=FF/00  PASS
```

Each half of the line is one of the two ways the PSRAM's read data can be
sampled:
- **D** is the delay in half clock cycles at which the bits came back
  exactly as sent. Any value is fine; it depends on the wire.
- **err** is how many bits were wrong at that delay over a million cycles;
  it should be 00000.
- **hits** is how many delays read back cleanly. **1** is right: exactly one.
- **ck** says how often each sample saw the clock high (FF always, 00
  never). FF/00 or 00/FF in at least one half shows the clock is offset from
  the data.

`PASS` needs one half with err=00000 and hits=1; that's what the PSRAM
calibration needs. READY blinks while it passes, DONE while it fails.

With no wires, or the wrong pins, it prints `hits=0 ... FAIL`. If one half
passes and the other doesn't, that's fine: calibration keeps the half that
works. Send me the line either way. `make ddr_loop_test` runs the same check
in simulation.

## Step 8: Game Boy Color games from your PC

Needs only the Dock and its SDRAM module, as in step 4. Close picocom first.

```
make flash_gbc_dev                 # builds the bitstream the first time (a few minutes)
python3 tools/gbc_dev.py play your_game.gbc
```

Open http://localhost:8770. You should see the game's title screen within a
second of `loaded ...` (Tobu Tobu Girl shows its logo and credits first). The arrow keys, X, Z, Enter and Backspace are the
buttons. The Dock's READY LED blinks while the game runs (it's steady once
the SDRAM is ready, before a game starts).

- **`the board did not answer 's'`:** wait two seconds after flashing and
  try again; check the port (`--port /dev/ttyUSB0`). If the step 2 design
  then prints nothing either, the Dock's USB chip has locked up: unplug the
  USB-C cable for a few seconds.
- **The Dock's USB chip locks up** (Sipeed's "USB Debugger", a BL702 that
  presents itself as an FT2232D) when the board keeps sending with nobody
  reading: four times on 2026-11-20, after a player was closed mid-stream.
  Its serial side then passes nothing, while JTAG flashing still works;
  only unplugging the USB-C cable brings it back. So the board stops the
  picture when the PC goes quiet (1 s on the GBC devkit, 0.5 s for Doom),
  and the PC programs stop it and read until the line is quiet before they
  close, on Ctrl+C or a kill. Checked on the board: a killed `w1view.py`
  exits in 0.4 s and a killed `gbc_dev.py play` in 0.2 s (saving the game),
  and both links work after 30 s with the port closed. Two of the lockups
  also followed setting the port to 1 Mbaud: stay at 2 Mbaud or 115200.
- **`... SDRAM is not ready`:** check that the SDRAM module is seated.
- **`bad packets` going up:** the USB chip drops bytes in bursts at 2 Mbaud
  (about 5 % of lines in a scrolling scene). The page asks the board for the
  lines around each lost packet again (`'z' y0 y1`), so a damaged line is
  redrawn a frame later instead of staying wrong.

`make gbc_dev_test` runs the same path in simulation.

## Step 9: Doom on the RISC-V CPU

The SoC (step 5's loader build) at 64 MHz instead of 75, where UART divisor 2
is exactly 2 Mbaud, a rate the Dock's USB chip takes; Doom (the shareware
WAD, not in the repo: `WAD_SRC=path/to/doom1.wad`) is linked into one 4.7 MB
program that the loader takes in 25 s.

```
make soc_bitstream SOC_ROM=loader SOC_MHZ=64 LOADER_BAUD=2000000 SOC_SEED=2
make flash_soc SOC_ROM=loader SOC_MHZ=64
make doom_board WAD_SRC=path/to/doom1.wad
python3 tools/w1view.py build/doomb/doom_timedemo.elf    # the CPU's speed
python3 tools/w1view.py build/doomb/doom_play.elf        # play: localhost:8771
```

Flash again before each program (the loader runs once after reset). The
timedemo prints `timed 5026 gametics in N realtics (F fps)` after about
2.5 minutes. To play: arrows, Ctrl fires, Space opens doors, Shift runs, Esc
and Enter for the menu.

**Results (2026-11-20, 64 MHz, `timedemo demo1`, every frame drawn):**

| Build | fps |
|---|---|
| doomgeneric as it comes | 16.1 |
| no 32-bit copy of each frame (`W1_NO_RGBA`: the board sends the 8-bit picture) | 31.3 |
| + the hot renderer in the ITCM (`W1_TCM`, `doom/itcm_board.ld`, 7.4 of 8 KB) | 32.6 |
| + the stack in the DTCM (the default) | **34.2** |
| the same with `-O3` | 34.5 (not kept: within the run-to-run spread) |

A shift-and-subtract `FixedDiv` instead of libgcc's 64-bit divide was not
faster (28.8 and 33.1 fps against 31.3 and 32.6): code layout moves the
results by a few percent, so only changes worth more than that count.
75 MHz would add about 17 %, with a loader at 115200 baud (7 minutes).

**The picture:** 160 x 100, 8-bit with the palette, only the lines that
changed, queued for the UART interrupt so the CPU keeps rendering (the game
runs at about 29 fps while it streams). The board sends at most 48 KB/s:
the USB chip dropped 21 % of the lines at 80 KB/s and none at 40, 48 or 50.

The page's button switches to 320 x 200 (and back) from the next frame. It
is the same 48 KB/s, so a moving scene shows about 1.5 frames a second
against about 10 at 160 x 100. Better compression doesn't rescue it:
on real frames, PackBits needs about 50 KB a full frame and zlib at its
best on a whole frame (too slow for the board anyway) 19 KB, still only
2.5 fps. Full resolution at speed needs a faster link than the Dock's USB
chip: a USB-serial adapter on a PMOD (3-12 Mbaud) or a DVI PMOD.

**On the watch** none of that applies: `make doom_watch` builds Doom for
the HOME image, which has DISP_QSPI. Each frame goes through the palette
into one of two RGB565 framebuffers and out to the panel, the full
320 x 200 unscaled in the middle of the 466 x 466 screen (its diagonal, 377
pixels, fits the round panel), the rest black. `make doom_watch_sim` runs it
on the HOME image with the panel model, straight into E1M1, and saves what
the panel shows as `build/doomb/watch_panel.png`. Checked 2026-11-20: 12
frames to the panel model with no protocol errors; the last one is
`docs/doom/watch_panel_e1m1.png`. The watch's buttons and touch are not
wired to Doom yet; keys still come over UART0.

## Step 10: the ESP32 loads the FPGA over SSPI (D-4)

The watch has no flash for the FPGA: the ESP32 writes each bitstream into
it over SSPI (contract §8 step 5). On the MG121N, SSPI uses the same four
balls as JTAG (UG704: `SSPI_CLK|TCK`, `SSPI_CSN|TMS`, `SSPI_SI|TDI`,
`SSPI_SO|TDO`), and the Dock brings them out on **J7**, the 2×4 header by
its USB-C port, next to the BL616 debugger that drives them. Sipeed's note
on the Dock schematic: tie `BL616_EN` to GND to use an outside JTAG
probe. That holds the BL616 in reset, so it lets go of the lines (and the
Dock's USB programming and serial port go quiet until it is removed).
RECONFIG_N, DONE and READY reach no header on the Dock (only J2 and the two
LEDs); SSPI's own Erase SRAM and Read Status stand in for them.

| Waveshare left header | Dock J7 hole (labelled on the back) | GW5A |
|---|---|---|
| IO1 (left header, right column, 1st) | TCK | SSPI clock |
| IO39 (right header, left column, 5th) | TDI | SSPI data in |
| IO18 (right header, left column, last) | TMS | SSPI chip select |
| IO6 (left header, right column, 5th) | TDO | SSPI data out |
| — | EN to GND | `BL616_EN` low |

No two used sockets are neighbours, so the jumper housings fit. Not IO45 or IO46: strapping pins (IO45 sets the flash voltage at reset, and TMS has a pull-up). Ground comes
through the UART link's GND wire. J7 has no pins fitted: push male
jumpers into its plated holes from the back (the labels are there), leaned
so they touch the ring, and tape them; a neighbour that won't fit beside
another goes in from the front. Leave 5V and 3V3 empty.

Both boards are 3.3 V.

```
make esp32_sspi_load            # blink as raw bytes (tools/fs2bin.py) inside the ESP32 app
west flash -d build/esp32_sspi  # in ~/tools/zephyr-venv
python3 -m serial.tools.miniterm /dev/ttyACM0 115200
sspi id                         # id 0001281B: GW5A-25
sspi status                     # DONE while the flash's design runs
sspi load                       # Erase SRAM, Write Data; then DONE again, and READY blinks
```

`sspi pins` checks each wire with the Dock's own resistors (TDO and TCK are
pulled down, TDI and TMS up), and `sspi jtag` reads the ID over JTAG on the
same four wires: JTAG always answers, so it tells a wiring fault from SSPI
staying silent. First run (2026-12-04, press-fit jumpers): all four wires
touch, JTAG reads `0001281B` (GW5A-25), and SSPI reads `00000000` while the
Dock's flash design runs, as expected if the MG121N listens on SSPI only
after its fixed MSPI start finds no flash (contract rev 1.18). The test of
that: the Dock's flash erased, then a power cycle. Result: JTAG status
`16020238` (bit 17 SSPI mode, bit 3 an error: the empty flash's timeout,
bit 13 DONE clear), so the fall from MSPI to SSPI happens. SSPI still
reads 0, by SPI2 and clocked by hand (`sspi bbid`, both edges), because
the module wires **SSPI_WPN (E2) to its 50 MHz oscillator** through 10 nF
(net `CLK`), and UG704 makes SSPI invalid while WPN is low. SSPI cannot work
on this module; the watch board pulls E2 high (`PCB_PLAN.md`). The ESP32
loading over JTAG on the same four balls is the devkit's test of the path.

`sspi jload` does it: openFPGALoader's GW5A SRAM sequence (`src/gowin.cpp`:
RELOAD, the recovery after a timeout, SRAM erased twice, CONFIG_ENABLE,
INIT_ADDR, XFER_WRITE and the `.fs` bits in order, the header's checksum
between 0Ah and 08h, CONFIG_DISABLE), clocked by hand. **Result
(2026-12-04): blink, 741 958 bytes in 8.9 s, status `76026238`, DONE set.**
The ESP32 configures the GW5A on the watch's four configuration balls. On
the watch, SSPI at 20 MHz should take about 0.3 s; JTAG by hand stays the
fallback (a faster one would use SPI2's clock and data with TMS by hand).

**The checksum (2026-12-05).** The loads above reached DONE but the design
never ran: READY stayed lit instead of blinking, and the status lacked
bit 14 (Security Final) and bit 30 (Wakeup Done). openFPGALoader, loading the
same blink from the same cold, empty-flash FPGA, got `76026238` and printed
`checksum 0x2ef7`, where the loader had sent the `.fs` header's
`//CheckSum: 0x3FB0`. The word after IR 0Ah is openFPGALoader's own sum
(`src/fsparser.cpp`): the configuration lines after the 3Bh header line,
each without its last 8 bytes with CRC on, as 16-bit big-endian words mod
65536. `tools/gowin_checksum.py` computes it (blink `2EF7`, Balatro `8AFB`,
the devkit GB console `D945`), and the packing tools use it.

**Re-run before the board order (2026-12-06).** After a power cycle with
the Dock's flash still empty, `dk` read `0001281B` (GW5A-25) and status
`16020238`: the fall from MSPI to SSPI happens on every cold start, as the
watch needs. The ESP32 then loaded the Game Boy console's design (921 797
bytes) over the four wires in 1 587 ms. Loaded into a warm FPGA (one this
session had already loaded and erased) it reached DONE (`36002238`) but
never woke, and the console stayed silent on the UART. From cold, after
the Dock's USB-C was unplugged for a few seconds: 1 588 ms, `76026238`
(Wakeup Done), Cgb-Acid2's ROM in 180 ms, ~59.6 fps, 0 bad packets. So
power-cycle the Dock before each load test: the watch powers the FPGA off
between designs, which is the same as a cold start.
The watch board's FPGA design with the clock moved to L4 (an edge global
clock ball; F7 could not be routed out) places and routes at 78.6 MHz
against the 75 MHz gate (`make watch_timing`).

`sspi clk HZ` changes the clock (10 MHz to start, for jumper wires).
`SSPI_FS=other.fs` builds another design in. To go back: take the wire off
J7 pin 8 and power-cycle the Dock (its flash design runs again). Put the
Balatro ESP32 app back with
`west flash -d ~/agent-workspace/balatro-port/build/esp32`.

## What each file is

| File | What it is |
|---|---|
| `fpga/primer25k/bringup/bringup.cst` | Pins for steps 1–3: clock, S1, UART, both LEDs |
| `fpga/primer25k/bringup/blink.sv` | Step 1 |
| `fpga/primer25k/bringup/uart_bringup.sv` | A small UART transmitter and receiver |
| `fpga/primer25k/bringup/uart_hello.sv` | Step 2 |
| `fpga/primer25k/bringup/pll_check.sv` | Step 3: PLLA settings and the frequency counter |
| `fpga/primer25k/primer25k_top.sv` | Step 4: the SoC, the PLL and the reset |
| `fpga/primer25k/primer25k_soc.cst` | Step 4 pins, including the SDRAM and the display on PMOD J4 |
| `tests/soc/boot_loader.S` | Steps 5–6: the boot ROM's serial loader |
| `tools/w1load.py` | Steps 5–6: sends a program to the loader and shows its output |
| `fpga/primer25k/bringup/ddr_loop.sv` | Step 7: the PSRAM PHY with two jumper wires |
| `bench/soc/sdram_test.c` | Step 5 |
| `fpga/primer25k/console_dev_top.sv`, `console_dev.cst` | Step 8: the GBC console on the devkit |
| `rtl/gbc/gbc_dev.sv`, `tools/gbc_dev.py` | Step 8: its shell and the PC side |

The pins were checked against Sipeed's own examples and LiteX's definition
of the Dock. The buttons are active-low (pressed = 0), and the LEDs are on
the FPGA's READY (E8) and DONE (D7) pins.

## Report back

For each step, tell me what you saw: a photo of the LEDs, or the terminal
lines copied as text. A failure with the exact output is just as useful as
a pass.
