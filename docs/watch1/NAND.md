# The watch's storage: SPI NAND controller

Status (2026-11-13): `rtl/soc/nand_ctrl.sv` passes its unit test and a
bare-metal test on the whole SoC in simulation, both against a model written
from the datasheet. Nothing has run on a real chip yet: the Primer 25K has
no NAND, and its build leaves the controller out (`HAS_NAND = 0`).

## The part

XTX **XT26G08D** (datasheet rev 1.1): 1 GB of SLC SPI NAND, 3.3 V, WSON-8,
8 × 6 mm (contract D-3).

| | |
|---|---|
| Page | 4096 data + 256 spare bytes |
| Block | 64 pages, 256 KB of data |
| Size | 4096 blocks, at most 80 bad from the factory |
| ECC | on the chip, always on, 8 bits per 528 bytes; status in feature `C0h` |
| Times (max) | page read 230 µs, program 750 µs, block erase 10 ms |
| Bus | SPI mode 0, up to 120 MHz; quad reads `6Bh` and quad loads `32h` need QE (`B0h` bit 0) |
| At power-up | every block locked (`A0h` = `38h`): clear it before programming or erasing |
| ID | `0Bh 37h` |

## How it works

Software writes the page address and a command. The controller sends the
SPI sequence, polls the chip's busy flag (20 ms timeout) and sets DONE,
which can also raise PLIC source 4.

| Command | What the controller sends |
|---|---|
| PAGE_READ | `13h` + row, poll, then `0Bh` (one line) or `6Bh` (four) + column + dummy, 4352 bytes into the page buffer |
| PAGE_PROGRAM | `06h`, `02h` or `32h` + column, the 4352-byte buffer, `10h` + row, poll; FAIL if the chip reports P_FAIL |
| BLOCK_ERASE | `06h`, `D8h` + row, poll; FAIL on E_FAIL |
| READ_ID, GET_FEATURE, SET_FEATURE, RESET | `9Fh`, `0Fh`, `1Fh`, `FFh` (+ poll) |

**The page buffer.** Bytes 0–4095 are in the NAND_BUF window at
`0x1000_8000`; the 256 spare bytes are at NAND_CTRL + `0x100`, because a 4 KB
page fills the 4 KB NAND_BUF window. The register map is in
`SYSTEM_CONTRACT.md` §5.4.

