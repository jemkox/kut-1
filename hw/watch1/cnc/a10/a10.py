"""A10 dress case. Units mm. Front view +Y twelve, +Z crystal."""
from pathlib import Path
from itertools import combinations,product
import math
from math import pi,sin,cos
import cadquery as cq
import sys
drop=.5
bd=.8   # extra PEEK caseback depth for Soberton SP-1308 (2.5 mm) + front Poron gasket + sealed back chamber + 0.95 mm coil-to-cell swelling gap
out=Path(__file__).resolve().parent
W=cq.Workplane
def d(r,z,h,x=0,y=0):
    return W('XY',origin=(x,y,z)).circle(r).extrude(h)
def ring(r,i,z,h):
    return d(r,z,h).cut(d(i,z-1,h+2))
def turn(path):
    return W('XZ').polyline(path).close().revolve()
def box(x,y,z,w,l,h):
    return W('XY',origin=(x,y,z)).box(w,l,h,centered=(True,True,False))

seat=8.37
pcb=seat-.82-1.50-.8
top=seat+1.15
# machined shoulder stops the PCB on its upper outer edge
body=turn([(19.9,0),(22.22,0),(22.4,.35),(22.4,6.55),(22.04,6.91),
           (21.88,6.91),(21.88,7.18),(22.34,7.47),(22.34,7.95),
           (22.04,top-.14),(21.95,top),(21.35,top),(21.35,seat),(19.9,seat),
           (19.9,pcb+1.12),(19.04,pcb+1.12),(19.04,pcb+.8),(19.9,pcb+.8)])
# Tangent to the vertical skirt and flat central land. Preserve both screw seats and seal face.
lid=(W('XZ').moveTo(0,0).lineTo(22.22,0).lineTo(22.22,-.95)
     .bezier([(22.22,-1.6-bd*.5),(19.3,-2.32-drop-bd),(17.5,-2.32-drop-bd)],includeCurrent=True)
     .lineTo(0,-2.32-drop-bd).close().revolve())
if drop:
    lid=lid.cut(d(18.1,-drop,drop+.1))
for s,t in product((-1,1),repeat=2):
    # taper both height and width towards the strap
    sections=[]
    for y,w,h in [(14,6.25,6.35),(18,5.95,5.95),(21,5.05,5.1),(23,4.05,4.25),(24.95,3.35,3.35)]:
        sections.append(W('XZ',origin=(s*(11.1+w/2),t*y,h/2)).rect(w,h).val())
    lug=W(obj=cq.Solid.makeLoft(sections)).edges().fillet(.50)
    body=body.union(lug.cut(d(20.15,-1,12)))
    lid=lid.union(box(s*13.35,t*18.55,-2,4.5,8.2,2).edges('|Z').fillet(1))
    body=body.cut(W('YZ',origin=(s*11,t*23.87,1.72)).circle(.55).extrude(s*1.5))
    x,y=s*13.3,t*20.5
    body=body.cut(d(.625,-.1,3.90,x,y))
    lid=lid.cut(d(.9,-3,4,x,y)).cut(d(1.55,-3,1.75,x,y))
# O-ring gland r 20.365..21.765 (1.40 wide, 0.77 deep): worst-case fill 82.5 % (1.05 cord, 0.75 deep, 1.38 wide); 1.25 wide hit 93.9 %
GROOVE_RI,GROOVE_RO,GROOVE_DEPTH=20.365,21.765,.77
body=body.cut(ring(GROOVE_RO,GROOVE_RI,-.1,GROOVE_DEPTH+.1))
# Flex tail relief (12 o'clock) + 4 dedicated wire-routing reliefs in Ti PCB rim clamp (J101, J601, J602, J801/802)
body=body.cut(box(0,19.30,pcb+.78,7.6,1.50,.38))
for ang_deg in (40, -35, -125, 130):
    wcut=box(0,19.30,pcb+.76,3.6,1.60,.44).rotate((0,0,0),(0,0,1),ang_deg)
    body=body.cut(wcut)
# Offset toward twelve and the crown to clear the offset coil and speaker.
cx,cy=.70,1.60
lid=lid.cut(d(7.6,-3-drop-bd,4+bd,cx,cy)).cut(d(9.10,-3-drop-bd,1.68,cx,cy)).cut(d(8.3,-drop-bd,bd+.2,cx,cy))
# VG0625002U LRA relocated to (-9.5, -12.0) (29 mm from U603 crown sensor -> zero magnetic interference!)
lra_x,lra_y=-9.5,-12.0
lid=lid.cut(d(3.35,-1.85-drop-bd,3.3+bd,lra_x,lra_y))
# Open vertical channels in carrier for flex and cell wiring
carrier=ring(19.8,18.9,0,pcb-.2)
pad=ring(19.7,18.96,pcb-.2,.2)
for t in [-1,1]:
    channel=box(0,t*19,-1,11,4,10)
    carrier=carrier.cut(channel)
    pad=pad.cut(channel)
