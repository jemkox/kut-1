#!/usr/bin/env python3
"""watch_rf.py — openEMS FDTD model of the Watch 1 2.4 GHz antenna.

Geometry follows the prototype stack (contract §17): 43 mm 316L case, sapphire
crystal, steel caseback with a glass window, AMOLED and battery modelled as
metal, 6-layer board with a top-side ground plane and a printed inverted-F
antenna along the board edge, and the Qi coil as copper.

Configurations:
  free   board + display + battery, no case (what the antenna can do at all)
  case   inside the steel case
  wrist  inside the case, resting on a muscle-tissue block

Output (in out_<config>/): s11.csv, results.txt with radiation efficiency,
match and front/back gain at 2.45 GHz.

Usage: watch_rf.py <free|case|wrist> [--ant-len MM] [--threads N] [--max-ts N] [--quick]
"""
import argparse
import os
import numpy as np

ap = argparse.ArgumentParser()
ap.add_argument('cfg', choices=['free', 'case', 'wrist'])
ap.add_argument('--threads', type=int, default=8)
ap.add_argument('--max-ts', type=int, default=150000)
ap.add_argument('--ant-len', type=float, default=20.0, help='IFA arm length along the arc, mm')
ap.add_argument('--quick', action='store_true', help='coarse mesh, for checking the setup')
args = ap.parse_args()
from CSXCAD import ContinuousStructure
from openEMS import openEMS
from openEMS.physical_constants import EPS0

F0, FC = 2.45e9, 1.0e9          # Gaussian excitation 1.45-3.45 GHz
UNIT = 1e-3                      # all dimensions in mm

# ---- geometry (mm), origin at case centre, z up towards the crystal ----
CASE_R_OUT, CASE_R_IN, LIP_R = 21.5, 19.6, 18.75
Z_BACK, Z_BACK_RIM, Z_CRYS_LO, Z_LIP, Z_TOP = -6.0, -3.2, 4.0, 5.7, 6.0
WIN_R = 11.0                     # caseback glass window
DISP_R, DISP_Z = 18.9, (2.7, 3.6)
PCB_R, PCB_Z = 18.75, (0.8, 1.6)
BAT_R, BAT_Z = 18.0, (-1.7, 0.8)
COIL_R, COIL_Z = (6.0, 10.0), (-3.2, -2.7)
GND_KEEP_R = 16.0                # ground pulled back under the antenna
ANT_R = (17.55, 18.05)           # IFA arm, printed on the top layer
ANT_LEN = args.ant_len           # arm length along the arc
FEED_DEG = 90.0                  # feed on the +y axis so the port is axis-aligned
SHORT_DEG = FEED_DEG - np.degrees(3.0 / ANT_R[0])
ARM_END_DEG = FEED_DEG + np.degrees(ANT_LEN / ANT_R[0])
KEEP_DEG = (SHORT_DEG - 6.0, ARM_END_DEG + 4.0)


def sector(r_in, r_out, a0, a1, n=48):
    """Annular sector polygon (x, y) between angles a0..a1 degrees."""
    a = np.radians(np.linspace(a0, a1, n))
    outer = np.stack([r_out * np.cos(a), r_out * np.sin(a)])
    inner = np.stack([r_in * np.cos(a[::-1]), r_in * np.sin(a[::-1])])
    return np.concatenate([outer, inner], axis=1)


def ground_outline(n=180):
    """Board ground plane: full disc except the antenna keep-out sector."""
    pts = []
    for deg in np.linspace(0, 360, n, endpoint=False):
        r = GND_KEEP_R if KEEP_DEG[0] <= deg <= KEEP_DEG[1] else PCB_R - 0.25
        pts.append((r * np.cos(np.radians(deg)), r * np.sin(np.radians(deg))))
    return np.array(pts).T


