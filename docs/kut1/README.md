# KUT-1 design documents

These are the project's own datasheets and blueprints, kept in step with the locked design (board P131, case A10). Two are generated from the real design files, so they cannot drift. The checks catch the kinds of mistakes found in the audits.

| Document | What it is | How it is made |
|---|---|---|
| [BOARD_DATASHEET.md](BOARD_DATASHEET.md) | Board facts, every part with its manufacturer part number, power rails, I2C map, pin map of every IC and connector, nets, test points | `PYTHONPATH=/usr/lib/python3/dist-packages python3 tools/kut1_docs/board_datasheet.py` |
| [CASE_DATASHEET.md](CASE_DATASHEET.md) | Size, volume and mass of each machined part in titanium, bronze, 316L and PEEK; fixed case numbers | `python3 tools/kut1_docs/case_datasheet.py` |
| [INTERFACE_CHECK.md](INTERFACE_CHECK.md) | Every ESP32 GPIO: board net against the plan table and the firmware overlay, plus the boot-strap pull-ups | `PYTHONPATH=/usr/lib/python3/dist-packages python3 tools/kut1_docs/interface_check.py` |
| [FPGA_CHECK.md](FPGA_CHECK.md) | Every FPGA pin in `fpga/watch/watch.cst` against the board net on that ball, and the five I/O bank supplies | `PYTHONPATH=/usr/lib/python3/dist-packages python3 tools/kut1_docs/fpga_check.py` |
| `img/internals_plan.png`, `internals_section.png` | Where everything sits, drawn from the case solids and the board's part places | `OPENBLAS_CORETYPE=ARMV8 ~/.venvs/cq/bin/python tools/kut1_docs/internals.py` |
| [DESIGN_CHECKS.md](DESIGN_CHECKS.md) | What the automatic checks test, the known open items, and a bug-hunt checklist | by hand; the checks run with `tools/kut1_docs/check_design.py` |

Run all five after any change to the board, the order files, the case STL files or the firmware; for the case also run `hw/watch1/cnc/a10/verify.py` (CadQuery 2.8; it checks all 190 P131 parts against A10-R2):

```
PYTHONPATH=/usr/lib/python3/dist-packages python3 tools/kut1_docs/board_datasheet.py
python3 tools/kut1_docs/case_datasheet.py
PYTHONPATH=/usr/lib/python3/dist-packages python3 tools/kut1_docs/check_design.py
PYTHONPATH=/usr/lib/python3/dist-packages python3 tools/kut1_docs/interface_check.py
PYTHONPATH=/usr/lib/python3/dist-packages python3 tools/kut1_docs/fpga_check.py
```

Older documents under `docs/watch1/` describe earlier stages. `docs/watch1/STATUS.md` is the open-items list and `hw/watch1/SHOPPING.md` the parts and ordering list.

## FPGA tool setup on the phone (done 2026-12-18)

The distro Yosys is too old for this design. The project's tools are `~/tools/oss-cad-suite-20261027` (the arm64 build from YosysHQ/oss-cad-suite-build), which is the Makefile's default `OSS_BIN`. Then `make watch_timing TIMING_SEEDS=1` builds and places the watch image (about 15 minutes). Add `--sdc fpga/watch/watch.sdc` by running `tools/soc_timing.py` directly on `build/watch_timing/watch.json`.
