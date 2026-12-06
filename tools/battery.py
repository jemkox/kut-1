#!/usr/bin/env python3
# battery.py — Watch 1 battery life from a day's use, with every current
# labelled by where it comes from: D = datasheet or maker, M = measured here
# (the simulated panel picture), A = assumption to replace with a
# measurement on the board. docs/watch1/BATTERY.md explains the numbers.
#   battery.py [FACE.png]     (default docs/watch1/img/w1_clock.png)
import sys
from PIL import Image

face = sys.argv[1] if len(sys.argv) > 1 else 'docs/watch1/img/w1_clock.png'

# ---- the watch face's average picture level (M) ----
# AMOLED current follows the light the pixels give: linear light of each
# sub-pixel (sRGB to linear), averaged over the round panel.
img = Image.open(face).convert('RGB')
w, h = img.size
px = img.load()
def lin(c):
    c /= 255
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4
tot = n = lit = 0
r2 = (w / 2) ** 2
for y in range(h):
    for x in range(w):
        if (x - w / 2 + .5) ** 2 + (y - h / 2 + .5) ** 2 > r2:
            continue
        r, g, b = px[x, y]
        tot += (lin(r) + lin(g) + lin(b)) / 3
        lit += (r | g | b) != 0
        n += 1
apl = tot / n

BATT_MAH = 305 * 0.9          # D: LPR323535 305 mAh; 90 % usable (A)
CELL_V = 3.8                  # nominal Li-Po
BUCK = 0.88                   # A: BQ25120A buck / LDO efficiency at these loads

# currents from the cell, mA
# display: the maker gives 65 mA typical in normal display (D). Model:
# 8 mA with a black screen (A: driver IC and 60 Hz refresh) rising
# linearly to 65 mA at an average picture level of 40 % (A: what
# "typical" usually means), times the brightness setting.
def display(apl, bright=1.0):
    return 8 + (65 - 8) * min(apl / 0.40, 2.5) * bright
DISP_IDLE = 3.0               # A: CO5300 idle mode (8 colours, low refresh) for always-on
DISP_OFF = 0.05               # A: panel in sleep-in
ESP_SLEEP = 1.5               # A: ESP32-S3 light sleep keeping a BLE connection
                              #    (380 µA datasheet light sleep, D, plus BLE events)
ESP_ACTIVE = 40.0             # A: ESP32-S3 at 160 MHz drawing Lite mode over SPI3
ESP_LINK = 15.0               # A: ESP32-S3 awake beside the FPGA (UART link, BLE)
FPGA = (80, 200)              # A: GW5A-25 + PSRAM + NAND at 75 MHz, mW at the rails:
                              #    no power estimator in this flow, measure it
SENSORS = 0.03 + 0.10 + 0.01 + 0.02 + 0.005   # IMU pedometer (D, LSM6DSO low
                              # power), heart rate every 10 min (A), touch standby
                              # (D, CST820 10 µA), fuel gauge (D), expander (D)

def fpga_ma(mw):
    return mw / CELL_V / BUCK

def day(screen_min, full_min, aod=False, fpga_mw=FPGA[0]):
    """mAh used in one day: screen_min minutes of Lite mode face, full_min
    minutes of Full mode (FPGA on, apps or games), the rest asleep."""
    face = display(apl)
    rest = 24 * 60 - screen_min - full_min
    lite = screen_min * (face + ESP_ACTIVE)
    full = full_min * (display(0.25) + ESP_LINK + fpga_ma(fpga_mw))
    idle = rest * ((DISP_IDLE if aod else DISP_OFF) + ESP_SLEEP)
    return (lite + full + idle) / 60 + 24 * SENSORS

print(f'face: {face}, {w}x{h}: {lit / n * 100:.1f} % of the pixels lit, '
      f'average picture level {apl * 100:.2f} %')
print(f'display with this face: {display(apl):.1f} mA; at 25 % picture level: '
      f'{display(0.25):.1f} mA')
print(f'FPGA in Full mode: {fpga_ma(FPGA[0]):.0f}-{fpga_ma(FPGA[1]):.0f} mA from the cell '
      f'({FPGA[0]}-{FPGA[1]} mW assumed)')
print()
print('| Day | Screen (Lite) | Full mode | Always-on | mAh a day | Battery life |')
print('|---|---|---|---|---|---|')
cases = [
    ('Light: checks the time', 30, 0, False),
    ('Typical: notifications, a few apps', 45, 20, False),
    ('Typical with always-on face', 45, 20, True),
    ('Heavy: an hour of games', 60, 60, False),
]
def rng(a, b, fmt):
    a, b = sorted((a, b))
    return fmt.format(a) if fmt.format(a) == fmt.format(b) else fmt.format(a) + '-' + fmt.format(b)

for name, s, f, aod in cases:
    used = (day(s, f, aod, FPGA[0]), day(s, f, aod, FPGA[1]))
    life = [BATT_MAH / u for u in used]
    span = (rng(life[0] * 24, life[1] * 24, '{:.0f}') + ' h' if max(life) < 2
            else rng(life[0], life[1], '{:.1f}') + ' days')
    print(f'| {name} | {s} min | {f} min | {"yes" if aod else "no"} | '
          f'{rng(used[0], used[1], "{:.0f}")} | {span} |')
cont = BATT_MAH / (display(0.25) + ESP_LINK + fpga_ma(FPGA[0]))
cont2 = BATT_MAH / (display(0.25) + ESP_LINK + fpga_ma(FPGA[1]))
print()
print(f'Full mode without a break (a game): {cont2:.1f}-{cont:.1f} h')
print(f'Lite face on without a break: {BATT_MAH / (display(apl) + ESP_ACTIVE):.1f} h')
