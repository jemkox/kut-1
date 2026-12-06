# Antenna simulation results (2026-11-11)

openEMS 0.0.36, `watch_rf.py`. Printed inverted-F antenna along the board
edge, 43 mm 316L case (PEC), sapphire crystal and window, AMOLED and battery as
metal, Qi coil as copper. "Wrist" adds a 60 × 60 × 25 mm muscle block
(εr 52.7, σ 1.74 S/m) under the caseback. Mesh 0.4 mm unless marked quick.

Method check: a half-wave dipole in free space gives 105 % radiation
efficiency with the same port and far-field code (a few percent numerical
error is normal).

## Wrist, fine mesh

| Arm | Best match | Radiation eff. there | At 2.45 GHz: S11 | Radiation eff. | Total with that match |
|---|---|---|---|---|---|
| 20 mm | −3.6 dB at 1.62 GHz | 1.0 % | −0.3 dB | 17.6 % | 1.2 % |
| 16 mm | −35.8 dB at 2.25 GHz | 29.4 % | −1.9 dB | 16.7 % | 5.9 % |
| 15 mm | −12.9 dB at 2.27 GHz | 28.7 % | −3.1 dB | 16.5 % | 8.4 % |
| 14 mm | −10.1 dB at 2.61 GHz | 6.5 % | −5.8 dB | 17.4 % | 12.8 % |
| 12.5 mm | −27.1 dB at 2.58 GHz | 8.6 % | −7.8 dB | 16.7 % | 13.9 % |

All runs radiate 7–9 dB more away from the wrist than into it.

## Coarse mesh (0.8 mm, first look only)

| Config | Best match | Radiation eff. |
|---|---|---|
| No case | −20.2 dB at 2.39 GHz | ≈ 10 % |
| In the case | −22.5 dB at 2.50 GHz | 22–37 % |
| Case on wrist | −8.4 dB at 2.14 GHz | 10–29 % |

The coarse mesh cannot resolve millimetre arm changes (16 and 17 mm gave
identical results); use it only to check a setup.

## Conclusions

1. **The steel case does not block Bluetooth.** Energy leaves around the
   display edge through the crystal and through the caseback window, and the
   case itself radiates.
2. **At 2.45 GHz on the wrist, radiation efficiency is ≈ 17 % (−7.7 dB)
   regardless of arm length.** Commercial smartwatches typically land between
   −6 and −10 dB total.
3. **There are two resonances**: a strong case-and-wrist mode near 2.25 GHz
   (≈ 29 %) and a weaker one near 2.6 GHz. Arm length switches between them, so
   it cannot by itself place a good match at 2.45 GHz.
4. **Design decision:** a ≈ 15 mm arm plus a pi matching network (three 0201
   footprints at the feed) tuned on the real board. Expected total ≈ −8 dB.
5. **Later optimisation:** moving the efficient 2.25 GHz mode to 2.45 GHz (board
   edge to case gap, ground clearance, feed position) could reach ≈ 29 %.

## Not modelled

Steel losses (the case is PEC, so this is an upper bound), the chip antenna's
own structure, components and traces on the board, the strap and lugs, a real
arm's shape and layers (skin, fat, bone), and the exact case dimensions (photo
estimates, ±1 mm).
