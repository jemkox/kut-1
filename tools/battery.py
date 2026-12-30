#!/usr/bin/env python3
# battery.py — Watch 1 (KUT-1 / P131 / A10) battery life from a day's use,
# with every current labelled by where it comes from:
#   D = datasheet or maker, M = measured here, A = assumption to replace
#   with a measurement on the first KUT-1 board.
# docs/watch1/BATTERY.md explains the numbers and the measurement checklist.
#   python3 tools/battery.py [FACE.png]  (default docs/watch1/img/w1_clock.png)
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

# ---- A10 / P131 cell & conversion ----
BATT_NOM_MAH = 450            # D: round 35 mm Li-Po, 4.4-4.6 mm (what can be bought: 445-480 mAh, offers of 2026-12-30; was 530)
BATT_USABLE = 0.90            # A: 90 % usable capacity (cutoff margin + aging)
BATT_MAH = BATT_NOM_MAH * BATT_USABLE
CELL_V = 3.7                  # D: nominal 3.7 V Li-Po (charged to 4.20 V by BQ25180 at 150 mA)
BUCK = 0.88                   # A: TPS62841 / TPS62840 bucks & TPS63900 buck-boost efficiency

# ---- currents from the cell (mA) ----
# Display (TOH143XRT-01C, CO5300): 8 mA black screen (A: driver IC + 60 Hz),
# rising linearly with APL to 8 + 30 mA at full white. M (2026-12-07) on the
# Waveshare CO5300 board at 5 V USB input: W1 Clock +15 mW (~4 mA), full white
# +100-125 mW (~26-33 mA).
def display(apl_val, bright=1.0):
    return 8.0 + 30.0 * min(apl_val, 1.0) * bright


DISP_IDLE = 3.0               # A: CO5300 idle mode (8 colours, low refresh) for AOD
DISP_OFF = 0.68               # D: the module's standby current, typical (TOH143XRT-01C datasheet, section 7).
                              #    The CO5300 alone: 0.11-0.14 mA in sleep-in, 0.003 mA in deep standby

# ESP32-S3-PICO-1-N8R8 on 3V3_AO (TPS63900):
ESP_SLEEP = 1.9               # A: realistic BLE-connected light-sleep floor on VBAT
                              #    (380 uA core light sleep + BLE radio events +
                              #    TPS63900 overhead; bench reports 1.5-2.5 mA)
ESP_IDLE_NOW = 30.0           # A: ESP32 awake & idle with BLE (without light sleep)
ESP_ACTIVE = 40.0             # A: ESP32-S3 at 160 MHz drawing Lite mode over SPI3
ESP_LINK = 15.0               # A: ESP32-S3 awake beside the FPGA (UART link + BLE)

# FPGA + PSRAM + NAND (Full mode only; power-gated off by TPS22916 outside apps/games):
# M (2026-12-07) on Tang Primer 25K: HOME SoC ~80 mW, devkit game ~150 mW at rails.
FPGA_MW = (80, 150)

# Always-on sensors & quiescent floor while sleeping (mA at VBAT):
IMU_LP = 0.065                # D: LSM6DSV16X 30 Hz LP1 (pedometer + double-tap + wrist-tilt)
CROWN_WS = 0.030              # D: TMAG5273A1 wake-up & sleep @ 100 ms interval (~18-30 uA)
CROWN_ACTIVE = 2.30           # D: TMAG5273A1 continuous 16x low-noise while screen is awake
PPG_PERIODIC = 0.100          # A: MAXM86161 15 s HR sample every 10 min (~2.5% duty @ ~4 mA)
TEMP_STANDBY = 0.001          # D: MAX30208 single-shot every 10 min (~0.5 uA standby)
MAG_SUSPEND = 0.001           # D: BMM150 suspended outside compass app (~1 uA)
TOUCH_STBY = 0.010            # D: CST820 standby
GAUGE_Q = 0.023               # D: MAX17048 active (drops to 0.003 mA in hibernate)
PMIC_EXP_Q = 0.020            # D: TCA6416A + BQ25180 + TPS63900 quiescent + 3V3_SW leakage
SENSORS_SLEEP = (IMU_LP + CROWN_WS + PPG_PERIODIC + TEMP_STANDBY +
                 MAG_SUSPEND + TOUCH_STBY + GAUGE_Q + PMIC_EXP_Q)
SENSORS_AWAKE = SENSORS_SLEEP - CROWN_WS + CROWN_ACTIVE


def fpga_ma(mw):
    return mw / CELL_V / BUCK


