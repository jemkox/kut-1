# The ESP32-S3 firmware: looking after the FPGA

Status (2026-11-13): the ESP32's job towards the FPGA is written, and the
phone through Gadgetbridge (below). Its logic passes on the PC, and in
simulation it brings the SoC from power-on to the watch face with the
phone's time and notifications. The Zephyr app around it (`esp32/`) builds
for the ESP32-S3-DevKitC-1 N8R8 with no warnings (`make esp32_build`,
431 KB with Bluetooth). Nothing has run on an ESP32 yet.

## What it does

The contract gives the ESP32-S3 the FPGA's power, configuration and boot
(§8–§11). The firmware is in three layers:

| Path | What | Runs |
|---|---|---|
| `common/w1link/` | The link protocol v1 engine (§10): COBS framing, CRC-16, stop-and-wait with 20 ms and 3 retransmissions, duplicate `seq` filter, `HELLO` sessions. `w1proto.h` holds the message types, payload helpers and a civil date from unix days. **Shared with the FPGA's Zephyr** (`zephyr/drivers/link`) | everywhere |
| `esp32/w1esp/` | Plain C with no OS. `w1_esp.c`: the configuration sequence (§8), slot selection and failed-boot counting (§9.3), and the power states CONFIG → BOOTING → RUN → SHUTDOWN → OFF (§11), with the deadlines and the heartbeat watchdog. `w1_touch.c`: CST820 reports to `TOUCH_EVENT`s (down, move, up, long press, four swipes) | ESP32, PC tests, simulation |
| `esp32/src/` | The Zephyr app: the hardware behind `struct w1_esp_hal` (`hal.c`), and `main.c` (one thread owns the FPGA logic; touch; the shell's `time` command). Pins in `esp32/boards/esp32s3_devkitc_esp32s3_procpu.overlay` | ESP32 (builds; not run) |

### Configuration (§8)

1. Power: `FPGA_PWR_EN`, 5 ms for the rails. Only then are switched-domain
   pins driven. The NAND is on that rail, so even reading image headers
   needs the FPGA's power on. SPI2 and UART1 start uninitialised
   (`zephyr,deferred-init`) for the same reason (§7.3).
2. Pick the slot: the headers of `bit_a` / `fw_a` and `bit_b` / `fw_b`.
   The higher generation wins, then the active slot. Slots marked bad are
   skipped, and if both are bad it falls back to `bit_golden`.
3. `RECONFIG_N` pulse, then the bitstream from NAND (skip-bad-block) into
   PSRAM with its CRC-32. Only if the CRC matches does it go over SSPI, as
   one burst. Then wait for `DONE`, let go of the bus, and bring UART1 up.

The PSRAM step is new (contract rev 1.17). Gowin's write-SRAM command holds
SSPI's chip select low for the whole bitstream, and the NAND shares SCK and
MOSI. So the NAND cannot be read in between, as the old page-by-page text
assumed.

### Booting and running (§8 steps 7–9, §11)

- `HELLO(stage 0)` from the boot ROM within 500 ms of DONE gets a
  `HELLO_RSP`. It names the slot and gives the time.
- `HELLO(stage 2)` within 2 s of that marks the boot good. The slot's
  failure count goes to 0 in NVS, the state goes to RUN, and `TIME_SYNC`
  follows.
- In RUN, five missed heartbeats (5 s) count as a hang: a power cycle and a
  failed boot.
- Each failure counts against the slot. After 3, the slot is marked bad and
  the other one boots.
- `PWR_DOWN_REQ` → `PWR_DOWN_ACK`, or the grace period runs out, then the
  power goes off. `SLEEP_REQ` and `BOOT_SELECT` (a console image found in
  `bit_apps`) go through the same shutdown.
- A `HELLO(stage 0)` in RUN means the FPGA restarted by itself; it is booted
  again.

## The phone (Gadgetbridge)

The watch talks to [Gadgetbridge](https://gadgetbridge.org), the free
Android companion app. It uses Gadgetbridge's Bangle.js protocol: text
lines over the Bluetooth LE Nordic UART service. Gadgetbridge recognises a
device by its name ("Bangle.js…", "Espruino…" and a few others) and the
service, so the watch advertises as **"Espruino W1"**
(`CONFIG_BT_DEVICE_NAME`). In Gadgetbridge it then shows up as a Bangle.js.

| Phone to watch | On the link (§10.4) |
|---|---|
| `setTime(S);E.setTimeZone(H)` | the ESP32's clock, then `TIME_SYNC` |
| `GB({t:"notify",id,src,title,body,sender,reply})` | `NOTIFICATION` kind 1; 3 canned replies when it can be answered |
| `GB({t:"notify-",id})` | `NOTIFY_DELETE` (new, rev 1.18) |
| `GB({t:"call",cmd:"incoming",name,number})`, then `accept` / `reject` / `end` | `NOTIFICATION` kind 2, id `0xFFFF_FFFE`, then `NOTIFY_DELETE` |
| `GB({t:"musicinfo",…})`, `GB({t:"musicstate",…})` | `MUSIC`, with both: state, position, artist, title |
| `GB({t:"weather",temp (K),hum,code,loc,…})` | `WEATHER`, °C × 10 |
| `GB({t:"find",n})` | the ESP32 itself: the motor pulses until the phone turns it off |

| FPGA to phone (link) | Line for Gadgetbridge |
|---|---|
| `NOTIFY_ACTION` dismiss / reply n / accept / reject | `{"t":"notify","id":…,"n":"DISMISS"}`, `…"n":"REPLY","msg":"On my way"}`, `{"t":"call","n":"ACCEPT"}` / `"REJECT"` |
| `MUSIC` play-pause, next, previous, volume | `{"t":"music","n":"playpause"}` and so on |
| `FIND_PHONE` | `{"t":"findPhone","n":true}` |
| `LOG` | `{"t":"info","msg":…}`: the portless watch's console |

**Details:**
- **Text:** Gadgetbridge sends JavaScript as Espruino reads it: `\xHH`,
  `\uHHHH`, octal escapes, raw ISO-8859-1 bytes, and `atob("base64")` when
  that is shorter. `w1_gb.c` turns all of it into UTF-8 for the link and
  cuts long text on a character boundary.
- **Queue:** messages that come while the FPGA is off or booting wait in
  a queue of 8 and go out once it runs.

**Code:** `esp32/w1esp/w1_gb.c` (plain C) and `esp32/src/phone.c` (Zephyr
Bluetooth). Tests:
- `tests/esp32/test_gb.c` (in `make esp_host_test`, 54 checks) uses the
  exact lines Gadgetbridge's code builds.
- `make esp_cosim_test` sends a time, a notification and the weather
  through the simulated ESP32 to the clock face, and the face's dismissal
  comes back to the "phone".

**Not done yet:**
- Gadgetbridge's alarms, battery status, steps, heart rate and calendar
  (the sensors are not driven yet).
- Notification screens and replies on the face.
- Pairing with bonding (encryption).
- A real phone: nothing has run over the air.

## The vibration motor

`esp32/w1esp/w1_haptic.c` drives the TI DRV2605L (I2C 0x5A) and a
6 × 2.5 mm coin LRA (2026-12-07: the Ø8 one had no room in the case). The
makers' pages (INEED LRA0625, Vybronics VG0625001U / 002U) give 0.7 V rms
rated, 0.75 V rms at most, and 260 Hz. From the DRV2605L's LRA formulas,
with the default 300 µs sample time:

- `RATED_VOLTAGE` 27
- `OD_CLAMP` 39 (0.75 V rms)
- `DRIVE_TIME` 14 (half the 260 Hz period)

At start-up the driver runs the chip's auto-calibration (about 0.6 s). It
then plays effects from the chip's LRA library with the internal
sequencer: effect, 100 ms gap, effect, in groups of up to four, and back
to standby when done. Repeat 255 plays until stopped.

| Who | What plays |
|---|---|
| FPGA, `HAPTIC` (§10.4) | any library effect (1–123), `repeat` + 1 times; repeat 255 until a `HAPTIC` with repeat 254 |
| Phone notification | double click (effect 10) |
| Incoming call | strong pulses (52) until it is answered, rejected or ends |
| Gadgetbridge "find my watch" | strong pulses until the phone turns it off |

`tests/esp32/test_haptic.c` (in `make esp_host_test`, 27 checks) runs the
driver against a register model of the DRV2605L. The model checks:
- reset values, and the device ID read at start-up;
- GO ignored in standby;
- calibration timing, and calibration failing with no motor;
- the sequencer playing effects and waits in time.

The driver is checked for calibrating with the LRA's numbers, ten plays
with nine gaps, play-until-stopped, a new effect replacing one in progress,
and never pressing GO in standby. Zephyr has its own DRV2605 driver; this
one is portable C so it runs in the PC test, and it handles the repeats
the link protocol needs.

**Bring-up:** if calibration fails (`LRA calibration failed`), the motor
is not connected, or its numbers differ from the datasheet's. The
calibration's results (compensation, back-EMF, gain) are logged; saving
them in NVS would skip the 0.6 s calibration at every start.

## Lite mode: the ESP32's own face

**The look (2026-12-05):** the deck's HUD (`phone/deck/THEME.md`): ice blue
`#29D3FF` and ice white on near-black `#03070F`, steel `#1C3A5E` hairlines,
small capitals with wide letter spacing. The face: twelve ticks on a ring
(the quarters brighter) and a dot going round it once a minute, the time
in the clock's 96 px digits, a hairline under it and the date in spaced
capitals, a "W1 / LINKED" tag that lights while the phone is connected,
the latest notification in a hairline card, "▲ GAMES" at the bottom. The
game list: framed tiles with an ice accent bar, all inside the circle,
"▼ FACE" at the bottom. In a devkit game the picture keeps its 3:2 shape
(384 × 256, 1.6 ×) inside a steel frame with ice corner brackets, the
buttons are hairline boxes with the deck's cut corners, and the loading
bar is ice on a steel track.

While the FPGA is off, the ESP32 draws the watch face itself (contract
§11). The panel is the same 1.43″ 466 × 466 QSPI AMOLED class as the
watch's: a CO5300 on the TOH143XRT-01CG2, an SH8601 on the Waveshare
board. Same protocol, two init sequences: the module maker's for the
CO5300, and one after Waveshare's demo for the SH8601.

**The quad trick:** the panel takes the opcode, the address and the
command parameters on one line (D0) and the pixels on four. The ESP32's
SPI sends commands and addresses on one line only and data on four, so
`esp32/w1esp/w1_amoled.c` sends every transaction as quad data:
- the single-line part is spelled out on D0, one bit to a nibble;
- the pixels follow at full quad speed.

A full frame is 434 KB, about 22 ms at 40 MHz.

`make amoled_test` replays the driver's exact transactions into the CO5300
model (`tb/co5300_model.sv`), twice:
- the CO5300 init, against the model as the real module (QSPI mode,
  RGB565, TE on, even windows, column offset 6);
- the SH8601 init, against its generic panel.

Both runs: no protocol errors, both frames counted, odd windows refused,
all 217 156 pixels right.

**On the board:**
- `esp32/src/amoled_disp.c` is a Zephyr display driver on SPI3 in
  half-duplex quad: CS 9, CLK 10, D0–D3 on 11–14, RESET 21, power 42.
  Zephyr's pin table has no SPI3 D2 / D3, so those two go through the GPIO
  matrix in the overlay.
- `esp32/src/lite.c` is the LVGL face, in its own thread. It shows the
  time from the phone in the clock's 96 px digits, the date, a green dot
  while the phone is connected, and each notification for ten seconds.
- **Handover:** when the FPGA powers up, the face stops drawing and the
  panel keeps its image. On the watch board, releasing the display pins
  waits for that board's pin assignment, so its build has no Lite mode
  yet.

**On the Waveshare board (2026-11-24): the face shows.** What it took:
- **Which chip.** The board ships with an SH8601 or a CO5300. Waveshare's
  demo tells them apart by reading register 0xDA bit-banged on the pins
  (0x86: SH8601). `esp32/src/amoled_probe.c` does the same before the SPI
  driver takes the pins (`probe-id;` in the overlay). Ours read 0xFF: a
  CO5300. That version starts with Waveshare's own sequence
  (`W1_AMOLED_CO5300_WS`: no manufacturer page settings) and column offset 6;
  the SH8601 has none.
- **Single line.** Commands and pixels go as 0x02 writes on D0
  (`single-line;`), at 40 MHz: a full frame in ≈87 ms instead of 22 ms on
  four lines. The face redraws little, so that is enough for Lite mode.
- **Why not four lines.** The driver has three framings (`lcd mode` in the
  shell): `quad` (the one-line part spelled out on D0, as on the watch's
  FPGA), `single`, and `split` (commands and the 0x32 header on one line,
  the pixels on four). Through Zephyr's ESP32 SPI driver:
  - a start-up sent `quad` leaves the panel dark;
  - `split` starts the panel, and solid fills look right, but real pictures
    arrive sheared and recoloured (the face's white digits on black came out
    as a slanted yellow shape): the four-line data slips out of alignment
    somewhere in the driver;
  - SPI_LOCK_ON is gone from the driver's operation flags, so the
    configuration can change inside one transaction (needed by `split`).
- **Touch** works (swipe up for the game list, down for the face). The
  touch chip's INT is not wired on this board (only TP_SDA / TP_SCL on
  GPIO 47 / 48 in the schematic), so with no `touch-int-gpios` the ESP32
  polls the chip instead of waiting for INT.
- AMOLED_EN (GPIO 42) is not connected on this board (R9 not fitted in the
  schematic); the panel runs from 3.3 V directly.

**Bring-up shell (`lcd`):** `lcd mode single|quad|split [hz]`, `lcd init`
(reset, start-up, display on), `lcd fill <rgb565> [rows]`, `lcd cmd <hex>
[params]`, `lcd reg <hex> [n]` (bit-banged reads; this panel answers none:
every register reads as the line's pull).

**Still open:** where the four-line data slips (the GPIO-matrix routing of
D1–D3, or the driver's DMA or chunking in half-duplex quad).

## HOME on the ESP32 (contract rev 1.25)

The face above is now the watch's home screen. The FPGA is powered only
while a game runs, which keeps its rail off the rest of the time.

- **Boot:** the ESP32 no longer boots the FPGA's `HOME` image. It reads the
  assets index and the console image headers with the NAND's rail up and
  the FPGA unconfigured (`w1_esp_scan_games`), lowers the rail, and hands
  the games to the face. The state stays OFF throughout.
- **The game list:** swipe up on the face for the GB games in the index,
  tap one to play it, swipe down to go back. Touch goes to the face while
  the FPGA is off, to the FPGA while it runs (as the game's buttons).
- **A game:** the tap calls `w1_esp_play(id, false)`. The console image
  boots, the save goes in, and on exit the save comes back, is written to
  `csave`, and the FPGA goes off. The face takes the panel back.
- **The old way:** `CONFIG_W1_HOME_FPGA=y` boots `HOME` at power-up and
  after each game, as before. Its launcher still works through
  `BOOT_SELECT`.

`make esp_host_test` checks the new path on the fake board: the game list
read with the rail up once and down again, no bitstream sent; then a game
from Lite mode and back with no `HOME` image booted at either end, its new
save read back from `csave`.

## Trying the phone link on the Waveshare board

The sandbox's ESP32 (contract §15) is the Waveshare
ESP32-S3-Touch-AMOLED-1.43. It has no FPGA, so `make esp32_build_waveshare`
builds the firmware with `CONFIG_W1_FPGA=n`, moves the FPGA's pins off the
board's display, and puts the log and shell on its USB-C port
(`esp32/boards/waveshare_amoled143.overlay`, `esp32/waveshare.conf`). Its
screen shows the Lite-mode face (below).

1. `make esp32_build_waveshare`, then plug the board in and flash it:
   `west flash -d build/esp32_ws` (in `~/tools/zephyr-venv`). If it does not
   connect, hold BOOT while pressing RESET.
2. Open the log: `python3 -m serial.tools.miniterm /dev/ttyACM0 115200`.
   Expect: `advertising as "Espruino W1"`,
   `no FPGA on this board: phone, touch and haptics only`,
   `no DRV2605L` (the board has no motor driver), and `Lite-mode face up`
   with "--:--" and "no time yet" on the screen.
3. On the phone, install Gadgetbridge (F-Droid), tap **+**, and pick
   "Espruino W1". It is added as a Bangle.js. Expect `phone connected`,
   `time from the phone, zone N min`, the time on the screen and a green
   dot at the top.
4. Send a test notification from Gadgetbridge (Debug menu): expect
   `notification ... from ...: ...` in the log and on the screen for ten
   seconds. Calls, music and weather show as
   `from the phone: ...`.
5. In the shell, `time` still sets the clock by hand.

**Tried on 2026-12-04** with the RedMagic 12 Pro and Gadgetbridge from
F-Droid (the plain build: no internet permission; the Bangle.js edition
would work too). Found as "Espruino W1" and added as a Bangle.js. Log:
`phone connected`, `time from the phone, zone 60 min` (the face showed the
right time), `from the phone: is_gps_active` (Gadgetbridge asking about GPS,
only logged), and a test notification from the Debug menu on the screen
(`notification ... from Gadgetbridge: Title`). The four SSPI wires of
`BRINGUP.md` step 10 stayed on: this build never drives those pins.

## The watch's flow on the devkit (2026-12-04)

The Waveshare board wired to the Dock (BRINGUP.md step 10's four JTAG wires
and J7's EN jumper, plus the Balatro port's UART link on the UATR connector)
runs HOME's real flow with the devkit's stand-ins (`src/devkit_game.c`,
`CONFIG_W1_DEVKIT_GAME`, on in `waveshare.conf`):

| The watch | The devkit |
|---|---|
| the NAND's design and game | an area of the ESP32's flash at 0x400000, written by `make esp32_devkit_game` (`tools/devkit_game.py`: "W1DK", the design as raw bytes, the game) |
| SSPI | JTAG on the same four balls (`w1esp/w1_gowin_jtag.c`, openFPGALoader's GW5A sequence, the GPIO registers written directly) |
| the FPGA's power off | its SRAM erased over JTAG |
| the FPGA drawing on the panel | the picture over the UART link, the Balatro port's 'W1' line packets, drawn 400 × 300 by the ESP32 |

Swipe up on the face: "Balatro (devkit)" is in the list. A tap: the face
stops, the design goes in over JTAG, the game to the design's serial loader,
then the picture. On the picture a swipe is the d-pad (moving between
cards), a tap A and a long press (0.5 s) B; above it **START** and **EXIT**,
below it **PLAY HAND** (L) and **DISCARD** (R), drawn as buttons in the
deck's ice blue. Holding EXIT for 1.5 s (it fills as it is held) leaves: the
FPGA is erased and the face comes back. (The first version was the Balatro
app's 3 × 3 grid of invisible zones, and leaving meant holding the ST
corner: hard to find, and bad for a card game.) `play 0xBA1A7120` in the shell starts it too.

**Game Boy games (2026-12-05):** slot 1 holds a Game Boy game on the devkit
console (`rtl/gbc/gbc_dev.sv` built with `GBC_DEV_UART=esp`, its UART on the
PMOD): the ESP32 does `tools/gbc_dev.py`'s part (the ROM and the save into
the Dock's SDRAM, the core started, the lines drawn at 2x in the watch's
own window, the watch's console touch layout from `w1_console.c`, the
cartridge RAM read back on leaving and kept at 15 MB in its flash). Its
packets carry no length ('A' 2 bytes, 'S' 9, 'F' 2, 'D' as asked, 'L' pixel
runs to 160), so it has its own parser. `make esp32_devkit_gb ROM=game.gbc`
puts a game of your own there. With cgb-acid2 from a cold, empty-flash
FPGA: the design in 1.6 s (status `76026238`, Wakeup Done), the ROM in
0.18 s, about 60 frames a second, no bad packets. Checked by eye the same
day: the test picture right, the exit hold back to the face, and Balatro
again from the list.

**Loading from a cold FPGA** needed two fixes (BRINGUP.md step 10): the
checksum after the SRAM write is the one openFPGALoader computes
(`tools/gowin_checksum.py`), not the `.fs` header's, or the design never
wakes; and no RELOAD first (after it a cold GW5A read all zeros until a
TAP reset).

**Measured (2026-12-04):** the design, 928 453 bytes, in **1.7 s** over JTAG
(8.9 s with Zephyr's GPIO calls), DONE set; the game, 394 764 bytes, and the
loader's OK 3.2 s later; the picture at **59.7 fps**, no bad packets, no
overflow. The game's buffers (145 KB) are in the PSRAM: the internal RAM
has no room beside BLE and LVGL. The game and its design stay outside this
repository (the Balatro port in `~/agent-workspace/balatro-port`; `DK_FS`,
`DK_GAME`).

## KUT-1, the watch's own board (2026-12-07)

`make esp32_build_kut1` builds the firmware for the watch's main board:
`esp32/boards/kut1.overlay` over the DevKitC overlay (which already holds the
watch's FPGA, link, SPI2, microphone and I2C pins), with `esp32/kut1.conf`.
The pins were checked against the board file (U201, U601). What it adds:

- **Lite mode's panel** on SPI3, quad: CLK IO38, D0–D3 IO39–42, CS IO0
  (the SPI-boot strap's pin, pulled up). The panel's TE is on IO47, not used
  by the driver yet.
- **The TCA6416A expander** at 0x20, driven by Zephyr's pca95xx driver (the
  same registers as the PCA9555), its INT on IO5. The panel's reset (P0_0)
  and supply (P1_2) belong to the panel's driver; hogs release the touch
  chip's reset (P0_1) and enable the haptic driver (P1_4), and keep the
  amplifier off (P1_1). They run at priority 71, after the expander (70)
  and before the panel (85).
- **The side button** (bench only on KUT-1: A10 has no push button) on the expander's P1_6: the FPGA node's new
  `button-gpios`, which `main.c` polls in Lite mode (the Waveshare board
  keeps GPIO0, its boot button). Each poll is an I2C read; using the
  expander's interrupt instead would save that.
- **The panel's handover:** while the FPGA is powered, the bus switch U501
  gives the panel to the FPGA (contract §7.3, D-10). The FPGA node's new
  `panel-gpios` (CS, CLK, D0–D3) are made inputs before FPGA_PWR_EN goes
  high and given back to SPI3 after it goes low (`hal.c`), so the ESP32
  never drives a line the FPGA drives.
- **The speaker's data** on I2S0's output, IO46, beside the microphones'
  clocks; no playback code yet.
- **The crown** (2026-12-19): U603, a TMAG5273A1 at 0x35 (`crown@35`),
  reads the diametrically magnetised ring on the A10 crown's axle.
  `w1esp/w1_crown.c` (tested on the PC: `tests/esp32/test_crown.c`, 1681
  checks) reads the field, learns the off-axis ellipse during the first
  turn and gives 24 steps a turn; `src/crown.c` polls it every 20 ms while
  awake and sends the steps to the Lite face (`lite_crown()`: forward opens
  the inbox and steps through it, back opens the games or returns to the
  face). While idle the chip runs its wake-up-and-sleep mode with a
  threshold on one axis; a turn of about 20–115° pulls HALL_INT_N (the
  expander's P0_3, `crown-int-gpios`) and wakes the ESP32.
  **Pushing** (2026-12-25, `w1_crown_press`, `tests/esp32/test_crown_press.c`):
  the crown slides in 0.22 mm and the field gets about 10 % stronger. The
  driver learns the resting strength at 24 angles while the crown turns
  (about five turns, then kept in NVS `w1/crown`) and takes a quick rise on
  a still crown as a push: the motor clicks, a short push acts as the side
  button, holding it 0.6 s opens the page picked on the tools page, or
  leaves a game. A push does not wake a sleeping watch. Modelled, not yet
  proven on hardware. J103/`button-gpios` is only for a bench switch.
- **The charger** (BQ25180 0x6A): `src/charger.c` writes the watch's
  settings at boot and polls every 5 s (`w1esp/w1_charger.c`).
- **The other I2C devices** as raw nodes for the application (none read
  yet): LSM6DSV16X 0x6B, BMM150 0x12, MAX17048 0x36, BQ25180 0x6A, MAXM86161
  0x62 and MAX30208 0x51 (its GPIO0 is pulled high by R609, `STATUS.md`). The DevKitC overlay's CST820 (0x15, INT on IO4)
  and DRV2605L (0x5A) stay.
- **Touch and picture (2026-12-29):** the panel sits a quarter turn anticlockwise in the case and cannot scan reversed. `rotation = <90>` in
  the panel's node turns the Lite pictures while they are written (`w1_amoled_set_rotation()`) and the touch points with them
  (`w1_touch_turn()`): panel x = 465 - y, panel y = x. The CST820 pulls INT low only for a moment, so an interrupt keeps the edge for the
  poll. From 21 to 29 December the overlay named a CHSC6540 at 0x2E, without a source: touch would have been dead.
- **The panel's sleep (2026-12-29):** blanking sends display off and sleep in (10h); before, only the picture went dark. Waking sends the
  maker's start-up sequence again with the last brightness (about 65 ms, and at least 120 ms after the last change).
- **An empty cell (2026-12-29):** under 3.30 V at two readings, with no charger, the watch says so and the BQ25180 switches it off until it
  is on the charger (`battery_guard()` in `main.c`). The screen needs 3.3 V; the charger's own cut-off at 3.0 V lets go again at 3.15 V, so the
  watch would have started and died in a loop.

## Light sleep (2026-12-08)

With the screen and the FPGA off, the ESP32 light-sleeps between the BLE
connection's events (`src/sleep.c`, `CONFIG_W1_LIGHT_SLEEP`, on with
`CONFIG_PM` in `waveshare.conf` and `kut1.conf`; the DevKitC build stays
awake). On the Waveshare board the whole board drops from 0.260 W to
0.197 W with the panel off and the phone connected (`BATTERY.md`).

- **What holds it awake:** `w1_sleep_hold()`: the face on (`lite.c`), the
  FPGA powered or the sandbox's game running (`main.c`). Then the main
  loop polls touch and the button every 50 ms instead of 2 ms, and the
  face's thread waits up to 1 s for a touch or an event instead of 40 ms.
- **Who sleeps:** a thread at the lowest application priority, which runs
  only when every other thread waits. It sleeps until the kernel's next
  timeout or the next esp_timer alarm, minus 1 ms, if that is at least
  3 ms away and the radio is in modem sleep; afterwards it moves the
  kernel's system-timer counter on by the time asleep (light sleep stops
  it; `esp_light_sleep_start()` corrects only esp_timer's). `sleep` in the
  shell prints the counts.
- **Not through Zephyr's power management:** Zephyr 4.2's ESP32-S3
  `PM_STATE_STANDBY` waits for an interrupt and then light-sleeps with no
  wake-up source, so the board never wakes; and `esp_light_sleep_start()`
  called from the idle thread with interrupts locked never returned
  (2026-12-08), while the same call from a thread does. `sleep.c`'s PM
  policy therefore picks no state; `CONFIG_PM` stays on only because the
  hal patch keys on it.
- **The hal patch** (`esp32/patches/hal_espressif-light-sleep.patch`,
  applied by `make esp32_patches`, which the Waveshare and KUT-1 builds
  run first):
  - the BT controller's modem sleep, hardcoded off in Zephyr's ESP32-S3
    port: on under `CONFIG_PM`, with the main crystal as its sleep clock,
    kept on in light sleep. The controller says when it may be slept
    through (`esp_bt_controller_light_sleep_ok()`) and sets an esp_timer
    alarm ahead of its next event, as ESP-IDF's PM lock does;
  - no RTC memory segments: the sleep library's deep-sleep wake stub and
    two flags lived in RTC memory, and Zephyr's simple boot cannot load an
    image with such segments (it stops after "libc heap size"). Under
    simple boot with `CONFIG_PM` they go in ordinary memory, and the ROM's
    deep-sleep wake address is left alone (this firmware never deep-sleeps).
- **Known:** the USB console drops while the chip sleeps and the PC finds
  it again as a new `/dev/ttyACM*`; on the PC the shell answers between
  sleeps. On KUT-1 the 32.768 kHz crystal is the radio's sleep clock
  (`CONFIG_W1_EXT_32K_XTAL`), so the main crystal can stop; if it does not
  start, `esp32/patches/zephyr-rtc-crystal-fallback.patch` goes on with the
  RC oscillator instead of stopping. Still to do: touch and the button by
  interrupt (the expander's INT on IO5) instead of the 50 ms poll, and the
  ESP32's own current on KUT-1's VBAT.

## Building

```
cd ~/tools && west update hal_espressif && west blobs fetch hal_espressif
# the Zephyr SDK 0.17.2 minimal bundle in ~/tools/zephyr-sdk-0.17.2, with
# its xtensa-espressif_esp32s3_zephyr-elf toolchain unpacked inside
make esp32_build
```

The build runs under `LC_ALL=C`: in a Turkish locale the Xtensa assembler
lower-cases `I` to a dotless `ı` and rejects register names such as
`IBREAKA1` (any Zephyr ESP32-S3 build fails that way, not just this one).

## Tests

`make esp_host_test` (the PC, with address and undefined-behaviour
sanitisers): 10 997 checks.

| Part | Checked |
|---|---|
| Codec | CRC-16 and CRC-32 check values; COBS on all zeros, a 255-byte run and the 256-byte maximum; dates (2026-11-13 Friday, 2000-02-29, 1969-12-31) |
| Two links | 300 frames each way: everything delivered once and in order on a clean line. With 20 % of frames dropped, everything still delivered (11 frames reported lost, every one an ACK that was lost). With 10 % dropped and 10 % corrupted, 300 and 299 delivered, corrupt frames dropped by CRC |
| Duplicates | the same `seq` twice: ACKed twice, delivered once; `HELLO` with `seq` 0 twice is delivered twice |
| The ESP32 logic | against a fake board: a NAND with slot A (generation 7, a bad block inside `bit_a`) and slot B (generation 6), an FPGA that records SSPI and DONE, and the FPGA's end played by a second link. It checks: slot A streamed with the right CRC; `HELLO_RSP` with slot and time; RUN, `TIME_SYNC` with the zone, NVS written; 20 s of heartbeats; a touch message delivered; a 5 s heartbeat gap power-cycles and counts; two missing `HELLO`s make A bad and B boots; `HELLO(0)` without `HELLO(2)` counts; `BOOT_SELECT` of a missing image; shutdown with `PWR_DOWN_ACK`; a corrupt bitstream in B never sent, falling back to golden. Also no NAND read or UART byte while the FPGA is off |
| Touch | a swipe left, a long press with no swipe after it, a tap, the payload |

`make esp_cosim_test`: the watch's whole start-up in Verilator, both ends
of the link running their real code. The ESP32 logic runs through DPI-C
(`tb/esp_fw_dpi.sv` models the UART; `tb/esp_fw_sim.c` is the board, at
75 000 cycles per ESP32 millisecond). The NAND holds a 1 MB stand-in
bitstream in `bit_a` and W1 Clock (1.47 MB) in `fw_a`, with block 53 marked
bad:

| ESP32 time | Cycle | |
|---|---|---|
| 0 ms | 0 | power on, slot A picked, 1 MB over SSPI (instant here: no real SPI) |
| 15 ms | 109 599 | BOOTING; the NAND boot ROM's `HELLO(0)`, `HELLO_RSP` slot A |
| | 49.4 M | the boot ROM has loaded the clock past block 53; Zephyr's link driver says `HELLO(1)` |
| 703 ms | 51.7 M | the clock says `HELLO(2)`: RUN, NVS written, `TIME_SYNC` |
| | 72.2 M | `W1 CLOCK shows 2026-11-13 15:27:08` (14:27:05 UTC sent, zone +60), the swipe delivered as down, up, swipe left; panel picture checked |

That makes 0.69 s from reset to the face's `HELLO(2)` at 75 MHz, plus the
ESP32's configuration. On the board that adds about 1 s more: 256 NAND
pages and 1 MB over SSPI at 20 MHz. The link counted no errors. The test
also runs the plain `zephyr_clock_test`, where nothing answers on the link,
so the face counts from its built-in time.

## Not done yet

- **Running it.** Nothing has run on an ESP32: flash a DevKitC-1 with
  `west flash -d build/esp32`. With no FPGA or NAND attached it should
  read no assets index, log "HOME on the ESP32: 0 assets" and leave the
  FPGA off.
- **TBCs:**
  - the Gowin SSPI command codes. `hal.c` uses Gowin's configuration
    instruction codes; check them against UG290 and a real GW5A-25.
  - the GPIO numbers. The overlay's are placeholders, since the contract
    assigns them at schematic time.
  - SPI clock rates. Both start at 20 MHz.
- **Still to write:**
  - the rest of the ESP32's work: the IMU, the charger and fuel gauge,
    sleep and wake, and Lite mode on the watch board (its pins).
  - the FPGA side of `PWR_DOWN_REQ` beyond an immediate ACK (no save data
    to flush yet).

## Sandbox FPGA <-> Waveshare AMOLED link (verified 2026-11-30)

The Tang Primer 25K Dock and Waveshare ESP32-S3-Touch-AMOLED-1.43 (SKU 30106)
were wired together as a standalone two-board devkit in
`~/agent-workspace/balatro-port` (`esp32/`, `fpga_esp/`):

- **Wiring (3.3 V LVCMOS33, common GND, 3V3 disconnected):**
  - FPGA Middle PMOD `L5` (`uart_txd`) -> ESP32 `UATR` JST `GPIO44` (`UART0_RX`)
  - FPGA Middle PMOD `K11` (`uart_rxd`) -> ESP32 `UATR` JST `GPIO43` (`UART0_TX`)
  - Top PMOD RAM jumpers and 40-pin SDRAM v1.3 constraints left untouched.
- **Console isolation:** Zephyr console/shell/log stay on `usb_serial`
  (`/dev/ttyACM0`, `CONFIG_UART_CONSOLE=n`), keeping `GPIO43/44` clean for the
  FPGA link.
- **Link & auto-boot (2 Mbaud 8N1):** The FPGA bitstream
  (`w1_balatro_esp_s6.fs`, 65.28 MHz, flashed to SPI flash with
  `openFPGALoader -b tangprimer25k -f`) boots the 2 Mbaud serial loader.
  The ESP32 keeps `game_packet.bin` (395 KB) in flash; on power-up, if no
  video stream arrives, it sends the packet in 16-byte paced chunks (the FPGA
  UART has a 16-byte RX FIFO and no flow control).
- **Display & touch:** Streams 240x160 at 59.7 fps (0 CRC errors) onto the
  CO5300 AMOLED (`400x300` at `(32, 82)` in single-line 40 MHz SPI), with
  FT3168 touch (`0x38` on GPIO47/48) mapped to 8 edge button badges plus
  center = A (60 ms minimum hold, 30 ms release debounce).

