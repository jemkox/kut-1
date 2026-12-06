# Zephyr on the Watch 1 FPGA SoC

Status (2026-11-11): Zephyr 4.2.0 boots on the SoC in Verilator and passes
the timer/interrupt/thread self-test. No hardware yet.

## Layout

`zephyr/` in this repo is a Zephyr module (`zephyr/module.yml`):

| Path | What |
|---|---|
| `soc/watch1/w1/` | SoC `w1`: RV32IM + Zicsr + Zifencei, machine mode, no A or C, PLIC as the second interrupt level (sources 1–7) |
| `dts/riscv/watch1/w1.dtsi` | contract §4/§6: CPU, 1 MHz `riscv,machine-timer` (CLINT), `sifive,plic-1.0.0`, UART0/UART1 (`ns16550`, reg-shift 2, word access), boot ROM, 32 MB RAM |
| `boards/watch1/w1_sim/` | board for the Verilator SoC; console on UART0, image in RAM (`XIP=n`), minimal libc |
| `boards/watch1/w1_primer25k/` | the sandbox board (Tang Primer 25K): 32 MB SDRAM, console on UART0, images sent through the serial loader (`make load ELF=...`) |
| `boards/watch1/w1_watch/` | the watch: 64 MB PSRAM, the NAND (`nand`, save partition), the ESP32 link on UART1 (`watch1,link`), the display through the streamer; booted from NAND. `make zephyr_boards` builds the apps for both real boards |
| `apps/w1_selftest/` | timer interrupts (`k_msleep`), periodic `k_timer`, thread switching through semaphores |
| `drivers/gfx/`, `include/watch1/gfx.h` | GFX engine driver (contract §5.7), node `gfx` in `w1.dtsi` (`watch1,w1-gfx`) |
| `apps/w1_orbit/` | Orbit, an original GFX demo: a planet, 24 orbs on three tilted orbits, sparkles, a drifting starfield |
| `drivers/display/` | HOME image's display: the DISP_QSPI framebuffer streamer (contract §5.6) as a Zephyr display driver, node `fbq` in `w1.dtsi` (`watch1,w1-fbq`) |
| `apps/w1_fbq_demo/` | the HOME display through `display_write()`: a full screen and a window, checked pixel for pixel |
| `apps/w1_clock/` | W1 Clock, the HOME watch face: LVGL 9 on the streamer (seconds ring, time, date) |
| `drivers/flash/`, `include/watch1/nand.h`, `save.h` | the SPI NAND through NAND_CTRL (`watch1,spinand-ctrl`, node `nand`): raw pages, and the `save` partition's records ([NAND.md](NAND.md)); `apps/w1_save_test/` tests it |
| `drivers/link/`, `include/watch1/link.h` | the FPGA's end of the ESP32 link (contract §10) on UART1, with the protocol engine shared with the ESP32 (`common/w1link`): HELLO, the wall clock from `HELLO_RSP` / `TIME_SYNC`, `HEARTBEAT`, handlers per message type. Chosen node `watch1,link` |

Without the A extension Zephyr uses its C atomics (interrupt locking), and
the build uses the distribution's `riscv64-unknown-elf-gcc` (rv32im/ilp32
multilib) through `ZEPHYR_TOOLCHAIN_VARIANT=cross-compile`, so the Zephyr
SDK is not needed.

## Tools

```
python3 -m venv ~/tools/zephyr-venv && . ~/tools/zephyr-venv/bin/activate
pip install "cmake<4" ninja west -r ~/tools/zephyr/scripts/requirements-base.txt
git clone --depth 1 -b v4.2.0 https://github.com/zephyrproject-rtos/zephyr ~/tools/zephyr
cd ~/tools && west init -l zephyr
```

## Running

`make zephyr_test` builds `samples/hello_world` and `apps/w1_selftest` with
west, converts each image to hex, and runs it on `w1_soc` in Verilator: the
boot ROM stub (`tests/soc/boot_ram.S`) waits for `SYSCTL.RAM_READY` and jumps
to 0x8000_0000, where the testbench has preloaded the image into the SDRAM
model. A run passes when its string appears on UART0 and the SDRAM model saw
no timing errors.

