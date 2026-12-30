"""A10 dress case. Units mm. Front view +Y twelve, +Z crystal."""
from pathlib import Path
from itertools import combinations,product
import math
from math import pi,sin,cos
import cadquery as cq
import sys
from lug import lug as make_lug
drop=.5
bd=1.10 # caseback depth for >=0.65 mm PEEK floors under SP-1308/LRA, isolated speaker chamber, and >=0.45 mm LiPo swell gap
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

lift=1.0                    # extra height above the board for what sits on the display's back (final 2026-12-28: 0.30 mm nominal gap, module tolerance +-0.15)
seat=8.67+lift
bt=1.0                      # board thickness (1.0 mm since 2026-12-30, was 0.8: it grows towards the cell, the top stays)
pcb=6.05-bt                 # board top 6.05; panel back at seat-.82 = 8.85, so the gap over the board is 2.80 mm
top=seat+1.15
# Machined Ti midcase: 0.95 mm front bezel lip (21.35..22.30), rigid 1.65 mm internal PCB clamp shelf (z=6.05..7.70)
# Decorative line under the bezel: a plain round groove R0.50, 0.40 deep (Ø1 ball cutter or R0.5 turning tool; the old
# stepped one could not be cut). Its lower edge, z 6.53, stays above the lugs.
LINE_Z,LINE_R=7.02,.50
LINE_D=.40; _h=math.sqrt(LINE_R**2-(LINE_R-LINE_D)**2)
body=(W('XZ').moveTo(19.9,0).lineTo(22.22,0).lineTo(22.4,.35).lineTo(22.4,LINE_Z-_h)
      .threePointArc((22.4-LINE_D,LINE_Z),(22.4,LINE_Z+_h)).lineTo(22.4,top-.15).lineTo(22.30,top).lineTo(21.35,top).lineTo(21.35,seat)
      .lineTo(19.9,seat).lineTo(19.9,pcb+bt+1.65).lineTo(19.04,pcb+bt+1.65).lineTo(19.04,pcb+bt).lineTo(19.9,pcb+bt).close().revolve())
# Tangent to vertical skirt and widened flat central land (r=18.6) so outer SP-1308/LRA PEEK floors stay >=0.60 mm.
lid=(W('XZ').moveTo(0,0).lineTo(22.22,0).lineTo(22.22,-.95)
     .bezier([(22.22,-1.75-bd*.55),(20.2,-2.32-drop-bd),(18.6,-2.32-drop-bd)],includeCurrent=True)
     .lineTo(0,-2.32-drop-bd).close().revolve())
if drop:
    lid=lid.cut(d(18.1,-drop,drop+.1))
lug12=make_lug()
for s,t in product((-1,1),repeat=2):
    # Extended lugs (tip y=26.65, spring-bar y=25.10): 1.80 mm radial strap clearance for Ø1.8 bar & >=1.0 mm lug tip wall
    lug=lug12 if s>0 else lug12.mirror('YZ')
    lug=lug if t>0 else lug.mirror('XZ')
    body=body.union(lug.cut(d(20.15,-1,12)))
    lid=lid.union(box(s*13.35,t*18.55,-2,4.5,8.2,2).edges('|Z').fillet(1))
    # Ø1.10 strap-bar hole straight through the lug: a blind one cannot be drilled from between the lugs (PCBWay, 2026-12-26)
    body=body.cut(W('YZ',origin=(s*11,t*25.10,1.72)).circle(.55).extrude(s*6))
    x,y=s*13.3,t*20.5
    body=body.cut(d(.65,-.1,3.90,x,y))      # Ø1.30 plain hole, tapped M1.6 by us (PCBWay cannot): 6H allows a core up to 1.321
    lid=lid.cut(d(.9,-3,4,x,y)).cut(d(1.55,-3,1.75,x,y))
