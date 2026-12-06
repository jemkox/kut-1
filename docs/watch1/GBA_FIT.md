# Could the watch run Game Boy Advance games? (2026-11-14)

The question: fit a GBA, Pokémon Emerald in particular, on the watch's
GW5A-25 by cutting the parts a game does not need. Decision D-11 dropped the
GBA in rev 1.0 without a measurement. This is the measurement.

**Method:**
- **The core:** nand2mario's GBATang (commit `a8f9d18`, GPL-3.0), the GBA
  core that runs on Gowin's Tang Mega 60K and 138K. It was measured on a
  local copy outside the repo, and none of its code is in the repo.
- **The tools:** each block synthesized alone for the GW5A (Yosys 0.70 with
  the slang front end, `synth_gowin -family gw5a -nolutram`).
- **The RAMs:** Gowin's generated wrappers were counted block by block from
  their files and replaced by placeholders in the logic count.
- **The counts:** LUT1–LUT4 after synthesis. Our GBC core placed at about
  17 % more LUT4 than this count.

| Block | LUTs (synthesis) | Block RAMs |
|---|---|---|
| ARM7TDMI CPU (ARM + Thumb) | 15 100 | — |
| DMA (4 channels) | 10 900 | — |
| Sound (4 GB channels + 2 DMA FIFOs) | 6 500 | 6 |
| Memory system (bus, BIOS, save logic) | 6 000 | 24 |
| Timers (4) | 2 200 | — |
| Graphics (4 BGs, affine BGs and sprites, blending, windows) | not measurable this way (below) | — |
| VRAM 96 KB | — | **48** |
| IWRAM 32 KB | — | **16** |
| **Without graphics** | **≈ 40 700** | **94** |
| **GW5A-25** | **23 040** | **56** |

The graphics block came out at 92 000 LUTs with 36 000 flip-flops. That is
GBATang's simulation path, where the palettes, OAM and line buffers become
registers. Its real size is surely far less, since all of GBATang fits a
60K-LUT part with its HDMI and menu logic. A fair guess is 15–25k.

## What Pokémon Emerald needs

- **CPU:** the ARM7TDMI in both ARM and Thumb modes.
- **Graphics:** four tiled backgrounds, sprites including rotated and scaled
  ones (battle animations), alpha blending (weather, fades) and windows
  (battle transitions).
- **Sound:** Direct Sound through DMA 1 / 2 and timers 0 / 1, plus the four
  GB channels.
- **DMA:** HBlank DMA for raster effects.
- **Cartridge:** 128 KB Flash saves and the cartridge clock (berries, tides).
- **Unused:** the bitmap modes 3–5, EEPROM and SRAM saves, the link port,
  and GBATang's own double-resolution rendering for HDMI. Cutting these
  might save 10–20 % of the graphics block and about 1k elsewhere.

## The verdict for the GW5A-25

**It does not fit, and cutting cannot make it fit:**
- **Logic:** about 41k LUTs before graphics, 55–65k with it, against 23k. A
  from-scratch GBA written for size might reach the high 20s, still over.
- **Block RAM, the harder wall:** VRAM and IWRAM alone need 64 blocks, and
  the chip has 56.
  - **VRAM** can't move to PSRAM: the graphics read it for every pixel.
  - **IWRAM** could sit in PSRAM behind a cache, but games run their
    fastest code from it.
  - The console shell needs its own 20-odd blocks besides.

**What would run Pokémon Emerald:**
- **A larger FPGA:** Gowin's GW5AT-60 is the part GBATang already runs on.
  Its smallest package is 13 × 13 mm (UG225, 0.8 mm pitch), against
  6 × 6 mm for the GW5A-25. Its power draw is unmeasured. Fitting it on the
  Ø37.5 mm board beside everything else would mean a new board plan.
- **Software emulation:** the watch's CPUs are too slow for a GBA at full
  speed (the ESP32-S3 at 240 MHz, w1_cpu at 75 MHz).

Sources: [Gowin GW5AT product page](https://www.gowinsemi.com/en/product/detail/60/),
GBATang (`github.com/nand2mario/gbatang`).