| App | Result | Cycles |
|---|---|---|
| hello_world | `Hello World! w1_sim/w1` | 345 k |
| w1_selftest | sleeps 6 ms for `k_msleep(5)` at a 1 kHz tick (correct rounding), 6 `k_timer` callbacks in 11 ms at 2 ms, 20 thread round trips, `W1 ZEPHYR PASS` | 1.54 M |
| w1_fbq_demo (HOME image, `-DW1_HOME`) | panel init and display on through the driver, a 466 × 466 screen and a 200 × 200 window from its own buffer, an odd window refused with `-EINVAL`, `W1 FBQ PASS`; all 217 156 pixels match `tools/fbq_check.py` | 11.8 M |
| w1_clock (HOME, LVGL) | the face drawn, then two seconds redrawn (only the changed ring segment and digits), `W1 CLOCK PASS`; `tools/clock_check.py` checks the picture in outline and saves `w1_clock.png` | 31 M |
| w1_orbit | tiles and maps loaded by VRAM DMA and read back, 4 TE-locked frames, `W1 GFX PASS`; the last frame matches `tools/gfx_ref.py` on all 152 100 pixels; the core sleeps in WFI 84 % of the run | 7.5 M |

`make zephyr_gfx_test` runs Orbit alone (it is also part of `make
zephyr_test`). `tools/orbit_host.c` builds the same scene code on the PC and
prints the state of the last frame; `tools/orbit_check.py` renders it with
the reference renderer, compares it with the panel model's frame memory and
saves the frame as `w1_orbit.png`.

## The GFX driver

A tile engine has no framebuffer, so the driver has its own API
(`<watch1/gfx.h>`) rather than Zephyr's display API: VRAM loads (DMA, or CPU
stores for small updates), palette, window, backdrop, key, the two layers and
their scroll, the sprite table, panel commands (`w1_gfx_panel_on()` sends
sleep out, 16-bit colour, brightness and display on), CTRL, and
`w1_gfx_frame()`, which starts a frame and sleeps until it has been sent.
Frame and DMA completion arrive on PLIC source 5 (the first Zephyr driver to
use the PLIC); the thread waits on a semaphore, so with TE sync the core
sleeps until the panel is ready for the next frame. The device tree sets the
QSPI clock divider (`sclk-div`, default 0: sys_clk / 2).

## The HOME display driver

The HOME image has no GFX engine; its display is the DISP_QSPI framebuffer
streamer, and its driver (`drivers/display/w1_fbq.c`) implements Zephyr's
display API, so LVGL and the display samples work on it. `display_write()`
points the streamer at the caller's buffer, starts a frame and sleeps until
it has been sent (PLIC source 6), so the buffer may be reused on return.
Init sends the module maker's panel sequence and sleep out; the screen stays
blanked until `display_blanking_off()`. `display_set_brightness()` sends
`51h`.

- **Pixel format:** native 16-bit RGB565, which Zephyr 4.2 calls
  `PIXEL_FORMAT_BGR_565` (its `RGB_565` is the byte-swapped form).
- **Windows:** even start column and row, even width and height (the
  CO5300's rule); anything else returns `-EINVAL`. With LVGL set
  `CONFIG_LV_Z_AREA_X_ALIGNMENT_WIDTH=2` and `CONFIG_LV_Z_AREA_Y_ALIGNMENT_WIDTH=2`.
- **Buffer:** word aligned and in RAM (not a TCM), any pitch (even). The
  D-cache writes through, so the driver only fences before a frame.
- **Device tree:** `te-sync` starts frames on the panel's V-blank (no
  tearing), `panel-offset = <6 0>` for the TOH143XRT-01CG2, `sclk-div` as GFX.
  An app for HOME disables `gfx` and enables `fbq` in its overlay
  (`apps/w1_fbq_demo/app.overlay`) and chooses it as `zephyr,display`.

`make zephyr_fbq_test` runs it on the HOME SoC (also part of `make zephyr_test`).

The driver waits for TE only before the first area of a frame; the rest of
the frame's areas (`frame_incomplete`, as LVGL sends them) follow at once.

## LVGL (W1 Clock)

LVGL 9 is the Zephyr module at the revision Zephyr 4.2 pins
(`west update lvgl --narrow --fetch-opt=--depth=1` in `~/tools`). Settings
for this SoC, in `apps/w1_clock/prj.conf`:

