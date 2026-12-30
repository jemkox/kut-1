# KUT-1 status, 2026-12-30

The design is locked: main board **P131** and case **A10** (Ø44.8 × 14.74 mm). Only real errors get fixed.
Nothing of the watch itself has been made yet; everything below is from files, simulation and a devkit.

| Part | State |
|---|---|
| CPU, SoC, display engine | verified in simulation, 80.54 MHz on the watch's FPGA package (target 75 MHz) |
| ESP32-S3 + FPGA devkit | runs: the ESP32 loads the FPGA, Game Boy Color core at about 59.6 fps |
| Main board P131 | 1.0 mm thick with 0.10 mm via holes since 2026-12-30 (0.8 mm and 0.15 mm before; copper unchanged), routed, DRC and schematic parity clean, order files in `hw/watch1/kut1/dfm/P131/`; outside review before ordering |
| Back flex | order files in `hw/watch1/kut1/flex/order/`; ordered together with the display cable |
| Case | in review at the machine shop: titanium Gr5 mid-case, crown and axle, PEEK back |
| Display | samples ship in January 2027 |

**P131 replaces P129 and P130: do not build those.** The display and back-flex connectors changed, and the pads of J603 on the older
boards were wrong. The old boards are only in this repository's history.

The board is also drawn in EasyEDA Pro: <https://oshwlab.com/jemko234/project_mqhwdebs>.

## Left to do

1. Outside review of the board, then order it assembled.
2. Check the socket, picture direction and touch axes on a real display, then order the display cable and the back flex.
3. Machine the case, anodise the titanium.
4. Turn the FPGA's own pictures (menus, games) by 90 degrees; the panel sits a quarter turn in the case. The ESP32's face is done.
5. Test wireless charging on its own dock (`cradle.py`) before the case is closed: by calculation a normal phone pad does not start the receiver.
   Use a cell of 4.6 mm or thinner on at most 0.25 mm of tape: that leaves about 0.7 mm to the board for swelling.
6. Bring-up: power rails, charging, FPGA load, display, sensors, sound, antenna tuning, compass calibration, sleep current.

## Audit of 2026-12-29

Checked against the makers' datasheets and drawings. Chip pins, connectors, supplies and case fit were right; the copper did not change. Fixed: touch chip
address, picture direction, panel sleep, switch-off on an empty cell, start without the 32 kHz crystal, three FPGA supply capacitors (C110, C112, C113),
the charging dock, and the placement angles of 15 chips. **Do not use order files older than 2026-12-30.**

## Not measured yet

Battery life, heat, antenna efficiency, water resistance and sound are calculated or simulated (`hw/watch1/sim/`).

The case (`hw/watch1/cnc/a10/`), the 3D viewer and the pictures show the final design. No water rating: not for diving.
