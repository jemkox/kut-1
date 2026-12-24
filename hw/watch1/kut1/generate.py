"""Independent KiCad 9 electrical prototype. Never write the donor project."""
from pathlib import Path
import sys, shutil, csv, math, subprocess, json
import pcbnew as k
import numpy as np

here=Path(__file__).resolve().parent
hw=here.parent
sys.path.insert(0,str(hw/'gen'))
import gen_watch1 as g, kicad, parts as p, pcb, fit, stackup, place
out=here/'prototype'
out.mkdir(exist_ok=True)
pcb.OUT=str(out)
shutil.copytree(hw/'watch1.pretty',out/'watch1.pretty',dirs_exist_ok=True)
P=p.P
bga='Package_BGA:Texas_DSBGA-28_1.9x3mm_Layout4x7_P0.4mm'
# TI SLUSBC8C pp. 4-5, top view. Multiple supply balls share a net.
pinmap="""PGND PGND PGND PGND
AC2 AC2 AC1 AC1
BOOT2 RECT RECT BOOT1
OUT OUT OUT OUT
COMM2 CLAMP2 CLAMP1 COMM1
TS_CTRL FOD AD_EN CHG
ILIM EN2 EN1 AD"""
balls={row+str(i):name for row,line in zip('ABCDEFG',pinmap.splitlines()) for i,name in enumerate(line.split(),1)}
def net(name):
    if name in ('AD','EN1','EN2','PGND'):return 'GND'
    if name in ('AD_EN','CHG'):return None
    return 'RX_'+name
def receiver(design):
    sheet,l=g.new_sheet(design,'Inductive RX','receiver.kicad_sch','A3',800,'Inductive RX')
    left=[P(n,name,'x') for n,name in balls.items() if n[0] in 'ABCE']
    right=[P(n,name,'x') for n,name in balls.items() if n[0] in 'DFG']
    ic=kicad.box('BQ51003YFP',[(left,right)],footprint=bga,datasheet='https://www.ti.com/lit/ds/symlink/bq51003.pdf')
    l.ic(ic,{n:net(name) for n,name in balls.items()},value='BQ51003YFPR',ref='U801')
    l.ic(p.PADS2,{'1':'RX_L','2':'RX_AC2'},ref='J801',value='RX_COIL',no_bom=True,notes='Internal coil leads only. Measure Ls and Ls-prime in stack.')
    l.ic(p.PADS2,{'1':'RX_TS_CTRL','2':'GND'},ref='J802',value='COIL_NTC',no_bom=True,notes='Separate receiver thermistor. Characteristic and thermal contact pending.')
    l.passives()
    def cap(a,b,v,fp=g.FP_C0402):
        g.C(l,a,v,b,fp=fp)
    cap('RX_L','RX_AC1','47n 50V C0G',g.FP_C0603)
    cap('RX_AC1','RX_AC2','CD_TUNE')
    for i in ['1','2']:
        for port,val,package in [('BOOT','10n 25V',g.FP_C0402),('CLAMP','470n 25V',g.FP_C0603),('COMM','22n 25V',g.FP_C0402)]:
            cap('RX_'+port+i,'RX_AC'+i,val,package)
    for name in ('RECT','OUT'):
        for _ in range(2 if name=='RECT' else 1):
            cap('RX_'+name,'GND','10u 25V',g.FP_C0603)
        cap('RX_'+name,'GND','100n 25V')
    # P128: 2 more parallel 47n 50V C0G caps (C814-C815, total 141 nF C0G tank)
    for _ in range(2):
        cap('RX_L','RX_AC1','47n 50V C0G',g.FP_C0603)
    # P129: R801=390 + R802=196 -> R_ILIM=586 ohm -> I_MAX=447 mA (>400 mA BQ25180 ILIM)
    g.R(l,'RX_ILIM','RX_FOD','390')
    g.R(l,'RX_FOD','GND','196')
    g.R(l,'RX_RECT','RX_FOD','20k')
    l.two(p.R,'RX_OUT','VCHG','0R DNP','Resistor_SMD:R_0603_1608Metric',ref='R804',dnp=True,notes='Isolation link. Leave OPEN until power and battery acceptance.')
    l.text('DESIGN STUDY ONLY. R804 omitted. Test RX_OUT with an electronic load first. No cell.\n'
           'C801/C802 depend on Ls-prime and Ls. R801-R803 preliminary only. Calibrate FOD.\n'
           'Check effective capacitance under bias, coil temperature, NTC curve and TX interoperability.')
def schematic():
    design=g.Design('KUT-1 A10 DRAFT')
    for build in [g.power,g.esp32,g.fpga,g.memory,g.display,g.sensors,g.backflex]:
        build(design)
    g.order_numbers(design)
    for sheet in design.sheets:
        sheet.parts=[c for c in sheet.parts if c['ref'] not in ('J102','R106','D101')]
        for c in sheet.parts:
            ref=c['ref']
            if ref=='J101':
                c.update(value='PACK_1S_NTC',notes='Protected pack with validated thermistor required. Confirm pinout, voltage and peak load before use.')
            if ref=='U101':
                c.update(notes='TS/MR to real cell NTC. No fixed bypass. Verify power-on defaults before attachment. R804 open.')
            if ref=='D101':c.update(notes='DNP in A10 (no external J102 pins; avoids 5.0 V clamp leakage on BQ51003 VCHG).')
            if ref=='U603':c.update(notes='Crown angle sensor (TMAG5273A1QDBVR, 0x35), reads diametric magnet on A10 crown axle.')
            if ref=='J103':c.update(value='BTN_LAB',notes='Internal commissioning input, no opening in case.')
        sheet.title=sheet.name
    receiver(design)
    errors,_=design.check()
    if errors:raise ValueError(errors)
    design.write(str(out))
    for path in out.glob('*.kicad_sch'):
        path.write_text(path.read_text().replace('hw/watch1/gen/gen_watch1.py','hw/watch1/kut1/generate.py').replace('(date "2026-12-05")','(date "2026-12-21")'))
    pcb.main()
if __name__=='__main__':schematic()
