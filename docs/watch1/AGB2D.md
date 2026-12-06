# AGB2D: the Gen 3 port's 2D engine (2026-11-14)

The plan in `POKEMON.md` runs Gen 3 as a native port on `w1_cpu`, with the
GBA's graphics redone as an engine of our own. This is that engine. Its
registers keep the GBA's layout, so the game's register writes stay as
they are.

- **RTL:** `rtl/agb2d/agb2d.sv` and `rtl/agb2d/agb2d_cache.sv`.
- **Reference model:** `common/agb2d/agb2d.c`. It is also the renderer of
  the port on the PC.
- **Test:** `make agb2d_test`.

## What it draws

**Supported:**
- **Backgrounds:** modes 0, 1 and 2, with text and affine backgrounds.
  - **Text:** all four sizes, 4 bpp and 8 bpp, flips, scrolling.
  - **Affine:** all four sizes, with wrap, and reference points that step
    every line and reload on a write and at VBlank.
- **Sprites:** normal and affine, double size, semi-transparent, the OBJ
  window, 1D and 2D mapping, all twelve sizes.
- **Windows:** 0, 1, OBJ and outside.
- **Blending:** alpha, brighten and darken; semi-transparent sprites always
  blend.
- **Mosaic:** for backgrounds and sprites.
- **Forced blank.**
- **The GBA's sprite time limit:** 1 210 cycles a line, or 954 with
  "HBlank interval free". It is counted the way the GBA documents it: a
  normal sprite on the line costs its width, an affine one 10 plus twice its
  box. A game made for the GBA never asks for more than the GBA can draw,
  and the limit bounds our worst case the same way.

**Left out:**
- **The bitmap modes 3–5:** they show the backdrop. The Gen 3 games run in
  modes 0–2.
- **Green swap.**
- **Sprite mosaic is counted from the sprite's corner:** the GBA counts
  from the screen's. It differs only in where the blocks fall.
- **Windows with x1 > x2 or y1 > y2:** clamped, as GBATEK describes,
  rather than wrapped.

## How it works

**One line at a time, at the start of each visible line:**
1. **Registers:** all of them are latched. A write during the line, such
   as an HBlank handler's, counts from the next line, as on the GBA.
2. **Sprites:** OAM is scanned at one sprite a cycle. Each sprite on the
   line is drawn into the OBJ line with a read-modify-write: a pixel goes
   in only in front of what is already there, so the lowest OAM number
   wins ties.
3. **Backgrounds:** each one is drawn into its own line buffer.
4. **The compositor:** one pixel a cycle, in three stages:
   - the line buffers;
   - the window and the top two layers;
   - two palette reads, then blending.

   It also clears the OBJ line behind it.

**The pixel loop:** it draws a pixel a cycle while the map entry and tile
word it needs are the last ones it read. Otherwise it asks the cache.

**VRAM:** 96 KB in the PSRAM, read through an 8 KB direct-mapped cache with
32-byte lines (one 4 bpp tile).
- **Misses:** the word is handed over as soon as it arrives; the rest of
  the line follows.
- **Coherence:** the CPU writes VRAM straight to the PSRAM. Each write the
  PSRAM takes invalidates the cache line with that index. A write during a
  fill spoils the fill, so the line stays invalid.

**Timing:**
- **Line:** 5 507 cycles at 75 MHz (228 lines at 59.73 Hz, as the GBA).
- **HBlank:** starts at cycle 4 500, or when the line is finished if that
  is later.
- **A line that has not finished by the next line's start:** the next line
  is dropped and counted in `LATE`. The affine reference points still step
  for it.

**Registers (byte offsets in its window):**

| Offset | |
|---|---|
| `0x0000`–`0x0057` | The GBA's display registers, `DISPCNT` to `BLDY`. `DISPSTAT` and `VCOUNT` are live. |
| `0x1000` | Palette, 1 KB. Halfword and word writes. |
| `0x2000` | OAM, 1 KB. Halfword and word writes; the GBA ignores byte writes too. |
| `0x3000` | `RUN` (bit 0): the line timing runs. |
| `0x3004` | `IRQ_PEND`: VBlank, HBlank, VCount. Write 1 to clear. |
| `0x3008` | `LATE`: lines dropped. |
| `0x300C` | `MAXCYC`: the longest line, in cycles. |

Palette and OAM reads wait while a line is being drawn.

## Tests

`make agb2d_test`:
- **How it runs:** `tests/agb2d/gen.c` builds each scene and runs the model.
  `tb/agb2d_tb.sv` plays the same scene into the RTL behind a VRAM with the
  PSRAM's timing: the first word after 12 cycles, then one every 2. It
  compares every pixel of two frames.
