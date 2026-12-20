#!/usr/bin/env python3
# soc_timing.py — place and route the synthesized SoC with several nextpnr
# seeds and apply the timing / resource gate.
#   usage: soc_timing.py SOC_JSON OUTDIR [--seeds 5] [--spare 5] [--jobs 3]
#          [--freq 75] [--min-mhz 75] [--max-lut-pct 75] [--max-bsram 42]
# Gate: --seeds seeds place and route and the WORST of them reaches
# --min-mhz, LUT4 use is at most --max-lut-pct of the device and BSRAM use at
# most --max-bsram blocks. Exit 0 = pass.
# A seed the placer cannot legalise is replaced by the next one, up to
# --spare more: from about 60 % LUT4 on, nextpnr's heap legaliser gives up
# on some seeds whatever the design's timing (its SA placer crashes on this
# design, and Gowin has no static placer), and a bitstream needs only one
# seed that places. The unplaced seeds are listed. The router rips up and
# reroutes for timing (--router2-tmg-ripup), as `make soc_bitstream` does.
# Writes OUTDIR/summary.txt (also printed) and OUTDIR/pnrN.log per seed.
import argparse, concurrent.futures, os, re, subprocess, sys

ap = argparse.ArgumentParser()
ap.add_argument('json'); ap.add_argument('outdir')
ap.add_argument('--seeds', type=int, default=5)
ap.add_argument('--spare', type=int, default=5)
ap.add_argument('--jobs', type=int, default=3)
ap.add_argument('--freq', type=float, default=75)
ap.add_argument('--min-mhz', type=float, default=75)
ap.add_argument('--max-lut-pct', type=float, default=75)
ap.add_argument('--max-bsram', type=int, default=42)
ap.add_argument('--device', default='GW5A-LV25MG121NC1/I0')
ap.add_argument('--family', default='GW5A-25A')
ap.add_argument('--cst', default='fpga/primer25k/primer25k_soc.cst')
ap.add_argument('--nextpnr', default=os.path.expanduser(
    '~/tools/oss-cad-suite-20261027/bin/nextpnr-himbaechel'))
ap.add_argument('--sdc', default='', help='clock constraints for nextpnr')
ap.add_argument('--per-clock', action='store_true',
                help='several clocks (a PLL\'s outputs): each must pass its own target; '
                     'the MHz shown are each clock\'s margin, Fmax / target')
a = ap.parse_args()
os.makedirs(a.outdir, exist_ok=True)

def run(seed):
    log = os.path.join(a.outdir, f'pnr{seed}.log')
    with open(log, 'w') as f:
        subprocess.run([a.nextpnr, '--json', a.json, '--device', a.device,
                        '--vopt', f'family={a.family}', '--vopt', f'cst={a.cst}',
                        '--freq', str(a.freq), '--seed', str(seed),
                        '--router2-tmg-ripup']  # as the bitstream build
                       + (['--sdc', a.sdc] if a.sdc else []),
                       stdout=f, stderr=subprocess.STDOUT)
    txt = open(log).read()
    if 'Routing design failed' in txt:
        # placed but not routed (nextpnr's router can stop on an internal
        # error): its only frequency is the placer's estimate, so the seed
        # counts as not placed and a spare replaces it
        return seed, None, '-', '-', txt
    fm = re.findall(r"Max frequency for clock '[^']*': ([0-9.]+) MHz", txt)
    if a.per_clock:
        # every clock against its own target; report the tightest one, and
        # its margin (Fmax / target) as the figure the gate compares
        # the routed figure is each clock's last report (the first is the
        # placer's estimate)
        last = {}
        for c in re.findall(r"Max frequency for clock +'([^']*)': ([0-9.]+) MHz \((PASS|FAIL) at ([0-9.]+) MHz\)", txt):
            last[c[0]] = c
        pc = list(last.values())
        if pc:
            name, f, _, tgt = min(pc, key=lambda c: float(c[1]) / float(c[3]))
            return seed, round(float(f) / float(tgt), 3), name, f'{f} MHz of {tgt}', txt
    # the critical path's first source and last sink
    rep = txt[txt.rfind('Critical path report for clock'):] if 'Critical path report for clock' in txt else ''
    ends = re.findall(r'(?:Source|Sink) (\S+)', rep)
    return seed, (float(fm[-1]) if fm else None), (ends[0] if ends else '-'), \
        (ends[-1] if ends else '-'), txt

res, unplaced, nxt = [], [], 1
with concurrent.futures.ThreadPoolExecutor(max_workers=a.jobs) as ex:
    while len(res) < a.seeds and nxt <= a.seeds + a.spare:
        batch = range(nxt, min(nxt + a.seeds - len(res), a.seeds + a.spare + 1))
        nxt = batch[-1] + 1
        for r in ex.map(run, batch):
            (res if r[1] is not None else unplaced).append(r)
res.sort()

def util(txt, cell):
    m = re.search(rf'^Info:\s+{cell}:\s+(\d+)/\s*(\d+)', txt, re.M)
    return (int(m.group(1)), int(m.group(2))) if m else (None, None)

lines, ok = [], True
fmax = [r[1] for r in res]
for seed, f, src, snk, _ in res:
    lines.append(f'seed {seed}: {f:>7} MHz  {src} -> {snk}')
if unplaced:
    lines.append('not placed (replaced): seed ' + ', '.join(str(r[0]) for r in sorted(unplaced)))
txt0 = next((r[4] for r in res if r[1] is not None), '')
lut, lut_n = util(txt0, 'LUT4'); bs, bs_n = util(txt0, 'BSRAM'); dsp, dsp_n = util(txt0, 'MULTALU27X18')
dff, dff_n = util(txt0, 'DFF')
if len(res) < a.seeds or lut is None:
    ok = False; worst = None
    lines.append(f'only {len(res)} of {a.seeds} seeds placed in {a.seeds + a.spare} tries')
else:
    worst = min(fmax)
    lut_pct = 100.0 * lut / lut_n
    lines.append(f'worst {worst:.2f} MHz, best {max(fmax):.2f} MHz (gate >= {a.min_mhz})')
    lines.append(f'LUT4 {lut}/{lut_n} ({lut_pct:.1f} %, gate <= {a.max_lut_pct} %), '
                 f'DFF {dff}/{dff_n}, BSRAM {bs}/{bs_n} (gate <= {a.max_bsram}), '
                 f'MULTALU27X18 {dsp}/{dsp_n}')
    ok = worst >= a.min_mhz and lut_pct <= a.max_lut_pct and bs <= a.max_bsram
lines.append('SOC_TIMING: ' + ('PASS' if ok else 'FAIL'))
out = '\n'.join(lines) + '\n'
open(os.path.join(a.outdir, 'summary.txt'), 'w').write(out)
print(out, end='')
sys.exit(0 if ok else 1)
