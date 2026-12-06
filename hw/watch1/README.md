# Watch 1 main board: schematic and PCB setup

Status (2026-12-06, after the pre-fab audit's fixes):
- **Schematic:** complete. ERC: 0 errors, and 3 warnings that are
  deliberate (pins tied to ground: the compass's SDO, the skin
  temperature sensor's GPIO1, the amplifier's pad).
- **Every fitted part has a maker's part number** (MPN and Manufacturer
  fields); test pads, wire pads and the flex's tail are left out of the
  BOM and the placement file.
- **Both boards are completely routed.** Main board: 0 DRC violations at
  KiCad's default severities, 0 unconnected, 0 schematic mismatches. Back
  flex: the same, apart from two notices that the microphones' footprints
  differ from KiCad's library (their outlines moved off the silkscreen).
- **The order files** are in `fab/` and `backflex/fab/` (`gen/fab.py`).
  See Ordering.

**Name: KUT-1.** Kut is the holy blessing Tengri grants in old Turkic
belief. The boards carry Turkic mythology wherever there is room
(`gen/art.py`, drawn as outlines so the Gerbers don't need the font):
- **Back flex, tail:** the logo (`backflex/kut1_logo.png`): KUT-1, "kut"
  in Göktürk runes (q-u-t, right to left) and **Bozkurt's head**, the grey
  wolf of the Asena and Ergenekon legends.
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
  and Ay) in its branches, inside the antenna's keep-out (silkscreen is
  ink, not copper); along the rim **teŋri**, **böri** (the wolf) and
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

**What to buy:** `SHOPPING.md` (the parts pass, prices, links).

Open `watch1.kicad_pro` in KiCad 9. **Don't edit the sheets by hand:** they
are written by `gen/gen_watch1.py` and every run rewrites them. Change the
description there and run:

```
python3 hw/watch1/gen/footprints.py      # watch1.pretty
python3 hw/watch1/gen/gen_watch1.py      # the schematic
python3 hw/watch1/gen/pcb.py             # watch1.kicad_pcb (overwrites the board!)
python3 hw/watch1/gen/place.py           # the first floor plan on it
python3 hw/watch1/gen/flex.py            # backflex/backflex.kicad_pcb (the back flex)
python3 hw/watch1/gen/route.py hw/watch1/backflex/backflex.kicad_pcb   # route the flex
python3 hw/watch1/gen/planes.py          # main board: planes and BGA fan-out
python3 hw/watch1/gen/route.py hw/watch1/watch1.kicad_pcb 20           # route the main board
python3 hw/watch1/gen/fix.py             # the last connections: straight and L-shaped tries
python3 hw/watch1/gen/maze.py            # then a grid router over the signal layers
python3 hw/watch1/gen/finish.py          # screw holes, In3 pours, stackup and thickness
python3 hw/watch1/gen/art.py             # the Turkic art on both boards
python3 hw/watch1/gen/fab.py             # the order files: fab/ and backflex/fab/
kicad-cli sch erc hw/watch1/watch1.kicad_sch
kicad-cli pcb drc --schematic-parity hw/watch1/watch1.kicad_pcb
```

What the scripts check:
- `gen_watch1.py`: every pin of every part is either on a net or marked
  unconnected, and no net has a single pin.
- `pcb.py`: every symbol pin has a pad of the same number in its
  footprint.

Once placement is refined by hand in KiCad, stop running `pcb.py` and
`place.py`. From then on, use
KiCad's "Update PCB from schematic": the footprints are linked to their
symbols.

## How the sheets read

Each pin carries a label with its net name. There are no drawn wires:
pins with the same label are connected, on any sheet. This keeps the
schematic identical to the description and easy to review net by net.
Once the circuit settles, the busy parts (the power sheet) can be redrawn
by hand.

