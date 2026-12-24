# KUT-1 Serviceability (A14) & Titanium Anodising Touch-Up Plan (A15)

Locked-down assembly, opening, and surface-finishing rules for the audit-fixed
**A10-R2** case (bead-blasted **Ti-6Al-4V Gr5** mid-case, crown, badge +
**316L stainless** `M1.6 × 0.35` axle in PTFE/bronze bushing +
**natural PEEK** caseback, 5-segment carrier ring, and `sound_cover.step`) and **P129** main board.

---

## 1. Serviceability & Case-Opening Rules (STATUS A14)

### Connector durability (`J603`)
- **Part:** Hirose `FH34SRJ-12S-0.5SH(50)` (0.5 mm pitch, 12-pin, bottom-contact
  back-flip FPC connector on `F.Cu` of P129).
- **Official mating-cycle rating:** **20 cycles** (Hirose FH34SRJ catalog:
  contact resistance ≤ 100 mΩ after 20 insertions/withdrawals).
- **Target in service:** ≤ 5 openings over the watch's life. Never open the
  watch for routine firmware updates — finish USB/UART flashing (`TP201–TP206`,
  under the cell), BLE OTA, MCUboot rollback, and 10 s watchdog verification
  **on the bench before gluing the cell or closing the case** (`STATUS B1`).

### Back-flex tail slack (measured from `hw/watch1/cnc/a10/a10.py`)
From the A10 CAD geometry (`bd = 0.8 mm`, `pcb = 5.25 mm`, `tzt = 6.54 mm`,
disc edge at `y = 9.75, z = -1.21 mm`, four `R0.75 mm` bends):

| Measurement | Value |
|---|---|
| Total tail centreline path length (disc edge → `J603` face) | **17.31 mm** |
| Tail length below PCB bottom edge (`z = 5.25 mm`) | **14.57 mm** |
| Closed vertical drop (`pcb` to disc edge) | **6.46 mm** |
| Straight-line vertical lift before tail pulls taut (`-Z` pull) | **4.18 mm** |

**Conclusion:** **The caseback CANNOT be pulled straight off without stressing
the back-flex tail.** Pulling `back.step` more than **~3–4 mm** straight down
(`-Z`) traps the tail against the PCB rim (`y = 19.7, z = 5.25 mm`) and puts
direct shear/peel load on `J603`. Moreover, `J603` sits on the **display side
(`F.Cu`)** of the PCB behind the Ø35 × 4.8 mm battery, so its actuator is only
reachable after removing the cell and the carrier segments.

### Safe opening & re-closing procedure
1. **Unscrew:** Remove the four `M1.6 × 4 mm` low-head titanium screws in a
   cross pattern (do **not** use 5 mm — they bottom out in the 3.90 mm blind Ti holes).