**The pins.** All stay high-Z until `CTRL.BUS_EN` is set: the ESP32 owns the
NAND until it hands it over (contract §8). On one line, IO2 and IO3 (WP#,
HOLD#) are driven high. SCK is sys_clk / 2 by default (37.5 MHz at 75 MHz);
`CTRL.LATE` samples read data half a clock later if the board's delay needs
it.

## Results (simulation)

`make nand_test`:

| Test | Result |
|---|---|
| Unit test (`tb/nand_tb.sv`) | pins high-Z without BUS_EN, reset, ID, power-up lock and unlock, QE, factory bad-block mark, erase, page program and read back on one line and on four (1088 words exact each way), SCK at /2, /4 and /8, late sampling, ECC status, a program into a locked block failing, the interrupt; 0 protocol errors |
| SoC (`bench/soc/nand_test.c`) | the CPU drives the same steps through the bus, finds the marked bad block, and programs and reads back a page; 0 protocol errors |
| Page read on four lines | 17,968 cycles (240 µs at 75 MHz) plus the chip's page load, up to 230 µs: about 9–18 MB/s |
| Page read on one line | 70,184 cycles, about 4× slower |

A 4 MB firmware image therefore loads from NAND in about half a second on
four lines.

## Still to do

- A Zephyr flash driver (`watch1,spinand-ctrl`, contract §11) with
  skip-bad-block reads for the boot partitions.
- The boot ROM path: done, below (`make nand_boot_test`).
- On the board: SCK speed and `LATE` setting against real trace delays.

## Booting from NAND (2026-11-13)

`tests/soc/boot_nand.c` is the watch's boot ROM (contract §8–§9), about
3 KB of the 12 KB BOOT_ROM, written in C with no `.data` or `.bss` (its
state lives on the stack in the DTCM):

1. Waits for `RAM_READY`, then sends `HELLO(stage 0, image "HOME")` to the
   ESP32 over UART1 (link protocol v1: COBS frames, CRC-16, at 937 500 baud,
   the divisor from `SYSCTL.SYS_CLK_HZ`) every 20 ms until `HELLO_RSP`
   arrives, and ACKs it. `HELLO_RSP` names the boot slot.
2. Only then sets `CTRL.BUS_EN` (the NAND handover), resets the NAND and
   turns on quad reads with ECC.
3. In `fw_a` or `fw_b`, skipping blocks with the factory bad mark: the
   header page (magic, version 1, header CRC, type 2 firmware, length,
   `load_addr` and `entry` inside RAM), then the payload from the next page
   on into RAM, with its CRC-32. An uncorrectable ECC error stops the boot.
4. `FENCE.I` and a jump to `entry`, interrupts off.

UART0 shows `NAND BOOT hello`, `NAND BOOT slot A gen N, L bytes`, any `bad
block N`, then `NAND BOOT jump`, or `NAND BOOT FAIL <reason>` and a halt: the
ESP32 then gets no `HELLO(stage 2)` and counts a failed boot (§9.3).

`tools/w1_image.py` makes the images: the 64-byte header (§9.4) on its own
page and the payload after it, and with `--part` the partition as the NAND
holds it, skipping the given bad blocks.

`make nand_boot_test` runs the ROM on the HOME SoC with an ESP32 link model
(`tb/esp_link_model.sv`) and the NAND model preloaded with `w1_fbq_demo`
(540 KB, three blocks) in `fw_a`, block 53 marked bad:

| Run | Result |
|---|---|
| good image, block 53 bad | HELLO and HELLO_RSP with no link errors, block 53 skipped, 134 page reads, the firmware starts and its panel picture matches on all 217 156 pixels; 29.3 M cycles from reset to its PASS (0.39 s at 75 MHz, with the firmware's own panel init) |
| one payload byte flipped | `NAND BOOT FAIL payload crc`, no jump |

The Tang Primer 25K devkit has no NAND or ESP32, so its bitstreams keep the
self-test and serial-loader ROMs; this ROM goes in the watch's images.
The ESP32's side of the handshake is written ([ESP32.md](ESP32.md)), and
`make esp_cosim_test` runs this ROM against it. Still to do: moving the ROM
out of `tests/` once the watch bitstream exists.

## The save partition (Zephyr)

`zephyr/drivers/flash/w1_spinand.c` (`watch1,spinand-ctrl`, node `nand`)
drives NAND_CTRL from Zephyr: raw pages in `<watch1/nand.h>` (read with the
ECC status, program, erase, bad marks, ID), and the `save` partition
(32 MB at `0x0200_0000`, §9.2) as records in `<watch1/save.h>`:

```c
w1_save_write(key, data, len);      /* up to 253 952 bytes */
w1_save_read(key, buf, max);        /* returns the length */
w1_save_delete(key);
```

The record store is plain C in `common/w1save/` (contract D-8 left the
format open; `w1save.h` defines v1). Each record takes one 256 KB block:
the header page, the data, and a commit page written last, because NAND
pages are programmed in order. A record without its commit page does not
exist. Each key keeps its newest record and the one before it, so a power
cut during a save loses only that save (contract §11). An uncorrectable
page in the newest copy falls back to the one before. Blocks are used in
turn, so wear spreads, and a block that fails to program or erase gets the
bad mark. A new key keeps one block spare, so a full store can still
rewrite and delete. Mounting reads page 0 of each of the 128 blocks.

| Test | Result |
|---|---|
| `make save_host_test` (PC, fake NAND that enforces in-order programming) | records from 0 to 253 952 bytes, rewrites, deletes and remounts. A power cut at every step of a rewrite (7) and of a delete (6) always leaves the old or the new version and a working store. An uncorrectable page falls back to the copy before. A failed program moves the record and marks the block. 2000 rewrites of one key spread the erases evenly (83–84 per block). A full store still rewrites and deletes. 192 checks |
| `make zephyr_save_test` (SoC with the NAND model, block 130 bad) | ID `0B37`, the bad block skipped (127 free), 100 B / 32 KB / 96 KB written and read back, three rewrites, a delete, all intact after a remount; 570 page reads, 71 programs, 4 erases, 0 protocol errors |

The simulation's times are CPU time: its NAND model is far faster than the
real part. The CPU copies each page word by word and checks its CRC, which
costs about 0.3 M cycles a page on the first core. Mount takes about 250 ms
at 75 MHz. On the board, add the NAND's own 230 µs per page read, 750 µs
per page program and up to 10 ms per erase.

