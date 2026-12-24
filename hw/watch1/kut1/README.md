# KUT-1 • electrical prototypes

> **Current board: P129 (audit-fixed 2026-12-21)** (`dfm/P129/`: Gerbers `KUT1_P129_JLCPCB.zip`, BOM/CPL in `order/`, made by `dfm/p129_order.py`). Upgrades P128 with all critical electrical & DFM fixes: `U105` Pin-1/Pin-3 dead short resolved (`1=GND`, `3=MODE=FPGA_PWR_EN`), `U607` haptic driver moved to `BQ_SYS`, `U608` `R611` set DNP + `R615 = 36.5k` (guaranteed Left Mono), `U801` `R801 = 390 Ω` (`I_MAX = 447 mA > 400 mA` charger `TMR_ILIM`), `BQ_SYS` total nominal capacitance `83.1 µF` (`< 100 µF` `BQ25180` max) + 2× 47 µF on `VBAT`, `C109/C111/C501` upgraded to 10 µF 10 V 0603, `J601` relocated >26 mm from `U606` compass, tight decoupling (`C105/C109/C111/C604 < 2.6 mm`), `ESP_ANT` routed first on `B.Cu` over `In6` GND (0 stubs), wide `0.20–0.35 mm` power buses, zero fine-pad via overhangs, and strict `≥ 0.20 mm` via-hole-to-copper clearance. Superseded P127/P128 revisions were archived to Google Drive (`KUT-1/archive-2026-12-21/`). Open items: `docs/watch1/STATUS.md`.


> **Rebuild (2026-12-22):** `generate.py` → `floorplan.py` (calls `placefix.py`) → `audit.py` → `route_p129.py` (first pass: antenna, wide power) → `route_pf.py` + `pf8.cpp` (negotiated-congestion router; commands in its header) → `art_a10.py main` → `route_pf.py seal` → `dfm/p129_gerbers.sh`, `dfm/p129_order.py`.

**Earlier review** — [P126](dfm/README.md): P125 (hole clearance 0.125 mm) with the clamped rim kept free of outer copper, so the hole-free board can be held at its edge by the case. Passes the KiCad and independent X2 screens. The quotation candidate still fails JLCPCB’s 0.20 mm rule. No manufacturing release.

**Previous main board** — Eight-layer review (`routed8/`, archived on Google Drive) has no open connections or DRC violations under the project rules. The 0.20 mm hole-clearance test fails. Manufacturing and battery connection remain on hold. Run `bash routed8/package.sh` to verify and package the saved board. The generator below produces the earlier six-layer breakout only.

## Six-layer baseline

**Engineering study. Do not fabricate, connect a cell or energize.** Open prototype/watch1.kicad_pro with KiCad 9. Donor boards, firmware and order files are untouched. The placement is provisional and does not constitute a routed design. The existing back-flex sheet and legacy audio, compass and Hall interfaces remain references pending redesign.

## Routing checkpoint

**Partial routing study. Do not fabricate or energize.** KiCad reports 12 unconnected items across 12 nets, down from 499. There are 12 dangling-via warnings, zero schematic parity issues and no other DRC violations under the prototype project rules.

The routing review (`routing/`) is archived on Google Drive. Use the packaged KiCad project or copy routing/watch1.kicad_pcb over the PCB in a separate copy of prototype/. The routing board is a saved snapshot. The older route_local.sh and copper.py experiments only support three signal layers. They cannot regenerate or extend this four-signal-layer checkpoint. Run bash verify_routing.sh to check the saved board against the project. This uses trial/routing as scratch space.

## Scope

The A10 placement seeds the IC locations. The generator measures real KiCad footprint courtyards, places passives, reserves the panel socket and two cable exits, and preserves a 0.66 mm radial edge band for the split carrier. No H1/H2, no board notches and no external charging pads. Ø39 × 0.8 mm, six copper layers, two internal ground planes, black mask. The 24 rear footprints are test and antenna pads only. AE201's contact or flex feed still needs a physical route outside the cell. No mechanical claim is made for wire dress, access to latches or the 31-pin jumper. A10 exterior CAD is unchanged.