# O-ring gland r 20.365..21.765 (1.40 wide, 0.77 deep): worst-case fill 82.5 % (1.05 cord, 0.75 deep, 1.38 wide)
GROOVE_RI,GROOVE_RO,GROOVE_DEPTH=20.365,21.765,.77
body=body.cut(ring(GROOVE_RO,GROOVE_RI,-.1,GROOVE_DEPTH+.1))
# Flex tail relief (12 o'clock) + 3 aligned wire-routing reliefs in Ti PCB clamp shelf (exact P131 pad angles:
# -50 deg J101/AE201, -128 deg J601/J801/J802, +176 deg J602 speaker). Note: rotate() CCW from +Y (90 deg).
# Each opening ends flush with the Ø39.80 bore and has R0.75 corners, so an end mill can cut it straight down (until
# 2026-12-29 they went 0.2 mm into the wall behind the shelf, an undercut no tool could reach).
def shelf_cut(width,rot=0):
    s=box(0,18.6,pcb+bt-.10,width,3.0,1.85).rotate((0,0,0),(0,0,1),rot).intersect(d(19.9,pcb+bt-.8,4))     # turned first: the cylinder's seam then matches the bore's
    return s.edges('|Z').filter(lambda e: math.hypot(e.Center().x,e.Center().y)>19.85).fillet(.75)
body=body.cut(shelf_cut(8.4))
# The display's two flexes (display at 9 o'clock, touch at 3 o'clock) fold round the panel's edge and stick out 0.5 mm at
# y +-3.75 (maker's drawing, page 5): corner radius 20.45, more than the 19.9 bore. Flat-walled pockets, R0.6 corners, open to the seat.
fold=[W('XY',origin=(s*19.35,0,seat-1.40)).box(2.0,8.6,1.40,centered=(True,True,False)).edges('|Z').fillet(.6) for s in (-1,1)]
for f in fold: body=body.cut(f)
for cad_deg, width in [(-50, 4.4), (-128, 5.2), (176, 4.0)]:
    rot_from_y = cad_deg - 90.0
    wcut=shelf_cut(width,rot_from_y)
    body=body.cut(wcut)
# Offset toward twelve and the crown to clear the offset coil and speaker.
cx,cy=.70,1.60
lid=lid.cut(d(7.6,-3-drop-bd,4+bd,cx,cy)).cut(d(9.10,-3-drop-bd,1.68,cx,cy)).cut(d(8.3,-drop-bd,bd+.2,cx,cy))
# VG0625002U LRA at (-9.5, -12.0) (29 mm from U603 crown sensor, >=0.65 mm PEEK floor at z0=-3.22)
lra_x,lra_y=-9.5,-12.0
lid=lid.cut(d(3.35,-2.12-bd,3.5+bd,lra_x,lra_y))
# Open vertical channels in PEEK carrier & pad: 12oc back-flex, 6oc AMOLED flex, plus matching wire passages (-50, -128, +176 deg)
carrier=ring(19.8,18.9,0,pcb-.2)
pad=ring(19.7,18.96,pcb-.2,.2)
for t in [-1,1]:
    channel=box(0,t*19,-1,11,4,10)
    carrier=carrier.cut(channel)
    pad=pad.cut(channel)
for cad_deg, width in [(-50, 4.4), (-128, 5.2), (176, 4.0)]:
    rot_from_y = cad_deg - 90.0
    wch=box(0,19.35,-1,width,3.0,10).rotate((0,0,0),(0,0,1),rot_from_y)
    carrier=carrier.cut(wch)
    pad=pad.cut(wch)
# M1.6 x 0.35 - 6H blind thread, tapped by us (depth 2.00 mm, tap-core Ø1.30 -> r=0.65, 0.50 mm solid wall to interior)
# paired with a titanium axle (M1.6 x 0.35 - 6g, Ø1.60 journal) & 0.27 mm wall PTFE/bronze bushing. The bushing (Ø1.64)
# and washer (Ø1.68) bores must pass the axle's thread, up to Ø1.581 at 6g (fixed 2026-12-22: they were Ø1.52 / Ø1.56).
# Here the thread is its Ø1.22 envelope inside the tap core; the order file axle.step gets the real Ø1.58 blank (see export).
def axial(r,x,end):
    return W('YZ',origin=(x,0,3.45)).circle(r).extrude(end-x)