2. **Pivot, never yank:** Lift the **6 o'clock edge** of the PEEK caseback
   first (hinging gently toward 12 o'clock where the back-flex tail exits). Keep
   vertical separation at 12 o'clock **≤ 3 mm** until internal wire slack
   (Qi coil leads, speaker/LRA wires) is verified.
3. **Access `J603` only if full disassembly is required:** Desolder or unplug
   cell/coil/speaker leads as needed, lift out the cell and the five
   carrier segments (`carrier0..4`), lift out P129 carefully while guiding the tail
   through the 12 o'clock rim slot, and flip `J603`'s actuator straight up
   (≤ 90°) with a plastic spudger. Never lever sideways on the Hirose actuator.
4. **O-ring check:** Inspect the `1.0 mm` precision FKM O-ring in the
   `1.40 × 0.77 mm` gland for nicks or twists; apply a whisper of silicone
   O-ring grease before closing.
5. **Fasteners — anti-seize EVERY time (never dry):**
   - Stainless steel (`A2`/`A4`) in Grade 5 titanium (`Ti-6Al-4V`) galls
     readily when assembled dry.
   - Apply a tiny wipe of **copper-free nickel or ceramic/PTFE anti-seize**
     (e.g. Loctite LB 8009 or PTFE thread paste; avoid copper anti-seize near
     titanium + sweat due to galvanic corrosion) to every M1.6 screw thread
     **every single time** the case is closed.
   - Reverse-turn each screw by hand until it drops into the thread start, then
     tighten in a cross pattern to **0.06 N·m** (corrected 2026-12-23; was
     0.12–0.15). The head bears on only 3.4 mm² of PEEK (Ø2.76 head, Ø1.8 hole):
     0.15 N·m greased is about 470 N = 136 MPa, over PEEK's strength; 0.06 N·m is
     about 190 N = 54 MPa and still well above what the O-ring needs. PEEK
     creeps: check the screws again after a day.
   - **Crown axle:** low-strength threadlocker made for passive metals on the M1.6 thread only, none on
     the journal, no anti-seize. Without it, turning the crown can unscrew the axle.
   - **Gall recovery plan:** The four screw bosses at `(±13.3, ±20.5)` sit in
     ~4.5 mm wide Ti lug feet (currently Ø1.25 mm tap core). If a thread ever
     galls, drill out and install an **M1.6 × 1.5D (2.4 mm) stainless Helicoil /
     wire-thread insert**.

### Brick recovery without a physical side button
Because A10 has no external reset or boot button, recovery relies on three
layered safeguards (never permanently brickable — the ESP32-S3 USB/UART
bootloader is masked in ROM):

1. **Layer 1 — Automatic 10 s hardware watchdog + MCUboot rollback (`main.c`):**
   `wdt_start()` is armed as the **very first call in `main()`** (before HAL,
   I2C, display, or BLE init), and a test OTA image is only confirmed via
   `boot_write_img_confirmed()` once Bluetooth is up **and** the main loop has
   survived a full pass of sensors/crown/link. If a bad OTA hangs or crashes
   anywhere in boot or startup, the hardware WDT resets the ESP32 within 10 s
   and MCUboot automatically reverts to the previous working slot.
2. **Layer 2 — No-tools power reset (if a known-good image somehow deadlocks
   with WDT disabled):** wait for the cell to discharge past the pack PCM /
   `BQ25180` BUVLO cutoff, then place the watch on a Qi pad to cold-boot.
3. **Layer 3 — Service-port ROM reflash (guaranteed unbrick):** remove the four
   M1.6 caseback screws, hinge `back.step` from 6 o'clock (≤ 3 mm lift at
   12 o'clock), disconnect `J101` (instant hard power-cycle), or lift out the
   cell to expose **`TP201–TP206`** (USB D+/D−, UART0 TX/RX, `IO0` boot strap,
   `EN` reset, GND) on the underside of P129 and reflash directly via ESP32-S3
   ROM download mode.

---

## 2. Titanium Gr5 Anodising (A12) & Touch-Up Test Plan (STATUS A15)

### Initial batch anodising (before assembly, A12)
- **Parts:** `midcase`, `crown`, `badge` and the four case screws (all
  titanium, bead-blasted, bare as-machined). **Not the axle:** it is 316L
  steel; in this bath it would corrode and draw the current the titanium
  needs. Fit it afterwards (it is hidden under the badge).
- **Equipment:** 0–30 V DC current-limited bench supply (1 A max), 5 % wt baking
  soda (`NaHCO3`) or TSP in distilled water, **titanium wire hangers** (never
  submerge copper, steel, or aluminium on the anode), stainless or titanium
  cathode plate.
- **Prep:** Degrease thoroughly (acetone → IPA → mild dish soap → distilled
  water rinse; handle with nitrile gloves). **No HF etch** — bead-blasted Gr5
  takes bronze-gold oxide cleanly without hydrofluoric acid.
- **Colour calibration:** Run a step ladder on a bead-blasted **Gr5 scrap
  coupon** from **10 V to 17 V in 1 V steps** to lock in the exact warm
  bronze-gold target voltage (`V_bronze`, typically ~12–15 V on Gr5).
- **Production bath:** Anodise mid-case, crown and badge together in a
  single bath at `V_bronze` so the parts match. Screws of another titanium
  grade may need their own voltage. Rinse in
  distilled water and air-dry.

### Edge-wear brush/pen anodising test plan (A15)
Titanium oxide is ~20–30 nm thick at bronze-gold voltages, so sharp lug/bezel
corners will gradually burnish back toward bare titanium grey with daily wear.
A full bath re-anodise would require stripping the watch down (removing bonded
front sapphire, display, PCB, and crown). Before ever attempting an assembled
touch-up, run this **scrap-coupon validation test**:

1. **Prepare test coupon:**
   - Take a bead-blasted **Ti-6Al-4V Gr5 scrap** piece.
   - Bond a spare sapphire/mineral glass disc onto one half using the exact
     front-crystal adhesive chosen for KUT-1 (e.g. Loctite 3106 / optical UV
     epoxy / B-7000) and cure 2–3 exposed glue beads beside it.
   - Bath-anodise the exposed titanium on the coupon at `V_bronze` (or bond the
     glass onto an already-anodised coupon, matching the real watch).
   - Scuff one edge with 600-grit abrasive down to bare grey titanium to
     simulate real lug/bezel wear.
2. **Build brush/pen rig:**
   - **Anode (+):** alligator clip firmly to bare titanium on the coupon.
   - **Cathode (−):** stainless or titanium rod wrapped in a tightly bound
     cotton swab / fine melamine sponge tip, dampened (not dripping) with 5 %
     `NaHCO3` in distilled water.
   - **Supply:** set to exact `V_bronze`, current limit **50–100 mA**.
3. **Run touch-up pass:**
   - Wipe scuffed edge with IPA and let dry.
   - Mask the glass/adhesive seam with Kapton tape (1 mm setback) on half the
     bond line, leaving the other half unmasked to test worst-case electrolyte
     contact.
   - Brush the damp cathode tip smoothly across the bare titanium edge for
     5–15 s until colour locks in and current tapers toward zero.
   - Wipe clean with a distilled-water swab and dry.
4. **Pass / fail criteria:**
   - **Colour blend:** Re-anodised edge matches surrounding bath-anodised Gr5
     within acceptable visual tolerance under daylight and warm indoor light.
   - **Adhesive & glass safety:** Zero hazing, softening, lifting, or
     electrolyte wicking under the bonded glass after 60 s of damp contact at
     `V_bronze` (both masked and unmasked edges).
   - **Electrical safety rule for the real watch:** Only perform assembled
     touch-ups on outer lug/bezel corners if the coupon passes **both** checks
     above, **and** always mask the crystal seam, keep the sponge barely damp,
     and remove the battery (or confirm the Ti mid-case is completely isolated
     from PCB GND — note the P127 board sits on PEEK carrier/pads with no
     intentional chassis ground, but verify >10 MΩ continuity between mid-case
     and VBAT/GND before clipping `+V_bronze`!).
   - **Fallback if coupon fails or shows haloing:** Skip assembled touch-ups
     and **let edges patina naturally** — worn warm bronze-gold edges over grey
     Gr5 titanium read intentionally like vintage worn bronze, and a full bath
     re-anodise remains possible during any future battery replacement.
