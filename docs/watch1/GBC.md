# Watch 1's own Game Boy Color core

Mode 2 (contract §13.5) runs Game Boy and Game Boy Color games in hardware,
on the same GW5A-25 FPGA. The plan was to adapt MiSTer's Gameboy core. It
is GPL-3.0, so this repo has its own core under `rtl/gbc/` (Apache-2.0,
like the rest). MiSTer's core was only used to measure the size of a
GBC core on our FPGA. None of its code is in this repo.

## Does a GBC core fit? (2026-11-14)

MiSTer's Gameboy core (commit `f6796f3`) was synthesized on a local copy
outside the repo, for the watch's own FPGA package:
- **Included:** the CPU, the PPU, the sound, the timer, HDMA, the link port,
  and the 32 KB WRAM, 16 KB VRAM and OAM.
- **Left out:**
  - its save states and cheat codes (our core has neither);
  - the cartridge and SDRAM interface (the shell's job);
  - the LCD colour-correction table.

Its two VHDL parts went through GHDL 7.0-dev into Verilog; it was then
synthesized with Yosys 0.70 (`synth_gowin -family gw5a -nolutram`) and placed
and routed with nextpnr-himbaechel on `GW5A-LV25MG121NC1/I0`.
- **The wrapper:** a three-pin wrapper fed every core input from a shift
  register and folded every output into one flip-flop. Nothing could be
  optimised away, so the result is an upper bound.

| | GBC core | GW5A-25 | |
|---|---|---|---|
| LUT4 | 10 888 | 23 040 | **47 %** |
| ALU | 1 052 | 17 280 | 6 % |
| DFF | 3 193 | 23 040 | 14 % |
| BSRAM | 19 | 56 | 34 % |
| Main clock | **48.9 MHz** | needed: 33.5 MHz (8 × 4.19 MHz) | passes |

**It fits, with room for the W1 shell:**
- the display streamer (about 1–2k LUTs in the HOME image);
- the PSRAM controller that holds the cartridge ROM and RAM;
- the link to the ESP32 and the save handling.

Expect about 60–70 % of the LUTs for the whole console image.

## Our own core on the FPGA (2026-11-14)

The same three-pin wrapper, the same tools and device:

| | Our core | MiSTer's | GW5A-25 |
|---|---|---|---|
| LUT4 | **10 136 (44 %)** | 10 888 (47 %) | 23 040 |
| ALU | 1 228 | 1 052 | 17 280 |
| DFF | 2 613 | 3 193 | 23 040 |
| BSRAM | **27 (48 %)** | 19 | 56 |
| Speed, 3 seeds | **41.3–43.0 MHz** | 48.9 MHz | needs 33.5 MHz |

How the block RAMs add up:
- **27 total.** WRAM takes 16, VRAM 8, and OAM, HRAM and the sprite line
  buffer one each.
- **Single-port style:** VRAM and OAM each have one write port and one read
  port. The read port is the PPU's while it draws (VRAM and OAM are locked
  to the CPU then) and the CPU's otherwise. Yosys builds a memory with a
  read-write port beside a second read port twice over (VRAM took 16 blocks
  that way).
- **Why MiSTer's uses fewer:** it keeps its WRAM in the cartridge SDRAM.
  Ours has all 32 KB inside the FPGA.

What sets the speed:
- **The CPU's read data is registered:** the address, memory and read-mux
  path and the CPU's decode are two clock periods instead of one. This
  needs `ce` at most every third clock; the shell gives one every fourth.
- **The PPU's sprite order** is picked by a 4-level tournament instead of a
  10-step chain.
- **Mode 3's length** is added up while the OAM scan finds each sprite.

The hold-time warnings nextpnr prints in this test come from the wrapper
taking its clock straight from a pin; the console image gets its clock from
the PLL on a global net.

## Our own core

Same job, written from the public hardware documentation (Pan Docs, the
CGB manuals, the Mooneye and SameBoy research). Every part is tested
against public test suites before it is used:

| Part | File | Tested with | State |
|---|---|---|---|
| SM83 CPU | `rtl/gbc/gbc_cpu.sv` | SingleStepTests sm83: all 498 000 per-instruction tests, every M-cycle's bus access, registers and memory (`make gbc_cpu_test`) | **passes all** |
| The rest of the console: memory map, WRAM / VRAM banks, HRAM, IE / IF, KEY1 double speed, joypad, serial, OAM DMA on its own bus, HDMA | `rtl/gbc/gbc_core.sv` | Blargg cpu_instrs (all 11), instr_timing, mem_timing, halt_bug, interrupt_time; Mooneye acceptance | **pass** |
| Timer and DIV | `rtl/gbc/gbc_timer.sv` | Mooneye timer tests | **all 14** |
| PPU: modes, BG / window / sprites, CGB attributes and palettes | `rtl/gbc/gbc_ppu.sv` | cgb-acid2 and dmg-acid2 | **both pixel-exact** |
| Sound: two square, wave, noise | `rtl/gbc/gbc_apu.sv` | registers and channels written from Pan Docs; not yet tested against Blargg's sound tests | first version |
| Cartridges: MBC1 (and its multicart wiring), MBC2, MBC3 with its clock, MBC5 | `rtl/gbc/gbc_cart.sv` | Mooneye MBC1 / MBC2 / MBC5 tests | **all** |
| W1 shell: the link, ROM loader, PSRAM, display at 2x, buttons, saves | `rtl/gbc/gbc_shell.sv`, `gbc_mcu.sv`, `fw/gbc_shell/` | `make gbc_console_test`: the whole console image against the board's models | **cgb-acid2 on the panel pixel-exact** |

**`make gbc_test`: all 100 public tests pass** (2026-11-14). `make gbc_deps`
fetches the ROMs, pinned (Blargg's, Matt Currie's acid2 tests, Mooneye's
build `mts-20240926-1737-443f6e1`). Mooneye tests that only apply to the
original DMG, MGB or SGB are left out: Mode 2 behaves like a CGB.

What the last 8 needed:
- **The timer** steps first in each M-cycle and the CPU's access comes
  after, as in mooneye-gb. At the M-cycle end the cycle's write lands, then
  the step for the next cycle, and reads see that step. This fixed
  `rapid_toggle` without breaking the other timer tests.
- **HALT ends in the M-cycle the interrupt is seen.** The CPU then
  dispatches straight away (IME set) or fetches on (IME clear), with the
  same timing as a loop of NOPs. That fixed four `intr_2_*` tests, which
  time STAT interrupts from a HALT wake-up.
- **Mode 3's sprite cost** follows Pan Docs' penalty algorithm: 6 dots a
  sprite, plus the wait for its BG tile's fetch (5 minus its pixel offset in
  the tile) only for the first sprite over each tile; nothing at X >= 168
  (`intr_2_mode0_timing_sprites`, every layout in it).
- **The LY=LYC flag** holds its value while the LCD is off, and the first
  line after switching on shows mode 0 instead of mode 2 (`stat_lyc_onoff`).
- **MBC1 multicarts** wire BANK2 one bit lower. The shell spots them by the
  second Nintendo logo at 40104h (the multicart test).

Blargg's `halt_bug` and `interrupt_time` show their result only on screen.
The runner checks their screenshots against the Passed screen by hash.

The full-system bench (`make gbc_sys_tb`, `tb/gbc_sys_tb.cpp`) runs any ROM:
- it prints the serial port;
- it recognises Mooneye's pass / fail registers;
- `--ppm` saves a screenshot.

It runs at about 8 frames a second of simulated time.

How the CPU works:
- **One bus access per M-cycle**, in the same pattern as the real chip, so
  the memory, PPU and timer see what real hardware sees.
- **Interrupts:** dispatch in 5 M-cycles, with the vector picked after the
  high byte of PC is pushed (a push over IE can cancel it).