body=body.cut(axial(1.72,22.30,23)).cut(axial(.65,20.40,23))
axle=axial(.61,20.50,22.31).union(axial(.80,22.30,24.43))
# The head is the crown's visible centre (no separate badge since 2026-12-25): titanium, 0.06 mm below the crown face 25.30;
# its slot is the shaft of the OQ rune, the two side strokes are laser-engraved.
head=axial(1.26,24.42,25.24).edges('>X').fillet(.10)
axle=axle.union(head).cut(box(25.24,0,3.30,.70,3,.30))
washer=axial(1.28,22.30,22.50).cut(axial(.84,22,23))
# Standard machinable PTFE/bronze sleeve bushing (OD 2.18 x ID 1.64 x L 1.74 mm, 0.27 mm wall)
crown_bushing=axial(1.09,22.62,24.36).cut(axial(.82,22,25))
crown=axial(3.10,22.56,25.30).edges().fillet(.25)
# Concave flutes with rounded lands. Flank cuts run parallel to the axle.
flutes=[(3.21*cos(i*pi/14),3.21*sin(i*pi/14)) for i in range(28)]
tool=W('YZ',origin=(22,0,3.45)).pushPoints(flutes).circle(.265).extrude(4,combine=False)
crown=crown.cut(tool).cut(axial(1.10,22,26)).cut(axial(1.42,24.30,26))
crown=crown.cut(axial(2.52,22,23.52).cut(axial(1.35,21,24)))
magnet=axial(2.45,22.62,23.44).cut(axial(1.42,22,24))
from features import features
lid,extra=features(lid,d,box,bd=bd)
# What sits on the display's back, measured from the maker's page 5 and mounted with its socket towards 6 o'clock
# (panel turned 90 degrees). Heights: Tailor Pixels, 2026-12-28, bare -01C, total thickness from the panel's front (= seat):
# inductor 2.12, 31-pin socket 2.32, touch connector 2.12, touch chip 1.82.
pb=seat-.82
rear=box(-4.5,-1.38,seat-2.12,10.80,15.92,1.31)                       # component area
rear=rear.union(box(-.535,-13.44,seat-2.32,10.83,3.22,1.51))          # 31-pin socket, opening towards the wall
rear=rear.union(box(-8.3,11.75,seat-2.12,3.8,3.7,1.31))               # 6-pin touch connector
rear=rear.union(box(12.45,0,seat-1.82,4.3,4.0,1.01))                    # touch chip on its flex
for s in (-1,1): rear=rear.union(box(s*18.9,0,pb-.30,2.42,7.5,.90)) # the two folds, out to 20.11
# J501 on the board (opening towards the wall too) and the short jumper folded once between the two sockets
jr=(pb-.55-(pcb+bt+.25))/2; jz=pcb+bt+.25+jr; je=-16.50      # centreline bend radius 1.0, bend starts 1.2 mm outside the sockets
def strand(r,y0,y1):
    return [(y0,jz+r),(je,jz+r)]+[(je-r*sin(i*pi/16),jz+r*cos(i*pi/16)) for i in range(1,16)]+[(je,jz-r),(y1,jz-r)]