| Sheet | What is on it |
|---|---|
| Power | BQ25120A charger, MAX17048 fuel gauge, TPS63900 (3V3_AO), TPS22916 (3V3_SW), TPS62841 (1V0_SW), TPS62840 (1V8_SW), TLV74112P (1V2_SW); battery, charging pins, side button |
| ESP32 | ESP32-S3-PICO-1-N8R8, 32 kHz crystal, antenna match, test pads, the 33 Ω resistors at its SPI2 drivers |
| FPGA | GW5A-LV25MG121 in six units (banks 0/1, 2/3, configuration, 6/7, power, MIPI), decoupling, configuration pull-ups, 25 MHz oscillator |
| Memory | APS512XXN PSRAM (1.8 V), XT26G08D NAND (3.3 V) |
| Display | the AMOLED's 31-pin FPC, SN74CBTLV3245A bus switch, its 74LVC1G04 enable |
| Sensors | TCA6416A expander, LSM6DSO, TMAG5273, BMM150 (not fitted), DRV2605L and LRA, MAX98357A and speaker, the back flex's socket |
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
- Pin numbers come from the makers' datasheets for the BQ25120A,
  TPS63900, TPS6284x, TPS22916, TLV741P, TCA6416A, SN74CBTLV3245A,
  LSM6DSO, TMAG5273, MAX17048, XT26G08D, MAXM86161A and MAX30208. KiCad's library supplies the DRV2605L, MAX98357A,
  ICS-43434, 74LVC1G04, BMM150 and the passives.

## The PCB file

- **Outline:** a Ø36 mm round board (PARTS_CHECK.md: stacked over the
  Ø35 cell inside the Zeblaze case).
- **Layers and rules:** 6 copper layers (F.Cu, In1 GND, In2 signals,
  In3 power, In4 GND, B.Cu), 75 µm tracks and clearance, 0.2
  / 0.1 mm microvias and 0.3 / 0.15 mm vias. These are the HDI rules
  PCB_PLAN.md asks for (1+4+1, via-in-pad under the BGA). Confirm the
  numbers with the fab's HDI quote.
- **Parts:** staged right of the board, one column per sheet.
- **DRC with schematic parity:** what remains is expected:
  - 493 unconnected pads (nothing is routed);
  - 4 warnings for reference text near the edge.

**Area: the main finding for the layout.** The parts' courtyards add up to
916 mm²: 608 mm² of ICs and connectors, 307 mm² of passives. One side of a
Ø36 board is 1018 mm².
- **One side won't do:** with every part on top, as the stack in
  PARTS_CHECK.md assumes, the board is 88 % full. That is too dense to
  route. Around 60 % is the usual limit.
- **Use both sides:** the measured case has ≈2.5 mm to spare in depth
  (PARTS_CHECK.md, "Measured opened"). Parts up to ≈1 mm tall can go on
  the battery side too, which halves the density.

## The first floor plan (`gen/place.py`)

The board is seen from the display side, 12 o'clock up, with the button at
3 o'clock. The case's features were read from photos of the opened
Zeblaze, taken against a caliper (2026-12-05):

| Feature | Where |
|---|---|
| Heart-rate window | round, Ø ≈ 20 mm, at the centre of the back |
| Speaker box and grille | 9 o'clock, ≈ 11 × 14 mm |
| Charging pins and magnets | 6 o'clock, ≈ 15 mm out |
| Side button | 3 o'clock |
| Microphone ports (confirmed by you, 2026-12-05) | the two holes with white gasket residue: 10–11 o'clock beside the speaker, and 4 o'clock below the button |

| Side | What is there | Courtyards |
|---|---|---|
| Display (top) | FPGA in the middle left, PSRAM above it by its banks 6/7, ESP32 right, chip antenna at the 12–1 o'clock edge, NAND lower right, the panel's tail connector at 6 o'clock, the display bus switch by bank 1 | 448 mm² (44 %) |
| Battery (bottom) | the back flex's socket at 12 o'clock, the regulators under the FPGA, charger, fuel gauge and buck-boost by the charging pins, the battery's pads, the button's pads at 3 o'clock, expander, IMU and hall sensor, the amplifier and speaker pads at 9 o'clock, haptic driver and LRA pads, the test pads | 505 mm² (50 %) |

Each passive sits as close as it fits to the IC it serves: one sharing a
signal net, or one on its rail on the same sheet. This is a starting point
to refine by hand. Decoupling capacitors in particular should move right
under the BGA's power balls.