- **EI:** takes effect one instruction late.
- **The HALT bug:** when HALT runs with IME clear and an interrupt already
  pending, the next opcode byte is fetched twice.
- **EI then HALT with an interrupt pending:** IME comes on with the HALT's
  fetch, so this is not the HALT bug. The interrupt is taken at once and
  returns to the HALT, which then runs again. Until 2026-11-20 the core
  treated it as the HALT bug, and the leftover flag made the handler's first
  opcode run twice. Tobu Tobu Girl crashed after its credits: its timer
  handler starts with PUSH HL, and the extra copy became the return address.
  No public test covers this; `tools/gbc_ei_halt_rom.py` makes one, which
  `make gbc_test` runs.
- **STOP:** handed to the system, which uses it for the double-speed switch.
- **Reset state:** a CGB's state after its boot ROM, so no Nintendo code is
  needed. An open boot ROM, such as SameBoy's (MIT), can be added later for
  the logo animation.

Test suites are fetched by `make gbc_deps` into `deps/` and are not part of
the repo. No game ROMs are included.

## The W1 shell (contract §13.3): the console image

The console bitstream is `fpga/watch/console_top.sv`: the watch's pins (same
`watch.cst` as HOME), the PLL, and `rtl/gbc/gbc_shell.sv` around the core.

**Two clocks.**
- **The core:** 33.33 MHz (PLL 900 / 27). An accumulator makes its exact
  8.39 MHz enable, so games run at their true speed whatever the clock is.
  (The core meets timing at about 49 MHz in the image, not at 75.)
- **Everything else:** the 75 MHz the PSRAM, NAND and display blocks were
  built for.
- **Crossings:** the cartridge port uses request and answer toggles, the
  core waiting until its byte is back. The pixels cross in a 256-entry FIFO.

**What the shell holds:**

| Block | Job |
|---|---|
| `gbc_mcu.sv` | A small RV32I (multi-cycle, no M, no CSRs, no interrupts) with 16 KB of RAM. It runs the shell firmware. It passes the 40 aligned rv32ui tests (`make gbc_mcu_test`; `fence_i` and `ma_data` left out) |
| `fw/gbc_shell/main.c` | The link's §10.5 minimum profile through the shared `common/w1link` engine. It also does the ROM loader, saves, panel set-up, frame rotation, BUTTONS and the MBC3 clock |
| UART1, NAND_CTRL, DISP_QSPI, PSRAM controller | The HOME image's blocks, at the same addresses |
| PSRAM arbiter | Four masters, by priority: the cartridge port, the frame writer, DISP_QSPI, the controller |
| Frame writer | Each pixel as RGB565 into one of three frames in PSRAM |
| `GBC_CTRL` (0x1000_5000) | RUN, CGB mode, MBC1 multicart, the header bytes, buttons, frame count, the frame for the writer, a millisecond counter, the MBC3 clock |

PSRAM layout:
- `0x000_0000` the ROM (up to 8 MB);
- `0x080_0000` the cartridge RAM (up to 128 KB), with the save's clock tail
  right after it;
- `0x090_0000` three 160 × 144 frames;
- `0x0A0_0000` a black line for clearing the panel.

**The display:**
- **2× mode:** DISP_QSPI got a SCALE2 mode (CTRL bit 4). It reads each
  framebuffer line twice and sends each pixel twice, so a 160 × 144 frame
  fills a 320 × 288 window.
- **Window:** columns 72–391, rows 88–375. The panel takes windows that start
  on an even pixel, so not the exact centre at 73 / 89.
- **No tearing:** the stream is timed from TE. The firmware shows the last
  finished frame and gives the writer the third, so a frame is never
  streamed while it is being written.

**The firmware's sequence:**
1. Set up the UART, wait for the PSRAM, initialise the panel and clear it to
   black.
2. Send HELLO (stage 2, image `GBC1`).
3. On CONSOLE_START, load the game from NAND with the §9.2 bad-block skip,
   take the save, set the header and start the core.
