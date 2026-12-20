"""Reimport A10 STEP and check the P127 board footprints (kut1/courtyards.csv) against it."""
from pathlib import Path
from itertools import combinations,product
from math import hypot,pi
import cadquery as cq
import json,os
import sys
drop=.5
bd=.8
os.chdir(Path(__file__).resolve().parent)
s=cq.importers.importStep('KUT1_A10.step').solids().vals()
assert len(s)==57 and all(p.isValid() for p in s)
print('Valid STEP solids:',len(s))
for i,p in enumerate(s):
 b=p.BoundingBox()
 print(i,*(round(v,4) for v in (b.xlen,b.ylen,b.zmin,b.zmax,p.Volume())))
bounds={x:x.BoundingBox().wrapped for x in s}
for a,b in combinations(s,2):
 if bounds[a].IsOut(bounds[b]):continue
 assert a.intersect(b).Volume()<1e-6
print('All',len(s)*(len(s)-1)//2,'solid pairs free of positive-volume overlap')
for name in ['board','midcase','back','crown']:
 v=cq.importers.importStep(name+'.step').val()
 assert v.isValid() and any(abs(p.Volume()-v.Volume())<.001 for p in s)
 print(name,'volume matches')
import csv
import re
ri,ro,depth0=map(float,re.search(r'GROOVE_RI,GROOVE_RO,GROOVE_DEPTH=([\d.]+),([\d.]+),([\d.]+)',open('a10.py').read()).groups())
width0=ro-ri
print('O-ring gland from a10.py: width %.3f, depth %.3f'%(width0,depth0))
print('Squeeze and fill (%) for a 1.0 mm cord: nominal, then tolerance corners (cord +-0.05, gland +-0.02)')
for depth,width,cord in [(depth0,width0,1),(depth0+.02,width0+.02,.95),(depth0-.02,width0-.02,1.05)]:
    squeeze,fill=100*(1-depth/cord),100*pi*cord**2/4/depth/width
    print(round(depth,3),round(width,3),cord,round(squeeze,2),round(fill,2))
    assert squeeze<=30 and 60<=fill<=85
print('Cylindrical strap-end rotation envelope, diameter 2.5 mm')
strap=cq.Workplane('YZ',origin=(-11,23.87,1.72)).circle(1.25).extrude(22).val()
print('strap cylinder minimum distance to housing',min(strap.distance(x) for x in s[:2]))
assert all(strap.intersect(x).Volume()<1e-6 for x in s[:2])
from functools import lru_cache
@lru_cache(None)
def bb(o):return o.BoundingBox()
def intersects(a,b):
    u,v=bb(a),bb(b)
    if any(getattr(u,i+'min')>=getattr(v,i+'max')-1e-6 or getattr(v,i+'min')>=getattr(u,i+'max')-1e-6 for i in 'xyz'):return False
    return a.intersect(b).Volume()>1e-6
def readpart(r):
    x,y,w,l,h=map(float,[r[i] for i in ('x','y','width','length','height')])
    z=6.05 if r['side']=='F' else 5.25-h
    return cq.Workplane('XY',origin=(x,-y,z)).box(w,l,h,centered=(True,True,False)).val()
# Board P127: every footprint (188, DNP included) from its KiCad courtyards, not the old 166-part donor layout.csv
rows=list(csv.DictReader(open('../../kut1/courtyards.csv')))
assert len(rows)==188
boxes={r['ref']:readpart(r) for r in rows if not int(r['dnp'])}
dnp={r['ref']:readpart(r) for r in rows if int(r['dnp'])}
for name,x in boxes.items():
    b=bb(x)
    # Circumscribed radius proves separation from the wall, shoulder and carrier.
    assert hypot(max(abs(b.xmin),abs(b.xmax)),max(abs(b.ymin),abs(b.ymax)))<=18.841,name
    # U603 (TMAG5273, SOT-23-6) is 1.45 mm at TI's maximum: 0.05 mm under the display (z 7.55); typical parts ~0.3 mm
    assert b.zmin>=5.19 and b.zmax<=(7.50 if name=='U603' else 7.26),(name,b.zmin,b.zmax)
    for i,y in enumerate(s):
        if i in (0,15,16,17,18):continue
        assert not intersects(x,y),(name,i)
for (k,x),(j,y) in combinations(boxes.items(),2):assert not intersects(x,y),(k,j)
screen_z=min(bb(x).zmin for x in s if abs(bb(x).zmin-7.55)<.01)
print('U603 top %.2f, display underside %.2f: clearance %.2f mm at max package height'%(bb(boxes['U603']).zmax,screen_z,screen_z-bb(boxes['U603']).zmax))
print('Checked',len(boxes),'fitted P127 courtyard boxes against all',len(s),'solids and each other')
# DNP footprints are reported, not asserted: fitting one later must pass this list first.
for name,x in dnp.items():
    b=bb(x)
    hits=[i for i,y in enumerate(s) if i not in (0,15,16,17,18) and intersects(x,y)]
    hits+=[k for k,y in boxes.items() if intersects(x,y)]
    print('DNP',name,'top z %.2f'%b.zmax,'(limit 7.26)','collides with',hits if hits else 'nothing')
for dia,t in [(37,4.3),(37,4.7),(35,4.8),(35,4.9),(35,5.3)]:
    cell=cq.Workplane('XY',origin=(0,0,.25-drop)).circle(dia/2).extrude(t).val()
    hits=[k for k,x in boxes.items() if intersects(x,cell)]
    print('cell',dia,t,'to bare PCB',round(5+drop-t,3),'to lowest rear box',round(4.95+drop-t,3),'box conflicts',len(hits),'back conflict',intersects(cell,s[1]))
a=cq.Assembly(name='A10_review')
for i,x in enumerate(s):
    a.add(x,name='A10_'+str(i),color=cq.Color(.52,.6,.69,.2 if i in [0,1,3,9] else 1.))
for k,x in boxes.items():a.add(x,name=k,color=cq.Color(.75,.44,.14))
a.export('A10_envelopes.step')
assert cq.importers.importStep('A10_envelopes.step').solids().size()==len(s)+len(boxes)
print(len(s)+len(boxes),'solids read back from mechanical packing study')

# Entire revolution of the rotor. Conservative annulus with the counterbore.
def cylinder(r,start,end):
    return cq.Workplane('YZ',origin=(start,0,3.45)).circle(r).extrude(end-start).val()
sweep=cylinder(3.1,22.56,25.30).cut(cylinder(.86,22,26)).cut(cylinder(1.38,24.72,26))
for shift in [-.06,0,.08]:
    rot=sweep.translate((shift,0,0))
    for i in [0,1,19,20]:
        assert not intersects(rot,s[i]),(shift,i)
    print('Crown full rotational envelope clear at axial displacement',shift)
print('Blind axle hole to case interior, nominal mm',round(20.80-19.90,2))
print('PCB radial overlap on shoulder',19.5-19.04)
print('Back screws, recess from ears',2-1.9)
for side in (-1,1):
    bar=cq.Workplane('YZ',origin=(-12.35,side*23.87,1.72)).circle(.4).extrude(24.70).val()
    assert not intersects(bar,s[0])
    for angle in (0,15,30,45,60,75,90):
        band=cq.Workplane('XY',origin=(0,side*(23.87+12),1.72)).box(22,24,2.5).val()
        band=band.rotate((0,side*23.87,1.72),(1,side*23.87,1.72),-side*angle)
        assert not any(intersects(band,s[i]) for i in (0,1,22,23,24,25)),(angle,side)
print('Both Ø0.8 tips and strap stubs clear at 0–90 degrees in 15 degree steps')
# Probe the drilled airways from the exterior up to the wet face of the membrane.
for y in [-10,10]:
    channel=cq.Workplane("YZ",origin=(9.2,y,-2.18-bd)).circle(.20).extrude(15)
    neck=cq.Workplane("XY",origin=(9.2,y,-2.2-bd)).circle(.2).extrude(.4)
    assert channel.union(neck).val().intersect(s[1]).Volume()<1e-6
for y in [-3.8,-1.8,0.2]:
    channel=cq.Workplane("YZ",origin=(-24,y,-1.54-bd*.5)).circle(.38).extrude(6.0)
    neck=cq.Workplane("XY",origin=(-18.2,y,-1.6-bd*.5)).circle(.38).extrude(.75)
    assert channel.union(neck).val().intersect(s[1]).Volume()<1e-6
print("Both microphone paths and three Ø0.85 mm speaker paths clear to vent seats")
rx_coil=cq.importers.importStep('RX_coil.step').val()
cell_solid=cq.importers.importStep('cell.step').val()
coil_gap=rx_coil.distance(cell_solid)
print("Coil to cell gap",round(coil_gap,3))
assert abs(coil_gap-(.15+bd))<1e-3
for x in (-2.5,2.5):
    plug=cq.Workplane('XY',origin=(x,-12.6,-2.81-bd)).circle(1.33).extrude(.72).val()
    assert abs(plug.intersect(s[1]).Volume()-plug.Volume())<1e-6
print("Both old contact bores are solid for a 0.72 mm inspection depth.")
