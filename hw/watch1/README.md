# KUT-1 (Watch 1) hardware

Where it stands and what is open: `docs/watch1/STATUS.md`. What to buy: `SHOPPING.md`.

| Folder | What |
|---|---|
| `kut1/dfm/P131/` | the main board: KiCad project, Gerber zip, BOM and placement. **The only current board** |
| `kut1/flex/` | the back flex and its order files |
| `cnc/a10/` | the case (`a10.py`, `verify.py`, `cradle.py`), STEP files, `pcbway_resubmit/` |
| `drawings/` | PDFs of board and case |
| `sim/` | simulations (voltage drop, drilling, heat, signals, antenna) |
| `render/`, `viewer/` | pictures and 3D viewer (current; only the 4K files show the older case with the badge) |
| `kam/` | drum box and leather work |
| `gen/` | only shared helpers are left: `fab.py` (order files), `art.py` (runes), `footprints.py`, `parts.py`, `kicad.py`, `sexp.py` |

The board is locked. Its KiCad files are the source: edit those, no script regenerates them any more. The old generators, routers and boards
(P125 to P130) are in Google Drive, `KUT-1/archive-2026-12-26/`.

**Name: KUT-1.** Kut is the holy blessing Tengri grants in old Turkic
belief. The boards carry Turkic mythology wherever there is room
(`gen/art.py`, drawn as outlines so the Gerbers don't need the font):
- **Back flex, tail:** the logo: KUT-1, "kut" in Göktürk runes (q-u-t,
  right to left) and **Bozkurt howling**, the grey wolf of the Asena and
  Ergenekon legends (since 2026-12-09 the same traced wolf as the main
  board's; the hand-typed 14-point head printed as a blob).
- **Back flex, skin side**, seen through the caseback window: **Bozkurt
  howling** at the sky on the tail's root; **Umay**, the mother goddess
  who guards life, beside the heart-rate sensor; **teŋri** between the
  sensors.
- **Main board, display side, along the rim:** the opening of the **Kül
  Tigin inscription** (Orkhon, 732), "üze kök teŋri asra yagız yer", when
  the blue sky above and the brown earth below were made; and **kut :
  Umay : Ötüken**, Ötüken being the khagans' sacred forest-mountain.
- **Main board, display side:** **Kün**, the eight-rayed sun, over
  **teŋri**, and Bozkurt howling.
- **Main board, battery side:** the **world tree** (Ulu Kayın, Bayterek),
  roots in the earth and crown in the sky, with the sun and the moon (Kün
  and Ay) in its branches (silkscreen is ink, not copper); along the rim **teŋri**, **böri** (the wolf) and
  **Ötüken**.
- **The watch's start-up screen** (`tools/make_kut_logo.py`), the whole
  round panel for 2 s, in runes only: Bozkurt howling in the Göktürk
  flag's sky blue (#5DB8EE, as Wikimedia Commons draws it), a white ring of
  runes all the way round the edge (kök türük budun, teŋri, kut, böri,
  Umay, Ötüken and the Kül Tigin line), and under the wolf the name, "kut
  : bir" (KUT-1: Old Turkic writes numbers as words).
- **The howling wolf** is a public-domain (CC0) silhouette from
  OpenClipart, kept with its source in `art/`.

The runes read right to left, as cut in the stones, with the
inscriptions' two-dot word separator. They use Noto Sans Old Turkic (SIL
Open Font License), installed on this PC; the art script renders them
and thickens every stroke to the 0.15 mm silkscreen minimum.

## How the sheets read

Each pin carries a label with its net name. There are no drawn wires:
pins with the same label are connected, on any sheet. This keeps the
schematic identical to the description and easy to review net by net.
Once the circuit settles, the busy parts (the power sheet) can be redrawn
by hand.

| Sheet | What is on it |
|---|---|
| Power | BQ25180 charger, MAX17048 fuel gauge, TPS63900 (3V3_AO), TPS22916 (3V3_SW), TPS62841 (1V0_SW), TPS62840 (1V8_SW), TLV74112P (1V2_SW); battery, charging pins, side button |
| ESP32 | ESP32-S3-PICO-1-N8R8, 32 kHz crystal, antenna match, test pads, the 33 Ω resistors at its SPI2 drivers |
| FPGA | GW5A-LV25MG121 in six units (banks 0/1, 2/3, configuration, 6/7, power, MIPI), decoupling, configuration pull-ups, 25 MHz oscillator |
| Memory | APS512XXN PSRAM (1.8 V), W25N04KV NAND (3.3 V) |
| Display | the AMOLED's 31-pin FPC, SN74CB3Q3245 bus switch, its 74LVC1G04 enable |
| Sensors | TCA6416A expander, LSM6DSV16X, TMAG5273, BMM150 (fitted since 2026-12-07, at 1 o'clock), DRV2605L and LRA, MAX98357A and speaker, the back flex's socket |
| Back flex | MAXM86161A, MAX30208, the two ICS-43434 and the flex's tail (a separate board) |

## Sources

- The FPGA's balls: Gowin UG985 1.9.5E "Pin List MG121N"
  (`gen/gw5a25_mg121n.csv`). The signals on them come from
  `fpga/watch/watch.cst` and `docs/watch1/PCB_PLAN.md`.
- The ESP32's GPIOs: `PCB_PLAN.md`. The pin numbers come from the PICO-1
  datasheet v1.2, table 2-1.
- The rails: `docs/watch1/POWER_PLAN.md`, "In the schematic" lists what the
  datasheets changed.
- The interface, I2C devices, expander pins and audio: contract §7
  (rev 1.26 assigns three expander pins).
- The display connector: the Tailor Pixels TOH143XRT-01CG2 datasheet's
  "Module Interface" table.
- Pin numbers come from the makers' datasheets for the BQ25180,
  TPS63900, TPS6284x, TPS22916, TLV741P, TCA6416A, SN74CB3Q3245,
  LSM6DSV16X, TMAG5273, MAX17048, W25N04KV, MAXM86161A and MAX30208. KiCad's library supplies the DRV2605L, MAX98357A,
  ICS-43434, 74LVC1G04, BMM150 and the passives.