4. On PWR_DOWN_REQ, stop the core, send the save in SAVE_CHUNKs, let the
   last frame go out, free the display, then send PWR_DOWN_ACK.

**Save format** (D-8, the GBC console's):
- the cartridge RAM (512 bytes for MBC2);
- for MBC3 carts with a clock, the clock registers `{s, m, h, dl, dh, 0}`
  and `unix_ms` u64 at save time. On load the clock is moved on by the time
  since then.

**`make gbc_console_test`:**
- **Models:** the PSRAM, SPI NAND and panel models (`+panel_real`), plus the
  ESP32's end of the link (`tb/esp_console_dpi.sv`,
  `tb/esp_console_sim.c`, on the same link engine).
- **Script:** HELLO, CONSOLE_START with cgb-acid2 in the NAND's assets
  partition, about 11 game frames, then PWR_DOWN_REQ.
- **Pass:** no protocol errors from any model, PWR_DOWN_ACK, and the panel's
  picture equal to the reference at 2× with a black border.
- **Run time:** about 15 minutes (500 ms of watch time).
- **Saves:** the same bench with Mooneye's MBC1 RAM test (8 KB of cartridge
  RAM) sent back all 8 192 bytes in SAVE_CHUNKs in about 170 ms, then
  PWR_DOWN_ACK. The bytes are the game's writes, not the FFh the shell filled
  the RAM with.

**On the FPGA** (`make console_timing`, 5 seeds; `fpga/watch/console.sdc`
gives each PLL output its target):
- **Size:** 65.8 % of the LUTs, 49 of 56 block RAMs.
- **Core clock:** 48.5–50.6 MHz against 33.3 needed.
- **Shell clock:** 78–85 MHz on four seeds and 73.3 MHz on one (75 needed),
  so `make console_timing` still reports FAIL. The shell's slowest path is
  inside the PSRAM controller, which HOME also uses. A bitstream build picks
  one of the passing seeds.

**Starting a game (contract rev 1.24):**
1. **Pick it:** swipe up on HOME's face for the game list, read from the
   assets index (`zephyr/apps/w1_clock/src/games.c`), then tap a game. The
   ESP32's `play <asset_id>` shell command does the same from Lite mode.
2. **The swap:** HOME sends BOOT_SELECT {GBC1, asset_id, 0}, and the ESP32
   shuts HOME down (`esp32/w1esp/w1_esp.c`).
3. **Starting it:** while it owns the NAND, the ESP32 finds the game, its
   physical place (bad blocks skipped) and its save in `csave`. It loads the
   GBC1 image, and after the shell's HELLO it sends CONSOLE_START and the
   save.
4. **Playing:** touch is the game's buttons (`w1_console.c`): the D-pad on
   the left, A and B on the right, Select and Start under the game.
5. **Leaving:** hold the band over the game for 1.5 s. The ESP32 sends
   PWR_DOWN_REQ, takes the save back, writes it to `csave` with the FPGA off,
   and boots HOME again (or stays in Lite mode, if the game was started from
   there).
6. **The NAND image:** `tools/w1_assets.py` packs your own ROM dumps into the
   assets partition.

**Tests:** `make esp_host_test` runs the whole session against a fake board
and shell:
- the start from Lite mode, with a 32 KB save sent in;
- the exit, with the new save written and read back, then HOME again;
- a start from HOME's BOOT_SELECT past a bad block, staying off afterwards;
- an unknown game;
- the touch zones and the exit gesture.

The shell's side is `make gbc_console_test`. The two have not yet been run
together: the real ESP32 firmware against the console image.

**Not done yet:**
- **Sound:** the core makes it, but no link message carries it to the
  ESP32's speaker yet (D-8).
- **The NAND:** read on one line at 18.75 MHz (about 2.5 ms a page). Quad
  reads would make an 8 MB game load in under a second.