# Recessed shoulder screw in a blind hole. Threaded regions use tap-core envelopes.
def axial(r,x,end):
    return W('YZ',origin=(x,0,3.45)).circle(r).extrude(end-x)
body=body.cut(axial(1.72,22.30,23)).cut(axial(.50,20.80,23))
axle=axial(.49,21.0,22.31).union(axial(.8,22.30,24.63))
head=axial(1.26,24.62,25.10).edges('>X').fillet(.14)
axle=axle.union(head).cut(box(25.05,0,3.30,.38,3,.30))
washer=axial(1.28,22.30,22.50).cut(axial(.84,22,23))
# Thin PTFE/PEEK anti-galling sleeve bushing between Ti axle (r=0.80) and Ti crown bore (r=1.01), ±0.10 mm axial clearance
crown_bushing=axial(0.98,22.66,24.42).cut(axial(.82,22,25))
crown=axial(3.10,22.56,25.30).edges().fillet(.25)
# Concave flutes with rounded lands. Flank cuts run parallel to the axle.
flutes=[(3.21*cos(i*pi/14),3.21*sin(i*pi/14)) for i in range(28)]
tool=W('YZ',origin=(22,0,3.45)).pushPoints(flutes).circle(.265).extrude(4,combine=False)
crown=crown.cut(tool).cut(axial(1.01,22,26)).cut(axial(1.38,24.54,26))
crown=crown.cut(axial(2.52,22,23.52).cut(axial(1.35,21,24)))
magnet=axial(2.45,22.62,23.44).cut(axial(1.42,22,24))
from features import features
lid,extra=features(lid,d,box,bd=bd)
parts=dict(midcase=body,back=lid,crown=crown,
           crystal=d(21.25,seat+.10,1.0),window=d(9,-2.22-bd,.75,cx,cy),
           front_bond=ring(21.25,19.9,seat,.10),rear_bond=ring(9,7.6,-1.47-bd,.15).translate((cx,cy,0)),
           seal_proxy=ring(21.065+pi/(8*.77),21.065-pi/(8*.77),0,.77),
           board=d(19.5,pcb,.8),screen=d(19.615,seat-.82,.82),
           socket=box(0,-11.75,seat-2.02,11,2.3,1.2),
           cell=d(17.5 if drop else 18.5,.25,4.3+drop),VG0625002U_proxy=d(3.0,-1.80-bd,2.60,lra_x,lra_y),
           sensor=box(cx,cy,-1.37-bd,2.9,4.3,1.4),flex=d(8.1,.03-bd,.12,cx,cy))
for key in ['window','rear_bond','cell','VG0625002U_proxy','sensor','flex']:
    parts[key]=parts[key].translate((0,0,-drop))
for name,obj in [('carrier',carrier),('pad',pad)]:
    for i,p in enumerate(obj.solids().vals()):parts[name+str(i)]=W(obj=p)
parts.update(axle=axle,washer=washer,crown_bushing=crown_bushing,magnet=magnet)
# Low head screw envelopes, axial length includes 1.25 mm of caseback.
for i,(s,t) in enumerate(product((-1,1),repeat=2)):
    x,y=13.3*s,20.5*t
    screw=d(1.38,-1.90,.65,x,y).edges('<Z').fillet(.10)
    screw=screw.union(d(.8,-1.26,1.25,x,y)).union(d(.61,-.02,2.77,x,y))
    parts['screw'+str(i)]=screw.cut(box(x,y,-2,3,.35,.36))
parts.update(extra)
parts['U702_space']=box(cx-4.65,cy,-1.37-bd,2,2,.9)
# Back flex tail (envelope, 0.12 thick x 7 wide). It leaves the disc at z=-0.41-bd, slopes up to tzf=-0.71 inside a pocket
# in the caseback, runs to r 16.9, then climbs between the cell (r 17.5) and the caseback's step (r 18.1), runs out over
# that step, goes up the 0.4 mm gap beside the board edge and turns inward over the board's front to J603. Every bend is a
# quarter circle with an INNER radius of .75 mm (6.2 x the 0.12 mm thickness).
t=.12
TR=.75                                  # inner bend radius
TRC=TR+t/2                              # centreline radius
tzf=-.71                                # floor (centreline) under the cell edge: pocket floor -.8
tyr1,tzm,tyr2,tzt=17.7,1.0,19.70,pcb+1.35-t/2     # riser 1, outward run height, riser 2, top run (centreline)
lid=lid.cut(box(0,13.95,-.80,7.6,8.3,.32)).cut(box(0,11.0,-.41-bd-.12,7.6,3.6,bd+.45))
parts['back']=lid
def arc_pts(cy,cz,r,a0,a1,n=20):
    return [(cy+r*math.cos(a0+(a1-a0)*k/n),cz+r*math.sin(a0+(a1-a0)*k/n)) for k in range(n+1)]
