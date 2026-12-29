# KUT-1 renders (Blender Cycles)

Photo-real stills and a turntable of the current watch (board P131, 14.74 mm case, bronze-gold; redone 2026-12-29), made on the phone with Blender 5 (CPU Cycles).

- `strap_real.py`: the strap. **The design is the collection photo**
  (crown, stars, runes, chevrons, two keepers, wide buckle).
  `python3 strap_real.py prep` draws the art into `/tmp/strap/`, then
  `blender -b -P strap_real.py -- OUT.glb` builds the 3D strap (copied to
  `../viewer/assets/strap.glb`). Outlines, holes and seams still come from
  `../kam/leather/patterns.py`; its own art (the ibex) is not used.
- `render_watch.py`: `blender -b -P render_watch.py -- OUT.png VIEW [RES SAMPLES [ti|bronze|ss]]`,
  views hero, front, side, back, strap, pcb, pcb_back, exploded,
  turntable:N. `bronze` is the look of the planned
  anodised titanium and the one used in `out/`; the default is plain titanium.
- `render_all.sh`: every still at 1200 px / 96 samples, then the 36-frame
  turntable and its mp4; `denoise.py` cleans the PNGs (no OIDN on arm64).
- Output: `out/` (also copied to the phone's `Download/KUT1/`).

Older render scripts (`render.py`, `watch_photo.py`, `strap_export.py`, `back_options.py`) the raw turntable frames and the 4K set of the case with the badge: Google Drive, `KUT-1/archive-2026-12-26/`.
