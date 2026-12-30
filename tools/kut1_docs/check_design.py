#!/usr/bin/env python3
"""Repeatable KUT-1 design checks. Exit 1 if any FAIL.
Run: PYTHONPATH=/usr/lib/python3/dist-packages python3 tools/kut1_docs/check_design.py"""
import csv, re, subprocess, json, tempfile, collections, pathlib, sys
import pcbnew
root = pathlib.Path(__file__).resolve().parents[2]
P = root/'hw/watch1/kut1/dfm/P131'
res = []
def ok(name, cond, info=''): res.append((name, cond, info)); print(('PASS ' if cond else 'FAIL ') + name + (f'  {info}' if info else ''))
b = pcbnew.LoadBoard(str(P/'watch1.kicad_pcb'))
fps = {f.GetReference(): f for f in b.GetFootprints()}
# BOM / CPL / board agree
bom = set()
for r in csv.DictReader(open(P/'order/watch1-bom.csv')):
    bom |= {d for d in re.split(r'[,\s]+', r['Designator'].strip('"')) if d}
cpl = {r['Designator'] for r in csv.DictReader(open(P/'order/watch1-cpl.csv'))}
ok('BOM and CPL list the same parts', bom == cpl, f'{len(bom)} vs {len(cpl)}')
placed = {r for r, f in fps.items() if not f.IsDNP() and not r.startswith(('TP', 'AE', 'H', 'FID'))}
HAND = {'C801', 'C802', 'C814', 'C815', 'J101', 'J103', 'J601', 'J602', 'J801', 'J802'}  # soldered by hand: coil caps, cell, button, LRA, speaker, coil
ok('every fitted board part is in the BOM except the known hand-soldered ones', (placed - bom) == HAND, str(sorted((placed - bom) ^ HAND)))
ok('no BOM part is missing from the board', not (bom - set(fps)), str(sorted(bom - set(fps))[:10]))
# nets
nets = collections.defaultdict(list)
for r, f in fps.items():
    for p in f.Pads():
        if p.GetNetname(): nets[p.GetNetname()].append((r, p.GetNumber()))
single = [n for n, v in nets.items() if len(v) == 1 and not n.startswith('unconnected')]
ok('no net has a single pad', not single, str(single[:10]))
# charger thermistor: R106 must be absent, so the cell needs an NTC or the firmware option
ok('R106 absent as documented (cell must bring an NTC or set CONFIG_W1_CHG_NO_NTC)', 'R106' not in fps)
ok('charger TS net reaches J101.3', ('J101', '3') in nets.get('CHG_TS', []))
# silkscreen art (board-level drawings) must stay out of every part's courtyard and 0.1 mm from its pads:
# under a package it lifts it (a BGA above all) and is hidden anyway
def _polys(sps):
    from shapely.geometry import Polygon
    from shapely.ops import unary_union
    out = []
    for i in range(sps.OutlineCount()):
        o = sps.Outline(i); pts = [(o.CPoint(j).x / 1e6, o.CPoint(j).y / 1e6) for j in range(o.PointCount())]
        if len(pts) >= 3: out.append(Polygon(pts).buffer(0))
    return unary_union(out) if out else Polygon()
def _ip(it, layer):
    sps = pcbnew.SHAPE_POLY_SET(); it.TransformShapeToPolygon(sps, layer, 0, 5000, pcbnew.ERROR_INSIDE); return _polys(sps)
from shapely.ops import unary_union as _uu
_art = {L: _uu([_ip(d, L) for d in b.GetDrawings() if d.GetLayer() == L]) for L in (pcbnew.F_SilkS, pcbnew.B_SilkS)}
_under = []
for r, f in fps.items():
    if not len(f.Pads()): continue
    top = f.GetLayer() == pcbnew.F_Cu
    keep = _uu([_polys(f.GetCourtyard(pcbnew.F_CrtYd if top else pcbnew.B_CrtYd))] + [_ip(p, pcbnew.F_Cu if top else pcbnew.B_Cu).buffer(0.1) for p in f.Pads()])
    a = _art[pcbnew.F_SilkS if top else pcbnew.B_SilkS].intersection(keep).area
    if a > 0.001: _under.append((r, round(a, 3)))