**What the floor plan raised:**
- **The back flex (done 2026-12-05).** The heart-rate and
  skin-temperature sensors and both microphones sit on their own flex,
  which lies on the back shell's floor. They are on the "Back flex" sheet:
  - The flex's parts are U701 (MAXM86161A), U702 (MAX30208), U703 and
    U704 (ICS-43434), their capacitors, and J701, its tail.
  - They are marked "not on board", so the main PCB leaves them out.
  - The tail plugs into **J603**, an Amphenol F32Q (12 contacts at
    0.5 mm, ≈1 mm tall). J603 sits at the main board's 12 o'clock edge, on
    the battery side, and the tail runs past the battery's edge.
  - Pinout:

    | Contact | Signal |
    |---|---|
    | 1, 8, 12 | GND |
    | 2 | 3V3_AO |
    | 3, 4 | I2C SDA, SCL |
    | 5 | `PPG_INT_N` |
    | 6 | `TEMP_INT_N` |
    | 7 | `PPG_LDO_EN` |
    | 9, 10, 11 | I2S BCLK, WS, DIN |

  - **The flex's own board** is `backflex/backflex.kicad_pro`, generated by
    `gen/flex.py`. Its schematic is the "Back flex" sheet, copied as the
    root of its own project, so the flex checks against it. Both checks
    are clean; only the routing (44 connections) is left.
    - **Outline:** a centre pad over the window, an arm to each
      microphone, and the tail out at 12 o'clock. It is drawn from the
      shell photo, so it is good to about ±1 mm until checked against the
      shell itself. Mic 2's arm runs tight to the wall.
    - **Board:** 2 layers, 0.12 mm thick.
    - **Window side:** the MAXM86161A over the sensor pocket, the MAX30208
      over the oval window, and their capacitors.
    - **Battery side:** the two microphones over their ports, and the
      tail's fingers.
    - `backflex/flex_on_shell.png` shows it laid on the photo.
    - Still to settle with the flex maker: the bend line, and the tail's
      stiffener to the thickness the F32Q takes.
- **The microphones (fixed 2026-12-05).** The ICS-43434 hears through
  its underside. On the main board's battery side that port would face
  the board, with the battery in the way.
  - **On the flex** each microphone sits over a hole in the flex, sealed
    with a gasket to the shell's port: 10–11 o'clock beside the speaker
    (left slot) and 4 o'clock below the button (right slot). Both holes
    still carry white gasket residue, and the contract puts one microphone
    by the grille and one by the button.
  - Both lead to the mic holes on the outside of the case (you checked,
    2026-12-05).
  - The I2S lines now run 20–30 mm over the flex at ≈3 MHz, which is
    fine. `I2S_DIN`'s 100 kΩ pull-down stays on the main board.
- **The antenna sits inside a steel case.** It is at the 12 o'clock edge,
  under the display's glass, the only opening. Its position is still to
  be simulated (D-18).

## Routing

**The router:** Freerouting 2.6.0, the Linux build with its own runtime,
in `~/tools/freerouting`. It came from the project's GitHub release, and
its SHA-256 matches the release's digest. The plain jar needs Java 25,
which this PC doesn't have.

`gen/route.py` exports a board as Specctra DSN, runs the router headless,
and imports the result back.

**The back flex: routed completely** under JLCPCB's regular flex rules
(0.09 mm tracks and gaps, vias 0.15 / 0.35 mm). DRC: 0 violations,
0 unconnected pads, 0 schematic mismatches.
- Freerouting ignores KiCad's board-edge rule, so a 0.2 mm keep-out band
  inside the outline keeps copper off the edge.
- Vias are JLCPCB's regular flex via, 0.15 / 0.35 mm.
- The MAX30208's four centre pads are boxed in by its side pads. Their
  signal pads get vias in the pad (filled and capped), and the ground
  pad is reached around them.

**The main board: completely routed** (2026-12-06, redone after the
pre-fab audit) under JLCPCB's standard 6-layer rules.
- **DRC:** 0 violations at KiCad's default severities, 0 unconnected
  pads, 0 schematic mismatches. ERC: 0 errors.
