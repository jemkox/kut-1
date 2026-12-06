# AI on the watch

Status (2026-11-13): the v2 core has its first AI instruction, `DOT4`
(Xw1ai, contract §18.1). It is tested against the ISS and the C reference
model and measured on a keyword-spotting network in simulation. A trained
voice model now runs on the core in simulation: 82.2 % on Speech Commands'
12 classes, 6.9 ms per second of audio with `DOT4` (below).

## What runs where

| Job | Where | Why |
|---|---|---|
| Voice commands ("set a timer for five minutes", "open Tetris", "what time is it") | the watch: ESP32-S3 (Espressif ESP-SR) first, our CPU with `DOT4` as the project | A fixed list of commands, recognised offline and instantly. Push-to-talk, not a wake word: always listening costs tens of mA |
| Gestures, activity from the motion sensor | the watch | Small models, under 1 MB |
| A real assistant (any sentence, an LLM) | the phone | Needs hundreds of MB and far more compute; the watch records and shows the answer |

The 64 MB of RAM holds any model up to about 15–20 MB (a tiny language
model fits, but at a few words a second it is a toy). The 1 GB NAND stores
many models and loads a 15 MB one in about a second; weights cannot be read
from NAND during inference.

## DOT4

`rd = rs1.b0 × rs2.b0 + rs1.b1 × rs2.b1 + rs1.b2 × rs2.b2 + rs1.b3 × rs2.b3`,
all signed 8-bit, the exact 32-bit sum. One instruction does four of the
multiply-adds that make up nearly all of a neural network's work.

```c
#include "w1/custom_isa.h"
int32_t s = bias;
for (int i = 0; i < n / 4; i++)
	s += w1_dot4(weights_word[i], input_word[i]);
```

On the core it rides the multiplier pipeline, like `PMUL16_SHR`: four 8 × 8
products registered into M2 and summed there, one instruction a cycle.

## Results

`make CPU=v2 aibench` runs an int8 network shaped like the small
speech-command models: 49 audio frames × 10 features (496 with padding),
then 496 → 256 → 256 → 12 with ReLU, about 195 000 multiply-adds per
inference. Weights and input are a fixed pseudo-random set: the benchmark
measures speed, not accuracy.

| | Cycles per inference | At 75 MHz |
|---|---|---|
| Plain C (RV32IM + Zba/Zbb) | 2 004 040 | 26.7 ms |
| With `DOT4` | 525 448 | **7.0 ms** |
| Speed-up | | **3.8×** |

Both builds give the same class and checksum.
- **Tests:** `make CPU=v2 xg_test` checks `DOT4` (edge and random operands,
  results used at once) against the ISS and the C model, and the random
  regression mixes it into its programs.
- **CoreMark:** the same cycle count with and without `DOT4`.

7 ms is fast enough to classify a 1-second audio window many times a
second. What is left is mostly memory: the 195 KB of weights do not fit
the 8 KB D-cache and stream from RAM for every inference.

## A trained voice model (2026-11-13)

`tools/kws_train.py` trains the network above in plain numpy on Google's
Speech Commands v0.02 (CC BY 4.0). The classes are the 10 standard words
(yes, no, up, down, left, right, on, off, stop, go) plus "silence" and
"unknown". `tools/kws_features.py` holds the features.

**Features:** 1 s at 16 kHz, 40 ms Hann frames every 20 ms, 40 mel bands,
10 MFCC each.