- `CONFIG_LV_COLOR_DEPTH_16`, and even areas
  (`CONFIG_LV_Z_AREA_X/Y_ALIGNMENT_WIDTH=2`).
- `CONFIG_LV_USE_CUSTOM_SPRINTF`: Zephyr's LVGL glue maps `lv_snprintf` to
  the C library's; LVGL's own would clash with the minimal libc.
- `CONFIG_LV_Z_VDB_SIZE=100`: one screen-sized render buffer (434 KB), so a
  change goes out as one window, with one TE wait instead of one per strip.
- `CONFIG_SPEED_OPTIMIZATIONS` (-O2): a little faster than Zephyr's -Os.
- The time is in 96 px tabular digits (`src/w1_font_clock_96.c`, Montserrat
  Medium rendered on the PC by `tools/font_gen.c`, `make clock_font`).
  LVGL's largest built-in font is 48 px, and its digits are proportional,
  so the time would shift sideways as it changes.

Cost on the v2 core (the HOME image's), measured in the simulation
(`mtime` ticks × 8 = cycles, at 75 MHz):

| Redraw | Awake cycles | Time |
|---|---|---|
| First screen | 11.7 M | 156 ms |
| An ordinary second (the ring's new segment, two digits) | about 2.5 M | 33 ms: 3.3 % of the CPU |
| A new minute (the whole ring empties, the time changes) | about 8.8 M | 117 ms, once a minute |

`make zephyr_clock_prof` profiles the ordinary seconds. The testbench
charges each awake cycle to the last instruction retired, while the app
holds SYSCTL.SCRATCH at 1 around a redraw, and `tools/prof.py` folds the
counts onto functions. `PROF_ARGS="+prof_fn=ADDR +prof_calls=FILE"` charges
one function's cycles to its call sites. Over seven ordinary seconds:

| Share | Where |
|---|---|
| 17 % | `lv_draw_sw_blend_color_to_rgb565`: filling and blending pixels |
| 16 % | `lv_memset`: per-line mask buffers, all from drawing the ring (border, arc, radius masks) |
| 14 % | radius, angle and line masks for the ring's anti-aliased edges |
| 12 % | style lookups (`get_prop_core`, `get_selector_style_prop`, defaults) |
| 4 % | the 96 px glyphs |

The hot loops are small and stay in the instruction cache, so moving them
to the ITCM would gain little. What would help is drawing less: the
anti-aliased ring is the main cost, and a ring made of 60 pre-drawn
segments (images), or no ring at all, would make a second nearly free.
For a face redrawn once a second, 3 % is already fine.

The time comes from the ESP32 over the link (`drivers/link`): the face
sends `HELLO(stage 2)` once it is built and shows the wall clock from
`TIME_SYNC` in its zone. With no ESP32 answering (`make zephyr_clock_test`)
it counts from a built-in start. `make esp_cosim_test` boots it from NAND
with the ESP32 firmware's own code at the other end of the link
([ESP32.md](ESP32.md)). In this picture from that run, the phone's
Gadgetbridge has set 18:45 UTC with zone +3:

![W1 Clock in simulation](img/w1_clock.png)

## On the board

The `w1_sim` images also run on the Tang Primer 25K at 75 MHz: the board's
`mtime` ticks at 1 MHz (TICK_DIV 75) and the UART's clock is 75 MHz, as the
device tree says. Send one with the boot loader
(`docs/watch1/BRINGUP.md`, step 6):

```
make load ELF=build/zephyr/w1_selftest/zephyr/zephyr.elf
```

At 50 MHz (`SOC_MHZ=50`) the console would run at the wrong baud rate; a
`w1_primer25k` board with its own clock is still to do. Orbit needs a panel
on the display pins: without one no TE edge arrives and its frames time out.

In simulation `mtime` ticks every 8 cycles (`TICK_DIV=8`), so one simulated
millisecond is 8,000 cycles. Verilator runs the SoC at about 1.4 M cycles/s.

## Still to do

- `w1_primer25k` board (sys_clk from the PLL, UART0 baud, LEDs) once the board exists.
- Real boot ROM: load the image from NAND (contract §8–§9). Bring-up uses
  the serial loader (`tests/soc/boot_loader.S`).
- Interrupt-driven UART under Zephyr (the PLIC itself works: the GFX driver
  uses it).
- Drivers for SYSCTL (reboot), DISP_DMA, later NAND.