- **Solid ground:** In1 and In4 are whole ground planes, one piece each
  (875 mm²). They are "power" layers that the router reaches only with
  vias. Signals use F.Cu, In2, In3 and B.Cu: In2 lies over In1 and In3 over
  In4, so every inner signal has an unbroken ground beside it. (The first
  routing ran ~970 mm of signals through the ground planes and cut them
  into 14 and 16 pieces.)
- **In3's free copper** is poured with 3V3_AO, and with the 1V0_SW island
  under the FPGA. The rails themselves are routed as tracks; the pours
  only add to them.
- **The converters' layouts follow their datasheets:** `place.py` puts
  each inductor, input capacitor, output capacitor and set resistor at its
  pin first (`ANCHOR`). Each switch node is 2.1–2.8 mm from its inductor
  and each input capacitor 1.6–4.0 mm from its pin (the TPS63900's was
  14.6 mm before).
- **The PSRAM:** DQ0–7 run 12.7–27.6 mm (14.8 mm spread), DQS 20.7 mm and
  CK 14.4 mm, all over ground. They aren't length-matched: 15 mm is about
  100 ps, which is fine for the OPI PSRAM at the speeds the gateware uses.
  Match them before running it fast.
- **The fab's rules:** 0.09 mm tracks and gaps; vias 0.15 / 0.25 mm,
  through only, filled and capped when in a pad (free at JLCPCB); BGA
  pads at least 0.25 mm. 0.8 mm thick (the Gerber job file says so too;
  it said 1.6 before).

What it took:
- **A via in every FPGA ball that carries a net**, and in the charger's
  inner 3 × 3 balls. At 0.09 mm no track fits between two balls. The
  battery side under these via fields stays clear.
