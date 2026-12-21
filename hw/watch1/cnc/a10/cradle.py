"""Passive orientation fixture. Tx winding and electronics not defined."""
from pathlib import Path
import cadquery as cq
import os
os.chdir(Path(__file__).resolve().parent)
W=cq.Workplane
def disk(r,lo,hi):
    return W('XY',origin=(0,0,lo)).circle(r).extrude(hi-lo)
# Round plinth with a locating wall on both sides and cutaway for the crown (tracks bd=0.80 -> back Z=-3.62).
base=disk(26.5,-9.8,-3.62).edges().fillet(1.1)
guide=disk(25.25,-4.8,2.9).cut(disk(22.69,-5.8,4))
guide=guide.intersect(W('XY').box(56,24,12))
key=W('XY',origin=(25,0,1)).box(9,7.3,10)
guide=guide.cut(key).edges('|Z').fillet(.55).edges('>Z').fillet(.35)
base=base.union(guide)
# Bottom access envelope Ø19 x 5.48 for prototyping a dock transmitter.
base=base.cut(W('XY',origin=(0,-13.5,-10.8)).circle(9.5).extrude(6.48))
assert base.val().isValid() and base.solids().size()==1
s=cq.importers.importStep('KUT1_A10.step').solids().vals()
for i in [0,1,2,20,21,22,23,24,25,26]:
    vol=base.val().intersect(s[i]).Volume()
    assert vol<1e-6,(i,vol)
crown=s[2].rotate((0,0,0),(0,0,1),180)
blocked=base.val().intersect(crown).Volume()
assert blocked>1
print('No watch housing interference when seated. Reverse crown overlap mm3',round(blocked,3))
for y in [-23.87,23.87]:
    strap=W('XY',origin=(0,y*1.5,1.72)).box(22,23.87,2.5)
    assert base.val().intersect(strap.val()).Volume()<1e-6
print('Flat strap stubs clear. Nominal dock membrane 0.70, watch back 0.74 mm at coil centre.')
cq.exporters.export(base,'Cradle.step')
a=cq.Assembly(name='A10_dock')
a.add(base,name='cradle',color=cq.Color(.12,.13,.15))
a.add(cq.Compound.makeCompound(s),name='watch',color=cq.Color(.62,.65,.7))
a.export('Docked.step')
assert cq.importers.importStep('Docked.step').solids().size()==len(s)+1
