import csv,math,json
from shapely.geometry import box,Polygon
from shapely.affinity import rotate
import sys
# real body sizes: board pads bounding + courtyard minus 0.5 mm margin (courtyard = body/pads + 0.25 each side)
rows=[r for r in csv.DictReader(open('/home/jemko/watch1/hw/watch1/kut1/courtyards.csv')) if r['side']=='F' and r['dnp'] in ('0','')]
B=[]
fix={}
for r in rows:
    x,y,w,l,h=[float(r[k]) for k in ('x','y','width','length','height')]
    h=fix.get(r['ref'],h); w-=.5; l-=.5
    B.append((r['ref'],box(x-w/2,-y-l/2,x+w/2,-y+l/2),h))
# display rear, back view of the maker's drawing -> front view (mirror x), y up. base = steel 0.2 + flex 0.1
def F(x0,y0,x1,y1): return box(-x1,y0,-x0,y1)
D=lambda zone:[('zone',F(-9.33,-9.86,6.59,.94),.3+zone),('receptacle',F(-15.05,-5.95,-11.83,4.88),.3+1.0),('touch conn',F(9.9,-10.2,13.6,-6.4),.3+1.0),('touch chip',F(-2.0,10.3,2.0,14.6),.1+.6)]
GAP=float(sys.argv[1]) if len(sys.argv)>1 else 2.80   # board top 6.05 to panel back 8.85 (case with lift=1.0; it was 1.80 until 2026-12-26)
def need(ang,zone,show=False):
    w=0;L=[]
    for n,p,h in D(zone):
        q=rotate(p,ang,origin=(0,0))
        for r,b,hb in B:
            if q.intersects(b) and q.intersection(b).area>.02: L.append((round(h+hb,2),n,r,hb))
    L.sort(reverse=True); return L
for zone in (1.2,.9,.6):
    print('zone parts %.1f mm:'%zone)
    for ang in (0,90,180,270):
        L=need(ang,zone); bad=[l for l in L if l[0]>GAP-.1]
        print('  turn %3d: needs %.2f mm (have %.2f), %d parts hit; worst'%(ang,L[0][0]+.1,GAP,len(bad)),L[:6])
    best=min(range(0,360,3),key=lambda a:need(a,zone)[0][0]); L=need(best,zone); print('  best of all angles',best,'needs %.2f'%(L[0][0]+.1),L[:3])
