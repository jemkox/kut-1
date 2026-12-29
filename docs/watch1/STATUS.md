# KUT-1 status, 2026-12-29

The design is locked: main board **P131** and case **A10** (Ø44.8 × 14.74 mm). Only real errors get fixed.
Nothing of the watch itself has been made yet; everything below is from files, simulation and a devkit.

| Part | State |
|---|---|
| CPU, SoC, display engine | verified in simulation, 80.54 MHz on the watch's FPGA package (target 75 MHz) |
| ESP32-S3 + FPGA devkit | runs: the ESP32 loads the FPGA, Game Boy Color core at about 59.6 fps |
| Main board P131 | routed, DRC and schematic parity clean, order files in `hw/watch1/kut1/dfm/P131/`; outside review before ordering |
| Back flex | order files in `hw/watch1/kut1/flex/order/`; ordered together with the display cable |
| Case | in review at the machine shop: titanium Gr5 mid-case, crown and axle, PEEK back |
| Display | samples ship in January 2027 |

**P131 replaces P129 and P130: do not build those.** The display and back-flex connectors changed, and the pads of J603 on the older
boards were wrong. The old boards are only in this repository's history.

The board is also drawn in EasyEDA Pro: <https://oshwlab.com/jemko234/project_mqhwdebs>.

## Left to do

1. Outside review of the board, then order it assembled.
2. Check pin 1 and the socket on a real display, then order the display cable and the back flex.
3. Machine the case, anodise the titanium.
4. Bring-up: power rails, charging, FPGA load, display, sensors, sound, antenna tuning, compass calibration, sleep current.

## Not measured yet

Battery life, heat, antenna efficiency, water resistance and sound are calculated or simulated (`hw/watch1/sim/`).

The case models in `hw/watch1/cnc/a10/` and the 3D viewer in `hw/watch1/viewer/` are from an earlier, 13.74 mm revision.