**Training:** time shifts of ±100 ms and background noise; Adam with 10 %
dropout; 40 epochs (a few minutes on the PC's 16 cores).

**Quantisation:** quantised to the core's arithmetic. The normalisation is
folded into layer 1. Weights are int8 per layer. Each layer requantises
with a plain shift (5, 8), so each layer's weight scale is set until
input scale × weight scale × 2^shift is exactly the activation scale. The
model is checked in as `bench/ai/model/kws_model.bin` (194 KB) with 24
test clips.

| | Accuracy on the test split (4 888 clips) |
|---|---|
| float | 82.53 % |
| int8, numpy | 82.22 % |
| int8, `bench/ai/kws.c` on the PC | 82.22 % (4 019 right, the same clips) |

Per class (int8):

| silence | unknown | yes | no | up | down | left | right | on | off | stop | go |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 99 % | 68 % | 92 % | 77 % | 82 % | 78 % | 87 % | 87 % | 83 % | 83 % | 84 % | 67 % |

That is about what published fully connected networks of this size reach
(low to mid 80s). The convolutional ones reach 90–95 %, but need
convolution kernels this code does not have yet.

| Test | Result |
|---|---|
| `make CPU=v2 kws_test` | the 24 clips on the core, plain C and with `DOT4`: the same classes and output checksum as the PC build of the same code (20 of 24 right) |
| Speed on the core | 1.94 M cycles per inference in plain C (25.9 ms at 75 MHz); 519 k with `DOT4` (6.9 ms): 3.7× |
| `make kws_mfcc_test` | the watch's front end in C (`common/w1kws/w1_mfcc.c`, single-precision float, for the ESP32-S3, which has the FPU and the microphone) against the numpy features: identical int8 features on all 600 clips tried, the same answer on all 600 |

`make kws_model KWS_DATA=DIR` trains again and rewrites `bench/ai/model/`.
The dataset is 2.4 GB and not in the repository.

## On the ESP32, with the digits (2026-11-15)

HOME moved to the ESP32 (contract rev 1.25), so the voice commands run
there: no FPGA to boot for a push-to-talk command.

**The model:** `make kws_model22` trains the same network with Speech
Commands' digits added: 22 classes (silence, unknown, the 10 words, zero to
nine). The digits make commands such as a timer's minutes possible. The
watch's screen gives the meaning ("timer"), the voice the number.

| | |
|---|---|
| int8 accuracy, test split (8 999 clips) | **81.33 %** (float 81.84 %) |
| the digits | 80–88 % each |
| weakest | "unknown" 47 %, "go" 63 % |

The 12-class model stays at 82.2 %. Ten more classes cost under a point.
**`bench/ai/model22`:** the model (`kws_model.bin`, version 2: the class
count and names inside), its report, and two test clips a class in
`clips.bin`.

**The code, for any processor:**
- `common/w1kws/w1_kws.c` runs the network in plain C, with a confidence
  margin (best score minus second) for rejecting unsure answers.
- `tools/kws_c_model.py` turns a model file into C, in plain Python,
  because the Zephyr build's Python has no numpy.
- `make kws_lib_test` checks the library against the int8 network in
  numpy: every score of every clip equal, for both models. Over the 22-class
  model's whole test split (8 999 clips), every score is equal and 81.33 %
  are right, the training script's own figure.

**The firmware:**
- `esp32/src/voice.c` builds the 22-class model in. It adds 222 KB, and the
  image is 655 KB, 7.8 % of the flash.
- Its `kws` shell command runs the 44 built-in clips and prints each class,
  right or wrong, with the time an inference takes, measured on the chip
  itself.
- **Not measured:** that time. There is no ESP32-S3 emulator here (the
  installed QEMU has only generic Xtensa boards), so it needs the board.

## Still to do

- **The microphone path on the ESP32:** I2S, the front end (`w1_mfcc.c`),
  then the network, on a press of the crown.
- **Words that aren't in Speech Commands** ("timer", "minutes", "Pokémon"):
  your own recordings, about 1 000 clips a word from a few voices, or
  fewer from your voice alone.

- **Our own commands.** The watch's phrases ("set a timer", "open Tetris")
  need recordings: about 1 000 clips a phrase from a few speakers, mixed
  with Speech Commands for the "unknown" class. The pipeline is the same.
- **A convolutional model** (DS-CNN) for the 90 %+ range. It needs a
  convolution kernel with `DOT4` on the core, and is about 5× the
  multiply-adds.
- **The front end's timing on the ESP32-S3,** and the link message that
  carries 496 bytes of features to the FPGA (or running the network on the
  ESP32 itself, whose vector instructions may do as well).
- Wider tricks if needed: unrolling to hide the two-cycle result latency,
  weights in a layout that keeps the D-cache busy, or an "AI mode" FPGA
  image that trades the GFX engine for a larger accelerator.

## On the FPGA: a build option (2026-11-13)

The full SoC on the GW5A-25 is too full to take `DOT4` at 75 MHz:

| Build | Logic (LUT4) | 5-seed timing gate |
|---|---|---|
| Without `DOT4` | 66 % | passes |
| `DOT4`, products in LUTs | 71 % | fails: 72.5 MHz on one seed, one seed does not place |
| `DOT4`, products in four MULT12X12 DSP blocks | 72 % | fails: 73.9 MHz, two seeds do not place |

The DSP blocks take the multiplies, but the decode, the adder tree and the
result path still cost about 1 400 LUTs, and the placer runs out of room.
So `DOT4` is a build option. The FPGA flows (`TIMING_DEFS`, used by
`soc_timing` and `soc_bitstream`) set `W1_NO_DOT4`, where the encoding is an
illegal instruction; every simulation keeps it. `W1_NO_DOT4` removes every
`DOT4` line from the core, not just the datapath: a first version that only
switched the datapath off left a flag in the result select, and that alone
made synthesis map the core into 734 more LUT5 multiplexers (71 %, and the
gate failed). With every line out, the core is the same as before `DOT4`
and the gate passes on all 5 seeds again (75.6–80.5 MHz, 66 %). Ways to put it on the chip:

- an **"AI mode" FPGA image**, loaded like Game Boy Color mode, that leaves
  out the GFX engine to make room (its logic and block RAM);
- or freeing logic elsewhere in the main image.

**Decided (contract rev 1.15, D-23): separate images.** `HOME` carries
`DOT4` and leaves out the GFX engine; `GAME` carries the engine without
`DOT4`. `make soc_timing_home` (HOME: `W1_HOME`, `DOT4` in):

| Build | LUT4 | BSRAM | 5-seed gate |
|---|---|---|---|
| GFX + `DOT4` in one image | 72 % | 48 / 56 | fails |
| **HOME**: `DOT4`, no GFX | **59 %** | **42 / 56** | **passes, 79.0–84.4 MHz** |
| GAME: GFX, no `DOT4` | 66 % | 48 / 56 | passes, 75.6–80.5 MHz |
| **HOME + display streamer** (DISP_QSPI, rev 1.16) | **64 %** | **44 / 56** | **passes, 77.0–81.7 MHz** (seeds 1, 2, 4 did not place and were replaced) |
| GAME, same day | 68 % | 48 / 56 | passes, 76.1–79.6 MHz (seeds 2, 4, 7, 8 replaced) |

The streamer (contract §5.6) reads the framebuffer through a 16-word FIFO
in one block RAM: in flip-flops it crowded the placer, and the core leaves
no distributed RAM. Its bus requests used to reach the CPU's load path
through the bus's owner select (70–72 MHz); the bus grant is now a
register (contract §3.2). The last 75 MHz miss (74.6 MHz on one seed, in
the core) went away with the router's timing rip-up, which the gate and
`make soc_bitstream` both use now.

The products use DSP blocks either way: each signed byte enters offset by
128 (0–255), so the result does not depend on whether MULT12X12 multiplies
signed or unsigned, and the offset is removed exactly in M2.

## A larger accelerator: not built (2026-11-13)

The question was whether HOME has room for a matrix unit beyond `DOT4`
(several dot products a cycle, its own weight fetch). It is not worth
building, for two reasons:

- **Memory sets the limit, not arithmetic.** Small models do not fit on
  chip: the speech-command network's 195 KB of weights is more than all 56
  block RAMs together (126 KB), so every inference reads them from PSRAM. A
  32-byte line fill takes about 28 cycles, so at most about 86 MB/s,
  or 2.3 ms for those 195 KB. `DOT4` already runs the inference in 7.0 ms,
  so any accelerator could be at most about 3× faster on this network, and
  the same holds for anything larger, which streams its weights the same
  way. Software can recover part of that gap at no logic cost (unrolling,
  weight layout, prefetching the next line), and a 7 ms inference is
  already far inside real time for listening for commands.
- **It does not fit with margin.** With the display streamer, HOME is at
  about 64 % LUT4, and the 5-seed gate is already at its edge there (some
  seeds do not place, and the worst placed seed is within a few MHz of 75).
  The images that tried 71–72 % failed. A matrix unit needs a third bus
  master (the second is the display streamer), an arbiter, on-chip buffers
  and the multiply-add tree: some 1 500–3 000 LUT4 and several block RAMs.

So HOME keeps `DOT4`, and further speed for models comes from software
and from the model's size (the weight bytes per inference).