def day(screen_min, full_min, aod=False, fpga_mw=FPGA_MW[0], esp_sleep=ESP_SLEEP):
    """mAh used in one day: screen_min minutes of Lite mode face, full_min
    minutes of Full mode (FPGA + PSRAM on), the rest asleep (FPGA power-gated off)."""
    face_ma = display(apl)
    rest = 24 * 60 - screen_min - full_min
    lite = screen_min * (face_ma + ESP_ACTIVE + SENSORS_AWAKE)
    full = full_min * (display(0.25) + ESP_LINK + fpga_ma(fpga_mw) + SENSORS_AWAKE)
    idle = rest * ((DISP_IDLE if aod else DISP_OFF) + esp_sleep + SENSORS_SLEEP)
    return (lite + full + idle) / 60.0


def rng(a, b, fmt):
    a, b = sorted((a, b))
    return fmt.format(a) if fmt.format(a) == fmt.format(b) else fmt.format(a) + '-' + fmt.format(b)


print(f'cell: {BATT_NOM_MAH} mAh nominal ({BATT_MAH:.0f} mAh usable at {BATT_USABLE * 100:.0f} %), {CELL_V:.1f} V')
print(f'face: {face}, {w}x{h}: {lit / n * 100:.1f} % of the pixels lit, '
      f'average picture level {apl * 100:.2f} %')
print(f'display with this face: {display(apl):.1f} mA; at 25 % picture level: '
      f'{display(0.25):.1f} mA')
print(f'sleep floor (BLE light sleep + sensors/PMIC + panel off): '
      f'{ESP_SLEEP + SENSORS_SLEEP + DISP_OFF:.2f} mA '
      f'(ESP {ESP_SLEEP:.2f} + sensors/PMIC {SENSORS_SLEEP:.2f} + panel {DISP_OFF:.2f})')
print(f'FPGA + PSRAM in Full mode (power-gated off otherwise): '
      f'{fpga_ma(FPGA_MW[0]):.0f}-{fpga_ma(FPGA_MW[1]):.0f} mA from the cell '
      f'({FPGA_MW[0]}-{FPGA_MW[1]} mW at rails, devkit measurement)')
print()
print('| Day | Screen (Lite) | Full mode | Always-on | mAh / day | Battery life |')
print('|---|---|---|---|---|---|')
cases = [
    ('Light: checks the time', 30, 0, False),
    ('Typical: notifications, a few apps', 45, 20, False),
    ('Typical with always-on face', 45, 20, True),
    ('Heavy: an hour of games', 60, 60, False),
]

for name, s, f, aod in cases:
    used = (day(s, f, aod, FPGA_MW[0]), day(s, f, aod, FPGA_MW[1]))
    life = [BATT_MAH / u for u in used]
    span = (rng(life[0] * 24, life[1] * 24, '{:.0f}') + ' h' if max(life) < 2
            else rng(life[0], life[1], '{:.1f}') + ' days')
    print(f'| {name} | {s} min | {f} min | {"yes" if aod else "no"} | '
          f'{rng(used[0], used[1], "{:.0f}")} | {span} |')

# Sensitivity check on BLE light-sleep floor (1.5 mA optimistic vs 2.5 mA pessimistic)
typ_opt = BATT_MAH / day(45, 20, False, FPGA_MW[0], esp_sleep=1.5)
typ_pes = BATT_MAH / day(45, 20, False, FPGA_MW[1], esp_sleep=2.5)
cont_lo = BATT_MAH / (display(0.25) + ESP_LINK + fpga_ma(FPGA_MW[1]) + SENSORS_AWAKE)
cont_hi = BATT_MAH / (display(0.25) + ESP_LINK + fpga_ma(FPGA_MW[0]) + SENSORS_AWAKE)
lite_cont = BATT_MAH / (display(apl) + ESP_ACTIVE + SENSORS_AWAKE)
no_sleep = BATT_MAH / day(45, 20, False, FPGA_MW[1], esp_sleep=ESP_IDLE_NOW) * 24

print()
print(f'Typical day sensitivity (BLE sleep 1.5-2.5 mA): {typ_pes:.1f}-{typ_opt:.1f} days')
print(f'Full mode without a break (a game): {cont_lo:.1f}-{cont_hi:.1f} h')
# the maker's 80 mA for a full-white panel at 700 cd/m2, in place of our measured 38 mA
bright = 8.0 + 72.0 * 0.25 - display(0.25)
print(f"  with the maker's 80 mA for a white screen: "
      f"{BATT_MAH / (BATT_MAH / cont_lo + bright):.1f}-{BATT_MAH / (BATT_MAH / cont_hi + bright):.1f} h")
print(f'Lite face on without a break: {lite_cont:.1f} h')
print(f'Without light sleep, a typical day: {no_sleep:.0f} h')
print(f'Charge time at 150 mA (BQ25180 ICHG, 0->90 %): ~{BATT_NOM_MAH * 0.9 / 150:.1f} h '
      f'(within the 6 h safety timer; top-off CV adds ~1 h)')