jumper=W('YZ',origin=(-.37-4.8,0,0)).polyline(strand(jr+.10,-15.10,-15.35)+strand(jr-.10,-15.10,-15.35)[::-1]).close().extrude(9.6)
parts=dict(midcase=body,back=lid,crown=crown,
           crystal=d(21.25,seat+.10,1.0),window=d(9,-2.22-bd,.75,cx,cy),
           front_bond=ring(21.25,19.9,seat,.10).cut(fold[0].translate((0,0,.7))).cut(fold[1].translate((0,0,.7))),rear_bond=ring(9,7.6,-1.47-bd,.15).translate((cx,cy,0)),
           seal_proxy=ring(21.065+pi/(8*.77),21.065-pi/(8*.77),0,.77),
           board=d(19.5,pcb,bt),screen=d(19.615,seat-.82,.82).union(rear),
           jumper=jumper,
           cell=d(17.5 if drop else 18.5,.60,4.3+drop),VG0625002U_proxy=d(3.0,-1.62-bd,2.60,lra_x,lra_y),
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
parts['U702_space']=box(cx-4.65,cy,-1.22-bd,2,2,.75)  # MAX30208 real 0.75 mm nom package height
# Back flex tail (envelope, 0.12 thick x 7 wide). It leaves the disc at z=-0.41-bd, slopes up to tzf=-0.71 inside a pocket
# in the caseback, runs to r 16.9, then climbs between the cell (r 17.5) and the caseback's step (r 18.1), runs out over
# that step, goes up the 0.4 mm gap beside the board edge and turns inward over the board's front to J603. Every bend is a
# quarter circle with an INNER radius of .75 mm (6.2 x the 0.12 mm thickness).
t=.12
TR=.75                                  # inner bend radius
TRC=TR+t/2                              # centreline radius
tzf=-.71                                # floor (centreline) under the cell edge: pocket floor -.8
tyr1,tzm,tyr2,tzt=17.7,1.0,19.70,pcb+bt+.55-t/2     # riser 1, outward run height, riser 2, top run (centreline)
lid=lid.cut(box(0,13.95,-.80,7.6,8.3,.32)).cut(box(0,10.6,-.41-bd-.12,7.6,4.4,bd+.45))
from features import round_inner
lid=round_inner(lid)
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
parts['tail_top']=tailpiece(c4,(0,1),(-1,0)).intersect(box(0,17.26+6,5,20,12,3))   # ends flat at J603's outer face (y 17.26 = the mouth, dfm/j603_tabs.py; the fingers go 1.5 mm further in)

for name,x,y,w,l,h in [('C701',-2.1,3.85,1,.5,.55),('C702',0,3.85,1,.5,.55),('C703',2.1,3.85,1,.5,.55),('C704',-4.65,-1.65,.6,.3,.33)]:
    parts[name]=box(cx+x,cy+y,-.47-bd-h,w,l,h)
a=cq.Assembly(name='KUT1_A10')
for k,v in parts.items():
    assert v.val().isValid() and v.solids().size()==1,k
    col={'flex':(.03,.035,.04),'axle':(.7,.71,.72),'crown':(.7,.71,.72),'RX_coil':(.77,.38,.16),'board':(.03,.035,.04),'cell':(.32,.55,.8),'back':(.13,.14,.15),'screen':(.05,.06,.08),'crystal':(.6,.85,.92,.35)}.get(k,(.68,.69,.7))
    a.add(v,name=k,color=cq.Color(*col))
    if k in ('flex','window','U702_space','C701','C702','C703','C704','optical_mask','sensor','midcase','back','crown','axle','screw0','screw1','screw2','screw3'):
        v.val().exportStl(str(out/(k+'.stl')),tolerance=.02,angularTolerance=.085,relative=False)
    cq.exporters.export(v,str(out/(k+'.step')))

# Order file: M1.6 x 0.35 - 6g is cut on a Ø1.58 blank, 0.17 mm lead-in chamfer. It overlaps the tap core by the thread height,
# so it stays out of the assembly. The first 0.60 mm is a plain Ø1.15 tip: a tap leaves about two unfinished turns at the bottom
# of the blind bore, and a thread down to x 20.50 jammed there 0.35-0.5 mm early (fixed 2026-12-24).
axle_order=(axial(.575,20.50,21.11).faces("<X").chamfer(.10).union(axial(.79,21.10,22.31).faces("<X").chamfer(.17))
            .union(axial(.80,22.30,24.43)).union(axial(1.26,24.42,25.24).edges('>X').fillet(.10)).cut(box(25.24,0,3.30,.70,3,.30)))
assert axle_order.val().isValid() and axle_order.solids().size()==1
for bore in (.82,.84): assert bore>1.581/2      # the thread passes the bushing and the washer
cq.exporters.export(axle_order,str(out/'axle.step'))
axle_order.val().exportStl(str(out/'axle.stl'),tolerance=.02,angularTolerance=.085,relative=False)

bounds={k:v.val().BoundingBox() for k,v in parts.items()}
for (k,v),(j,u) in combinations(parts.items(),2):
    if bounds[k].wrapped.IsOut(bounds[j].wrapped):continue
    assert v.val().intersect(u.val()).Volume()<1e-6,(k,j)
a.export(str(out/'KUT1_A10.step'))
import json;(out/'parts.json').write_text(json.dumps(list(parts)))   # solid order of the STEP, for verify.py
assert cq.importers.importStep(str(out/'KUT1_A10.step')).solids().size()==len(parts)
print('Checked',len(parts),'solids, height',top+2.32+drop+bd,'PCB area',parts['board'].val().Volume()/bt)