def build(cfg, quick):
    csx = ContinuousStructure()
    steel = csx.AddMetal('steel')                 # 316L as PEC: upper bound on efficiency
    metal = csx.AddMetal('metal')                 # display backplane, battery, coil, copper
    sapphire = csx.AddMaterial('sapphire', epsilon=9.4)
    fr4 = csx.AddMaterial('fr4', epsilon=4.3, kappa=2 * np.pi * F0 * EPS0 * 4.3 * 0.02)
    tissue = csx.AddMaterial('muscle', epsilon=52.7, kappa=1.74)

    if cfg in ('case', 'wrist'):
        steel.AddCylindricalShell([0, 0, Z_BACK_RIM], [0, 0, Z_LIP], (CASE_R_OUT + CASE_R_IN) / 2,
                                  CASE_R_OUT - CASE_R_IN, priority=10)
        steel.AddCylindricalShell([0, 0, Z_LIP], [0, 0, Z_TOP], (CASE_R_OUT + LIP_R) / 2,
                                  CASE_R_OUT - LIP_R, priority=10)
        steel.AddCylindricalShell([0, 0, Z_BACK], [0, 0, Z_BACK_RIM], (CASE_R_OUT - 0.6 + WIN_R) / 2,
                                  CASE_R_OUT - 0.6 - WIN_R, priority=10)
        sapphire.AddCylinder([0, 0, Z_CRYS_LO], [0, 0, Z_LIP], 19.25, priority=5)
        sapphire.AddCylinder([0, 0, Z_BACK + 0.2], [0, 0, Z_BACK_RIM - 0.4], WIN_R, priority=5)
    if cfg == 'wrist':
        tissue.AddBox([-30, -30, Z_BACK - 25.0], [30, 30, Z_BACK - 0.2], priority=1)

    metal.AddCylinder([0, 0, DISP_Z[0]], [0, 0, DISP_Z[1]], DISP_R, priority=8)
    metal.AddCylinder([0, 0, BAT_Z[0]], [0, 0, BAT_Z[1]], BAT_R, priority=8)
    metal.AddCylindricalShell([0, 0, COIL_Z[0]], [0, 0, COIL_Z[1]], sum(COIL_R) / 2,
                              COIL_R[1] - COIL_R[0], priority=8)
    fr4.AddCylinder([0, 0, PCB_Z[0]], [0, 0, PCB_Z[1]], PCB_R, priority=4)

    z_top = PCB_Z[1]
    metal.AddPolygon(ground_outline(), 'z', z_top, priority=9)
    metal.AddPolygon(sector(*ANT_R, SHORT_DEG - 1.0, ARM_END_DEG), 'z', z_top, priority=9)
    # shorting stub: radial strip from the ground edge to the arm
    a = np.radians(SHORT_DEG)
    c, s = np.cos(a), np.sin(a)
    stub = np.array([[GND_KEEP_R * c - 0.25 * s, ANT_R[0] * c - 0.25 * s, ANT_R[0] * c + 0.25 * s, GND_KEEP_R * c + 0.25 * s],
                     [GND_KEEP_R * s + 0.25 * c, ANT_R[0] * s + 0.25 * c, ANT_R[0] * s - 0.25 * c, GND_KEEP_R * s - 0.25 * c]])
    metal.AddPolygon(stub, 'z', z_top, priority=9)
    # feed: ground edge -> 0.6 mm lumped port -> trace to the arm, along +y
    metal.AddBox([-0.25, GND_KEEP_R + 0.6, z_top], [0.25, ANT_R[0], z_top], priority=9)

    fdtd = openEMS(NrTS=args.max_ts, EndCriteria=1e-3)
    fdtd.SetGaussExcite(F0, FC)
    fdtd.SetBoundaryCond(['MUR'] * 6)
    fdtd.SetCSX(csx)
    # the port spans 0.2 mm above and below the copper: a zero-thickness port on
    # this plane never excites in openEMS 0.0.36 (found by bisecting the model)
    port = fdtd.AddLumpedPort(1, 50, [-0.25, GND_KEEP_R, z_top - 0.2], [0.25, GND_KEEP_R + 0.6, z_top + 0.2],
                              'y', 1.0, priority=11)

    # ---- mesh: fine inside the case, graded to ~lambda/20 in the air ----
    mesh = csx.GetGrid()
    mesh.SetDeltaUnit(UNIT)
    fine = 0.8 if quick else 0.4
    lim = 58.0
    xy = [-lim, lim, -CASE_R_OUT, CASE_R_OUT, -CASE_R_IN, CASE_R_IN, -PCB_R, PCB_R, -BAT_R, BAT_R,
          -0.25, 0.25, GND_KEEP_R, GND_KEEP_R + 0.6, ANT_R[0], ANT_R[1], -WIN_R, WIN_R]
    xy += list(np.arange(-CASE_R_OUT, CASE_R_OUT + 0.01, fine))
    zl = [-lim - 10, lim, Z_BACK, Z_BACK_RIM, Z_CRYS_LO, Z_LIP, Z_TOP, *DISP_Z, *PCB_Z, *BAT_Z, *COIL_Z,
          PCB_Z[1] - 0.2, PCB_Z[1] + 0.2]
    zl += list(np.arange(Z_BACK, Z_TOP + 0.01, fine / 2))
    if cfg == 'wrist':
        zl += [Z_BACK - 25.0, Z_BACK - 0.2]
        xy += [-30, 30]
    # dense lines around the feed and arm so the 0.5 x 0.6 mm port keeps its size
    # (the smoother otherwise merges +-0.25 into one line and the port never excites)
    feed_x = list(np.arange(-1.0, 1.01, 0.25))
    feed_y = list(np.arange(GND_KEEP_R - 1.0, ANT_R[1] + 1.01, 0.2))
    # round every line: np.arange leaves 1.6000000000000014 next to an exact 1.6,
    # and zero-thickness copper sheets then land on neither (they vanished)
    clean = lambda v: sorted(set(np.round(np.asarray(v, dtype=float), 4)))
    mesh.AddLine('x', clean(xy + feed_x))
    mesh.AddLine('y', clean(xy + feed_y))
    mesh.AddLine('z', clean(zl))
    mesh.SmoothMeshLines('all', 6.0, 1.4)

    nf2ff = fdtd.CreateNF2FFBox(start=[-lim + 8, -lim + 8, -lim - 2], stop=[lim - 8, lim - 8, lim - 8])
    return fdtd, port, nf2ff, mesh


