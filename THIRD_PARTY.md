# Third-party code and licences

Everything in this repository is under the MIT licence in [LICENSE](LICENSE),
except the parts below, which keep their own licences.

| Path | What it is | Licence |
|---|---|---|
| `doom/src/` | DOOM source as adapted by Chocolate Doom (id Software, Simon Howard and contributors) | GPL-2.0-or-later, see [doom/src/LICENSE](doom/src/LICENSE). The port files directly in `doom/` (start-up code, linker scripts, platform layer) are MIT |
| `bench/coremark/` | CoreMark port files from EEMBC | Apache-2.0, see [bench/coremark/LICENSE.md](bench/coremark/LICENSE.md). The CoreMark sources themselves are fetched by `make deps`, not stored here |
| `deps/FreeRTOS-Kernel/` | FreeRTOS kernel (Amazon) | MIT, see [deps/FreeRTOS-Kernel/LICENSE.md](deps/FreeRTOS-Kernel/LICENSE.md) |
| `env/` | Test environment headers from riscv-tests | BSD-3-Clause, see [env/LICENSE.riscv-tests](env/LICENSE.riscv-tests) |
| `zephyr/` | Zephyr board, SoC and app files for Watch 1 | Apache-2.0 (SPDX headers), the same as Zephyr itself |
| `zephyr/apps/w1_clock/src/w1_font_clock_96.c` | Montserrat Medium (Julieta Ulanovsky) digits at 96 px, rendered by `tools/font_gen.c` from the copy in LVGL | SIL Open Font License 1.1, see [OFL-Montserrat.txt](zephyr/apps/w1_clock/src/OFL-Montserrat.txt) |
| `common/`, `esp32/`, `tests/esp32/`, `tests/save/` | Link protocol, ESP32-S3 firmware and save store | Apache-2.0 (SPDX headers), to sit with Zephyr |
| `bench/ai/model/` | A voice model trained on Google's Speech Commands v0.02 (Pete Warden), and 24 of its test clips as MFCC features | The dataset is CC BY 4.0 ("Speech Commands: A Dataset for Limited-Vocabulary Speech Recognition", arXiv:1804.03209); the model and features derive from it, with this attribution |
| `hw/watch1/art/` | Howling wolf silhouette for the KUT-1 silkscreen and start-up logo (OpenClipart) | CC0 1.0 Public Domain |
| `hw/watch1/viewer/vendor/` | three.js r160 and its loaders (Three.js Authors) | MIT |
| `hw/watch1/cnc/a10/howling_wolf_cc0.png` | Howling wolf silhouette (OpenClipart) | CC0 1.0 Public Domain |
| `docs/doom/` | Screenshots and recordings of the DOOM shareware game running on the CPU | The game's graphics are © id Software; shown here only to document the port |

Not included and never distributed: the DOOM WAD (`make need_wad` fetches the
shareware WAD for local runs), and Game Boy Color ROMs or boot ROMs. Game Boy
Color mode only ever runs dumps of cartridges you own.