- **The scenes:**

| Scenes | Content | Must |
|---|---|---|
| 0–2 | Random maps and tiles in modes 0, 1 and 2 | match on every pixel |
| 3–4 | Also 128 random sprites (affine, double size, semi-transparent, OBJ window, mosaic), random windows, blending and mosaic | match on every pixel drawn; lines may be dropped |
| 5 | Scanline effects (a BG wave, a growing window, a fade, all written in HBlank) and VRAM written between lines | match, and drop no line |
| 6 | An overworld: four layers of metatile maps, about 20 people and shadows | match, and drop no line |
| 7 | A battle: two 64 × 64 Pokémon, one affine and double size, health boxes, a text box, alpha blending | match, and drop no line |

**Results (20 scenes):** every pixel drawn matches the model.

| | Longest line (cycles of 5 507) |
|---|---|
| Overworld (scene 6) | 3 215–3 512 |
| Battle (scene 7) | 3 532–3 610 |
| Scanline effects (scene 5) | 5 430–5 483, all of them random maps |
| Random stress (scenes 3–4) | up to 8 400: lines are dropped |

The random scenes are far busier than a game: every map entry and sprite is
a different random tile, so the cache misses on almost everything. A game's
maps repeat tiles, which is what scenes 6 and 7 measure.

## Size (Yosys, GW5A, alone)

| | |
|---|---|
| LUT1–LUT4 | 6 010 |
| ALU | 1 166 |
| Flip-flops | 2 541 |
| Block RAMs | 14: the cache 4 + 1 tags, palette 2, OAM 2, background lines 4, OBJ line 1 |

**The fit is still open.** The `GAME` image without its GFX engine is
about 13 500 LUT4 + 1 500 ALU. Adding AGB2D comes to about 21 500 sites
of the GW5A-25's 23 040, which is past where placement gets unreliable
(about 85 %). The next measurement is the whole Gen 3 image through
nextpnr; making it fit may mean trimming the CPU's options or AGB2D's
logic.

## The Gen 3 image on the chip (2026-11-15)

**Trimmed to fit.** The whole image (CPU, AGB2D, DISP_QSPI, the rest of the
SoC) was 24 254 LUT4 + ALU sites against 23 040 (105 %) and 59 of 56 block
RAMs. Now it is **19 102 sites (82 %) and 54 block RAMs**:
- **AGB2D:** blending and the affine sprite set-up on DSP multipliers
  (MULT12X12): every effect is one sum a channel, `(a m1 + b m2 + k) >> 4`.
  Only the GBA-readable registers read back. One adder per reference point.
- **CPU options for this image:** `W1_NO_ZB` and `W1_NO_XGAME` (their
  encodings trap as illegal), and a tiny branch predictor (`GS_GH=2`,
  `W1_BTB_N=4`). CoreMark on the trimmed core: 2.38 /MHz, CRCs valid.
- **The rest of the SoC:** no console UART (`HAS_UART0`), and no RAM path
  in DISP_QSPI (`RAM_SRC`).
- **Synthesis:** with `-nolutram`, since the chip's distributed-RAM sites
  run out.

**Its clock: 66 MHz.** The Gen 3 image is its own image, so it doesn't need
75:
- **The limit is the panel:** at 3 / 2 scale each GBA line becomes 1.5
  panel lines over QSPI at half the system clock. That needs about 59 MHz
  or more.
- **66 MHz leaves margin everywhere:** 4 846 cycles a line, against the
  engine's worst game-like line of 3 616 cycles.

**Timing (`soc_timing`, `TIMING_MHZ=66`):** the compositor runs in more
stages (the line buffers' block RAM outputs registered before the priority
choice), and each normal sprite's row base and flipped x are set once per
sprite.

| | 75-MHz target | 66-MHz target |
|---|---|---|
| Seeds | 54, 52, 39 MHz | **66.09** (seed 2), 64.9, 58.4 MHz |

So one seed gives a bitstream at 66 MHz; the 3-seed gate does not pass
yet, so there is no margin. The next critical paths are in AGB2D's pixel
loop.

## Not done yet

- **The display path:** each line written to a framebuffer in the PSRAM,
  and DISP_QSPI (`w1_fbq`) sending it to the panel at 3 / 2 scale.
- **The SoC:** the engine in the Gen 3 image, with its address in the
  contract (§4, §5).
- **The fit:** measured through nextpnr.
- **The port layer** and the game (`POKEMON.md` steps 2 and 3).