- **FPGA pin swaps:** the display's D1 moved from G8 to L5, and the 25 MHz
  clock from F7 to L4 (GCLKT_4, bank 2, also the PLL's input). Both old
  balls are in the BGA's middle and could not reach out through the via
  field (`fpga/watch/watch.cst`, `PCB_PLAN.md`).
- **The tools:** Freerouting (optimizer off) finished it in one run;
  `gen/maze.py` (a grid A* router on the signal layers that keeps a route
  only if KiCad's DRC accepts it) re-routed six segments that passed
  0.19 mm from the screw holes or 0.082 mm from a via. `gen/cleanup.py`
  removes the copper DRC calls dangling (the router's fan-out stubs),
  cutting a stub back to its last joint rather than deleting a track a
  via sits on.

**Colours:** matte black solder mask, white silkscreen, ENIG (gold) pads,
set in the board's stackup by `gen/stackup.py`. Renders:
`kut1_render.png` (main board) and `backflex/kut1_flex_render.png`. The
part references are on the Fab layer, not printed; on a board this dense
they printed over each other.

**The main board's preparation (`gen/planes.py`):** the two ground
planes, the vias in the FPGA's and the charger's balls, and nine ground
vias under the ESP32's centre pad, all through vias.

## Choices made for this pass

| Part | Choice | Why |
|---|---|---|
| Display connector | OCN OK-F302-31115 (0.3 mm FPC, 1.0 mm high, front flip, bottom contacts) | The TOH143XRT drawing names it for the panel's tail. Footprint from its drawing (`watch1.pretty`) |
| 32 kHz crystal | Epson FC-12M, CL 7 pF, 2012 size; 10 pF each side | ≈1.5 pF stray |
| 25 MHz oscillator | 2016 CMOS (SiT1602 class), 3.3 V | |
| Antenna | Johanson 2450AT18A100 at 1 o'clock, pi match: series 0 Ω (0201), shunts not fitted | To tune with a VNA on the first board |
| Inductors | 2016 size for the bucks and the charger, 2520 for the TPS63900 (DFE252012F) | |
| Passives | 0201 (resistors, 100 nF, small caps), 0402 (1–10 µF), 0603 (22 µF and bulk) | |

## Ordering

`python3 hw/watch1/gen/fab.py` writes, for each board, a Gerber zip
(copper, mask, paste, silkscreen, outline, plated and unplated drills, the
job file), a BOM with JLCPCB's columns plus the maker's part number, and a
placement file (CPL) with the same parts. It stops if the BOM and the CPL
list different parts.

Main board settings at JLCPCB:
- 6 layers, **0.8 mm**, the 6-layer impedance stackup closest to
  `gen/stackup.py`'s (0.08 / 0.175 / 0.08 / 0.175 / 0.08 mm);
- **via-in-pad, epoxy filled and capped (POFV)**, minimum via 0.15 /
  0.25 mm;
- ENIG, black mask, white silkscreen;
- assembly on **both sides** (87 parts on top, 55 underneath).

Back flex: 2-layer flex, 0.12 mm, a stiffener on the tail sized so the
tail is as thick as the F32Q socket takes, ENIG.

Check before paying:
1. **Rotations** in JLCPCB's placement preview, above all the BGAs
   (U301, U401), the chip-scale parts (U101, U104), the ESP32 (U201), the
   connectors (J501, J603) and the antenna.
2. **Part numbers to confirm by hand:** the 25 MHz oscillator's SiTime
   code (SiT1602BI-13-33E-25.000000: 2016, ±50 ppm, 3.3 V, output enable)
   and the Epson FC-12M's full order code.
3. **The display's FPC:** which end of the OK-F302-31115 holds contact 1,
   checked against the panel's real tail (Not settled, 2).

## Not settled

1. **Pin numbers:** every part's are now checked.
   - The APS512XXN-OBR-BG's ball map comes from AP Memory's CAD model
     (SamacSys, downloaded 2026-12-05). The footprint here is generated to
     match: A1 empty, 0.37 mm pads. Its license forbids passing the model
     itself on.
   - MAX17048 and XT26G08D: from their datasheets.
   - MAXM86161A and MAX30208: from their datasheets and CAD models.
2. **Footprints checked (2026-12-05):**
   - **ESP32-S3-PICO-1:** Espressif publishes no land pattern for it. Their
     KiCad library has none (a request is open there), and the datasheet
     gives only the package drawing. Ours follows that drawing: 0.22 ×
     0.45 mm pads at 0.4 mm, 0.18 mm between pads, a 3.9 mm centre pad
     with a split paste pattern.
   - **OK-F302-31115:** its drawing gives one row 16 contacts (C = 9.00 mm)
     and the other 15 (B = 8.40 mm). Only odd contacts in the 16 row put
     contacts 1 and 31 at both ends, which is how ours is laid out.
     Which end holds contact 1 can only be told from a sample. If it is
     mirrored, the fix is the footprint's pad numbers, not the wiring.
   - **The antenna:** KiCad's Johanson footprint has no keep-out, so
     `place.py` adds two (2026-12-06 audit: the old one let tracks, pads
     and parts in). From the chip to the board's edge and 1.5 mm around
     it: on In1–In4 and the bottom, nothing at all; on the top, no pour
     and no vias, only the antenna and its feed track. Placement keeps
     every other part out of it on both sides.
3. **Placement:** the first floor plan is done (above).
   - **Depth (measured 2026-12-05):** the shallowest spot is 8 mm, at the
     edge where the old board sat. Our stack below the display needs
     5.6 mm (`PARTS_CHECK.md`), so it fits.
   - **Screw holes (measured 2026-12-05):** two, 15 mm from the centre at
     about 4 o'clock (by mic 2's port) and 7 o'clock (by the charging
     pins). They take the case's own screws: flat head 1.8 mm, 3.5 mm long,
     about M1.2 self-tapping. The board has 1.3 mm unplated holes there
     (H1, H2), with copper kept 0.2 mm clear and parts moved away.
   - **The antenna** sits at 1 o'clock (9.7, −11.5): at 12 o'clock its
     keep-out ran into the back flex's socket (J603). Its match is tuned
     with a VNA on the first board.
4. **The FPGA's draw** (the power meter): it confirms the TPS62841 for
   1V0_SW.
5. **VDD12M** with MIPI unused: the TLV74112P stays until Gowin says the
   rail may be left off.
6. **Power-up order** of the FPGA's rails (DS1103), if Gowin gives one.
