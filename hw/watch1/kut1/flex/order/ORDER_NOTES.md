# KUT-1 A10 Back Flex — Order Settings (STATUS A4)

## Fab settings (JLCPCB Flex PCB)
- **File:** `KUT1_backflex_JLCPCB.zip` (2-layer Protel Gerbers + Excellon drills + `stiffener_spec.txt`)
- **Layers & thickness:** 2-layer FPC, **0.12 mm** polyimide
- **Coverlay & silkscreen:** **Black coverlay**, white silkscreen
- **Surface finish:** **ENIG** (gold-plated contact fingers at J701)
- **Stiffener:** **Polyimide (PI) stiffener (~0.18 mm)** on the **top (F.Cu) side behind J701's bottom-side gold fingers** (`7.0 × 3.5 mm`, `X = 96.50..103.50, Y = 67.78..71.28`) bringing total thickness at the fingers to **`0.30 ± 0.03 mm`** (required by Hirose `FH34SRJ-12S-0.5SH(50)`).
- **Quantity:** 5 bare flexes (assemble 2 by PCBA or hand-solder — only `U702` MAX30208 LGA-10 and `U701` MAXM86161 OLGA-14 need hot-air/reflow).

## Assembly BOM (`backflex-bom.csv`, 6 lines / 10 placements)
- All 6 lines carry live-verified LCSC codes (`2026-12-20`):
  - `U701`: `MAXM86161EFD+T` (`C3178309` — check stock before ordering; 4 in stock on 2026-12-20, else consign `MAXM86161AEFD+T`)
  - `U702`: `MAX30208CLB+T` (`C2874216`, 81 in stock)
  - `U703, U704`: `ICS-43434` (`C5656610`, 4,809 in stock)
  - Capacitors (`C701..C706`): Murata `C412251`, `C76999`, `C76934` (all high stock)
- **Two-sided assembly note:** `U703`/`U704` microphones are on **Top (F.Cu)**; `U701`, `U702`, and `C701..C706` are on **Bottom (B.Cu)**.

## Before clicking Pay (hold until Jan 10, 2027)
- Wait for the Tailor Pixels display samples (arrive after Jan 10) so you can confirm `J501` pin-1 polarity and optionally add the **display jumper flex** + **curved 2.45 GHz IFA antenna (`antenna_arc`)** onto the same flex panel order.
- Confirm with the flex fab: (1) `0.75 mm` static inner bend radius & `0.64 mm` straight lead-in to `J603`, (2) open vias in `U702` pads 8/9 and mic pads 5/6.