- J101 is the battery interface, with positive, ground and CHG_TS. R106 was removed. The actual pack and tab geometry remain open. The [English catalog](https://www.lipolbattery.com/Round-LiPo-Battery.html) gives 545 mAh for LPR483535. The [Italian catalog](https://lipolbattery.it/Batteria-LiPo-Rotonda.html) gives 530 mAh. Neither number guarantees minimum finished-pack capacity. See PACK_REQUEST.md for the unsent sample inquiry.
- The A10 deep back reserves Ø35 × 4.8 mm. The cell has nominal 0.65 mm to bare PCB pads, 0.15 to the coil and 0.10 to the central flex. These are before insulation, tolerances, cell expansion and adhesive allowances. Need the supplier drawing and validation before ordering.
- U801 follows the [TI BQ51003](https://www.ti.com/lit/ds/symlink/bq51003.pdf) 28-ball YFP map. J801 is for the internal receiver leads, J802 for a separate thermal sensor. The [Würth 18 µH winding](https://www.we-online.com/components/products/datasheet/760308101208A.pdf) is the initial candidate. Controller and coil are not qualified together. All RX passive packages and component ratings are preliminary. Verify DC bias, temperature derating, bootstrap loop lengths, thermal paths, grounding, transmitter alignment and lead routing.
- R804 is a normally omitted series link separating RX_OUT and VCHG. Leave it open. C801 and C802 intentionally have no fixed values. Use power_fit.py only after measuring assembled Ls and fixture Ls-prime per TI section 9.2.1.2. R801–R803 are provisional. Foreign-object detection calibration and link testing are outstanding.
- [BQ25180](https://www.ti.com/lit/ds/symlink/bq25180.pdf) reset registers 03h, 04h and 07h imply 4.20 V, 10 mA with charging enabled and TS active. Reset can occur before host configuration. Firmware writes 4.20 V since 2026-12-17 (was 4.35 V for the donor LiHV cell); do not raise it for this pack. Verify actual charger startup, fault recovery and temperature behaviour using a battery simulator. The 5 V link must first be tested independently with a load. Review timer and termination with the watch running.
- Test the complete current budget with FPGA, BLE and display active. The project still uses the cell for the system load. A nominal 100 mA charger setting alone cannot establish recharge time or net current.

## Checks and limits

placement.rpt is the board before fanout. breakout.rpt covers the subsequent planes, filled-via reservations and receiver ball ties. There are 499 unconnected items and 54 dangling-via warnings in the breakout draft. The independent autorouter trial on an earlier placement reached the time limit and provided no session to import. No trial traces were adopted. Review the RF feed and current paths manually before a full routing run. The placement has no finished art. ERC has inherited warnings at U608, U606 and U702. The receiver uses passive symbol pins for the grouped terminals, so audit.py additionally checks ball coordinates, all net assignments and R804 DNP. Check these independently against the datasheet before release.

courtyards.csv contains board-centred coordinates in mm, Y toward six o'clock. KUT1_review.step shows component reservations from the KiCad placement, excluding four DNP items. Heights use the project table with provisional 0.80 mm for U801 and 0.60 mm for R804. Check maximum assembled heights with the selected supplier. A passing solid check does not cover solder, cable bends, tolerance buildup, antenna keep-outs or waterproofing.

## Rebuild from the repository

Run bash build.sh from this directory to regenerate the draft. It overwrites the local prototype PCB and schematic. The parent hw/watch1/gen generators, original KiCad board, A10 case STEP and layout.csv, system KiCad 9 Python bindings, NumPy, librsvg and the project's CadQuery virtual environment are required. Run python3 check_power.py for calculator tests. Review the reports after each run.
