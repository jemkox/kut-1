"""Charging dock: holds the watch so that its receiver coil lies over the transmitter coil.
Transmitter coil: Wuerth 760308101104 (dia 20.5 x 2.8 mm, 6.5 uH) on a 5 V Qi transmitter board of type A11 outside the
dock. A normal phone pad's coil (dia 44) couples too weakly to start the watch's dia 10 receiver (calculated 2026-12-29)."""
from pathlib import Path
import cadquery as cq
import os
os.chdir(Path(__file__).resolve().parent)
W=cq.Workplane
def disk(r,lo,hi):
    return W('XY',origin=(0,0,lo)).circle(r).extrude(hi-lo)
# Round plinth with a locating wall on both sides and cutaway for the crown (tracks bd=1.10 -> back Z=-3.92).
base=disk(26.5,-10.1,-3.92).edges().fillet(1.1)
guide=disk(25.25,-5.1,2.9).cut(disk(22.69,-6.1,4))
guide=guide.intersect(W('XY').box(56,24,12))
key=W('XY',origin=(25,0,1)).box(9,7.3,10)
guide=guide.cut(key).edges('|Z').fillet(.55).edges('>Z').fillet(.35)
base=base.union(guide)
# Pocket for the transmitter coil, open at the bottom: Ø21.5 x 5.48. The coil lies against the 0.70 mm membrane.
rx=cq.importers.importStep('RX_coil.step').val().BoundingBox().center
assert abs(rx.x)<.01 and abs(rx.y+13.5)<.01,(rx.x,rx.y)
base=base.cut(W('XY',origin=(0,-13.5,-11.1)).circle(10.75).extrude(6.48))
# Groove for its two wires in the underside, 5 x 3, out at 6 o'clock
base=base.cut(W('XY',origin=(0,-24,-10.1)).box(5,8,6))
tx=W('XY',origin=(0,-13.5,-4.62)).circle(10.25).extrude(-2.8)
assert base.val().intersect(tx.val()).Volume()<1e-6
assert base.val().isValid() and base.solids().size()==1
s=cq.importers.importStep('KUT1_A10.step').solids().vals()
# Check midcase, back, crown, axle, washer, bushing, magnet, and 4 screws (indices 0,1,2,25..32 in 62-solid A10-R2)
for i in [0,1,2,25,26,27,28,29,30,31,32]:
    vol=base.val().intersect(s[i]).Volume()
    assert vol<1e-6,(i,vol)
crown=s[2].rotate((0,0,0),(0,0,1),180)
blocked=base.val().intersect(crown).Volume()
assert blocked>1
print('No watch housing interference when seated. Reverse crown overlap mm3',round(blocked,3))
for y in [-25.10,25.10]:
    strap=W('XY',origin=(0,y*1.5,1.72)).box(22,25.10,2.5)
    assert base.val().intersect(strap.val()).Volume()<1e-6
print('Flat strap stubs clear. Nominal dock membrane 0.70, watch back 0.74 mm at coil centre.')
cq.exporters.export(base,'Cradle.step')
a=cq.Assembly(name='A10_dock')
a.add(base,name='cradle',color=cq.Color(.12,.13,.15))
a.add(cq.Compound.makeCompound(s),name='watch',color=cq.Color(.62,.65,.7))
a.export('Docked.step')
assert cq.importers.importStep('Docked.step').solids().size()==len(s)+1
