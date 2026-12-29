# Factory files of the main board

`P131/` is the only current board (locked 2026-12-26). From the repository's top folder:

- `bash hw/watch1/kut1/dfm/gerbers.sh`: writes `P131/KUT1_P131_JLCPCB.zip` (Gerbers and drills)
- `PYTHONPATH=/usr/lib/python3/dist-packages python3 hw/watch1/kut1/dfm/order.py`: writes `P131/order/` (BOM, placement)
- DRC: `kicad-cli pcb drc --all-track-errors --schematic-parity --severity-all watch1.kicad_pcb`. Expected: 0 open, 0 parity, 102 `hole_clearance`
  (smallest 0.151 mm) and 3 library notes. Without `--all-track-errors` KiCad stops counting early.

Settings and risks for the order: `docs/watch1/STATUS.md` item A1. P125 to P130, P130-1mm and the routing scripts: Google Drive, `KUT-1/archive-2026-12-26/`.
