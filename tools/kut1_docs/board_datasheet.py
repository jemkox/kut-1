#!/usr/bin/env python3
"""Generate docs/kut1/BOARD_DATASHEET.md from the frozen P130 board and its order files.
Run: PYTHONPATH=/usr/lib/python3/dist-packages python3 tools/kut1_docs/board_datasheet.py
The document is generated, so it cannot drift from the board. Edit this script, not the output."""
import csv, collections, re, sys, pathlib
import pcbnew
root = pathlib.Path(__file__).resolve().parents[2]
P = root/'hw/watch1/kut1/dfm/P130'
b = pcbnew.LoadBoard(str(P/'watch1.kicad_pcb'))
mm = pcbnew.ToMM
bom = {}
for r in csv.DictReader(open(P/'order/watch1-bom.csv')):
    for d in re.split(r'[,\s]+', r['Designator'].strip('"')):
        if d: bom[d] = (r['Manufacturer'], r['Manufacturer Part Number'])
cpl = {r['Designator']: r for r in csv.DictReader(open(P/'order/watch1-cpl.csv'))}
fps = sorted(b.GetFootprints(), key=lambda f: (re.sub(r'\d+', '', f.GetReference()), int(re.sub(r'\D', '', f.GetReference()) or 0)))
nets = collections.defaultdict(list)
for f in fps:
    for p in f.Pads():
        if p.GetNetname(): nets[p.GetNetname()].append((f.GetReference(), p.GetNumber()))
bd = b.GetBoundingBox()
ds = b.GetDesignSettings()
tracks = [t for t in b.GetTracks() if t.GetClass() == 'PCB_TRACK']
vias = [t for t in b.GetTracks() if t.GetClass() == 'PCB_VIA']
o = []
w = o.append
w('# KUT-1 board P130: generated datasheet\n')
w('Generated from `hw/watch1/kut1/dfm/P130/watch1.kicad_pcb` and its `order/` BOM and CPL by `tools/kut1_docs/board_datasheet.py`. Do not edit by hand.\n')
w('## 1. Summary\n')
w('| Item | Value |\n|---|---|')
w(f'| Copper layers | {b.GetCopperLayerCount()} |')
w(f'| Thickness | {mm(ds.GetBoardThickness()):.2f} mm |')
edge=[d for d in b.GetDrawings() if d.GetLayer()==pcbnew.Edge_Cuts and d.GetShapeStr()=='Circle']
w(f'| Outline | circle, diameter {2*mm(edge[0].GetRadius()):.2f} mm (Edge.Cuts) |' if edge else '| Outline | see Edge.Cuts |')
w(f'| Footprints | {len(fps)} ({sum(1 for f in fps if f.GetLayer()==pcbnew.F_Cu)} top, {sum(1 for f in fps if f.GetLayer()==pcbnew.B_Cu)} bottom, {sum(1 for f in fps if f.IsDNP())} DNP) |')
w(f'| Placed by the assembler (CPL) | {len(cpl)} |')
w(f'| Nets | {len(nets)} |')
w(f'| Track segments | {len(tracks)} |')
w(f'| Vias | {len(vias)} |')
w(f'| Min track width (rule) | {mm(ds.m_TrackMinWidth):.3f} mm |')
w(f'| Min via diameter / drill (rule) | {mm(ds.m_ViasMinSize):.3f} / {mm(ds.m_MinThroughDrill):.3f} mm |')
w('')
w('## 2. Parts\n')
w('| Ref | Value | Footprint | Side | DNP | Manufacturer | MPN |\n|---|---|---|---|---|---|---|')
for f in fps:
    r = f.GetReference(); m = bom.get(r, ('', ''))
    side = 'top' if f.GetLayer() == pcbnew.F_Cu else 'bottom'
    w(f'| {r} | {f.GetValue()} | {f.GetFPID().GetLibItemName()} | {side} | {"yes" if f.IsDNP() else ""} | {m[0]} | {m[1]} |')
w('')
w('## 3. Power rails and ground\n')
w('Nets with a supply-like name and the parts on them.\n')
w('| Net | Pads | Parts |\n|---|---|---|')
for n in sorted(nets):
    if re.match(r'^(\d+V\d*|BQ_SYS|VBAT|VCHG|VBUS|VDD|VCC|VIN|VOUT|RX_OUT|RX_RECT|GND)', n) or '3V3' in n or n.startswith('V'):
        refs = sorted({r for r, _ in nets[n]})
        w(f'| {n} | {len(nets[n])} | {", ".join(refs[:30])}{" ..." if len(refs)>30 else ""} |')
w('')
w('## 4. I2C bus\n')
w('Shared nets `I2C_SDA`, `I2C_SCL`. Addresses come from `esp32/boards/kut1.overlay`.\n')
w('| Part | Address | SDA pad | SCL pad |\n|---|---|---|---|')
addr = {'U601': '0x20 TCA6416A', 'U606': '0x12 BMM150', 'U602': '0x6B LSM6DSV16X', 'U102': '0x36 MAX17048', 'U101': '0x6A BQ25180', 'U607': '0x5A DRV2605L', 'U603': '0x35 TMAG5273 (crown)', 'J603': '0x62 MAXM86161 and 0x51 MAX30208 on the back flex', 'J501': '0x2E CHSC6540 touch panel'}
for ref in sorted({r for r, _ in nets.get('I2C_SDA', [])} | {r for r, _ in nets.get('I2C_SCL', [])}):
    sda = ','.join(p for r, p in nets['I2C_SDA'] if r == ref); scl = ','.join(p for r, p in nets['I2C_SCL'] if r == ref)
    w(f'| {ref} | {addr.get(ref, "pull-up or host")} | {sda} | {scl} |')
w('')
w('## 5. Pin map of every IC and connector\n')
for f in fps:
    r = f.GetReference()
    if r[0] not in 'UJY': continue
    w(f'### {r} {f.GetValue()}\n')
    w('| Pad | Net |\n|---|---|')
    def key(p):
        n = p.GetNumber(); return (re.sub(r'\d', '', n), int(re.sub(r'\D', '', n) or 0))
    for p in sorted(f.Pads(), key=key):
        if p.GetNumber(): w(f'| {p.GetNumber()} | {p.GetNetname() or "(no net)"} |')
    w('')
w('## 6. Nets with their pads\n')
w('| Net | Pads |\n|---|---|')
for n in sorted(nets):
    pads = [f'{r}.{p}' for r, p in nets[n]]
    w(f'| {n} | {len(pads)}: {", ".join(pads[:14])}{" ..." if len(pads)>14 else ""} |')
w('')
w('## 7. Test points\n')
w('| Ref | Net |\n|---|---|')
for f in fps:
    if f.GetReference().startswith('TP'):
        w(f'| {f.GetReference()} | {", ".join(sorted({p.GetNetname() for p in f.Pads() if p.GetNetname()}))} |')
out = root/'docs/kut1/BOARD_DATASHEET.md'
out.write_text('\n'.join(o)+'\n'); print('wrote', out, len(o), 'lines')