def ribbon(c,d0=None,d1=None):
    """closed outline of a centreline polyline, t thick (offset both sides); d0, d1: exact end tangents,
    so that pieces meeting at a quarter-circle end share the very same cap"""
    L,R=[],[]
    for i,(y,z) in enumerate(c):
        p=c[max(i-1,0)];q=c[min(i+1,len(c)-1)]
        dy,dz=q[0]-p[0],q[1]-p[1]
        if i==0 and d0: dy,dz=d0
        if i==len(c)-1 and d1: dy,dz=d1
        n=math.hypot(dy,dz);ny,nz=-dz/n,dy/n
        L.append((y+ny*t/2,z+nz*t/2));R.append((y-ny*t/2,z-nz*t/2))
    return L+R[::-1]
def tailpiece(c,d0,d1):
    pts=ribbon(c,d0,d1)
    ys=[p[0] for p in pts];zs=[p[1] for p in pts]
    rev=turn(pts)
    return rev.intersect(box(0,(min(ys)+max(ys))/2,min(zs)-1,7,max(ys)-min(ys)+2,max(zs)-min(zs)+2))
# centreline pieces; each ends where the next begins (shared end caps)
c1=arc_pts(tyr1-TRC,tzf+TRC,TRC,-math.pi/2,0)+[(tyr1,tzm-TRC)]          # floor end, bend 1, riser 1
c2=arc_pts(tyr1+TRC,tzm-TRC,TRC,math.pi,math.pi/2)+arc_pts(tyr2-TRC,tzm+TRC,TRC,-math.pi/2,0)  # bend 2, run, bend 3
c3=[(tyr2,tzm+TRC),(tyr2,tzt-TRC)]                                                     # riser 2
c4=arc_pts(tyr2-TRC,tzt-TRC,TRC,0,math.pi/2)+[(17.0,tzt)]                              # bend 4, top run
parts['tail_floor']=W('YZ',origin=(-3.5,0,0)).polyline(ribbon([(9.75,-.41-bd),(12.2,tzf),(tyr1-TRC,tzf)],None,(1,0))).close().extrude(7).intersect(d(tyr1-TRC,-2-bd,4+bd))   # ends on the circle r 16.89, where the revolved pieces begin
parts['tail_up1']=tailpiece(c1,(1,0),(0,1))
parts['tail_jog']=tailpiece(c2,(0,1),(0,1))
parts['tail_up2']=tailpiece(c3,(0,1),(0,1))
parts['tail_top']=tailpiece(c4,(0,1),(-1,0)).intersect(box(0,18.25+6,5,20,12,3))   # ends flat at J603's outer face (y 18.25: J603 moved 0.45 toward the rim, dfm/j603_fix.py)

for name,x,y,w,l,h in [('C701',-2.1,3.85,1,.5,.55),('C702',0,3.85,1,.5,.55),('C703',2.1,3.85,1,.5,.55),('C704',-4.65,-1.65,.6,.3,.33)]:
    parts[name]=box(cx+x,cy+y,-.47-bd-h,w,l,h)
# Outboard badge thickened to 0.35 mm (25.13..25.48) so it won't dish/warp during Ti CNC turning.
parts['badge']=axial(1.21,25.13,25.48).edges('>X').fillet(.06)
parts['badge_bond']=axial(1.06,25.10,25.13).cut(box(25.12,0,3.45,1,3,.40)).union(axial(1.06,25.12,25.13))
a=cq.Assembly(name='KUT1_A10')
for k,v in parts.items():
    assert v.val().isValid() and v.solids().size()==1,k
    col={'flex':(.03,.035,.04),'badge':(.7,.71,.72),'axle':(.7,.71,.72),'crown':(.7,.71,.72),'RX_coil':(.77,.38,.16),'board':(.03,.035,.04),'cell':(.32,.55,.8),'back':(.13,.14,.15),'screen':(.05,.06,.08),'crystal':(.6,.85,.92,.35)}.get(k,(.68,.69,.7))
    a.add(v,name=k,color=cq.Color(*col))
    if k in ('badge','flex','window','U702_space','C701','C702','C703','C704','optical_mask','sensor','midcase','back','crown','axle','screw0','screw1','screw2','screw3'):
        v.val().exportStl(str(out/(k+'.stl')),tolerance=.02,angularTolerance=.085,relative=False)
    cq.exporters.export(v,str(out/(k+'.step')))

bounds={k:v.val().BoundingBox() for k,v in parts.items()}
for (k,v),(j,u) in combinations(parts.items(),2):
    if bounds[k].wrapped.IsOut(bounds[j].wrapped):continue
    assert v.val().intersect(u.val()).Volume()<1e-6,(k,j)
a.export(str(out/'KUT1_A10.step'))
assert cq.importers.importStep(str(out/'KUT1_A10.step')).solids().size()==len(parts)
print('Checked',len(parts),'solids, height',top+2.32+drop+bd,'PCB area',parts['board'].val().Volume()/.8)