ok('no silkscreen art under a part (courtyards) or within 0.1 mm of a pad', not _under, str(_under))
# BMM150 I2C address from its strap balls (datasheet table 27/28: A5 CSB = bit1, C1 SDO = bit0)
pad_net = {(r, p.GetNumber()): p.GetNetname() for r, f in fps.items() for p in f.Pads()}
bmm = 0x10 | (2 if pad_net[('U606', 'A5')].startswith('3V3') else 0) | (1 if pad_net[('U606', 'C1')].startswith('3V3') else 0)
m = re.search(r'w1_mag: mag@\w+ \{[^}]*reg = <(0x[0-9a-fA-F]+)>', (root/'esp32/boards/kut1.overlay').read_text())
ok('overlay BMM150 address matches its CSB/SDO straps', m and int(m.group(1), 16) == bmm, f'board 0x{bmm:02x}, overlay {m.group(1) if m else None}')
# I2C: addresses unique (from the overlay)
ov = (root/'esp32/boards/kut1.overlay').read_text()
addrs = re.findall(r'reg = <(0x[0-9a-fA-F]+)>;', ov)
i2c = [a for a in addrs]
ok('I2C addresses in the overlay are unique', len(set(i2c)) == len(i2c), str(i2c))
ok('I2C pull-ups present on SDA and SCL', any(r in ('R601',) for r, _ in nets['I2C_SDA']) and any(r in ('R602',) for r, _ in nets['I2C_SCL']))
# DRC (library warnings ignored: this machine has no KiCad library tables)
with tempfile.TemporaryDirectory() as t:
    j = pathlib.Path(t)/'drc.json'
    subprocess.run(['kicad-cli', 'pcb', 'drc', '--all-track-errors', '--severity-all', '--format', 'json', '-o', str(j), str(P/'watch1.kicad_pcb')], capture_output=True)
    d = json.load(open(j))
    cnt = collections.Counter(v['type'] for v in d['violations'])
    unc = d.get('unconnected_items', [])
real = {k: v for k, v in cnt.items() if k not in ('lib_footprint_issues', 'lib_footprint_mismatch')}
# known and accepted: copper 0.176-0.197 mm from a hole, mostly at ball-grid pads (STATUS A1; 1.0 mm board, 0.10 mm drills); more reports, or a closer one, fails
_near = [float(m) for v in d['violations'] if v['type'] == 'hole_clearance' for m in re.findall(r'actual ([\d.]+) mm', v['description'])]
known = real.pop('hole_clearance', 0)
ok('DRC: nothing but library notes and the known copper-to-hole places', not real and known <= 75 and len(_near) == known and min(_near, default=1) >= 0.176, f'{real} {known} reports, smallest {min(_near, default=0)} mm')
dang = [v for v in d['violations'] if v['type'] in ('track_dangling', 'via_dangling')]
ok('DRC: zero dangling tracks or vias', not dang, str([i['description'] for v in dang for i in v['items']]))
ok('DRC: no unconnected items', not unc, str(len(unc)))
# P131 electrical regression checks
u105_pins = [pad_net.get(('U105', str(i))) for i in range(1, 9)]
ok('U105 pinout correct (no GND/BQ_SYS short, forced-PWM via FPGA_PWR_EN)', u105_pins == ['GND', 'BQ_SYS', 'FPGA_PWR_EN', 'FPGA_PWR_EN', 'B10_VSET', 'GND', 'B10_SW', '1V0_SW'], str(u105_pins))
ok('U607 haptic driver on BQ_SYS (keeps 250 mA peaks off 3V3_AO)', pad_net.get(('U607', '6')) == 'BQ_SYS' and pad_net.get(('U607', '10')) == 'BQ_SYS')
ok('R611 SD_MODE pulldown is DNP (R615 36.5k into internal 100k = Left mono)', fps['R611'].IsDNP() and fps['R615'].GetValue() == '36.5k')
ok('R801 Qi ILIM is 390 ohm (I_MAX=447 mA > 400 mA charger ILIM)', fps['R801'].GetValue() == '390')
# firmware default charge voltage & input current limit
c = (root/'esp32/w1esp/w1_charger.c').read_text()
ok('charger writes VBAT_CTRL 0x46 (4.20 V) and TMR_ILIM 0x4C (400 mA)', '{R_VBAT_CTRL, 0x46}' in c and '{R_TMR_ILIM, 0x4C}' in c)
bad = [n for n, c_, i in res if not c_]
print(f'\n{len(res)-len(bad)}/{len(res)} passed'); sys.exit(1 if bad else 0)