- **Suspend and resume** (after bring-up): leaving a game today keeps only
  what the game saved itself, so anything since the last in-game save is
  lost. Play is meant to come in short sessions, so the shell should keep
  the whole console state on exit and restore it on the next start, back
  mid-battle where you left.
  - **The state:** WRAM, VRAM, OAM, HRAM, the CPU, PPU, APU and timer
    registers, the MBC banks and the cartridge clock, plus the cartridge
    RAM.
  - **Hardware:** a read-out and reload path in the core, a few hundred LUTs.
  - **Firmware:** the shell copies the state to and from PSRAM, and it goes
    to NAND with the save.


## On the devkit: played from a PC over USB-C (2026-11-14)

The Tang Primer 25K devkit has no NAND, no AMOLED and no ESP32, so the
watch's console image can't run there as it is. `rtl/gbc/gbc_dev.sv` is the
same core in a smaller shell where the PC does those three jobs over the
Dock's USB-C serial port: it sends the ROM and the save, sends the buttons,
and shows the picture. It has no controller and no firmware; the serial
protocol is all hardware.

**Playing:**
```
make flash_gbc_dev
python3 tools/gbc_dev.py play pokemon_crystal.gbc
```
Then open http://localhost:8770:
- **Keys:** arrows are the D-pad, X is A, Z is B, Enter is Start,
  Backspace or right Shift is Select. A gamepad works too.
- **Saves:** go to `pokemon_crystal.sav` beside the ROM every minute, and on
  quit (Ctrl-C or the page's button). They use the watch's save format
  (cartridge RAM, then the MBC3 clock and the time it was saved), so the
  same file can later go into the watch's `csave`.
- **Loading time:** a 2 MB game takes about 11 s at 2 Mbaud.
  `--no-upload` skips sending the ROM again while the board is still
  powered.

**How it works:**
- **Clock and memory:** one 36 MHz clock (the core meets 41 MHz). The
  Dock's SDRAM module holds the ROM, the cartridge RAM and three frames, at
  the PSRAM's offsets.
- **Frames:** the frame writer stores two pixels per word, triple-buffered.
- **Lines:** the streamer goes through the last finished frame a line at a
  time. It sends a line only when its CRC changed since it last went out,
  run-length coded: 2 bytes a pixel, 3 bytes for a run of up to 256.
  - Each pass also resends one line whatever its CRC, so a lost packet
    heals within 144 passes.
  - A still screen costs nothing.
  - A scrolling screen is limited by the serial port. At 2 Mbaud the worst
    case is 4.3 frames a second (no two neighbouring pixels alike: 326 bytes
    a line). Flat areas go faster, and cgb-acid2 takes 25 bytes a line. The
    game still runs at full speed; you just see fewer of its frames.
- **Faster ports:** `make flash_gbc_dev GBC_DEV_BAUD=3000000` (or 4000000,
  6000000) with `--baud` to match, if the Dock's USB chip keeps up.
- **Packets:** start with `W1`, are checked by CRC-16, and get an answer
  (`gbc_dev.sv` lists them). ROM chunks are sent again if an answer doesn't
  come.

**On the FPGA** (`make gbc_dev_bitstream`, seed 1): 55 % of the LUTs, 53 of
56 block RAMs, 46.4 MHz after routing against the 36 needed.

**Tests:** `make gbc_dev_test` sends cgb-acid2 and dmg-acid2 to the design
over its serial pin, with the Dock's SDRAM model. The lines that come back,
decoded by the same `gbc_dev.py`, must rebuild the reference screenshot
exactly. It also reads the ROM header back over the port. About 25 s.

**A bug the bench found:** the core must see CGB mode during reset. The
object priority (OPRI) is set from it then. The PC's start command sets
the mode and RUN together, so the shell keeps the core in reset for three
more cycles. Without this, cgb-acid2 drew 12 pixels of the left eye wrong.

**Not done yet:**
- **Sound:** none on the devkit.
- **The picture:** 15-bit colour, so a per-line palette of the up to 16
  colours a line shows would cut a moving screen to about a third. That is
  worth doing if 2 Mbaud feels slow.
