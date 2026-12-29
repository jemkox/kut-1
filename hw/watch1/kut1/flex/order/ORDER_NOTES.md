# KUT-1 A10-R2 Back Flex — Order Settings (STATUS A4)

## Fab settings (JLCPCB Flex PCB)
- **File:** `KUT1_backflex_JLCPCB.zip` (2-layer Protel Gerbers + Excellon drills + `stiffener_spec.txt`)
- **Layers & thickness:** 2-layer FPC, **0.12 mm** polyimide
- **Coverlay & silkscreen:** **Black coverlay**, white silkscreen
- **Surface finish:** **ENIG** (gold-plated contact fingers at J701)
- **Stiffeners (see `stiffener_spec.txt`):**
  1. **J701 finger stiffener:** **0.20 mm PI** on TOP (F.Cu) side (`7.0 × 2.40 mm`, `X = 96.50..103.50, Y = 70.08..72.48`) → total **`0.30 ± 0.03 mm`** (Hirose `FH34SRJ-12S-0.5SH(50)` spec), ending strictly before `bend4`.
  2. **Component backing stiffeners:** **0.15 mm PI** on TOP (F.Cu) behind the Ø14.5 mm sensor disc (`U701`/`U702`/`C701..C704`) and on BOTTOM (B.Cu) behind both microphone pads (`U703`/`U704`, with Ø1.0 mm relief holes concentric with the Ø0.75 mm acoustic ports).
- **Verified checks:** `TAIL_UP = 12.2 mm` (1.5 mm into J603 + 0.3 mm slack), **0 vias in bend zones**, **0 vias inside SMT pads**, **`0.20 mm` `3V3_AO`/`GND` power traces**, **`Ø0.75 mm` mic ports**, **0 DRC / 0 ERC errors**.

## Assembly BOM (`backflex-bom.csv`, 6 lines / 10 placements)
- `U701`: `MAXM86161AEFD+T` (active part; LCSC `C3178309` is drop-in-compatible `EFD+T` with low stock — consign `MAXM86161AEFD+T` from DigiKey/Mouser if JLCPCB stock is 0)
- `U702`: `MAX30208CLB+T` (`C2874216`)
- `U703, U704`: `ICS-43434` (`C5656610`)
- Capacitors (`C701..C706`): Murata `C412251`, `C76999`, `C76934`
- **Two-sided assembly note:** `U703`/`U704` microphones & `C705`/`C706` are on **Top (F.Cu)**; `U701`, `U702`, and `C701..C704` are on **Bottom (B.Cu)**.