out = os.path.abspath(os.path.join(os.path.dirname(__file__),
                                   f'out_{args.cfg}_L{args.ant_len:g}' + ('_quick' if args.quick else '')))
fdtd, port, nf2ff, mesh = build(args.cfg, args.quick)
ncell = len(mesh.GetLines('x')) * len(mesh.GetLines('y')) * len(mesh.GetLines('z'))
print(f'{args.cfg}: mesh {len(mesh.GetLines("x"))} x {len(mesh.GetLines("y"))} x {len(mesh.GetLines("z"))} = {ncell/1e6:.2f} M cells')
fdtd.Run(out, cleanup=True, numThreads=args.threads, verbose=0)

f = np.linspace(F0 - FC, F0 + FC, 401)
port.CalcPort(out, f)
s11 = port.uf_ref / port.uf_inc
p_acc = 0.5 * np.real(port.uf_tot * np.conj(port.if_tot))
np.savetxt(os.path.join(out, 's11.csv'), np.column_stack([f / 1e9, 20 * np.log10(np.abs(s11))]),
           delimiter=',', header='f_GHz,S11_dB', comments='')
i0 = int(np.argmin(np.abs(f - F0)))
ires = int(np.argmin(np.abs(s11)))
lines = []
for tag, idx in (('2.45 GHz', i0), (f'resonance {f[ires]/1e9:.3f} GHz', ires)):
    ff = nf2ff.CalcNF2FF(out, f[idx], np.arange(0, 181, 5), np.array([0, 90]), center=[0, 0, 0])
    eff = ff.Prad[0] / p_acc[idx]
    d = ff.Dmax[0]
    # E-field intensity straight up (theta=0) and straight down (theta=180), phi=0
    e = np.sqrt(np.abs(ff.E_theta[0]) ** 2 + np.abs(ff.E_phi[0]) ** 2)
    up, down = e[0, 0], e[-1, 0]
    lines.append(f'{tag}: S11 {20*np.log10(abs(s11[idx])):.1f} dB, radiation efficiency {100*eff:.1f} %, '
                 f'total with this match {100*eff*(1-abs(s11[idx])**2):.1f} %, Dmax {10*np.log10(d):.1f} dBi, '
                 f'up/down field ratio {20*np.log10(max(up,1e-30)/max(down,1e-30)):.1f} dB')
txt = '\n'.join([f'config {args.cfg}, arm {args.ant_len:g} mm{" (quick)" if args.quick else ""}, {ncell/1e6:.2f} M cells'] + lines)
open(os.path.join(out, 'results.txt'), 'w').write(txt + '\n')
print(txt)
